# Changelog

What changes for players, newest first. A release takes its notes from the section with its version.

## 0.1.0

The first public release. Absolute Supreme makes Supreme Snowboarding (1999) run well on a modern PC without
changing any of the game's own files. You need your own copy of the game, updated to 1.035.

### What it does
- The game starts: the crash at start-up on PCs with many USB devices is fixed.
- Any resolution up to 4K, with anti-aliasing, sharp textures into the distance and no tearing.
- Races fill a widescreen monitor by showing more at the sides.
- Our own renderers: Vulkan and Direct3D 9, with an FPS counter (F9) and screenshots (F12).
- A gamepad works in the menus as well as in races.
- No CD needed once a few files are copied off your disc.
- Replays: every finished run is saved, F6 saves at any time, F7 or `--replay last` shows the newest.
- Straight onto a track with `--play`, and repeatable benchmarks with `--benchmark`.
- Fixes for mistakes in the shipped game, such as tracks that load another track's shadows.
- Runs on Linux and macOS under Wine or CrossOver.

### Known issues
- Instant play (`--play`) can crash when it goes back to the menus. This is a bug in the game's developer mode;
  normal play is not affected.
- Alt+F4 does not close the game (it never did). Quit from the menu.
- Linux and macOS were tested with an earlier version; the new `dinput.dll` has not been run under Wine yet.
- The intro movie is not shown: Windows no longer plays its video format.
