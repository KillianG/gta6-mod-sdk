// God mode for the local player.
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

void __fastcall ped_damage_event_detour(uintptr_t event, uintptr_t victim, uintptr_t arg3, uintptr_t result,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7, uintptr_t arg8, uintptr_t arg9) {
    if (god_mode_blocks(victim)) {
        return; // the whole event is dropped: no health change, no "killed" bit in result
    }
    original_ped_damage_event(event, victim, arg3, result, arg5, arg6, arg7, arg8, arg9);
}

// Only reached when the outer hook is missing (or let the event through for another ped).
void __fastcall ped_damage_detour(uintptr_t context, uintptr_t entity, float damage, uintptr_t result,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7, uintptr_t arg8, uintptr_t arg9) {
    if (!event_hooked && god_mode_blocks(entity)) {
        return; // result is left as the caller filled it: no damage, no "killed" bit
    }
    original_ped_damage(context, entity, damage, result, arg5, arg6, arg7, arg8, arg9);
}

} // namespace

bool bind_god_mode() {
    event_hooked = signature_matches(ped_damage_event_signature) &&
        hook(ped_damage_event_rva, reinterpret_cast<void*>(&ped_damage_event_detour),
            reinterpret_cast<void**>(&original_ped_damage_event));
    const bool inner = signature_matches(ped_damage_signature) &&
        hook(ped_damage_rva, reinterpret_cast<void*>(&ped_damage_detour), reinterpret_cast<void**>(&original_ped_damage));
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

} // namespace game
