# Engine and data-format research (#14)

Groundwork for a clean-room, cross-platform reimplementation of Supreme Snowboarding that loads the
player's own game data. Everything here comes from static analysis of the shipped 1.035 binaries and
data: no game code or data files are reproduced (`img/` has a few screenshots and renders), and no third-party write-ups of the game were used.
Claims are marked **confirmed** (seen in code and checked against the data) or **inferred**.

| Document | Covers |
|---|---|
| [architecture.md](architecture.md) | Modules and dependencies, the Windows/DirectX surface, class hierarchy, frame/tick model, race-start load order, effort map |
| [formats-models.md](formats-models.md) | `.hx` meshes (SurRender database), `.skn` skins, material/trimesh configs, texture lookup, TGA/JPEG, fonts |
| [formats-animation.md](formats-animation.md) | `.skl` rider animation, skinning, the Morph_State animation state machine, trick → animation table, `.hms` video, `.vue` |
| [formats-levels.md](formats-levels.md) | Level config chain, terrain (height maps, B-spline surface, material maps), shadow maps, objects, AI paths, minimap |
| [renderer-driver.md](renderer-driver.md) | The sr.dll ↔ `srDD_*.dll` driver interface: exports, the 43-slot vtable, structs, the srShader word, how vertex arrays reach the driver, call order, what a new (Vulkan) driver needs |
| [framebuffer-lock.md](framebuffer-lock.md) | The per-frame frame-buffer lock in races (#42): the sun/light flare occlusion test, its cost on DX7 / dxwrapper / Wine / Vulkan, fixes |

## Parser results

Every parser was run over every shipped file of its type (stock 1.035 install, plus the CD-only
`.hms` files). Re-run them yourself with the game folder as the first argument.

| Format | Files | Parsed | Tool |
|---|---|---|---|
| `.hx` meshes | 350 | 350 | `tools/hx.py` |
| `.skn` skins | 19 | 19 | `tools/skn.py`, `tools/skl.py` |
| `.skl` animations | 182 | 182 | `tools/skl.py` |
| `.hms` videos | 5 | 5 | `tools/hms.py` |
| `.vue` scenes | 19 | 19 | `tools/vue.py` |
| TGA / JPEG | 3,270 / 446 | all | `tools/tex.py` |
| Config `.txt` | 1,107 | 1,106 (one stray `}` in an announcer file) | `tools/cfg.py`, `tools/hmcfg.py` |
| Level variants | 68 | 68 | `tools/survey_levels.py`, `tools/sslevel.py` |

Python 3. Most tools use only the standard library; `numpy` and `matplotlib` are needed for the
level tools and the plots, and `pefile` + `capstone` for the binary-analysis scripts
(`pe_survey.py`, `rtti.py`, `iat_xrefs.py`, `xrefs.py`, `disasm.py`, `pestrings.py`).

## Headline findings

- **Small platform surface.** The game never calls Direct3D itself: it draws through SurRender 3D
  1.42 (`sr.dll`) wrapped by Housemarque's `HMG_3DE`. Beyond that: DirectInput 5, a software sound
  mixer (MIDAS), QueryPerformanceCounter, and Winsock only for network play.
- **Fixed 100 Hz simulation** (at most 20 ticks per frame), rendered once per frame. The game loop
  has no general interpolation between ticks, but the rider's animation pose is interpolated
  between the last two ticks.
- **One config language.** Every `.txt` is `Name { key = value; };` blocks dispatched to ~300
  `*_Initialiser` classes. The parser and that registry are the first things to build.
- **Every format a track viewer needs is decoded** (terrain, ground materials, shadows, objects,
  meshes, textures, sky). Riders are `.skl` + `.skn` with a fully mapped blend state machine.
- **AI rides the same physics as the player**, steered along recorded paths. Physics feel
  (`Player::Update` and the player update at Supreme_Game.dll 0x10098360) is the main risk.
- **About a quarter of the code can be skipped**: network play, the level/menu editors, unused
  render back-ends, and ~490 macro-generated decoration classes that collapse into a few data-driven ones.

## Suggested milestones

1. Config parser + virtual file system (case-insensitive paths).
2. Track viewer: terrain, ground materials, shadow maps, sky, objects (markers first, then `.hx`).
3. Rider on the slope: `.skl`/`.skn` playback through the state machine.
4. Replay / Guide playback (recorded per-tick states, no physics needed; frame layout still open).
5. Physics, tuned against the shipped replays; then tricks, AI, sound, and menus last.

## Open questions

Collected from the four documents: the replay frame layout (109 bytes per tick), AI path record
kinds 2 and 3, how input selects a trick and how physics picks the animation state (both in the
player update), texture-animation timing, `level_inclusion_mask` / `melt_height`, the ground
renderer's LOD triangulation, and what calls the race loop in `Supreme.exe`.

Stock-data defects found along the way: #23 (Village Easy shadow maps); details of the others are in
the documents.

![Village Easy at night, decoded from the data](img/village_easy_night.jpg)
