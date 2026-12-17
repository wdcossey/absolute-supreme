#pragma once

namespace supreme::dialog {

struct Options {
  bool skip = true;           // skip Display_Config.exe unless Shift is held
  bool forceShow = false;     // --config: always show it
  void (*onGameMain)() = nullptr;  // called once when Supreme.exe's WinMain reaches the dialog
};

// Supreme.exe runs Display_Config.exe through MSVCRT!_spawnl(_P_WAIT, ...) from its
// WinMain and only starts the game when it returns 0. Hooking that import lets us skip
// the dialog (returning 0, "Play!") and gives us a safe point where the game's DLLs are
// fully initialised.
bool install(const Options& options);

}  // namespace supreme::dialog
