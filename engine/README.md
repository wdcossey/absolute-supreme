# Supreme engine

A clean-room, cross-platform reimplementation of Supreme Snowboarding (issue #14), written from our
own research in [`docs/research`](../docs/research). It reads the player's own game folder; nothing
from the game is included, and none of the game's code is used.

C++20, SDL3 and OpenGL 3.3. Builds on Windows, Linux and macOS.

## Status

| Milestone | State |
|---|---|
| 1. Config parser + case-insensitive file layer | done: reads 1,106 of 1,107 shipped configs (the other has a stray `}`), decodes every texture |
| 2. Track viewer | working: B-spline terrain with blended ground materials and baked shadows, placed objects with their meshes and textures, environment-cube sky, AI paths, fences, markers; every environment loads |
| 3. Rider animation | in progress: skeleton, sequences, pose blending and all 11 morph states decoded and tested (`src/anim`), leg IK (feet adapting to terrain, board edge and powder); the viewer shows any rider skinned on its board at the start, riding or playing a trick |
| 4. Replay playback | working: every shipped `Replay_N.dat` / `Guide.dat` (61 files) loads; the viewer plays them on the course with the recorded pose, leg IK and interpolation like the game's Ghost_Player, chase camera ([format](docs/formats-replay.md)) |
| 5. Player physics | phase 1: the game's rigid body and per-tick forces (gravity, air drag, snow friction, edge grip, speed compensation) decoded and implemented (`src/physics`, [notes](docs/physics.md)); flights match the replays to 1.5 mm at landing (median over 1,476 track flights); ground contact is a stand-in, no steering, jumps or tricks yet |
| 6. Tricks, AI, sound, menus | later |

## Build

```
cmake -S engine -B engine/build
cmake --build engine/build --config Release
```

CMake 3.25+. SDL3 (zlib licence) and stb_image (public domain / MIT) are fetched and pinned at
configure time and linked statically; on Windows the CRT is static too, so nothing needs installing.
Options: `-DSUPREME_ENGINE_VIEWER=OFF` builds only the libraries and tests (no SDL3).

## Run

```
supreme_viewer --game <GAME_DIR> [--level village/tracks/easy/day] [--detail 2]
               [--screenshot out.png] [--size 1600x900] [--eye x,y,z --look x,y,z]
               [--rider NAME] [--trick 1..16] [--anim-time SECONDS] [--no-ik]
               [--replay 0..4|guide] [--replay-time SECONDS]
```

`<GAME_DIR>` is a full install of the game (1.035). `SUPREME_GAME_DIR` works instead of `--game`.
`--level` picks the first level whose `env/type/difficulty/weather` name contains the text;
`--eye`/`--look` are game coordinates; `--screenshot` renders one frame to a PNG and exits.
A rider stands at the start point: `--rider` picks one by player name or folder (`Karl`), `--trick`
starts a trick at once and `--anim-time` advances the animation before the first frame (for
screenshots mid-trick); `--no-ik` starts with the leg IK off.
`--replay` plays the course's `Replay_N.dat` or `Guide.dat` on the rider the game uses for it (Vincent
or Guide; `--rider` overrides) with a chase camera; `--replay-time` jumps into it (for screenshots), e.g.
`--level alpine/tracks/easy --replay 0 --replay-time 30 --screenshot out.png`.

Keys: right mouse drag = look, WASD = move, Q/E = down/up, Shift/Ctrl = faster/slower,
PageUp/PageDown = previous/next level, Home = back to the start, F fog, H baked shadows, K sky,
M object meshes, O object markers, P AI paths, G fences, X wireframe, +/- exposure,
R next rider, T next trick, V rider on/off, I leg IK on/off, Esc = quit.
Replays: L next replay (Replay_0..4, Guide, off), Space pause, [ / ] slower / faster (while paused: one
tick back / forward), Backspace restart, C chase camera on/off (moving the camera turns it off).

## Tests

```
engine/build/Release/supreme_tests            # unit tests, no game data needed
SUPREME_GAME_DIR=<GAME_DIR> engine/build/Release/supreme_tests   # plus the [data] tests
engine/build/Release/supreme_tests config     # only tests whose name contains "config"
```

The `[data]` tests run every loader over every shipped file of its type and must stay green.

## Layout

| Folder | What |
|---|---|
| `src/core` | `GameFs` (case-insensitive paths), the config language, image decoding, a bounds-checked byte reader |
| `src/level` | level discovery and loading: terrain B-spline, shadow and material maps, ground materials, placed objects, lighting, AI paths |
| `src/model` | `.hx` meshes, `.skn` skins, trimesh configs, material lists, object classes, texture search order |
| `src/anim` | rider skeletons (`.skl`), sequence sampling and blending, the morph state machine, trick table, leg IK, whole riders (mesh + skin + board, `character.hpp`) |
| `src/physics` | the rider's rigid body and physics tick: forces, tuning from plrgencnf / plrcnf / boardcnf / materials, a ground on the level terrain ([notes](docs/physics.md)) |
| `src/replay` | replay / Guide files (`Replay_N.dat`, `Guide.dat`): loader, sampling between ticks, the drawn pose ([format](docs/formats-replay.md)) |
| `src/render` | OpenGL loader, shader programs, math, the game-to-GL coordinate change |
| `src/viewer` | the SDL3 track viewer (terrain, objects, sky, overlays) |
| `tests` | a dependency-free test runner and the tests |

## Rules

- **Clean room.** Work from the binaries, the data and `docs/research` only. No third-party write-ups
  of the game (in particular not SS-Dat-Info), no decompiled code pasted in.
- **No game data in the repo**, not even small files; tests read `SUPREME_GAME_DIR`.
- Keep it warning-free (`/W4 /permissive-`, `-Wall -Wextra -Wpedantic`; CI treats warnings as errors).
- Coordinates: the game's world is Y-down (x across the slope, z downhill). Loaders keep game
  coordinates; only the renderer converts (to GL: `(x, -y, -z)`).
