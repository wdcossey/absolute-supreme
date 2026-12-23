# The loader: `dinput.dll`

A small `dinput.dll` that goes next to `Supreme.exe`. It does two things:

1. **Loads `Supreme.asi`** (the fixes) from the same folder while the process starts. The game's
   `HMG_Cetsup_DI.dll` imports `DINPUT.dll` statically, so Windows loads this file before `Supreme.exe`'s C
   runtime reads the command line and before the game creates DirectInput. The start-up crash fix and the
   command-line options need to be in place by then.
2. **Passes DirectInput on** to Windows' own `dinput.dll`, loaded from the system folder on the first call.

It has no settings, and it does not touch graphics. If `Supreme.asi` can't be loaded the game still starts,
without the fixes, and `Supreme-loader.log` in the game folder says why.

Under Wine, `dinput` must be set to "native, builtin" ([deploy/WINE.md](../deploy/WINE.md)).

It replaces [dxwrapper](https://github.com/elishacloud/dxwrapper) by Elisha Riedlinger, which loaded
`Supreme.asi` until 2026-12 ([archive/dxwrapper](../archive/dxwrapper/README.md)). No dxwrapper code is used.

```
cmake -S loader -B loader/build -G "Visual Studio 18 2026" -A Win32
cmake --build loader/build --config Release
ctest --test-dir loader/build -C Release --output-on-failure
```
