#pragma once
#include <string>

#include "cmdline.hpp"

namespace supreme::benchmark {

// --benchmark (GitHub issue #55): the game's benchmark mode (benchmark_mode = 1) rides live for a
// while, then replays what each rider recorded in memory, so every run differs. With --benchmark REPLAY
// the replayed run is a replay file instead (a top-five Replay_N.dat, a track's guide.dat, or any
// saved replay), the same frames every time.

// Resolves the replay file once instant play has settled the track (after play::prepare) and
// checks it exists; warns and falls back to a live benchmark if it does not.
void prepare(const std::wstring& gameDir, LaunchOptions& options);

// Hooks the benchmark's ghost creation so the replayed rider plays the file, and shortens the
// live part. Supreme_Game.dll must be loaded; checks its bytes first.
void install(const LaunchOptions& options);

// The game ends a benchmark by writing benchmark.txt and opening it (ShellExecuteA "open", from
// Supreme_Game.dll) and staying in the race. This keeps a copy named benchmark-YYYYMMDD-HHMMSS.txt
// and, unless openViewer, ends the game instead of opening the viewer. Installed always (it does
// nothing outside benchmark mode).
void installOutput(const std::wstring& gameDir, bool openViewer);

// With --benchmark: restarting the race while it measures ends the game without a result (exit code 1),
// instead of measuring a mix of riding and replay (#68). Not when openViewer: that is the original way.
void installRestartGuard(const LaunchOptions& options, bool openViewer);

}  // namespace supreme::benchmark
