// What the host offers to the rest of the SDK (the game bindings in src/game).
#pragma once

#include <victory_mod_sdk.h>

#include <string>

namespace host {

void log(victory_mod_log_level level, const char* message);
uintptr_t title_base();
size_t title_size();
// Copies only when the whole range is readable / already writable.
bool read_memory(uintptr_t address, void* output, size_t size);
bool write_memory(uintptr_t address, const void* data, size_t size);
// A MinHook detour that stays for the life of the process.
bool install_hook(void* target, void* detour, void** original);
// A small text file in the SDK's folder (beside the mods and the log). read gives false when
// there is none; write_if_missing leaves an existing file alone.
bool read_sdk_file(const wchar_t* name, std::string* text);
void write_sdk_file_if_missing(const wchar_t* name, const std::string& text);

// Runs while a mod's callback is called from outside its on_frame (a menu row), so the hooks it
// installs are still attributed to it. owner is the token given to menu::set_current.
void enter_mod(void* owner);
void leave_mod();

} // namespace host

namespace menu {

// The mod whose on_load or on_frame is running; null outside of them. Rows are added to it.
void set_current(void* owner, const char* name);
// Drops everything a mod added, before its code is unloaded.
void remove_owner(void* owner);
// Once per rendered frame, after the mods' on_frame: keys and drawing.
void frame(const victory_mod_frame* frame);
void notify(victory_menu_tone tone, const char* text);
const victory_menu_api* api();

} // namespace menu

namespace game {

// Once per rendered frame, before the mods' on_frame.
void frame(float delta_seconds);
const victory_game_api* api();

} // namespace game
