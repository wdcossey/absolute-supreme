#pragma once
#include <string>

#include "cmdline.hpp"

namespace supreme::play {

// Applies the instant-play options (-p / --play / --time / --rivals) to `options.files`
// and, when --play was used without the game's own -p flag, inserts "-p" into the
// command line the game's WinMain will see. Must run before Supreme.exe's CRT startup
// reads msvcrt!_acmdln, i.e. from DllMain during process initialisation.
void prepare(const std::wstring& gameDir, LaunchOptions& options);

}  // namespace supreme::play
