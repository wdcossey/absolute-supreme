# Absolute Supreme

Play **Supreme Snowboarding** (Housemarque, 1999; called *Boarder Zone* in the US) on a modern PC: sharp
at any resolution up to 4K, in widescreen, with a gamepad that works in the menus, race music without the
CD, and none of the old start-up crashes.

You need your own copy of the game. Nothing of the game's is included, changed or cracked: everything
here is added next to the game and works while it runs.

## Why this exists

Supreme Snowboarding still plays beautifully, but on a PC from this decade it often doesn't start, runs
at a blurry low resolution squeezed into 4:3, wants its CD in the drive, and ignores your gamepad in the
menus. Over the years people fixed some of that with hex-edited `.exe` files, cracked no-CD builds,
re-saved data files and converted videos. Those fixes work, but each one changes the game a little
differently, they clash with each other, they are hard to undo, and after a few of them nobody can say
what the original game was any more. (Even the `Supreme.exe` 1.035 files going round differ from the
official one in places.)

Absolute Supreme is the other way round: the game you installed from your CD, exactly as Housemarque
shipped it, made to run well on today's hardware.

## How it works, and why it stays "pure"

**Not one of the game's own files is changed or replaced.** Everything is done while the game runs:

- **Added files only.** A small loader (`dinput.dll`, `ddraw.dll`) starts with the game and loads the
  plug-in with all the fixes (`Supreme.asi`) and the renderer translation (dxwrapper). Uninstalling
  means deleting what the zip added; the game is then exactly as it was.
- **Fixes in memory, at run time.** Where the game does something wrong, the plug-in steps in at that
  moment: it answers a question differently (which input devices exist, where the music is), points a
  file request somewhere else, or wraps one function. Every change to the game's code in memory first
  checks that the bytes are exactly the ones expected; on a different build of the game it does
  nothing and says so in `Supreme.log`, instead of guessing.
- **Settings that don't stick.** A command-line option such as `--res` or `--file` changes a copy of
  the game's config file for that one launch. The files on disk stay as they are.
- **Mistakes in the game's data** (a few tracks load the wrong pre-baked shadows, for example) are
  corrected as the file is read, never on disk. `[Fixes] StockData = 0` plays it exactly as shipped.

Why so strict:

- **You can trust what you are playing.** It is the 1999 game, physics and all, not someone's edit
  of it. That matters for comparing times and for anyone who cares how it really played.
- **It is always reversible.** Delete the added files, or switch any fix off in `Supreme.ini`.
- **It combines.** Because nothing is patched, fixes don't fight over the same bytes, and the game
  folder stays compatible with the official update and with other tools that expect the stock files.
- **Nothing is cracked or redistributed.** You need your own copy; no game file is included or altered,
  and the CD check isn't removed (the game is simply shown the files you copied off your own disc).

The cost of the rule is that a few things stay as they are: the intro movie, for example, uses a video
format Windows no longer plays (Indeo 5), and converting it would mean replacing a game file.

## What you get

- **It starts.** The original crashes at start-up on many modern PCs (those with RGB lighting, gaming
  keyboards and other USB gadgets). Fixed.
- **Sharp picture.** Any resolution up to 4K, smooth edges (anti-aliasing), crisp textures into the
  distance, no tearing.
- **Widescreen.** Races fill a 16:9 or ultrawide screen. The game shows more at the sides rather than
  stretching the picture.
- **Gamepad in the menus.** The original only lets you use a gamepad in races. Now the stick or D-pad
  moves, Cross selects, Circle goes back and Options pauses. L1 and R1 zoom the camera in races.
- **No CD needed.** Copy the music and videos off your disc once, and the game finds them in its folder.
- **Straight into the game.** The old settings window at start-up is skipped. Hold **Shift** while
  starting to see it.
- **Fullscreen, borderless or windowed**, your choice.

## What you need

- The game on CD (or a disc image of your own CD), and the official **1.035 update**
  (`SSB_UPDATE_1035.EXE`).
- Windows 10 or 11. Any graphics card from the last ten years.
- macOS and Linux work through CrossOver or Wine, but that is newer and less tested: see
  [Mac and Linux](#mac-and-linux).

## Install

1. **Install the game** from your CD as normal, choosing the **full** install. Then run the 1.035
   update.
2. **Download Absolute Supreme** from the [Releases](../../releases) page, either:
   - the **installer** (`absolute-supreme-<version>-setup.exe`): run it, point it at the game folder
     (the one with `Supreme.exe`, e.g. `C:\Games\Supreme`) and tick what you want; or
   - the **zip**: unzip it and copy everything in it into the game folder.

   Either way it only adds a few files and doesn't replace any of the game's own.
3. Optional, to play without the CD: [copy a few files from the disc](#playing-without-the-cd).
4. **Play:** start `Supreme.exe` as usual.

Updating to a newer version: run the new installer (it keeps your `Supreme.ini` and `dxwrapper.ini`),
or copy the new zip's files over the old ones, keeping your copies of those two if you changed them.

To uninstall: if you used the installer, uninstall **Absolute Supreme** in Windows' *Installed apps*
(it removes only what it added). With the zip, delete the files it added: `dinput.dll`, `ddraw.dll`,
`dxwrapper.dll`, `dxwrapper.ini`, `Supreme.asi`, `Supreme.ini`, `srDD_Vulkan.dll` and
`srVP_Modern.dll`.

## Playing without the CD

The game was made to read some large files straight from the CD instead of installing them:

| On the CD | What it is |
|---|---|
| `data\Anims\snow.hms` | The menu background video |
| `data\Anims\gold.hms`, `silver.hms`, `pokaal.hms` | The podium videos after championships |
| `data\MUSIC\*.adp` | The nine race music tracks |

Without them you get a placeholder menu background and no race music. To fix that, copy them once from
your disc (or a mounted disc image: right-click the `.iso` and choose **Mount**):

1. Open the CD in File Explorer and go into `data\Anims`. Copy the four `.hms` files into the
   game's `Data\Anims` folder.
2. Go into `data\MUSIC` on the CD. Copy the nine `.adp` files into the game's `Data\MUSIC`
   folder. Leave out the CD's `music_config.txt`: the installer has already put the right one there.

Keep the file names as they are. (An old trick was to rename `snow.hms` to `error.hms`. Don't do that
here; it isn't needed.)

This doesn't remove or get around any copy protection. When the game looks for those files on the CD
drives, Absolute Supreme points it to the copies in the game folder. The game's own files stay exactly as
installed.

The intro movie isn't touched: it uses an old video format (Indeo 5) that Windows no longer plays, and
converting it would mean changing the game's files.

## Controls

| | Keyboard | Gamepad (PlayStation names) |
|---|---|---|
| Steer, lean | Arrow keys | Left stick |
| Jump (hold and push a direction to spin) | Shift | Cross |
| Trick | Alt | Cross |
| Sharpen / boost | Ctrl | Square |
| Camera zoom in / out | F1 / F2 | L1 / R1 (hold) |
| Pause | Esc | Options |
| Menus: move / select / back | Arrows / Enter / Esc | Stick or D-pad / Cross / Circle |

The buttons can be changed in `Supreme.ini` (`[Controller]`), which explains every setting.

## Settings and command line

Most people won't need to change anything. If you do, there are three places:

- **`Supreme.ini`** (in the game folder): our settings. Every one is explained in the file.
- **`dxwrapper.ini`**: fullscreen, borderless or windowed, anti-aliasing and vsync for the standard
  (DirectX 7) renderer. See the [display modes table](deploy/README.md#display-modes).
- **The command line**, for one launch only: add options after `Supreme.exe`, for example in a
  shortcut or a launcher. Nothing on disk changes. `Supreme.exe --help` lists them all.

The game's own detail settings (resolution, texture quality and so on) are in its start-up window: hold
**Shift** while starting the game.

### `Supreme.ini` settings and their command-line options

A command-line option wins over `Supreme.ini` for that launch. **Any** setting below can also be set for
one launch with `--set Section.Key=Value`, e.g. `--set Display.Widescreen=21:9`.

| `Supreme.ini` | What it does | Default | Command line |
|---|---|---|---|
| `[General] EnableLog` | Write `Supreme.log` | `1` | `--log` / `--no-log` |
| `[General] SkipConfigDialog` | Skip the start-up settings window (Shift shows it) | `1` | `--config` shows it |
| `[General] EngineLog` | The game engine's own debug log (`HMGEHLOG.TXT`) | `0` | `--engine-log` |
| `[General] Profile` | Log where the game spends its time, every 10 s | `0` | `--profile` |
| `[Display] Renderer` | `DirectX7`, `Vulkan`, `OpenGL`, ... or `config` | `DirectX7` | `--renderer NAME` |
| `[Display] Widescreen` | `auto`, `off`, `16:9`, `21:9`, ... or `pillarbox` | `auto` | |
| `[Display] Overlays` | Race HUD: `keep` its shape or `stretch` it | `keep` | |
| `[Display] Menus` | Menus: `stretch` (as the original) or `keep` | `stretch` | |
| `[Renderer] AntiAliasing` | Vulkan: MSAA samples, `0` to `8` | `8` | |
| `[Renderer] AnisotropicFiltering` | Vulkan: sharper ground in the distance, `0` to `16` | `16` | |
| `[Renderer] VSync` | Vulkan: `on`, `mailbox`, `off` or `game` | `on` | |
| `[Renderer] Overlay` | Vulkan: `off`, `fps`, `graph` or `stats` in the corner | `off` | `--fps`, `--overlay MODE` |
| `[Renderer] Wireframe` | Vulkan debug view: `off`, `edges` or `wireframe` | `off` | |
| `[Renderer] Foreground` | Vulkan: bring the game window to the front when it opens | `1` | |
| `[Renderer] Hotkeys` | Vulkan: F8 / F9 / F11 / F12 while playing | `1` | |
| `[Controller] Enabled` | Our gamepad support | `1` | |
| `[Controller] Menus` | Gamepad in the menus | `1` | |
| `[Controller] Jump`, `Trick`, `Menu` | Buttons for jump / select, trick / back, pause | `2`, `3`, `10` | |
| `[Controller] CameraF1`, `CameraF2` | Buttons held for camera zoom in / out | `5`, `6` | |
| `[Controller] Race`, `Boost`, `JumpTricks`, `DPad` | Experimental race remapping (off) | `0`, ... | |
| `[DirectInput] DeviceFilter` | Which input devices the game sees: `joysticks`, `system` or `all` | `joysticks` | |
| `[CD] Redirect` | Find the CD's music and videos in the game folder | `1` | |
| `[Fixes] StockData` | Correct known mistakes in the game's data as it loads | `1` | |
| `[Fixes] RivalsFallback` | Instant-play rivals take a random line instead of stopping | `1` | |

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
| `--file PATH:KEY=VALUE` | Change any key in any of the game's config files, e.g. `--file Data/Detail_Config.txt:player_shadow=0` |
| `--set SECTION.KEY=VALUE` | Change any `Supreme.ini` setting (see above) |
| `--help` | List all options |

### Examples

```
Supreme.exe --res 3840x2160 --render-distance 600
Supreme.exe --play village/hard --time night            (straight onto a track)
Supreme.exe --play alpine/easy --rivals 1 --renderer Vulkan --fps
Supreme.exe --set Display.Widescreen=pillarbox          (the original 4:3 picture, black bars)
Supreme.exe --lang German --intro off
Supreme.exe --file Data/General/ingamecamera.txt:in_game_camera.min_height=1
Supreme.exe --config                                    (show the start-up settings window)
```

## Newer renderer and geometry code

Two newer pieces come with it:

- **`srVP_Modern.dll`**, a faster replacement for the game's 1999 geometry code. The game picks it up
  by itself. It makes a big difference on a Mac; on a Windows PC it's barely noticeable. Delete it to
  go back to the original.
- **`srDD_Vulkan.dll`**, a new Vulkan renderer. It does nothing until you choose it: set
  `Renderer = Vulkan` in `Supreme.ini` (or start with `--renderer Vulkan`). While playing: **F9**
  shows the frame rate, **F12** takes a screenshot, **F8** changes vsync. It is the faster choice on
  a Mac and on Linux.

## Mac and Linux

The game runs under [CrossOver](https://www.codeweavers.com/crossover) on macOS (tested on Apple
silicon) and under Wine or Proton on Linux (tested with Lutris). With the Vulkan renderer and
`srVP_Modern.dll`, races run at about 50–90 fps on an Apple-silicon Mac, and at the screen's refresh
rate (240 fps tested) on a Linux gaming PC. Setup and known
issues: [deploy/WINE.md](deploy/WINE.md). Use the **zip** there: copy its files into the game folder
inside the bottle or prefix (the installer is for Windows).

## If something goes wrong

- **`Supreme.log`** in the game folder says what was loaded and what went wrong. If you report a
  problem, include it.
- **It asks for the CD.** That's the start-up settings window (you held Shift, or started
  `Display_Config.exe`): it checks for the disc on its own. Mount the disc image, or start
  `Supreme.exe` without holding Shift.
- **Textures look blurry.** The game was probably installed without all its texture sets. `Supreme.log`
  warns about this. Copy the CD's `Data` folder onto the game's `Data` folder, and when Windows asks
  about files that already exist, choose **Skip these files**. Only the missing ones get added.
- **Instant play (`--play`) crashes when you go back to the menus.** A known bug in the game's
  developer mode, being worked on ([#48](../../issues/48)). Normal play from the menus is fine.

## For developers

- [docs/BUILDING.md](docs/BUILDING.md): building from source, tests, packaging and CI.
- [supreme-asi/README.md](supreme-asi/README.md): the plugin with all the fixes (`Supreme.asi`) and
  its command line.
- [deploy/README.md](deploy/README.md): what goes in the game folder and why, and the dxwrapper settings.
- [srdd/README.md](srdd/README.md): our renderer drivers (Vulkan).
- [srvp/README.md](srvp/README.md): `srVP_Modern.dll`, the SSE2 geometry pipeline.
- [docs/research](docs/research/README.md): how the engine works and what its file formats look like.
- Open work and known bugs are in [Issues](../../issues).

## Credits

- Housemarque, for the game.
- [dxwrapper](https://github.com/elishacloud/dxwrapper) by Elisha Riedlinger (zlib licence), which
  turns the game's DirectX 7 into Direct3D 9.
- The Supreme Snowboarding community, whose findings over the years pointed the way.
