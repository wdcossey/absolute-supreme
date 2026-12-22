// --profile: a sampling profiler for the game thread. A background thread pauses the thread that runs
// WinMain about 500 times a second, notes the instruction pointer, and every 10 s logs which modules the
// game spent its time in (srVP_* vertex pipeline, sr.dll, Supreme_Game.dll, HMG_*, the renderer driver,
// Wine's ntdll/win32u, ...) plus the hottest spots (module + offset, for Ghidra) in the top modules.
// Works the same on Windows, under Wine and under Rosetta. Off unless asked for.
#include "profiler.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "log.hpp"

namespace supreme::profiler {
namespace {

constexpr DWORD kIntervalMs = 2;          // ~500 samples a second (Sleep granularity with timeBeginPeriod(1))
constexpr ULONGLONG kReportMs = 10'000;
constexpr DWORD kSpotBytes = 64;          // hot spots are counted per 64-byte block of code
constexpr size_t kModulesShown = 12, kSpotsShown = 6, kModulesWithSpots = 4;

HANDLE g_target = nullptr;

struct ModuleInfo {
  std::string name;
  uintptr_t base = 0;
};

// Resolved after the target thread is running again: GetModuleHandleEx takes the loader lock, which the
// paused thread might hold.
ModuleInfo moduleOf(uintptr_t address) {
  ModuleInfo info;
  HMODULE module = nullptr;
  if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCSTR>(address), &module) ||
      !module) {
    info.name = "(no module: generated code or host side)";
    return info;
  }
  char path[MAX_PATH] = {};
  GetModuleFileNameA(module, path, MAX_PATH);
  const char* slash = strrchr(path, '\\');
  info.name = slash ? slash + 1 : path;
  info.base = reinterpret_cast<uintptr_t>(module);
  return info;
}

void report(const std::unordered_map<uintptr_t, unsigned>& blocks, unsigned samples, unsigned failed, double seconds) {
  struct Module {
    std::string name;
    uintptr_t base = 0;
    unsigned count = 0;
    std::vector<std::pair<unsigned, uintptr_t>> spots;  // count, block address
  };
  std::map<std::string, Module> modules;
  std::unordered_map<uintptr_t, ModuleInfo> cache;  // per 64 KB region: modules are 64 KB aligned
  for (const auto& [block, count] : blocks) {
    const uintptr_t region = block & ~static_cast<uintptr_t>(0xffff);
    auto it = cache.find(region);
    ModuleInfo info;
    if (it != cache.end() && it->second.base && block >= it->second.base) {
      info = it->second;
    } else {
      info = moduleOf(block);
      cache[region] = info;
    }
    Module& m = modules[info.name];
    m.name = info.name;
    m.base = info.base;
    m.count += count;
    m.spots.push_back({count, block});
  }
  std::vector<Module*> sorted;
  for (auto& [name, m] : modules) sorted.push_back(&m);
  std::sort(sorted.begin(), sorted.end(), [](const Module* a, const Module* b) { return a->count > b->count; });

  SLOG("profile: %u samples of the game thread in %.1f s (%u failed)", samples, seconds, failed);
  if (!samples) return;
  for (size_t i = 0; i < sorted.size() && i < kModulesShown; ++i) {
    SLOG("profile:   %5.1f%%  %s", 100.0 * sorted[i]->count / samples, sorted[i]->name.c_str());
  }
  for (size_t i = 0; i < sorted.size() && i < kModulesWithSpots; ++i) {
    Module& m = *sorted[i];
    if (!m.base) continue;
    std::sort(m.spots.begin(), m.spots.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string line;
    for (size_t s = 0; s < m.spots.size() && s < kSpotsShown; ++s) {
      char text[64];
      snprintf(text, sizeof(text), "%s+0x%lx %.1f%%", s ? ", " : "", static_cast<unsigned long>(m.spots[s].second - m.base),
               100.0 * m.spots[s].first / samples);
      line += text;
    }
    SLOG("profile:   hot in %s: %s", m.name.c_str(), line.c_str());
  }
}

DWORD WINAPI samplerThread(LPVOID) {
  using TimePeriodFn = UINT(WINAPI*)(UINT);
  HMODULE winmm = LoadLibraryA("winmm.dll");
  auto begin = winmm ? reinterpret_cast<TimePeriodFn>(GetProcAddress(winmm, "timeBeginPeriod")) : nullptr;
  if (begin) begin(1);
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

  std::unordered_map<uintptr_t, unsigned> blocks;
  unsigned samples = 0, failed = 0;
  ULONGLONG start = GetTickCount64();
  for (;;) {
    Sleep(kIntervalMs);
    if (SuspendThread(g_target) == static_cast<DWORD>(-1)) {
      if (WaitForSingleObject(g_target, 0) == WAIT_OBJECT_0) return 0;  // the game thread has ended
      ++failed;
      continue;
    }
    CONTEXT context = {};
    context.ContextFlags = CONTEXT_CONTROL;
    const BOOL ok = GetThreadContext(g_target, &context);
    ResumeThread(g_target);
    if (ok) {
      ++blocks[static_cast<uintptr_t>(context.Eip) & ~static_cast<uintptr_t>(kSpotBytes - 1)];
      ++samples;
    } else {
      ++failed;
    }
    const ULONGLONG now = GetTickCount64();
    if (now - start >= kReportMs) {
      report(blocks, samples, failed, (now - start) / 1000.0);
      blocks.clear();
      samples = failed = 0;
      start = now;
    }
  }
}

// Wine on macOS (CrossOver on Apple silicon translates the x86 code itself): pausing the game thread
// about 500 times a second corrupts it. Every such run crashed within a minute, jumping to an address
// that held float data, and the same rides without --profile did not crash (#46).
bool onWineMac() {
  HMODULE ntdll = GetModuleHandleA("ntdll.dll");
  using HostFn = void(__cdecl*)(const char**, const char**);
  auto host = ntdll ? reinterpret_cast<HostFn>(GetProcAddress(ntdll, "wine_get_host_version")) : nullptr;
  if (!host) return false;
  const char* sys = nullptr;
  const char* release = nullptr;
  host(&sys, &release);
  return sys && strcmp(sys, "Darwin") == 0;
}

}  // namespace

void startForCurrentThread() {
  if (g_target) return;
  char force[8] = {};
  if (onWineMac() && !(GetEnvironmentVariableA("SUPREME_PROFILE_WINE", force, sizeof force) && force[0] == '1')) {
    SLOG("profile: off under Wine on macOS, where pausing the game thread crashes the game (set "
         "SUPREME_PROFILE_WINE=1 to sample anyway)");
    return;
  }
  if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_target,
                       THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | SYNCHRONIZE, FALSE, 0)) {
    SLOG("profile: could not open the game thread (error %lu)", GetLastError());
    g_target = nullptr;
    return;
  }
  HANDLE thread = CreateThread(nullptr, 0, &samplerThread, nullptr, 0, nullptr);
  if (!thread) {
    SLOG("profile: could not start the sampler (error %lu)", GetLastError());
    return;
  }
  CloseHandle(thread);
  SLOG("profile: sampling the game thread (thread %lu) about %lu times a second, a report every %llu s",
       GetCurrentThreadId(), 1000 / kIntervalMs, kReportMs / 1000);
}

}  // namespace supreme::profiler
