# srDD_Vulkan: a Vulkan renderer driver for Supreme Snowboarding (issue #29)

`srDD_Vulkan.dll` is a new back-end for the game's renderer, SurRender 3D (`sr.dll`). It sits next to
the five drivers the game shipped with (`srDD_DirectX7.dll`, `srDD_OpenGL.dll`, …) and speaks the same
interface: six exports and one C++ object with 43 virtual methods, mapped in
[`docs/research/renderer-driver.md`](../docs/research/renderer-driver.md). No game file is changed.

**Status: phases 1–3 of 4.** Geometry, depth, blending, alpha test, textures (with mip chains and
the detail stage), vertex fog and specular are in. It has passed its own read-back tests but has not been
played in the game yet; play with DirectX7 until it has.

## What works

- Loading: the exports, API version 0x128, driver name `Vulkan`, one device ("Generic Vulkan").
  `srDDConfigureDriver` logs and ignores the DirectX option string HMG_3DE sends every driver.
- `createContext`: opens `vulkan-1.dll` (the loader every current GPU driver installs; nothing is linked
  at build time), creates the instance, a surface on the game's window, and a device on the best GPU
  that can present to it, with a depth format (D32, X8D24, D24S8 or D16).
- `getWindowList`: common resolutions, every mode the desktop lists and the current desktop mode, each at
  16 and 32 bpp (the game matches width, height *and* depth from `rd_config.txt`). Any of them works,
  because the display mode is never changed.
- `openWindow`: a FIFO (vsync) swapchain. Windowed uses the window as it is; fullscreen turns the
  game's window into a borderless window over its monitor, and `closeWindow` restores it.
- **Rendering goes to an off-screen RGBA8 + depth image the size of the game's buffer**, which
  `flipFrame` scales (linear) into the swapchain. So the buffer can differ from the window, and
  `bufferOp` reads colour and depth straight from it.
- **Geometry** (`setVertexArrayInfo`, `drawElements`, `drawArrays`): the client arrays are converted
  into one 40-byte vertex format in a per-frame ring buffer during the call (float or byte colours,
  stride-0 constants, specular with the fog factor, two UV sets; positions are always read, as DX7 does).
  u8/u16/u32 indices are rebased to the range actually used. All six primitive types.
- **Projection in the driver**: sr.dll's row-major GL matrix with z remapped to 0..w and y flipped by a
  negative-height viewport; front faces are clockwise as in GL and D3D.
- **State from the srShader word, as srDD_DirectX7 does it**: depth func and write, colour write, blend
  factors (off for one/zero), alpha test (discard alpha 0, or 255 with a 1 − src alpha source), fog
  (mode 2 = black), specular, stage 0 env modes (replace, modulate, add, and 3 = modulate) and the stage 1
  colour/alpha ops. Pipelines are cached by state; viewport, scissor and depth bias are dynamic.
- `setViewPort`, `setScissor` (both clip, top-left origin), `setCullMode`, `setPolygonMode` (points and
  lines when the GPU can), `setPolygonOffset` (D3D ZBIAS: bigger is nearer), `clearBuffers` (colour and
  depth, limited to the scissor, as DX7).
- **Textures**: `bindTexture` uploads every level the first time (handle at +0x68), because sr.dll may
  free its copy right after. `texSubImage` / `texImage` update a level, in order with the frame's draws.
  `deleteTexture` frees the image once the GPU is done with it. Samplers from `setTextureParameters`.
  Only RGBA8 is offered, so sr.dll converts every image (16-bit, 24-bit, L8, palettised: the sky) to RGBA8
  itself; the data's format is the list entry at `formatIndex`. `Texture.format` (+0x04) only describes
  the source image and is counted per format in the log summary. (The first phase-3 build read it as the
  data's format and refused nearly every texture in game: fixed.)
- extCommand 0xF01 (HMG_3DE forwarding `WM_ACTIVATEAPP`) and 0xF00 (fog range) are ignored, as in DX7.
- Minimised: frames are recorded but not shown, without blocking. A window destroyed under the driver
  is noticed and nothing waits on it.
- Calls are counted; `srDD_Vulkan.log` (next to the DLL) has the first three calls of each slot, a
  summary at `closeWindow`, a "still running" line every 60 s, and the totals at unload. Warnings that can
  repeat per call are logged five times each, then only counted in the summary, and the file is capped at
  32 MB.

## Trying it

Copy `srDD_Vulkan.dll` next to `Supreme.exe` (the player zip has it in `optional\`), then either

- start the game with `--renderer Vulkan` (one launch), or
- set `Renderer = Vulkan` in the `[Display]` section of `Supreme.ini`.

Supreme.asi then sets `api_name = "Vulkan"` and `card_id = 0` for that launch (`rd_config.txt` is not
changed) and keeps the other drivers from loading. Without Supreme.asi, put those two values in
`rd_config.txt` yourself.

With the Vulkan renderer Supreme.asi also makes the process DPI aware (unless it already is) and ends the
game when its window is closed; both are logged in `Supreme.log`.

What to look for on a first run:
- the menus and the race draw (no missing or black geometry), the right way up, nothing mirrored;
- textures, the sky and the snow detail texture; transparent things (trees, particles, the HUD) blend;
- fog in the distance where DX7 shows it;
- `Supreme.log`: a `DPI:` line; on a scaled desktop the picture should be sharp at the full resolution;
- Alt+Tab, minimise and restore; closing the window ends the game;
- `srDD_Vulkan.log`: the summary lines (draws, triangles, textures uploaded, pipelines) and any `ERROR`.

Known limits:
- Always vsync (FIFO); the game's request for swap interval 0 is logged and ignored. Gamma and
  anti-aliasing requests from `update` are ignored too.
- `bufferOp` writes and fills are no-ops (reads work); the game only uses the lock around level loads.
- No Vulkan validation layer run yet (no SDK on the development machine); tested on one NVIDIA GPU.

## Building and testing

```
cmake -S srdd-vulkan -B srdd-vulkan/build -G "Visual Studio 18 2026" -A Win32
cmake --build srdd-vulkan/build --config Release
ctest --test-dir srdd-vulkan/build -C Release --output-on-failure
```

Win32 only, C++20, static CRT, `/W4 /permissive-`. The Vulkan headers are fetched from Khronos'
Vulkan-Headers at a pinned release (no SDK needed). The shaders (`shaders/srdd.vert`, `srdd.frag`) are
GLSL, compiled at build time by glslang, which CMake fetches as source at a pinned release (16.7.0,
checked by hash) and builds; the SPIR-V is embedded in the DLL. The first configure and build take a
minute longer for that. The DLL imports only `KERNEL32` and `USER32`.

`tests/harness.cpp` (`srdd_vulkan_harness.exe`) loads the DLL the way `sr.dll` does and has two parts:

- `--interface`: the exports, the 43 vtable entries, direct slot calls to the query methods, NULL
  arguments and calls out of order. Needs no GPU.
- `--render`: a 640×480 window, `createContext`, `openWindow`, frames cleared to known colours and read
  back, then the read-back render tests in `tests/render_tests.cpp` (geometry and textures, below), a
  resize, minimise and restore, a second window destroyed in the middle of a frame, a reopen, HMG_3DE's
  teardown order, then cleanup. Exits 77 (ctest: "Skipped") when
  there is no Vulkan device or nothing to present to (CI runners). `--fullscreen` adds the borderless
  fullscreen path; it covers the screen for a moment, so ctest does not run it.

The render tests drive the driver the way sr.dll does and read pixels and depth back: a triangle through
`drawElements`, row-major and perspective projection (with the GL depth value), winding and both cull
modes, depth test and write, scissor (draws and clears), a viewport sub-rectangle, blending, alpha test,
colour write, byte colours with stride 0 and the in-game array mask, strips, fans, u8/u16 indices,
`drawArrays`, polygon offset, specular, fog; then a checkerboard texture uploaded at the bind, modulate,
the detail stage, a mip chain, `texSubImage` between and inside frames, every source format the game
sends (565, 1555, 4444, 24-bit, L8, palettised with `bindPalette`) as sr.dll passes them, a non-square chain
with 0-byte levels, the warning rate limit, and an unsupported format.

## Code

| File | What |
|---|---|
| `include/srdd.hpp` | the interface: structs with `static_assert`ed layouts, the 43-slot class, export types |
| `src/exports.cpp` | the six exports (`srDD_Vulkan.def` keeps the names undecorated) and `srDDVulkanGetLastError` for the harness |
| `src/vulkan_device.cpp` | the device: context, swapchain, off-screen target, frames and submits, present, read-back |
| `src/draw.cpp` | state slots, pipelines, push constants, draws and clears |
| `src/texture.cpp` | textures, samplers, descriptor sets, the palette no-ops |
| `src/vertex.cpp` | client arrays to the driver's vertex format, index range and rebasing |
| `src/shaders.cpp`, `shaders/` | the GLSL and the embedded SPIR-V |
| `src/vk.cpp` | loads `vulkan-1.dll` and the functions it uses |
| `src/log.cpp` | `srDD_Vulkan.log` |
| `tests/harness.cpp`, `tests/render_tests.cpp` | the harness |

## Next (phase 4)

`update` (swap interval, gamma), `bufferOp` writes, multisampling, a validation-layer run, and whatever
the first in-game runs show.
