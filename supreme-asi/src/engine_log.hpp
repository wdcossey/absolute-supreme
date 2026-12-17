#pragma once

namespace supreme::engine {

// Turns on the Housemarque kernel's own logging (written to HMGEHLOG.TXT) through
// HMG_Kernel.dll's exported Housemarque::Kernel::Toggle_Logging(bool).
// Must be called once the game is running (not from DllMain during process start-up).
void enableLogging();

}  // namespace supreme::engine
