# Supreme.asi

Fixes for Supreme Snowboarding / Boarder Zone (Housemarque, 1999) on modern Windows,
loaded by our own `dinput.dll` ([loader](../loader/README.md)).

## Features

| Feature | Setting | Notes |
|---|---|---|
| Skip startup dialog | `[General] SkipConfigDialog` | Hooks `_spawnl`; hold Shift at start-up to show `Display_Config.exe`. No game files replaced. A fresh install has no `rd_config.txt` (only the dialog writes it), so one is created at the desktop resolution (naming DirectX 7, so that the game still starts without this plugin). |
| One renderer | `[Display] Renderer` / `--renderer` | Pins the renderer (default `Vulkan`) whatever `rd_config.txt` says, and stops `sr.dll` loading the other `srDD_*` drivers. Logs the device list and warns if `card_id` is not in it. `Vulkan` and `D3D9` are our own `srDD_Vulkan.dll` / `srDD_D3D9.dll` ([srdd](../srdd/README.md), card 0): the one from `Supreme.ini` is tested at start-up (`srDDProbe`) and falls back Vulkan, D3D9, DirectX7. `DirectX9` is another name for `D3D9`. |
| Command-line settings | `--res`, `--lang`, `--intro`, ... (`--help`) | Per-launch overrides; config files on disk are never changed. |
| Engine log | `[General] EngineLog` / `--engine-log` | Turns on Housemarque's own debug log (`HMGEHLOG.TXT`). |
| Playing without the CD | `[CD] Redirect` | Race music and the menu videos play from the game folder, wherever it is: the game's drive-by-drive search is answered on the first probe (after the 2003 community Supreme Music Fix). |
| DirectInput device filter | `[DirectInput] DeviceFilter` | Fixes the start-up crash on PCs with many HID devices. Keeps gamepads working. |

The other settings (widescreen, gamepad, replays, benchmark, fixes) are in the
[main README](../README.md#settings-and-command-line).

## Command line

Settings can be overridden per launch; nothing on disk is changed. Run `Supreme.exe --help` for the full list.

```
Supreme.exe --res 1920x1080 --render-distance 600
Supreme.exe --lang German --intro off --engine-log
Supreme.exe --file Data/Detail_Config.txt:player_shadow=0 --set DirectInput.DeviceFilter=all
Supreme.exe --file Data/General/ingamecamera.txt:in_game_camera.min_height=1
Supreme.exe --config        (show the original Startup Options dialog)
```

`--file PATH:KEY=VALUE`: a plain `KEY` changes that key everywhere in the file. `BLOCK.KEY` changes it only
directly inside blocks named `BLOCK` (`OUTER.INNER.KEY` for nested blocks; every block of that name; added to
the block if missing). The full rules are in `src/file_redirect.hpp`.

How it works: the overridden config files (`rd_config.txt`, `Data/Detail_Config.txt`, ...) are opened through
a `CreateFileA/W` hook that serves a merged copy from `%TEMP%\SupremeAsi\<pid>\`. Writes the game makes to
those files (it rewrites `Data/Sound_Config.txt` on every launch) go to the copy too.

The game's own developer flag `-p` (start straight in a practice race, menus disabled) is the only thing
`Supreme.exe` itself parses; it must come first on the command line. Our flags use `--` so they never clash.

Our renderers run as a borderless window over the whole screen. The game's own DirectX 7 renderer always takes
exclusive fullscreen.

## Build

Requires Visual Studio 2022/2026 with the C++ workload and CMake 3.25+.

```
cmake -S . -B build -G "Visual Studio 18 2026" -A Win32 -DSUPREME_GAME_DIR="<GAME_DIR>"
cmake --build build --config Release
```

`SUPREME_GAME_DIR` is optional; when set, each build copies `Supreme.asi` into the game
folder (and `Supreme.ini` if it is not there yet).

## Install

Copy `dinput.dll`, `Supreme.asi`, `Supreme.ini` and the renderers next to `Supreme.exe`, or run
`deploy/deploy.ps1` ([deploy/README.md](../deploy/README.md)). `HMG_Cetsup_DI.dll` imports DINPUT.dll
statically, so our `dinput.dll` loads `Supreme.asi` at process start, before the game initialises DirectInput.
