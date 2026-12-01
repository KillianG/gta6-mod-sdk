// A minimal mod: two rows in the SDK menu (F5), driven by the game API. No title addresses here:
// the SDK owns those.
#include <victory_mod_sdk.h>

#include <cstdio>

namespace {

const victory_game_api* game = nullptr;
const victory_menu_api* menu = nullptr;

void VICTORY_MOD_CALL toggle_god_mode(void*) {
    const bool on = !game->god_mode();
    if (game->set_god_mode(on) != VICTORY_GAME_OK) {
        menu->set_status(VICTORY_MENU_BAD, "God mode is not available on this title build");
        return;
    }
    menu->set_status(VICTORY_MENU_GOOD, on ? "God mode ON" : "God mode OFF");
}

void VICTORY_MOD_CALL god_mode_value(void*, char* out, size_t size) {
    std::snprintf(out, size, "%s", game->god_mode() ? "ON" : "OFF");
}

void VICTORY_MOD_CALL set_noon(void*) {
    const bool ok = game->set_world_time(12, 0) == VICTORY_GAME_OK;
    menu->set_status(ok ? VICTORY_MENU_GOOD : VICTORY_MENU_BAD, ok ? "It is noon" : "The world clock is not ready");
}

void VICTORY_MOD_CALL position_line(void*, char* out, size_t size) {
    victory_vec3 position{};
    if (game->player_position(&position) == VICTORY_GAME_OK) {
        std::snprintf(out, size, "Position  %.1f, %.1f, %.1f", position.x, position.y, position.z);
    }
}

void VICTORY_MOD_CALL on_load(const victory_mod_host_api* host) {
    game = victory_mod_game(host);
    menu = victory_mod_menu(host);
    if (!game || !menu) {
        host->log(VICTORY_MOD_LOG_ERROR, "Example Mod needs a newer gta6-mod-sdk host");
        return;
    }
    victory_menu_item god{};
    god.struct_size = sizeof(god);
    god.label = "God mode";
    god.description = "You take no damage.";
    god.on_activate = toggle_god_mode;
    god.value = god_mode_value;
    menu->add_item(&god);

    victory_menu_item noon{};
    noon.struct_size = sizeof(noon);
    noon.label = "Set time to noon";
    noon.on_activate = set_noon;
    menu->add_item(&noon);

    menu->add_info(position_line, nullptr);
}

const victory_mod_descriptor descriptor = {
    sizeof(victory_mod_descriptor),
    VICTORY_MOD_SDK_ABI_VERSION,
    "Example Mod",
    "1.0.0",
    on_load,
    nullptr,
    nullptr,
};

} // namespace

VICTORY_MOD_EXPORT const victory_mod_descriptor* VICTORY_MOD_CALL victory_mod_query() {
    return &descriptor;
}
