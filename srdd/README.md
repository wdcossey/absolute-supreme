# srDD: our renderer drivers for Supreme Snowboarding (issues #29, #38)

The game's renderer, SurRender 3D (`sr.dll`), loads a driver DLL named `srDD_<name>.dll`. Five shipped
with the game (`srDD_DirectX7.dll`, `srDD_OpenGL.dll`, …). This folder builds our own: each speaks the same
interface (six exports and one C++ object with 43 virtual methods, mapped in
[`docs/research/renderer-driver.md`](../docs/research/renderer-driver.md)). No game file is changed.

- `srDD_Vulkan.dll`: Vulkan, phases 1–3 of the spec, tested in game: it renders the same scene as the
  DirectX7 path.
- `srDD_D3D9.dll` (#39): not written yet; the shared core is shaped for it (see "Back ends" below).

## Layout

| Path | What |
|---|---|
| `include/srdd.hpp` | the sr.dll interface: structs with `static_assert`ed layouts, the 43-slot class, export types |
| `core/` | `srdd_core`, a static library with everything that does not depend on the graphics API |
| `core/core_device.cpp` | `CoreDevice`: the 43 slots, argument checks, call counts, the window mode list, borderless fullscreen, bufferOp, texture bookkeeping, statistics |
| `core/backend.hpp` | the `Backend` interface a graphics API implements |
| `core/exports.cpp`, `core/srDD.def.in` | the six exports, `srDDGetLastStatus` for the harness, `DllMain`; the .def is generated per back end |
| `core/shader_state.cpp` | srShader decoding (DX7 semantics) |
| `core/vertex.cpp` | client arrays to the drivers' one 40-byte vertex, index range and rebasing |
| `core/texture_rules.cpp` | sr.dll's level sizes (0-byte tails), chain sizes, source format names |
| `core/log.cpp` | `srDD_<name>.log` next to the DLL |
| `vulkan/` | the Vulkan back end: `vulkan_backend.cpp` (context, swapchain, target, frames, present, read-back), `vulkan_draw.cpp` (pipelines, draws, clears), `vulkan_texture.cpp` (textures, samplers, descriptors), `vk.cpp` (loads `vulkan-1.dll`), `shaders/` (GLSL, embedded as SPIR-V) |
| `tests/` | the harness: loads any `srDD_<name>.dll` the way sr.dll does |

## What works

- Loading: the exports, API version 0x128, driver name `Vulkan`, one device ("Generic Vulkan").
  `srDDConfigureDriver` logs and ignores the DirectX option string HMG_3DE sends every driver.
- `createContext`: opens `vulkan-1.dll` (the loader every current GPU driver installs; nothing is linked
  at build time), creates the instance, a surface on the game's window, and a device on the best GPU
  that can present to it, with a depth format (D32, X8D24, D24S8 or D16).
- `getWindowList`: common resolutions, every mode the desktop lists and the current desktop mode, each at
  16 and 32 bpp (the game matches width, height *and* depth from `rd_config.txt`). Any of them works,
  because the display mode is never changed.
- `openWindow`: a swapchain presenting as `VSync` says (default on, FIFO). The game's window is made the
  active foreground window first (`Foreground`), as DX7 does: shown, `HWND_TOP` (never topmost, so
  Alt+Tab works), `SetForegroundWindow` with the input of the thread that has the foreground attached
  for the call (Windows refuses the foreground to a process started from a background program
  otherwise), and a minimise/restore as the last resort. The log says whether it worked; DirectInput
  and the hotkeys need it. Windowed uses the window as it is; fullscreen turns the
  game's window into a borderless window over its monitor, and `closeWindow` restores it.
- **Rendering goes to an off-screen RGBA8 + depth image the size of the game's buffer**, which
  `flipFrame` scales (linear) into the swapchain. So the buffer can differ from the window, and
  `bufferOp` reads colour and depth straight from it.
- **MSAA** (`AntiAliasing`, default 8x as on the dxwrapper path, clamped to what the GPU offers): the
  frame buffer is multisampled and resolved into the RGBA8 image every time the render pass ends, so the
  flip and `bufferOp` colour reads use the resolved picture. Depth reads under MSAA return sample 0 of
  each pixel (a full-screen pass copies it to an R32F image; a multisampled image cannot be copied to a
  buffer). The sample count is chosen at `openWindow`.
- **Anisotropic filtering** (`AnisotropicFiltering`, default 16x as on the dxwrapper path, clamped to the
  device): on every sampler whose minification filter the game set to linear; nearest-filtered textures
  and the game's mag/min/mip and wrap modes are left as they are. Samplers are cached by mode and level.
- **VSync** (`VSync`: `on` FIFO, the default; `mailbox`, no tearing and not capped; `off` IMMEDIATE, may
  tear; `game`, the game's swap interval). The game asks for swap interval 0 (uncapped) before it opens
  its window, which is why the setting decides. A missing mode falls back (IMMEDIATE to MAILBOX to
  FIFO); a change takes effect at the next flip by rebuilding the swapchain.
- **Overlay** (`Overlay`: `off`, the default; `fps`; `graph`, plus a frame-time graph of the last 120
  frames with lines at 16.7 and 33.3 ms; `stats`, plus draws, triangles and texture uploads in the last
  frame, pipelines (total and new), MSAA/AF/present mode and the buffer and window sizes). It is drawn
  into the swapchain image after the game frame is scaled into it, so it is sharp at the window's own
  resolution, in the top-left corner, with the 8x8 public-domain font8x8 (`core/font8x8.hpp`) scaled by
  a whole number (2x at 1080p, 4x at 2160p). The core lays it out (`core/overlay.cpp`); a back end only
  draws textured triangles.
- **Wireframe** (debug views, where the GPU has non-solid fill modes; the game's own point/line modes are
  left alone):
  - `edges`: the normal frame, and each filled triangle draw is drawn a second time as its edges
    (polygon mode line) in translucent black (60 %), without texture, fog or alpha test. The lines are
    depth-tested LEQUAL with a small bias towards the eye (2 units) and write no depth, so they sit on
    the visible surfaces and hidden edges stay hidden; draws that ignore depth keep ALWAYS. This one
    reads well in motion.
  - `wireframe` (`1`): the edges only, no fill.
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
- Calls are counted; `srDD_Vulkan.log` (next to the DLL, `srDD_<name>.log` for any back end) has the first three calls of each slot, a
  summary at `closeWindow`, a "still running" line every 60 s, and the totals at unload. Warnings that can
  repeat per call are logged five times each, then only counted in the summary, and the file is capped at
  32 MB.

## Trying it

Copy `srDD_Vulkan.dll` next to `Supreme.exe` (the player zip and installer put it there), then either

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
- Gamma and anti-aliasing requests from `update` are ignored (anti-aliasing is the driver's own
  `AntiAliasing` setting).
- `bufferOp` writes and fills are no-ops (reads work); the game only uses the lock around level loads.
- No Vulkan validation layer run yet (no SDK on the development machine); tested on one NVIDIA GPU.

## Settings

The driver reads the `[Renderer]` section of `Supreme.ini` next to `Supreme.exe` itself (with
GetPrivateProfileString, once per process, before the first device), then environment variables
`SRDD_<KEY>`, which win (`SRDD_OVERLAY=fps`). Keys are not case-sensitive; a bad value is logged in
`srDD_<name>.log` and ignored.

| Key | Values | Default |
|---|---|---|
| `AntiAliasing` | `0` (off), `2`, `4`, `8`; lowered to what the GPU offers | `8` |
| `AnisotropicFiltering` | `0` (off) .. `16`; clamped to the GPU | `16` |
| `VSync` | `on` (FIFO), `mailbox`, `off` (IMMEDIATE), `game` (the game's swap interval) | `on` |
| `Overlay` | `off`, `fps`, `graph`, `stats` | `off` |
| `Wireframe` | `off` (`0`), `edges`, `wireframe` (`1`) | `off` |
| `Hotkeys` | `1`: the hotkeys below work; `0`: off | `1` |
| `Foreground` | `1`: `openWindow` makes the game window the active foreground window, as DX7 does; `0`: leave it | `1` |
| `FpuPrecision` | `24`: `createContext` sets the game thread's x87 FPU to 24-bit precision, as Direct3D 7 does (the game's physics and world maths were tuned that way, #56); `keep`: leave it (53-bit) | `24` |

The defaults match the DirectX7 path's `dxwrapper.ini` (8x MSAA, 16x AF, vsync on).

### Hotkeys

Polled once a frame (GetAsyncKeyState) and acted on when pressed, only while the game's window is the
foreground window; each toggle is logged. They avoid the game's keys (arrows, Shift, Ctrl, Alt, Esc,
Enter, F1/F2 camera, E in debug mode) and F10 (Windows' menu key).

| Key | Action |
|---|---|
| F8 | VSync: on -> mailbox -> off -> on (the swapchain is rebuilt at that flip) |
| F9 | Overlay: off -> fps -> graph -> stats -> off |
| F11 | Wireframe: off -> edges -> wireframe -> off |
| F12 | Screenshot: the finished game frame (the resolved frame buffer at the game's resolution, without the overlay) as `screenshots\supreme_YYYYMMDD_HHMMSS.png` next to the exe |

On a Mac keyboard (CrossOver), the top row sends media keys by default: hold **fn** (fn+F9), or turn on
"Use F1, F2, etc. keys as standard function keys" in macOS Keyboard settings.

A change made with a hotkey lasts until the game exits (`Supreme.ini` is not written).

**`--set Renderer.Key=Value` works for one launch** (e.g. `--set Renderer.Overlay=stats`; `--fps` and `--overlay MODE` are shortcuts for the overlay). Supreme.asi
keeps `--set` overrides in memory and doesn't write `Supreme.ini`, so for each `renderer.*` override it
sets `SRDD_<KEY>` in the process environment at start-up, before `sr.dll` loads the driver. The driver
lets those win over the file.

## Building and testing

```
cmake -S srdd -B srdd/build -G "Visual Studio 18 2026" -A Win32
cmake --build srdd/build --config Release
ctest --test-dir srdd/build -C Release --output-on-failure
```

Win32 only, C++20, static CRT, `/W4 /permissive-`. The Vulkan headers are fetched from Khronos'
Vulkan-Headers at a pinned release (no SDK needed). The shaders (`vulkan/shaders/`) are GLSL, compiled at
build time by glslang, which CMake fetches as source at a pinned release (16.7.0, checked by hash) and
builds; the SPIR-V is embedded in the DLL. The first configure and build take a minute longer for that.
The DLL imports only `KERNEL32` and `USER32`. `-DSRDD_BACKEND_VULKAN=OFF` builds the core alone.

`tests/core_tests.cpp` (`srdd_core_tests.exe`, ctest `srdd_core`) checks the core alone: settings parsing
and loading (bad values, the ini and the environment), the overlay font and layout, and the PNG encoder
(CRC-32 and Adler-32 check values, a round trip through its stored deflate blocks).

`tests/harness.cpp` (`srdd_harness.exe`) loads a driver DLL the way `sr.dll` does. The driver name is
taken from the file name (`srDD_<name>.dll`), and ctest runs the same two tests for every back end
CMake builds (`srdd_<name>_interface`, `srdd_<name>_render`):

- `--foreground` (opt-in, not in ctest: it takes the focus for a moment): a helper process takes the
  foreground, then `openWindow` has to activate the game window; the focus goes back afterwards. All
  other runs set `Foreground = 0` so the harness never takes the focus.
- `--interface`: the exports, the 43 vtable entries, direct slot calls to the query methods, NULL
  arguments and calls out of order. Needs no GPU.
- `--render`: a 640×480 window, `createContext`, `openWindow`, frames cleared to known colours and read
  back, then the read-back render tests in `tests/render_tests.cpp` (geometry and textures, below), a
  resize, minimise and restore, a second window destroyed in the middle of a frame, a reopen, HMG_3DE's
  teardown order, then cleanup. Exits 77 (ctest: "Skipped") when the back end finds no device or
  nothing to present to (CI runners). `--fullscreen` adds the borderless fullscreen path; it covers the
  screen for a moment, so ctest does not run it.

The render tests drive the driver the way sr.dll does and read pixels and depth back: a triangle through
`drawElements`, row-major and perspective projection (with the GL depth value), winding and both cull
modes, depth test and write, scissor (draws and clears), a viewport sub-rectangle, blending, alpha test,
colour write, byte colours with stride 0 and the in-game array mask, strips, fans, u8/u16 indices,
`drawArrays`, polygon offset, specular, fog; then a checkerboard texture uploaded at the bind, modulate,
the detail stage, a mip chain, `texSubImage` between and inside frames, every source format the game
sends (565, 1555, 4444, 24-bit, L8, palettised with `bindPalette`) as sr.dll passes them, a non-square chain
with 0-byte levels, the warning rate limit, and an unsupported format.

## Back ends

A back end is a `Backend` subclass (`core/backend.hpp`) plus `kBackendInfo` (name, device name, driver
id) and `createBackend()`, built with `srdd_add_backend(<name> <sources>)` in `CMakeLists.txt`. The core
calls it with decoded state only; a back end never sees sr.dll's structs except `ViewPort`/`Scissor`.

| Backend call | Vulkan (`vulkan/`) | Direct3D 9 (#39, sketch) |
|---|---|---|
| `createContext(hwnd)` / `destroyContext` / `caps` | instance, surface, device on the best GPU that can present, depth format | `Direct3DCreate9` (or `9Ex`), `GetDeviceCaps`; the device itself needs a size, so it is created in `openWindow` |
| `openWindow(params)` / `closeWindow` | off-screen RGBA8 + depth at the game's size, swapchain on the window | windowed device (the core already made fullscreen a borderless popup), back buffer at the window size, an `A8R8G8B8` render target + D24 depth surface at the game's size |
| `beginFrame` / `present(dst, src, n)` | record into a frame slot; blit target → swapchain, submit, present | `BeginScene`; `StretchRect` target → back buffer (linear), `EndScene`, `Present` |
| `clear(rect, rgba, depth)` | `vkCmdClearAttachments` on the rectangle | `Clear(1, &rect, TARGET \| ZBUFFER, …)` |
| `beginDraw(state, nv, ni)` / `endDraw` | pipeline by key, dynamic viewport/scissor/bias, push constants, ring buffer | render states from `ShaderState` (`D3DRS_ZFUNC` = depthFunc + 1, blend, alpha test via `ALPHAREF`, cull, `FILLMODE`, `DEPTHBIAS`), `SetTextureStageState` for stage 0/1 ops, a dynamic VB/IB with `D3DLOCK_DISCARD`/`NOOVERWRITE`, then `DrawIndexedPrimitive`. A small vertex shader applies the row-major projection to the XYZW position (as in `srdd.vert`); viewport and scissor via `SetViewport` / `SetScissorRect` |
| `readBack` | copy target and depth to a host buffer | `GetRenderTargetData` into a system-memory surface; depth needs a lockable format (`D3DFMT_D16_LOCKABLE` / `D32F_LOCKABLE`) or an INTZ texture |
| `createTexture` / `updateTexture` / `destroyTexture` | image with all levels, staged copies; deferred delete by submit serial | `CreateTexture(A8B8G8R8 or A8R8G8B8 with a swizzle)`, `LockRect` per level; `Release` at once |
| `pipelineCount` / `textureCount` | caches | state-block count (or 0) / live textures |

## Next

`update` (swap interval, gamma), `bufferOp` writes, multisampling, a validation-layer run (#41).
