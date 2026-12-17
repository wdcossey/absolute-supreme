# Supreme.asi

Fixes for Supreme Snowboarding / Boarder Zone (Housemarque, 1999) on modern Windows,
loaded as an ASI plugin by [dxwrapper](https://github.com/elishacloud/dxwrapper).

## Features

| Feature | Setting | Notes |
|---|---|---|
| DirectInput device filter | `[DirectInput] DeviceFilter` | Fixes the start-up crash on PCs with many HID devices. Keeps gamepads working. |

## Build

Requires Visual Studio 2022/2026 with the C++ workload and CMake 3.25+.

```
cmake -S . -B build -G "Visual Studio 18 2026" -A Win32 -DSUPREME_GAME_DIR="<GAME_DIR>"
cmake --build build --config Release
```

`SUPREME_GAME_DIR` is optional; when set, each build copies `Supreme.asi` into the game
folder (and `Supreme.ini` if it is not there yet).

## Install

1. Put dxwrapper in the game folder: its `stub.dll` renamed to `ddraw.dll`, `dxwrapper.dll`, `dxwrapper.ini`.
2. In `dxwrapper.ini` set `Dd7to9 = 1` and `LoadPlugins = 1`.
3. Copy `Supreme.asi` and `Supreme.ini` next to `Supreme.exe`.
