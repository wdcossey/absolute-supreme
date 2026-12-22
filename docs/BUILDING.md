# Building Absolute Supreme

Everything is 32-bit Windows code (the game is), built with Visual Studio and CMake. Every binary links
the C runtime statically, so players need no Visual C++ redistributable.

Requirements: Visual Studio 2026 (or 2022) with the C++ desktop workload, and CMake 3.25+.

## Supreme.asi (the fixes)

```
cd supreme-asi
cmake -S . -B build -G "Visual Studio 18 2026" -A Win32 -DSUPREME_GAME_DIR="<GAME_DIR>"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
`SUPREME_GAME_DIR` is optional. With it, every build copies `Supreme.asi` into the game folder (and
`Supreme.ini` if there isn't one yet). The game must not be running, or the copy fails.

## dxwrapper

dxwrapper is built from its own repository. Clone it into a `dxwrapper` folder at the root of this
repository and build its Win32 Release configuration. `deploy\deploy.ps1` picks up
`dxwrapper\bin\Release\stub.dll` and `dxwrapper.dll` from there (or pass `-DxWrapperBin <folder>`).
CI builds it at the commit pinned in `.github/workflows/ci.yml` (`DXWRAPPER_REF`).

## srDD_Vulkan.dll and srDD_D3D9.dll (renderers), srVP_Modern.dll (geometry pipeline)

```
cmake -S srdd -B srdd/build -G "Visual Studio 18 2026" -A Win32
cmake --build srdd/build --config Release
ctest --test-dir srdd/build -C Release

cmake -S srvp -B srvp/build -G "Visual Studio 18 2026" -A Win32 -DSRVP_REFERENCE_DIR="<GAME_DIR>"
cmake --build srvp/build --config Release
ctest --test-dir srvp/build -C Release
```
The srvp tests compare our pipeline with the game's original `srVP_*.dll`. They are skipped when
`SRVP_REFERENCE_DIR` doesn't point at a game folder. See [srdd/README.md](../srdd/README.md) and
[srvp/README.md](../srvp/README.md).

## Setting up a game folder

```powershell
deploy\deploy.ps1 -GameDir "<GAME_DIR>"
```
This copies `dinput.dll`, `ddraw.dll` (both the dxwrapper stub), `dxwrapper.dll`, `dxwrapper.ini`,
`Supreme.asi` and `Supreme.ini`. Existing `.ini` files are kept unless you add `-Force`. What each
file does: [deploy/README.md](../deploy/README.md).

## The player zip

`deploy\package.ps1 [-Version <label>] [-Installer]` builds the zip in `build\package` from the same
files, plus `srDD_Vulkan.dll`, `srDD_D3D9.dll` and `srVP_Modern.dll` (build `srdd` and `srvp` first). It fails if any
binary imports a Visual C++, UCRT or D3DX runtime (`deploy\check-imports.ps1`). With `-Installer` it
also builds `absolute-supreme-<label>-setup.exe` from the same files with
[Inno Setup 6](https://jrsoftware.org/isinfo.php) (`deploy\installer\absolute-supreme.iss`): it installs
into an existing game folder (checks for `Supreme.exe`), lets the player tick the renderers and
`srVP_Modern.dll` (and switch to Vulkan), keeps an existing `Supreme.ini` / `dxwrapper.ini`, and its
uninstaller removes only what it added.

## CI and releases

`.github/workflows/ci.yml` runs on every push to `main` and on pull requests:
- it builds dxwrapper at `DXWRAPPER_REF` (cached), then `Supreme.asi`, `srDD_Vulkan.dll`,
  `srDD_D3D9.dll` and `srVP_Modern.dll`, all with warnings as errors;
- it runs their tests (GPU and game-file tests report "Skipped" on the runners);
- it uploads the player zip and the installer as artifacts (`absolute-supreme-ci-<commit>`,
  `absolute-supreme-ci-<commit>-setup`).

Pushing a `v*` tag also makes a GitHub release with the zip, the installer and `SHA256SUMS.txt`. Its notes are the
version's section in [CHANGELOG.md](../CHANGELOG.md) (`deploy/release-notes.sh`): rename "Unreleased" to the version
first. `v0.x` tags are marked as pre-releases; a tag with a suffix (`v0.1.0-rc1`) becomes a draft, for a dry run.

The logs name the build in their first line (`==== Supreme.asi <tag or ci-commit> loaded`, and the same in
`srDD_*.log` and `srVP_Modern.log`), and so do the files' properties in Explorer (Details). Local builds say
`dev-<commit>`, with `-dirty` if files were changed. `Supreme.log` also lists the version of every file of ours in
the game folder (`version:` lines). This comes from `cmake/Version.cmake`; a new DLL needs a
`supreme_version_resource` line.
