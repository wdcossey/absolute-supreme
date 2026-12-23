# Archived: running the game's DirectX 7 renderer through dxwrapper

Until December 2026 Absolute Supreme used **[dxwrapper](https://github.com/elishacloud/dxwrapper) by Elisha
Riedlinger** for two things: loading `Supreme.asi` at process start, and turning the game's DirectX 7 into
Direct3D 9. It is what first made the game run at 4K on a modern PC, and this project would not have got going
without it. Thank you!

It is no longer needed: our own [loader](../../loader/README.md) starts `Supreme.asi`, and our own
[renderers](../../srdd/README.md) (Vulkan, Direct3D 9) draw the game without DirectX 7 (#40). This folder keeps
our side of the old setup. **Nothing here is built, tested or shipped any more.**

| File | What |
|---|---|
| `dxwrapper.ini` | the settings we shipped |
| `dxwrapper-License.txt` | dxwrapper's licence (zlib) and those of its third-party parts, from the version below |

dxwrapper's source was never part of this repository; it was built unmodified from its own, at commit
`9d47db9a81e09110eeb4c3f93667b512033f19d1`:

```
git clone --recursive https://github.com/elishacloud/dxwrapper
git -C dxwrapper checkout 9d47db9a81e09110eeb4c3f93667b512033f19d1
git -C dxwrapper submodule update --init --recursive
msbuild dxwrapper\dxwrapper.sln /m /p:Configuration=Release /p:Platform=Win32
```

## Using it anyway

To run the DirectX 7 renderer this way, add these next to `Supreme.exe` and set `Renderer = DirectX7` in
`Supreme.ini`. Leave our `dinput.dll` as it is: `ddraw.dll` alone brings dxwrapper in when the renderer starts.
(The old setup used the stub for both; this combination has not been tried.)

| File | From |
|---|---|
| `ddraw.dll` | `bin\Release\stub.dll` |
| `dxwrapper.dll` | `bin\Release\dxwrapper.dll` |
| `dxwrapper.ini` | this folder |

## dxwrapper.ini: what differs from dxwrapper's defaults

| Setting | Value | Why |
|---|---|---|
| `[Compatibility] Dd7to9` | `1` | Convert DirectDraw/Direct3D 7 to Direct3D 9. |
| `[Dd7to9] DdrawUseNativeResolution` | `1` | Render at the desktop resolution; the game's mode changes don't switch the monitor's mode. |
| `[d3d9] EnableVSync` | `1` | Vsync. |
| `[d3d9] AntiAliasing` | `8` | Multisample anti-aliasing (dxwrapper uses the highest level up to 8 the GPU supports). Smooths cables, towers and the rider's outline. |
| `[d3d9] AnisotropicFiltering` | `16` | Sharper textures at shallow angles (the slope ahead). |
| `[Plugins] LoadPlugins` | `1` | Load `Supreme.asi` from the game folder. |
| `[General] ExcludeProcess` | `Display_Config.exe` | The original Startup Options dialog takes exclusive fullscreen on its own window while probing devices; under dxwrapper that becomes a full-screen D3D9 window. Excluded, it runs on native DirectDraw. Its `card_id` values still match the game (they are the engine's own device ids; hardware T&L = 3 both ways). |

## Display modes

The game's DirectX 7 renderer always asks for exclusive fullscreen, so the display mode is chosen in
`dxwrapper.ini` (dxwrapper reads it before `Supreme.asi` loads, so it can't be a command-line flag).

| Mode | `[Dd7to9] DdrawUseNativeResolution` | `[d3d9] EnableWindowMode` | `WindowModeBorder` | `FullscreenWindowMode` |
|---|---|---|---|---|
| Exclusive fullscreen (default) | `1` | `0` | `0` | `0` |
| Borderless fullscreen | `1` | `1` | `0` | `1` |
| Windowed | `0` | `1` | `1` | `0` |

- Borderless renders at the desktop resolution in a popup window covering the screen, so Alt+Tab is instant.
- Windowed uses the game's own resolution (`rd_config.txt`, or `--res 1920x1080` for one launch). With
  `DdrawUseNativeResolution = 1` the window would be desktop-sized. dxwrapper puts the window at the
  top-left with its title bar off-screen; set `SetInitialWindowPosition = 1` with
  `InitialWindowPositionLeft` / `InitialWindowPositionTop` to place it.
