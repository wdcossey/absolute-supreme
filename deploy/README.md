# Deploying to a game folder

Files that end up next to `Supreme.exe` (nothing of the game's own is replaced):

| File | From | Purpose |
|---|---|---|
| `dinput.dll` | `loader/build/Release/dinput.dll` | Loads `Supreme.asi` at process start, before the game initialises DirectInput, and passes DirectInput on to Windows ([loader](../loader/README.md)). |
| `Supreme.asi` | `supreme-asi/build/Release/Supreme.asi` | Our fixes. |
| `Supreme.ini` | `supreme-asi/Supreme.ini` | Settings for `Supreme.asi` and the renderers. |
| `srDD_Vulkan.dll` | `srdd/build/Release` | The default renderer. |
| `srDD_D3D9.dll` | `srdd/build/Release` | The renderer used where Vulkan does not work, or with `Renderer = D3D9`. |
| `srVP_Modern.dll` | `srvp/build/Release` | Faster geometry code; the game picks it up by itself. |

`deploy.ps1 -GameDir <path>` copies all of these; an existing `Supreme.ini` is kept unless `-Force` is given.

## Which renderer runs

`[Display] Renderer` in `Supreme.ini` (default `Vulkan`). At start-up `Supreme.asi` creates a Vulkan context on
a hidden window; if that fails, or `srDD_Vulkan.dll` is missing, it uses `D3D9`, and if that fails too, the
game's own `DirectX7`. `Supreme.log` says which one was used and why. A renderer given with `--renderer` is
used as it is, without a fallback.

The game's own `DirectX7` now runs on Windows' own DirectDraw: exclusive fullscreen, no anti-aliasing.

## Updating a folder that had dxwrapper

Before December 2026 the package included dxwrapper ([archive/dxwrapper](../archive/dxwrapper/README.md)).

- The new `dinput.dll` replaces dxwrapper's. `ddraw.dll`, `dxwrapper.dll` and `dxwrapper.ini` are not used any
  more. `deploy.ps1` moves them to `_dxwrapper_old`; the installer deletes the two DLLs.
- An existing `Supreme.ini` still says `Renderer = DirectX7`, the old default. The installer changes it to
  `Vulkan`; after `deploy.ps1` or the zip, change it yourself.
