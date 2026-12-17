#pragma once
#include <string>

#include "cmdline.hpp"

namespace supreme::music {

// Supreme Music Fix, reborn (after a 2003 community VB6 tool of the same name).
//
// Data/MUSIC/music_config.txt lists the race music as paths relative to the ROOT of a
// drive ("games/supreme/data/music/check.adp"); the game tries each drive letter in turn
// (Main_Menu.dll uses GetLogicalDriveStrings), so the music only plays when the game is
// installed in \Games\Supreme or run from the CD. This rewrites every filename to point
// at the game's actual folder, in the served copy only.
FileOverride makeOverride(const std::wstring& gameDir);

// Exposed for tests.
std::string rewritePaths(const std::string& config, const std::string& gameRootRelative);

}  // namespace supreme::music
