# srVP_Modern.dll: the vertex pipeline in SSE2

sr.dll, the game's renderer layer, does its vertex maths through a *vertex pipeline*: a DLL with
about 160 small array routines (transform points by a matrix, plane distances, clip flags, colour
conversion...). The game ships nine of them, one per 1999 CPU: `srVP_486` ... `srVP_PentiumII`,
`srVP_AMD3DNow`, `srVP_KNI` (SSE). sr.dll loads every `srVP_*.dll` next to it
(`srVectorProcessor::loadBest`) and uses the one with the highest priority whose
`srInitVectorProcessor` accepts the CPU. On every current CPU that is `srVP_PentiumII` (x87 + MMX):
`srVP_KNI` only accepts the original Pentium III.

x87 is slow under Rosetta (Apple silicon). Profiled under CrossOver on an M-series Mac, `srVP_PentiumII`
was half of the game thread's time (#46). On Windows it is a few percent.

`srVP_Modern.dll` is a new pipeline written in C++ with SSE2, with priority 100 (above every original),
so sr.dll picks it by itself: drop it next to `Supreme.exe` and it is used, with any renderer. No hooks
and no change to the game's files.

## How it works

- `include/srvp/interface.hpp`: the interface, a C++ class with the same vtable as the originals
  (MSVC x86 `__thiscall`, callee pops). It was generated from the method names sr.dll's own debug
  wrapper (`srDebugVP`) logs, one per slot, and every slot's argument size was checked against the
  `ret N` of the originals. The names are hints only: some don't match the code (slot 114's
  "constant" is an array; the debug wrapper swaps two slot labels). The code of `srVP_Generic.dll`
  (the plain C original) is the spec.
- `src/modern.cpp`: the implementation. Slots it does not implement are forwarded to the best
  original pipeline that accepts the CPU (`ForwardingVP`), so it can be used while incomplete.
  `srVP_Modern.log` says how many slots are native.
- `tests/vp_harness.cpp`: calls every native slot of srVP_Modern and of an original with the same
  random input (several element counts and seeds) and compares every output buffer, the bytes after
  each buffer and the return value. Floats must agree within 2e-5 relative against `srVP_Generic`;
  `srVP_PentiumII` uses approximations (1/sqrt), so that comparison uses 1e-3.

Things the originals do that srVP_Modern doesn't copy: `srVP_PentiumII` and `srVP_x86` write past the
end of the output (or crash) when called with zero elements, because their loops run once before
testing the count.

## Build and test

```
cmake -S srvp -B srvp/build -G "Visual Studio 18 2026" -A Win32 -DSRVP_REFERENCE_DIR=<GAME_DIR>
cmake --build srvp/build --config Release
ctest --test-dir srvp/build -C Release
```

Without `SRVP_REFERENCE_DIR` (CI: no game files) the comparison tests report "Skipped". The harness
by hand:

```
srvp_harness --dll srVP_Modern.dll --ref <GAME_DIR>\srVP_Generic.dll -v
srvp_harness --dll srVP_Modern.dll --ref <GAME_DIR>\srVP_PentiumII.dll --tol 1e-3
# the originals against each other (forward to PentiumII, compare with Generic):
srvp_harness --dll srVP_Modern.dll --ref <GAME_DIR>\srVP_Generic.dll --inner <GAME_DIR>\srVP_PentiumII.dll --all --min-n 1 --tol 1e-3
```

## Environment variables

| Variable | Effect |
|---|---|
| `SRVP_MODERN=0` | srVP_Modern reports priority -1, sr.dll skips it (A/B tests without deleting the file) |
| `SRVP_STATS=1` | counts the calls per slot; the counts go to `srVP_Modern.log` when the game exits |
| `SRVP_INNER=<path>` | the original pipeline used for forwarded slots (the harness sets it) |
