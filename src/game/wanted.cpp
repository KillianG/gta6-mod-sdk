// The wanted level: Normal, Hide identity, Never wanted.
//
// 0x04F68B80 maps a ped handle to that ped's crime state (null for anything but a ped). The state
// keeps a wanted score at +0x5F28; 0x009B1440 turns it into a level of 0 to 6 at +0x5F2C
// (thresholds from 0x009B1520), keeps the previous level at +0x5F30 and tells the rest of the
// title when the level changes. 0x03BB4E00 runs every frame for every crime state and copies the
// level to a public block at +0xCC78 (level at +0xCC84), which is what most of the title reads;
// writing that copy does nothing lasting. The state's +0x08 is its entity (low four bits are tags).
//
// Known gaps. Never wanted: an officer who is watching the player commit a crime still gives one
// blinking star until that officer is out of action, and a heat zone that already exists stays.
// Hide identity: the gun can still be reported. Both: an officer who sees a drawn weapon still
// reacts to it; that is the officer's own perception, not the wanted system.
#include "game.h"

namespace game {
namespace {

constexpr uintptr_t crime_state_rva = 0x04F68B80;       // crime_state* (uint32 ped handle)
constexpr uintptr_t crime_publish_rva = 0x03BB4E00;     // void (public_block*, crime_state*)
constexpr uintptr_t crime_set_level_rva = 0x009B1440;   // void (crime_state*, uint32 stamp)
constexpr uintptr_t crime_entity_offset = 0x08;
constexpr uintptr_t crime_score_offset = 0x5F28;
constexpr uintptr_t crime_level_offset = 0x5F2C;
// Bit 3: the player stands in a heat zone that recognises them.
constexpr uintptr_t crime_known_here_offset = 0xCC8D;
constexpr code_signature crime_state_signature = {
    crime_state_rva, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00}};
constexpr code_signature crime_publish_signature = {
    crime_publish_rva, {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x8B, 0x82}};
constexpr code_signature crime_set_level_signature = {
    crime_set_level_rva, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0x8B, 0x89}};

// The stars on the HUD do not come from the level alone. A crime first attaches a police incident
// to the state: handles at +0x56F0 and +0x56F4, whose low 17 bits are 0x1FFFF while there is none.
// A watch of the state showed +0x56F4 set when shots were reported and +0x56F0 five seconds later,
// when the star appeared, with score and level still 0. 0x02DC1550 is the title's own full reset of
// a crime state: score, level, the three incident slots, witnesses and timers.
constexpr uintptr_t crime_reset_rva = 0x02DC1550;       // void (crime_state*)
constexpr uintptr_t crime_incident_offset = 0x56F0;
constexpr uintptr_t crime_incident_pending_offset = 0x56F4;
constexpr code_signature crime_reset_signature = {
    crime_reset_rva, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x31, 0xFF, 0x31, 0xD2, 0x48, 0x89}};

// A chase in progress is an object of its own, the police incident the state's +0x56F0 refers to.
// The stars and the face, clothes and gun icons on the HUD follow it: with the player's level at 0
// and every new crime dropped, a chase that had already begun kept its two stars. 0x052FB8A0 turns
// the reference into the incident. 0x02F483A0 looks like the title's own end of a chase: it leaves
// unless 0x02F482D0 allows it, then sets the incident's stage (+0xACA4) to 0, clears its flags and
// marks bit 33 of +0xB240 so it only runs once.
constexpr uintptr_t incident_from_ref_rva = 0x052FB8A0; // incident* (uint32 reference, bool also ended ones)
constexpr uintptr_t incident_end_rva = 0x02F483A0;      // void (incident*)
constexpr uintptr_t incident_flags_offset = 0xB240;
constexpr uint64_t incident_ended_bit = 1ull << 33;
constexpr code_signature incident_from_ref_signature = {
    incident_from_ref_rva, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x81, 0xF9, 0xFF, 0xFF, 0x01, 0x00, 0x74}};
constexpr code_signature incident_end_signature = {
    incident_end_rva, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53}};

// An incident can chase the player without the player's crime state referring to it: an officer who
// is attacked opens one on the spot, and with the crime dropped before it reaches the state the
// state stays clean while the HUD shows the incident's star. So the incidents themselves are
// walked. Pool at image+0x0A02CEB8: +0x00 items, +0x08 item size, +0x0C capacity, +0x28 one dword
// per slot, +0x30 the bits a live slot has set. An incident's suspect is the entity handle at
// +0x2A78, resolved by 0x051AD2B0.
constexpr uintptr_t incident_pool_rva = 0x0A02CEB8;
constexpr uintptr_t incident_suspect_offset = 0x2A78;
constexpr uintptr_t suspect_entity_rva = 0x051AD2B0; // entity* (uint32 handle)
constexpr code_signature suspect_entity_signature = {
    suspect_entity_rva, {0x89, 0xCA, 0x81, 0xE2, 0xFF, 0xFF, 0x01, 0x00, 0x81, 0xFA, 0xFF, 0xFF}};

// The hollow star with nothing else on the HUD is a third thing again: the pursuit status at
// +0x5F84 of the crime state, raised to 3 when an officer has the player in sight (the officers are
// listed from +0x5F90, count at +0x5F8C). A watch showed it go 0 -> 3 with score, level and
// incident all untouched and no incident naming the player. 0x00E4F470 only ever raises it;
// 0x009B1BA0 is the title's own way of clearing it.
constexpr uintptr_t pursuit_status_offset = 0x5F84;
constexpr uintptr_t pursuit_raise_rva = 0x00E4F470; // void (crime_state*, int status, officer*, bool notify)
constexpr uintptr_t pursuit_clear_rva = 0x009B1BA0; // void (crime_state*, bool notify)
constexpr code_signature pursuit_raise_signature = {
    pursuit_raise_rva, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81}};
constexpr code_signature pursuit_clear_signature = {
    pursuit_clear_rva, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x18, 0x01, 0x00, 0x00}};

// 0x030170D0 is where a crime comes into being: (crime definition, another entity, two ints, two
// pointers and a byte on the stack). A trace of the player's crime queues put it at the top of the
// chain that runs when shots are fired; eleven places in the title call it. Leaving it early for
// the local player means no crime event, so no witnesses, report or police response.
constexpr uintptr_t crime_commit_rva = 0x030170D0;
constexpr code_signature crime_commit_signature = {
    crime_commit_rva, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53}};
// The crime object names its own culprit: the title's first step in 0x030170D0 is the virtual call
// at +0x2F0 of the crime, which returns that entity (and the routine leaves when it is null). The
// second argument is somebody else, a witness when the caller already has one.
constexpr uintptr_t crime_culprit_vtable_offset = 0x2F0;

// 0x01DD72B0 hands a finished crime event to the crime state of whoever committed it and ends by
// jumping to 0x02DC30C0 (state, event, witness), which files the crime in that state's queue.
// Crimes against the police reach it without passing 0x030170D0 (through 0x05BDC030, an officer's
// own reaction), which is how shooting a patrol car still gave stars. The hook sits on 0x02DC30C0,
// where the state is in hand: the event's +0x100 is a pool slot reference, not the entity handle,
// so a first try that compared it with the player's handle on 0x01DD72B0 dropped nothing.
constexpr uintptr_t crime_deliver_rva = 0x02DC30C0; // void (crime_state*, crime_event*, witness*)
constexpr code_signature crime_deliver_signature = {
    crime_deliver_rva, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38}};

using crime_state_fn = uintptr_t (*)(uint32_t handle);
using crime_publish_fn = void (*)(uintptr_t block, uintptr_t state);
using crime_set_level_fn = void (*)(uintptr_t state, uint32_t stamp);
using crime_reset_fn = void (*)(uintptr_t state);
using incident_from_ref_fn = uintptr_t (*)(uint32_t reference, uint8_t also_ended);
using incident_end_fn = void (*)(uintptr_t incident);
using suspect_entity_fn = uintptr_t (*)(uint32_t handle);
using pursuit_raise_fn = void (*)(uintptr_t state, int32_t status, uintptr_t officer, uint8_t notify);
using pursuit_clear_fn = void (*)(uintptr_t state, uint8_t notify);
using crime_commit_fn = uintptr_t (*)(uintptr_t crime, uintptr_t other, uint32_t a3, uint32_t a4, uintptr_t a5,
    uintptr_t a6, uint8_t a7);
using crime_deliver_fn = void (*)(uintptr_t state, uintptr_t event, uintptr_t witness);
using culprit_fn = uintptr_t (*)(uintptr_t crime);

// The two switches behind the mode. Never both: set_wanted_mode is the only thing that sets them.
std::atomic<int> mode{VICTORY_WANTED_NORMAL};
std::atomic<bool> hide_identity{false};
std::atomic<bool> never_wanted{false};

bool chase_end_bound = false;
bool chase_sweep_bound = false;
bool pursuit_bound = false;
crime_publish_fn original_crime_publish = nullptr;
crime_set_level_fn original_crime_set_level = nullptr;
pursuit_raise_fn original_pursuit_raise = nullptr;
crime_commit_fn original_crime_commit = nullptr;
crime_deliver_fn original_crime_deliver = nullptr;

// Title thread only.
uint32_t hide_reset_wait = 0;
uint32_t wanted_reset_wait = 0;
uint32_t chase_sweep_wait = 0;
uint32_t chase_end_tries = 0;

std::atomic<uint32_t> identity_wipes{0};
std::atomic<uint32_t> crimes_dropped{0};
std::atomic<uint32_t> chases_ended{0};
std::atomic<uint32_t> resets{0};

bool no_incident(uint32_t reference) {
    return (reference & 0x1FFFF) == 0x1FFFF;
}

// Unguarded reads: call inside a __try.
bool crime_state_is_players(uintptr_t state) {
    const uintptr_t player = *reinterpret_cast<const uintptr_t*>(image_base + local_player_info_rva);
    const uintptr_t entity = *reinterpret_cast<const uintptr_t*>(state + crime_entity_offset) & ~uintptr_t{0xF};
    return player && entity == player;
}

bool crime_state_is_players_safe(uintptr_t state) {
    __try {
        return state && crime_state_is_players(state);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool crime_state_dirty(uintptr_t state) {
    const int32_t score = *reinterpret_cast<const int32_t*>(state + crime_score_offset);
    const int32_t level = *reinterpret_cast<const int32_t*>(state + crime_level_offset);
    const uint32_t incident = *reinterpret_cast<const uint32_t*>(state + crime_incident_offset);
    const uint32_t pending = *reinterpret_cast<const uint32_t*>(state + crime_incident_pending_offset);
    return score > 0 || level > 0 || !no_incident(incident) || !no_incident(pending);
}

// Whenever a crime has changed the player's score: it is emptied before the title turns it into a
// level, so the level never leaves 0 and no "now wanted" change is announced.
bool empty_score(uintptr_t state) {
    int32_t* score = reinterpret_cast<int32_t*>(state + crime_score_offset);
    if (*score <= 0) {
        return false;
    }
    *score = 0;
    return true;
}

// ---- Hide identity ----

// Every frame, for the player's crime state: as soon as a score, a level or a police incident shows
// up, the title's own full reset of the state runs. Not more than about four times a second.
// The gun is not covered. After an officer radios it in, the HUD shows the gun icon, and neither
// emptying the state's description lists (+0x1460, +0x15E0, +0x1760, with 0x03013E80) nor clearing
// the low four bits of a chase's +0xACA8 removed it, though both found things to clear. Whatever
// drives that icon is somewhere else; it may be a live "visibly armed" check, not a stored record.
void hide_identity_frame(uintptr_t state) {
    if (hide_reset_wait > 0) {
        --hide_reset_wait;
    } else if (crime_state_dirty(state)) {
        hide_reset_wait = 15;
        title_function<crime_reset_fn>(crime_reset_rva)(state);
        identity_wipes.fetch_add(1, std::memory_order_relaxed);
    }
}

// ---- Never wanted ----

void __fastcall crime_deliver_detour(uintptr_t state, uintptr_t event, uintptr_t witness) {
    if (never_wanted.load(std::memory_order_relaxed) && crime_state_is_players_safe(state)) {
        crimes_dropped.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    original_crime_deliver(state, event, witness);
}

// A crime that names no culprit is let through.
bool crime_is_players(uintptr_t crime) {
    __try {
        const uintptr_t player = *reinterpret_cast<const uintptr_t*>(image_base + local_player_info_rva);
        if (!player || !crime) {
            return false;
        }
        const uintptr_t table = *reinterpret_cast<const uintptr_t*>(crime);
        const culprit_fn culprit_of = *reinterpret_cast<const culprit_fn*>(table + crime_culprit_vtable_offset);
        return culprit_of(crime) == player;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uintptr_t __fastcall crime_commit_detour(uintptr_t crime, uintptr_t other, uint32_t a3, uint32_t a4, uintptr_t a5,
    uintptr_t a6, uint8_t a7) {
    if (never_wanted.load(std::memory_order_relaxed) && crime_is_players(crime)) {
        crimes_dropped.fetch_add(1, std::memory_order_relaxed);
        return 0;
    }
    return original_crime_commit(crime, other, a3, a4, a5, a6, a7);
}

// Ends one incident with the title's own routine; true when this call ended it.
bool end_incident(uintptr_t incident) {
    const uint64_t before = *reinterpret_cast<const uint64_t*>(incident + incident_flags_offset);
    title_function<incident_end_fn>(incident_end_rva)(incident);
    const uint64_t after = *reinterpret_cast<const uint64_t*>(incident + incident_flags_offset);
    if ((after & incident_ended_bit) == 0 || (before & incident_ended_bit) != 0) {
        return false;
    }
    chases_ended.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// The chase the state refers to. Returns true when the state may be reset: no chase attached, the
// chase was ended, or the title kept refusing for about five seconds.
bool end_state_chase(uintptr_t state) {
    if (!chase_end_bound) {
        return true;
    }
    const uint32_t reference = *reinterpret_cast<const uint32_t*>(state + crime_incident_offset);
    const uintptr_t incident =
        no_incident(reference) ? 0 : title_function<incident_from_ref_fn>(incident_from_ref_rva)(reference, 0);
    if (!incident || end_incident(incident) || ++chase_end_tries >= 20) {
        chase_end_tries = 0;
        return true;
    }
    return false;
}

// About four times a second: every live incident whose suspect is the player is ended.
void sweep_incidents() {
    if (!chase_sweep_bound) {
        return;
    }
    if (chase_sweep_wait > 0) {
        --chase_sweep_wait;
        return;
    }
    chase_sweep_wait = 15;
    const uintptr_t player = *reinterpret_cast<const uintptr_t*>(image_base + local_player_info_rva);
    const uintptr_t pool = *reinterpret_cast<const uintptr_t*>(image_base + incident_pool_rva);
    if (!player || !pool) {
        return;
    }
    const uintptr_t items_at = *reinterpret_cast<const uintptr_t*>(pool);
    const uint32_t size = *reinterpret_cast<const uint32_t*>(pool + 0x08);
    const uint32_t capacity = *reinterpret_cast<const uint32_t*>(pool + 0x0C);
    const uint32_t* slots = *reinterpret_cast<const uint32_t* const*>(pool + 0x28);
    const uint32_t live = *reinterpret_cast<const uint32_t*>(pool + 0x30);
    if (!items_at || !slots || size < 0xB280 || capacity == 0 || capacity > 512) {
        return;
    }
    for (uint32_t i = 0; i < capacity; ++i) {
        if ((slots[i] & live) != live) {
            continue;
        }
        const uintptr_t incident = items_at + static_cast<uintptr_t>(i) * size;
        const uint32_t suspect = *reinterpret_cast<const uint32_t*>(incident + incident_suspect_offset);
        if (no_incident(suspect) || title_function<suspect_entity_fn>(suspect_entity_rva)(suspect) != player) {
            continue;
        }
        if ((*reinterpret_cast<const uint64_t*>(incident + incident_flags_offset) & incident_ended_bit) == 0) {
            end_incident(incident);
        }
    }
}

// Title thread, when an officer notices somebody.
void __fastcall pursuit_raise_detour(uintptr_t state, int32_t raised_to, uintptr_t officer, uint8_t notify) {
    if (never_wanted.load(std::memory_order_relaxed) && crime_state_is_players_safe(state)) {
        return;
    }
    original_pursuit_raise(state, raised_to, officer, notify);
}

void never_wanted_frame(uintptr_t state) {
    sweep_incidents();
    // A status raised before the mode was switched on.
    if (pursuit_bound && *reinterpret_cast<const int32_t*>(state + pursuit_status_offset) > 0) {
        title_function<pursuit_clear_fn>(pursuit_clear_rva)(state, 1);
    }
    // A heat zone that already exists is not touched: the area keeps the description the police
    // hold, and neither answering "not known here" for 0x00C28FD0 (whether an entity stands in a
    // zone that knows it) nor the reset below removed its red star. It goes by the title's rules.
    if (wanted_reset_wait > 0) {
        --wanted_reset_wait;
    } else if (crime_state_dirty(state)) {
        wanted_reset_wait = 15;
        if (!end_state_chase(state)) {
            return; // keep the reference so the next try can find the chase again
        }
        title_function<crime_reset_fn>(crime_reset_rva)(state);
        resets.fetch_add(1, std::memory_order_relaxed);
    }
}

// Title thread, every frame for every crime state.
void __fastcall crime_publish_detour(uintptr_t block, uintptr_t state) {
    const bool hide = hide_identity.load(std::memory_order_relaxed);
    const bool never = never_wanted.load(std::memory_order_relaxed);
    if ((hide || never) && state) {
        __try {
            if (crime_state_is_players(state)) {
                if (hide) {
                    hide_identity_frame(state);
                }
                if (never) {
                    never_wanted_frame(state);
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    original_crime_publish(block, state);
}

// Title thread, whenever a crime has changed someone's score.
void __fastcall crime_set_level_detour(uintptr_t state, uint32_t stamp) {
    const bool hide = hide_identity.load(std::memory_order_relaxed);
    if ((hide || never_wanted.load(std::memory_order_relaxed)) && state) {
        __try {
            if (crime_state_is_players(state) && empty_score(state) && hide) {
                identity_wipes.fetch_add(1, std::memory_order_relaxed);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    original_crime_set_level(state, stamp);
}

// Render thread. False when there is no player crime state to read.
bool read_status(victory_wanted_status* out) {
    __try {
        const uintptr_t player = *reinterpret_cast<const uintptr_t*>(image_base + local_player_info_rva);
        if (!player) {
            return false;
        }
        const uint32_t handle = *reinterpret_cast<const uint32_t*>(player + player_ped_handle_offset);
        const uintptr_t state = title_function<crime_state_fn>(crime_state_rva)(handle);
        if (!state) {
            return false;
        }
        out->level = *reinterpret_cast<const int32_t*>(state + crime_level_offset);
        out->score = *reinterpret_cast<const int32_t*>(state + crime_score_offset);
        const uint32_t chase = *reinterpret_cast<const uint32_t*>(state + crime_incident_offset);
        const int32_t sighting = *reinterpret_cast<const int32_t*>(state + pursuit_status_offset);
        const bool known_here = (*reinterpret_cast<const uint8_t*>(state + crime_known_here_offset) & 0x08) != 0;
        out->police_engaged =
            out->level > 0 || out->score > 0 || !no_incident(chase) || sighting > 0 || known_here ? 1 : 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

bool bind_wanted() {
    if (!signature_matches(crime_state_signature) || !signature_matches(crime_publish_signature) ||
        !signature_matches(crime_set_level_signature) || !signature_matches(crime_reset_signature)) {
        warn("wanted locked: the crime code does not match");
        return false;
    }
    const bool publish = hook(crime_publish_rva, reinterpret_cast<void*>(&crime_publish_detour),
        reinterpret_cast<void**>(&original_crime_publish));
    const bool level = publish && hook(crime_set_level_rva, reinterpret_cast<void*>(&crime_set_level_detour),
        reinterpret_cast<void**>(&original_crime_set_level));
    chase_end_bound = signature_matches(incident_from_ref_signature) && signature_matches(incident_end_signature);
    if (signature_matches(pursuit_raise_signature) && signature_matches(pursuit_clear_signature)) {
        pursuit_bound = hook(pursuit_raise_rva, reinterpret_cast<void*>(&pursuit_raise_detour),
            reinterpret_cast<void**>(&original_pursuit_raise));
    }
    chase_sweep_bound = chase_end_bound && signature_matches(suspect_entity_signature);
    bool commit = false;
    bool deliver = false;
    if (publish && level && signature_matches(crime_commit_signature)) {
        commit = hook(crime_commit_rva, reinterpret_cast<void*>(&crime_commit_detour),
            reinterpret_cast<void**>(&original_crime_commit));
        deliver = signature_matches(crime_deliver_signature) &&
            hook(crime_deliver_rva, reinterpret_cast<void*>(&crime_deliver_detour),
                reinterpret_cast<void**>(&original_crime_deliver));
    }
    const auto state = [](bool ok) { return ok ? "ok" : "MISSING"; };
    log("wanted hooks: publish %s, set level %s, crime commit %s, crime deliver %s, pursuit status %s; chase end %s, "
        "chase sweep %s",
        state(publish), state(level), state(commit), state(deliver), state(pursuit_bound), state(chase_end_bound),
        state(chase_sweep_bound));
    return publish && level;
}

victory_game_result VICTORY_MOD_CALL api_set_wanted_mode(victory_wanted_mode wanted) {
    if (wanted != VICTORY_WANTED_NORMAL && wanted != VICTORY_WANTED_HIDE_IDENTITY && wanted != VICTORY_WANTED_NEVER) {
        return VICTORY_GAME_INVALID_ARGUMENT;
    }
    if (!is_available(VICTORY_GAME_FEATURE_WANTED)) {
        return VICTORY_GAME_UNAVAILABLE;
    }
    const int previous = mode.load(std::memory_order_relaxed);
    if (previous == wanted) {
        return VICTORY_GAME_OK;
    }
    log("wanted mode %d -> %d; %u crimes dropped, %u chases ended, %u resets, %u identity wipes", previous,
        static_cast<int>(wanted), crimes_dropped.load(std::memory_order_relaxed),
        chases_ended.load(std::memory_order_relaxed), resets.load(std::memory_order_relaxed),
        identity_wipes.load(std::memory_order_relaxed));
    // The one being left goes off before the other comes on.
    hide_identity.store(false, std::memory_order_relaxed);
    never_wanted.store(false, std::memory_order_relaxed);
    identity_wipes.store(0, std::memory_order_relaxed);
    crimes_dropped.store(0, std::memory_order_relaxed);
    chases_ended.store(0, std::memory_order_relaxed);
    resets.store(0, std::memory_order_relaxed);
    if (wanted == VICTORY_WANTED_HIDE_IDENTITY) {
        hide_identity.store(true, std::memory_order_relaxed);
    } else if (wanted == VICTORY_WANTED_NEVER) {
        never_wanted.store(true, std::memory_order_relaxed);
    }
    mode.store(wanted, std::memory_order_relaxed);
    return VICTORY_GAME_OK;
}

victory_wanted_mode VICTORY_MOD_CALL api_wanted_mode() {
    return static_cast<victory_wanted_mode>(mode.load(std::memory_order_relaxed));
}

victory_game_result VICTORY_MOD_CALL api_wanted_status(victory_wanted_status* out) {
    if (!out) {
        return VICTORY_GAME_INVALID_ARGUMENT;
    }
    *out = {};
    if (!is_available(VICTORY_GAME_FEATURE_WANTED)) {
        return VICTORY_GAME_UNAVAILABLE;
    }
    out->crimes_dropped = crimes_dropped.load(std::memory_order_relaxed);
    out->chases_ended = chases_ended.load(std::memory_order_relaxed);
    out->identity_wipes = identity_wipes.load(std::memory_order_relaxed);
    return read_status(out) ? VICTORY_GAME_OK : VICTORY_GAME_NO_PLAYER;
}

} // namespace game
