#pragma once
#include <string>

#include "cmdline.hpp"

namespace supreme::play {

// Applies the instant-play options (-p / --play / --time / --rivals) to `options.files`
// and, when --play was used without the game's own -p flag, inserts "-p" into the
// command line the game's WinMain will see. Must run before Supreme.exe's CRT startup
// reads msvcrt!_acmdln, i.e. from DllMain during process initialisation.
void prepare(const std::wstring& gameDir, LaunchOptions& options);

// Gives instant play's AI riders the fallback menu races have (GitHub issue #5): when no AI
// path is rated near the band a rival asks for, take a random path instead of asserting
// (AI_Player.cpp: path_ != 0). Patches one call in Supreme_Game.dll after checking its bytes.
void installRivalsFallback();

}  // namespace supreme::play
