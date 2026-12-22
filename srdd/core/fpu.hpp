// The game thread's x87 FPU control word (#56).
//
// Direct3D 7 sets the x87 to 24-bit precision when its device is created, and the game (all its
// physics, collision and world-grid maths are x87) was built and tuned that way; srDD sets the same
// at createContext (FpuPrecision = 24, the default). The guard keeps native code reached through the
// driver from leaving its own FPU settings behind on the game thread: under Wine, pausing the thread
// while it ran in the Vulkan driver handed the game a round-down control word, and the game's
// fistp-based grid lookup then crashed (--profile).
#pragma once

namespace srdd::fpu {

unsigned int controlWord();  // the calling thread's x87 control word (the _MCW_* abstraction)
void setPrecision24();        // as Direct3D 7: 24-bit precision, nothing else changed

// Restores the control word in effect at construction if the code in between changed it.
class Guard {
 public:
  Guard();
  ~Guard();
  Guard(const Guard&) = delete;
  Guard& operator=(const Guard&) = delete;

 private:
  unsigned int saved_;
};

unsigned long restoredCount();  // how many times a Guard had to put the control word back
unsigned int lastChanged();     // the last control word a Guard found and undid (0 if none)

// "x87 control word 0x...: 24-bit precision, round to nearest" for the log.
const char* describe(unsigned int controlWord);

}  // namespace srdd::fpu
