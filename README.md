# Absolute Supreme

![Absolute Supreme: Supreme Snowboarding enhancement project](assets/banner.jpg)

[![CI](https://github.com/wdcossey/absolute-supreme/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/wdcossey/absolute-supreme/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/wdcossey/absolute-supreme?include_prereleases&label=release)](https://github.com/wdcossey/absolute-supreme/releases)
[![Issues](https://img.shields.io/github/issues/wdcossey/absolute-supreme)](https://github.com/wdcossey/absolute-supreme/issues)
[![Licence: MIT](https://img.shields.io/badge/licence-MIT-blue)](LICENSE)
![Windows, macOS, Linux](https://img.shields.io/badge/runs%20on-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey)

Play **Supreme Snowboarding** (Housemarque, 1999; called *Boarder Zone* in the US) on a modern PC, on
Windows, macOS or Linux. You need your own copy of the game; nothing of the game's is included, changed
or cracked (see [why](#why-it-stays-pure)).

## What you get

- **It starts.** The original crashes at start-up on many modern PCs (those with RGB lighting, gaming
  keyboards and other USB gadgets). Fixed.
- **Sharp picture.** Any resolution up to 4K, smooth edges (anti-aliasing), crisp textures into the
  distance, no tearing, and Alt+Tab is instant.
- **Widescreen.** Races fill a 16:9 or ultrawide screen by showing more at the sides, not by
  stretching the picture.
- **Gamepad in the menus**, not only in races, plus camera zoom on the shoulder buttons
  ([controls](#controls)).
- **No CD needed** once you have [copied a few files off your disc](#playing-without-the-cd).
- **Straight into the game.** The old settings window at start-up is skipped (hold **Shift** while
  starting to see it).
- **Fast, also on a Mac or Linux:** our own Vulkan renderer (`srDD_Vulkan.dll`; Direct3D 9 where Vulkan
  isn't available) and faster geometry code (`srVP_Modern.dll`; delete it to go back).

## Why it stays pure

Over the years the game was kept alive with hex-edited `.exe` files, cracked no-CD builds, re-saved data
files and converted videos. They work, but each one changes the game a little differently, they clash,
they are hard to undo, and after a few of them nobody can say what the original was any more (even the
`Supreme.exe` 1.035 files going round differ from the official one).

So the rule here is: **not one of the game's own files is changed or replaced.**

- **Added files only.** A small loader (`dinput.dll`) starts with the game and loads the plug-in with the
  fixes (`Supreme.asi`). The game's engine picks its renderer from separate files; we add two of our own.
- **Fixes in memory, while the game runs.** The plug-in answers a question differently (which input
  devices exist, where the music is), points a file request elsewhere, or wraps one function. Before
  it changes any of the game's code in memory it checks the bytes are exactly the expected ones; on
  another build of the game it does nothing and says so in `Supreme.log`.
- **Settings and data fixes on copies.** Command-line options change a copy of the game's config file
  for that launch; mistakes in the shipped data (a few tracks load the wrong shadows) are corrected as
  the file is read. Nothing on disk changes.

That way it is the 1999 game you are playing, physics and all, which matters for comparing times; any
fix can be switched off in `Supreme.ini`; uninstalling leaves the game exactly as it was; and nothing is
cracked: the CD check is answered with the files you copied off your own disc. The price is that a few
things stay as they are: the intro movie uses a video format Windows no longer plays (Indeo 5), and
converting it would mean replacing a game file.

## What you need

- The game on CD (or a disc image of your own CD), installed in **full**, and the official **1.035
  update** (`SSB_UPDATE_1035.EXE`).
- Windows 10 or 11 and any graphics card from the last ten years; or a Mac or Linux PC, see
  [Mac and Linux](#mac-and-linux).

## Install

1. **Install the game** from your CD (choose the full install), then the 1.035 update.
2. **Download Absolute Supreme** from the [Releases](../../releases) page, either:
   - the **installer** (`absolute-supreme-<version>-setup.exe`, Windows): run it, point it at the game
     folder (the one with `Supreme.exe`, e.g. `C:\Games\Supreme`) and tick what you want; or
   - the **zip**: copy everything in it into the game folder.

   The files are not signed, so Windows may warn about an unknown publisher (*More info*, then *Run anyway*).
   `SHA256SUMS.txt` on the same page has their checksums.
3. Optional: [copy a few files off the CD](#playing-without-the-cd) to play without it.
4. **Play:** start `Supreme.exe` as usual.

**Updating:** run the new installer, or copy the new zip's files over the old ones. Your `Supreme.ini`
is kept by the installer; with the zip, keep your copy if you changed it. Coming from a version with
dxwrapper: see [deploy/README.md](deploy/README.md#updating-a-folder-that-had-dxwrapper).

**Uninstalling:** uninstall **Absolute Supreme** in Windows' *Installed apps*, or, with the zip, delete
what it added: `dinput.dll`, `Supreme.asi`, `Supreme.ini`, `srDD_Vulkan.dll`,
`srDD_D3D9.dll` and `srVP_Modern.dll`.

## Playing without the CD

The game reads some large files straight from the CD instead of installing them:

| On the CD | What it is |
|---|---|
| `data\Anims\snow.hms` | The menu background video |
| `data\Anims\gold.hms`, `silver.hms`, `pokaal.hms` | The podium videos after championships |
| `data\MUSIC\*.adp` | The nine race music tracks |

Without them you get a placeholder menu background and no race music. Copy them once from your disc (or
a mounted disc image: right-click the `.iso` and choose **Mount**) into the same folders in the game
folder: the four `.hms` files into `Data\Anims`, the nine `.adp` files into `Data\MUSIC` (not the CD's
`music_config.txt`: the right one is already there). Keep the names as they are; the old trick of
renaming `snow.hms` to `error.hms` isn't needed.

## Controls

![Gamepad controls](docs/images/gamepad-controls.svg)

<sub>Controller drawings: Tokyoship, Wikimedia Commons ([front](https://commons.wikimedia.org/wiki/File:Dualshock_4_Layout.svg),
[back](https://commons.wikimedia.org/wiki/File:Dualshock_4_Layout_2.svg)), [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/);
logos removed, labels added.</sub>

| | Keyboard | Gamepad (PlayStation names) |
|---|---|---|
| Steer | ← / → | Left stick |
| Tuck (go faster) | ↑ (hold) | Stick forward |
| Sharper turns | Shift + ← / → | Pull the stick back while steering |
| Jump: hold to charge, release to jump (and push a direction to rotate) | Ctrl | Square |
| In the air: body position, to land well | Shift + arrows | Cross + stick |
| In the air: tricks (grabs) | Alt + arrows | Cross + stick |
| Camera zoom in / out | F1 / F2 | L1 / R1 |
| Screenshot (`.tga` in the game folder's `images`) | F4 | |
| Restart the run. During a replay (seen in `--play` / `--replay` rides): ride against its ghost | F5 | |
| Save a replay of the ride so far (finished runs are saved by themselves) | F6 | |
| Watch the newest saved replay of this track | F7 | |
| Replay speed | + / − | |
| Pause | Esc | Options |
| Menus: move / select / back | Arrows / Enter / Esc | Stick or D-pad / Cross / Circle |

As in the original game, the pad has two race buttons: Square is Ctrl, and Cross is Shift and Alt
at once. You can't turn sharply while a jump is charging. The buttons can be changed in
`Supreme.ini` (`[Controller]`, below).

## Settings and command line

Most people won't need to change anything. If you do:

- **`Supreme.ini`** in the game folder: the settings below, each explained in the file.
- **The command line**, for one launch: options after `Supreme.exe` (in a shortcut or a launcher).
  `Supreme.exe --help` lists them.
- **The game's own settings** (resolution, texture quality): its start-up window (hold **Shift**).

### `Supreme.ini` settings and their command-line options

A command-line option wins over `Supreme.ini` for that launch. **Any** setting below can also be set for
one launch with `--set Section.Key=Value`, e.g. `--set Display.Widescreen=21:9`.

| `Supreme.ini` | What it does | Default | Command line |
|---|---|---|---|
| `[General] EnableLog` | Write `Supreme.log` | `1` | `--log` / `--no-log` |
| `[General] SkipConfigDialog` | Skip the start-up settings window (Shift shows it) | `1` | `--config` shows it |
| `[General] EngineLog` | The game engine's own debug log (`HMGEHLOG.TXT`) | `0` | `--engine-log` |
| `[General] Profile` | Log where the game spends its time, every 10 s | `0` | `--profile` |
| `[General] Benchmark` | When a benchmark is done: `exit` the game, or open `benchmark.txt` in `notepad` (as the original) | `exit` | |
| `[General] ReplayKeys` | F6 saves a replay, F7 shows the newest one saved on this track | `1` | |
| `[General] AutoSaveReplays` | Save every run as a replay when it is over, in `Replays\` in the game folder | `1` | |
| `[Display] Renderer` | `Vulkan` (falls back to `D3D9` where it doesn't work), `D3D9` (or `DirectX9`), the game's own `DirectX7`, `OpenGL`, ... or `config` | `Vulkan` | `--renderer NAME` |
| `[Display] Widescreen` | `auto`, `off`, `16:9`, `21:9`, ... or `pillarbox` | `auto` | |
| `[Display] Overlays` | Race HUD: `keep` its shape or `stretch` it | `keep` | |
| `[Display] Menus` | Menus: `stretch` (as the original) or `keep` | `stretch` | |
| `[Renderer] AntiAliasing` | Vulkan, D3D9: MSAA samples, `0` to `8` | `8` | |
| `[Renderer] AnisotropicFiltering` | Vulkan, D3D9: sharper ground in the distance, `0` to `16` | `16` | |
| `[Renderer] VSync` | Vulkan, D3D9: `on`, `mailbox`, `off` or `game` | `on` | |
| `[Renderer] Overlay` | Vulkan, D3D9: `off`, `fps`, `graph` or `stats` in the corner | `off` | `--fps`, `--overlay MODE` |
| `[Renderer] Wireframe` | Vulkan, D3D9 debug view: `off`, `edges` or `wireframe` | `off` | |
| `[Renderer] DebugView` | Vulkan, D3D9 debug view: `off`, `mips` or `overdraw` | `off` | |
| `[Renderer] Gamma` | Vulkan, D3D9: brightness, `0.5` to `3.0` (higher = brighter) | `1.0` | |
| `[Renderer] Foreground` | Vulkan, D3D9: bring the game window to the front when it opens | `1` | |
| `[Renderer] FpuPrecision` | Vulkan, D3D9: the game's maths at `24`-bit precision as under DirectX 7, or `keep` | `24` | |
| `[Renderer] Hotkeys` | Vulkan, D3D9: F8 vsync, F9 frame rate, F11 wireframe, Shift+F11 debug views, F12 screenshot | `1` | |
| `[Controller] Enabled` | Our gamepad support | `1` | |
| `[Controller] Menus` | Gamepad in the menus | `1` | |
| `[Controller] GameWinmmPad` | Let the game's own second pad reader see the pad (`1` = original; then most menu presses from the pad get lost) | `0` | |
| `[Controller] Jump`, `Trick`, `Menu` | Buttons for select, back, pause in the menus | `2`, `3`, `10` | |
| `[Controller] CameraF1`, `CameraF2` | Buttons held for camera zoom in / out | `5`, `6` | |
| `[Controller] Race`, `Boost`, `JumpTricks`, `DPad` | Experimental race remapping (off) | `0`, ... | |
| `[DirectInput] DeviceFilter` | Which input devices the game sees: `joysticks`, `system` or `all` | `joysticks` | |
| `[CD] Redirect` | Find the CD's music and videos in the game folder | `1` | |
| `[Fixes] StockData` | Correct known mistakes in the game's data as it loads | `1` | |
| `[Fixes] RivalsFallback` | Instant-play rivals take a random line instead of stopping | `1` | |
| `[Fixes] KeepScreenshots` | F4 screenshots continue after the last number instead of overwriting the earlier ones | `1` | |
| `[Fixes] SteadyClock` | Keep the engine's clock from jumping (benchmarks without results) | `1` | |

### Command-line only

These change the game's own settings for one launch (on a copy of its config files) or start it in a
special way:

| Option | What it does |
|---|---|
| `--res WxH` | Game resolution, e.g. `--res 2560x1440` (it must be a mode your display offers) |
| `--card N` | Render device number |
| `--lang NAME` | `English`, `French`, `German` or `Finnish` |
| `--intro on\|off` | Play the intro video |
| `--sound on\|off`, `--music on\|off` | Sound, and music |
| `--render-distance N` | How far the scenery is drawn (default 300; 600 looks good) |
| `--ground-detail N` | Ground detail (default 3) |
| `--play [TRACK]` | Skip the menus and start riding (the game's developer mode). TRACK: `practice` (default), `alpine/easy`, `village/hard`, `forest/halfpipe/easy`, ... |
| `--time T` | With `--play`: `day`, `cloudy`, `sunset` or `night` |
| `--rivals N` | With `--play`: AI riders, `0` to `3` (default 0) |
| `--benchmark [REPLAY]` | The game's benchmark: rides, measures 15 s and writes `benchmark.txt` (plus a dated copy). With REPLAY (`last`, `guide`, `0`-`4` from the `--play` track, or a replay file) it measures the same frames every run, for comparing renderers and settings |
| `--replay WHAT` | Start in a replay: `last` (the newest one saved), `guide` or `0`-`4` (of the `--play` track), or a file such as `Replays\Village\Tracks\Easy\20261224-201500.dat`. It starts over when it ends; + / − change the speed |
| `--file PATH:KEY=VALUE` | Change any key in any of the game's config files, e.g. `--file Data/Detail_Config.txt:player_shadow=0` |
| `--set SECTION.KEY=VALUE` | Change any `Supreme.ini` setting (see above) |
| `--help` | List all options |

### Examples

```
Supreme.exe --res 3840x2160 --render-distance 600
Supreme.exe --play village/hard --time night            (straight onto a track)
Supreme.exe --play alpine/easy --rivals 1 --renderer Vulkan --fps
Supreme.exe --play alpine/hard --benchmark 3 --renderer Vulkan
                                                        (measure replay 3 of Alpine Hard)
Supreme.exe --replay last                               (the newest saved replay)
Supreme.exe --set Display.Widescreen=pillarbox          (the original 4:3 picture, black bars)
Supreme.exe --lang German --intro off
Supreme.exe --file Data/General/ingamecamera.txt:in_game_camera.min_height=1
Supreme.exe --config                                    (show the start-up settings window)
```

## Mac and Linux

The game runs under [CrossOver](https://www.codeweavers.com/crossover) on macOS (tested on Apple
silicon) and under Wine or Proton on Linux (tested with Lutris). Use the **zip** and copy its files into
the game folder inside the bottle or prefix. With the Vulkan renderer (the default) races run at about 50–90 fps on an
Apple-silicon Mac and at the screen's refresh rate (240 fps tested) on a Linux gaming PC. Setup and known
issues: [deploy/WINE.md](deploy/WINE.md). These tests were done before the current loader (December 2026), which has
not been run under Wine yet.

## If something goes wrong

- **`Supreme.log`** in the game folder says what was loaded and what went wrong. If you report a
  problem in [Issues](../../issues), include it. It contains folder paths, which can show your Windows user name.
- **It asks for the CD.** That's the game's start-up settings window (Shift, or `Display_Config.exe`
  started directly), which checks for the disc itself. Mount the disc image, or start without Shift.
- **Textures look blurry.** The game was probably installed without all its texture sets. `Supreme.log`
  warns about this. Copy the CD's `Data` folder onto the game's `Data` folder, and when Windows asks
  about files that already exist, choose **Skip these files**. Only the missing ones get added.
- **Instant play (`--play`) crashes when you go back to the menus.** A known bug in the game's
  developer mode, being worked on ([#48](../../issues/48)). Normal play from the menus is fine.

## For developers

- [docs/BUILDING.md](docs/BUILDING.md): building from source, tests, packaging and CI.
- [supreme-asi/README.md](supreme-asi/README.md): the plugin with all the fixes (`Supreme.asi`) and
  its command line.
- [deploy/README.md](deploy/README.md): what goes in the game folder and why.
- [loader/README.md](loader/README.md): the `dinput.dll` that loads the plugin.
- [srdd/README.md](srdd/README.md): our renderer drivers (Vulkan and Direct3D 9).
- [srvp/README.md](srvp/README.md): `srVP_Modern.dll`, the SSE2 geometry pipeline.
- [docs/research](docs/research/README.md): how the engine works and what its file formats look like.
- Open work and known bugs are in [Issues](../../issues).

## Credits

- Housemarque, for the game.
- [dxwrapper](https://github.com/elishacloud/dxwrapper) by Elisha Riedlinger, which loaded our fixes and
  turned the game's DirectX 7 into Direct3D 9 until our own loader and renderers replaced it. It first made
  the game run well on a modern PC ([archive/dxwrapper](archive/dxwrapper/README.md)).
- The Supreme Snowboarding community, whose findings over the years pointed the way.
- Banner artwork generated with Google Gemini.

## Licence

[MIT](LICENSE). That covers this project's own code and docs.

**Passing it on:** you may copy, change and share it, also as part of something else. The licence has one
condition: every copy, the built files (`Supreme.asi`, the DLLs) included, must come with the copyright notice and
the licence text. Keeping the `licenses` folder from the download does that. Please also credit **Absolute Supreme**
with a link to https://github.com/wdcossey/absolute-supreme, and say so if you changed something.

The game itself, its files and its name
belong to their rights holders; none of its files are included here. The screenshots and renders in `docs` show
its artwork to explain fixes and file formats. The Vulkan headers keep their own
licence (in the zip's `licenses` folder), and so does dxwrapper (in `archive/dxwrapper`). The controller drawings in `docs/images/gamepad-controls.svg`
are by Tokyoship (Wikimedia Commons), CC BY 3.0, with our labels added.
