# GTA 6 Mod SDK

A native mod SDK that plugs into the mods folder of
Darner (formerly VIctory).

Write a mod as a plain x64 DLL against one small C header, drop it in a folder,
and it gets per-frame callbacks, an on-screen text overlay, keyboard input,
function hooks, and safe memory access into the running title. On top of that
it has a **game API** (god mode, unlimited ammo, wanted level, weapons, money,
teleport, time of day) and an in-game **menu** that mods add rows to, so a mod
never has to know a title address or draw its own panel. The
[cheat menu](https://github.com/KillianG/gta6-cheat-menu) is a mod built this
way.

It does not modify the title executable, the title archives, or Darner itself,
and it contains no game files: you need your own copy. Single-player only.

> Status: experimental research SDK. Gameplay bindings are tied to one title
> build: image size `0x0B06D000`, build `6AF783D4`, Xbox Series `v1.0.2.1`.
> Every binding is signature-checked at load time and locks itself if the
> code does not match, instead of writing to the wrong place.

## Quick start

Requirements: Windows x64, Visual Studio 2022 (C++ workload), CMake 3.24+, Git,
and Darner, or VIctory **`v2026.11.29.01` or later**, the first version with a native mods
folder.

1. Clone this repo:

   ```powershell
   git clone https://github.com/KillianG/gta6-mod-sdk.git
   ```

2. Build. The build also installs everything into Darner's mods folder:

   ```powershell
   powershell -ExecutionPolicy Bypass -File .\gta6-mod-sdk\build.ps1
   ```

   ```
   %LOCALAPPDATA%\darner\mods\
     gta6-mod-sdk.dll          the host; Darner loads it at every start
     gta6-mod-sdk\             the host loads every DLL in here (your mods)
       gta6-mod-sdk.log
   ```

   CMake fetches pinned versions of MinHook and Dear ImGui. To build without
   installing, configure with `-DGTA6_MOD_SDK_DEPLOY=OFF`. To install somewhere
   else, set `-DGTA6_MOD_SDK_DEPLOY_DIR=...`.

3. Turn frame generation off in Darner, otherwise the overlay may not show
   (see the limitations below). To keep frame generation on, use the
   [external window](#external-window-mode) instead.

The host alone shows nothing: install a mod, for instance the
[cheat menu](https://github.com/KillianG/gta6-cheat-menu), or build the example
with `-DGTA6_MOD_SDK_DEPLOY_EXAMPLE=ON`. In game, **F5** opens the menu once a
mod has added rows to it. The log is
`%LOCALAPPDATA%\darner\mods\gta6-mod-sdk\gta6-mod-sdk.log`.

With VIctory (Darner's name before `v2026.12.01`), the folder is
`%LOCALAPPDATA%\victory\mods` instead; build with
`-DGTA6_MOD_SDK_DEPLOY_DIR=%LOCALAPPDATA%\victory\mods`.

To uninstall, delete `gta6-mod-sdk.dll` and the `gta6-mod-sdk` folder from
`%LOCALAPPDATA%\darner\mods`.

## Game API

What the SDK can do in the title. A mod gets it with `victory_mod_game(host)`
and calls plain functions; the addresses, signatures and hooks stay in the SDK
(`src/game`), so a title update is fixed in one place.

| Feature | Calls | Status |
|---|---|---|
| Player | `player_position`, `waypoint`, `teleport_player` | ✅ Teleport works across the whole map, on foot |
| World clock | `world_time`, `set_world_time` | ✅ |
| Wallet | `wallet`, `add_cash` | ✅ The HUD counter redraws on the next purchase |
| God mode | `set_god_mode`, `god_mode`, `god_mode_counters` | ✅ Blocks the ped damage event for the local player: bullets, falls, explosions, vehicles |
| Unlimited ammo | `set_unlimited_ammo`, `unlimited_ammo`, `unlimited_ammo_counters` | ✅ The player's own weapons only, clip and reserve |
| Jam their guns | `set_jam_guns`, `jam_guns`, `jam_guns_counters` | ✅ Every weapon that is not the player's runs dry with its next shot, and a reload puts nothing in. No range, so allies in a mission lose their guns too; only while it is on. Weapons nobody holds are left alone. Added later: check `VICTORY_GAME_API_HAS(game, jam_guns_counters)` |
| Wanted level | `set_wanted_mode`, `wanted_mode`, `wanted_status` | 🚧 Normal, hide identity, never wanted. Works with known gaps, listed in the build notes |
| Weapons | `weapon_count`, `weapon_info`, `give_weapon`, `give_weapon_result`, `weapon_equipped` | ✅ Every weapon the title defines, named in the game's language |
| Vehicles | `vehicle_model_count`, `vehicle_model_info`, `spawn_vehicle`, `spawn_vehicle_result` | ⛔ Switched off: the vehicle is created but never inserted into the world, and the game crashes a little later |

`available(feature)` tells whether a feature's code matched this title build.
Calls return a `victory_game_result`, so a mod can say why something did not
happen (no player yet, no waypoint, not on foot, ...). How each binding works,
and every address it relies on, is written up in
[`docs/build-6AF783D4.md`](docs/build-6AF783D4.md).

## Menu API

One menu for every mod, opened with **F5**. A mod gets it with
`victory_mod_menu(host)`, adds rows in `on_load`, and is called back when the
player runs a row (**Enter**) or changes its value (**Left/Right**, **Shift**
for a large step). The SDK draws the panel, a description line for the
selected row, a status line, and short notices such as "mod loaded".

### Menu keys

The menu only reads the keyboard; it does not take keys away from the game.
The layer binds the arrow keys to the D-pad and Enter to the A button, so a
press in the menu also reaches the game. To use other keys, edit
`menu-keys.txt` in the SDK's folder (the one with the mods and the log). The
host writes it with the defaults the first time it runs and reads it again
within two seconds of a change, so no restart is needed.

```
Open = F5
Up = Up
Down = Down
Left = Left
Right = Right
Run = Enter
LargeStep = Shift
```

A key is `A`-`Z`, `0`-`9`, `F1`-`F24`, a name (`Up`, `Enter`, `Space`, `Tab`,
`Shift`, `Ctrl`, `Alt`, `Insert`, `Home`, `PageUp`, `Numpad0`-`Numpad9`,
`NumpadAdd`, ...) or a Windows virtual key code such as `0x6B`. A line that
cannot be read keeps its default and is named in the log. The hint line at the
bottom of the menu shows the keys in use. F9 (hot reload) is not part of this.

- `add_item`: a row with a label, a description and callbacks (`on_activate`,
  `on_adjust`, `value`, `describe`, `visible`).
- `add_info`: a line under the title, for a balance or a position.
- `set_status`, `notify`, `is_open`.

Rows belong to the mod that added them and go away when it unloads.

## Architecture

- Darner's native mod loader loads `gta6-mod-sdk.dll` from
  `%LOCALAPPDATA%\darner\mods`. It does so before the game creates its D3D12
  device, so the host can hook presentation for the overlay.
- The host loads every DLL in its `gta6-mod-sdk` subfolder. Darner does not
  look into subfolders. Each mod exports `victory_mod_query` and talks to the
  host through the stable C ABI in
  [`include/victory_mod_sdk.h`](include/victory_mod_sdk.h).
- D3D12, DXGI, MinHook, and Dear ImGui stay private to the host. Mods link the
  MSVC runtime statically, so the title's older runtime DLLs cannot break
  their C++ ABI.
- A crashing callback is caught (SEH) and disabled instead of being called again.
- **Hot reload:** rebuild a mod while the game runs and press **F9** in game.
  Mods whose DLL changed are unloaded, their hooks removed, and the new
  version loaded. The build moves the loaded DLL aside as `.dll.old`, which
  Windows allows, so it never fails on a locked file. A rebuilt host takes
  effect at the next start.

### External window mode

The overlay draws into the game's back buffers, which does not work with frame
generation. As an alternative, the host can draw the mods' text and rectangles
in a window of its own, placed over the game's window. Nothing of D3D12 or DXGI
is hooked in this mode, so it does not depend on how the game presents.

To turn it on, create an empty file named `external-window.txt` in
`%LOCALAPPDATA%\darner\mods\gta6-mod-sdk` and restart the game. Delete the file
to go back to the overlay. The log says which mode is active.

- Mods need no change: they get the same `victory_mod_frame`, with the game
  window's client size as width and height.
- The window is click-through, always on top and never takes focus. It is only
  as large as what the mods drew, and hidden when they draw nothing.
- Mods only get key presses, and the window only shows, while the game's window
  is the foreground window.
- `on_frame` runs on a thread of the host at about 60 Hz, not on the game's
  presenting thread.
- It needs a windowed or borderless game: an exclusive fullscreen game covers
  it. It does not appear in captures of the game alone.
- Text is drawn with GDI (Consolas), so it looks plainer than the overlay, and
  a translucent rectangle blends with what the mods drew under it, not with the
  game.

### API (ABI version 1)

Additions are append-only: structs carry their size, and the header's
`victory_mod_game` and `victory_mod_menu` return null on an older host.

- The game API and the menu API above.
- `on_load`, `on_frame`, `on_unload` callbacks.
- Text drawing and measuring during `on_frame`; per-frame keyboard state
  (Windows virtual-key codes, down and pressed).
- Logging into the host log.
- The mapped title image (`darner-image-*.dll`, or `victory-image-*.dll` under VIctory): base, size, wildcard byte
  pattern scan, guarded memory reads and writes.
- MinHook detours, owned by the mod and removed when it unloads.

## Write a mod

```cpp
#include <victory_mod_sdk.h>

static const victory_game_api* game;
static const victory_menu_api* menu;

static void VICTORY_MOD_CALL toggle_god_mode(void*) {
    const int on = !game->god_mode();
    if (game->set_god_mode(on) == VICTORY_GAME_OK) {
        menu->set_status(VICTORY_MENU_GOOD, on ? "God mode ON" : "God mode OFF");
    }
}

static void VICTORY_MOD_CALL on_load(const victory_mod_host_api* host) {
    game = victory_mod_game(host);
    menu = victory_mod_menu(host);
    if (!game || !menu) {
        return; // older host
    }
    victory_menu_item row = {};
    row.struct_size = sizeof(row);
    row.label = "God mode";
    row.description = "You take no damage.";
    row.on_activate = toggle_god_mode;
    menu->add_item(&row);
}

static const victory_mod_descriptor mod = {
    sizeof(victory_mod_descriptor),
    VICTORY_MOD_SDK_ABI_VERSION,
    "My Mod",
    "1.0.0",
    on_load,
    nullptr, // on_frame: per-frame work, text and rectangles of your own
    nullptr,
};

VICTORY_MOD_EXPORT const victory_mod_descriptor* VICTORY_MOD_CALL victory_mod_query() {
    return &mod;
}
```

Build it as an x64 DLL and put it in `%LOCALAPPDATA%\darner\mods\gta6-mod-sdk`.
[`examples/minimal`](examples/minimal/mod.cpp) is this mod with a value column
and an info line. For a mod in its own repository, see how
[gta6-cheat-menu](https://github.com/KillianG/gta6-cheat-menu) fetches this
header at a pinned commit and installs its DLL after each build, ready for F9.

**Adding to the game API.** Something the title can do that the API lacks
belongs in `src/game`, not in a mod: add the binding there with its signature
check, expose it at the end of `victory_game_api`, and write it up in the build
notes. Mods can still use `install_hook`, `scan_title` and the guarded memory
calls directly while they research one.

## Reverse-engineering tools

- [`docs/build-6AF783D4.md`](docs/build-6AF783D4.md): what is known about this
  build. It covers the local player, sector-encoded positions, the waypoint, the
  wallet (inventory items), the world clock, the vehicle pool, and the ped
  damage pipeline with its encrypted health.
- `tools/re-scripts/`: Python helpers.
  - Static, on the executable: disassemble a function with its `.pdata` bounds,
    find xrefs (calls, RIP-relative, pointers), search strings.
  - Live: read-only probes of the running process, plus a hardware data
    breakpoint tool (`hwbp.py`) that tells which instruction writes an address.
- `tools/re-scripts/scan/scan.go`: a read-only memory scanner for the running
  process. Build it with `go build`.
- `tools/victory-content`: an authoring tool for custom vehicle packages
  (glTF in, validated `.vmod` out). It is not wired into the game yet.

## Known limitations

- **Frame generation:** its proxy swap chain hides the back buffer the overlay
  draws into, so turn it off. The mods still run with frame
  generation on, but their on-screen text may not show. DLSS upscaling works
  either way. [External window mode](#external-window-mode) draws the mods'
  output without touching the swap chain and works with frame generation on.
- Since the SDK uses Darner's native mods folder, MFG Unlocker can be loaded
  alongside it.
- Only one title build is recognized (see above).

## Contributing

Issues and PRs are welcome, especially new game API functions with their
evidence (RVA, signature bytes, how it was found). Keep everything
signature-checked and fail-closed, and say which build you tested on.

## License

[MIT](LICENSE). MinHook (BSD-2-Clause) and Dear ImGui (MIT) are fetched at build
time under their own licenses.
