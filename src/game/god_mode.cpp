// God mode for the local player, and one punch: a hit the player lands is lethal.
//
// Ped damage entry point (RVA 026D4660): reads the health (0x14062DE50), subtracts the damage,
// sets the "killed" bit 0x04 of result+0x08 when health reaches 0 (or when result+0x08 has the
// forced-kill bit 0x40), then writes it through set_health 0x14191D9B0. Health itself is stored
// encrypted (3 entries of 0x44 bytes, rotate/xor per field), so the damage call is blocked for the
// local player entity instead of rewriting the value.
//
// Its only caller, the ped damage event handler (RVA 026D22A0, called once from the thunk
// 0161DAD0): (event, victim = [event+0x20], r8, result, event+0x10, event+0x18, 3 more stack
// values). Besides the call above it has three other paths that write health directly
// (0x14191D850 at 026D3384, 026D376F, 026D395B), so this is the hook that blocks every kind of
// damage. The victim is the same object the inner function receives as its entity (both read its
// handle at +0x9C).
//
// One punch uses both hooks. The event keeps the ped handle of whoever is behind the hit at +0x60
// (0x0191D850 resolves it from there too). When that is the local player and the victim is
// somebody else, the hit is made lethal on both ways the handler writes health: the inner damage
// call gets a damage no health survives (a punch goes this way), and the direct write through
// 0x0191D850 (context, entity, the new health, ...), which ends in set_health, writes 0 (a bullet
// goes this way).
#include "game.h"

namespace game {
namespace {

constexpr uintptr_t ped_damage_rva = 0x026D4660;
constexpr uintptr_t ped_damage_event_rva = 0x026D22A0;
// Both start with the same register pushes; the RVA is what pins them to this build.
constexpr code_signature ped_damage_signature = {
    ped_damage_rva, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53}};
constexpr code_signature ped_damage_event_signature = {
    ped_damage_event_rva, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53}};

// (context, entity, damage, result, then 5 stack arguments the title reads at rsp+0x28..0x48).
using ped_damage_fn = void(__fastcall*)(uintptr_t context, uintptr_t entity, float damage, uintptr_t result,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7, uintptr_t arg8, uintptr_t arg9);
// (event, victim, r8, result, then the 5 stack values the thunk stores at rsp+0x20..0x40). No float
// register arguments: the thunk only uses xmm0/xmm1 to copy event fields onto the stack.
using ped_damage_event_fn = void(__fastcall*)(uintptr_t event, uintptr_t victim, uintptr_t arg3, uintptr_t result,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7, uintptr_t arg8, uintptr_t arg9);

bool event_hooked = false; // outer hook in place (covers every path); the inner one is a fallback
std::atomic<bool> god_mode{false};
std::atomic<uint32_t> damage_blocked{0};
std::atomic<uint32_t> damage_seen{0};
ped_damage_fn original_ped_damage = nullptr;
ped_damage_event_fn original_ped_damage_event = nullptr;

// The direct health write of the event handler: (context, entity, float health, r9, 3 stack values).
constexpr uintptr_t ped_health_write_rva = 0x0191D850;
constexpr code_signature ped_health_write_signature = {
    ped_health_write_rva, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48}};
using ped_health_write_fn = void(__fastcall*)(uintptr_t context, uintptr_t entity, float health, uintptr_t arg4,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7);
ped_health_write_fn original_ped_health_write = nullptr;
bool health_write_hooked = false;
bool inner_hooked = false;
std::atomic<bool> one_punch{false};
std::atomic<uint32_t> punch_lethal_hits{0};
std::atomic<uint32_t> punch_seen{0};
// A hit that writes no health at all (body armour takes it) is finished off after the event with
// the title's set_health (entity, health, 0), the routine the direct write itself ends in.
constexpr uintptr_t set_health_rva = 0x0191D9B0;
constexpr code_signature set_health_signature = {
    set_health_rva, {0x56, 0x53, 0x48, 0x83, 0xEC, 0x38, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x20}};
using set_health_fn = void(__fastcall*)(uintptr_t entity, float health, int32_t flag);
bool set_health_bound = false;
std::atomic<uint32_t> punch_forced{0};   // hits finished off that way
thread_local bool punch_wrote = false;   // a health write was made lethal during this event
thread_local bool punch_lethal = false;   // set around the event the player is behind
constexpr float punch_damage = 1000000.0f;
constexpr uintptr_t event_attacker_offset = 0x60; // uint32 ped handle

// True when the event is a hit on somebody else that the local player is behind.
bool punch_is_players(uintptr_t event, uintptr_t victim) {
    __try {
        const uintptr_t player = *reinterpret_cast<const uintptr_t*>(image_base + local_player_info_rva);
        if (!event || !victim || !player || is_local_player(victim)) {
            return false;
        }
        const uint32_t handle = *reinterpret_cast<const uint32_t*>(player + player_ped_handle_offset);
        return handle != 0 && *reinterpret_cast<const uint32_t*>(event + event_attacker_offset) == handle;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return false;
}

// Returns true when the damage must be dropped. Faults (a victim we cannot read) let it through.
// Runs on whatever thread applies damage.
bool god_mode_blocks(uintptr_t victim) {
    if (!god_mode.load(std::memory_order_relaxed)) {
        return false;
    }
    damage_seen.fetch_add(1, std::memory_order_relaxed);
    bool player = false;
    __try {
        player = is_local_player(victim);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (player) {
        damage_blocked.fetch_add(1, std::memory_order_relaxed);
    }
    return player;
}

// The event wrote no health: the hit was taken by something else, body armour as far as seen.
void punch_finish(uintptr_t victim) {
    if (!set_health_bound) {
        return;
    }
    __try {
        title_function<set_health_fn>(set_health_rva)(victim, 0.0f, 0);
        punch_lethal_hits.fetch_add(1, std::memory_order_relaxed);
        punch_forced.fetch_add(1, std::memory_order_relaxed);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void __fastcall ped_damage_event_detour(uintptr_t event, uintptr_t victim, uintptr_t arg3, uintptr_t result,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7, uintptr_t arg8, uintptr_t arg9) {
    if (god_mode_blocks(victim)) {
        return; // the whole event is dropped: no health change, no "killed" bit in result
    }
    if (one_punch.load(std::memory_order_relaxed)) {
        punch_seen.fetch_add(1, std::memory_order_relaxed);
        if (punch_is_players(event, victim)) {
            punch_lethal = true;
            punch_wrote = false;
            original_ped_damage_event(event, victim, arg3, result, arg5, arg6, arg7, arg8, arg9);
            punch_lethal = false;
            if (!punch_wrote) {
                punch_finish(victim);
            }
            return;
        }
    }
    original_ped_damage_event(event, victim, arg3, result, arg5, arg6, arg7, arg8, arg9);
}

// Only reached when the outer hook is missing (or let the event through for another ped).
void __fastcall ped_damage_detour(uintptr_t context, uintptr_t entity, float damage, uintptr_t result,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7, uintptr_t arg8, uintptr_t arg9) {
    if (!event_hooked && god_mode_blocks(entity)) {
        return; // result is left as the caller filled it: no damage, no "killed" bit
    }
    if (punch_lethal) {
        punch_lethal_hits.fetch_add(1, std::memory_order_relaxed);
        punch_wrote = true;
        damage = punch_damage;
    }
    original_ped_damage(context, entity, damage, result, arg5, arg6, arg7, arg8, arg9);
}

// The handler's direct health writes, for an event the player is behind.
void __fastcall ped_health_write_detour(uintptr_t context, uintptr_t entity, float health, uintptr_t arg4,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7) {
    if (punch_lethal) {
        punch_lethal_hits.fetch_add(1, std::memory_order_relaxed);
        punch_wrote = true;
        health = 0.0f;
    }
    original_ped_health_write(context, entity, health, arg4, arg5, arg6, arg7);
}

} // namespace

bool bind_god_mode() {
    event_hooked = signature_matches(ped_damage_event_signature) &&
        hook(ped_damage_event_rva, reinterpret_cast<void*>(&ped_damage_event_detour),
            reinterpret_cast<void**>(&original_ped_damage_event));
    const bool inner = signature_matches(ped_damage_signature) &&
        hook(ped_damage_rva, reinterpret_cast<void*>(&ped_damage_detour), reinterpret_cast<void**>(&original_ped_damage));
    inner_hooked = inner;
    health_write_hooked = signature_matches(ped_health_write_signature) &&
        hook(ped_health_write_rva, reinterpret_cast<void*>(&ped_health_write_detour),
            reinterpret_cast<void**>(&original_ped_health_write));
    set_health_bound = signature_matches(set_health_signature);
    log("one punch: direct health write %s, set_health %s", health_write_hooked ? "hooked" : "UNAVAILABLE",
        set_health_bound ? "matches" : "DOES NOT MATCH");
    log("god mode hooks: damage event %s, damage %s", event_hooked ? "installed" : "UNAVAILABLE",
        inner ? "installed" : "UNAVAILABLE");
    return event_hooked || inner;
}

victory_game_result VICTORY_MOD_CALL api_set_god_mode(int enabled) {
    if (!is_available(VICTORY_GAME_FEATURE_GOD_MODE)) {
        return VICTORY_GAME_UNAVAILABLE;
    }
    const bool on = enabled != 0;
    if (god_mode.exchange(on, std::memory_order_relaxed) != on) {
        log("god mode %s (%u of %u hits blocked so far)", on ? "on" : "off",
            damage_blocked.load(std::memory_order_relaxed), damage_seen.load(std::memory_order_relaxed));
    }
    return VICTORY_GAME_OK;
}

int VICTORY_MOD_CALL api_god_mode() {
    return god_mode.load(std::memory_order_relaxed) ? 1 : 0;
}

void VICTORY_MOD_CALL api_god_mode_counters(victory_counters* out) {
    if (out) {
        out->acted = damage_blocked.load(std::memory_order_relaxed);
        out->seen = damage_seen.load(std::memory_order_relaxed);
    }
}

victory_game_result VICTORY_MOD_CALL api_set_one_punch(int enabled) {
    // The event says who is behind the hit; the two writes take the damage. All three are needed.
    if (!is_available(VICTORY_GAME_FEATURE_GOD_MODE) || !event_hooked || !inner_hooked || !health_write_hooked) {
        return VICTORY_GAME_UNAVAILABLE;
    }
    const bool on = enabled != 0;
    if (one_punch.exchange(on, std::memory_order_relaxed) != on) {
        if (on) {
            punch_lethal_hits.store(0, std::memory_order_relaxed);
            punch_seen.store(0, std::memory_order_relaxed);
            punch_forced.store(0, std::memory_order_relaxed);
            log("one punch on");
        } else {
            log("one punch off; %u lethal hits of %u damage events, %u of them finished off after an event that wrote no health",
                punch_lethal_hits.load(std::memory_order_relaxed), punch_seen.load(std::memory_order_relaxed),
                punch_forced.load(std::memory_order_relaxed));
        }
    }
    return VICTORY_GAME_OK;
}

int VICTORY_MOD_CALL api_one_punch() {
    return one_punch.load(std::memory_order_relaxed) ? 1 : 0;
}

void VICTORY_MOD_CALL api_one_punch_counters(victory_counters* out) {
    if (out) {
        out->acted = punch_lethal_hits.load(std::memory_order_relaxed);
        out->seen = punch_seen.load(std::memory_order_relaxed);
    }
}

} // namespace game
