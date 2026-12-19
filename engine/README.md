# Supreme engine

A clean-room, cross-platform reimplementation of Supreme Snowboarding (issue #14), written from our
own research in [`docs/research`](../docs/research). It reads the player's own game folder; nothing
from the game is included, and none of the game's code is used.

C++20, SDL3 and OpenGL 3.3. Builds on Windows, Linux and macOS.

## Status

| Milestone | State |
|---|---|
| 1. Config parser + case-insensitive file layer | done: reads 1,106 of 1,107 shipped configs (the other has a stray `}`), decodes every texture |
| 2. Track viewer | in progress |
| 3. Rider animation | planned |
| 4. Replay playback | planned |
| 5. Physics, tricks, AI, sound, menus | later |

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
supreme_viewer --game <GAME_DIR>
```

`<GAME_DIR>` is a full install of the game (1.035). `SUPREME_GAME_DIR` works instead of `--game`.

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
| `src/viewer` | the SDL3 viewer |
| `tests` | a dependency-free test runner and the tests |

## Rules

- **Clean room.** Work from the binaries, the data and `docs/research` only. No third-party write-ups
  of the game (in particular not SS-Dat-Info), no decompiled code pasted in.
- **No game data in the repo**, not even small files; tests read `SUPREME_GAME_DIR`.
- Keep it warning-free (`/W4 /permissive-`, `-Wall -Wextra -Wpedantic`; CI treats warnings as errors).
- Coordinates: the game's world is Y-down (x across the slope, z downhill). Loaders keep game
  coordinates; only the renderer converts (to GL: `(x, -y, -z)`).
