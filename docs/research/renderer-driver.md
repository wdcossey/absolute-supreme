# Renderer drivers: the sr.dll ↔ srDD_*.dll interface (#29)

How SurRender 3D 1.42 (`sr.dll`) talks to its back-end drivers `srDD_<name>.dll`, mapped well enough to
write a new one (`srDD_Vulkan.dll`) and drop it into `<GAME_DIR>` without touching the game's files.

Everything here comes from static analysis of the shipped 1.035 binaries: PE exports (sr.dll exports its
C++ symbols, including the full mangled signatures of the `srDebugDD` logging wrapper), capstone
disassembly, and Ghidra decompilation of `sr.dll`, `srDD_OpenGL.dll` and `srDD_DirectX7.dll`. Nothing
was run.

Legend: **[C]** confirmed in code. **[I]** inferred (strong evidence, not traced end to end). Addresses are
virtual addresses at the default image base (`0x10000000` for every DLL here). "GL" means
`srDD_OpenGL.dll`, "DX7" means `srDD_DirectX7.dll`.

---

## 0. Summary

1. **The contract is small.** [C] Six `__cdecl` exports and one C++ object with **43 virtual methods**
   (`__thiscall`). sr.dll checks only that the six exports exist and that the API version is at least
   `0x128`.
2. **The driver is not a pure rasteriser.** [C] Vertices arrive as **eye-space float4 positions plus a
   projection matrix** (`setProjectionMatrix`). The driver does projection, perspective divide and the
   viewport transform. GL loads the matrix into `GL_PROJECTION` with an identity modelview; DX7 multiplies
   it in software and feeds D3D pre-transformed vertices. The srVP_* pipelines and sr's own clipper run
   before that, but some callers bypass the clipper (section 4.5), so the driver must clip too.
3. **Geometry is OpenGL 1.1 style vertex arrays.** [C] Separate (not interleaved) client arrays for
   position, diffuse, specular, fog, uv0 and uv1, described by one `VertexArrayInfo` struct, then
   `drawElements` / `drawArrays`. In practice almost everything is indexed triangle lists with 32-bit
   indices.
4. **All fixed-function state is one 32-bit word** (`srShader`, `setShader`): depth test and write,
   colour write, blend factors, fog mode, texture environment, specular, alpha test, dither and the
   second texture stage. Layout in section 3.10.
5. **The OpenGL driver is the weakest reference.** [C] It ignores fog, specular and the second texture
   stage, ignores `update` (gamma, vsync), and has two bugs in `setVertexArrayInfo` (section 2.3). DX7
   implements all of them. Use GL to read the interface, DX7 to read the intended look.
6. **The driver owns the display.** [C] `createContext` gets the game's HWND; `openWindow` does the
   fullscreen mode switch itself (GL: `ChangeDisplaySettingsA` and window restyling; DX7: exclusive
   DirectDraw). The display mode list comes from the driver (`getWindowList`).
7. **Nothing outside sr.dll uses the vtable.** [C] `HMG_3DE.dll` calls four of the *exports* directly to
   list cards, and the game's own modules call `srGERD::drawElements` directly, but every driver method
   call goes through `sr.dll`.

---

## 1. Loading and the export contract

### 1.1 Who loads what

| Step | Where | What happens |
|---|---|---|
| srConfig defaults | `HMG_3DE.dll` 0x1000a6db–0x1000a71b | `srConfig::set`: `DD_GLIDE3X` = `SINGLETMUMODE = 1`; `DD_DIRECTX6` = `DISABLENONDISPLAYDEVICES=0,DISABLEPRIMARYHEL=1, ENABLETRIPLEBUFFER=0`; `DD_DIRECTX7` = the same with `ENABLETRIPLEBUFFER=1` [C] |
| Card list (Display_Config) | `HMG_3DE.dll` 0x1000a920 (`Engine::Available_Cards`) | `srSystem::scanLibraries("srDD*")`, then for each DLL `srDDGetDeviceCount` and `srDDGetDriverName` through `srDynamicLibrary::getFunction` [C] |
| Card match | `HMG_3DE.dll` 0x1000ac10 | Calls `srDDConfigureDriver("DISABLENONDISPLAYDEVICES=0,DISABLEPRIMARYHEL=1, ENABLETRIPLEBUFFER=0")` on every driver, compares `srDDGetDriverName()` with the card's name, then walks `srDDGetDeviceName` / `srDDGetDeviceCount` [C] |
| Mode list | `HMG_3DE.dll` 0x1000af60 | If the card's name is `"OpenGL"` it returns a fixed list (0x1000b230: 640×480, 800×600, 1024×768 …, 16 bit). Otherwise `srGERD::loadDevice(name, NULL, card)`, `createContext(hwnd)`, `getDisplayModeCount` / `getDisplayModeInfo` (i.e. the driver's `getWindowList`) [C] |
| Real open | `HMG_3DE.dll` 0x1000b3e0 (`Engine::Open_Display`) → 0x1000b620 (`Engine::Open_Window`) | `srGERD::loadDevice(api_name, NULL, card_id)`, `createContext`, `setSwapInterval(0)`, then the mode search below and `openWindow` [C] |

**How the mode is chosen** (`Open_Window` 0x1000b620) [C]: fullscreen walks `getDisplayModeCount` /
`getDisplayModeInfo` (the driver's `getWindowList`, copied by sr.dll) for an entry whose width, height
**and bits per pixel** all equal `rd_config.txt`'s `width`, `height` and `depth`, and opens that index.
No match: it logs "Cant open required display mode" and opens **index 0**, which is why a missing mode
drops the game to 640×480 (the first entry). A driver should list every resolution at 16 and 32 bpp.
The game also asks for no vsync (`setSwapInterval(0)`) before opening; the driver sees it as an
`update` with swap interval 0. `Available_Resolutions` (0x1000af60) creates a context only to read the
list, then calls `deleteContext` and deletes the srGERD without opening a window.

`api_name` and `card_id` come from `rd_config.txt` (read by `Supreme.exe`, passed to
`Engine::Select_Card`). `Display_Config.exe` lists cards through `Engine::Available_Cards`, so a new
`srDD_*.dll` with at least one device should appear in its list on its own [I].

### 1.2 `srGERD::loadDevice` and `loadDeviceWithFileName`

`sr.dll` 0x10022cc0 `loadDevice(name, dir, index)` builds `"srDD_%s"` (or `"%s\srDD_%s"` with a
directory) and calls `loadDeviceWithFileName` @0x100229e0 [C]:

1. `srDynamicLibrary::load(file)` (LoadLibrary). Fails → log "srDynamicLibrary::load() failed".
2. `getFunction` for all six exports. Any missing → "not a valid Device Driver!!" (names the missing one).
3. `srDDGetDriverApiVersion() < 0x128` → "uses old API (cannot connect)", unload.
4. `srDDGetDriverName()` returns NULL → "uses old API (doesn't support srDDGetdriverName)", unload.
5. Builds `"DD_" + name`, upper-cases it, and if `srConfig` has that key calls
   `srDDConfigureDriver(value)`. (HMG_3DE sets `DD_DIRECTX7` etc., see above.)
6. `index >= srDDGetDeviceCount()` → fail (and logs "no devices available" when the count is 0).
7. `dd = srDDInitDevice(index)`; NULL → "device initialization failed … no hardware found?".
8. `srDDGetDeviceName(index)` (logged, and passed to the srGERD constructor as the device name).
9. `new srGERD(dd, hModule, deviceName)` (0x2238 bytes, ctor @0x10023490), which immediately calls
   `dd->getDriverInfo` (slot 32). srGERD objects are kept in a global list (`getFirst` / `getNext`).

`loadDevices` @0x10022d30 and `scanDevices` @0x10022de0 do the same for every `srDD*` file and every
device index; the game itself uses `loadDevice` by name.

### 1.3 The six exports

All `__cdecl`, undecorated names (`extern "C"` plus a `.def` file). [C]

| Export | Signature | GL | DX7 |
|---|---|---|---|
| `srDDGetDriverApiVersion` | `unsigned long ()` | 0x100010f0: returns `0x128` | 0x10001420 |
| `srDDGetDriverName` | `const char* ()` | 0x10001110: `"OpenGL"` | 0x100016a0 |
| `srDDConfigureDriver` | `void (const char* options)` | 0x10001100: ignores it | 0x100014a0: parses options |
| `srDDGetDeviceCount` | `unsigned long ()` | 0x10001150: 1 | 0x10001430: enumerated D3D devices |
| `srDDGetDeviceName` | `const char* (unsigned long index)` | 0x10001160: `"Generic OpenGL"` for 0, else NULL | 0x100016b0 |
| `srDDInitDevice` | `srDD* (unsigned long index)` | 0x10001120: `new` 0xd8 bytes (ctor 0x10001170), NULL for index ≠ 0 | 0x10001890: `new` 0x470 bytes (ctor 0x10001920) |

Notes:
- **The driver name must match the file name suffix and `api_name`.** HMG_3DE compares
  `srDDGetDriverName()` with the card name (in 0x1000ac10) [C]; sr.dll builds the file name from `api_name`.
- `srDDInitDevice` is called **before** `srDDGetDeviceName` (step 7 before 8).
- Configure options (DX7, parsed by 0x10001600 as `KEY=value`, each key found with `strstr`, so
  upper case): `ENABLEANTIALIAS`, `ENABLETRIPLEBUFFER`, `DISABLEPRIMARYHAL`, `DISABLEPRIMARYHEL`,
  `DISABLEATTACHEDSECONDARYDEVICES`, `DISABLEDETACHEDSECONDARYDEVICES`, `DISABLENONDISPLAYDEVICES`,
  `DISABLEDETAILTEXTURES` [C]. The names say what they do: HAL/HEL select D3D hardware or emulation
  devices, the device options filter the enumeration, `DISABLEDETAILTEXTURES` turns off the second
  texture stage in `setShader` (0x10009842). A new driver can ignore all of them, but must accept being
  called with the DirectX option string (HMG_3DE does that for every driver).
- `srDD_Software2.dll` `srDDInitDevice` (0x1000e130) returns NULL unless the CPU has MMX [C].

### 1.4 Calling conventions

- Exports: `__cdecl` (caller cleans the stack).
- Methods: MSVC `__thiscall`: `this` in ECX, arguments on the stack, callee pops (`ret 4`, `ret 8` …
  in every slot) [C]. Booleans are 32-bit `int`. `long`/`unsigned long` are 32-bit. Structs are passed by
  pointer (C++ references).
- Slot 0 is MSVC's scalar deleting destructor (`void* (unsigned flags)`, bit 0 = free) [C]. sr.dll
  deletes the device through it (`scanDevices` calls slot 0 with 1).
- The device is a plain C++ object: first dword is the vtable pointer, the rest is private. sr.dll never
  reads driver fields [C]. A C++ class compiled with MSVC (or clang-cl) for x86, with 43 virtual functions
  declared in the order of section 2, gives the right layout. DX7 has six more private virtuals after
  slot 42 (0x10001dd0 …); sr.dll never calls past slot 42.
- `e_error` return values: 0 means success. sr.dll only tests for non-zero, then returns its own error
  code (openWindow failure → `ERROR_WINDOW_OPEN_FAILED`, createContext failure →
  `ERROR_CONTEXT_CREATION_FAILED`) [C]. The names are in `srGERD::errStrings` @0x100a53cc: 0 NONE,
  1 INVALID_ENUM, 2 INVALID_VALUE, 3 WINDOW_OPEN_FAILED, 4 WINDOW_NOT_OPEN, 5 BUFFER_LOCK_FAILED,
  6 INVALID_WHANDLE, 7 SHARED_CONTEXT, 8 CONTEXT_CREATION_FAILED, 9 NO_CONTEXT.

---

## 2. The srDD vtable

### 2.1 Where the names come from

sr.dll wraps the device in `srDebugDD` (a call counter and timer) when the debug enable flag is
toggled (`srGERD::toggle` @0x10024f60 constructs it at 0x10024fa2). `srDebugDD`'s vtable @0x1007f1b0 has
the same 43 slots, and every slot is an exported, fully mangled method, which gives names *and*
argument types [C]. `srDebugDD::funcName` @0x100a5050 is the matching name table.

### 2.2 Slot table

`K` = `unsigned long`, `J` = `long`. "sr caller" = the srGERD function that calls the slot.

| # | Off | Method (srDebugDD) | Signature | sr caller | GL | DX7 |
|---|---|---|---|---|---|---|
| 0 | 0x00 | (destructor) | `void* (unsigned flags)` | scanDevices, srGERD dtor | 0x10001260 | 0x10006a40 |
| 1 | 0x04 | getInfo | `void (Info&)` | initDDInfo 0x100231f0 | 0x10001390 | 0x1000a090 |
| 2 | 0x08 | getWindowList | `void (WindowInfoList&)` | initDisplayModeList 0x10023150 | 0x10001890 | 0x1000e2b0 |
| 3 | 0x0c | getTextureFormats | `void (PixelFormatList&)` | initTextureFormats 0x100230a0 | 0x100018b0 | 0x1000e290 |
| 4 | 0x10 | getStatistics | `void (Statistics&)` | getStatistics 0x10024c80 | 0x10001980 | 0x1000d0d0 |
| 5 | 0x14 | resetStatistics | `void ()` | resetStatistics | 0x100019a0 | 0x1000d130 |
| 6 | 0x18 | extCommand | `void (K cmd, void* data, K size)` | extCommand 0x10026830 | 0x100011f0 (no-op) | 0x10001de0 (no-op) |
| 7 | 0x1c | isBusy | `int ()` | none found | 0x10001200 (returns 1) | 0x10001df0 (returns 1) |
| 8 | 0x20 | openWindow | `e_error (const OpenInfo&, OpenResult&)` | openWindowInternal 0x10024420 | 0x10001df0 | 0x10008570 |
| 9 | 0x24 | closeWindow | `void ()` | closeWindow 0x10024780 | 0x10002340 | 0x10008850 |
| 10 | 0x28 | beginFrame | `void ()` | beginFrame 0x10024920 | 0x10002400 | 0x10009d60 |
| 11 | 0x2c | endFrame | `void ()` | endFrame 0x100249a0 | 0x10002420 | 0x10009e00 |
| 12 | 0x30 | flushFrame | `void ()` | flush 0x10024c40, _lockBuffer | 0x10001210 (glFlush) | 0x10009d50 |
| 13 | 0x34 | flipFrame | `void (const Scissor* dst, const Scissor* src, K count)` | flipFrame 0x100249f0 | 0x10002810 | 0x10009ea0 |
| 14 | 0x38 | clearBuffers | `void (const srFlags<e_buffer>&)` | clear 0x1002a480 | 0x100024f0 | 0x100091b0 |
| 15 | 0x3c | bufferOp | `e_error (const BufferCommand&)` | _lockBuffer 0x1002a3e0, _unlockBuffer | 0x10003470 | 0x1000e2e0 |
| 16 | 0x40 | update | `void (const Update&)` | applyFrameStateChanges 0x100251f0 | 0x10001230 (no-op) | 0x1000ec70 |
| 17 | 0x44 | setScissor | `void (const Scissor&)` | recalcScissor 0x10029c10 | 0x10002440 | 0x1000d1e0 |
| 18 | 0x48 | setViewPort | `void (const ViewPort&)` | applyViewStateChanges 0x100256a0 | 0x10001a40 | 0x100071b0 |
| 19 | 0x4c | setClearValues | `void (const ClearValues&)` | clear | 0x100024b0 | 0x100090b0 |
| 20 | 0x50 | setFogColor | `void (const srVector4T<float>&)` | applyDrawStateChanges 0x10025290 | 0x100025b0 (stores only) | 0x10008fb0 |
| 21 | 0x54 | setShader | `void (const srShader&)` | applyDrawStateChanges | 0x100025d0 | 0x10009bc0 |
| 22 | 0x58 | setTextureParameters | `void (K stage, const TexParms&)` | setTextureParameters 0x100322b0 | 0x10003000 | 0x1000ce40 |
| 23 | 0x5c | bindTexture | `void (K stage, Texture&)` | changeTexture 0x10032700 | 0x10002e10 | 0x1000d310 |
| 24 | 0x60 | deleteTexture | `void (Texture&)` | deleteTexture 0x10031a20, invalidateResidentTexture | 0x10002fa0 | 0x1000dc60 |
| 25 | 0x64 | texImage | `void (Texture&, K level)` | none found (only srDebugDD forwards it) | 0x10003110 | 0x1000dcd0 |
| 26 | 0x68 | texSubImage | `void (Texture&, K level, K x0, K y0, K x1, K y1)` | setTextureSubImage 0x10022210 | 0x10003190 | 0x1000df10 |
| 27 | 0x6c | setGlobalPalette | `void (K* argb, K count)` | initGlobalPalette 0x10032900, setGlobalPalette | 0x10001240 (no-op) | 0x1000e140 (no-op) |
| 28 | 0x70 | bindPalette | `void (Palette&)` | changeTexture | 0x10003270 | 0x1000e150 |
| 29 | 0x74 | deletePalette | `void (Palette&)` | invalidatePalette 0x10032690 | 0x10003420 | 0x1000e230 |
| 30 | 0x78 | createContext | `e_error (K hwnd)` | createContext 0x10023350 | 0x10001a80 | 0x10008ae0 |
| 31 | 0x7c | deleteContext | `void ()` | deleteContext 0x10023410 | 0x10001d50 | 0x10008f60 |
| 32 | 0x80 | getDriverInfo | `void (DriverInfo&)` | srGERD ctor 0x10023490 | 0x10001350 | 0x1000a050 |
| 33 | 0x84 | fence | `void ()` | fenceVertexArrays 0x10021760, Renderer::allocVertexArray | 0x100038d0 (no-op) | 0x1000e2d0 (no-op) |
| 34 | 0x88 | getBufferPixelFormat | `void (PixelFormat&)` | getPixelFormat 0x100268c0 | 0x100038e0 | 0x1000e930 |
| 35 | 0x8c | preBindTexture | `void (K stage, Texture&)` | none found | 0x10001250 (no-op) | 0x10001e00 (no-op) |
| 36 | 0x90 | setPolygonMode | `void (e_polygonMode)` | applyDrawStateChanges | 0x10002dc0 | 0x1000cd00 |
| 37 | 0x94 | setCullMode | `void (e_cullMode)` | applyDrawStateChanges | 0x10001300 | 0x1000cda0 |
| 38 | 0x98 | setProjectionMatrix | `void (const srMatrix4T<float>&, srMatrix4T<float>::e_type)` | applyViewStateChanges | 0x10003910 | 0x10006810 |
| 39 | 0x9c | setVertexArrayInfo | `void (const VertexArrayInfo*)` | drawArrays 0x100264a0, drawElements 0x10026520, drawTriangle | 0x100039c0 | 0x10006630 |
| 40 | 0xa0 | drawElements | `void (e_primitive, K count, e_indexType, const void* indices)` | drawElements, drawTriangle | 0x10003c60 | 0x10003db0 |
| 41 | 0xa4 | drawArrays | `void (e_primitive, J first, K count)` | drawArrays | 0x10003b60 | 0x10005db0 |
| 42 | 0xa8 | setPolygonOffset | `void (J offset)` | applyDrawStateChanges | 0x10001a00 | 0x1000ee60 |

"None found" comes from a scan of every indirect call in sr.dll's srGERD code; a call through an
unusual register pattern could have been missed, so treat those three as [I]. Implement them anyway
(no-ops are fine; GL and DX7 make all three no-ops or return 1).

### 2.3 What each slot does (GL, with DX7 where it matters)

GL object fields used below: +0x68/+0x6c window width/height, +0x78 HWND, +0x7c HDC, +0x80 HGLRC,
+0x94 current shader word, +0xb0/+0xb4 display mode list, +0xd4 "fullscreen" flag.

**Setup and queries**
- **getDriverInfo** (32): fills `DriverInfo` (3.2): API version `0x128`, driver ID (GL 3, DX7 2),
  name (`"OpenGL"`, `"Direct3D"`), version string `"1.40"` (`sprintf("%d.%d", 1, 40)`).
- **createContext** (30): GL takes the HWND, `GetDC`, `ChoosePixelFormat` with a fixed descriptor
  @0x100051c8 (double buffered RGBA, 24-bit colour, 32-bit depth), builds the mode list with
  `EnumDisplaySettingsA` (unique width × height, bpp ≥ the pixel format's colour bits), `SetPixelFormat`,
  `wglCreateContext`, `wglMakeCurrent`, reads `GL_MAX_PIXEL_MAP_TABLE`, `GL_MAX_VIEWPORT_DIMS`,
  `GL_MAX_TEXTURE_SIZE`, sets `glFrontFace(GL_CW)`. Returns 0 or 7 on failure. **The window is the
  game's**; sr.dll checks it with `srWindow::isWindow` first and refuses a second context on the same
  window.
- **getInfo** (1): capabilities (3.3). GL guesses the hardware ID from `GL_RENDERER` ("Intel740",
  "3Dfx", "RIVA TNT", "RIVA 128") and probes extensions (`GL_EXT_secondary_color`, `GL_EXT_fog_coord`,
  `GL_EXT_paletted_texture`, `GL_EXT_shared_texture_palette`, `GL_EXT_packed_pixels`,
  `GL_SGIS_multitexture`, `GL_ARB_multitexture`); none of the results show up in the fields it returns [I].
- **getTextureFormats** (3): returns a static list of six `PixelFormat`s @0x10006010 (3.5) and patches
  the index-bits byte of entry 0 from `GL_MAX_PIXEL_MAP_TABLE`.
- **getWindowList** (2): the mode list from createContext.
- **getBufferPixelFormat** (34): the frame buffer format for `bufferOp`: GL reports RGBA8.
- **getStatistics / resetStatistics** (4, 5): 10 counters (3.12).

**Window and frame**
- **openWindow** (8): `OpenInfo` = buffer size plus display mode index (3.4). Mode index ≥ 0: GL saves the
  window style and rect, `ChangeDisplaySettingsA` to the listed mode (fields 0x180000 = width and height
  only, the colour depth is left alone), sets `WS_POPUP` and makes the window topmost and full screen.
  Mode index −1: windowed; when the buffer size differs from the client area it allocates a DIB section
  for the scaled present path. Returns 4 when it fails. Then sets default GL state and calls its own `setShader` with the
  default word `0x0100241b`. Writes `OpenResult = 2` (double buffered).
- **closeWindow** (9): `glFinish`, frees the DIB, restores the display mode and the window style/rect.
- **beginFrame / endFrame** (10, 11): GL pushes/pops an identity modelview.
- **flushFrame** (12): GL `glFlush`.
- **flipFrame** (13): `dst` = window rectangles, `src` = buffer rectangles, `count` pairs. Fullscreen, or
  one rectangle covering the whole buffer and window: `SwapBuffers`. Otherwise GL reads the back buffer
  with `glReadPixels` and `StretchBlt`s it to the window (slow).
- **update** (16): gamma, swap interval, anti-alias (3.11). GL ignores it. DX7 builds a gamma ramp
  (`IDirectDrawGammaControl`, `pow`) and maps the swap interval to flip flags (0 = no vsync, 1 = vsync,
  2+ = `DDFLIP_INTERVALn`).

- **extCommand** (6): HMG_3DE's `Engine::Send_Message_To_SR` (0x1000a850) uses it. Command **0xF01**, 20
  bytes: a window message `{HWND, msg, wParam, lParam, handled}` with `handled = 0`; Supreme.exe's window
  procedure forwards `WM_ACTIVATEAPP` this way (import 0x46d02c). If the driver set `handled`, HMG_3DE would
  minimise the window on deactivation (`ShowWindow(SW_MINIMIZE)`) and show, focus and raise it on
  activation. Command **0xF00**, 16 bytes, is `Set_Fog_Range` (`{1, ?, ?, 1.0}`). GL (0x100011f0) and DX7
  (0x10001de0) are both a bare `ret 0xc`, so both commands are ignored and `handled` stays 0 [C]. That
  is why the last driver call before the game window disappears is extCommand(0xF01): the deactivation.

**Buffers**
- **setClearValues** (19) + **clearBuffers** (14): colour, depth, stencil (3.8). Flags bit 0 colour,
  bit 1 depth, bit 2 stencil. sr.dll does accumulation-buffer clears itself. GL forces the colour, depth
  and stencil write masks on for the clear and restores them. DX7 (0x100091b0) maps bit 0 to
  `D3DCLEAR_TARGET` and bit 1 to `D3DCLEAR_ZBUFFER` (stencil ignored), sets the viewport to the whole
  buffer, clears **one rectangle, the scissor**, then restores its viewport: a clear covers scissor ∩
  buffer, not the viewport [C].
- **bufferOp** (15): direct frame buffer access for `srGERD::lockBuffer` (3.9). GL implements ops 0–9:
  begin/end 2D, read, write, fill and blended write of horizontal or vertical spans, on the colour (RGBA8)
  or depth (float) buffer. Returns 2 for anything else. DX7 (0x1000e2e0): op 0 is
  `IDirectDrawSurface7::Lock` of the whole back buffer (`DDLOCK_WAIT | DDLOCK_NOSYSLOCK`, not read-only;
  the result is ignored), op 1 `Unlock`, ops 2–9 copy through the locked pointer. **Used every race
  frame** by the sun/light flare occlusion test (one lock, one pixel read per on-screen probe), not just
  for screenshots: see [framebuffer-lock.md](framebuffer-lock.md) [C].
- **setViewPort** (18) and **setScissor** (17): top-left origin rectangles; GL flips y (`H − y − h`). GL
  disables the scissor test when the rectangle covers the whole window. DX7 has no scissor test: setScissor
  (0x1000d1e0) sets the D3D viewport to viewport ∩ scissor, so both clip. DX7's setViewPort (0x100071b0)
  maps GL clip space with scale (w/2, −h/2, (f−n)/2) and offset (x + w/2 − 0.5, y + h/2 − 0.5, n + (f−n)/2),
  the 0.5 being D3D's half-pixel rule [C].

**Textures and palettes** (3.6, 3.7)
- **bindTexture** (23): **this is where textures get uploaded.** If `Texture.driverHandle` (+0x68) is
  NULL, GL allocates a node, `glGenTextures`, binds it and uploads every level from `firstLevel` to
  `lastLevel` (`glTexImage2D`, GL level = level − first, size = width/height >> (level − first)). Then
  applies the stage's current filter and wrap state. **Stage > 0 is ignored by GL.**
- **texSubImage** (26): re-uploads a rectangle (x0, y0, x1, y1) of one level, row by row.
- **texImage** (25): re-uploads one level; not called by sr.dll 1.42 as far as the scan shows.
- **deleteTexture** (24): frees the handle and clears `+0x68`.
- **setTextureParameters** (22): filter, mipmap and wrap modes for one stage (3.7).
- **bindPalette** (28): GL builds `GL_PIXEL_MAP_I_TO_R/G/B/A` tables from the palette (alpha always
  opaque) so the next `GL_COLOR_INDEX` upload is expanded through them. sr.dll binds the palette just
  before `bindTexture` when the texture has one.
- **deletePalette** (29), **setGlobalPalette** (27, no-op in both).

**Draw state**
- **setShader** (21): the state word (3.10). GL: blend, alpha test, smooth shading, texture enable and
  env mode, depth func, colour and depth write, dither. **No fog, no specular, no second stage.** DX7 also
  does fog, specular and the second stage, and defers state into a command buffer while it batches
  (0x10009bc0 → apply at 0x10009440).
- **setFogColor** (20): RGBA floats. GL stores and never uses it; DX7 sends it as `D3DRENDERSTATE_FOGCOLOR`.
- **setCullMode** (37): 0 none, 1 cull `GL_BACK`, 2 cull `GL_FRONT`, with front faces clockwise.
- **setPolygonMode** (36): 0 points, 1 lines, 2 fill.
- **setPolygonOffset** (42): GL `glPolygonOffset(0, −offset)`, enabled when offset ≠ 0.
- **setProjectionMatrix** (38): GL transposes the matrix and `glLoadMatrixf`s it into `GL_PROJECTION`
  (so sr.dll stores matrices row-major with column vectors: `clip = M · v`). The `e_type` argument is
  sr's matrix classification; DX7 uses it to pick a fast transform, GL ignores it.

**Geometry** (section 4)
- **setVertexArrayInfo** (39): GL maps the struct to `glVertexPointer`, `glColorPointer` (float or
  ubyte), `glTexCoordPointer` (uv0 only). A colour stride of 0 means one constant colour. GL ignores
  the specular, fog and uv1 arrays. **Two GL bugs** [C]: it decides between a uv0 array and a constant uv0
  by testing the *colour* stride (+0x40) instead of the uv0 stride (+0x4c), and it sends a constant ubyte
  colour with `glColor4b`, which is the *signed* byte call (255 becomes −1). Both hit the constant-colour
  case, which `Dust_Model` uses (4.5).
- **drawElements / drawArrays** (40, 41): straight `glDrawElements` / `glDrawArrays`, plus statistics.
  Primitive `2` with index type `5` goes to a triangle-list-to-strip converter (0x10002bd0); nothing in
  sr.dll seems to send that combination [I].

---

## 3. Structs

Offsets in hex. Types: u8/u32/f32/f64; `ptr` = 32-bit pointer.

### 3.1 OpenInfo, OpenResult, WindowInfoList

`OpenInfo` (built on the stack in `openWindowInternal` 0x10024420) [C]:

| Off | Type | Meaning |
|---|---|---|
| 0x0 | u32 | buffer width |
| 0x4 | u32 | buffer height |
| 0x8 | i32 | display mode index into the `WindowInfoList`; −1 = windowed |

`OpenResult`: one u32, the back buffer count: 1 single, 2 double, 3 triple (stored at srGERD+0x38c,
read back by `getBackBufferType`; openWindow clears and flips that many times when the clear-on-open
flag is set) [C].

Before calling openWindow, sr.dll rejects a mode index < −1 or ≥ the mode count and a buffer larger
than `Info` max width/height (3.3) [C].

`WindowInfoList` = { ptr `WindowInfo*`, u32 count }. `WindowInfo` (12 bytes) = { u32 width, u32 height,
u32 bits per pixel } [C].

### 3.2 DriverInfo (0x94 bytes, srGERD+0x2cc)

| Off | Dir | Type | Meaning |
|---|---|---|---|
| 0x00 | in | u32 | sr.dll API version, `0x128` |
| 0x04 | in | u32 | debug flag (sr sets 1 when its debug config bit is on) |
| 0x08 | in | ptr | debug print callback, `void __cdecl (const char*)` (`srGERD::debugWrite` @0x10022fb0) |
| 0x0c | out | u32 | driver API version (`0x128`) |
| 0x10 | out | u32 | driver ID (`e_driverID`; DX7 2, GL 3; `srGERD::getDriverID`). Only use: the srGERD constructor keeps its device list sorted by it, so the lowest ID is `getFirst()`, the "best available" fallback of HMG_3DE's Open_Display [C] |
| 0x14 | out | char[64] | driver name |
| 0x54 | out | char[64] | version string |

### 3.3 Info (0x27c bytes, srGERD+0x50)

sr.dll pre-fills defaults (`initDDInfo` @0x100231f0), then calls getInfo [C].

| Off | Type | sr default | GL | Meaning |
|---|---|---|---|---|
| 0x00 | u32 | 0 | max viewport w | max buffer width (openWindow refuses larger); DX7: the largest display mode |
| 0x04 | u32 | 0 | max viewport h | max buffer height |
| 0x08 | u32 | 4 | `GL_SUBPIXEL_BITS` | sub-pixel bits [I] |
| 0x0c | u32 | 0x10 | 0x20 | depth bits [C: DX7 sets 32/24/16/8 from the z-buffer depth caps] |
| 0x10 | f32 | 1.0 | – | [unknown] |
| 0x14 | f32 | 65536.0 | – | [unknown, depth scale?] |
| 0x18 | u32 | 0 | 0x60 (DX7 0x20) | flags: 0x20 = sr may free its CPU copy of a texture after `bindTexture` (changeTexture → releaseTextureSurfaceData); 0x40 = always build the mip chain (evaluateTextureDimensions) [C] |
| 0x1c | u32 | 0x100 | 0x100 | [unknown; palette size?] (DX7 writes 200) |
| 0x20 | f32 | 1/255 | 1/255 | [unknown; colour quantum] |
| 0x24 | u32 | 0x200000 | 0x1000000 | texture memory in bytes [I] |
| 0x28 | u32 | 1 | 1 | texture stages (sr clamps to 2; `getMaxTextureStages`); DX7: the device's stage count, at most 2, 1 with `DISABLEDETAILTEXTURES` |
| 0x2c | u32 | 1 | 1 | minimum texture size |
| 0x30 | u32 | 0x100 | `GL_MAX_TEXTURE_SIZE` | maximum texture width and height |
| 0x34 | u32 | 1 | max size; 8 on 3Dfx; **1 for any unknown renderer** | maximum aspect ratio (1 = square only) |
| 0x38 | u32 | 0 | PCI vendor<<16 \| device | hardware ID (`getHardwareID`) |
| 0x3c | char[64] | "Unknown" | "OpenGL" | device name |
| 0x7c | char[64] | | "Hybrid Holding, Ltd." | device vendor |
| 0xbc | char[64] | | "Win32" | device platform |
| 0xfc | char[64] | | (not set) | driver name |
| 0x13c | char[64] | | `GL_VENDOR` | driver vendor |
| 0x17c | char[64] | | `GL_VERSION` | driver version |
| 0x1bc | char[64] | | `GL_RENDERER` | hardware chipset |
| 0x1fc | char[64] | | "Unknown" | hardware name |
| 0x23c | char[64] | | `GL_VENDOR` | hardware vendor |

String offsets are confirmed by the `srGERD::getDeviceName` … `getHardwareVendor` getters
(0x10026990–0x10026a20). Note the GL aspect-ratio trap: on a modern card (unknown `GL_RENDERER`) the GL
driver reports 1, so sr.dll pads every texture to a square.

### 3.4 PixelFormat (16 bytes) and PixelFormatList

| Off | Type | Meaning |
|---|---|---|
| 0x0/0x1 | u8, u8 | red bits, red shift (index bits for an index format, luminance bits for a luminance format) |
| 0x2/0x3 | u8, u8 | green bits, shift |
| 0x4/0x5 | u8, u8 | blue bits, shift |
| 0x6/0x7 | u8, u8 | alpha bits, shift |
| 0x8 | u32 | type: 0 direct colour, 2 luminance, 3 colour index (palettised) |
| 0xc | u32 | bytes per pixel − 1 |

Shifts are bit positions in a little-endian pixel. Evidence [C]: GL's `getBufferPixelFormat` reports
R 8@0, G 8@8, B 8@16, A 8@24, type 0, size code 3, and reads the buffer as `GL_RGBA/GL_UNSIGNED_BYTE`;
`srColorSurface` pitch is `width × (code + 1)` (createNewTexture 0x10032390). Type 1 never appears.

`PixelFormatList` = { ptr `PixelFormat*`, u32 count }. GL's list @0x10006010 and its upload table
@0x10006070 (internal format, format, bytes) [C]:

| # | PixelFormat | GL upload |
|---|---|---|
| 0 | index 8 (patched), type 3 | `GL_RGB` from `GL_COLOR_INDEX` through the pixel maps, 1 byte |
| 1 | A 8@0, type 0 | `GL_ALPHA8` / `GL_ALPHA` |
| 2 | L 8, type 2 | `GL_LUMINANCE8` / `GL_LUMINANCE` |
| 3 | L 8@8, A 8@0, type 2, 2 bytes | `GL_LUMINANCE8_ALPHA8` / `GL_LUMINANCE_ALPHA` (the shifts disagree with GL's byte order; probably never chosen [I]) |
| 4 | R@0 G@8 B@16, 3 bytes | `GL_RGB8` / `GL_RGB` |
| 5 | R@0 G@8 B@16 A@24, 4 bytes | `GL_RGBA8` / `GL_RGBA` |

sr.dll converts every image to the list entry that best matches its source format
(`srPixelConvert::PixelFormat::match` in evaluateTexturePixelFormat 0x10032040) [C], so **the format list
decides what the driver has to handle.** Leave the index format out and palettised sources arrive as
RGB(A) instead [C]: evaluateTexturePixelFormat keeps the palette only when it picks a type 3 (index)
format, and `srPixelConvert::selectFuncs` has readers for type 0, 1, 2 and 3 sources, so an index image is
expanded through its palette to whatever direct format was matched. The data then arrive in the matched
format, but `Texture.format` (+0x04, 3.5) keeps describing the source; only `formatIndex` (+0x30) says
what the data are. srDD_Vulkan offers RGBA8 only and
never sees a palette (`bindPalette` is then a no-op).

### 3.5 Texture (srDD::Texture)

sr.dll embeds it at +0x2c of its own `srGERD::Texture`; layout from evaluateTextureDimensions
(0x10031eb0), evaluateTexturePixelFormat, allocTextureData (0x100321f0), createNewTexture and the GL
driver [C unless marked]:

| Off | Type | Meaning |
|---|---|---|
| 0x00 | u32 | flags (bit 0 set from a source flag; [unknown]) |
| 0x04 | PixelFormat | the **source image's** format, *not* the format of the data: evaluateTexturePixelFormat copies the source description (`Dimensions` +0xc, with its alpha flags applied) here with `convertPixelFormat`. In game it is 16-bit (565/1555/4444), 24-bit, L8, palettised or 32-bit. A driver must ignore it for the upload; GL's bindTexture (0x10002e10) never reads it |
| 0x14 | f32 | priority (GL `glPrioritizeTextures`) |
| 0x18 | u32 | last-use stamp (sr's LRU counter) |
| 0x1c | u32 | bytes of all levels, in the format at +0x30 (allocTextureData's allocation) |
| 0x20 | u32 | width of level `first` (power of two, clamped to Info min/max and aspect ratio, reduced by `setTextureReduction`) |
| 0x24 | u32 | height of level `first` |
| 0x28 | u32 | first level (0) |
| 0x2c | u32 | last level (mip chain down to the minimum size, unless the source asks for no mipmaps and Info flag 0x40 is clear) |
| 0x30 | u32 | index into the driver's `PixelFormatList`: **the format the pixel data are in**. createNewTexture wraps each level in an `srColorSurface` of the matched list format and has the texture fill it (`getMipmapData`), converting from the source on the way; GL picks its `glTexImage2D` format and type from this index alone |
| 0x34 | u32 | [unknown] (from a per-texture hint table at srGERD+0x1fc4) |
| 0x38 | ptr[12] | pixel data per level (absolute level index), in the +0x30 format; tightly packed rows, pitch = (width >> (level − first)) × bytes per pixel, height >> (level − first) rows. sr.dll does **not** clamp these to 1: the tail of a non-square chain has a 0 width or height and 0 bytes (allocTextureData 0x100321f0). Twelve levels cover 2048 down to 1, so a driver should report at most 2048 as its maximum texture size [I] |
| 0x68 | ptr | **driver handle**: sr sets 0 on creation, the driver owns it, `deleteTexture` clears it |
| 0x74 | u32 | [unknown] flag from the source (`Dimensions` flag 0x20) [I] |

Palettised textures: only when the driver lists an index format (type 3) and sr.dll matches it are the pixel
data 8-bit indices; sr.dll then keeps the `srPalette` and binds it with `bindPalette` before `bindTexture`
(changeTexture 0x10032700) [C]. The sky TGAs are palettised, so under GL they go through the index path; GL
also forces their alpha to opaque. Without an index format in the list the indices are expanded by sr.dll,
but +0x04 still says "type 3", which is what misled srDD_Vulkan's first phase-3 build into refusing almost
every texture in game (correction 2026-12-20).

### 3.6 Palette

`Palette` (srGERD+0x1f50) = { ptr colours (u32 0xAARRGGBB, i.e. bytes B, G, R, A), u32 count (≤ 256),
ptr driver handle } [C]. `setGlobalPalette(colours, count)` passes the same colour format.

### 3.7 TexParms (8 bytes, srGERD+0x1f40 + 8 × stage)

| Off | Type | Meaning |
|---|---|---|
| 0x0 | u32 | packed modes (below) |
| 0x4 | f32 | [unknown; LOD bias or anisotropy?]; −1234567.0 means "not set yet" |

Packed modes, decoded from GL 0x10003000 [C]:

| Bits | Meaning |
|---|---|
| 0–3 | [unknown] (from sr table srGERD+0x1f5c; GL and DX7 ignore it [I]) |
| 4–5 | magnification: 0 nearest, 1–3 linear |
| 6–7 | minification: 0 nearest, 1–3 linear |
| 8–9 | mipmapping: 0 none, 1 nearest mip, 2 linear between mips |
| 10–11 | wrap U: 1 clamp, else repeat |
| 12–13 | wrap V: 1 clamp, else repeat |

### 3.8 ViewPort, Scissor, ClearValues

`ViewPort` (0x20): u32 x, y (top-left origin), width, height; f64 near (+0x10), f64 far (+0x18) depth
range [C].

`Scissor` (also `flipFrame`'s rectangles) (0x10): u32 x0, y0, x1, y1; right/bottom exclusive; top-left
origin [C].

`ClearValues` (srGERD+0x1b08): f32 r, g, b, a (+0x00–0x0c); 16 bytes [unknown, probably the accumulation
clear colour] (+0x10–0x1c); f64 depth (+0x20); u32 stencil (+0x28) [C].

### 3.9 BufferCommand (0x18)

| Off | Type | Meaning |
|---|---|---|
| 0x00 | u32 | buffer: 0 colour (format = getBufferPixelFormat), 1 depth (f32) |
| 0x04 | u32 | op (below) |
| 0x08 | ptr | data: span pixels, or one value for a fill |
| 0x0c | u32 | x |
| 0x10 | u32 | y (top-left origin) |
| 0x14 | u32 | count (span length) |

Ops (GL jump table @0x100038a0) [C]: 0 begin direct access (GL: 2D ortho, blend and texturing off),
1 end (restore projection and shader), 2/6 read a horizontal/vertical span, 3/7 write, 4/8 fill with one
value, 5/9 alpha-blended write. `_lockBuffer` (0x1002a3e0) sends op 0 and `_unlockBuffer` op 1 [C].
For ops 0 and 1 sr.dll fills **only `buffer` (0) and `op`**; data, x, y and count are left as whatever was
on the stack, so a driver must not read them (they look like garbage in a log) [C].

### 3.10 srShader (u32)

From GL `setShader` 0x100025d0 and DX7 0x10009440 (blend tables built at 0x10009300 / 0x10009380) [C]:

| Bits | Meaning | GL | DX7 |
|---|---|---|---|
| 0–2 | depth compare: 0 never, 1 less, 2 equal, 3 less-equal, 4 greater, 5 not-equal, 6 greater-equal, 7 always | `glDepthFunc(0x200 + v)` | `ZFUNC = v + 1` |
| 3 | depth write | `glDepthMask` | `ZWRITEENABLE` |
| 4 | colour write (RGB; alpha is never written) | `glColorMask(c, c, c, 0)` | blend ZERO/ONE when off |
| 5–7 | destination blend: 0 zero, 1 one, 2 src colour, 3 1 − src colour, 4 src alpha, 5 1 − src alpha, 6 src colour, 7 zero | | |
| 8–9 | fog: 0 off, 1 on (fog colour), 2 on with black fog, 3 on (fog colour) | **ignored** | `FOGENABLE`, `FOGCOLOR` |
| 10–11 | stage 0 texture environment: 0 replace, 1 modulate, 2 blend/add, 3 modulate (DX7) | `GL_REPLACE`, `GL_MODULATE`, `GL_BLEND`, no call (3 keeps the previous mode) | 0: colour and alpha `SELECTARG1` (texture); 1 and 3: `MODULATE` (texture × diffuse); 2: colour `ADD` (texture + diffuse), alpha from the texture, falling back to modulate if the card cannot add. Without bit 15 the result is the diffuse colour |
| 12 | add specular colour | **ignored** | `SPECULARENABLE` |
| 13–14 | source blend: 0 zero, 1 one, 2 src alpha, 3 1 − src alpha | | |
| 15 | texturing on (stage 0) | `GL_TEXTURE_2D` | stage 0 ops |
| 16–22 | [unknown; not read by either driver] | | |
| 23 | alpha test: pass if alpha ≠ 0, or ≠ 1 when the source blend is 1 − src alpha | `glAlphaFunc(GL_NOTEQUAL, 0 or 1)` | `ALPHAFUNC = NOTEQUAL`, ref 0 or 255 |
| 24 | dither | `GL_DITHER` | `DITHERENABLE` |
| 25–28 | stage 1 colour op code (detail texture) | **ignored** | 1 `SELECTARG1` (texture), 2 `MODULATE`, 3 `ADDSMOOTH`, 4 `ADD`, 5 `SUBTRACT` (texture − current), 6 `SUBTRACT` (current − texture), 7 `BLENDTEXTUREALPHA`, 8 `BLENDCURRENTALPHA`, else `DISABLE`. Only with bit 15 set; skipped when `DISABLEDETAILTEXTURES` is set (0x10009842) |
| 29–31 | stage 1 alpha op code | **ignored** | 1 `SELECTARG1`, 2 `MODULATE`, 3 `ADDSMOOTH`, else `DISABLE` |

Blending is off when source = one and destination = zero. Default (sr.dll, GL openWindow):
`0x0100241b` = depth less-equal, depth write, colour write, no blend, modulate, dither.

### 3.11 Update (0x20, built by applyFrameStateChanges 0x100251f0)

| Off | Type | Meaning |
|---|---|---|
| 0x00 | u32 | changed: bit 0 = enable bit 0 changed [unknown], bit 1 swap interval, bit 2 gamma, bit 3 anti-alias |
| 0x04 | f32[3] | gamma r, g, b (`setGamma`) |
| 0x10 | f32 | 1.0 |
| 0x14 | u32 | swap interval (`setSwapInterval`, default 1) |
| 0x18 | u32 | anti-alias mode (`setAntiAlias`) |
| 0x1c | u32 | srGERD enable bit 0 [unknown] |

### 3.12 Statistics

Ten u32 counters, driver-defined. GL keeps them at +0x40: [6] triangles, [7] and [8] vertices. sr.dll
copies [0]–[7] into its own statistics after every flip [C].

### 3.13 VertexArrayInfo (0x6c, srGERD+0x21c4)

| Off | Type | Meaning |
|---|---|---|
| 0x00 | u32 | array mask: bit 0 position, 1 diffuse, 2 specular, 3 fog, 4 uv0, 5 uv1. **Bit 0 is not set by the game** (its geometry arrives with 0x12, diffuse + uv0) and DX7 (0x10006630) never tests it: positions are always present [C] |
| 0x04 | u32 | vertex count the arrays cover (0 if unknown) |
| 0x08 | u32 | clip state (`srFlags<e_clip>`): planes the vertices may still cross; 0x3f = all six, i.e. not pre-clipped |
| 0x0c + 4i | u32 | components of array i |
| 0x24 + 4i | u32 | type of array i: 0 unsigned byte, 1 float |
| 0x3c + 4i | u32 | stride in bytes of array i; 0 = one constant value |
| 0x54 + 4i | ptr | data of array i |

Array indices i: 0 position, 1 diffuse, 2 specular, 3 fog, 4 uv0, 5 uv1 (`e_vertexArray`). Set with
`srGERD::setDataPtr(i, components, type, stride, ptr)` @0x10021830 and `setVertexArrayMask` @0x100218f0;
sent to the driver before the next draw if anything changed [C].

---

## 4. How geometry reaches the driver

### 4.1 The draw call

`srGERD::drawElements` @0x10026520 and `drawArrays` @0x100264a0 [C]:

1. If view state is dirty: `applyViewStateChanges` → `setViewPort` and `setProjectionMatrix`.
2. If draw state is dirty: `applyDrawStateChanges` → `setFogColor`, `setShader`, texture changes
   (`bindPalette`, `bindTexture`, `setTextureParameters`), `setCullMode`, `setPolygonMode`,
   `setPolygonOffset`.
3. If the arrays changed: `setVertexArrayInfo(&info)`.
4. `dd->drawElements(prim, count, indexType, indices)` or `dd->drawArrays(prim, first, count)`.

`e_primitive` [C, from both GL jump tables and the triangle counters]: 0 points, 1 line strip, 2 lines,
3 triangle strip, 4 triangle fan, 5 triangle list. `e_indexType`: 0 u8, 1 u16, 2 u32.

### 4.2 Coordinate space

- **Positions are float4 (x, y, z, w) in eye space**; the driver applies the projection matrix [C: GL
  loads it as `GL_PROJECTION` with identity modelview (beginFrame 0x10002400); DX7 multiplies positions by
  it at 0x100046e0 and following, reading the position pointer and stride from its copy of
  `VertexArrayInfo`].
- The projection is OpenGL-style: clip z from −w to w, NDC y up (GL uses it unchanged; DX7 converts it
  with the viewport scale and offset it computes in setViewPort 0x100071b0, with a half-pixel offset and
  a guard band) [C for GL, I for the DX7 details].
- sr.dll pre-scales the projection matrix by a constant in some cases (applyViewStateChanges); a uniform
  scale of a homogeneous matrix does not change the result [C].
- Clip-space interpolation gives perspective-correct colour and UVs for free; GL asks for
  `GL_PERSPECTIVE_CORRECTION_HINT = GL_NICEST`.

### 4.3 The Renderer path (meshes)

Most geometry (sr's own models, `HMG_3DE`, `SR_UIT`) goes through
`srGERD::Renderer::render(TriInput)` @0x10030300 [C]:

1. Transform positions by the TriInput matrix into a float4 array (0x1002f320, through the srVP vector
   processor), compute clip codes, cull and clip triangles (0x100301d0); clipped vertices get
   interpolated colours, UVs and fog.
2. Batch by texture and shader, optionally depth-sort (transparent batches are drawn at
   `flushRenderers`, i.e. in `endFrame` and `flipFrame`).
3. Set the arrays (0x1002fd30) and draw (0x1002f690, 0x1002f880):
   - position: 4 floats, stride 16;
   - diffuse: 4 floats RGBA, stride 16 (if lit/coloured);
   - specular: 3 or 4 floats, stride 16; when there is fog its 4th float is the **fog factor**, exposed as
     array 3 (1 float, stride 16, pointer = specular + 12);
   - uv0, uv1: 2 floats, stride 8;
   - `drawElements(5, 3 × triangles, 2, indices)`: triangle lists with u32 indices, in batches capped
     at 0x200 (0x1002fb8c) [I: that the cap counts triangles].

The fog factor convention (1 = no fog, 0 = full fog colour) is D3D's vertex fog through specular alpha,
which DX7 uses [I].

### 4.4 Draw order inside a frame

`flushRenderers` @0x10023bd0 runs the immediate renderers, then the sorted list, then waits for any
renderer still marked busy and resets them (0x100300a0) [C]. `allocVertexArray` calls the driver's
`fence` before sr.dll reuses vertex memory [C]: **the arrays are only valid during the draw call**, so a
driver must copy them (GL does, inside `glDrawElements`).

### 4.5 Direct draws (no sr clipping)

`Supreme_Game.dll` imports `srGERD::drawElements` (27 call sites) and `setDataPtr`, and `HMG_3DE.dll`
imports `drawElements` (2 call sites) [C]. These callers fill `VertexArrayInfo` themselves, set clip
state 0x3f and draw without sr's clipper, so **the driver must clip** (any GPU does). Examples [C]:

| Site | What | Arrays |
|---|---|---|
| `Supreme_Game.dll` 0x1000a040–0x1000a0f3 | morphing mesh (`Morph_Data`) | position float4/16, uv0 float2/8, diffuse 4 × ubyte/4; triangle list, u32 |
| `Supreme_Game.dll` 0x1003da12–0x1003da7b | a two-triangle quad | position float4/16, diffuse float4/16, uv0 float2/8; `drawElements(5, 6, 2, …)` |
| `Supreme_Game.dll` 0x10113da0 (`Dust_Model`, vtable 0x1016d4d0) | snow dust particles | position float4/16, uv0 float2/8, **diffuse ubyte with stride 0 (one colour)**; loads its own projection matrix |

The `Dust_Model` case is exactly the one the GL bugs break (constant colour with `glColor4b`, and
constant UVs because GL tests the colour stride) [C for the code, I for the visible effect].

### 4.6 State per draw

All state reaches the driver through slots 17–22 and 36–42 before the draw, never inside it. The
shader word, the two texture bindings and the texture parameters change per batch; viewport and
projection per camera/scene (the game draws 8 layered scenes per frame, see architecture.md) [C].

---

## 5. Call order

**Startup** [C]

1. `loadDevice` (1.2): exports, `srDDConfigureDriver`, `srDDGetDeviceCount`, `srDDInitDevice`,
   `srDDGetDeviceName`, then `getDriverInfo` (32) from the srGERD constructor.
2. `createContext(hwnd)` (30), then `getInfo` (1), `getTextureFormats` (3), `getWindowList` (2),
   `setGlobalPalette` (27), `resetStatistics` (5).
3. `openWindow`: sr `closeWindow` first if open (below), then `openWindow` (8); sr resets the shader word
   (`0x0100241b`) and the texture parameters (`{0x1a1, −1234567.0}`), creates its renderers and, with
   enable flag 0x40, clears and flips once per back buffer (`setClearValues` 19, `clearBuffers` 14,
   `flushFrame` 12, `flipFrame` 13).

**Each frame** [C]

1. `beginFrame`: a pending flip first when auto-flip is on; `update` (16) if frame state changed; then
   `beginFrame` (10).
2. `clear`: `setViewPort`/`setProjectionMatrix` if dirty, `setClearValues` (19), `clearBuffers` (14).
3. Draws (4.1), repeated per scene/camera with new viewport and projection. In races one of them is
   `Dazzle_Model`, which locks the buffer: `flushFrame` ×2, `bufferOp` 0, `getBufferPixelFormat`, one
   `bufferOp` 2 per probe on screen (often none), `bufferOp` 1 ([framebuffer-lock.md](framebuffer-lock.md)).
4. `endFrame`: `flushRenderers` (sorted draws), then `endFrame` (11).
5. `flipFrame`: `flush` → `flushFrame` (12), `flipFrame` (13), then `getStatistics` (4).

**Mode change / close** [C] (`srGERD::closeWindow` @0x10024780): `flush`, `deleteRenderers`, `unlockBuffer`,
`invalidateResidentTextures` (`deleteTexture` 24 for each), `invalidatePalette` (`deletePalette` 29),
`closeTexCache`, then `closeWindow` (9), then sr's `resetStatistics` and `accumRelease`.
A new `openWindow` (8) follows; textures are uploaded again on their next `bindTexture`.
`deleteContext` (31) on shutdown. `srGERD::deleteContext` (0x10023410) runs its own `closeWindow` first, so
the driver always sees `closeWindow` before `deleteContext`, even though HMG_3DE's `Open_Display` calls
`deleteContext` before `closeWindow` on a device it reuses [C].

**Window closed from outside** [C]. Supreme.exe has no quit handling: its window procedure (0x401060)
answers `WM_DESTROY` with `PostQuitMessage(0)`, `WM_ACTIVATE` is an empty stub, `WM_ACTIVATEAPP` goes to
`Send_Message_To_SR` (extCommand 0xF01, 2.3), and Esc in `WM_KEYDOWN` clears a flag (0x4888a8) nothing
reads. The message pump (0x455920) skips a `GetMessage` result of 0, so `WM_QUIT` is ignored. After the
window is destroyed the game loop keeps running (music too), and sr.dll's `beginFrame` returns 6 once
`srWindow::isWindow` fails, so the driver is simply not called again: the process does not end. Under
DX7, dxwrapper releases its device when the window goes, which probably ends the game less gracefully.
With the Vulkan renderer Supreme.asi subclasses the window (class "Supreme", created at 0x4019c2) and ends
the process on `WM_CLOSE`. `isBusy` (7) is never called; GL and DX7 return 1.

---

## 6. Who else calls in

| Caller | What | Evidence |
|---|---|---|
| `HMG_3DE.dll` | calls `srDDGetDeviceCount`, `srDDGetDriverName`, `srDDConfigureDriver`, `srDDGetDeviceName` directly (card listing) | 0x1000a920, 0x1000ac10 [C] |
| `HMG_3DE.dll` | special-cases the name `"OpenGL"` with a fixed mode list | 0x1000af60 [C] |
| `Supreme_Game.dll`, `HMG_3DE.dll` | call `srGERD::drawElements` / `setDataPtr` directly (still through sr.dll) | 4.5 [C] |
| `Supreme_Game.dll`, `HMG_3DE.dll` | call `srGERD::lockBuffer` / `unlockBuffer` (→ `bufferOp` 0/1/2): the flare occlusion test every race frame (Supreme_Game 0x1003c0f0) and the flag-gated screenshot/video grab (`Engine::Buffer`, HMG_3DE 0x10013dd0) | [framebuffer-lock.md](framebuffer-lock.md) [C] |
| `sr.dll` `srDebugDD` | wraps the device for call counting | 0x10024fa2 [C] |
| `Supreme.asi` (this repo) | hooks sr.dll's `LoadLibraryA/ExA` and `GetProcAddress` to refuse other drivers and log `srDDGetDeviceCount` / `srDDInitDevice` | `supreme-asi/src/renderer.cpp` |

No other module imports from an `srDD_*.dll`, and only sr.dll holds the device pointer
(`srGERD::getDD` is private) [C].

---

## 7. What a Vulkan driver needs

### 7.1 Shape

- A 32-bit (x86) DLL named `srDD_Vulkan.dll` in `<GAME_DIR>`, built with MSVC or clang-cl (thiscall and
  the vtable layout must match MSVC), static CRT like the rest of the repo.
- Six `extern "C" __cdecl` exports (1.3); `srDDGetDriverName` returns `"Vulkan"`; one device.
- One class with the 43 virtual methods in the order of 2.2, the destructor first.
- The 32-bit Vulkan loader (`vulkan-1.dll` in SysWOW64) ships with current drivers; dxwrapper is not
  involved (`ddraw.dll` is only loaded by the DirectX drivers; the `dinput.dll` stub still loads
  `Supreme.asi`).

### 7.2 Phases

1. **Clear and flip.** Exports, `getDriverInfo`, `createContext` (`VkSurfaceKHR` from the HWND, device,
   no swapchain yet), `getInfo` (max size ≥ the game's resolution), `getWindowList` (must contain the
   `rd_config.txt` resolution at its depth, or HMG_3DE falls back to the first entry, see 1.1), `getTextureFormats` (RGBA8 only is enough to
   start), `openWindow` (swapchain; fullscreen as borderless or with `ChangeDisplaySettings`),
   `setClearValues`/`clearBuffers`, `beginFrame`/`endFrame`/`flipFrame` (present), `closeWindow`,
   `deleteContext`. Everything else as no-ops. The game should run with a cleared screen.
2. **Untextured geometry.** `setVertexArrayInfo` + `drawElements`/`drawArrays`: copy the arrays into a
   per-frame ring buffer (expand ubyte colours and stride-0 constants), one vertex shader doing
   `P · pos`, depth test, `setViewPort`, `setProjectionMatrix`, `setCullMode`, `setScissor`.
3. **Textures.** `bindTexture` uploads all levels on first bind (handle in `+0x68`), `texSubImage`,
   `deleteTexture`, `setTextureParameters` (samplers), env modes 0–3, blending, alpha test (discard).
4. **The full state set.** Fog (factor in specular.w, colour from `setFogColor`, mode bits 8–9), specular
   add, the second texture stage (bits 25–31; detail textures), polygon mode and offset, `update` (vsync,
   gamma in a final pass), `bufferOp` reads (the per-frame flare occlusion test in races, and
   screenshots; see framebuffer-lock.md), statistics.

### 7.3 Traps

- **Projection is in the driver** and GL-style: remap z to 0…w (`z' = (z + w)/2`) or use
  `VK_EXT_depth_clip_control`; flip y with a negative viewport height; viewport and scissor rectangles are
  top-left based. Front faces are clockwise in GL terms; with a negative-height viewport Vulkan keeps GL's
  winding, so use `VK_FRONT_FACE_CLOCKWISE` [C: the srDD_Vulkan harness checks both cull modes].
- **The matrix is row-major** in memory with column vectors (GL transposes before `glLoadMatrixf`).
- **Client arrays die after the call** (4.4). Copy, never keep pointers. `fence` must mean "done reading".
- **Upload in `bindTexture`**: with Info flag 0x20 sr.dll may free its CPU copy right after the bind.
  The data are in the list entry at `formatIndex` (+0x30); `Texture.format` (+0x04) is the *source* format
  and must not be used to read the pixels (3.5). Level sizes can reach 0 on one side.
  Advertise only what you can upload; without an index format sr.dll converts palettised images
  (the sky) itself [C], which avoids the palette path entirely. If you do offer it, expand indices with
  the palette bound just before.
- **Report a real aspect ratio** (Info +0x34) and texture size, or sr.dll pads textures to squares.
- **The driver owns fullscreen** (2.3, openWindow). Restore the mode and window style in `closeWindow`.
  The mode index in `OpenInfo` points into your own list; −1 is windowed.
- **Display_Config path**: HMG_3DE loads the driver and calls `createContext` on its own window just to
  list modes (0x1000af60), and calls `srDDConfigureDriver` with the DirectX option string. Both must be
  harmless.
- **Alpha is never written** (colour mask), so destination alpha is free; blend factors only use source
  colour and source alpha.
- **State is one word**: cache pipelines by (shader word without bits 16–22, array mask and types,
  primitive class, cull, polygon mode, depth-bias on/off), or use extended dynamic state.
- **Threading**: sr.dll takes its own critical section around driver calls and `flushRenderers` yields
  while renderers are busy (`srThread::yield`); one thread at a time can be assumed [I].
- **Fog was never visible under OpenGL**, and the stock look is DX7's: use DX7 (3.10) as the reference.
- **The game is not DPI aware** (nothing in Supreme.exe or dxwrapper.ini, `ConfigureDpiAwareness = 0`,
  sets it; a Windows compatibility setting such as the AppCompat `HIGHDPIAWARE` flag can). On a scaled desktop Windows virtualises its coordinates: on a 3840×2160 monitor at 125 % the
  monitor rectangle and the window's client area read as 3072×1728, so a borderless swapchain is created at
  that size and DWM stretches it to the panel [C: seen with the srDD_Vulkan harness, which is DPI-unaware too].
  The window exists before sr.dll loads the driver, so the driver cannot fix this for that window; it needs
  per-monitor DPI awareness set at process start or a manifest. Supreme.asi now does this when the Vulkan
  renderer is pinned (`supreme-asi/src/vulkan_window.cpp`), and leaves a process that is already aware alone.

### 7.4 Selecting it

- `rd_config.txt`: `api_name = "Vulkan";` and `card_id = 0;`. sr.dll then loads `srDD_Vulkan.dll`.
- Done (`srdd/`: the shared core and the Vulkan back end, phases 1–3, and the `supreme-asi` change below).
  The driver's own settings (#41: MSAA, anisotropic filtering, vsync, overlay, wireframe, foreground,
  hotkeys) are read by the driver from `[Renderer]` in `Supreme.ini`; see `srdd/README.md`, Settings.
- `supreme-asi/src/renderer.cpp` pins the renderer: `kDrivers` lists the five shipped drivers and
  `canonicalName` returns "" for anything else, so before that change `[Display] Renderer = Vulkan` logs a warning and
  falls back to DirectX7, and the `LoadLibrary` hook would refuse `srDD_Vulkan.dll` whenever another driver
  is pinned. To support it: add `"Vulkan"` to `kDrivers`, return `"0"` from `defaultCard("Vulkan")`, and
  update the `--renderer` help text (`supreme-asi/src/cmdline.cpp`) and the `[Display] Renderer` comment
  in `supreme-asi/Supreme.ini`. The file redirect then overrides `api_name`/`card_id` per launch as it
  does for the other drivers. `createDefaultRdConfig` can stay on DirectX7.

---

## 8. Confidence

**Confirmed in code**
- The export list, the load sequence, the version check, the `DD_<NAME>` config hand-off and HMG_3DE's
  option strings (1.1–1.3).
- The 43 slots, their order, names and argument types (srDebugDD exports), the GL and DX7 addresses, and
  which srGERD function calls each slot (2.2), except the three "none found".
- OpenInfo, OpenResult, WindowInfo, DriverInfo, the Info fields marked with a meaning, PixelFormat,
  Texture fields 0x04–0x38 and 0x68, Palette, TexParms bits 4–13, ViewPort, Scissor, ClearValues colour,
  depth and stencil, BufferCommand and the GL ops, Update, VertexArrayInfo.
- The shader word bits as both drivers decode them (3.10), the blend tables, the alpha-test rule, DX7's
  stage 0 and stage 1 ops.
- That a driver without an index format gets palettised images converted to RGB(A) by sr.dll (3.4).
- extCommand 0xF01 / 0xF00 (2.3), the shutdown path when the window is closed (5).
- Primitive and index type enums; eye-space float4 positions with the projection applied in the driver;
  the Renderer path's array formats; the direct-draw callers and their formats; the GL bugs.
- Call order at startup, per frame and on close.

**Inferred**
- `texImage`, `preBindTexture` and `isBusy` are never called (heuristic scan of indirect calls).
- Info fields marked [I] or [unknown], Texture +0x00, +0x34, +0x74, TexParms bits 0–3 and the float,
  shader bits 16–22, the meaning of Update bit 0 and +0x1c, the Statistics layout beyond GL's use.
- The fog factor convention (D3D style) and that the game's fog reaches the driver as that factor.
- That a new driver appears in Display_Config without further work.
- The visible effect of the GL constant-colour bugs on the dust particles.
- `srDD_Software2.dll` and `srDD_Glide3x.dll` were not analysed beyond their exports and Software2's MMX
  check; `srDD_DirectX6.dll` was not opened.

## Tools

`tools/disasm.py`, `tools/xrefs.py`, `tools/rtti.py`, `tools/iat_xrefs.py` and `tools/pestrings.py` cover
everything above that is not Ghidra output. The vtables were read as arrays of code pointers starting
at the address `srDDInitDevice`'s constructor stores (GL 0x100051f0, DX7 0x1001162c, srDebugDD
0x1007f1b0).
