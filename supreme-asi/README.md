# Supreme.asi

Fixes for Supreme Snowboarding / Boarder Zone (Housemarque, 1999) on modern Windows,
loaded as an ASI plugin by [dxwrapper](https://github.com/elishacloud/dxwrapper).

## Features

| Feature | Setting | Notes |
|---|---|---|
| Skip startup dialog | `[General] SkipConfigDialog` | Hooks `_spawnl`; hold Shift at start-up to show `Display_Config.exe`. No game files replaced. A fresh install has no `rd_config.txt` (only the dialog writes it), so one is created with DirectX 7 at the desktop resolution. |
| One renderer | `[Display] Renderer` / `--renderer` | Pins the renderer (default `DirectX7`, the tested path) whatever `rd_config.txt` says, and stops `sr.dll` loading the other `srDD_*` drivers. Logs the device list and warns if `card_id` is not in it. `Vulkan` and `D3D9` select our own `srDD_Vulkan.dll` / `srDD_D3D9.dll` ([srdd](../srdd/README.md), experimental, card 0). `DirectX9` is another name for `D3D9`. |
| Command-line settings | `--res`, `--lang`, `--intro`, ... (`--help`) | Per-launch overrides; config files on disk are never changed. |
| Engine log | `[General] EngineLog` / `--engine-log` | Turns on Housemarque's own debug log (`HMGEHLOG.TXT`). |
| Race music fix | `[Music] FixPaths` | Race music plays wherever the game is installed: the game's drive-by-drive search is answered on the first probe (after the 2003 community Supreme Music Fix). |
| DirectInput device filter | `[DirectInput] DeviceFilter` | Fixes the start-up crash on PCs with many HID devices. Keeps gamepads working. |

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

Windowed / borderless: the game's DirectX 7 renderer always takes exclusive fullscreen, so this is done by
dxwrapper (`EnableWindowMode`, `FullscreenWindowMode` in `dxwrapper.ini`), not by a command-line flag.
## Build

Requires Visual Studio 2022/2026 with the C++ workload and CMake 3.25+.

```
cmake -S . -B build -G "Visual Studio 18 2026" -A Win32 -DSUPREME_GAME_DIR="<GAME_DIR>"
cmake --build build --config Release
```

`SUPREME_GAME_DIR` is optional; when set, each build copies `Supreme.asi` into the game
folder (and `Supreme.ini` if it is not there yet).

## Install

1. Put dxwrapper in the game folder: `dxwrapper.dll`, `dxwrapper.ini`, and its `stub.dll` copied **twice**,
   as `dinput.dll` and `ddraw.dll`.
   - `dinput.dll` matters: `HMG_Cetsup_DI.dll` imports DINPUT.dll statically, so this stub loads at process
     start and dxwrapper loads `Supreme.asi` before the game initialises DirectInput. The game only loads
     `ddraw.dll` later, with its renderer, which is too late for the input fix.
   - `ddraw.dll` routes rendering through dxwrapper (DirectX 7 -> Direct3D 9).
2. In `dxwrapper.ini` set `Dd7to9 = 1` and `LoadPlugins = 1`.
3. Copy `Supreme.asi` and `Supreme.ini` next to `Supreme.exe`.
