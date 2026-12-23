#pragma once
#include <cstdint>

namespace supreme::timer {

// Returns `now`, or the highest value returned so far if that is higher. Safe from several threads.
uint64_t neverBackwards(uint64_t now);

// sr.dll's engine clock adds (this reading - last reading) of the CPU's time stamp counter, unsigned.
// A reading a few ticks lower than the last one (two threads or cores) becomes almost 2^64, which the
// conversion to an integer turns into 2^63: engine time jumps ahead by 2^63 ticks (73 years at 4 GHz)
// for the rest of the run, and a benchmark then has no statistics (#72). Makes readings never go back.
void install();

}  // namespace supreme::timer
