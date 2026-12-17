#pragma once

namespace supreme::dialog {

// Supreme.exe runs Display_Config.exe through MSVCRT!_spawnl(_P_WAIT, ...) and
// only starts the game when it returns 0. This hooks that import so the dialog
// is skipped (returning 0, i.e. "Play!") unless Shift is held during start-up,
// in which case the original dialog runs as normal.
bool install();

}  // namespace supreme::dialog
