#pragma once

namespace supreme::profiler {

// --profile / [General] Profile = 1: samples the calling thread (the game's WinMain thread) and logs,
// every 10 s, which modules it spent its time in and their hottest code blocks. Call from that thread.
void startForCurrentThread();

}  // namespace supreme::profiler
