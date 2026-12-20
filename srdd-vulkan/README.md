# srDD_Vulkan: a Vulkan renderer driver for Supreme Snowboarding (issue #29)

`srDD_Vulkan.dll` is a new back-end for the game's renderer, SurRender 3D (`sr.dll`). It sits next to
the five drivers the game shipped with (`srDD_DirectX7.dll`, `srDD_OpenGL.dll`, …) and speaks the same
interface: six exports and one C++ object with 43 virtual methods, mapped in
[`docs/research/renderer-driver.md`](../docs/research/renderer-driver.md). No game file is changed.

**Status: phase 1 of 4.** The game runs on it, but you see only the clear colour: no 3D, no menus, no
textures yet. It is here to prove the plumbing; play with DirectX7.

## What works (phase 1)

- Loading: the exports, API version 0x128, driver name `Vulkan`, one device ("Generic Vulkan").
  `srDDConfigureDriver` logs and ignores the DirectX option string HMG_3DE sends every driver.
- `createContext`: opens `vulkan-1.dll` (the loader every current GPU driver installs; nothing is linked
  at build time), creates the instance, a surface on the game's window, and a device on the best GPU
  that can present to it.
- `getWindowList`: common resolutions, every mode the desktop lists and the current desktop mode, each at
  16 and 32 bpp (the game matches width, height *and* depth from `rd_config.txt`). Any of them works,
  because the display mode is never changed.
- `openWindow`: a FIFO (vsync) swapchain. Windowed uses the window as it is; fullscreen turns the
  game's window into a borderless window over its monitor, and `closeWindow` restores it.
- `setClearValues` / `clearBuffers` (colour), `beginFrame` / `endFrame` / `flushFrame` / `flipFrame`:
  acquire, clear, present. Resizes and minimising are handled.
- `bufferOp` reads of the colour buffer (copied back from the GPU); the test harness uses them.
- Every other slot is a safe no-op. All calls are counted; `srDD_Vulkan.log` (next to the DLL) has the
  first three calls of each slot, then the totals when the device is deleted or the game exits.

## Trying it

Copy `srDD_Vulkan.dll` next to `Supreme.exe` (the player zip has it in `optional\`), then either

- start the game with `--renderer Vulkan` (one launch), or
- set `Renderer = Vulkan` in the `[Display]` section of `Supreme.ini`.

Supreme.asi then sets `api_name = "Vulkan"` and `card_id = 0` for that launch (`rd_config.txt` is not
changed) and keeps the other drivers from loading. Without Supreme.asi, put those two values in
`rd_config.txt` yourself.

What to expect: the game starts, the screen shows a flat colour (whatever the game clears to, often
black), the music and input work as usual. Look at `srDD_Vulkan.log` and `Supreme.log` afterwards.

Known limits of phase 1:
- Nothing is drawn but clears; colour clears fill the whole window (no scissor yet); there is no depth
  buffer.
- Always vsync (FIFO); the game's request for swap interval 0 is logged and ignored.
- The game is not DPI aware: on a scaled desktop the swapchain has the scaled size and Windows stretches
  it (e.g. 3072×1728 on a 4K monitor at 125 %).

## Building and testing

```
cmake -S srdd-vulkan -B srdd-vulkan/build -G "Visual Studio 18 2026" -A Win32
cmake --build srdd-vulkan/build --config Release
ctest --test-dir srdd-vulkan/build -C Release --output-on-failure
```

Win32 only, C++20, static CRT, `/W4 /permissive-`. The Vulkan headers are fetched from Khronos'
Vulkan-Headers at a pinned release (no SDK needed). The DLL imports only `KERNEL32` and `USER32`.

`tests/harness.cpp` (`srdd_vulkan_harness.exe`) loads the DLL the way `sr.dll` does and has two parts:

- `--interface`: the exports, the 43 vtable entries, direct slot calls to the query methods, NULL
  arguments and calls out of order. Needs no GPU.
- `--render`: a 640×480 window, `createContext`, `openWindow`, frames cleared to known colours and read
  back, a resize, a reopen, HMG_3DE's teardown order, then cleanup. Exits 77 (ctest: "Skipped") when
  there is no Vulkan device or nothing to present to (CI runners). `--fullscreen` adds the borderless
  fullscreen path; it covers the screen for a moment, so ctest does not run it.

## Code

| File | What |
|---|---|
| `include/srdd.hpp` | the interface: structs with `static_assert`ed layouts, the 43-slot class, export types |
| `src/exports.cpp` | the six exports (`srDD_Vulkan.def` keeps the names undecorated) and `srDDVulkanGetLastError` for the harness |
| `src/vulkan_device.cpp` | the device: context, swapchain, frames, read-back, the no-op slots |
| `src/vk.cpp` | loads `vulkan-1.dll` and the functions it uses |
| `src/log.cpp` | `srDD_Vulkan.log` |

## Next phases (spec 7.2)

2. **Untextured geometry**: copy the vertex arrays into a per-frame buffer (expanding byte colours and
   stride-0 constants), one pipeline doing `P · position` with the GL-style projection, depth buffer,
   viewport, scissor, cull mode. Render into an off-screen image at the game's buffer size and scale it to
   the swapchain.
3. **Textures**: upload in `bindTexture`, `texSubImage`, `deleteTexture`, samplers from
   `setTextureParameters`, texture environment modes, blending, alpha test.
4. **Everything else**: fog, specular, the second texture stage (detail textures), polygon mode and
   offset, `update` (vsync, gamma), `bufferOp` writes, statistics.
