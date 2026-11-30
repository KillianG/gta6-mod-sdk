# GTA 6 Mod SDK

A native mod SDK that plugs into the mods folder of
[VIctory](https://github.com/trustno1-coder/VIctory-NVIDIA).

Write a mod as a plain x64 DLL against one small C header, drop it in a folder,
and it gets per-frame callbacks, an on-screen text overlay, keyboard input,
function hooks, and safe memory access into the running title. It ships with a
working **cheat menu** (god mode, teleport to waypoint, money, time of day) as a
real-world example.

It does not modify the title executable, the title archives, or VIctory itself,
and it contains no game files: you need your own copy. Single-player only.

> Status: experimental research SDK. Gameplay bindings are tied to one title
> build: image size `0x0B06D000`, build `6AF783D4`, Xbox Series `v1.0.2.1`.
> Every binding is signature-checked at load time and locks itself if the
> code does not match, instead of writing to the wrong place.

## Quick start

Requirements: Windows x64, Visual Studio 2022 (C++ workload), CMake 3.24+, Git,
and VIctory **`v2026.11.29.01` or later**, the first version with a native mods
folder.

1. Clone this repo:

   ```powershell
   git clone https://github.com/KillianG/gta6-mod-sdk.git
   ```

2. Build. The build also installs everything into VIctory's mods folder:

   ```powershell
   powershell -ExecutionPolicy Bypass -File .\gta6-mod-sdk\build.ps1
   ```

   ```
   %LOCALAPPDATA%\victory\mods\
     gta6-mod-sdk.dll          the host; VIctory loads it at every start
     gta6-mod-sdk\             the host loads every DLL in here
       CheatMenuMod.dll
       gta6-mod-sdk.log
   ```

   CMake fetches pinned versions of MinHook and Dear ImGui. To build without
   installing, configure with `-DGTA6_MOD_SDK_DEPLOY=OFF`. To install somewhere
   else, set `-DGTA6_MOD_SDK_DEPLOY_DIR=...`.

3. Turn frame generation off in VIctory, otherwise the overlay may not show
   (see the limitations below). To keep frame generation on, use the
   [external window](#external-window-mode) instead.

In game, press **F5** for the cheat menu. The log is
`%LOCALAPPDATA%\victory\mods\gta6-mod-sdk\gta6-mod-sdk.log`.

To uninstall, delete `gta6-mod-sdk.dll` and the `gta6-mod-sdk` folder from
`%LOCALAPPDATA%\victory\mods`.

## Cheat menu (`examples/cheat_menu`)

Arrow keys to move and to change values, **Enter** to run the selected row.

| Feature | Status |
|---|---|
| God mode (player) | ✅ Blocks the ped damage event for the local player: bullets, falls, explosions, vehicles. The row shows `blocked/seen` hit counters |
| Teleport to waypoint | ✅ Works across the whole map; the title streams the destination in |
| Add money | ✅ Cash goes up at once; the HUD shows it on the next purchase |
| Set time of day | ✅ |
| Spawn vehicle | ⛔ Hidden for now: the vehicle is created but never inserted into the world, and the game crashes a little later. The code is still there, behind `vehicle_spawn_enabled` in `mod.cpp` |
| God mode (vehicle), weapons | 🚧 Research in progress |

How the god mode works, and every address it relies on, is written up in
[`docs/build-6AF783D4.md`](docs/build-6AF783D4.md).

## Architecture

- VIctory's native mod loader loads `gta6-mod-sdk.dll` from
  `%LOCALAPPDATA%\victory\mods`. It does so before the game creates its D3D12
  device, so the host can hook presentation for the overlay.
- The host loads every DLL in its `gta6-mod-sdk` subfolder. VIctory does not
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
`%LOCALAPPDATA%\victory\mods\gta6-mod-sdk` and restart the game. Delete the file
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

- `on_load`, `on_frame`, `on_unload` callbacks.
- Text drawing and measuring during `on_frame`; per-frame keyboard state
  (Windows virtual-key codes, down and pressed).
- Logging into the host log.
- The mapped title image (`victory-image-*.dll`): base, size, wildcard byte
  pattern scan, guarded memory reads and writes.
- MinHook detours, owned by the mod and removed when it unloads.

## Write a mod

```cpp
#include <victory_mod_sdk.h>

static void VICTORY_MOD_CALL on_load(const victory_mod_host_api* host) {
    host->log(VICTORY_MOD_LOG_INFO, "My mod loaded");
}

static void VICTORY_MOD_CALL on_frame(const victory_mod_frame* frame) {
    frame->draw_text(40, 40, 32, 0xFFFFFFFF, "my mod");
}

static const victory_mod_descriptor mod = {
    sizeof(victory_mod_descriptor),
    VICTORY_MOD_SDK_ABI_VERSION,
    "My Mod",
    "1.0.0",
    on_load,
    on_frame,
    nullptr,
};

VICTORY_MOD_EXPORT const victory_mod_descriptor* VICTORY_MOD_CALL victory_mod_query() {
    return &mod;
}
```

Build it as an x64 DLL and put it in `%LOCALAPPDATA%\victory\mods\gta6-mod-sdk`.
The easiest way is to copy the `cheat_menu_mod` target in `CMakeLists.txt`,
including its `gta6_mod_sdk_deploy(...)` line: every build then installs the
mod, ready for F9.

`examples/cheat_menu` is the reference mod. It shows signature-checked
bindings, hooks on title functions, guarded calls into title code, and work
deferred to the title's own thread.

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
- Since the SDK uses VIctory's native mods folder, MFG Unlocker can be loaded
  alongside it.
- Only one title build is recognized (see above).

## Contributing

Issues and PRs are welcome, especially new bindings with their evidence (RVA,
signature bytes, how it was found). Keep everything signature-checked and
fail-closed, and say which build you tested on.

## License

[MIT](LICENSE). MinHook (BSD-2-Clause) and Dear ImGui (MIT) are fetched at build
time under their own licenses.
