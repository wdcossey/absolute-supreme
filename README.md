# absolute-supreme

Run **Supreme Snowboarding** (Housemarque, 1999; *Boarder Zone* in the US) on a modern Windows PC:
4K, widescreen, anti-aliasing, a working gamepad in the menus, race music and no startup crashes.

**This project does not modify the game.** No game file is patched, replaced or redistributed, and
nothing is cracked: the official, unmodified `Supreme.exe` (1.035) runs exactly as shipped. All fixes are
applied at runtime by a small plugin loaded through [dxwrapper](https://github.com/elishacloud/dxwrapper).
You need your own copy of the game.

## What you get

- **No startup crash.** The original DirectInput code crashes on PCs with many USB/HID devices (RGB
  controllers, gaming keyboards); the plugin shows the game only the devices it can use.
- **Modern rendering.** DirectX 7 is translated to Direct3D 9 by dxwrapper: any resolution up to 4K,
  vsync, 8x anti-aliasing, 16x anisotropic filtering. Windowed and borderless modes are available.
- **Widescreen.** The race view is widened to your screen's shape (Hor+) instead of being stretched;
  menus keep their original look.
- **Gamepad in the menus.** Stick/D-pad to move, Cross to select, Circle/Options to go back, Options to
  pause a race. In races the game's own controls are unchanged.
- **Play from the hard drive.** Race music and the menu and ceremony videos load from the game folder (see below).
- **Quality of life.** Skip the startup dialog (hold Shift to see it), per-launch command-line options
  (`--res 1920x1080`, `--play village/easy`, `--help` for the list) and the developers' instant-play
  mode.

Details: [`supreme-asi/README.md`](supreme-asi/README.md) (the plugin) and
[`deploy/README.md`](deploy/README.md) (what goes in the game folder and why).

## Playing without the disc: what this does, and what it doesn't

The game was designed to stream some large files from the CD instead of installing them. At run time it
looks for them on every drive in turn:

| On the CD | What it is |
|---|---|
| `data\Anims\snow.hms` | The menu video (42 MB) |
| `data\Anims\gold.hms`, `silver.hms`, `pokaal.hms` | Podium and trophy videos for championship and exhibition ceremonies |
| `data\MUSIC\*.adp` | The nine race music tracks |

Without the disc the game falls back to a placeholder video file and plays no race music.

This project **does not remove or bypass any protection** and **does not alter the game's code**. You
copy those files from your own disc into the matching folders of your installation. When the game
searches the drives for them, the plugin answers with the copy in the game folder (setting
`[CD] Redirect = 1` in `Supreme.ini`, on by default). The game's own files, including its executables,
stay exactly as installed.

The intro movie (`data\Intro\intro.avi`) is left alone: it uses the Indeo 5 codec, which modern Windows
no longer ships, and converting it would mean altering the original.

## Setup

### 1. Install the game

Install from your CD (or disc image) as normal, then apply the official **1.035 patch**
(`SSB_UPDATE_1035.EXE`).

Use a **full** install. The game ships every texture in four resolutions (`hires`, `medres`, `lores`,
`vlores`) and two colour depths (`24bit`, `256`), and the detail setting picks from them. A trimmed copy
without the `medres` folders still runs, but textures without a `hires` version quietly fall back to the
blurrier `lores` set (`Supreme.log` warns about this). To repair one, add the missing texture files from
the CD without overwriting anything (`E:` is the CD drive):
```powershell
robocopy E:\Data "<GAME_DIR>\Data" *.tga *.jpg /E /XC /XN /XO
```

### 2. Copy the CD files

1. Mount the disc image: right-click the `.iso` in Explorer and choose **Mount**. It appears as a new
   drive letter, for example `E:`. (Or insert the CD.)
2. Copy, keeping the folder names (`<GAME_DIR>` is where you installed the game):

   | From the disc | To |
   |---|---|
   | `E:\data\Anims\snow.hms` | `<GAME_DIR>\Data\Anims\` |
   | `E:\data\Anims\gold.hms`, `silver.hms`, `pokaal.hms` | `<GAME_DIR>\Data\Anims\` |
   | `E:\data\MUSIC\*.adp` (9 files) | `<GAME_DIR>\Data\MUSIC\` |

   Don't copy the disc's `music_config.txt`: it's an empty placeholder, and the installer has already
   written the real one.

   From PowerShell (adjust the drive letter and game folder):
   ```powershell
   $cd = 'E:'; $game = 'C:\Games\Supreme'
   Copy-Item "$cd\data\Anims\*.hms" "$game\Data\Anims\"
   Copy-Item "$cd\data\MUSIC\*.adp" "$game\Data\MUSIC\"
   ```
3. Eject the image. It's no longer needed for playing.

Don't rename anything. In particular, don't put `snow.hms` in place of `Data\Anims\error.hms` (an old
no-CD trick): the plugin serves each file under its own name.

### 3. Add the wrapper and plugin

Download the package from the repository's **Releases** page (or, for the latest commit, the
`absolute-supreme-ci-<commit>` artifact of a CI run under **Actions**) and copy its contents into the
game folder. No Visual C++ or DirectX redistributable is needed.

Or build it yourself (below), then run:
```powershell
deploy\deploy.ps1 -GameDir "<GAME_DIR>"
```
Either way this adds `dinput.dll`, `ddraw.dll`, `dxwrapper.dll`, `dxwrapper.ini`, `Supreme.asi` and `Supreme.ini`
next to `Supreme.exe`. No game file is touched. To uninstall, delete those six files.

### 4. Play

Start `Supreme.exe`. The startup dialog is skipped; hold **Shift** while starting to see it.
The original dialog runs its own disc check, so it may ask for the disc unless the image is mounted.

## Building

Requirements: Visual Studio 2026 (C++ desktop workload) and CMake.

```
cd supreme-asi
cmake -S . -B build -G "Visual Studio 18 2026" -A Win32 -DSUPREME_GAME_DIR="<GAME_DIR>"
cmake --build build --config Release
```
`SUPREME_GAME_DIR` is optional; with it, the build copies `Supreme.asi` into the game folder.

dxwrapper is built from its own repository: clone it into a `dxwrapper` folder next to this README and
build the Win32 Release configuration. `deploy.ps1` picks up `dxwrapper\bin\Release\stub.dll` and
`dxwrapper.dll` from there (or pass `-DxWrapperBin <folder>`). See [`deploy/README.md`](deploy/README.md).

The experimental Vulkan renderer (`srDD_Vulkan.dll`, phase 1) is a separate project, see
[`srdd-vulkan/README.md`](srdd-vulkan/README.md):
```
cmake -S srdd-vulkan -B srdd-vulkan/build -G "Visual Studio 18 2026" -A Win32
cmake --build srdd-vulkan/build --config Release
ctest --test-dir srdd-vulkan/build -C Release
```

`deploy\package.ps1 [-Version <label>]` builds the player zip in `build\package` from the same files (plus
`srDD_Vulkan.dll`, inactive in `optional\`, so build `srdd-vulkan` first) and fails if any binary imports a
Visual C++/UCRT/D3DX runtime (everything links the CRT statically).

### CI and releases

`.github/workflows/ci.yml` runs on every push to `main` and on pull requests: it builds dxwrapper from
upstream at a pinned commit (`DXWRAPPER_REF`, cached), builds `Supreme.asi` and `srDD_Vulkan.dll` with warnings
as errors, runs their tests (the Vulkan render test reports "Skipped" on runners without a GPU), and uploads
the package as an artifact. Pushing a `v*` tag also publishes a GitHub release with the zip.
`Supreme.log` names the build (`==== Supreme.asi <tag or ci-commit> loaded`; local builds say `dev`).

## Credits

- Housemarque, for the game.
- [dxwrapper](https://github.com/elishacloud/dxwrapper) by Elisha Riedlinger (zlib licence).
- The Supreme Snowboarding community, whose findings over the years pointed the way.
