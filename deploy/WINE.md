# Running under Wine, Proton or CrossOver (Linux, macOS)

**Status: prepared, not yet tested under Wine.** Everything below comes from static analysis of the game's
binaries (`Ghidra`, all 45 executables and DLLs) and from what `Supreme.asi` now does on Windows. The first
real runs on Linux (Fedora) and macOS will turn this into a tested guide; expect a few workarounds.

The aim is the same as on Windows: the original game, unmodified, with our DLLs added next to it.

## How the pieces stack

```
Supreme.exe -> sr.dll -> srDD_DirectX7.dll (Direct3D 7)
            -> our ddraw.dll (dxwrapper stub) -> dxwrapper Dd7to9 -> d3d9.dll
               -> Wine's d3d9 (wined3d, OpenGL or Vulkan)   or   DXVK's d3d9 (Vulkan)
               -> on macOS: MoltenVK, or CrossOver's D3DMetal
```

So the game still "sees" DirectX 7 (the path all our fixes are built and tested on), while the real work is done
by Direct3D 9 underneath. Only that one renderer is used: `Supreme.asi` pins it (`[Display] Renderer =
DirectX7`), so the OpenGL, Glide and software drivers never load, even if `rd_config.txt` names one.

## Setup (Wine)

1. A Wine with 32-bit support. On Linux any current Wine works. On macOS use Wine 9+ in WoW64 mode or
   CrossOver 23+ (macOS has no 32-bit libraries, so the old 32-bit Wine is not an option).
2. Install the game into the prefix (or copy an installed game folder) and set it up as on Windows (README:
   CD files, `deploy/deploy.ps1` or the player zip).
3. **Tell Wine to use our `ddraw.dll` and `dinput.dll`.** Wine prefers its own built-in versions, and then
   dxwrapper and `Supreme.asi` never load:
   ```
   WINEDLLOVERRIDES="ddraw,dinput=n,b" wine Supreme.exe
   ```
   `deploy/wine/supreme.sh` does this (copy it into the game folder). Or set both DLLs to
   "Native then Builtin" in `winecfg` > Libraries.
4. Optional: DXVK for Direct3D 9 on Vulkan (`winetricks dxvk`, or DXVK's 32-bit `d3d9.dll` in the game
   folder with `d3d9=n,b` added to the overrides). Without it Wine's own d3d9 is used.

**Proton (Steam Deck / Steam on Linux):** add `Supreme.exe` as a non-Steam game and set its launch options to
`WINEDLLOVERRIDES="ddraw,dinput=n,b" %command%`. Proton ships DXVK already.

**CrossOver (macOS / Linux):** create a 32-bit-capable bottle, install the game, then in the bottle's Wine
configuration set `ddraw` and `dinput` to "Native then Builtin".

## First run checklist

`Supreme.log` (next to `Supreme.exe`) shows whether each part came up. Look for:

| Line in Supreme.log | Means |
|---|---|
| `==== Supreme.asi ... loaded` | the overrides work: our DLLs loaded |
| `rd_config.txt was missing ...: created it` | fresh install: settings written (`Display_Config.exe` never ran) |
| `Renderer: DirectX7 device 3 of 4` + the device list | the renderer opened its device |
| `WARNING: card_id N is not in DirectX7's device list` | set `card_id` in `rd_config.txt` (or `--card N`) to a listed T&L HAL device |
| `File redirect: N imports patched` | per-launch overrides, stock-data fixes and no-CD redirect are active |
| `cd ... -> ...snow.hms` | the menu video was found (no-CD redirect works) |
| `DirectInput filter (joysticks): installed` and the device list | keyboard and pad were found |

Useful extras: `--engine-log` (the engine's own `HMGEHLOG.TXT`), `WINEDEBUG=+loaddll` (which DLLs loaded
from where), `--res WxH` to match a mode the (virtual) monitor offers.

## What the game needs from Wine (audit)

From the imports of every module a race actually loads (26 of the 45 binaries), plus what they load at run time.

| Area | What the game does | Under Wine |
|---|---|---|
| Rendering | `srDD_DirectX7.dll` loads `ddraw.dll` at run time (no static import). One device list per display: `Direct3D HAL`, `Direct3D T&L HAL`; `card_id` indexes it. dxwrapper builds that list itself, so it matches Windows unless the number of displays differs. | Our dxwrapper chain, as above. `card_id` is checked and logged. |
| Display modes | The game only opens modes the monitor lists, otherwise drops to 640x480 ("Cant open required display mode" in `HMGEHLOG.TXT`). | Wine on Wayland/XWayland and macOS list fewer modes. Use `--res` with a listed mode, or a Wine virtual desktop. `DdrawUseNativeResolution` keeps the output sharp. |
| Fullscreen | The D3D7 renderer always asks for exclusive fullscreen. | Usually fine; dxwrapper's windowed/borderless settings (deploy/README.md) are the fallback. |
| Sound | `HMG_Sound.dll` is the MIDAS Digital Audio System (Housemarque's own, 1998). It can use DirectSound (loads `dsound.dll` at run time) but on Windows today it plays through **waveOut** (`winmm`): `dsound.dll` is never loaded. | waveOut is well supported (PulseAudio/PipeWire, CoreAudio). |
| Keyboard / pad | DirectInput 5 (`HMG_Cetsup_DI.dll`, one import: `DirectInputCreateA`) and `joyGetPosEx`. Our controller code uses `joyGetPosEx` + `SendInput`. | Wine's dinput/winmm sit on SDL, hidraw or evdev. Button numbers can differ from Windows: check the device list in the log and the `[Controller]` numbers. |
| CD / music | `Main_Menu.dll` and `Supreme_Game.dll` walk `GetLogicalDriveStringsA` and `fopen` each drive for the music and `snow.hms`. | Our redirect answers those probes from the game folder (`[CD] Redirect`). Wine's drive letters (`C:`, `Z:`) are probed like any other. |
| File hooks | `Supreme.asi` hooks `CreateFileA/W` in `msvcrt.dll` and the game modules (overrides, stock fixes, no-CD). | **To check first:** Wine's built-in `msvcrt` must import `CreateFileA/W` for the hook to catch it. If `File redirect: 0 imports patched` or the music is missing, use a native `msvcrt.dll`. |
| Startup dialog, intro | `Display_Config.exe` (MFC42) and `Intro_Video.exe` (Video for Windows + Indeo 5) | Both are skipped by default (`[General] SkipConfigDialog`). Wine has no Indeo 5 codec, so the intro would not play anyway. |
| C++ runtime | `MSVCRT.dll` (103 functions), `MSVCP60.dll` (228) | Wine has built-ins for both; native copies are the fallback. |
| CPU | `sr.dll` probes every `srVP_*` vertex pipeline with `CPUID` and picks one (on a current Intel/AMD PC: `srVP_PentiumII`, x87 + MMX). `Supreme_Game.dll` has a small 3DNow! path. | Fine on x86 Linux. On Apple Silicon, Rosetta 2 translates x87/MMX (no 3DNow!, so that path is skipped). x87-heavy code (50k x87 instructions) runs slower there. |
| Registry | `sr.dll` and `HMG_OSD.dll` keep settings under `HKCU\Software\Hybrid`. | Fine. |
| Threads, timers, sync | Named mutex "Supreme Snowboarding", file mappings, `QueryPerformanceCounter`, `timeGetTime`, thread priorities. | Fine. |
| Network | Winsock (`HMG_Tenor_WSA.dll`, `Supreme_Server.dll`) | Not looked at yet (network play is a later topic). |

## Known unknowns

- Whether Wine's built-in `msvcrt` lets the `CreateFileA/W` hook see the game's file opens (see above).
- The pad's button numbering under each Wine input backend.
- Mode lists on Wayland and macOS, and how the game's mode check reacts.
- Performance of x87 code under Rosetta 2 (Apple Silicon).
