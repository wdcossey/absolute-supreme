# Running under Wine, Proton or CrossOver (Linux, macOS)

**Status: runs on Linux (Lutris) and macOS (CrossOver).** Menus, races, music, sound and the no-CD redirect
work on both, and so does a DualSense on Linux. Use the Vulkan renderer: it is the fastest on both (see
[Linux: tested setup](#linux-tested-setup-lutris) and [macOS: tested setup](#macos-tested-setup-crossover)).
Not tested yet: Proton through Steam, the D3D9 renderer under Wine, and a pad on macOS.
The rest of this guide is from static analysis of the game's binaries (`Ghidra`, all 45 executables and
DLLs); rows confirmed in a real run are marked **Tested**.

The aim is the same as on Windows: the original game, unmodified, with our DLLs added next to it.

## How the pieces stack

```
Supreme.exe -> our dinput.dll (the loader) -> Supreme.asi
            -> sr.dll -> srDD_Vulkan.dll -> winevulkan -> the driver (MoltenVK on macOS)
                      or srDD_D3D9.dll  -> Wine's d3d9, or DXVK's
```

Vulkan is the default; D3D9 is used by itself where Vulkan does not work. **This is new (December 2026) and has
not been run under Wine yet.** The tests below were done with the setup before it, in which dxwrapper loaded
`Supreme.asi` and DirectX 7 was the default ([archive/dxwrapper](../archive/dxwrapper/README.md)):

```
Supreme.exe -> sr.dll -> srDD_DirectX7.dll (Direct3D 7)
            -> our ddraw.dll (dxwrapper stub) -> dxwrapper Dd7to9 -> d3d9.dll
               -> Wine's d3d9 (wined3d, OpenGL or Vulkan)   or   DXVK's d3d9 (Vulkan)
               -> on macOS: MoltenVK, or CrossOver's D3DMetal
```

So the game still "sees" DirectX 7 (the path all our fixes are built and tested on), while the real work is done
by Direct3D 9 underneath. Only one renderer is used: `Supreme.asi` pins it (`[Display] Renderer`, default
`DirectX7`), so the OpenGL, Glide and software drivers never load, even if `rd_config.txt` names one.

With `Renderer = Vulkan` the chain is much shorter: `sr.dll -> srDD_Vulkan.dll -> winevulkan -> the driver`
(MoltenVK on macOS). Direct3D, dxwrapper's conversion and DXVK then play no part in the picture.

## Setup (Wine)

1. A Wine with 32-bit support. On Linux any current Wine works. On macOS use Wine 9+ in WoW64 mode or
   CrossOver 23+ (macOS has no 32-bit libraries, so the old 32-bit Wine is not an option).
2. Install the game into the prefix (or copy an installed game folder) and set it up as on Windows (README:
   CD files, `deploy/deploy.ps1` or the player zip).
3. **Tell Wine to use our `dinput.dll`.** Wine prefers its own built-in version, and then `Supreme.asi` never
   loads (a `ddraw` override from an older setup does no harm):
   ```
   WINEDLLOVERRIDES="dinput=n,b" wine Supreme.exe
   ```
   `deploy/wine/supreme.sh` does this (copy it into the game folder). Or set `dinput` to
   "Native then Builtin" in `winecfg` > Libraries.
4. Optional: DXVK for Direct3D 9 on Vulkan (`winetricks dxvk`, or DXVK's 32-bit `d3d9.dll` in the game
   folder with `d3d9=n,b` added to the overrides). Without it Wine's own d3d9 is used.

**Proton (Steam Deck / Steam on Linux):** add `Supreme.exe` as a non-Steam game and set its launch options to
`WINEDLLOVERRIDES="dinput=n,b" %command%`. Proton ships DXVK already.

**CrossOver (macOS / Linux):** create a bottle, then in the bottle's Wine configuration set
`dinput` to "Native then Builtin". Step by step, as tested: [macOS: tested setup](#macos-tested-setup-crossover).

**Plain Wine on macOS:** Homebrew's `wine-stable` and `wine@devel` casks were disabled on 2026-09-01 (they fail
the Gatekeeper check). Use the WineHQ macOS builds from the Gcenx/macOS_Wine_builds releases (unpack, then
`xattr -dr com.apple.quarantine` on the app) and point `supreme.sh` at it with `WINE=/path/to/wine`. Not
tested yet: the tested macOS route is CrossOver.

## Linux: tested setup (Lutris)

Tested 2026-12-21: Fedora 45, NVIDIA RTX 5080 (driver 620.85), 3840x2160 at 240 Hz, Lutris with the
umu / wine-ge-8-26 runner. Plain Fedora Wine 11.23 never got as far as the game: creating the prefix hung
(`wine.inf`, rpcss did not start). That was not looked into, since Lutris works.

1. **Add the game:** Add Game > Add locally installed game, runner **Wine**, executable `Supreme.exe`, working
   directory the game folder. Options such as `--play village/medium --fps` go in Arguments.
2. **Overrides:** Runner options > DLL overrides: `ddraw` = `n,b` and `dinput` = `n,b`.
3. **Renderer:** set `Renderer = Vulkan` in `Supreme.ini` (`[Display]`), or add `--renderer Vulkan`.
4. **DXVK:** leave it on (Lutris's default) if you stay with DirectX7. It makes no difference to Vulkan.

| Setup (night race, 3840x2160) | Race fps |
|---|---|
| DirectX7 via dxwrapper, DXVK off (wined3d) | 26-33, visibly choppy |
| DirectX7 via dxwrapper, DXVK on | about 150-190 |
| `srDD_Vulkan.dll`, with or without `srVP_Modern.dll` | 240 (vsync) |
| `srDD_Vulkan.dll` + `srVP_Modern.dll`, vsync off | 350-470 |

**What worked:** the menu video, races from the menus and with `--play`, race music and effects, `--res` at the
desktop resolution, and the DualSense (steering, stance and jump).

**Known issues on Linux:**
- `--profile` used to crash the game: under Wine, driver code could leave its own x87 rounding mode behind.
  `srDD_Vulkan` now puts the game's setting back (#56). The other renderers were not tried with `--profile`.
- Restarting from the pause menu a few times in a `--play` ride can crash the game. This is a bug in the game
  itself, the same on every platform (#48).

## macOS: tested setup (CrossOver)

Tested 2026-12-20: Apple M6 (12 cores), macOS 27.2, CrossOver 26.3, Rosetta 2 installed.

1. **Make a bottle:** Bottle > New Bottle, name `Supreme`, template **Windows 10 64-bit** (runs the 32-bit
   game through WoW64).
2. **Overrides:** select the bottle > Wine Configuration > Libraries. Add `dinput` and check it
   shows `(native, builtin)`. From a terminal instead:
   ```
   CXWINE=~/Applications/CrossOver.app/Contents/SharedSupport/CrossOver/bin/wine   # or /Applications/...
   "$CXWINE" --bottle Supreme reg add 'HKCU\Software\Wine\DllOverrides' /v dinput /d native,builtin /f
   ```
3. **Run:** Run Command > browse to `Supreme.exe` (the game folder can stay in your Mac home: the bottle sees
   it as a drive letter, `Y:` here) and save it as a launcher. From a terminal, straight into a race:
   ```
   "$CXWINE" --bottle Supreme --cx-app 'Y:\<path>\Supreme\Supreme.exe' --play
   ```
4. **Leave D3DMetal and DXVK at their defaults.** They handle Direct3D 10-12; this chain ends in Direct3D 9,
   which goes through CrossOver's wined3d either way.

**What worked** (all from `Supreme.log`):

| Check | Result |
|---|---|
| Overrides | `==== Supreme.asi dev loaded`: dxwrapper and `Supreme.asi` load. |
| Fresh install | `rd_config.txt was missing ...: created it with DirectX7, 2560x1440, 32 bit, card 3`. |
| Renderer | `Renderer: DirectX7 device 3 of 4`, same 4-device list as Windows. `card_id 3` = T&L HAL. |
| File hooks | `File redirect: 3 imports patched`, overrides and `Stock data fixes: 8 of 13 applied`. Wine's built-in `msvcrt` is fine: no native copy needed. |
| No-CD redirect | `cd C:\data/anims/snow.hms -> y:\<path>\supreme\data\anims\snow.hms` and the race music (`*.adp`). |
| Sound and music | Play through waveOut / CoreAudio. |
| Keyboard | `DirectInput filter (joysticks)`: system mouse + `Wine Keyboard`. |
| Display modes | 2560x1440 and 1920x1080 both opened fullscreen. |

**Race speed: use the Vulkan renderer and srVP_Modern.** With the default chain (Direct3D 7 -> dxwrapper ->
Direct3D 9 -> wined3d -> OpenGL on Metal), menus run at about 50 fps but races at only 8-10 fps. The
2026-12-21 tests found why: `--profile` showed the game thread spending about half its time in the game's 1999
x87 geometry code (`srVP_PentiumII.dll`), which runs slowly under CrossOver's x86 translation. The cause was not
the frame-buffer lock first suspected (#42).

| Setup | Race fps (Apple M6, 2560x1440) |
|---|---|
| DirectX7 via dxwrapper (default) | 8-10 |
| `srDD_Vulkan.dll` (`Renderer = Vulkan`) | 25-35 |
| `srDD_Vulkan.dll` + `srVP_Modern.dll` | 47-60, 90+ in places |

Both come with the zip (next to `Supreme.exe`); set `Renderer = Vulkan` in
`Supreme.ini` (`[Display]`), or start with `--renderer Vulkan` for one launch. `--fps` shows the frame rate.
On a Mac the F-keys (F9 overlay, F12 screenshot) need **fn**.

**Known issues on macOS:**
- `--profile` crashes the game under CrossOver: pausing the thread hundreds of times a second corrupts it
  (the game jumps to an address made of float data). The fix that helped on Linux (#56) has not been tried
  here, so `Supreme.asi` refuses to start the profiler under Wine
  on macOS; `SUPREME_PROFILE_WINE=1` forces it.
- Instant play (`--play`) crashes when it goes back to the menus (after a race, or on a second restart). This
  is a bug in the game and happens on every platform; see #48.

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
| Rendering | `srDD_DirectX7.dll` loads `ddraw.dll` at run time (no static import). One device list per display: `Direct3D HAL`, `Direct3D T&L HAL`; `card_id` indexes it. dxwrapper builds that list itself, so it matches Windows unless the number of displays differs. | Our dxwrapper chain, as above. `card_id` is checked and logged. **Tested (macOS):** same 4-device list as Windows; works, but races are slow (8-10 FPS, see the macOS section). **Tested (Linux):** works at 3840x2160; fast only with DXVK. |
| Display modes | The game only opens modes the monitor lists, otherwise drops to 640x480 ("Cant open required display mode" in `HMGEHLOG.TXT`). | Wine on Wayland/XWayland and macOS list fewer modes. Use `--res` with a listed mode, or a Wine virtual desktop. `DdrawUseNativeResolution` keeps the output sharp. **Tested (Linux):** 3840x2160 opens. |
| Fullscreen | The D3D7 renderer always asks for exclusive fullscreen. | Usually fine; dxwrapper's windowed/borderless settings (deploy/README.md) are the fallback. |
| Sound | `HMG_Sound.dll` is the MIDAS Digital Audio System (Housemarque's own, 1998). It can use DirectSound (loads `dsound.dll` at run time) but on Windows today it plays through **waveOut** (`winmm`): `dsound.dll` is never loaded. | waveOut is well supported (PulseAudio/PipeWire, CoreAudio). **Tested (macOS, Linux): works.** |
| Keyboard / pad | DirectInput 5 (`HMG_Cetsup_DI.dll`, one import: `DirectInputCreateA`) and `joyGetPosEx`. Our controller code uses `joyGetPosEx` + `SendInput`. | Wine's dinput/winmm sit on SDL, hidraw or evdev. Button numbers can differ from Windows: check the device list in the log and the `[Controller]` numbers. Wine also reports the pad's axes and buttons in its own order, which `Supreme.asi` corrects (#53). **Tested (Linux): DualSense works.** |
| CD / music | `Main_Menu.dll` and `Supreme_Game.dll` walk `GetLogicalDriveStringsA` and `fopen` each drive for the music and `snow.hms`. | Our redirect answers those probes from the game folder (`[CD] Redirect`). Wine's drive letters (`C:`, `Z:`) are probed like any other. **Tested (macOS, Linux): works.** |
| File hooks | `Supreme.asi` hooks `CreateFileA/W` in `msvcrt.dll` and the game modules (overrides, stock fixes, no-CD). | **Tested (macOS, CrossOver 26.3): works** with Wine's built-in `msvcrt` (`File redirect: 3 imports patched`, music and `snow.hms` found). If another Wine shows `0 imports patched` or the music is missing, use a native `msvcrt.dll`. |
| Startup dialog, intro | `Display_Config.exe` (MFC42) and `Intro_Video.exe` (Video for Windows + Indeo 5) | Both are skipped by default (`[General] SkipConfigDialog`). Wine has no Indeo 5 codec, so the intro would not play anyway. |
| C++ runtime | `MSVCRT.dll` (103 functions), `MSVCP60.dll` (228) | Wine has built-ins for both; native copies are the fallback. |
| CPU | `sr.dll` probes every `srVP_*` vertex pipeline with `CPUID` and picks one (on a current Intel/AMD PC: `srVP_PentiumII`, x87 + MMX). `Supreme_Game.dll` has a small 3DNow! path. | Fine on x86 Linux. On Apple Silicon, Rosetta 2 translates x87/MMX (no 3DNow!, so that path is skipped). x87-heavy code (50k x87 instructions) runs slower there. **Tested (Apple M6):** this is the bottleneck. About half of the game thread's time goes to `srVP_PentiumII`; `srVP_Modern.dll` (SSE2) replaces it. |
| Registry | `sr.dll` and `HMG_OSD.dll` keep settings under `HKCU\Software\Hybrid`. | Fine. |
| Threads, timers, sync | Named mutex "Supreme Snowboarding", file mappings, `QueryPerformanceCounter`, `timeGetTime`, thread priorities. | Fine. |
| Network | Winsock (`HMG_Tenor_WSA.dll`, `Supreme_Server.dll`) | Not looked at yet (network play is a later topic). |

## Known unknowns

- Proton through Steam: not run yet (Lutris's Wine-GE runner was used on Linux).
- The D3D9 renderer (`srDD_D3D9.dll`) under Wine, with and without DXVK.
- X11 versus Wayland on Linux: the test did not record which one was used, or how their mode lists differ.
- The pad on macOS (none was connected in the test).
- Plain Wine on Linux (prefix creation hung) and on macOS: no game run yet.

Answered by the tests: Wine's built-in `msvcrt` works with the `CreateFileA/W` hook, and the slow macOS races came
from the x87 vertex pipeline, not from a per-frame sync.
