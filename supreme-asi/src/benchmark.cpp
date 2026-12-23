#include "benchmark.hpp"

#include <windows.h>

#include <cctype>
#include <cstdint>
#include <cstring>

#include "iat.hpp"
#include "log.hpp"
#include "replay.hpp"

namespace supreme::benchmark {
namespace {

// --- What the benchmark does (Supreme_Game.dll, addresses at its preferred base) ---------------
// With benchmark_mode = 1 the race loop (around 0x10142580) counts a global (0x101d5ffc) up to
// 2000 updates ("Benchmark initial delay"), then calls Supreme::Set_Replay_Mode (0x101417e0). That
// hands the player handler the Replay_Controller (Supreme+0x3c, a bare vtable object), whose
// attach method (0x10094f70) replaces every rider with a Ghost_Player copied from the rider
// (0x1007fd90, Ghost_Player(const Player&)): the ghost gets a copy of the rider's Player_Replay,
// i.e. what was recorded live. After 300 more updates the statistics are reset and measured.
//
// With --benchmark REPLAY the first ghost plays a file instead (replay::playInNextReplay).
constexpr uintptr_t kPreferredBase = 0x10000000;

// The initial-delay check: mov eax,[counter] / cmp eax,7D0h. The counter's address is relocated.
constexpr uintptr_t kDelayCheck = 0x101425b9 - kPreferredBase;
constexpr int32_t kDelayFrames = 2000;
// Updates of live riding left before the replay starts: the level must be loaded and the rider
// in the race (the counter starts counting with the race loop).
constexpr int32_t kLiveFrames = 120;

replay::File g_file;  // --benchmark REPLAY

int32_t* g_counter = nullptr;  // the delay counter; only the race loop moves it, and nothing resets it
int32_t g_counterStart = 0;    // its value before the race loop first runs

bool inImage(HMODULE module, uintptr_t offset, size_t size) {
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const char*>(module) + dos->e_lfanew);
  return offset + size <= nt->OptionalHeader.SizeOfImage;
}

// The delay counter lives in .data (writable); the check names it with its relocated address.
int32_t* findCounter(HMODULE game) {
  auto* base = reinterpret_cast<unsigned char*>(game);
  if (!inImage(game, kDelayCheck, 10) || base[kDelayCheck] != 0xA1 || base[kDelayCheck + 5] != 0x3D ||
      memcmp(base + kDelayCheck + 6, &kDelayFrames, sizeof(kDelayFrames)) != 0) {
    return nullptr;
  }
  int32_t* counter = nullptr;
  memcpy(&counter, base + kDelayCheck + 1, sizeof(counter));
  auto* at = reinterpret_cast<unsigned char*>(counter);
  return at > base && inImage(game, at - base, sizeof(*counter)) ? counter : nullptr;
}

std::string lowerAscii(std::string s) {
  for (char& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  return s;
}

}  // namespace

void prepare(const std::wstring& gameDir, LaunchOptions& options) {
  if (options.benchmarkReplay.empty()) return;
  g_file = replay::resolve(gameDir, options.benchmarkReplay, options.play);
  if (g_file.gamePath.empty()) {
    options.warnings.push_back("--benchmark: no replay file " + g_file.shown + " (measuring a live run instead)");
    options.benchmarkReplay.clear();
    return;
  }
  options.applied.push_back("benchmark replay: " + g_file.shown);
}

void install(const LaunchOptions& options) {
  if (options.benchmarkReplay.empty() || g_file.gamePath.empty()) return;
  HMODULE game = GetModuleHandleA("Supreme_Game.dll");
  if (!game) {
    SLOG("benchmark: Supreme_Game.dll is not loaded; the replay is not installed (a live run is measured)");
    return;
  }
  int32_t* counter = findCounter(game);
  if (!counter || !replay::playInNextReplay(g_file)) {
    SLOG("benchmark: Supreme_Game.dll is not the expected build; the replay is not installed (a live run is measured)");
    return;
  }

  if (*counter == 0) {
    *counter = kDelayFrames - kLiveFrames;
    SLOG("benchmark: benchmark's live part shortened to %d updates (counter at +0x%X)", kLiveFrames,
         static_cast<unsigned>(reinterpret_cast<unsigned char*>(counter) - reinterpret_cast<unsigned char*>(game)));
  } else {
    SLOG("benchmark: benchmark delay counter not where expected; the live part keeps its 2000 updates");
  }
  SLOG("benchmark: installed; the benchmark will replay %s", g_file.shown.c_str());
}

namespace {

using ShellExecuteAFn = HINSTANCE(WINAPI*)(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, INT);
ShellExecuteAFn g_shellExecute = nullptr;
std::wstring g_gameDir;
bool g_openViewer = false;
bool g_done = false;  // the result is written
constexpr DWORD kExitDelayMs = 2000;  // after the result: the banner stays up this long

bool endsWithBenchmarkTxt(const char* file) {
  if (!file) return false;
  const std::string name = lowerAscii(file);
  const std::string tail = "benchmark.txt";
  return name.size() >= tail.size() && name.compare(name.size() - tail.size(), tail.size(), tail) == 0 &&
         (name.size() == tail.size() || name[name.size() - tail.size() - 1] == '\\' ||
          name[name.size() - tail.size() - 1] == '/');
}

HINSTANCE WINAPI shellExecuteHook(HWND window, LPCSTR verb, LPCSTR file, LPCSTR parameters, LPCSTR directory, INT show) {
  if (!endsWithBenchmarkTxt(file)) return g_shellExecute(window, verb, file, parameters, directory, show);
  g_done = true;
  SYSTEMTIME now = {};
  GetLocalTime(&now);
  wchar_t name[64];
  swprintf_s(name, L"benchmark-%04u%02u%02u-%02u%02u%02u.txt", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
             now.wSecond);
  const std::wstring source = g_gameDir + L"benchmark.txt";
  const std::wstring copy = g_gameDir + name;
  if (CopyFileW(source.c_str(), copy.c_str(), FALSE)) {
    SLOG("benchmark: result kept as %ls", name);
  } else {
    SLOG("benchmark: could not copy benchmark.txt to %ls (error %lu)", name, GetLastError());
  }
  if (g_openViewer) return g_shellExecute(window, verb, file, parameters, directory, show);
  // The game does not exit after a benchmark: it stays in the race with "benchmark completed" on
  // screen, and the viewer coming to the front was the cue to close it. Without the viewer, end it
  // here (the game has no quit path of its own to call). Not ExitProcess: that kills the other
  // threads first and then runs every DLL's detach code, and one of the game's DLLs waits there
  // for a thread that is already gone (under Wine the process hung for good after srDD had
  // unloaded). benchmark.txt is written and copied by now, and the game saves its race data after
  // a race, not at exit; only the drivers' end-of-run summaries are skipped.
  // A moment first, on a thread of our own, so the game goes on drawing its "completed" banner.
  SLOG("benchmark: done; ending the game in %lu ms instead of opening benchmark.txt (Benchmark = exit)", kExitDelayMs);
  HANDLE thread = CreateThread(
      nullptr, 0,
      [](LPVOID) -> DWORD {
        Sleep(kExitDelayMs);
        SLOG("benchmark: ending the game");
        TerminateProcess(GetCurrentProcess(), 0);
        return 0;
      },
      nullptr, 0, nullptr);
  if (thread) {
    CloseHandle(thread);
  } else {
    TerminateProcess(GetCurrentProcess(), 0);
  }
  return reinterpret_cast<HINSTANCE>(static_cast<INT_PTR>(33));  // > 32: success, as ShellExecute reports it
}

// Supreme::Set_Game_Mode, imported by Supreme.exe. F5 is its In_Game_Restart command (0x408c40), which calls
// this and not Supreme::Restart (that one is for choosing the same track again in the menus). It brings the
// live rider back while the benchmark goes on measuring, so the result would mix riding and replay (#68).
// The start of the race calls it too (0x425bb1), before the race loop has moved the delay counter.
constexpr const char* kSetGameModeName = "?Set_Game_Mode@Supreme@Supreme_Snowboarding@Housemarque@@QAIXXZ";
using SetGameModeFn = void(__fastcall*)(void* supreme);
SetGameModeFn g_setGameMode = nullptr;

void __fastcall setGameModeHook(void* supreme) {
  if (g_done || *g_counter == g_counterStart) {
    g_setGameMode(supreme);
    return;
  }
  SLOG("benchmark: the race was restarted, so there is no result; ending the game");
  TerminateProcess(GetCurrentProcess(), 1);  // not ExitProcess: see shellExecuteHook
}

}  // namespace

void installRestartGuard(const LaunchOptions& options, bool openViewer) {
  if (!options.benchmark || openViewer) return;  // notepad: everything as in the original game
  HMODULE game = GetModuleHandleA("Supreme_Game.dll");
  g_counter = game ? findCounter(game) : nullptr;
  if (g_counter) {
    g_counterStart = *g_counter;  // after install(), which shortens the delay
    g_setGameMode = reinterpret_cast<SetGameModeFn>(patchImport(GetModuleHandleW(nullptr), "Supreme_Game.dll",
                                                                kSetGameModeName, reinterpret_cast<void*>(&setGameModeHook)));
  }
  SLOG(g_setGameMode ? "benchmark: restart guard installed (F5 ends the benchmark without a result)"
                     : "benchmark: restart guard not installed; don't restart the race while it measures");
}

void installOutput(const std::wstring& gameDir, bool openViewer) {
  HMODULE game = GetModuleHandleA("Supreme_Game.dll");
  if (!game) return;
  g_gameDir = gameDir;
  g_openViewer = openViewer;
  void* previous = patchImport(game, "SHELL32.dll", "ShellExecuteA", reinterpret_cast<void*>(&shellExecuteHook));
  if (!previous) {
    SLOG("benchmark: ShellExecuteA import not found in Supreme_Game.dll; benchmark output left as is");
    return;
  }
  g_shellExecute = reinterpret_cast<ShellExecuteAFn>(previous);
}

}  // namespace supreme::benchmark
