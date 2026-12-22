# The per-frame frame-buffer lock in races (#42)

In a race the game calls the renderer driver's `bufferOp` twice per frame (op 0 "begin", op 1 "end" on
buffer 0) with `getBufferPixelFormat` in between: 63,318 calls in 31,707 frames in one `srDD_Vulkan.log`,
33,388 `bufferOp` and 16,694 `getBufferPixelFormat` in 16,742 frames in another (`--play village/easy`).
This document says who does it, why, what it costs on each renderer path, and how to make it cheap
without touching the game's files.

Static analysis of the shipped 1.035 binaries (Ghidra, capstone via `tools/disasm.py`, `tools/rtti.py`),
the stock level data in `<GAME_DIR>\Data\Levels`, and the dxwrapper source. Nothing was run.
Legend as in [renderer-driver.md](renderer-driver.md): **[C]** confirmed in code, **[I]** inferred.
Addresses are VAs at each module's default base (`0x10000000`).

---

## 0. Summary

1. **It is the occlusion test for the sun flare and the light glows** ("dazzles"). Each race frame
   `Dazzle_Model` (Supreme_Game.dll, vtable 0x10165ee4) draws a 2×2-pixel white probe quad at every
   light source in range and at 9 points around the sun, locks the frame buffer, reads **one pixel per
   probe that landed on screen**, and treats the probe as visible if that pixel is still bright
   (byte 1, green, ≥ 237). The visible fraction of the 9 sun samples, averaged over a few frames, scales
   the lens flare and the white-out [C].
2. **The lock happens every frame, the reads usually don't.** The function locks whenever the level has
   a sun flare (`sun_flare_count` > 0: all day and sunset levels) or any light source is registered,
   even when no probe is on screen. Both logged runs show **zero** reads (`bufferOp` = exactly 2 ×
   `getBufferPixelFormat`): 16,694 locks for nothing [C].
3. **Menus never lock.** Main_Menu.dll has no reference to `lockBuffer`; the only other caller is
   HMG_3DE's screenshot/video-grab buffer, gated behind flags [C].
4. **DX7:** op 0 is `IDirectDrawSurface7::Lock` of the **whole back buffer**, read-write
   (`DDLOCK_WAIT | DDLOCK_NOSYSLOCK`, no `DDLOCK_READONLY`); op 1 is `Unlock` (srDD_DirectX7.dll
   0x1000e2e0) [C]. Under dxwrapper Dd7to9 that is a full D3D9 render-target lock: the GPU must finish
   the frame so far, the whole surface comes down to system memory, and because the lock is not
   read-only the surface is marked written and goes back up before the next draw [C for dxwrapper, I for
   the driver-side copies]. Under Wine that is a wined3d map of a render target: the game thread waits
   for the `wined3d_cs` thread, a `glReadPixels` of the whole frame, then a re-upload. That matches
   #27 exactly: races 8-10 FPS, menus ~50, both threads mostly waiting [I, strong].
5. **Our Vulkan driver:** ops 0/1 are free; a read (op 2) copies the full colour **and** depth image and
   waits for the GPU (66 MB at 4K), once per lock session [C].
6. **Recommended fix:** a `Supreme.asi` hook of Supreme_Game.dll's two sr.dll imports (`lockBuffer` /
   `unlockBuffer`) that hands back a proxy and takes the real lock only when the game first reads a
   pixel. Same picture, no lock in frames without an on-screen probe (all frames in both logs). Then
   make the reads cheap: read-only, on demand, in srDD_DirectX7 (vtable patch) and span-sized in
   srDD_Vulkan. Section 5.

---

## 1. Who calls it

### 1.1 sr.dll: lock = op 0 + a surface, unlock = op 1

| Function | Address | What it does |
|---|---|---|
| `srGERD::lockBuffer` | 0x1002a540 | returns NULL if already locked (`this+0x1b00`); `flush` (→ driver `flushFrame`), `_lockBuffer`, `getPixelFormat` (→ driver `getBufferPixelFormat`), then wraps the buffer in a new `srColorSurfaceIFace` (ctor 0x10029d20, vtable 0x1007f3d0, clip rectangle = viewport) [C] |
| `srGERD::_lockBuffer` | 0x1002a3e0 | on the first nesting level: `flushImmediateRenderers`, driver `flushFrame` (slot 12), driver `bufferOp` with `{buffer 0, op 0}` [C] |
| `srGERD::unlockBuffer` | 0x1002a680 | releases the surface, `_unlockBuffer` (0x1002a440) → `bufferOp {0, op 1}` [C] |
| surface `getPixel` (slot +0x28) | 0x100631e0 | `srColorSurfaceIFace::getPixel` → slot +0xac (0x1002a0e0) → `bufferOp {buffer 0, op 2, data, x, y, count 1}`; clipped to the viewport rectangle [C] |

So each lock costs the driver two extra `flushFrame` calls, op 0, `getBufferPixelFormat` and op 1, plus
one op 2 per pixel read. sr.dll's only internal caller of `lockBuffer` is `srGERD::accumulate`
(0x10029320, accumulation buffer), which nothing in the game imports [C].

### 1.2 Importers

| Module | Import used by | When |
|---|---|---|
| `Supreme_Game.dll` (IAT 0x10163900 `lockBuffer`, 0x101638fc `unlockBuffer`) | `FUN_1003c0f0` only (one call each, at 0x1003c196 and 0x1003c287) | every race frame (section 3) [C] |
| `HMG_3DE.dll` | `Engine::Buffer::Buffer` (0x10013dd0) ← `Engine::Lock_Buffer` (0x1000b580): copies the whole buffer into a 24-bit `srColorSurface` | from Supreme_Game `Supreme::Paint` (0x10140500) only when a flag is set: screenshot `images/pic_%05d.tga` (0x101424b0, flag 0x101d5fce, one-shot) and a 768×287 video grab (0x101422a0, flag 0x101d5fcd) [C] |
| `Main_Menu.dll`, `Supreme.exe` | none (no `lockBuffer` / `Lock_Buffer` string in the binary) | never [C] |

### 1.3 The caller chain in Supreme_Game.dll

| Address | What |
|---|---|
| 0x100dda30 | Level_Data apply (vtable slot at 0x1016b52c): sets scene colours, then `FUN_1003dbd0(level+0x9c, level+0xfc)` **unconditionally** [C] |
| 0x1003dbd0 | stores the dazzle config (`DAT_101d327c`) and sun-flare config (`DAT_101d3280`), creates the model instance `"Dazzle_Mesh"` with a `Dazzle_Model` (ctor 0x1003dd30) and parents it to the race scene [C] |
| 0x1003c4a0 | `Dazzle_Model` render, vtable slot 12 (0x10165f14); Ghidra has no function here (disassemble with capstone) [C] |
| 0x1003bca0 | projects the probe points, writes a 2×2-pixel quad per in-frustum point, sets its flag, draws all quads [C] |
| 0x1003c0f0 | **the lock**: reads one pixel per flagged probe, keeps the flag if bright [C] |
| 0x1003d530 | draws the sun flare elements [I] |
| 0x100d72b0 | virtual `set active` shared by 32 dynamic-object vtables (`MD_Light_Flare` among them): registers or removes the object's light points with `Dazzle_Model` (0x1003db30 / 0x1003db80), at most `num_of_dazzles` [C] |

---

## 2. What it does with the buffer

`Dazzle_Model` render (0x1003c4a0), per frame [C unless marked]:

1. **Light points.** For each registered light point (list `this+0x74`, count `this+0x78`): eye-space
   distance, fade between near/far distances from the object, and if the result is non-zero, append the
   point to the probe array `this+0x24` (count `ebx`).
2. **Sun points.** If `sun_flare_count` (`DAT_101d3280+0xfc`; the ctor asserts `(sfc->sun_flare_count)<= 7`)
   is non-zero: the sun position = camera + normalised `sun_flare_direction` (+0x100) × 0.9 × a range
   [I: the 0.9 is 0x10165e64, the range from 0x100ceaf0], then 8 more points offset by
   `sun_flare_sample_area` × 0.5 (+0x10c) along the camera axes, the diagonals scaled by 0.7: a 3×3
   grid, **9 points**, appended after the light points. Otherwise 0 sun points.
3. **Probes** (0x1003bca0, count = lights + sun points): project with the current projection; a point
   outside the frustum gets flag 0. Inside: a quad of 2×2 pixels from the point toward +x and down
   (edge `4 / viewport` in NDC, from 0x10163cdc = 2.0), z pulled toward the camera by `dazzle_z_bias` (dazzle config +0x5c; 0.3 in every
   level), flag 1. All quads are drawn with `drawElements(5, quads × 6, u32, …)`, white diffuse
   (`this+0x44`, all 1.0), no texture, and the shader word `this+0x90` = **0x2413**: depth test
   less-equal, no depth write, colour write, no blending (3.10 of renderer-driver.md) [C for the value,
   I that `srGERD+0x1ff8` is the shader slot it lands in]. So a probe survives only where nothing in front
   of it was drawn.
4. **The test** (0x1003c0f0, `this`, probe vertices `this+0x2c` stride 0x40, flags `this+0x4c`, count):
   - `if (count == 0) return 0;` **before** locking. Otherwise `getViewPort`, `lockBuffer`.
   - For every probe with flag 1: pixel = (x·0.5·w + w/2 + vx + 1.0, y·(−0.5)·h + h/2 + vy + 1.0) truncated
     (constants 0x10163a68, 0x10165e60, 0x10163a2c; the +1 lands in the middle of the 2×2 probe), flag := 0, and if the pixel is inside the viewport:
     `getPixel(px, py)` (surface slot +0x28); flag := 1 if **byte 1 of the pixel ≥ 237** (`CMP AH` at
     0x1003c260; 237 = `(int)237.15` built at 0x1003c128). Byte 1 is green in both X8R8G8B8 (DX7) and
     RGBA8 (GL, Vulkan); a 16-bit buffer would test a mix of red and green bits [I].
   - `unlockBuffer`. The return value is ignored by the caller (0x1003ce26).
   - **If `lockBuffer` returns NULL the loop is skipped and the flags stay as the projection left them**:
     every in-frustum probe counts as visible. That is a stock code path (flares without occlusion).
5. **Use** (0x1003ce24 on): visible light points are compacted and drawn as glow sprites (`this+0x80` /
   `+0x84` textures; `dazzle_texture_name` is `testdata/flake.tga` or `testdata/halo.tga`); the sun flags
   are summed, pushed into a history of `sun_flare_filter` frames (+0x118; array allocated in the ctor),
   averaged and divided by 9. If non-zero, the `sun_flare_count` flare elements are laid out along the
   line through the screen centre and drawn (0x1003d530) with the white-out (+0x110, +0x114) [I for the
   meaning of the last offsets].

So the reads are **single pixels, at most (lights in range + 9) per frame** (up to 64 + 9 = 73), and the
game writes nothing. The white probe pixels themselves end up in the frame; the flare drawn later covers
the sun's [I].

**Why no reads in the logs.** A read needs a probe inside the frustum and the viewport. In the logged
`village/easy` run the sun probes evidently never were (camera facing away from or below the sun on that
course) and no light point was in range. Not checked further [I].

---

## 3. When: races only, and what turns it off

- **Every race frame** while `count > 0`, i.e. `lights in range + (sun_flare_count ? 9 : 0) > 0` [C].
- **Level data** (`Level_Data.txt` per level and time of day): every shipped variant has
  `num_of_dazzles = 64`. `sun_flare_count = 6` (with `sun_flare_sample_area = 5`) in **all day and sunset**
  variants, `0` in night and cloudy ones (a few Forest Hard/Medium night/cloudy and all SPECIAL files set
  none) [C, by grep]. So day/sunset races lock every frame; night/cloudy races lock only while a light
  source is registered and fading in.
- **Turning it off with data:** `sun_flare_count = 0` **and** `num_of_dazzles = 0` make the count 0, so
  0x1003c0f0 returns before `lockBuffer` [C]. Cost: no sun flare and no light glows at all. With the
  repo's per-launch overrides that is `--file <that level's Level_Data.txt>:sun_flare_count=0` (and
  `num_of_dazzles=0`) [I: `file_redirect` not verified for Level_Data.txt].
- **Detail_Config.txt**: nothing reaches this code; no detail level gates the model [I: no reads of the
  detail config found in the render path].
- **Cheats/debug**: none of the known cheat flags is read here. The screenshot/video-grab lock (1.2) is
  separate and off by default [C].
- **Menus**: never (1.2). The 48 unlocked frames in the 16,742-frame log are the loading frames before
  `Dazzle_Mesh` exists [I].

---

## 4. What it costs

### 4.1 DX7 (srDD_DirectX7.dll)

`bufferOp` 0x1000e2e0 [C]:

| Op | Code |
|---|---|
| all | first `FUN_1000ee90`: flush the driver's deferred draw batch (`DrawIndexedPrimitive` on the device `this+0x1d4`); `flushFrame` (0x10009d50) is a jump to the same function |
| 0 | clear the global `DDSURFACEDESC2` at 0x100146c0 (`dwSize` 0x7c), `this+0x1dc`->**Lock**(NULL, &desc, **0x801** = `DDLOCK_WAIT \| DDLOCK_NOSYSLOCK`, NULL) (vtable +0x64); **the result is ignored**, returns 0 |
| 1 | `this+0x1dc`->**Unlock**(NULL) (vtable +0x80) |
| 2–9 | copy spans through `lpSurface` (0x100146e4), `lPitch` (0x100146d0) and the bit count (0x10014714: 32, 24 or 16) |

`this+0x1dc` is the **back buffer**: fullscreen `openWindow` creates a flipping primary (caps 0x2218),
gets the attached `DDSCAPS_BACKBUFFER` (0x100083f3) and stores it at 0x10008512; windowed it is the
offscreen `DDSCAPS_3DDEVICE` surface (0x10008081) [C]. On the cards of 1999 this was a flush, a wait for
idle and a pointer into video memory, which is why it was acceptable then.

### 4.2 dxwrapper Dd7to9 → Direct3D 9

From `ddraw/IDirectDrawSurfaceX.cpp` (`Lock2`, `Unlock`, `LockD3d9Surface`, `PrepareRenderTarget`,
`SetRenderTargetShadow`, `CreateD9Surface`) [C for the code paths]:

- The back buffer is a D3D9 render target (`CreateRenderTarget`), **lockable only without MSAA**
  (`IsLockable = !MultiSampleType && !DdrawUseShadowSurface && …`).
- **No MSAA** (the #27 macOS test used `AntiAliasing = 0`): `LockRect` on the whole render target.
  The driver has to finish all queued rendering and copy the surface to system memory. The lock is not
  read-only, so `Unlock` marks the surface written (`EndWriteSyncSurfaces` → `SetDirtyFlag`), and the
  driver must upload the whole surface again before the next draw [I for the driver side].
- **MSAA on** (our default `AntiAliasing = 8`): not lockable, so `Lock` takes the shadow path:
  `GetRenderTargetData` into a system-memory copy, and (if that works) after the write-lock
  `PrepareRenderTarget` copies it back with `UpdateSurface` at the next draw (`IDirect3DDeviceX`) because
  the surface counter changed. D3D9 refuses `GetRenderTargetData` on a multisampled surface, so this path **probably fails**; the DX7
  driver ignores the error and later reads would come from dxwrapper's dummy buffer, i.e. the flare
  would never pass the test with MSAA on [I: worth an in-game look on a day level, and a check of
  `dxwrapper-supreme.log` for "failed to get render target data" / "failed to lock surface"].
- Per frame, without MSAA: **8.3 MB down and 8.3 MB up at 1920×1080, 14.7 MB each at 2560×1440, 33 MB
  each at 3840×2160**, plus one full CPU/GPU sync, and the frame's batching is cut in two.

### 4.3 Wine (wined3d → OpenGL → Metal on macOS)

A D3D9 `LockRect` of a render target becomes a wined3d map: the application thread waits until the
`wined3d_cs` thread has executed everything queued, wined3d downloads the surface (`glReadPixels` of the
whole frame through Apple's OpenGL-on-Metal), and after a write map the GPU copy is stale and is
re-uploaded at the next draw [I: wined3d's general behaviour, not traced in its source here]. One such
round trip per frame, only in races, with both threads mostly idle in a sample: that is the #27 symptom
(8-10 FPS in races at 1080p and 1440p with AA off, ~50 in menus, ~1.7 of 12 cores busy). The decisive
test on the Mac is a race with the lock gone: a night or cloudy level away from lamps, or the data
override in section 3, or the hook in 5.1.

### 4.4 Our srDD_Vulkan

`VulkanDevice::bufferOp` (srdd-vulkan/src/vulkan_device.cpp): ops 0 and 1 return at once, writes are
no-ops. The first op 2/6 after any draw or clear calls `readBack()`: ends the render pass, copies the
**whole colour image and the whole depth image** to a host buffer, `submitAndWait`, then serves spans from
that copy until the next draw or clear [C]. So: no cost in the logged runs (no reads); when the sun is on
screen, one full GPU stall plus 8 bytes × pixels (66 MB at 4K) per frame.

### 4.5 srDD_OpenGL (for completeness)

Op 0 sets a 2D ortho projection and disables blending/texturing, op 1 restores; op 2 is one
`glReadPixels` per read (0x10003470) [C]: cheap when nothing is read, one pipeline sync per pixel read.

---

## 5. Fixes that leave the game's files alone

### 5.1 Supreme.asi: lazy lock (recommended first step; all renderers)

Patch Supreme_Game.dll's IAT entries for `?lockBuffer@srGERD@@QAEPAVsrColorSurfaceIFace@@XZ` and
`?unlockBuffer@srGERD@@QAEXXZ` (sr.dll) with the existing `iat` module. The hooked `lockBuffer` returns a
**proxy** object; every proxy vtable slot first takes the real lock (calls the real `lockBuffer` once) and
then forwards to the same slot of the real surface. The hooked `unlockBuffer` calls the real one only if
the lock was taken.

- The only user is 0x1003c0f0, which checks the pointer for NULL, calls slot +0x28 (`getPixel`, thiscall,
  two args) and unlocks [C]. Frames where no probe is on screen never call `getPixel`, so they never lock.
- Breaks: nothing visible; the picture is identical. Both logs would have had 0 locks instead of 16,694.
- Remaining cost: frames with the sun on screen or a lamp in range still pay one full lock (4.2/4.3).
- Option for slow platforms: `[Fixes] FlareOcclusion = 0` → the hook returns NULL. That uses the stock
  failure path (2, step 4): every in-frustum probe counts as visible. Breaks: the sun flare, the
  white-out and lamp glows show through hills, trees and buildings (and the white-out fires with the sun
  behind a mountain).

### 5.2 srDD_DirectX7: read-only, on demand (second step for DX7/dxwrapper/Wine)

Supreme.asi can replace slot 15 (`bufferOp`) of srDD_DirectX7's device vtable (0x1001162c + 0x3c) in
memory once the driver is loaded (the repo already hooks sr.dll's driver loading in `renderer.cpp`):

- op 0: remember "session open", don't lock. op 2/6: on the first read of a session,
  `Lock(NULL, …, DDLOCK_READONLY | DDLOCK_WAIT)` and keep it; serve the read. op 1: `Unlock` if locked.
  Writes (3–5, 7–9): take a normal write lock instead (the game never issues them).
- With `DDLOCK_READONLY` dxwrapper sets `LastLock.ReadOnly`, so `Unlock` neither marks the surface
  written nor triggers the upload: the cost drops to one download per frame **with** an on-screen probe [C
  for dxwrapper's flag handling].
- A small lock rectangle per read would be cheaper still on native drivers, but costs one sync per pixel
  read (up to 73) and wined3d still downloads more than the rectangle [I], so a whole-surface read-only
  lock once per session is the better default.
- Breaks: nothing the game uses. Combined with 5.1, a DX7 race only locks in frames where a probe is on
  screen, read-only.
- Does not solve MSAA (4.2): a multisampled back buffer can't be read without a resolve; with MSAA the
  reads probably fail today. A dxwrapper-side fix (resolve with `StretchRect` before
  `GetRenderTargetData`) or a 5.1 variant that answers from somewhere else would be needed if the flare
  should work with AA.

### 5.3 srDD_Vulkan: read only what is asked

- Copy only the requested span (`count` × 1 pixels, colour **or** depth as `buffer` says) into a small
  host buffer per read. The first read of a frame still waits for the GPU to finish the frame so far
  (inherent: the game wants the answer now); later reads are tiny submits. At minimum, stop copying depth
  for colour reads.
- Not recommended: answering one frame late from an asynchronous copy. The probes are 2×2 pixels drawn
  this frame; last frame's image at this frame's position misses them when the camera turns, and a copy
  taken after the flare is drawn would let the flare keep itself visible. The game already smooths over
  `sun_flare_filter` frames, but the positions must match.
- Better long-term: the driver can't see that the probe draw is an occlusion query, but Supreme.asi can
  (5.1): replace 0x1003c0f0's reads with a GPU occlusion query or a depth test against the depth buffer at
  the probe point. That needs a private interface between Supreme.asi and srDD_Vulkan; out of scope.

### 5.4 Summary

| Option | Where | Locks | Breaks |
|---|---|---|---|
| Data: `sun_flare_count = 0`, `num_of_dazzles = 0` | `--file` per level | none | no flare, no glows |
| 5.1 lazy lock | Supreme.asi IAT | only with an on-screen probe | nothing |
| 5.1 `FlareOcclusion = 0` | Supreme.asi IAT | none | flares/glows not occluded |
| 5.2 read-only on demand | Supreme.asi patches srDD_DirectX7 vtable | read-only, only with a read | nothing (MSAA still unsolved) |
| 5.3 span readback | srdd-vulkan | (ops 0/1 already free) | nothing |

Recommended order: 5.1 (lazy) first, test on the Mac with a day level; then 5.2 and 5.3.

---

## 6. Confidence

**Confirmed in code**
- sr.dll `lockBuffer` / `_lockBuffer` / `unlockBuffer` / `getPixel` → `bufferOp` ops 0, 1, 2 and the extra
  `flushFrame` calls (1.1).
- The importers and their call sites; Main_Menu.dll and Supreme.exe have none (1.2).
- `Dazzle_Model`: creation from Level_Data apply, vtable slot 12 render at 0x1003c4a0, the probe
  projection and draw, the 2×2-pixel size, white colour, shader word 0x2413, the read loop, the 237
  threshold on byte 1, the early return for count 0, the NULL-lock fallback, the 9 sun samples only when
  `sun_flare_count` ≠ 0 (2).
- `sun_flare_count` / `num_of_dazzles` values in every shipped Level_Data.txt (3).
- DX7 `bufferOp`: Lock/Unlock of the back buffer with flags 0x801, result ignored; back buffer at
  `this+0x1dc` (4.1).
- dxwrapper's lock paths, the MSAA/lockable rule and the read-only handling; srDD_Vulkan's and
  srDD_OpenGL's `bufferOp` (4.2, 4.4, 4.5).
- The zero reads in both logs (counts).

**Inferred**
- The meaning of the sun-flare config offsets beyond `sun_flare_count` (direction, sample area, filter,
  white-out) and that 0x1003d530 draws the flare; that `srGERD+0x1ff8` is the shader slot.
- The driver-level cost of a D3D9 render-target lock and wined3d's map/download/re-upload behaviour; that
  this lock is the cause of #27 (strong: it is the only per-frame lock, races only, and fits the thread
  profile; to be confirmed with one of the tests in 4.3).
- That with MSAA on, the dxwrapper lock fails and the flare test reads a dummy buffer.
- Why the logged run never read a pixel.
- That `file_redirect` can override Level_Data.txt keys.
