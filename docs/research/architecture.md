# Supreme Snowboarding (1999): engine architecture map

Research for issue #14 (clean-room cross-platform reimplementation). This covers the **architecture
level**: modules, platform surface, class structure, frame model, race-start data flow, and an effort
map. File formats (meshes/materials, animation, levels) are documented separately; this document links
to those topics and only names the files and the code that reads them.

Everything here comes from static analysis of the stock 1.035 install (`<GAME_DIR>`): PE
imports/exports, MSVC RTTI, assert strings, capstone disassembly, and Ghidra decompilation of
`Supreme_Game.dll`. Nothing was run.

Legend: **[C]** confirmed (seen in code, imports, RTTI or strings). **[I]** inferred (strong evidence,
not traced end to end). Addresses are virtual addresses at the default image base (exe `0x400000`,
DLLs `0x10000000`). Vtable addresses come from RTTI (`tools/rtti.py`).

---

## 0. Top findings (read this first)

1. **`.hms` is a video format, not rider animation.** [C] `hmsDecod.dll` exports `Hms::decode_MB_MV`,
   `decode_MB_6BD`, `decodeLzssBlock`, `getRGBRect`, a YCbCr-to-RGB table and a MIDAS audio stream. The
   file magic is `HMGM`. Only `Main_Menu.dll` imports it. So `data/anims/snow.hms` (42 MB, on the CD) is
   a full-motion video used by the menus, and `gold/silver/pokaal.hms` are ceremony videos.
   **Rider animation is something else:** `.skl` skeleton poses plus `.skn` skins, read through
   `HMG_BNI.dll` (Bone_Import) and blended by the `Morph_State` machine in `Supreme_Game.dll`. The
   project's notes (and probably the animation research) should be corrected.
2. **Fixed 100 Hz simulation with a variable-rate render.** [C] dt = 0.01 s (`Supreme.exe` constants
   100.0 @`0x46db0c` and 0.01 @`0x46db08`; `Supreme_Game.dll` 0.01 @`0x10164024`). The loop runs at most
   20 ticks per frame; past that the game slows down. It renders once per frame with no interpolation [I].
   Keyboard events are timestamped and replayed per tick (`Structure::Time_Compensated_Keyboard`).
3. **The engine is data-driven through one text format and a class registry.** [C] Every config file
   is a list of `Name { key = value; ... };` blocks. A generic loader (`Supreme_Game.dll` FUN_100db180,
   `Level_Init.cpp`) dispatches each block to an `*_Initialiser` object by name. There are about 300
   Initialiser classes in RTTI. A level is just a few such files loaded in a fixed order (section 4).
   The parser and registry are the first thing to build.
4. **The game never calls Direct3D itself.** [C] All rendering goes through the SurRender 3D 1.42
   middleware (`sr.dll`, Hybrid Holding, 2220 exports), wrapped by Housemarque's `HMG_3DE.dll`. The
   game subclasses SurRender `srModel`/`srModelInstance` for its custom geometry: terrain, particles,
   rider, HUD. Replacing the renderer means re-implementing a **small subset of SurRender's scene and
   material model** (8 layered scenes, meshes, materials, cameras), not D3D7.
5. **AI uses the same player physics as the human, driven by a path-following input.** [C]
   `AI_Player` derives from `Player`, and its update slot calls `Player::Update` @`0x100849e0`, which
   runs the physics step @`0x10098360`. `AI_Player_Input` (an `Input` subclass, `Get_Target(float&,float&)`)
   steers along a **recorded path** (`AI_Paths/AI_Path_N.dat`, roughly 270 points each), picked by rating
   from `Summary.lst` [I]. The paths were recorded in a built-in "AI learning mode"
   (`Supreme::Set_AI_Learning_Mode` @`0x10142130`). So AI is cheap once physics exists. Physics feel is
   the crux of the project.
6. **Replays and the Guide rider are per-tick state recordings.** [I] `Replay_N.dat`/`Guide.dat`
   (header version 5, frame count, player name, then about 109 bytes per tick at 100 Hz) are played back
   by `Ghost_Player`, which derives from `Player_Base` (not `Player`) and so has no physics. Replays
   can therefore be shown before physics exists, and the shipped replays make a **ground-truth oracle
   for tuning the reimplemented physics**.
7. **A lot can be skipped.** About a quarter of all shipped code (by code-section size) is network play (`Supreme_Server`, `HMG_Tenor*`,
   `Net_Player`), the in-game level editor (113 KB of code), the menu editor, the benchmark mode, the
   profiler, unused SurRender back-ends (Glide, DX6, software, 9 CPU-specific `srVP_*` paths) and
   unused plugins (`srEXT_HTTP/Unzip/LWO/Inspector`, `srHXImporter.dll`, which no module loads).

---

## 1. Modules

### 1.1 Layers

| Layer | Modules | Origin |
|---|---|---|
| Launcher / tools | `Display_Config.exe` (MFC settings dialog, writes `rd_config.txt`), `Intro_Video.exe` (MCIWnd AVI player), `Uninstall.exe` | Housemarque / MS sample |
| Game flow ("Structure") | `Supreme.exe` | Housemarque, `Supreme\Structure\Impl` |
| Game simulation | `Supreme_Game.dll` | Housemarque, `Supreme\Supreme_Game\Impl` |
| Menus | `Main_Menu.dll`, `UIT.dll` (UI toolkit), `SR_UIT.dll` (UIT on SurRender) | Housemarque, `Supreme\Main_Menu`, `Supreme\UIT` |
| Net game | `Supreme_Server.dll` | Housemarque |
| HMG engine libs | `HMG_Kernel`, `HMG_HTL_2`, `HMG_Grandma`, `HMG_Legacy`, `HMG_3DE`, `HMG_BNI`, `HMG_Cetsup*`, `HMG_Sound`, `HMG_OSD`, `HMG_Profiler`, `HMG_Tenor*`, `hmsDecod` | Housemarque in-house ("EDGE", "HTL", "gck" = Game_Construction_Kit) |
| 3D middleware | `sr.dll` + `srDD_*` (render device drivers) + `srVP_*` (vector processors) + `srEXT_*` (plugins) + `srHXImporter.dll` | SurRender 3D 1.42, Hybrid Holding Ltd. (third party) |
| Audio core | inside `HMG_Sound.dll`: MIDAS Digital Audio System sources (`midas.c`, `dsound.c`, `winwave.c`, `loadxm.c` ...) | MIDAS (Sahara Surfers, third party), wrapped as `Game_Construction_Kit::Sound_System` |
| Runtime | `msvcrt.dll`, `msvcp60.dll`, `mfc42.dll` (tools only) | MSVC 6 (all modules linker 6.0, except `srVP_KNI` 5.10) |

Build paths in the assert strings show the source tree: `E:\work\ht\Supreme\{Structure,Supreme_Game,Main_Menu,UIT}`,
`E:\work\ht\EDGE\HMG_Kernel`, `E:\work\ht\HTL`, `E:\work\ht\gck\Sound`, `E:\work\ht\bones`,
`E:\work\ht\3de`, and SurRender's `D:\WORK\hp\3de\sr`.

### 1.2 Module table

Imports are counted by number of functions (from `tools/pe_survey.py`). "text" is the size of the code section.

| Module | text | Role (one line) | Imports from (in-house) | Notes |
|---|---:|---|---|---|
| `Supreme.exe` | 430K | WinMain, window, app object, **game-flow state machine** (`Structure::Game`/`Menu` subclasses), main loops, saves, net lobby | Supreme_Game(38) Main_Menu(31) HMG_Kernel(38) HMG_Sound(24) HMG_Cetsup(12)/_Win32(6)/_DI(2) HMG_3DE(10) HMG_HTL_2(9) HMG_Grandma(6) HMG_Legacy(4) Supreme_Server(5) HMG_Tenor(1)/_WSA(1) | 147 RTTI classes; exports 63 (`Structure::*` radio buttons/listener, used by Main_Menu callbacks) |
| `Supreme_Game.dll` | 1414K | **The race**: object system, player physics, tricks, AI, terrain, particles, sound objects, HUD, replays, cameras, level editor | HMG_HTL_2(96) HMG_3DE(76) sr(143) HMG_Kernel(27) HMG_Sound(26) HMG_BNI(20) HMG_OSD(11) SR_UIT(9) HMG_Cetsup(5) Supreme_Server(4) HMG_Grandma(4) HMG_Legacy(4) HMG_Profiler(1) | 877 RTTI type names, ~14,000 functions; exports only 71 (`Supreme`, `Detail_Control`, `Music_Handler`, `Cheat_Flags`, `AI_Player_Input`) |
| `Main_Menu.dll` | 271K | Menu runtime: pages from data templates, 3D buttons (`.hx`), rider/board showers, localisation, menu FMV (`.hms`), `.vue` camera/object animation | UIT(290) sr(88) SR_UIT(40) HMG_3DE(31) HMG_HTL_2(29) hmsDecod(24) HMG_Kernel(15) HMG_BNI(11) HMG_Legacy(3) HMG_Sound(3) HMG_Cetsup(1) | probes all drives for `data/anims/snow.hms` (CD) |
| `UIT.dll` | 115K | Generic UI toolkit: components, containers, layout, lists, buttons, text fields, input events | HMG_HTL_2 HMG_Kernel HMG_Legacy | renderer-agnostic (`Null_UI_Render`) |
| `SR_UIT.dll` | 72K | UIT rendering on SurRender: plane fonts, text lines, textured/untextured planes | UIT sr HMG_3DE HMG_HTL_2 | also used by the game for HUD text |
| `Supreme_Server.dll` | 41K | Network race server/client (`Supreme_Netserver::Server_Transponder`, `Remote_Connection`, `Service_Thread`) | HMG_Tenor/_WSA HMG_Kernel | skippable |
| `HMG_Kernel.dll` | 21K | Base: `Kernel::Time` (QPC), threads, mutexes, `Kernel::Error` exceptions, `Throw_Error(expr,msg,file,line)`, error log (`HMGEHLOG.TXT`), `Idle` | none | "EDGE" |
| `HMG_HTL_2.dll` | 54K | Housemarque Template Library: intrusive lists/trees (`DLIL_*`, `FLIT_Tree`), `Vector_3`/`Matrix_3x3`, **config parser** (`Config_Base`, `Item_Ref_Base`, `CPP_Identifier`, `CPP_String_Literal`), hash tables (`HTSC_*`), `File_Ptr`, `XOR_Cipher.h` | Kernel | 324 exports |
| `HMG_Grandma.dll` | 10K | Stream "grammar" helpers: `Match`, `Opt_Match`, `Get_Literal`/`Put_Literal`, `To_String`, `Format` | Kernel | |
| `HMG_Legacy.dll` | 4K | `Legacy::Segment(istream, '{','}',';')`: splits a text file into blocks; `Line`, `Word` | Kernel | used by the block loader |
| `HMG_3DE.dll` | 140K | "Threedee_Engine": wrapper over SurRender. `Engine` (device/API select, display mode, texture dirs), `Scene` (Set_Plane, Begin/End_Frame, Render), `Trimesh(_Config)`, `Skin_Mesh`, `Morph_Data`/`Morphing_Mesh`, `Memory_Texture`, `Resource_Handler` (texture cache), `Camera_Path`, **`.hx` importer** (`srGFInterface.cpp`) | sr(291) HTL Kernel BNI Grandma Legacy | |
| `HMG_BNI.dll` | 24K | "Bone_Import": skeleton `Hierarchy`, `Sequence`/`Frame`, `Skin`/`Skin_File` | HTL Kernel | rider skeletal animation (see animation doc) |
| `HMG_Cetsup.dll` | 6K | "Cetsup" controller abstraction: `Driver`, `Controller`, `Keyboard`, `Joystick`, `Mouse`, `Axis`, `Vibrating`, `Forceable`, key events/listeners | Kernel | |
| `HMG_Cetsup_DI.dll` | 42K | Cetsup on **DirectInput 5** (`DI_Driver`, `DI_Joystick`, `DI_Keyboard`, `DI_Mouse`, axes/buttons) | Cetsup Kernel | `DirectInputCreateA` |
| `HMG_Cetsup_Win32.dll` | 18K | Cetsup on window messages + `joyGetPosEx` (`Win32_Driver::Translate(MSG&,Time)`) | Cetsup Kernel | |
| `HMG_Sound.dll` | 103K | `Game_Construction_Kit::Sound_System`: samples, streams, 3D `Source`/`Observer`, ADPCM; built on MIDAS (software mixer, also MOD/S3M/XM/IT loaders) | HTL Kernel | loads `dsound.dll` dynamically, waveOut fallback |
| `HMG_OSD.dll` | 93K | OS-dependent grab-bag: DirectDraw helper, sockets, registry key, file dialogs, threads, timers, keys, command-line parser, mouse | HTL Kernel | game uses only mouse + `OSD::Timer` |
| `HMG_Profiler.dll` | 5K | Memory profiler | Kernel OSD | skippable |
| `HMG_Tenor.dll` / `HMG_Tenor_WSA.dll` | 1K / 28K | Network transport abstraction (TCP/UDP, datagram addresses) / Winsock implementation | Kernel | skippable |
| `hmsDecod.dll` | 11K | **HMS video decoder** (`Hms` class: macroblock + motion vectors + LZSS, YCbCr, MIDAS audio stream) | OSD | menu FMV |
| `sr.dll` | 493K | SurRender 3D 1.42 core: scene graph (`srNode`, `srCamera`, `srLight`, `srModel`, `srMeshModel`, `srModelInstance`), materials/textures, `srGERD` (rendering device interface, 310 exports), vertex pipeline, registry of classes, plugin loader | (none in-house) | loads `srDD_*`, `srVP_*`, `srEXT_*` at runtime |
| `srDD_DirectX7/DirectX6/OpenGL/Glide3x/Software2.dll` | 12–112K | SurRender render device drivers (`srDDInitDevice` ...) | none | DX7 loads `ddraw.dll`/`DirectDrawCreateEx`; only DX7 and OpenGL matter |
| `srVP_*.dll` (9) | 17–83K | SurRender CPU transform/lighting paths (486, Pentium, MMX, PPro, PII, KNI/SSE, 3DNow!, generic, x86) | none | irrelevant to a port |
| `srEXT_default.dll` | 22K | SurRender I/O plugin: TGA, BMP, PCX, DDS, 3DF | sr | TGA is required |
| `srEXT_JPEGImporter.dll` | 81K | JPEG import | sr | required (sun flares, sky, menus are `.jpg`) |
| `srEXT_Unzip/HTTP/LWOImporter/Inspector.dll` | | zip archives, HTTP fetch, LightWave import, MFC debug inspector | sr | no data uses them [I] |
| `srHXImporter.dll` | 40K | Older `.hx` importer (May 1999) | sr | **not imported or named by any module**; `HMG_3DE` has its own `.hx` reader |

### 1.3 Dependency graph

```mermaid
graph TD
  EXE[Supreme.exe<br/>Structure: flow, loops, saves]
  GAME[Supreme_Game.dll<br/>race simulation]
  MM[Main_Menu.dll]
  UIT[UIT.dll]
  SRUIT[SR_UIT.dll]
  SRV[Supreme_Server.dll]
  K[HMG_Kernel]
  HTL[HMG_HTL_2<br/>containers, config parser]
  GR[HMG_Grandma]
  LEG[HMG_Legacy]
  E3D[HMG_3DE<br/>engine over SurRender]
  BNI[HMG_BNI<br/>bones]
  CET[HMG_Cetsup]
  CDI[HMG_Cetsup_DI]
  CW32[HMG_Cetsup_Win32]
  SND[HMG_Sound<br/>MIDAS inside]
  OSD[HMG_OSD]
  PROF[HMG_Profiler]
  TEN[HMG_Tenor / _WSA]
  HMS[hmsDecod<br/>HMS video]
  SR[sr.dll SurRender 1.42]
  SRDD[srDD_DirectX7 / OpenGL / ...]
  SRVP[srVP_* CPU paths]
  SREXT[srEXT_default / JPEG / ...]

  EXE --> GAME & MM & SRV & E3D & SND & CET & CDI & CW32 & K & HTL & GR & LEG & TEN
  GAME --> E3D & SR & BNI & SND & HTL & K & SRUIT & OSD & CET & GR & LEG & SRV & PROF
  MM --> UIT & SRUIT & E3D & SR & BNI & HMS & SND & HTL & K & LEG & CET
  SRUIT --> UIT & SR & E3D
  UIT --> HTL & K & LEG
  SRV --> TEN & K
  E3D --> SR & BNI & HTL & K & GR & LEG
  BNI --> HTL
  CDI --> CET
  CW32 --> CET
  HMS --> OSD
  PROF --> OSD
  OSD --> HTL
  SND --> HTL
  HTL --> K
  GR --> K
  LEG --> K
  CET --> K
  TEN --> K
  SR -. LoadLibrary .-> SRDD & SRVP & SREXT
```

### 1.4 Startup sequence (exe)

[C] unless marked. Addresses are in `Supreme.exe`.

1. `Supreme_WinMain` @`0x401220`: mutex "Supreme Snowboarding", `_spawnl(Display_Config.exe)`
   @`0x401285`, `RegisterClassA` @`0x4018e1`, `CreateWindowExA` @`0x4019c2`.
2. App construction (`SupremeApp_Construct` @`0x451da0`, reads `rd_config.txt`), in this order:
   `Cetsup::DI_Driver(hwnd,hinst)` @`0x452188`, `Cetsup::Win32_Driver(hwnd)` @`0x4521c3`,
   `Threedee_Engine::Engine(...)` @`0x452689`, `Detail_Control::Initialise_Texture_Directories`
   @`0x4526a0`, `Engine::Select_Render_API` @`0x4526b0`, `Engine::Select_Card` @`0x452719`,
   `Engine::Open_Display` @`0x452763`, `Sound_System()` @`0x452bf3`,
   `Supreme_Snowboarding::Supreme(engine, keyboard, joystick, mouse)` @`0x452e43`,
   `Main_Menu::Menu(...)` @`0x4530f7`, `Menu::Init_Main_Menu` @`0x45315f`.
3. App global pointer @`0x4889c4`. Fields seen: `+0x04` `Supreme*`, `+0x10` `Main_Menu::Menu*`,
   `+0x14` settings block, `+0x28` Cetsup devices (keyboard polled via vtable `+0x14`).

---

## 2. Platform surface (what a portable engine must replace)

Grouped by module. Everything is from import tables or `LoadLibrary`/`GetProcAddress` strings [C].

| Area | Who | API used | Portable replacement |
|---|---|---|---|
| **Rendering** | `srDD_DirectX7.dll` | `LoadLibrary("ddraw.dll")`, `DirectDrawCreateEx` → DirectDraw 7 / Direct3D 7 (COM, no static imports) | Own renderer (GL/Vulkan/WebGPU via SDL3 or sokol/bgfx/wgpu) |
| | `srDD_OpenGL.dll` | opengl32: about 60 GL 1.1 calls (`glDrawElements`, `glTexImage2D`, `glTexSubImage2D`, vertex/color/texcoord arrays, `glLoadMatrixf`, fog, alpha test, blend), `wgl*`, `ChangeDisplaySettingsA` | same; this is a good reference for which state the engine needs |
| | `srDD_Glide3x/DirectX6/Software2.dll` | Glide 3, DD6, GDI DIB | not needed |
| | `HMG_OSD.dll` | `ddraw.dll` `DirectDrawCreate` (helper, not used by the game [I]) | none |
| | `HMG_3DE.dll`, `sr.dll` | `SetWindowPos/ShowWindow/SetFocus`, `CreateWindowExA` (sr can make its own window), `HKCU\SOFTWARE\Hybrid` registry (SurRender device config), `version.dll` | window via SDL |
| **Window / messages** | `Supreme.exe` | `RegisterClassA`, `CreateWindowExA`, `AdjustWindowRect`, `PeekMessageA`/`GetMessageA`/`DispatchMessageA`, `GetSystemMetrics` | SDL event loop |
| | `Supreme_Game.dll` | `PeekMessageA` during level loading (loading screen pumps messages) | |
| | `HMG_Kernel.dll` | `MessageBoxA`, `PostThreadMessageA` | |
| **Input** | `HMG_Cetsup_DI.dll` | `DirectInputCreateA` (DI 5): joystick, keyboard, mouse devices | SDL gamepad/keyboard/mouse |
| | `HMG_Cetsup_Win32.dll` | WM_KEY*/mouse messages, `MapVirtualKeyA`, `VkKeyScanA`, `ClipCursor`, `SetCursorPos`, `ShowCursor`, winmm `joyGetPosEx` | |
| | `HMG_OSD.dll` | `GetAsyncKeyState`, `GetCursorPos` (game's mouse helpers) | |
| | Force feedback | `Cetsup::Vibrating/Forceable::Vibrate(float,float)` interface exists [C]; DI effect use not traced [I] | SDL rumble |
| **Audio** | `HMG_Sound.dll` (MIDAS) | `LoadLibrary("dsound.dll")` + `DirectSoundCreate`; fallback winmm `waveOutOpen/Write/...`; own mixing thread (`Start_Autopoll`), `CreateFileA/ReadFile` for streams | miniaudio / SDL audio / OpenAL Soft; mixer can be ours (16 sample + 2 stream channels at 22,050 Hz, `Data/Sound_Config.txt`) |
| | 3D sound | computed in engine (`Sound_System::Source::Set_Position/Velocity`, `Observer`, attenuation floor) | same (simple pan/attenuation/doppler) |
| **Video** | `Intro_Video.exe` | msvfw32 `MCIWndCreateA`, winmm `mciSendCommandA` → `data/intro/intro.avi` (Indeo 5) | skip, or play a user-converted file; Indeo decoding is a separate problem |
| | `hmsDecod.dll` | own codec (pure CPU) + `HMG_OSD` file/timer | port the decoder (small: 11K of code) |
| **Timing** | `HMG_Kernel.dll` | `QueryPerformanceCounter/Frequency`, `timeGetTime`, `Sleep` | `std::chrono` / SDL ticks |
| **Threads** | Kernel, OSD | `_beginthreadex`, mutexes, critical sections, `TerminateThread` | `std::thread`. The game simulation is single-threaded; threads are for the MIDAS poll, HMS decode, and network |
| **File I/O** | all | msvcrt `fopen`, iostream `filebuf`, `CreateFileA`; `GetLogicalDriveStringsA` + drive probing for the CD (`Main_Menu`, `Supreme_Game`, `Display_Config`, `Intro_Video`); `FindFirstFileA`, `CreateDirectoryA`, `CompareFileTime` (saves, replays) | VFS over the user's install/ISO; case-insensitive lookup is required (paths in data mix case: `Data/Levels/alpine/tracks/easy`) |
| **Registry** | `sr.dll` (`HKCU\SOFTWARE\Hybrid`), `HMG_OSD` (generic `Registry_Key`) | `RegOpenKeyEx/QueryValueEx/SetValueEx` | none; the game itself keeps settings in text files (`Saved_Data/*.txt`, `Data/Detail_Config.txt`, `rd_config.txt`) |
| **Network** | `HMG_Tenor_WSA` (ws2_32: TCP/UDP), `HMG_OSD`/`srEXT_HTTP` (wsock32), `Supreme.exe` (`gethostname`) | | skip initially |
| **Misc** | `Supreme.exe` `GetUserNameA` (default player name [I]); `Supreme_Game`/`Display_Config` `ShellExecuteA` | | trivial |

The game code (`Supreme_Game.dll`) imports only 13 Win32 functions. Everything else goes through
HMG or SurRender. That is the main reason a port is tractable.

---

## 3. Game structure

### 3.1 Two state machines: flow (exe) and race (DLL)

**Flow layer, `Supreme.exe` `Housemarque::Structure`** [C] (vtables from RTTI):

- `Structure::Game` (16-slot vtable @`0x46dac4`): one per game type. Slot 4 = `Cycle(Kernel::Time)`
  @`0x426570`, which calls `Supreme::Cycle`. Subclasses:
  `Arcade_Game` @`0x46da0c` → `Arcade_Race_Game` @`0x46d730`, `Arcade_Half_Pipe_Game` @`0x46d6a8`,
  `Arcade_Stadium_Ramp_Game` (big air) @`0x46d664`, `Arcade_Time_Attack_Game` @`0x46d6ec`;
  `Championship_Game` @`0x46da60`; `OEE_Game` @`0x46e1d4` (OEE = "Exhibition" in the UI strings);
  `Practise_Game` @`0x46d7c8`; `Network_Game` @`0x46e184`.
- `Structure::Menu` (5 slots @`0x46db18`): about 80 menu "action" nodes bound to button/page IDs:
  `Main_Menu`, `Options_Menu`, `Championship_*` (Sequence, Qualification, Practise_Race, Race),
  `OEE_*`, `Arcade_*`, `Multiplayer_{Split_Screen,Network,Half_Pipe,Stadium_Ramp}_Race`,
  `Network_*`, `In_Game_{Restart,Quit_Game,Return_To_Track,Start_Replay,Next_Music,Prev_Music,Retire_Race}`,
  `Hall_Of_Fame`, `Credits_Menu`, `Load`/`Save`, `Create_Player_*`. Base classes `Menu_Race` and `Menu_Sequence`.
- `Structure::Main_Menu_Listener` (22 slots @`0x46e0e4`) receives `Main_Menu::Menu_Listener` callbacks.
- Inputs: `Structure::Input_Keyboard` @`0x46d80c`, `Joystick_Input` @`0x46d864`, `Mouse_Input` @`0x46d8a0`
  (all `Supreme_Snowboarding::Input`, 8 slots); `Time_Compensated_Keyboard`/`TC_Kbd_Impl` @`0x46d8e8`.
- Net: `Net_Game_Impl`, `Server_Scanner` (thread, UDP broadcast "Anyone wanna play Supreme Snowboarding?"),
  `Net_Game_Server::Beacon`.

**Race layer, `Supreme_Game.dll` `Housemarque::Supreme_Snowboarding`** [C]:

- `Supreme` (non-polymorphic, exported): ctor @`0x1013dae0` (creates the 8 scenes via FUN_1013e460),
  `Reset` @`0x1013e890` (reads `supreme/game/game/config.txt`), **`Enter(Input*, Supreme_Start_Info_Struct*)`
  @`0x1013ea70`** (race start), `Exit` @`0x1013fb20`, **`Cycle(Time)` @`0x1013fe40`** (one tick),
  `Paint` @`0x10140500`, `Stop`, `Restart` @`0x10140920`, `Set_Replay_Mode` @`0x101417e0`,
  `Set_Game_Mode` @`0x10141860`, `Save_Replay` @`0x10141fa0`, `Set_Net_Mode` @`0x10142030`,
  `Set_AI_Learning_Mode` @`0x10142130`, `Get_Game_Mode` @`0x10142d10`,
  `Return_Active_Player_To_Track` @`0x10142d70`. Mode field at `this+0x94` (0 = game, 1 = replay [C];
  net and learning modes are separate flags [I]). Scene vector at `this+0x84..0x88` (read by the exe's render loop).
- Game context singleton: `DAT_101d5460` (accessor FUN_1013e410). Holds the tick counter (`+0x24`),
  `Engine*` (`+0x38`), the root object manager (`+0x40`), **dt (`+0x140` = timescale x 0.01)**, the
  halfpipe/ramp flags (`+0x174/+0x175`), and the level file paths (`+0x7c ... +0x12c`, section 4) [C].
- `Supreme_Start_Info_Struct` (exported, `Reset` @`0x10142db0`): environment, type_name, level, daytime,
  players and options (logged by `Enter`) [C].

### 3.2 Object system ("Sbo")

[C] from RTTI. Vtable addresses are given.

```
FLIT_Tree<Sbo>                         (HTL intrusive first-child/next-sibling tree)
 └─ Sbo @10163a00            slot0 dtor, slot1 Update (per tick), slots 2-5 tree/visit helpers
     ├─ Root_Object @10163a50, Reference, Player_Handler @1016aa60, Speaker_Tree_Node, Wind_Sound,
     │  Dazzle_Mesh, Fence2, Model_Instance_Base @1016de6c → Morphing_Model_Instance → Player_Model_Instance
     ├─ Static_Object @10164190 → Basic_Light → Spot_Light; Basic_Offset;
     │     Editable_Static_Object → Fence, Player_Start_Location, Simple_Editable_Static_Object → MD_* (≈150 classes)
     └─ Sbo_Frame @10163b44  (has a transform)
          ├─ Space_Object @10163af0 → Basic_Camera, Basic_Mesh, Animated_Mesh, Point → {Startpoint,
          │     Checkpoint1/2, Finishpoint, Safeplane, Collisionplane}, Sound_Object → {Player_Sound,
          │     Collision_Sound}, Snowmark, Polygon_Model_Space_Object
          ├─ Dynamic_Object → Editable_Dynamic_Object → Camera (trackside), Fixplane_Point,
          │     Complex_Editable_Dynamic_Object → MD_Banner_*, MD_Lamp, MD_Light_Flare, MD_Plane_Audience_* ...
          ├─ Player_Base @10169ebc (22 slots) → Player @10169e10 (23) → AI_Player @1016dc1c
          │                                  → Ghost_Player @10169b74 (replay/guide, no physics)
          │                                  → Net_Player @10169cc0
          └─ Environment_Cube, Global_Snowmesh, Ground_2_Instance, On_Screen_Display @10166130,
             Track_Map, Safety_Spline, Snow_Trail → Player_Trail
Physics @10163b10 (pure interface, 5 slots), mixed into Sbo-derived classes
```

- `Root_Object` updates the tree once per tick: `Supreme::Cycle` → FUN_10004be0 → `(*root)->vtbl[1]()` [C].
- Drawable things are SurRender subclasses held by the Sbos: `Ground_2_Model`/`Ground_2_Instance`
  (terrain), `Player_Model_Scene(_Base)`, `Polygon_Model_Scene(_Base)`, `Snow_Flake_Model`,
  `Dust_Model/Instance`, `Snow_Stream`, `STSM/STPM/STTM/STTRM_Instance` (single-texture square/patch/
  triangle/tile meshes), `Dazzle_Model`, `Overlay_Object_Scene`, `Basic_Image_Model`, `Bonemesh` [C].
- The `MD_*` classes (489 of the 795 game RTTI classes: object + `_Initialiser` + `_Class_Initialiser`
  + `_Mesh/_Light/_Animated_Mesh/_2D_Mesh/_Editor_Mesh` initialisers) come from two macros
  (`Simple_Object_Creation_Macro.cpp`, `Complex_Object_Creation_Macro.cpp`). They differ only in name.
  A reimplementation can **collapse them into one data-driven "static decoration" and one "animated
  decoration" class** keyed by the block name [I].

### 3.3 Initialisers and the config layer

- Text format [C]: `Name { key = value; key = {x,y,z}; key = "string"; nested { ... }; };` (see
  `Data/General/System_Classes.txt`). The parser lives in `HMG_HTL_2`:
  `operator>>(istream&, Config_Base&)` fills typed fields registered as `Item_Ref_Base(CPP_Identifier,
  Config_Base&)`. Field types seen in RTTI: `Floating_Wrapper<float>`, `Integer_Wrapper<int|uint|bool>`,
  `Vector_3<float>`, `std::string`, `Quaternion`, `Control_Point_List`. Block splitting is done by
  `HMG_Legacy::Segment(is,'{','}',';')`.
- `Supreme_Snowboarding::Config_Base` @`0x1016b3c0` (game-side config objects: `Player_Config`,
  `Morph_Config`, `Generic_Config`, `Player_Handler::Handicap_Config`, `Player_Sound::Config`,
  `Wind_Sound::Config`). Code region `config_base.cpp` @`0x100cc230`.
- `Initialiser` @`0x10164360` (3 slots) and `Editable_Initialiser`: each named block type has one.
  System ones: `Resource_Handler_Initialiser`, `On_Screen_Display_Initialiser`, `Variable_Initialiser`,
  `Object_Data_File_Initialiser`, `Map_Initialiser`, `Ground_Mesh_Resource_Initialiser`,
  `Light_Class_Initialiser`, `Environment_Cube_Initialiser`, `Global_Snowing_Class_Initialiser`,
  `Player_Initialiser`, `Ghost_Player_Initialiser`, `Camera_(Class_)Initialiser`, `Point_*`,
  `Check_Point_Class_Initialiser`, `Fence_*`, `Fixplane_Point_*`, `Safety_Spline_Class_Initialiser`,
  `Speaker_Initialiser`, `Wind_Sound_Class_Initialiser`, `Music_Handler::Music_Initialiser` /
  `Play_Music_Initialiser`, plus the `MD_*` ones. Pattern: `Object_Classes.txt` holds `<X>_Class { ... }`
  (shared resources: meshes, lights) → `MD_<X>_Class_Initialiser`; `Object_Data.txt` holds the placed
  instances `<X> { loc...; }` → `MD_<X>_Initialiser` [C for names, I for the exact dispatch key].
- Generic block-file loader: **FUN_100db180** (`Level_Init.cpp`). It counts the blocks (for the
  loading bar), reopens the file, calls FUN_100d8ce0 per block (read the name, dispatch), updates the
  loading meter, renders a loading frame (`Scene::Begin_Frame/Render/End_Frame`) and pumps
  `PeekMessage` [C]. Error: `"Cant open initialiser file"` → `Kernel::Throw_Error` [C].
- Errors and asserts [C]: `Kernel::Throw_Error(expr, msg, file, line)` throws `Kernel::Error`. The top level
  catches "SUPREME CATCHED A KERNEL EXCEPTION:" and logs to the Kernel error log (`HMGEHLOG.TXT`, enabled
  by `Kernel::Toggle_Logging`). The "kernel error" box the project hit with the hotels level is this path.

### 3.4 Player: input → control → physics → pose

`Player::Update` (vtable slot 1) @**`0x100849e0`**, called every tick from the Sbo tree [C]:

1. `Input::Update` (vtable +4 on the player's `Input*` at `this[0x45]`): human `Input_Keyboard`/
   `Joystick_Input` (exe) or `AI_Player_Input` (`Update` @`0x1012b3b0`).
2. Pose/morph pre-step FUN_1008d670 (player model, input, control).
3. If the `Player_Controller` (`this[0x55]`) lets the player ride: `Player_Human` control mapping
   FUN_10095f40 (`Player_Human.cpp`, uses `gen_cnf.squat_speed_limit`, `start_push_speed_limit` from
   `plrgencnf.txt`) → pose → **physics step FUN_10098360** (`Player_Physics.cpp`, about 1,800 decompiled
   lines; contact resolution FUN_1009cc30 "Resting contact ERROR"; vector helpers, `Inv_Sqrt`).
4. Trigger tests against the object list (checkpoints, collision planes) and callback via vtable +0x10.
5. Store previous/current position, post-physics pose FUN_1008d770.
6. Replay recording FUN_1009e8f0 (`Player_Replay.cpp` region), HUD source update FUN_1012d530,
   sound update (`this[0x2e]`), controller update FUN_100a50d0, particles, then FUN_10087d00 (tricks/state [I]).

Supporting classes [C]:
- **Morph states** (8-slot vtables): `Morph_State` @`0x1016a950`, `Simple_State`, `Norm`, `Push`,
  `Down`, `Ollie`, `On_Air`, `Trick`, `Landing`, `Fall`, `Tumble`, `Stance_Simple`. They drive pose
  blending (`Blends`) between `.skl` skeleton poses (`Data/Characters/Bone_Player*/*.skl`, about 180 files).
  Details belong in the animation doc.
- **Trick detection and scoring**: `Trick_Snooper_Base` @`0x10169d6c`, `Trick_Snooper` @`0x1016af9c`
  (`Trick_Snooper.cpp` @`0x100a95d0`). Reads the per-level `judge.txt`. Keys: `Rotation`,
  `Non_Rotation`, `Bigair`, `Pipe_Amplitude`, `Bigair_Amplitude`, `height_max_points`, `grab`, `flip`,
  `alley_oop`, `p180`, `to_fakie`, `landing`, `clamp`; outcomes `pipe_success/failure`,
  `big_air_success/failure`, `END_normal/technical/high`.
- `Player_Factor.cpp` (FUN_10091c70 ...): character × board stats (`player_types.txt`, `board_types.txt`) [I].
- `Player_Handler` @`0x1016aa60` (`Player_Handler.cpp` @`0x100953b0`): owns the riders and handicap
  (`handicap_cnf.txt`: `max_slowdown_ai/human`, `goal_dist_diff_max_meters`, i.e. rubber-banding).
- **Player controllers** (rules per game mode, 5 slots): `Player_Controller` @`0x10169a30` →
  `Race_Controller`, `Time_Race_Controller`, `Practise_Controller`, `Championship_Practise_Controller`,
  `OEE_Practise_Controller`, `Qualification_Controller`, `Pipe_Controller` (halfpipe),
  `Air_Controller` (ramp/big air), `Multiplayer_Controller`, `Replay_Controller`, `Basic_Controller`,
  `AI_Heuristic_Controller` @`0x1016dbc4`.
- Rider models: `Player_Model` → `Normal_Player_Model`, `Net_Player_Model`; `Bonemesh`/`Shadow_Bonemesh`
  (`player_bone_mesh.cpp`, `bone_api.cpp`); `Player_Particles` (snow spray), `Player_Trail`, `Snowmark`.

### 3.5 AI

[C] unless marked.
- `AI_Manager.cpp` (FUN_10126ee0, FUN_10127380), `AI_Player.cpp` (FUN_1012a1a0; `ai_config.txt` read in
  FUN_1012a700), `AI_Player_Input` (exports `Update` @`0x1012b3b0`, `Reset` @`0x1012c880`,
  `Get_Target(float&,float&)` @`0x1012ca00`), `AI_Heuristic_Controller` (FUN_10125200), `AI_Fence`.
- Data: `data/characters/ai_config.txt` (`ai_player_count`, characters),
  `ai_steering_tweak_config.txt` (evasion range, speed fudge, deviation and slant compensation),
  `data/general/AI_Plr_Config.txt` (opponent names/ratings, read by the exe), per level `AI_PATHS/AI_Path_N.dat`
  + `Summary.lst` (index, time in seconds, rating-like number), `AI_Ratings.txt`, `AI_Times_Config.txt`
  (`ai_minimum_time`/`ai_maximum_time`), `AI_Scores_Config.txt`; halfpipe `AI_<mode>_Club_N_Config.txt`
  (`score_0..4`, `variance`, `min`, `max`).
- Model [I]: pick a recorded path near the opponent's rating (a miss asserts at `AI_Player.cpp:225 path_ != 0`,
  already documented), steer the normal physics toward the path target point, evade other riders.
  Halfpipe directories ship only `Summary.lst` and no path files, so **halfpipe/ramp AI scores are
  likely generated from the club config (score + variance)**, not simulated.

### 3.6 Cameras, HUD, sound triggers, effects

- **In-game camera** [C]: `Supreme+0x44`, configured from `data/general/ingamecamera.txt` (FUN_100103e0)
  or `ingamecamera_halfpipe.txt` (FUN_10011850), updated every tick by FUN_10011c10 (a large float
  routine: follow/filter). `Basic_Camera` @`0x10163cac`. Trackside `Camera` objects (66 in an
  `Object_Data.txt`) feed replays [I]. `observer_config.txt` (sound listener). Menu fly-throughs use
  `HMG_3DE::Camera_Path` and `.vue` files.
- **HUD** [C]: `data/General/HUD_Config.txt` (FUN_100433f0, FUN_10044e10), `On_Screen_Display`,
  `HUD_Meter_Polygon_Patch`, `HUD::Text`, `hud_source.cpp` @`0x1012da60`, `Overlay_Object_Scene`,
  `data/hud/meters/tricnf_*.txt`/`matlist_*.txt`, text via `SR_UIT::Sr_Plane_Text_Line`. "GET READY"/"GO"
  timing keys (`get_ready_start_time`, `go_end_z` ...), `%3.3dkm/h` speed readout.
- **Sound triggers** [C]: `Player_Sound` (`plrSndCnf.txt`: `hard_landing_N_file`, `easy_jump_N_file`,
  `hop_N_file`, `close_call_file`, `death_scream_file`, `victory_N_file`, `out_of_my_way_N_file` ...),
  `Player_Speech` per character (`/speech_cfg.txt`), `Collision_Sound` (`collision_sound.cpp`),
  `Wind_Sound` (`wind_whistle.wav`, `wind_humm.wav`), `Speaker` (positional emitters placed in levels),
  announcer (`data/snd/announcer/lines.txt`, FUN_100e3470), `Music_Handler` @`0x10107f60..0x10108090`
  (`Data/Music/Music_Config.txt`, slope/halfpipe playlists).
- **Effects**: snowflakes (`Global_Snowmesh`, `Snow_Flake_Model`), sun flares/dazzles (`Dazzle_*`,
  `Level_Data` `sun_flare_*`), particles (`data/snow_effect/particles/*_config.txt`: stream shadow, snow
  stream, impact/board emitters, dust mover), trails (`body/board/hand_trail_config.txt`),
  environment cube sky (`Environment_Cube`, `cube.txt`, `cube_matlist.txt`), volumetric shadows.
- **Terrain ("Ground_2")**: `Ground_Resource` / `Ground_Resource_Patch` family (constant, 1- and
  2-material, unpacked patches), `Material`/`Material_Physics`/`Material_Map` (`Land_Materials.txt`,
  `Material_Map.bin`), `Ground_2_Line_Renderer.cpp` (LOD by `_distance_1__..5__`, `los_x/z_step`,
  `max_polygons_per_line`), `Ground_2_View_Cone_Projection.cpp`, `height_delta.bin`, `Illegal_Map.tga`,
  shadow quadtree `shadow.qua.bin`. Formats belong in the levels doc.
- **Detail_Control** [C]: exported getters/setters @`0x100ce8b0..0x100d05f0`. `Load_Settings` reads
  `Data\Detail_Config.txt` (and the `Low/Medium/High/Very_High_Config.txt` presets), `Save_Settings`.
  `Initialise_Texture_Directories(Engine*)` @`0x100cf2d0` registers ordered texture sub-directories
  (`hires/`, `medres/`, `lores/`, `vlores/`, `16bit/`, `24bit/`, `compressed/`) by texture resolution and
  type through `Engine::Add_Texture_Directory`. `HMG_3DE::Resource_Handler::Get_Texture` then searches them.
  `System_Classes.txt` `Resource_Handler { directory_* }` names the same directories.

### 3.7 Frame and tick model

[C] from `Supreme.exe` @`0x4253b0` (race loop function; reached indirectly, no direct xref found) and
the menu loop around `0x4541f3`.

```mermaid
flowchart TD
  A[Time::Current now] --> B["ticks = floor((now - last) * 100)"]
  B --> C{ticks > 20?}
  C -- yes --> C2[simulate only 20; game time slows]
  C -- no --> D
  C2 --> D[for each tick i]
  D --> E["keyboard->Update(last + i*0.01)<br/>(time-compensated key events)"]
  E --> F[in-game Menu::Cycle if overlay menu active]
  F --> G["Game::Cycle(t) vtbl+0x10 @0x426570<br/>→ Supreme::Cycle @0x1013fe40"]
  G --> G1["ctx.tick += 1; ctx.dt = timescale*0.01<br/>root Sbo tree Update (players → physics)<br/>camera update FUN_10011c10<br/>debug/editor/cheat keys"]
  G1 --> D
  D -->|done| H["last += ticks*0.01"]
  H --> I["Supreme::Paint @0x10140500<br/>(Pre_Render_Textures, HUD, overlays)"]
  I --> J["Scene::Begin_Frame; Render each of 8 scenes in order;<br/>Menu::Paint overlay; Scene::End_Frame (present)"]
  J --> K[PeekMessage pump @0x455920 → Cetsup Win32_Driver::Translate]
  K --> A
```

- The scenes render in this order (each is a SurRender scene with its own projection plane):
  `1_background_scene` (sky cube), `2_game_scene`, `3_shadow_scene`, `4_player_scene`,
  `5_transparent_scene`, `6_snowflakes_scene`, `image_scene`, `overlay_scene` [C names and order of
  creation; drawing order follows the vector, I].
- Menus use the same 100 Hz tick pattern (`Menu::Cycle` per tick, `Menu::Paint` per frame).
- Loading is synchronous; the loader draws loading frames itself.

---

## 4. Data flow on a race start

`Supreme::Enter` @`0x1013ea70` builds the paths and stores them in the game context. It does no file
reading itself. Then FUN_100daa20 (`Level_Init.cpp`) loads [C for strings and order, I for exact offsets'
meaning]:

| Order | File | Read by | Context field |
|---:|---|---|---|
| 0 | `rd_config.txt`, `Saved_Data/Defaults.txt`, `Saved_Data/*.txt` (players, controls, language, available boards/levels), `Data/Sound_Config.txt`, `Data/General/AI_Plr_Config.txt`, `Data/Characters/*/Info.txt` | `Supreme.exe` at startup / menus | n/a |
| 1 | `Data/Level_Config.txt` (only for `-p` instant play: `default_env/type/level/daytime`) | FUN_1013d1c0 | n/a |
| 2 | `supreme/game/game/config.txt` (scene planes, display) | `Supreme::Reset` | n/a |
| 3 | `Data/Detail_Config.txt` | `Detail_Control` FUN_100d0810, then a `Resource_Handler` is created | n/a |
| 4 | `Data/General/System_Classes.txt` (`Resource_Handler`, `On_Screen_Display`) | block loader FUN_100db180 | `+0x11c` |
| 5 | `Data/Music/Music_Config.txt` (`Music {}` blocks) | block loader | `+0x10c` |
| 6 | `Data/Levels/<env>/<type>/<level>/<daytime>/Level_Data.txt` (`Map`, `Ground_Mesh_Resource` → `ground_resource_file` = the level's `Resource_Config.txt`, `Environment_Cube`, `Light_Class`, `Global_Snowing_Class`; fog, sun, flares, shadow map) | block loader | `+0xac` |
| 7 | `Data/General/Object_Classes.txt` (`<X>_Class` resources, `Fence_Mesh`, `Animated_Mesh_Texture`, `Ghost_Player`, ...) | block loader | `+0xdc` |
| 8 | `Data/General/<daytime>/Object_Classes.txt` (day/night/sunset/cloudy variants) | block loader | `+0xcc` |
| 9 | `Data/Levels/<env>/<type>/<level>/Object_Data.txt` (placed instances: trees, rocks, fences, cameras, checkpoints, start locations, flares ...) | block loader | `+0xec` |
| also | `.../AI_Paths/` (`+0x8c`), `.../Replays/` (`+0x9c`), `.../Times.txt` (`+0x12c`) | AI manager, replay/guide, records | |

Inside those blocks the Initialisers pull in more files [C strings, I exact call order]:
- Terrain: `Resource_Config.txt`, `Map.tga`, `Material_Map.bin*`, `Land_Materials.txt`, `<level>.bin`,
  `height_delta.bin`, `Illegal_Map.tga`, `shadow.qua.bin` (see the levels doc).
- Objects: `.hx` meshes + `tricnf`/`matlist` text + `.tga`/`.jpg` textures through
  `HMG_3DE::Trimesh_Config` keys `hx_file`, `hx_mesh_name_space_model`, `hx_mesh_name_lod*`,
  `minimum_visible_size_in_pixels` (see the meshes/materials doc).
- Players (`Player_Initialiser`, FUN_100ddfd0/FUN_100de400): `Data\Character_Config.txt`,
  `data/characters/player_types.txt`, `data/boards/board_types.txt`, `data/characters/morph_cnf.txt`,
  `data/characters/plrsndcnf.txt`, `plrgencnf.txt`, `plrbnecnf*.txt` → `.skl`/`.skn`, character
  `.hx`, `handicap_cnf.txt`, `ai_config.txt`, `ai_steering_tweak_config.txt`, `speech_cfg.txt`.
- Effects and HUD: `data/snow_effect/*`, `data/General/HUD_Config.txt`, `data/hud/meters/*`,
  `ingamecamera*.txt`, `observer_config.txt`, `judge.txt` (halfpipe/ramp), announcer lines.
- Sound: `data/snd/*.au` (Sun .au, 8-bit u-law, 22,050 Hz [C header]), `*.wav`, music `data/music/*.adp`
  (MIDAS ADPCM stream, header starts `17 42 00 04` [C bytes, format not decoded], on the CD).

```mermaid
sequenceDiagram
  participant Exe as Supreme.exe (Structure)
  participant S as Supreme (Supreme_Game)
  participant L as Level_Init FUN_100daa20
  participant B as Block loader FUN_100db180
  participant I as *_Initialiser
  Exe->>S: Enter(Input*, Start_Info{env,type,level,daytime,...})
  S->>S: build paths (System_Classes, Music_Config, Level_Data, Object_Classes x2, Object_Data, AI_Paths, Replays, Times)
  S->>L: load level
  L->>L: Detail_Config, Resource_Handler
  loop System_Classes, Music_Config, Level_Data, Object_Classes, Object_Classes(daytime), Object_Data
    L->>B: load(file)
    B->>I: per block: dispatch by name, parse key=value
    I->>I: load meshes/textures/sounds, create Sbo objects
    B->>Exe: draw loading frame, pump messages
  end
  S->>S: create Player_Handler, players, AI, cameras, music
  Exe->>S: Cycle(t) at 100 Hz, Paint() per frame
```

---

## 5. Effort map for a reimplementation

Code-size map of `Supreme_Game.dll`, made by sorting the functions that reference each source file's
assert string. These are address ranges; sizes are approximate.

| Range | Size | Subsystem (source dir) | Contents |
|---|---:|---|---|
| `0x100011f0–0x1000a640` | 38K | Obj_System | `baseobj`, `objcore`, `spaceobj`, `CSS_Octree.h` (spatial partition) |
| `0x1000a640–0x1001af90` | 68K | Basic_Objects | meshes, animated meshes, dynamic objects, geometric helpers, in-game camera |
| `0x1001af90–0x1007c730` | 399K | Objects | **mostly macro-generated `MD_*` decorations**, fences, dazzle, trails, snowmarks, HUD config |
| `0x1007c730–0x100aeec0` | 207K | Player | Player/Base/Human/Ghost/Net, controllers, morph states, **physics**, replay, factor, handler, tricks, bones |
| `0x100aeec0–0x100cc230` | 120K | Ground | terrain resource/patches, materials, LOD line renderer, view-cone projection, splines |
| `0x100cc230–0x100d5420` | 37K | Core | config_base, Detail_Control, profile, cheats, keyboard |
| `0x100d5420–0x100eb2a0` | 90K | Initialiser | block loader, level init, all object initialisers |
| `0x100eb2a0–0x10106a50` | 113K | Editor | in-game level editor (brushes, height/material/illegal maps, AI path editing, save level) |
| `0x10106a50–0x10113b90` | 54K | Sound | speakers, collision sound, music handler, wind, player sound/speech |
| `0x10113b90–0x1011ed40` | 45K | Player_Particles | snow stream, dust mover, cyclic particle container |
| `0x1011ed40–0x10125200` | 26K | Tools | image utils, quaternions |
| `0x10125200–0x1012da60` | 35K | AI_Player | AI manager/player/input/heuristic controller |
| `0x1012e3c0–0x1013e460` | 66K | Polygon_Model | polygon patches (env-mapped, morphing, single/two-sided, HUD meters), model scenes |
| `0x1013e460–0x10143000` | 19K | Core | `Supreme.cpp` (entry points) |

Opinionated estimate (relative effort, assuming the format docs exist and SDL/GL-class libraries are used):

| Work item | Size | Risk | Notes |
|---|---|---|---|
| VFS (install dir / ISO, case-insensitive), config parser, Initialiser registry | S | low | Well defined. Do it first; everything loads through it |
| Renderer: SurRender subset (8 layered scenes, meshes with multi-pass materials, env mapping, alpha, fog, 565/palettised textures, LOD by pixel size) | L | medium | Use `srDD_OpenGL`'s GL 1.1 call set as the minimum feature list. No need for SurRender's generality |
| `.hx` meshes, `.tga`/`.jpg`, materials (`tricnf`/`matlist`) | M | low | see the meshes/materials doc |
| Terrain (Ground_2: heightmap + material patches + LOD lines + shadow map) | M–L | medium | 120K of code; the visual identity of every level |
| Static/animated decorations (`MD_*`, fences, flares, banners) | S–M | low | 400K of code but repetitive; collapse into 2–3 data-driven classes |
| **Player physics** (board-on-terrain contact, carving, jumps, collisions with objects, falls) | L | **high** | The game's "feel"; 1,800-line step function plus helpers. Use shipped replays as ground truth (section 0.6) |
| Morph states and rider skeletal animation (`.skl` blend, `.skn` skin) | M | medium | see the animation doc |
| Tricks and judging (`Trick_Snooper`, `judge.txt`), halfpipe/ramp scoring | M | medium–high | rule tables are data; detection logic must be traced |
| Game modes and rules (`Player_Controller` subclasses, championship/exhibition/arcade flow, records, saves) | M | low–medium | mostly bookkeeping; `Structure` in the exe plus `Saved_Data` text files |
| AI (path following on shared physics, evasion, handicap rubber-banding; synthetic halfpipe scores) | S–M | medium | cheap once physics exists; recorded paths come from the user's data |
| Cameras (in-game follow camera, trackside replay cameras) | S | low–medium | config-driven; filter coefficients matter for feel |
| HUD and overlays | S | low | |
| Particles, snow, trails, flares, sky cube | M | low | many small systems |
| Audio: mixer, 3D sources, Sun .au, MIDAS ADPCM `.adp` music, announcer/speech | M | medium | `.adp` codec needs work (MIDAS ADPCM) |
| Menus (Main_Menu + UIT + SR_UIT + exe Structure: about 900K of code; page templates, `.hx` buttons, `.vue` animation, rider/board showers, localisation, HMS video) | L | medium | Big. Option: a simpler custom menu first, faithful menus later |
| HMS video decoder (menu FMV, ceremonies) | S | low–medium | 11K of code; optional (needs the CD file) |
| Replays and Guide rider (state playback) | S | low | needs the replay format (levels or a separate doc) |
| Intro AVI (Indeo 5) | skip | | not worth it; keep it optional |
| Network play, split-screen | skip (later) | | `Supreme_Server`, `Tenor`, `Net_Player`, `Multiplayer_*`; split-screen menu nodes exist but were probably never finished [I] |
| Level editor, menu editor, benchmark, profiler, debug/video-grab cheats | skip | | 113K editor alone |

**Suggested order** (refines the plan in #14): VFS + config/registry → static level viewer (terrain +
decorations + sky, fly camera) → replay/Guide playback on the level (no physics needed; proves
coordinates, rider pose pipeline, cameras) → physics, tuned against replays → tricks/judging → AI →
modes, HUD, audio → menus.

---

## 6. Corrections and open questions

- **Correct in project notes:** `snow.hms`/`gold/silver/pokaal.hms` are HMS **videos** (menu and ceremony
  FMV), not rider/podium animations. The menu's 3D animations are `.vue` files; rider animation is `.skl`/`.skn`.
- `srHXImporter.dll` is not loaded by anything; `HMG_3DE` reads `.hx` itself (`srGFInterface.cpp`).
- Open: the exact Initialiser dispatch key (block name → registry); the meaning of `Summary.lst` columns;
  the replay frame layout (about 109 bytes per tick); whether rendering interpolates between ticks (no
  sign of it); `Structure::Game` vtable slots other than 4; who calls the race loop @`0x4253b0` (an
  indirect call; Ghidra on `Supreme.exe` would settle it).

## 7. Tools

In `tools/` (Python 3, `pefile` + `capstone`; the game folder or module path is a CLI argument; read-only):

| Script | Purpose |
|---|---|
| `pe_survey.py <GAME_DIR> [--json out]` | per-module size, timestamp, version info, imports by DLL, export/RTTI counts |
| `rtti.py <module> [--tsv out] [--filter re]` | MSVC RTTI walker: vtable VA, slot count, class, base-class chain, slot addresses |
| `pestrings.py <module> [regex] [-n len]` | strings with VAs |
| `iat_xrefs.py <module> <regex>` | call sites of imported functions (by IAT slot) |
| `xrefs.py <module> <va> ...` | rel32 call/jmp and absolute references to a VA |
| `disasm.py <module> <va> <count>` | capstone disassembly with import/string annotation |

Demangling used MSVC `undname.exe`. The `Supreme_Game.dll` decompilation and xrefs came from the
owner's Ghidra project (read-only queries).
