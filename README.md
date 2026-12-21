# Absolute Supreme

Play **Supreme Snowboarding** (Housemarque, 1999; called *Boarder Zone* in the US) on a modern PC: sharp
at any resolution up to 4K, in widescreen, with a gamepad that works in the menus, race music without the
CD, and none of the old start-up crashes.

You need your own copy of the game. Nothing of the game's is included, changed or cracked: everything
here is added next to the game and works while it runs.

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
2. **Download Absolute Supreme** from the [Releases](../../releases) page and unzip it.
3. **Copy everything from the zip** into the game folder, the one with `Supreme.exe` in it (for
   example `C:\Games\Supreme`). It adds a few files and doesn't replace any of the game's own.
4. Optional, to play without the CD: [copy a few files from the disc](#playing-without-the-cd).
5. **Play:** start `Supreme.exe` as usual.

Updating to a newer version: copy the new files over the old ones. If you changed `Supreme.ini` or
`dxwrapper.ini`, keep your copies.

To uninstall, delete the files the zip added: `dinput.dll`, `ddraw.dll`, `dxwrapper.dll`,
`dxwrapper.ini`, `Supreme.asi` and `Supreme.ini` (plus anything you copied from `optional`).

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

## Settings

Most people won't need to change anything. If you do:

- **`Supreme.ini`** (in the game folder): widescreen, gamepad buttons, renderer and more. Every option
  is explained in the file.
- **`dxwrapper.ini`**: fullscreen, borderless or windowed, anti-aliasing, vsync. See the
  [display modes table](deploy/README.md#display-modes).
- **For one launch only**, add options after `Supreme.exe`, for example in a shortcut:
  `Supreme.exe --res 2560x1440`. `Supreme.exe --help` lists them all.
- The game's own detail settings (resolution, texture quality and so on) are in the start-up window:
  hold **Shift** while starting the game.

## Optional extras

The zip's `optional` folder has two newer pieces. Both are off unless you copy them next to
`Supreme.exe`:

- **`srDD_Vulkan.dll`**, a new Vulkan renderer. To try it, set `Renderer = Vulkan` in
  `Supreme.ini`. While playing: **F9** shows the frame rate, **F12** takes a screenshot, **F8** changes
  vsync. It is the faster choice on a Mac.
- **`srVP_Modern.dll`**, a faster replacement for the game's 1999 geometry code. The game picks it up
  by itself once it's in the folder. It makes a big difference on a Mac; on a Windows PC it's barely
  noticeable.

## Mac and Linux

The game runs under [CrossOver](https://www.codeweavers.com/crossover) on macOS (tested on Apple
silicon) and should run under Wine or Proton on Linux (not tested yet). With the Vulkan renderer and
`srVP_Modern.dll` from `optional`, races run at about 50–90 fps on an Apple-silicon Mac. Setup and known
issues: [deploy/WINE.md](deploy/WINE.md).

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
