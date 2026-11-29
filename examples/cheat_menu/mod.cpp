#include <victory_mod_sdk.h>

#include "vehicle_names.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <cstring>

namespace {

// ---------------------------------------------------------------------------
// Title build 6AF783D4 bindings. See docs/build-6AF783D4.md ("Wallet").
// ---------------------------------------------------------------------------

constexpr size_t expected_image_size = 0x0B06D000;

constexpr uintptr_t world_hour_rva = 0x0AB5CDD0;
constexpr uintptr_t world_minute_rva = 0x0AB5CDD4;

// Pointer to the local player's info object; +0x9C holds the player ped's entity handle.
constexpr uintptr_t local_player_info_rva = 0x0AB56E38;
constexpr uintptr_t player_ped_handle_offset = 0x9C;

// Money is an inventory item (type hash below) held in a per-currency container on the ped.
// Its int64 quantity is the balance. Item layout: +0x18 quantity, +0x38 -> item definition
// whose +0x08 is the type hash.
constexpr uint32_t money_item_hash = 0x7C407083;
constexpr uint32_t cash_currency_hash = 0x96F2DE61;
constexpr uintptr_t item_quantity_offset = 0x18;
constexpr uintptr_t item_definition_offset = 0x38;
constexpr uintptr_t definition_hash_offset = 0x08;

// Game functions (RVAs). All are read-only queries.
constexpr uintptr_t entity_from_handle_rva = 0x050AB0D0;    // entity* (uint32 handle)
constexpr uintptr_t local_bank_rva = 0x00B7C910;            // int64 () - two account currencies
constexpr uintptr_t local_stash_rva = 0x00B7C990;           // int64 ()
constexpr uintptr_t local_cash_rva = 0x00B7C9E0;            // int64 ()
constexpr uintptr_t local_total_rva = 0x00B7CA30;           // int64 ()
constexpr uintptr_t inventory_ready_rva = 0x00129270;       // uint32 (uint32 ped[+0x0C], uint64 ped[+0x10])
constexpr uintptr_t currency_definition_rva = 0x03338D40;   // void* (uint32 currency hash)
constexpr uintptr_t inventory_for_each_rva = 0x02EB7360;    // void (ped, currency definition, callback*)
constexpr uintptr_t item_lookup_rva = 0x02EB6CA0;           // item* (item**, uint16 count, uint32 type, uint32 variant)
constexpr uintptr_t callback_copy16_rva = 0x008D04C0;       // inplace-callback copy (16-byte payload)
constexpr uintptr_t callback_noop_rva = 0x00004380;         // inplace-callback destroy (ret)
// Posts the HUD's "wallet updated" message (lock-free pool + MPSC queue). The title's own
// wallet-changed handler (00B7C840) calls it with the four local balances above.
constexpr uintptr_t wallet_hud_update_rva = 0x00B7CA60;     // void (int64 total, cash, stash, bank)

// The local player info object above is also the player's physical entity. Its matrix at +0x40
// (rows of 16 bytes) is sector-encoded: the position row at +0x70 holds float local x, y, z and
// int16 sector x, y; world = local + sector * 32. A direct write only moves the entity (the map
// arrow); the character controller (entity+0x38) keeps its own sector-encoded matrix at +0x50
// (position row +0x80) and the physics capsule's world-space position at +0x90. Writing all three
// at once is a full teleport; the title streams the destination and lands the player.
constexpr uintptr_t entity_matrix_offset = 0x40;
constexpr uintptr_t entity_position_offset = 0x70;
constexpr uintptr_t entity_controller_offset = 0x38;
constexpr uintptr_t controller_matrix_offset = 0x50;
constexpr uintptr_t controller_position_offset = 0x80;
constexpr uintptr_t controller_capsule_offset = 0x90;
constexpr float sector_size = 32.0f;
// Map waypoint: float x, y and the ground z under it; (0, 0) when none was ever placed.
constexpr uintptr_t waypoint_rva = 0x076CFCE0;
constexpr float teleport_height = 1.0f;

// Vehicles. The vehicle pool (image+0xABBE7D0 -> pool: +0x00 items, +0x08 item size, +0x0C capacity)
// holds 0x100-byte entities laid out like the player: +0x20 model info, +0x40 sector-encoded matrix.
// Vehicle model infos have the vtable below; +0x5C is the registry model id (tag 0x0B | 22-bit
// index) that creation descriptors use. (+0x58 is the asset/streaming id, tag 0x01: not a model id.)
// The title creates vehicles from a creation descriptor: +0x630 model id, +0x634 spawn type,
// +0x650 world matrix (rows of 16 bytes, position row at +0x680). create(desc) returns the vehicle,
// then register(manager, vehicle, desc, -1) queues it into the world and keeps the desc pointer.
constexpr uintptr_t vehicle_pool_rva = 0x0ABBE7D0;
constexpr uintptr_t vehicle_model_info_vtable_rva = 0x063E5DE0;
// Low-detail "dummy" vehicle class: its model may only have its simplified assets resident.
constexpr uintptr_t dummy_vehicle_vtable_rva = 0x066C7160;
constexpr uintptr_t entity_model_info_offset = 0x20;
constexpr uintptr_t model_info_id_offset = 0x5C;
constexpr uintptr_t model_info_type_offset = 0x1DC;
constexpr uintptr_t model_info_name_hash_offset = 0x118; // joaat(model name), key of vehicle_names
// Model registry (0x144E929D0): validity bitmap pointer, model info table pointer, entry stride.
constexpr uintptr_t model_bitmap_rva = 0x076D5CC0;
constexpr uintptr_t model_table_rva = 0x076D5C98;
constexpr uintptr_t model_stride_rva = 0x076D5CA0;
constexpr uintptr_t vehicle_create_rva = 0x02363CB0;     // vehicle* (desc*)
constexpr uintptr_t vehicle_register_rva = 0x00A7E7E0;   // bool (manager*, vehicle*, desc*, int slot)
constexpr uintptr_t vehicle_manager_rva = 0x099AAD30;    // manager* global used by the title's spawner
constexpr uintptr_t frame_tick_rva = 0x03D816C0;         // void (): per-frame player transform sync
constexpr size_t descriptor_size = 0x800;
constexpr uintptr_t descriptor_model_offset = 0x630;
constexpr uintptr_t descriptor_matrix_offset = 0x650;
constexpr uint32_t parked_request_type = 12; // creation request +0x634 for parked (empty) vehicles
constexpr float spawn_distance = 8.0f;
constexpr float spawn_clearance = 5.0f; // never drop a vehicle within this of a recent spawn (overlap asserts)
// Off: create + register never inserts the vehicle into the world, and the title crashes a little
// later. While off, the row is hidden and no vehicle hook is installed.
constexpr bool vehicle_spawn_enabled = false;

// God mode. Ped damage entry point (RVA 026D4660): reads the health (0x14062DE50), subtracts the
// damage, sets the "killed" bit 0x04 of result+0x08 when health reaches 0 (or when result+0x08
// has the forced-kill bit 0x40), then writes it through set_health 0x14191D9B0. Health itself is
// stored encrypted (3 entries of 0x44 bytes, rotate/xor per field), so we block the damage call
// for the local player entity instead of rewriting the value.
constexpr uintptr_t ped_damage_rva = 0x026D4660;
// Its only caller, the ped damage event handler (RVA 026D22A0, called once from the thunk 0161DAD0):
// (event, victim = [event+0x20], r8, result, event+0x10, event+0x18, 3 more stack values). Besides
// the two calls above it has three other paths that write health directly (0x14191D850 at
// 026D3384, 026D376F, 026D395B), so this is the hook that blocks every kind of damage. The victim
// is the same object the inner function receives as its entity (both read its handle at +0x9C).
constexpr uintptr_t ped_damage_event_rva = 0x026D22A0;

struct code_signature {
    uintptr_t rva;
    std::array<uint8_t, 12> bytes;
};

// Both start with the same register pushes; the RVA is what pins them to this build.
constexpr code_signature ped_damage_signature = {
    ped_damage_rva, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53}};
constexpr code_signature ped_damage_event_signature = {
    ped_damage_event_rva, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53}};

// First bytes of every function called above, read from game_scarlett_master.exe.
// RIP-relative displacements are position independent, so these match in memory.
// Hook targets and spawn calls, validated separately so money keeps working if these drift.
constexpr std::array<code_signature, 3> vehicle_signatures = {{
    {vehicle_create_rva, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0xE8, 0xD3, 0xFF, 0xFF}},
    {vehicle_register_rva, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x4C, 0x89, 0xC3, 0x48, 0x89}},
    {frame_tick_rva, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x35, 0x82, 0x59}},
}};

constexpr std::array<code_signature, 12> signatures = {{
    {wallet_hud_update_rva, {0x48, 0x83, 0xEC, 0x48, 0x48, 0x8D, 0x44, 0x24, 0x40, 0x4C, 0x8D, 0x5C}},
    {entity_from_handle_rva, {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x17, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0}},
    {local_bank_rva, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x1D, 0xA5, 0xFD, 0x09, 0x48}},
    {local_stash_rva, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x9D, 0xA4, 0xFD, 0x09, 0x48}},
    {local_cash_rva, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x4D, 0xA4, 0xFD, 0x09, 0x48}},
    {local_total_rva, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0xFD, 0xA3, 0xFD, 0x09, 0x48}},
    {inventory_ready_rva, {0x48, 0x89, 0xD0, 0x48, 0x85, 0xD2, 0x74, 0x0A, 0x89, 0xCA, 0x48, 0x89}},
    {currency_definition_rva, {0x56, 0x48, 0x8B, 0x05, 0x58, 0xE8, 0x87, 0x07, 0x48, 0x85, 0xC0, 0x74}},
    {inventory_for_each_rva, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xF8, 0x00, 0x00, 0x00}},
    {item_lookup_rva, {0x56, 0x57, 0x66, 0x85, 0xD2, 0x74, 0x6D, 0x0F, 0xB7, 0xD2, 0xC1, 0xE2}},
    {callback_copy16_rva, {0x48, 0x85, 0xC9, 0x74, 0x08, 0xC5, 0xF8, 0x10, 0x02, 0xC5, 0xF8, 0x11}},
    {callback_noop_rva, {0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}},
}};

using entity_from_handle_fn = uintptr_t(__fastcall*)(uint32_t handle);
using balance_fn = int64_t(__fastcall*)();
using inventory_ready_fn = uint32_t(__fastcall*)(uint32_t id, uint64_t storage);
using currency_definition_fn = void*(__fastcall*)(uint32_t currency_hash);
using inventory_for_each_fn = void(__fastcall*)(uintptr_t owner, void* currency_definition, void* callback);
using item_lookup_fn = uintptr_t(__fastcall*)(uintptr_t items, uint16_t count, uint32_t type_hash, uint32_t variant);
using wallet_hud_update_fn = void(__fastcall*)(int64_t total, int64_t cash, int64_t stash, int64_t bank);
using vehicle_create_fn = uintptr_t(__fastcall*)(void* descriptor);
using vehicle_register_fn = uint8_t(__fastcall*)(void* manager, uintptr_t vehicle, void* descriptor, int32_t slot);
using frame_tick_fn = void(__fastcall*)();
// (context, entity, damage, result, then 5 stack arguments the title reads at rsp+0x28..0x48).
using ped_damage_fn = void(__fastcall*)(uintptr_t context, uintptr_t entity, float damage, uintptr_t result,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7, uintptr_t arg8, uintptr_t arg9);
// (event, victim, r8, result, then the 5 stack values the thunk stores at rsp+0x20..0x40). No float
// register arguments: the thunk only uses xmm0/xmm1 to copy event fields onto the stack.
using ped_damage_event_fn = void(__fastcall*)(uintptr_t event, uintptr_t victim, uintptr_t arg3, uintptr_t result,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7, uintptr_t arg8, uintptr_t arg9);

// The title's inplace callback object: a 0x50-byte buffer whose payload starts at the first
// 16-byte boundary, followed by invoke/copy/destroy pointers. invoke(payload, element, variant)
// returns nonzero to continue iterating.
#pragma warning(push)
#pragma warning(disable : 4324) // padded to its 16-byte alignment on purpose
struct alignas(16) game_callback {
    void* payload[10];
    void* invoke;
    void* copy;
    void* destroy;
};
#pragma warning(pop)
static_assert(offsetof(game_callback, invoke) == 0x50);
static_assert(offsetof(game_callback, destroy) == 0x60);

struct money_scan {
    item_lookup_fn lookup;
    uint32_t count;
    std::array<uintptr_t, 8> items;
};

constexpr int64_t max_cash = 2000000000LL; // stay clear of any 32-bit HUD arithmetic
constexpr int money_step_small = 1000;
constexpr int money_step_large = 100000;
constexpr int money_amount_max = 1000000000;

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------

const victory_mod_host_api* host_api = nullptr;
uintptr_t image_base = 0;
bool image_checked = false;
bool image_supported = false;
bool money_bound = false;
bool money_faulted = false;
bool world_clock_bound = false;
float bind_retry_timer = 0.0f;

bool menu_open = false;
size_t selected_item = 0;
int world_hour = 12;
int money_amount = 10000;

struct world_position {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};
world_position player_position;
bool player_position_valid = false;

struct balances {
    bool valid = false;
    int64_t cash = 0;
    int64_t bank = 0;
    int64_t stash = 0;
};
balances wallet;
float wallet_refresh_timer = 0.0f;

enum class tone { info, good, bad };
char status[200] = "Waiting for the title image";
tone status_tone = tone::info;
float status_age = 0.0f;

float repeat_timer = 0.0f;
int repeat_direction = 0;

// Vehicle spawning state. Spawns run on the title's update thread inside the frame-tick hook.
struct loaded_model {
    uintptr_t info;
    uint32_t id;
    uint32_t type;
    const char* name; // nullptr when the title has no display name for it
};

const char* vehicle_display_name(uint32_t hash) {
    const vehicle_name* begin = std::begin(vehicle_names);
    const vehicle_name* end = std::end(vehicle_names);
    const vehicle_name* it = std::lower_bound(begin, end, hash,
        [](const vehicle_name& entry, uint32_t key) { return entry.hash < key; });
    return it != end && it->hash == hash ? it->text : nullptr;
}
std::array<loaded_model, 64> loaded_models{};
size_t loaded_model_count = 0;
size_t selected_model = 0;
float models_refresh_timer = 0.0f;

bool vehicles_bound = false;
int spawn_faults = 0;
vehicle_create_fn original_vehicle_create = nullptr;
frame_tick_fn original_frame_tick = nullptr;
// Per-model cache of genuine parked-car requests (type 12): spawning model X reuses the title's own
// descriptor for X, so nothing sized for another model leaks in. Guarded by template_lock.
struct model_template {
    uint32_t model_id; // 0 = unused slot
    uint8_t bytes[descriptor_size]; // copied into an aligned spawn buffer before use
    // Deep copies of the request's heap arrays (the originals are freed once the title used them):
    // +0xCC count / +0xD0 pointer to 4-byte entries, +0x144 count / +0x148 pointer to 8-byte entries.
    uint32_t array_d0[256];
    uint64_t array_148[512];
};
std::array<model_template, 96> model_templates{};
size_t model_template_count = 0;
std::atomic<bool> template_ready{false};
std::array<std::atomic<uint32_t>, 32> request_type_counts{}; // creation requests seen, by +0x634 type
// register() keeps a pointer to the descriptor, so each spawn gets its own long-lived buffer.
struct alignas(16) descriptor_buffer {
    uint8_t bytes[descriptor_size];
};
std::array<descriptor_buffer, 16> spawn_descriptors{};
size_t next_descriptor = 0;
std::atomic<bool> spawn_pending{false};
std::atomic<uint32_t> spawn_model_id{0};
std::atomic<int> spawn_result{0}; // 0 idle, 1 spawned, 2 refused, 3 fault, 4 no player, 5 spot taken
std::atomic<uintptr_t> spawned_vehicle{0};
thread_local bool inside_our_spawn = false;
// Spots of recent spawns (title thread only) and the last placement diagnostic.
std::array<world_position, 8> recent_spawns{};
size_t recent_spawn_count = 0;
size_t next_recent_spawn = 0;
std::atomic<bool> spawned_at_valid{false};
world_position spawned_at{};
world_position spawn_target{};

bool god_mode_bound = false;
bool god_event_hooked = false; // outer hook in place (covers every path); the inner one is a fallback
std::atomic<bool> god_mode{false};
std::atomic<uint32_t> damage_blocked{0};
// Test diagnostics: every damage event seen while god mode is on, and the last victim that did not
// match the player (if hits keep landing with 0 blocked, this tells whether the match is wrong).
std::atomic<uint32_t> damage_seen{0};
std::atomic<uintptr_t> last_other_victim{0};
std::atomic<uint32_t> last_other_handle{0};
ped_damage_fn original_ped_damage = nullptr;
ped_damage_event_fn original_ped_damage_event = nullptr;

// Each row runs its action on Enter; rows with a value change it with Left/Right.
enum class action {
    teleport,
    god_mode,
    add_money,
    spawn_vehicle,
    set_world_time,
};

struct menu_item {
    const char* label;
    action invoke;
    bool adjustable;
};

enum item_index : size_t {
    idx_teleport,
    idx_god,
    idx_money,
    idx_spawn,
    idx_time,
    idx_count,
};

constexpr std::array<menu_item, idx_count> items = {{
    {"Teleport to waypoint", action::teleport, false},
    {"God mode", action::god_mode, false},
    {"Add money", action::add_money, true},
    {"Spawn vehicle", action::spawn_vehicle, true},
    {"Set time", action::set_world_time, true},
}};

bool row_visible(size_t index) {
    return index != idx_spawn || vehicle_spawn_enabled;
}

size_t visible_row_count() {
    size_t count = 0;
    for (size_t index = 0; index < items.size(); ++index) {
        count += row_visible(index) ? 1 : 0;
    }
    return count;
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

template <typename T>
T title_function(uintptr_t rva) {
    return reinterpret_cast<T>(image_base + rva);
}

bool frame_has_input(const victory_mod_frame* frame) {
    constexpr size_t required = offsetof(victory_mod_frame, key_pressed) + sizeof(frame->key_pressed);
    return frame->struct_size >= required && frame->key_down && frame->key_pressed;
}

void draw_text(const victory_mod_frame* frame, float x, float y, float size, uint32_t color, const char* text) {
    frame->draw_text(x + 2.0f, y + 2.0f, size, 0x000000D8, text);
    frame->draw_text(x, y, size, color, text);
}

void set_status(tone kind, const char* format, ...) {
    va_list args;
    va_start(args, format);
    std::vsnprintf(status, sizeof(status), format, args);
    va_end(args);
    status_tone = kind;
    status_age = 0.0f;
    if (host_api) {
        host_api->log(kind == tone::bad ? VICTORY_MOD_LOG_WARNING : VICTORY_MOD_LOG_INFO, status);
    }
}

void log_line(const char* format, ...) {
    if (!host_api) {
        return;
    }
    char line[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    host_api->log(VICTORY_MOD_LOG_INFO, line);
}

// "$1,234,567" (or "-$1,234").
void format_money(char* out, size_t size, int64_t value) {
    char digits[32];
    const bool negative = value < 0;
    const uint64_t magnitude = negative ? 0ULL - static_cast<uint64_t>(value) : static_cast<uint64_t>(value);
    std::snprintf(digits, sizeof(digits), "%llu", static_cast<unsigned long long>(magnitude));
    const size_t length = std::strlen(digits);
    char grouped[48];
    size_t cursor = 0;
    for (size_t i = 0; i < length; ++i) {
        if (i != 0 && (length - i) % 3 == 0) {
            grouped[cursor++] = ',';
        }
        grouped[cursor++] = digits[i];
    }
    grouped[cursor] = '\0';
    std::snprintf(out, size, "%s$%s", negative ? "-" : "", grouped);
}

bool plausible_balance(int64_t value) {
    return value >= 0 && value <= 1000000000000LL;
}

// ---------------------------------------------------------------------------
// Guarded calls into title code. Functions using __try hold no C++ objects.
// ---------------------------------------------------------------------------

bool guarded_balance(uintptr_t rva, int64_t* out) {
    __try {
        *out = title_function<balance_fn>(rva)();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool guarded_wallet_hud_update(int64_t total, int64_t cash, int64_t stash, int64_t bank) {
    __try {
        title_function<wallet_hud_update_fn>(wallet_hud_update_rva)(total, cash, stash, bank);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool guarded_entity(uint32_t handle, uintptr_t* out) {
    __try {
        *out = title_function<entity_from_handle_fn>(entity_from_handle_rva)(handle);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint32_t __fastcall collect_money_item(void* payload, uintptr_t element, uint32_t variant) {
    auto* scan = *static_cast<money_scan**>(payload);
    const uintptr_t list = *reinterpret_cast<const uintptr_t*>(element + 0x08);
    const uint16_t count = *reinterpret_cast<const uint16_t*>(element + 0x10);
    const uintptr_t item = scan->lookup(list, count, money_item_hash, variant);
    if (item && scan->count < scan->items.size()) {
        scan->items[scan->count++] = item;
    }
    return 1;
}

// Mirrors the title's balance getter (RVA 00B1EF00) but collects the item pointers it would sum.
// Returns 0 on success, 1 if the inventory is not ready, 2 if the currency is unknown, 3 on fault.
int guarded_collect_money(uintptr_t ped, uint32_t currency, money_scan* scan) {
    __try {
        const uint32_t id = *reinterpret_cast<const uint32_t*>(ped + 0x0C);
        const uint64_t storage = *reinterpret_cast<const uint64_t*>(ped + 0x10);
        if (!title_function<inventory_ready_fn>(inventory_ready_rva)(id, storage)) {
            return 1;
        }
        void* definition = title_function<currency_definition_fn>(currency_definition_rva)(currency);
        if (!definition) {
            return 2;
        }
        game_callback callback{};
        callback.payload[0] = scan;
        callback.invoke = reinterpret_cast<void*>(&collect_money_item);
        callback.copy = reinterpret_cast<void*>(image_base + callback_copy16_rva);
        callback.destroy = reinterpret_cast<void*>(image_base + callback_noop_rva);
        title_function<inventory_for_each_fn>(inventory_for_each_rva)(ped, definition, &callback);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 3;
    }
}

// ---------------------------------------------------------------------------
// Bindings
// ---------------------------------------------------------------------------

bool bind_vehicles();
bool bind_god_mode();

bool validate_signatures() {
    for (const auto& signature : signatures) {
        std::array<uint8_t, 12> actual{};
        if (!host_api->read_memory(image_base + signature.rva, actual.data(), actual.size()) ||
            actual != signature.bytes) {
            log_line("Cheat Menu: code signature mismatch at RVA %08llX", static_cast<unsigned long long>(signature.rva));
            return false;
        }
    }
    return true;
}

void try_bind(float delta) {
    if (image_checked && (!image_supported || world_clock_bound)) {
        return;
    }
    bind_retry_timer -= delta;
    if (bind_retry_timer > 0.0f) {
        return;
    }
    bind_retry_timer = 1.0f; // module snapshots are expensive; retry once a second

    if (!image_checked) {
        const uintptr_t candidate = host_api->title_base();
        if (!candidate) {
            return;
        }
        const size_t size = host_api->title_size();
        image_base = candidate;
        image_checked = true;
        if (size != expected_image_size) {
            set_status(tone::bad, "Unsupported title build (image size %08zX); all cheats locked", size);
            return;
        }
        image_supported = true;
        god_mode_bound = bind_god_mode();
        vehicles_bound = vehicle_spawn_enabled && bind_vehicles();
        money_bound = validate_signatures();
        if (money_bound) {
            log_line("Cheat Menu: wallet bindings validated (base %p)", reinterpret_cast<void*>(image_base));
            set_status(tone::good, "Money ready. World clock waiting for the title");
        } else {
            set_status(tone::bad, "Money locked: wallet code does not match build 6AF783D4");
        }
    }

    if (!world_clock_bound) {
        std::array<uint32_t, 2> clock{};
        if (host_api->read_memory(image_base + world_hour_rva, clock.data(), sizeof(clock)) &&
            clock[0] < 24 && clock[1] < 60) {
            world_hour = static_cast<int>(clock[0]);
            world_clock_bound = true;
            log_line("Cheat Menu: world clock bound (%02u:%02u)", clock[0], clock[1]);
        }
    }
}

uintptr_t local_player_ped() {
    uintptr_t info = 0;
    if (!host_api->read_memory(image_base + local_player_info_rva, &info, sizeof(info)) || !info) {
        return 0;
    }
    uint32_t handle = 0;
    if (!host_api->read_memory(info + player_ped_handle_offset, &handle, sizeof(handle)) || !handle) {
        return 0;
    }
    uintptr_t ped = 0;
    if (!guarded_entity(handle, &ped)) {
        return 0;
    }
    return ped;
}

// Reads a sector-encoded matrix (rotation rows must be unit length) and returns its world position.
bool read_matrix_world(uintptr_t matrix, world_position* out) {
    std::array<float, 16> m{};
    if (!host_api->read_memory(matrix, m.data(), sizeof(m))) {
        return false;
    }
    for (int row = 0; row < 3; ++row) {
        const float* r = &m[static_cast<size_t>(row) * 4];
        const float length = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
        if (!(length > 0.95f && length < 1.05f)) {
            return false;
        }
    }
    int16_t sectors[2]{};
    std::memcpy(sectors, &m[15], sizeof(sectors));
    out->x = m[12] + static_cast<float>(sectors[0]) * sector_size;
    out->y = m[13] + static_cast<float>(sectors[1]) * sector_size;
    out->z = m[14];
    return true;
}

bool local_player_body(uintptr_t* entity, uintptr_t* controller) {
    if (!image_supported) {
        return false;
    }
    if (!host_api->read_memory(image_base + local_player_info_rva, entity, sizeof(*entity)) || !*entity) {
        return false;
    }
    return host_api->read_memory(*entity + entity_controller_offset, controller, sizeof(*controller)) && *controller;
}

void refresh_player_position() {
    uintptr_t entity = 0;
    uintptr_t controller = 0;
    player_position_valid = local_player_body(&entity, &controller) &&
        read_matrix_world(entity + entity_matrix_offset, &player_position);
}

// ---------------------------------------------------------------------------
// Vehicle spawning (hooks run on title threads; they never touch the status line)
// ---------------------------------------------------------------------------

std::atomic<bool> template_lock{false};

void lock_template() {
    while (template_lock.exchange(true, std::memory_order_acquire)) {
        YieldProcessor();
    }
}

void unlock_template() {
    template_lock.store(false, std::memory_order_release);
}

// Runs whenever the title creates a vehicle. Keeps a copy of the latest parked-car request
// descriptor (type 12: empty, stationary vehicle) as the template for instant spawns.
uintptr_t __fastcall vehicle_create_detour(void* descriptor) {
    if (!inside_our_spawn && descriptor && host_api) {
        uint32_t request_type = 0;
        std::memcpy(&request_type, static_cast<uint8_t*>(descriptor) + 0x634, sizeof(request_type));
        if (request_type < request_type_counts.size()) {
            request_type_counts[request_type].fetch_add(1, std::memory_order_relaxed);
        }
        if (request_type == parked_request_type) {
            static thread_local std::array<uint8_t, descriptor_size> scratch{};
            if (host_api->read_memory(reinterpret_cast<uintptr_t>(descriptor), scratch.data(), scratch.size())) {
                uint32_t model_id = 0;
                std::memcpy(&model_id, scratch.data() + descriptor_model_offset, sizeof(model_id));
                lock_template();
                size_t slot = model_template_count;
                for (size_t i = 0; i < model_template_count; ++i) {
                    if (model_templates[i].model_id == model_id) {
                        slot = i; // refresh with the newest request for this model
                    }
                }
                uint32_t count_d0 = 0;
                uint32_t count_148 = 0;
                uintptr_t ptr_d0 = 0;
                uintptr_t ptr_148 = 0;
                std::memcpy(&count_d0, scratch.data() + 0xCC, sizeof(count_d0));
                std::memcpy(&ptr_d0, scratch.data() + 0xD0, sizeof(ptr_d0));
                std::memcpy(&count_148, scratch.data() + 0x144, sizeof(count_148));
                std::memcpy(&ptr_148, scratch.data() + 0x148, sizeof(ptr_148));
                const bool arrays_fit = count_d0 <= 256 && count_148 <= 512;
                if (slot < model_templates.size() && model_id && arrays_fit) {
                    model_template& t = model_templates[slot];
                    const bool copied =
                        (!count_d0 || (ptr_d0 && host_api->read_memory(ptr_d0, t.array_d0, count_d0 * 4ULL))) &&
                        (!count_148 || (ptr_148 && host_api->read_memory(ptr_148, t.array_148, count_148 * 8ULL)));
                    if (copied) {
                        t.model_id = model_id;
                        std::memcpy(t.bytes, scratch.data(), scratch.size());
                        const uintptr_t own_d0 = count_d0 ? reinterpret_cast<uintptr_t>(t.array_d0) : 0;
                        const uintptr_t own_148 = count_148 ? reinterpret_cast<uintptr_t>(t.array_148) : 0;
                        std::memcpy(t.bytes + 0xD0, &own_d0, sizeof(own_d0));
                        std::memcpy(t.bytes + 0x148, &own_148, sizeof(own_148));
                        model_template_count = (std::max)(model_template_count, slot + 1);
                    }
                }
                unlock_template();
                template_ready.store(true, std::memory_order_release);
            }
        }
    }
    return original_vehicle_create(descriptor);
}

// Fills a descriptor (copied from the template) to create model_id in front of the player.
// Returns 0, 4 (no player) or 5 (spot taken by recent spawns); writes the chosen spot to *target.
int prepare_descriptor(uint8_t* descriptor, uint32_t model_id, world_position* target) {
    uintptr_t entity = 0;
    uintptr_t controller = 0;
    world_position player{};
    std::array<float, 16> m{};
    if (!local_player_body(&entity, &controller) || !read_matrix_world(entity + entity_matrix_offset, &player) ||
        !host_api->read_memory(entity + entity_matrix_offset, m.data(), sizeof(m))) {
        return 4;
    }

    const float forward_length = std::sqrt(m[4] * m[4] + m[5] * m[5]);
    const float fx = forward_length > 0.01f ? m[4] / forward_length : 0.0f;
    const float fy = forward_length > 0.01f ? m[5] / forward_length : 1.0f;
    // Spot in front of the player, shifted sideways (to the right) while a recent spawn occupies it.
    float target_x = player.x + fx * spawn_distance;
    float target_y = player.y + fy * spawn_distance;
    const auto occupied = [&](float x, float y) {
        for (size_t i = 0; i < recent_spawn_count; ++i) {
            const float dx = recent_spawns[i].x - x;
            const float dy = recent_spawns[i].y - y;
            if (std::sqrt(dx * dx + dy * dy) < spawn_clearance) {
                return true;
            }
        }
        return false;
    };
    int shifts = 0;
    while (occupied(target_x, target_y)) {
        if (++shifts > 4) {
            return 5;
        }
        target_x += fy * spawn_clearance; // (fy, -fx) is the right-hand side of (fx, fy)
        target_y -= fx * spawn_clearance;
    }
    float matrix[15] = {
        m[0], m[1], m[2], 0.0f,   // right
        m[4], m[5], m[6], 0.0f,   // forward
        m[8], m[9], m[10], 0.0f,  // up
        target_x, target_y, player.z + 0.5f,
    };
    std::memcpy(descriptor + descriptor_model_offset, &model_id, sizeof(model_id));
    std::memcpy(descriptor + descriptor_matrix_offset, matrix, sizeof(matrix)); // keeps the request's 4th float
    // The descriptor comes from a genuine request for this same model, so its model-specific setup
    // (arrays at +0xCC, +0x144, +0x354 and extras at +0x7C, copied by 0x140F3EC60) stays coherent.
    *target = {target_x, target_y, player.z + 0.5f};
    return 0;
}

// Fault details from the last guarded spawn (code, faulting RVA, accessed address).
std::atomic<uint32_t> fault_code{0};
std::atomic<uintptr_t> fault_rva{0};
std::atomic<uintptr_t> fault_address{0};

int record_fault(EXCEPTION_POINTERS* info) {
    fault_code.store(info->ExceptionRecord->ExceptionCode);
    const auto at = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
    fault_rva.store(at >= image_base && at < image_base + expected_image_size ? at - image_base : at);
    fault_address.store(info->ExceptionRecord->NumberParameters >= 2
            ? static_cast<uintptr_t>(info->ExceptionRecord->ExceptionInformation[1])
            : 0);
    return EXCEPTION_EXECUTE_HANDLER;
}

int guarded_spawn(void* descriptor, uintptr_t* vehicle) {
    __try {
        *vehicle = original_vehicle_create(descriptor);
        if (!*vehicle) {
            return 2;
        }
        void* manager = *reinterpret_cast<void**>(image_base + vehicle_manager_rva);
        if (manager) {
            title_function<vehicle_register_fn>(vehicle_register_rva)(manager, *vehicle, descriptor, -1);
        }
        return 1;
    } __except (record_fault(GetExceptionInformation())) {
        return 3;
    }
}

// Runs on the title's update thread (frame tick). Returns a spawn_result code.
int perform_spawn(uint32_t model_id) {
    if (!template_ready.load(std::memory_order_acquire)) {
        return 6;
    }
    uint8_t* descriptor = spawn_descriptors[next_descriptor++ % spawn_descriptors.size()].bytes;
    bool found = false;
    lock_template();
    for (size_t i = 0; i < model_template_count && !found; ++i) {
        if (model_templates[i].model_id == model_id) {
            std::memcpy(descriptor, model_templates[i].bytes, descriptor_size);
            found = true;
        }
    }
    unlock_template();
    if (!found) {
        return 7;
    }
    world_position target{};
    if (const int prepared = prepare_descriptor(descriptor, model_id, &target); prepared != 0) {
        return prepared;
    }
    uintptr_t vehicle = 0;
    inside_our_spawn = true;
    const int result = guarded_spawn(descriptor, &vehicle);
    inside_our_spawn = false;
    spawned_vehicle.store(vehicle, std::memory_order_release);
    if (result == 1) {
        recent_spawns[next_recent_spawn] = target;
        next_recent_spawn = (next_recent_spawn + 1) % recent_spawns.size();
        recent_spawn_count = (std::min)(recent_spawn_count + 1, recent_spawns.size());
        spawn_target = target;
        world_position placed{};
        spawned_at_valid.store(read_matrix_world(vehicle + entity_matrix_offset, &placed), std::memory_order_release);
        spawned_at = placed;
    }
    return result;
}

// Instant spawns: the request made from the menu runs on the very next frame, on the title thread.
void __fastcall frame_tick_detour() {
    original_frame_tick();
    if (spawn_pending.exchange(false, std::memory_order_acq_rel)) {
        spawn_result.store(perform_spawn(spawn_model_id.load(std::memory_order_acquire)), std::memory_order_release);
    }
}

// The local player entity is the object the title keeps at local_player_info_rva (its +0x9C is the
// ped handle). Damage victims carry the same handle at +0x9C, so a handle match also counts in case
// the title ever passes another object for the same ped. Runs on whatever thread applies damage.
bool is_local_player(uintptr_t entity) {
    if (!entity) {
        return false;
    }
    const uintptr_t player = *reinterpret_cast<const uintptr_t*>(image_base + local_player_info_rva);
    if (!player) {
        return false;
    }
    if (entity == player) {
        return true;
    }
    const uint32_t player_handle = *reinterpret_cast<const uint32_t*>(player + player_ped_handle_offset);
    return player_handle != 0 && *reinterpret_cast<const uint32_t*>(entity + player_ped_handle_offset) == player_handle;
}

// Returns true when the damage must be dropped. Faults (a victim we cannot read) let it through.
bool god_mode_blocks(uintptr_t victim) {
    if (!god_mode.load(std::memory_order_relaxed)) {
        return false;
    }
    damage_seen.fetch_add(1, std::memory_order_relaxed);
    bool player = false;
    __try {
        player = is_local_player(victim);
        if (!player && victim) {
            last_other_victim.store(victim, std::memory_order_relaxed);
            last_other_handle.store(*reinterpret_cast<const uint32_t*>(victim + player_ped_handle_offset),
                std::memory_order_relaxed);
        }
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
    if (!god_event_hooked && god_mode_blocks(entity)) {
        return; // result is left as the caller filled it: no damage, no "killed" bit
    }
    original_ped_damage(context, entity, damage, result, arg5, arg6, arg7, arg8, arg9);
}

bool signature_matches(const code_signature& signature) {
    std::array<uint8_t, 12> actual{};
    return host_api->read_memory(image_base + signature.rva, actual.data(), actual.size()) &&
           actual == signature.bytes;
}

bool bind_god_mode() {
    if (signature_matches(ped_damage_event_signature) &&
        host_api->install_hook(reinterpret_cast<void*>(image_base + ped_damage_event_rva),
            reinterpret_cast<void*>(&ped_damage_event_detour), reinterpret_cast<void**>(&original_ped_damage_event))) {
        god_event_hooked = true;
        log_line("Cheat Menu: god mode event hook installed at RVA %08llX",
            static_cast<unsigned long long>(ped_damage_event_rva));
    } else {
        log_line("Cheat Menu: god mode event hook unavailable at RVA %08llX; using the damage hook only",
            static_cast<unsigned long long>(ped_damage_event_rva));
    }
    bool inner = false;
    if (signature_matches(ped_damage_signature) &&
        host_api->install_hook(reinterpret_cast<void*>(image_base + ped_damage_rva),
            reinterpret_cast<void*>(&ped_damage_detour), reinterpret_cast<void**>(&original_ped_damage))) {
        inner = true;
        log_line("Cheat Menu: god mode damage hook installed at RVA %08llX",
            static_cast<unsigned long long>(ped_damage_rva));
    } else {
        log_line("Cheat Menu: god mode damage hook unavailable at RVA %08llX",
            static_cast<unsigned long long>(ped_damage_rva));
    }
    return god_event_hooked || inner;
}

void toggle_god_mode() {
    if (!god_mode_bound) {
        set_status(tone::bad, "God mode locked: damage code does not match build 6AF783D4");
        return;
    }
    const bool enabled = !god_mode.load(std::memory_order_relaxed);
    god_mode.store(enabled, std::memory_order_relaxed);
    set_status(enabled ? tone::good : tone::info, "God mode %s (%u of %u hits blocked)", enabled ? "ON" : "OFF",
        damage_blocked.load(std::memory_order_relaxed), damage_seen.load(std::memory_order_relaxed));
    uintptr_t player = 0;
    host_api->read_memory(image_base + local_player_info_rva, &player, sizeof(player));
    uint32_t player_handle = 0;
    if (player) {
        host_api->read_memory(player + player_ped_handle_offset, &player_handle, sizeof(player_handle));
    }
    log_line("Cheat Menu: god mode %s; player %p handle %08X; last other victim %p handle %08X",
        enabled ? "on" : "off", reinterpret_cast<void*>(player), player_handle,
        reinterpret_cast<void*>(last_other_victim.load(std::memory_order_relaxed)),
        last_other_handle.load(std::memory_order_relaxed));
}

bool bind_vehicles() {
    for (const auto& signature : vehicle_signatures) {
        std::array<uint8_t, 12> actual{};
        if (!host_api->read_memory(image_base + signature.rva, actual.data(), actual.size()) ||
            actual != signature.bytes) {
            log_line("Cheat Menu: vehicle signature mismatch at RVA %08llX", static_cast<unsigned long long>(signature.rva));
            return false;
        }
    }
    if (!host_api->install_hook(reinterpret_cast<void*>(image_base + vehicle_create_rva),
            reinterpret_cast<void*>(&vehicle_create_detour), reinterpret_cast<void**>(&original_vehicle_create)) ||
        !host_api->install_hook(reinterpret_cast<void*>(image_base + frame_tick_rva),
            reinterpret_cast<void*>(&frame_tick_detour), reinterpret_cast<void**>(&original_frame_tick))) {
        log_line("Cheat Menu: vehicle hooks could not be installed");
        return false;
    }
    log_line("Cheat Menu: vehicle spawn hooks installed");
    return true;
}

// Model info for a registry model id (mirror of 0x144E929D0, reads only).
uintptr_t model_info_for(uint32_t model_id) {
    const uint32_t index = model_id & 0x3FFFFF;
    uintptr_t bitmap = 0;
    uintptr_t table = 0;
    uint32_t stride = 0;
    uint8_t bits = 0;
    uintptr_t info = 0;
    if (index == 0x3FFFFF || !host_api->read_memory(image_base + model_bitmap_rva, &bitmap, sizeof(bitmap)) ||
        !host_api->read_memory(image_base + model_table_rva, &table, sizeof(table)) ||
        !host_api->read_memory(image_base + model_stride_rva, &stride, sizeof(stride)) || !bitmap || !table ||
        !host_api->read_memory(bitmap + (index >> 3), &bits, sizeof(bits)) || !((bits >> (index & 7)) & 1) ||
        !host_api->read_memory(table + static_cast<uintptr_t>(index) * stride, &info, sizeof(info))) {
        return 0;
    }
    return info;
}

// Spawnable models: those the title recently created as parked cars (a genuine request is cached).
void refresh_loaded_models() {
    if (!vehicles_bound) {
        return;
    }
    const uint32_t previous_id = loaded_model_count ? loaded_models[selected_model].id : 0;
    std::array<uint32_t, 96> ids{};
    size_t id_count = 0;
    lock_template();
    for (size_t i = 0; i < model_template_count && id_count < ids.size(); ++i) {
        ids[id_count++] = model_templates[i].model_id;
    }
    unlock_template();
    size_t count = 0;
    const uintptr_t model_vtable = image_base + vehicle_model_info_vtable_rva;
    for (size_t i = 0; i < id_count && count < loaded_models.size(); ++i) {
        const uintptr_t info = model_info_for(ids[i]);
        uintptr_t info_vtable = 0;
        uint32_t type = 0;
        uint32_t name_hash = 0;
        if (!info || !host_api->read_memory(info, &info_vtable, sizeof(info_vtable)) || info_vtable != model_vtable ||
            !host_api->read_memory(info + model_info_type_offset, &type, sizeof(type)) ||
            !host_api->read_memory(info + model_info_name_hash_offset, &name_hash, sizeof(name_hash))) {
            continue;
        }
        loaded_models[count++] = {info, ids[i], type, vehicle_display_name(name_hash)};
    }
    // Named vehicles alphabetically first, then the unnamed ones by model id.
    std::sort(loaded_models.begin(), loaded_models.begin() + static_cast<ptrdiff_t>(count),
        [](const loaded_model& a, const loaded_model& b) {
            if ((a.name != nullptr) != (b.name != nullptr)) {
                return a.name != nullptr;
            }
            if (a.name && b.name) {
                return _stricmp(a.name, b.name) < 0;
            }
            return (a.id & 0x3FFFFF) < (b.id & 0x3FFFFF);
        });
    loaded_model_count = count;
    selected_model = 0;
    for (size_t i = 0; i < count; ++i) {
        if (loaded_models[i].id == previous_id) {
            selected_model = i;
        }
    }
}

void request_spawn() {
    if (!vehicles_bound) {
        set_status(tone::bad, spawn_faults >= 3 ? "Vehicle spawning disabled after repeated faults (F9 reloads the mod)"
                                                : "Vehicle spawning locked: spawn code does not match build 6AF783D4");
        return;
    }
    if (!loaded_model_count) {
        set_status(tone::bad, "No car model ready yet: the game has not placed parked cars since loading");
        return;
    }
    char histogram[200] = "";
    for (size_t type = 0, used = 0; type < request_type_counts.size(); ++type) {
        if (const uint32_t n = request_type_counts[type].load(std::memory_order_relaxed)) {
            used += static_cast<size_t>(std::snprintf(histogram + used, sizeof(histogram) - used, " %zu:%u", type, n));
            if (used >= sizeof(histogram) - 16) {
                break;
            }
        }
    }
    log_line("Cheat Menu: creation requests seen by type:%s", histogram);
    spawn_model_id.store(loaded_models[selected_model].id, std::memory_order_release);
    spawn_result.store(0, std::memory_order_release);
    spawn_pending.store(true, std::memory_order_release);
    if (loaded_models[selected_model].name) {
        set_status(tone::info, "Spawning %s...", loaded_models[selected_model].name);
    } else {
        set_status(tone::info, "Spawning model %u...", loaded_models[selected_model].id & 0x3FFFFF);
    }
}

void report_spawn_result() {
    const int result = spawn_result.exchange(0, std::memory_order_acq_rel);
    switch (result) {
    case 1:
        spawn_faults = 0;
        log_line("Cheat Menu: spawned vehicle %p (model id %08X)", reinterpret_cast<void*>(spawned_vehicle.load()),
            spawn_model_id.load());
        if (spawned_at_valid.load(std::memory_order_acquire)) {
            log_line("Cheat Menu: placed at (%.1f, %.1f, %.1f), target (%.1f, %.1f, %.1f)", spawned_at.x,
                spawned_at.y, spawned_at.z, spawn_target.x, spawn_target.y, spawn_target.z);
        } else {
            log_line("Cheat Menu: spawned vehicle has no readable matrix yet");
        }
        set_status(tone::good, "Vehicle spawned in front of you");
        break;
    case 5:
        set_status(tone::bad, "Your last vehicles block the spot; move a few metres and try again");
        break;
    case 6:
        set_status(tone::bad, "Not ready yet: the game has not placed a parked car since loading; try again shortly");
        break;
    case 7:
        set_status(tone::bad, "No spawn data for this model any more; pick another one");
        break;
    case 2:
        spawn_faults = 0;
        log_line("Cheat Menu: the title refused to create model id %08X", spawn_model_id.load());
        set_status(tone::bad, "The game refused this vehicle; try another model");
        break;
    case 3:
        // A fault is caught by the guard; only give up after several in a row.
        log_line("Cheat Menu: vehicle spawn faulted (model id %08X): exception %08X at RVA %llX, address %llX",
            spawn_model_id.load(), fault_code.load(), static_cast<unsigned long long>(fault_rva.load()),
            static_cast<unsigned long long>(fault_address.load()));
        if (++spawn_faults >= 3) {
            vehicles_bound = false;
            set_status(tone::bad, "Vehicle spawning disabled after 3 faults in a row (see gta6-mod-sdk.log)");
        } else {
            set_status(tone::bad, "Vehicle spawn faulted (%d/3); try again or pick another model", spawn_faults);
        }
        break;
    case 4:
        set_status(tone::bad, "Spawn: no local player yet");
        break;
    default:
        break;
    }
}

void refresh_wallet() {
    wallet.valid = false;
    if (!money_bound || money_faulted || !local_player_ped()) {
        return;
    }
    int64_t cash = 0;
    int64_t bank = 0;
    int64_t stash = 0;
    int64_t total = 0;
    if (!guarded_balance(local_cash_rva, &cash) || !guarded_balance(local_bank_rva, &bank) ||
        !guarded_balance(local_stash_rva, &stash) || !guarded_balance(local_total_rva, &total)) {
        money_faulted = true;
        set_status(tone::bad, "Money disabled: reading the wallet faulted (see gta6-mod-sdk.log)");
        return;
    }
    wallet.valid = true;
    wallet.cash = cash;
    wallet.stash = stash;
    // The title's total is cash + stash + every account currency; derive the account part from it.
    wallet.bank = (std::max)(bank, total - cash - stash);
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

bool write_world_time() {
    if (!world_clock_bound) {
        set_status(tone::bad, "World time locked: title clock binding did not validate");
        return false;
    }
    const std::array<uint32_t, 2> values = {static_cast<uint32_t>(world_hour), 0}; // hour:00
    if (!host_api->write_memory(image_base + world_hour_rva, values.data(), sizeof(values))) {
        set_status(tone::bad, "World time write failed: title clock page is unavailable");
        return false;
    }
    return true;
}

struct sector_row {
    float x;
    float y;
    float z;
    int16_t sector_x;
    int16_t sector_y;
};
static_assert(sizeof(sector_row) == 16);

void teleport_to_waypoint() {
    if (!image_supported) {
        set_status(tone::bad, "Teleport locked: unsupported title build");
        return;
    }
    std::array<float, 3> waypoint{};
    if (!host_api->read_memory(image_base + waypoint_rva, waypoint.data(), sizeof(waypoint))) {
        set_status(tone::bad, "Teleport: waypoint is unreadable");
        return;
    }
    if (waypoint[0] == 0.0f && waypoint[1] == 0.0f) {
        set_status(tone::bad, "No waypoint set: place one on the map first");
        return;
    }

    uintptr_t entity = 0;
    uintptr_t controller = 0;
    if (!local_player_body(&entity, &controller)) {
        set_status(tone::bad, "Teleport: no local player yet; load into story mode first");
        return;
    }
    world_position entity_world{};
    world_position controller_world{};
    std::array<float, 3> capsule{};
    if (!read_matrix_world(entity + entity_matrix_offset, &entity_world) ||
        !read_matrix_world(controller + controller_matrix_offset, &controller_world) ||
        !host_api->read_memory(controller + controller_capsule_offset, capsule.data(), sizeof(capsule))) {
        set_status(tone::bad, "Teleport blocked: player body failed validation");
        return;
    }
    // On foot the controller and capsule sit on the entity; anything else (vehicle, scripted
    // animation, cutscene) has another owner of the position, so leave it alone.
    const auto distance_2d = [](float ax, float ay, float bx, float by) {
        return std::sqrt((ax - bx) * (ax - bx) + (ay - by) * (ay - by));
    };
    if (distance_2d(entity_world.x, entity_world.y, controller_world.x, controller_world.y) > 1.0f ||
        distance_2d(entity_world.x, entity_world.y, capsule[0], capsule[1]) > 1.0f) {
        set_status(tone::bad, "Teleport works on foot only (vehicle or animation detected)");
        return;
    }

    const float target_x = waypoint[0];
    const float target_y = waypoint[1];
    const float target_z = waypoint[2] + teleport_height;
    const long sector_x = std::lround(target_x / sector_size);
    const long sector_y = std::lround(target_y / sector_size);
    if (sector_x < INT16_MIN || sector_x > INT16_MAX || sector_y < INT16_MIN || sector_y > INT16_MAX) {
        set_status(tone::bad, "Teleport: waypoint is outside the world");
        return;
    }
    const sector_row row = {
        target_x - static_cast<float>(sector_x) * sector_size,
        target_y - static_cast<float>(sector_y) * sector_size,
        target_z,
        static_cast<int16_t>(sector_x),
        static_cast<int16_t>(sector_y),
    };
    const std::array<float, 3> capsule_target = {target_x, target_y, target_z + (capsule[2] - entity_world.z)};
    if (!host_api->write_memory(entity + entity_position_offset, &row, sizeof(row)) ||
        !host_api->write_memory(controller + controller_position_offset, &row, sizeof(row)) ||
        !host_api->write_memory(controller + controller_capsule_offset, capsule_target.data(), sizeof(capsule_target))) {
        set_status(tone::bad, "Teleport write failed: player body page is not writable");
        return;
    }
    const float distance = distance_2d(entity_world.x, entity_world.y, target_x, target_y);
    log_line("Cheat Menu: teleport (%.2f, %.2f, %.2f) -> (%.2f, %.2f, %.2f), %.0f m",
        entity_world.x, entity_world.y, entity_world.z, target_x, target_y, target_z, distance);
    set_status(tone::good, "Teleported %.0f m to the waypoint (%.0f, %.0f, %.0f)", distance, target_x, target_y, target_z);
}

void add_money() {
    if (!money_bound) {
        set_status(tone::bad, "Money locked: wallet bindings did not validate for this build");
        return;
    }
    if (money_faulted) {
        set_status(tone::bad, "Money disabled after a fault; restart the game to retry");
        return;
    }
    const uintptr_t ped = local_player_ped();
    if (!ped) {
        set_status(tone::bad, "Money: no local player yet; load into story mode first");
        return;
    }

    money_scan scan{};
    scan.lookup = title_function<item_lookup_fn>(item_lookup_rva);
    const int result = guarded_collect_money(ped, cash_currency_hash, &scan);
    if (result == 3) {
        money_faulted = true;
        set_status(tone::bad, "Money disabled: wallet scan faulted (see gta6-mod-sdk.log)");
        return;
    }
    if (result == 1) {
        set_status(tone::bad, "Money: player inventory is not ready yet; try again in a moment");
        return;
    }
    if (result == 2) {
        set_status(tone::bad, "Money: cash currency is not registered yet; try again in a moment");
        return;
    }
    if (scan.count == 0) {
        set_status(tone::bad, "Money: the player holds no cash item (cash is $0?). Pick up or earn any cash first");
        return;
    }

    const uintptr_t item = scan.items[0];
    uintptr_t definition = 0;
    uint32_t type_hash = 0;
    int64_t before = 0;
    if (!host_api->read_memory(item + item_definition_offset, &definition, sizeof(definition)) || !definition ||
        !host_api->read_memory(definition + definition_hash_offset, &type_hash, sizeof(type_hash)) ||
        type_hash != money_item_hash ||
        !host_api->read_memory(item + item_quantity_offset, &before, sizeof(before)) || !plausible_balance(before)) {
        set_status(tone::bad, "Money blocked: cash item failed validation (type %08X)", type_hash);
        return;
    }

    const int64_t after = (std::min)(max_cash, before + static_cast<int64_t>(money_amount));
    if (after == before) {
        set_status(tone::info, "Cash is already at the %lld cap", static_cast<long long>(max_cash));
        return;
    }
    if (!host_api->write_memory(item + item_quantity_offset, &after, sizeof(after))) {
        set_status(tone::bad, "Money write failed: cash item page is not writable");
        return;
    }

    // Re-read every balance through the title, then post the HUD update exactly as the title's
    // wallet-changed handler (00B7C840) does, so the on-screen cash and bank refresh.
    int64_t game_cash = -1;
    int64_t game_bank = 0;
    int64_t game_stash = 0;
    int64_t game_total = 0;
    bool hud_posted = false;
    if (guarded_balance(local_cash_rva, &game_cash) && guarded_balance(local_bank_rva, &game_bank) &&
        guarded_balance(local_stash_rva, &game_stash) && guarded_balance(local_total_rva, &game_total)) {
        hud_posted = guarded_wallet_hud_update(game_total, game_cash, game_stash, game_bank);
    }
    log_line(
        "Cheat Menu: ped=%p cash items=%u item=%p qty %lld -> %lld, title cash=%lld bank=%lld stash=%lld total=%lld, "
        "HUD update %s",
        reinterpret_cast<void*>(ped),
        scan.count,
        reinterpret_cast<void*>(item),
        static_cast<long long>(before),
        static_cast<long long>(after),
        static_cast<long long>(game_cash),
        static_cast<long long>(game_bank),
        static_cast<long long>(game_stash),
        static_cast<long long>(game_total),
        hud_posted ? "posted" : "FAILED");

    char before_text[48];
    char after_text[48];
    format_money(before_text, sizeof(before_text), before);
    format_money(after_text, sizeof(after_text), after);
    if (game_cash >= 0 && game_cash != after && scan.count == 1) {
        set_status(tone::bad, "Cash item %s -> %s, but the game reports %lld", before_text, after_text,
            static_cast<long long>(game_cash));
    } else {
        // The posted wallet message does not redraw the HUD counter; a real transaction does.
        set_status(tone::good, "Cash %s -> %s (HUD counter updates on your next purchase)", before_text, after_text);
    }
    wallet_refresh_timer = 0.0f;
}

void adjust_selected(int direction, bool large_step) {
    switch (selected_item) {
    case idx_time:
        world_hour = (world_hour + direction + 24) % 24;
        break;
    case idx_money: {
        const int step = large_step ? money_step_large : money_step_small;
        money_amount = std::clamp(money_amount + direction * step, money_step_small, money_amount_max);
        break;
    }
    case idx_spawn:
        if (loaded_model_count) {
            selected_model = (selected_model + loaded_model_count + (direction > 0 ? 1 : loaded_model_count - 1)) %
                loaded_model_count;
        }
        break;
    default:
        break;
    }
}

void invoke_selected() {
    switch (items[selected_item].invoke) {
    case action::teleport:
        teleport_to_waypoint();
        refresh_player_position();
        break;
    case action::god_mode:
        toggle_god_mode();
        break;
    case action::add_money:
        add_money();
        break;
    case action::spawn_vehicle:
        request_spawn();
        break;
    case action::set_world_time:
        if (write_world_time()) {
            set_status(tone::good, "Time set to %02d:00", world_hour);
        }
        break;
    }
}

// Left/Right with hold-to-repeat.
int horizontal_input(const victory_mod_frame* frame) {
    int direction = 0;
    if (frame->key_pressed(VK_LEFT)) {
        direction = -1;
    } else if (frame->key_pressed(VK_RIGHT)) {
        direction = 1;
    }
    if (direction != 0) {
        repeat_direction = direction;
        repeat_timer = 0.4f;
        return direction;
    }
    const int held = frame->key_down(VK_LEFT) ? -1 : (frame->key_down(VK_RIGHT) ? 1 : 0);
    if (held == 0 || held != repeat_direction) {
        repeat_direction = 0;
        return 0;
    }
    repeat_timer -= frame->delta_seconds;
    if (repeat_timer > 0.0f) {
        return 0;
    }
    repeat_timer = 0.06f;
    return held;
}

// Row text split in a label (left) and a value (right-aligned); value is empty for plain actions.
void format_row(size_t index, char* label, size_t label_size, char* value, size_t value_size) {
    std::snprintf(label, label_size, "%s", items[index].label);
    value[0] = '\0';
    switch (index) {
    case idx_teleport:
        if (!image_supported) {
            std::snprintf(value, value_size, "LOCKED");
        }
        break;
    case idx_god:
        if (!god_mode_bound) {
            std::snprintf(value, value_size, "LOCKED");
        } else if (god_mode.load(std::memory_order_relaxed)) {
            std::snprintf(value, value_size, "ON  (%u/%u blocked)", damage_blocked.load(std::memory_order_relaxed),
                damage_seen.load(std::memory_order_relaxed));
        } else {
            std::snprintf(value, value_size, "OFF");
        }
        break;
    case idx_money: {
        char money[48];
        format_money(money, sizeof(money), money_amount);
        if (!money_bound || money_faulted) {
            std::snprintf(value, value_size, "%s", money_faulted ? "DISABLED" : "LOCKED");
        } else {
            std::snprintf(value, value_size, "<  %s  >", money);
        }
        break;
    }
    case idx_spawn:
        if (!vehicles_bound) {
            std::snprintf(value, value_size, "LOCKED");
        } else if (!loaded_model_count) {
            std::snprintf(value, value_size, "no model loaded");
        } else {
            const loaded_model& model = loaded_models[selected_model];
            if (model.name) {
                std::snprintf(value, value_size, "<  %s  (%zu/%zu)  >", model.name, selected_model + 1,
                    loaded_model_count);
            } else {
                std::snprintf(value, value_size, "<  model %u  (%zu/%zu)  >", model.id & 0x3FFFFF,
                    selected_model + 1, loaded_model_count);
            }
        }
        break;
    case idx_time:
        if (!world_clock_bound) {
            std::snprintf(value, value_size, "LOCKED");
        } else {
            std::snprintf(value, value_size, "<  %02d:00  >", world_hour);
        }
        break;
    default:
        break;
    }
}

float text_width(const victory_mod_frame* frame, float size, const char* text) {
    float width = 0.0f;
    float height = 0.0f;
    frame->measure_text(size, text, &width, &height);
    return width;
}

bool frame_has_rect(const victory_mod_frame* frame) {
    constexpr size_t required = offsetof(victory_mod_frame, draw_rect) + sizeof(frame->draw_rect);
    return frame->struct_size >= required && frame->draw_rect;
}

// ---------------------------------------------------------------------------
// Callbacks
// ---------------------------------------------------------------------------

void VICTORY_MOD_CALL on_load(const victory_mod_host_api* host) {
    host_api = host;
    host_api->log(VICTORY_MOD_LOG_INFO, "Cheat Menu 0.9.2 loaded; press F5 to toggle");
}

void VICTORY_MOD_CALL on_frame(const victory_mod_frame* frame) {
    const float delta = frame->delta_seconds;
    try_bind(delta);
    status_age += delta;
    report_spawn_result();

    if (!frame_has_input(frame)) {
        draw_text(frame, 24.0f, 24.0f, 20.0f, 0xFF7A7AFF, "Cheat Menu requires the extended input ABI");
        return;
    }
    if (frame->key_pressed(VK_F5)) {
        menu_open = !menu_open;
        wallet_refresh_timer = 0.0f;
    }
    if (!menu_open) {
        draw_text(frame, 24.0f, static_cast<float>(frame->height) - 36.0f, 18.0f, 0xA7B0C0FF, "F5  Cheat Menu");
        return;
    }

    if (frame->key_pressed(VK_UP)) {
        do {
            selected_item = selected_item == 0 ? items.size() - 1 : selected_item - 1;
        } while (!row_visible(selected_item));
    }
    if (frame->key_pressed(VK_DOWN)) {
        do {
            selected_item = (selected_item + 1) % items.size();
        } while (!row_visible(selected_item));
    }
    if (const int direction = horizontal_input(frame); direction != 0) {
        adjust_selected(direction, frame->key_down(VK_SHIFT) != 0);
    }
    if (frame->key_pressed(VK_RETURN)) {
        invoke_selected();
    }

    wallet_refresh_timer -= delta;
    if (wallet_refresh_timer <= 0.0f) {
        wallet_refresh_timer = 0.5f;
        refresh_wallet();
        refresh_player_position();
    }
    models_refresh_timer -= delta;
    if (models_refresh_timer <= 0.0f) {
        models_refresh_timer = 2.0f;
        refresh_loaded_models();
    }

    char wallet_line[160];
    if (wallet.valid) {
        // The HUD's "bank" is the title's currency A1768710 (local_stash_rva); the account
        // currencies behind local_bank_rva/local_total_rva are shown only when they hold money.
        char cash[48];
        char bank[48];
        format_money(cash, sizeof(cash), wallet.cash);
        format_money(bank, sizeof(bank), wallet.stash);
        if (wallet.bank > 0) {
            char accounts[48];
            format_money(accounts, sizeof(accounts), wallet.bank);
            std::snprintf(wallet_line, sizeof(wallet_line), "Cash %s     Bank %s     Accounts %s", cash, bank, accounts);
        } else {
            std::snprintf(wallet_line, sizeof(wallet_line), "Cash %s     Bank %s", cash, bank);
        }
    } else {
        std::snprintf(wallet_line, sizeof(wallet_line), "Wallet: %s",
            !money_bound ? "locked" : (money_faulted ? "disabled" : "no local player yet"));
    }
    char position_line[96];
    if (player_position_valid) {
        std::snprintf(position_line, sizeof(position_line), "Position  %.1f, %.1f, %.1f", player_position.x,
            player_position.y, player_position.z);
    } else {
        std::snprintf(position_line, sizeof(position_line), "Position  --");
    }
    const char* hint = "Up/Down select   Left/Right change (Shift x100)   Enter run   F5 close";

    // Centered panel sized to its content.
    constexpr float title_size = 30.0f;
    constexpr float info_size = 19.0f;
    constexpr float row_size = 24.0f;
    constexpr float row_height = 38.0f;
    constexpr float padding = 28.0f;
    float content_width = (std::max)({text_width(frame, title_size, "VICTORY CHEAT MENU"),
        text_width(frame, info_size, wallet_line), text_width(frame, info_size, position_line),
        text_width(frame, 16.0f, hint), text_width(frame, 18.0f, status), 420.0f});
    for (size_t index = 0; index < items.size(); ++index) {
        if (!row_visible(index)) {
            continue;
        }
        char label[96];
        char value[96];
        format_row(index, label, sizeof(label), value, sizeof(value));
        content_width = (std::max)(content_width,
            text_width(frame, row_size, label) + text_width(frame, row_size, value) + 80.0f);
    }
    const float panel_width = content_width + padding * 2.0f;
    const float panel_height = padding * 2.0f + 44.0f + 56.0f + row_height * static_cast<float>(visible_row_count()) + 70.0f;
    const float left = std::floor((static_cast<float>(frame->width) - panel_width) * 0.5f);
    const float top = std::floor((static_cast<float>(frame->height) - panel_height) * 0.5f);
    const bool has_rect = frame_has_rect(frame);
    if (has_rect) {
        frame->draw_rect(left, top, panel_width, panel_height, 0x0B1220E6);
        frame->draw_rect(left, top, panel_width, 4.0f, 0x76E6A7FF);
    }

    const float x = left + padding;
    float y = top + padding;
    draw_text(frame, x, y, title_size, 0x76E6A7FF, "VICTORY CHEAT MENU");
    y += 44.0f;
    draw_text(frame, x, y, info_size, 0x93C5FDFF, wallet_line);
    y += 26.0f;
    draw_text(frame, x, y, info_size, 0xA7B0C0FF, position_line);
    y += 30.0f;

    for (size_t index = 0; index < items.size(); ++index) {
        if (!row_visible(index)) {
            continue;
        }
        char label[96];
        char value[96];
        format_row(index, label, sizeof(label), value, sizeof(value));
        const bool selected = index == selected_item;
        if (selected && has_rect) {
            frame->draw_rect(left + 12.0f, y - 6.0f, panel_width - 24.0f, row_height - 4.0f, 0x334155E6);
        }
        const uint32_t color = selected ? 0xFDE68AFF : 0xE2E8F0FF;
        draw_text(frame, x, y, row_size, color, label);
        if (value[0]) {
            draw_text(frame, left + panel_width - padding - text_width(frame, row_size, value), y, row_size, color, value);
        }
        y += row_height;
    }

    y += 10.0f;
    uint32_t color = status_tone == tone::good ? 0x86EFACFF : (status_tone == tone::bad ? 0xFCA5A5FF : 0xFDE68AFF);
    if (status_age < 0.25f) {
        color = 0xFFFFFFFF; // flash so every Enter press is visibly acknowledged
    }
    draw_text(frame, x, y, 18.0f, color, status);
    y += 30.0f;
    draw_text(frame, x, y, 16.0f, 0x94A3B8FF, hint);
}

void VICTORY_MOD_CALL on_unload() {
    spawn_pending.store(false, std::memory_order_release); // hooks stay live until the host removes them
    if (host_api) {
        host_api->log(VICTORY_MOD_LOG_INFO, "Cheat Menu unloaded");
    }
    host_api = nullptr;
}

const victory_mod_descriptor descriptor = {
    sizeof(victory_mod_descriptor),
    VICTORY_MOD_SDK_ABI_VERSION,
    "Cheat Menu",
    "0.9.2",
    on_load,
    on_frame,
    on_unload,
};

} // namespace

VICTORY_MOD_EXPORT const victory_mod_descriptor* VICTORY_MOD_CALL victory_mod_query() {
    return &descriptor;
}
