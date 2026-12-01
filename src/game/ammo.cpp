// Unlimited ammo for the local player's own weapons, and its reverse for everybody else's.
//
// A weapon object keeps its counts in 20-byte records at [weapon+0x328] (u16 count at +0x330,
// current record index at +0x338): +0x0C the clip, +0x10 the total. Weapons without the record
// flag (mask 0x02 of +0x11CB) keep the total as an int16 at +0x31A. The title writes them through
// two setters, (weapon, value, record index or -1 for the current one). The hooks below hold the
// counts of the local player's weapons only: a write that would lower one writes the present
// value instead, and one that raises it (reload, pickup, a given weapon) goes through unchanged.
//
// Jam their guns uses the same two hooks the other way round: a write for a weapon that is not the
// local player's becomes 0, so the gun runs dry with its next shot and a reload puts nothing in.
// A gun is only emptied when its count next changes, so everyone gets one last round.
#include "game.h"

namespace game {
namespace {

constexpr uintptr_t weapon_set_clip_rva = 0x00DFA360;   // (weapon*, int clip, int record)
constexpr uintptr_t weapon_set_total_rva = 0x00DFB290;  // (weapon*, int total, int record)
constexpr uintptr_t weapon_flags_offset = 0x11CB;
constexpr uintptr_t weapon_plain_total_offset = 0x31A;
constexpr uintptr_t weapon_records_offset = 0x328;
constexpr uintptr_t weapon_record_count_offset = 0x330;
constexpr uintptr_t weapon_current_record_offset = 0x338;
constexpr uintptr_t weapon_store_offset = 0x348;
constexpr uintptr_t ammo_store_vtable_rva = 0x06396DB0;
constexpr size_t weapon_record_size = 20;
constexpr uintptr_t record_clip_offset = 0x0C;
constexpr uintptr_t record_total_offset = 0x10;

constexpr code_signature weapon_set_clip_signature = {
    weapon_set_clip_rva, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28}};
constexpr code_signature weapon_set_total_signature = {
    weapon_set_total_rva, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x78}};

using weapon_set_fn = uintptr_t(__fastcall*)(uintptr_t weapon, int32_t value, int32_t record);
weapon_set_fn original_weapon_set_clip = nullptr;
weapon_set_fn original_weapon_set_total = nullptr;

std::atomic<bool> unlimited_ammo{false};
std::atomic<uint32_t> ammo_held{0}; // writes that would have lowered one of the player's counts
std::atomic<uint32_t> ammo_seen{0}; // setter calls seen while on (any weapon)
std::atomic<bool> jam_guns{false};
std::atomic<uint32_t> jam_emptied{0}; // writes for somebody else's weapon turned into 0
std::atomic<uint32_t> jam_seen{0};    // setter calls seen while on (any weapon)
std::atomic<uint32_t> jam_unknown{0}; // of those, for weapons with no known holder, left alone
// The player's ped, kept by the render thread for the hooks on the title thread.
std::atomic<uintptr_t> cached_player_ped{0};
float ped_timer = 0.0f;

// Title thread. The present value a setter is about to replace: the clip (total = false) or the
// total of the record the setter would pick. False when the weapon has no such count.
bool weapon_count_now(uintptr_t weapon, int32_t record, bool total, int32_t* out) {
    const bool records = (*reinterpret_cast<const uint8_t*>(weapon + weapon_flags_offset) & 2) != 0;
    if (!records) {
        if (!total) {
            return false; // the clip setter does nothing for these
        }
        *out = *reinterpret_cast<const int16_t*>(weapon + weapon_plain_total_offset);
        return true;
    }
    const uint32_t count = *reinterpret_cast<const uint16_t*>(weapon + weapon_record_count_offset);
    int32_t index = record;
    if (record < 0 || static_cast<uint32_t>(record) >= count) {
        index = *reinterpret_cast<const int32_t*>(weapon + weapon_current_record_offset);
    }
    const uintptr_t list = *reinterpret_cast<const uintptr_t*>(weapon + weapon_records_offset);
    if (index < 0 || static_cast<uint32_t>(index) >= count || !list) {
        return false;
    }
    const uintptr_t entry = list + static_cast<size_t>(index) * weapon_record_size;
    *out = *reinterpret_cast<const int32_t*>(entry + (total ? record_total_offset : record_clip_offset));
    return true;
}

// Title thread, inside the caller's __try. The setters report every change to the weapon's ammo
// store at +0x348 (vtable 0x06396DB0). The store is a part, at +0x10, of an object whose +0x08 is
// the holder: the same ped object the wallet walks (the store's own handlers read it as
// [store - 8]). Weapons nobody's inventory backs have no store. The weapon's +0x340 is no help: it
// is the weapon's own world object, not the ped holding it.
enum class weapon_holder {
    unknown, // no store, or a store that names nobody: a weapon being given, lying about, mounted
    player,
    other,
};

weapon_holder holder_of(uintptr_t weapon) {
    const uintptr_t player = *reinterpret_cast<const uintptr_t*>(image_base + local_player_info_rva);
    const uintptr_t store = *reinterpret_cast<const uintptr_t*>(weapon + weapon_store_offset);
    if (!player || !store || *reinterpret_cast<const uintptr_t*>(store) != image_base + ammo_store_vtable_rva) {
        return weapon_holder::unknown;
    }
    const uintptr_t holder = *reinterpret_cast<const uintptr_t*>(store - 8);
    if (!holder) {
        return weapon_holder::unknown;
    }
    return holder == cached_player_ped.load(std::memory_order_relaxed) || holder == player ? weapon_holder::player
                                                                                          : weapon_holder::other;
}

// The value to hand to the title's setter. Unlimited ammo: the present one when the weapon is the
// local player's and the write would lower the count. Jam their guns: 0 when the weapon is not the
// local player's. Faults let the title's value through.
int32_t held_ammo(uintptr_t weapon, int32_t value, int32_t record, bool total) {
    const bool unlimited = unlimited_ammo.load(std::memory_order_relaxed);
    const bool jam = jam_guns.load(std::memory_order_relaxed);
    if ((!unlimited && !jam) || !weapon) {
        return value;
    }
    if (unlimited) {
        ammo_seen.fetch_add(1, std::memory_order_relaxed);
    }
    if (jam) {
        jam_seen.fetch_add(1, std::memory_order_relaxed);
    }
    __try {
        const weapon_holder holder = holder_of(weapon);
        if (holder != weapon_holder::player) {
            // Jam only a weapon whose store names somebody, and that somebody is not the player.
            // A weapon with no known holder is left alone, as unlimited ammo leaves it: emptying
            // it would take the rounds of a weapon on its way to the player. And only once the
            // player's ped is known: until then the player's own weapon reads as somebody else's.
            if (jam && holder == weapon_holder::other && value > 0 && cached_player_ped.load(std::memory_order_relaxed)) {
                jam_emptied.fetch_add(1, std::memory_order_relaxed);
                return 0;
            }
            if (jam && holder == weapon_holder::unknown) {
                jam_unknown.fetch_add(1, std::memory_order_relaxed);
            }
            return value;
        }
        if (!unlimited) {
            return value;
        }
        int32_t now = 0;
        if (weapon_count_now(weapon, record, total, &now) && value < now) {
            ammo_held.fetch_add(1, std::memory_order_relaxed);
            return now;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return value;
}

uintptr_t __fastcall weapon_set_clip_detour(uintptr_t weapon, int32_t value, int32_t record) {
    return original_weapon_set_clip(weapon, held_ammo(weapon, value, record, false), record);
}

uintptr_t __fastcall weapon_set_total_detour(uintptr_t weapon, int32_t value, int32_t record) {
    return original_weapon_set_total(weapon, held_ammo(weapon, value, record, true), record);
}

} // namespace

bool bind_ammo() {
    if (!signature_matches(weapon_set_clip_signature) || !signature_matches(weapon_set_total_signature)) {
        warn("unlimited ammo locked: the ammo setters do not match at RVA %08llX / %08llX",
            static_cast<unsigned long long>(weapon_set_clip_rva), static_cast<unsigned long long>(weapon_set_total_rva));
        return false;
    }
    const bool clip = hook(weapon_set_clip_rva, reinterpret_cast<void*>(&weapon_set_clip_detour),
        reinterpret_cast<void**>(&original_weapon_set_clip));
    const bool total = clip && hook(weapon_set_total_rva, reinterpret_cast<void*>(&weapon_set_total_detour),
        reinterpret_cast<void**>(&original_weapon_set_total));
    log("unlimited ammo hooks: clip %s, total %s", clip ? "installed" : "FAILED", total ? "installed" : "FAILED");
    return clip && total;
}

// Render thread: keeps the player's ped for weapon_is_players.
void ammo_frame(float delta) {
    if (!unlimited_ammo.load(std::memory_order_relaxed) && !jam_guns.load(std::memory_order_relaxed)) {
        return;
    }
    // Jam must never take the player's weapon for somebody else's, so while it is on the ped is
    // read every frame: a change of character is then seen at once. Unlimited ammo alone can wait
    // a second, since being late only lets a few rounds count down.
    ped_timer -= delta;
    if (ped_timer <= 0.0f || jam_guns.load(std::memory_order_relaxed)) {
        ped_timer = 1.0f;
        cached_player_ped.store(local_player_ped(), std::memory_order_relaxed);
    }
}

victory_game_result VICTORY_MOD_CALL api_set_unlimited_ammo(int enabled) {
    if (!is_available(VICTORY_GAME_FEATURE_UNLIMITED_AMMO)) {
        return VICTORY_GAME_UNAVAILABLE;
    }
    const bool on = enabled != 0;
    if (on && !unlimited_ammo.load(std::memory_order_relaxed)) {
        ammo_held.store(0, std::memory_order_relaxed);
        ammo_seen.store(0, std::memory_order_relaxed);
        ped_timer = 0.0f;
    }
    if (unlimited_ammo.exchange(on, std::memory_order_relaxed) != on) {
        log("unlimited ammo %s", on ? "on" : "off");
    }
    return VICTORY_GAME_OK;
}

int VICTORY_MOD_CALL api_unlimited_ammo() {
    return unlimited_ammo.load(std::memory_order_relaxed) ? 1 : 0;
}

void VICTORY_MOD_CALL api_unlimited_ammo_counters(victory_counters* out) {
    if (out) {
        out->acted = ammo_held.load(std::memory_order_relaxed);
        out->seen = ammo_seen.load(std::memory_order_relaxed);
    }
}

victory_game_result VICTORY_MOD_CALL api_set_jam_guns(int enabled) {
    if (!is_available(VICTORY_GAME_FEATURE_UNLIMITED_AMMO)) {
        return VICTORY_GAME_UNAVAILABLE;
    }
    const bool on = enabled != 0;
    if (on && !jam_guns.load(std::memory_order_relaxed)) {
        jam_emptied.store(0, std::memory_order_relaxed);
        jam_seen.store(0, std::memory_order_relaxed);
        jam_unknown.store(0, std::memory_order_relaxed);
        ped_timer = 0.0f;
        if (!unlimited_ammo.load(std::memory_order_relaxed)) {
            // Nobody kept the ped current while both switches were off (a load or a change of
            // character may have replaced it). Nothing is emptied until the next frame reads it.
            cached_player_ped.store(0, std::memory_order_relaxed);
        }
    }
    if (jam_guns.exchange(on, std::memory_order_relaxed) != on) {
        if (on) {
            log("jam their guns on");
        } else {
            log("jam their guns off; %u ammo writes seen, %u emptied, %u for weapons with no known holder left alone",
                jam_seen.load(std::memory_order_relaxed), jam_emptied.load(std::memory_order_relaxed),
                jam_unknown.load(std::memory_order_relaxed));
        }
    }
    return VICTORY_GAME_OK;
}

int VICTORY_MOD_CALL api_jam_guns() {
    return jam_guns.load(std::memory_order_relaxed) ? 1 : 0;
}

void VICTORY_MOD_CALL api_jam_guns_counters(victory_counters* out) {
    if (out) {
        out->acted = jam_emptied.load(std::memory_order_relaxed);
        out->seen = jam_seen.load(std::memory_order_relaxed);
    }
}

} // namespace game
