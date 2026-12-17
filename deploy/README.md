# Deploying to a game folder

Files that end up next to `Supreme.exe` (nothing of the game's own is replaced):

| File | From | Purpose |
|---|---|---|
| `dinput.dll` | dxwrapper `bin/Release/stub.dll` | Loads dxwrapper (and with it `Supreme.asi`) at process start, before the game initialises DirectInput. |
| `ddraw.dll` | dxwrapper `bin/Release/stub.dll` | Routes the game's DirectX 7 rendering through dxwrapper. |
| `dxwrapper.dll` | dxwrapper `bin/Release/dxwrapper.dll` | DirectX 7 -> Direct3D 9 conversion, ASI plugin loader. |
| `dxwrapper.ini` | `deploy/dxwrapper.ini` | dxwrapper settings (see below). |
| `Supreme.asi` | `supreme-asi/build/Release/Supreme.asi` | Our fixes. |
| `Supreme.ini` | `supreme-asi/Supreme.ini` | Settings for `Supreme.asi`. |

`deploy.ps1 -GameDir <path>` copies all of these; existing `.ini` files are kept unless `-Force` is given.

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
