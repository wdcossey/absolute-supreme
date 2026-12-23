# Supreme Snowboarding revival: handover for Claude Code

Supreme Snowboarding (Housemarque, 1999; "Boarder Zone" in the US) is a DirectX 7 game. This repo makes
it run well on a modern PC **without changing any of the game's own files**.

Read this whole file before changing anything. Open work is in GitHub Issues (see "Where things stand").

## Machine-specific settings: `CLAUDE.local.md` (git-ignored)

Paths, drive layout, hardware and anything personal live in `CLAUDE.local.md` next to this file.
Claude Code loads it automatically, and it is never committed. **Never put local paths, names or other
personal details in tracked files, commit messages or code comments.** Use placeholders such as
`<GAME_DIR>` in docs.

If `CLAUDE.local.md` is missing or a location it should name isn't there, **ask the owner** for it, then
create or update the file from `CLAUDE.local.example.md`. The locations you need:
`<GAME_DIR>` (play copy of the game), `<REFERENCE_DIR>` (stock install, read-only), `<ADDON_DIR>`
(community add-on, reference only), the CD image drive, the Ghidra MCP address.

## Ground rules (from the owner)

- **Keep it pure.** Fix things at runtime (hooks, redirects, wrappers). Never patch or replace the
  game's exe/DLLs/data. Files *added* in the game folder are fine (our DLLs, files copied off the CD).
  The owner rejected converting the Indeo intro movie for exactly this reason.
- **No copying from SS-Dat-Info** (github.com/domsleee/SS-Dat-Info): no licence. Reference only.
- **Nothing of the game's in the repo:** no game files, CD content or copied game code, in commits or in issues.
  The repo is written to be public.
- **Ask before launching the game.** It takes over the owner's screen, and they may be away, playing
  something else or have the CD image mounted. Stop only processes you started.
- Explain findings plainly; the owner enjoys the reverse-engineering detail.

## Build and deploy

```
cd supreme-asi
cmake -S . -B build -G "Visual Studio 18 2026" -A Win32 -DSUPREME_GAME_DIR="<GAME_DIR>"
cmake --build build --config Release      # post-build copies Supreme.asi into the game folder
```
- Win32 only, C++20, static CRT, `/W4 /permissive-`; keep it warning-free.
- Line endings: LF everywhere, enforced by `.gitattributes` (`* text=auto eol=lf`, overrides `core.autocrlf`).
  The game's own files in `<GAME_DIR>` are CRLF: edit those byte-exact, never with `sed -i`.
- `SUPREME_GAME_DIR` is optional; without it the build just produces `build/Release/Supreme.asi`.
- Every binary of ours carries its version (`cmake/Version.cmake`: file properties and the first line of its log; local
  builds `dev-<commit>[-dirty]`), and `Supreme.log` lists them all (`version:` lines). Read those first in a bug report.
- Unit tests (`supreme-asi/tests/tests.cpp`, own tiny harness; `SUPREME_BUILD_TESTS`, on by default) build
  as `supreme_tests.exe`; run `ctest --test-dir build -C Release --output-on-failure`. CI runs them too.
- The game must not be running when you build (the post-build copy fails on a locked `Supreme.asi`).
- Post-build copies `Supreme.ini` only if missing. When you add ini keys, update `supreme-asi/Supreme.ini`
  *and* merge the new section into the deployed `<GAME_DIR>\Supreme.ini` (keep the owner's values).
- The loader (`loader/`, our `dinput.dll`) and the renderers (`srdd/`), `srvp/` are separate CMake projects (docs/BUILDING.md).
- `deploy/deploy.ps1 -GameDir <dir> [-Force]` sets up a fresh game folder from all four builds (see `deploy/README.md`).
- `deploy/package.ps1 [-Version x] [-Installer]` builds the player zip (srDD_Vulkan.dll, srDD_D3D9.dll and srVP_Modern.dll at
  the top level) and runs `deploy/check-imports.ps1` (no redistributable runtimes allowed: static CRT everywhere);
  `-Installer` also builds the Inno Setup installer (`deploy/installer/absolute-supreme.iss`, Inno Setup 6).
- CI (`.github/workflows/ci.yml`): push to main / PRs build and test the loader, `Supreme.asi`, srdd and
  srvp (warnings as errors) and upload the package and the installer; a `v*` tag publishes a release
  with its notes from `CHANGELOG.md` (a suffix such as `v0.1.0-rc1` makes a draft). Ask the owner before pushing a
  release tag.
- `main` only takes PRs: squash merge, up to date with `main`, `build` check green.

## How it fits together

```
Supreme.exe -> HMG_Cetsup_DI.dll -> DINPUT.dll => our dinput.dll (loader/) -> Supreme.asi (our code)
            -> sr.dll -> srDD_Vulkan.dll (srdd/, default) or srDD_D3D9.dll (fallback)
```
- `HMG_Cetsup_DI.dll` imports DINPUT statically, so the loader runs at process start, before the CRT and
  before DirectInput is created. It loads `Supreme.asi` from DllMain and forwards DirectInput to Windows.
- dxwrapper (elishacloud, zlib) did both jobs until 2026-12: DX7 -> D3D9 and loading plugins. Our side of it is in
  `archive/dxwrapper/`, no longer built or shipped (#40). The game's own DirectX7 renderer now meets Windows' DirectDraw.
- `Supreme.asi` runs `start()` from DllMain. It is idle unless the exe name starts with "Supreme".
- Linux/macOS: the same stack under Wine/Proton/CrossOver with `WINEDLLOVERRIDES="dinput=n,b"` (deploy/WINE.md).

### Supreme.asi modules (`supreme-asi/src`)

| Module | What it does |
|---|---|
| `dllmain` | parse cmdline, load `Supreme.ini`, log, install the rest; `onGameMain` runs at WinMain (safe for MessageBox / HMG calls) |
| `dinput_filter` | proxies IDirectInputA::EnumDevices: synthesises SysMouse/SysKeyboard and enumerates only joysticks. **Fixes the original startup crash** (DI5 enumerating raw HID devices corrupts the heap; a timing race at ntdll+0x5026a). Joysticks: sets `c_dfDIJoystick` at CreateDevice and wraps the device so `EnumObjects` reports data-format offsets (`joystick_format`; Wine reports its internal ones, so the game dropped stick Y and all buttons, #53) |
| `dialog_skip` | hooks `_spawnl` in Supreme.exe: skips `Display_Config.exe` (Shift or `--config` shows it) |
| `cmdline` | `--res --renderer --card --intro --sound --music --lang --render-distance --ground-detail --file PATH:KEY=VAL --set SEC.KEY=VAL --play --time --rivals --benchmark --replay --fps --overlay --profile --log --engine-log --config --help`; per launch only. `--file` KEY may be block-scoped (`Block.KEY`, see `file_redirect`) |
| `file_redirect` | CreateFileA/W import hooks (msvcrt + game modules): per-launch config overrides as merged temp copies (`%TEMP%\SupremeAsi\<pid>`); **CD redirect**: drive probes for `data\music\*.adp` / `data\anims\*.hms` answered from the game folder. Merging (`config_merge.cpp`, rules in `file_redirect.hpp`): `key` replaces the key everywhere (appended if missing); `Block.key` only directly inside blocks named `Block` (innermost block; `Outer.Inner.key` for nesting; all repeats; inserted before `};` if the block lacks it, skipped and logged if no block matches); most specific wins |
| `stock_fixes` | `[Fixes] StockData`: built-in key overrides (plain or `Block.key`) for mistakes in the shipped data, fed to `file_redirect` (a `--file` override of the same key, or of its plain key, wins). Now: shadow-map paths (#1, #23) |
| `instant_play` | makes the dev flag `-p` usable (see below); inserts `-p` into `msvcrt!_acmdln` for `--play`; `[Fixes] RivalsFallback`: `-p` rivals take a random AI path instead of asserting (#5) |
| `benchmark` | `--benchmark [guide\|0-4\|FILE]` (#55): sets `benchmark_mode=1` and `--play`. With a replay (track from `--play` or the file's path) it hands the file to `replay` for the first ghost, so the measured replay is the same every run, and starts the 2000-update live delay at 1880. Output: the `ShellExecuteA` import of Supreme_Game.dll keeps `benchmark-YYYYMMDD-HHMMSS.txt`, then ends the game (`TerminateProcess`: `ExitProcess` hangs in a game DLL's detach; the game itself stays in the race with "benchmark completed") unless `[General] Benchmark = notepad` (as stock). A restart (F5) while it measures ends the game with exit code 1 and no result (#68) |
| `replay` | #57: `--replay last\|guide\|0-4\|FILE`, F6 / F7 (`[General] ReplayKeys`). Hooks Supreme.exe's import of `Supreme::Cycle` (one game update; exported members are `__fastcall`: this ecx, argument edx). F6: `Supreme::Save_Replay(path)` (the rider the camera follows, any time) to `Replays/ENV/TYPE/LEVEL/date-time.dat`; the format doesn't name the track, so the folder does (track read from the game object's replays folder string, +0x9c). Also polled from the `Menu::Cycle` import: pause menu and dialogs run without `Supreme::Cycle`. Finished runs (`[General] AutoSaveReplays`): Supreme.exe's `Set_Replay_Mode` import, called when a run is over (0x426da0, shared by all game types) and by the pause menu's replay item, while the live riders still exist; and the call inside `Supreme::Cycle` (Supreme_Game.dll 0x1013ff3d, bytes verified), which `-p` rides use 4 s after the finish. F5 (Restart) during a replay leaves the ghost to ride against. F7 / `--replay`: `Supreme::Set_Replay_Mode`, whose `Ghost_Player(const Player&)` call (Supreme_Game.dll 0x10094fe6, bytes verified) we hook to load the file into the first ghost's `Player_Replay` (`Load` 0x1009f590). Replays loop by themselves (0x1009eb60) |
| `screenshots` | `[Fixes] KeepScreenshots` (#67): starts the game's screenshot counters (F4 `images/pic%5.5d.tga`, video grab `img`; globals found through the `mov eax,[counter]` at 0x101424ca / 0x1014244d) after the files already there |
| `timer_fix` | `[Fixes] SteadyClock` (#72): replaces sr.dll's exported `srTimer::RDTSC` with one that never goes back. `srVariableTimer`'s update (0x1006bb40) adds an unsigned difference of two readings, so one tick backwards became a 2^63 tick jump (`_ftol` overflow) |
| `widescreen` | Hor+: wraps `HMG_3DE!Scene::Set_Plane` in Supreme_Game.dll / Main_Menu.dll; scene names via a Scene ctor hook. `Widescreen = pillarbox`: 4:3 planes kept, `srGERD::setViewPort` to a centred 4:3 rect and black bars, via HMG_3DE's imports of `srGERD::clear` / `flipFrame` (races and menus) |
| `controller` | menus: pad -> arrows/Enter/Esc (SendInput); Options -> Esc everywhere; L1/R1 hold F1/F2 (camera zoom in/out) in races; experimental race remap (off). `GameWinmmPad = 0` (default): hooks `HMG_Cetsup_Win32.dll`'s `joyGetPosEx` import to report no pad, because while that second pad reader (`Win32_Driver::Poll_Controllers`: winmm ids 0 and 1 every frame, axis event on any change > 0.01) sees the pad, the menus drop most pad presses (which part does it is not traced) |
| `engine_log` | calls `HMG_Kernel!Kernel::Toggle_Logging(true)` -> `HMGEHLOG.TXT` |
| `renderer` | `[Display] Renderer` (default Vulkan). `checkDriver` (from `onGameMain`, before rd_config.txt is read) calls the driver's `srDDProbe` and falls back Vulkan -> D3D9 -> DirectX7; `--renderer` is never replaced. Creates a missing `rd_config.txt` (only Display_Config writes it; without it WinMain throws "Cant open config file"), pins api_name/card_id via `file_redirect`, hooks sr.dll LoadLibrary/GetProcAddress (other `srDD_*` refused, device list logged, out-of-range card_id warned) |
| `vulkan_window` | for both our renderers: makes the process DPI aware, and ends it when the window is closed from outside (`WM_CLOSE`, e.g. the taskbar). Alt+F4 never gets that far: the game takes every key pressed with Alt. Left as it is (#58) |
| `crash_report` / `profiler` / `file_versions` | message boxes and serious exceptions in the log; `--profile`; the `version:` lines |
| `game_config` | reads `key = value;` from the game's own text configs |
| `iat` / `config` / `log` | import patching, ini reader (with overrides), `Supreme.log` |

`Supreme.ini` sections: `[General] [Display] [Renderer] [Controller] [DirectInput] [CD] [Fixes]` (our renderers
read `[Renderer]` themselves). `[Music] FixPaths` is the
old name of `[CD] Redirect` and is still read.

## Game internals we've worked out

- **Startup:** `Supreme_WinMain` @ 0x401220 (exe), mutex "Supreme Snowboarding",
  `_spawnl(_P_WAIT,"Display_Config.exe")` returns 0 = play, -1 = error box but continue, other = exit.
  `SupremeApp_Construct` @ 0x451da0 reads `rd_config.txt` (api_name, width, height, depth, card_id,
  fullscreen). card_id is the engine's device id: DirectX7 hardware T&L = 3; **OpenGL = 0**.
- **Display modes:** the game only opens modes the monitor lists, otherwise it drops to 640x480.
  `--res` warns about this.
- **The D3D7 renderer always requests exclusive fullscreen.** Ours use a borderless window.
- **Projection:** all 8 race scenes (`1_background` … `6_snowflakes`, `image_scene`, `overlay_scene`) are
  created by `FUN_1013e460` (Supreme_Game.dll) from `Supreme::Supreme` @ 0x1013dae0 with hard-coded
  4:3 planes. `Scene::Set_Plane(left, bottom, right, top, distance)`: watch the argument order.
  Menus set theirs from `Supreme/mainmenu/Init.txt` (`plane_min_u` …). The menus are flat 4:3 art, so we
  stretch them; widening leaves uncleared side bands.
- **Viewport / clears (sr.dll):** `srGERD` keeps a viewport and a scissor; `openWindowInternal` sets
  both to the full window and nothing in the game calls `setViewPort` / `setScissor` afterwards.
  `srDD_DirectX7` uses viewport ∩ scissor as the D3D viewport, and `srGERD::clear` clears the *scissor*
  rect. `Scene::Begin_Frame` (once per scene) clears depth only, never colour (hence the uncleared
  side bands in widened menus); `Scene::End_Frame` calls `flipFrame`.
- **"Widescreen" radio button** in Supreme.exe (`Widescreen_Selection_Radio_Button::Select`) is a stub
  that only logs.
- **Instant play `-p`:** WinMain checks that lpCmdLine starts with `-p`. Then it reads optional
  `Data\Level_Config.txt` (`default_env/type/level/daytime`; defaults special/tracks/**hotels**/day,
  an unshipped "Trackside Hotels" level, hence a kernel error). We default to PRACTICE/Tracks/Easy.
  The test player is "Iso_Paha_Pelaaja". Rivals: `data/characters/ai_config.txt` `ai_player_count`
  (stock 1); each wants an AI path near a random rating, and a miss asserts (`AI_Player.cpp:225
  path_ != 0`). So `--play` defaults to `--rivals 0`.
  Mechanism (#5): `-p` races use `Basic_Controller::Reset` (Supreme_Game.dll 0x100953b0), which asks
  the AI manager's rated lookup (0x10127980, ±21 rating buckets, built from `AI_Paths/Summary.lst`,
  which the game rewrites after races) and passes an empty result straight on; menu races
  (`Race_Controller::Reset` 0x1007a0c0) fall back to a random path (0x101272b0). `[Fixes]
  RivalsFallback` repoints the `-p` call at 0x100957a4 (bytes verified) to a wrapper that does the same.
- **CD files:** `Main_Menu.dll` FUN_1001f450 probes every drive (skips A:/B:) with fopen for
  `data/anims/snow.hms` (42 MB menu video, CD-only) and the music. If no drive has it, it falls
  back to the local `data/anims/error.hms` (25 KB placeholder); old no-CD copies simply put snow.hms
  there under that name. `gold/silver/pokaal.hms` are the championship/exhibition ceremony podium
  videos (not shown after single races). **`.hms` is Housemarque's video format** (magic `HMGM`,
  decoded by `hmsDecod.dll`, used only by `Main_Menu.dll`); rider animation is `.skl` poses + `.skn`
  skins (`HMG_BNI.dll`), see #14. The intro (`data/intro/intro.avi`, Indeo 5, played by
  `Intro_Video.exe`, which is launched from Display_Config) is deliberately left alone.
  A no-disc setup needs snow.hms, the podium files and all 9 tracks copied from the CD into the same
  folders.
- **Music:** `Data/MUSIC/music_config.txt` lists `data/music/*.adp` (relative to the CD root).
- **Input (Supreme.exe):** `Structure::Joystick_Input` vtable 0x46d864, Update = 0x40e9c0 (we verify the
  prologue before hooking). It reads only X/Y axes plus button 1 (= Ctrl, jump) and button 2 (= Shift AND
  Alt). Fields: +4/+5 tuck (Y > 0.2), +6 Shift, +7 Alt (trick), +8 Ctrl (jump), +0xc steer, +0x1c device
  table (+8 X axis, +0xc Y axis, +0x10 ten button slots; Button::Down = vtable +0x14, Axis::Pos = +0x1c),
  +0x28/+0x2c x/y. Cetsup inverts Y (up = +). The keyboard reader (`Input_Keyboard`, 0x40e1f0) reads a key
  table (app+0x14 -> +0x238: Shift, Ctrl, Alt, left, right, up, down; Cetsup key codes) into the same
  fields, and agrees with the manual: **Ctrl = jump** (hold to charge, release to jump; steering 0 while
  held, 0.3x with Shift), **Shift = sharper turns** (steering is halved without it) and, in the air with
  the arrows, body position for landing, **Alt = trick** (with the arrows: grabs), up = tuck. The pad
  has no sharpen button: steering = x * (1 + stick back) / 2, and with jump held only the outer 20% of
  the stick steers. DualSense via
  DirectInput: 1 Square, 2 Cross, 3 Circle, 4 Triangle, 5 L1, 6 R1, 7 L2, 8 R2, 9 Create, 10 Options.
  D-pad is a POV hat the game never reads.
- **Cameras:** `Data/General/ingamecamera.txt` (+ `_halfpipe`) ships with 4 views; F1 zooms in, F2 out, in
  races. The community add-on lists 35 (format is plain `in_game_camera { name, offset, min_height,
  filter_coef_*, parent_bone, … }`).
- **Detail_Config.txt:** every key is already present. visibility_cube_width 600 works well;
  `enable_fog=1` breaks the ground draw path (and shows no fog under D3D9); ground_detail 5 leaves holes.
  Fog is per level in Level_Data.txt (`fog_color`, `fog_start` 700, `fog_end` 1400).
- **OpenGL renderer:** runs with `--renderer OpenGL --card 0`, but the sky is black because the sky TGAs
  are 8-bit palettised (the community "Wine patch" re-saves them as 24-bit).
- **Cheats** (stored reversed in Supreme_Game.dll): siipiveikkoliitelee, hiihtoope (Guide rider),
  imhotepmaailmojentuhoaja (debug, press E), seivaavideograbbi (video grab), exterminaattori (unknown),
  plus a hard-tracks code (`iipiveikkoliitelee`).
- Some circulating `Supreme.exe` 1.035 builds differ from the official one by 74 bytes of float code.
  Plugin hooks are not affected. Prefer the official exe.

## Testing tips

- Fast loop: `Supreme.exe -p` (practice slope, no menus) or `--play village/easy --time night`.
  Same-frame comparisons: launch, `Start-Sleep 40`, capture. Take a second frame 3 s later as a spare;
  load times vary.
- F12 saves a PNG with our renderers (F4 is the game's own `.tga`). `CopyFromScreen` worked for the old dxwrapper path. **OpenGL fullscreen can't be
  captured** (you get a stale frame), so ask the owner what they see.
- Logs: `Supreme.log` (ours), `HMGEHLOG.TXT` (engine, needs `--engine-log`), `srDD_*.log` (renderer), `Supreme-loader.log` (only if `Supreme.asi` failed to load).
  Windows Application event 1000 = crash.
- Per-launch overrides (`--file`, `--set`) are the way to try settings without touching files.
- Static analysis without Ghidra: pefile + capstone in Python worked well (xrefs to strings, RTTI vtables).

## Where things stand

What works is in `README.md`, what changed in `CHANGELOG.md`.

Open work lives in **GitHub Issues** (`gh issue list`). Labels:
- Priority `P0` (critical) … `P5` (someday/parked). Pick the lowest number first.
- `self-drive`: Claude can do and verify it alone (code, static analysis, D3D9 screenshots; still ask
  before launching the game). `hands-on`: needs the owner (eyes on screen, pad, audio, OpenGL, taste).
- Type: `bug`, `feature`, `enhancement`, `research`; `stock-data` = a mistake in the shipped data, fixed at
  runtime.
- New findings go into an issue (with these labels), not into this file. Close issues with a comment
  saying what was done and the commit.

The community add-on comparison is #17. Engine and data-format research for a reimplementation (#14):
`docs/research/` (specs plus Python parsers that read every shipped file).
