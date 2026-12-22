#pragma once
#include <string>

#include "cmdline.hpp"

namespace supreme::replay {

// Replays (GitHub issue #57). The game records every rider and can turn riders into "ghosts" that play
// a recording, but only offers that at the end of a race, for the race just ridden. This module:
//  - saves every run when it is over;
//  - saves the current ride (or the replay on screen) to a file at any moment, paused or not: F6;
//  - shows the newest saved replay of the current track: F7;
//  - starts the game straight in a replay: --replay last|guide|0-4|FILE.
// Saved files go to <game folder>/Replays/ENV/TYPE/LEVEL/YYYYMMDD-HHMMSS.dat, in the game's own format.
// The format doesn't name the track, so the folder does.

// What --replay WHAT / --benchmark WHAT names: "last" (the newest saved replay), "guide", a top-five slot
// "0".."4" (both from the --play track's replays folder), or a path to a replay file (absolute or relative
// to the game folder).
struct Spec {
  enum class Kind { None, Last, Guide, Slot, Path } kind = Kind::None;
  int slot = -1;     // Kind::Slot
  std::string path;  // Kind::Path, as given
};
Spec parseSpec(const std::string& value);  // Kind::None for an empty value

// The track a replay path lies in, any case, / or \: Data/Levels/ENV/TYPE/LEVEL/replays/FILE (the game's) or
// Replays/ENV/TYPE/LEVEL/FILE (ours). False for any other path.
bool trackFromPath(const std::string& path, std::string& env, std::string& type, std::string& level);

// Turns "last" into the newest saved file and takes the track from it. Before play::prepare.
void settleLast(const std::wstring& gameDir, LaunchOptions& options);

struct File {
  std::string gamePath;  // ANSI, for the game's Player_Replay::Load; empty: not found
  std::string shown;     // for logs and warnings
};
// Finds the file `value` names. After play::prepare: the track is settled.
File resolve(const std::wstring& gameDir, const std::string& value, const PlayOptions& play);

// Resolves --replay; warns and drops it if there is no such file.
void prepare(const std::wstring& gameDir, LaunchOptions& options);

// The next replay mode's first ghost plays this file instead of its live recording (once).
// False (and logged) if Supreme_Game.dll is not the expected build.
bool playInNextReplay(const File& file);

// Installs --replay, with `hotkeys` F6 / F7 and with `autoSave` the saving of finished runs.
// Supreme_Game.dll must be loaded.
void install(const std::wstring& gameDir, const LaunchOptions& options, bool hotkeys, bool autoSave);

}  // namespace supreme::replay
