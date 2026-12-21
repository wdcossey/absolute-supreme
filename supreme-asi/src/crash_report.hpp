#pragma once

namespace supreme::crash {

// Logs message boxes shown by the game's modules and the first few serious exceptions (module +
// offset) to Supreme.log. Call once the game's DLLs are loaded.
void install();

}  // namespace supreme::crash
