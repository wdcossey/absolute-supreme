#include "benchmark.hpp"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <vector>

#include "iat.hpp"
#include "log.hpp"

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
// The file-based ghosts (guide rider, top-five ghosts) are built the same way except that their
// Player_Replay is filled by Player_Replay::Load(const char* path) (0x1009f590); what follows in
// both constructors (0x10080410) is an empty function. So loading the file into the copied ghost's
// replay right after the copy constructor gives the ghost a file-based ghost would have.
constexpr uintptr_t kPreferredBase = 0x10000000;

// In the attach method: push ebx (the rider) / mov ecx,eax (the new memory) / call 1007fd90 /
// mov edi,eax. No relocations in it. The first of two such calls: the human riders' list (the
// second, 0x10095083, is the other riders').
constexpr uintptr_t kGhostCallSite = 0x10094fe3 - kPreferredBase;
constexpr unsigned char kGhostCallBytes[] = {0x53, 0x8B, 0xC8, 0xE8, 0xA5, 0xAD, 0xFE, 0xFF, 0x8B, 0xF8};
constexpr size_t kGhostCallOffset = 3;  // the E8
constexpr uintptr_t kGhostCopyCtor = 0x1007fd90 - kPreferredBase;
constexpr uintptr_t kReplayLoad = 0x1009f590 - kPreferredBase;
// SEH prologue of both: push -1 / push <handler, relocated> / mov eax,fs:[0]
constexpr unsigned char kSehPrologue[] = {0x6A, 0xFF, 0x68, 0, 0, 0, 0, 0x64, 0xA1, 0x00, 0x00, 0x00, 0x00};
constexpr bool kSehMask[] = {true, true, true, false, false, false, false, true, true, true, true, true, true};
// Ghost_Player's virtual +0x30 (0x1007fd50): mov eax,[ecx+0ECh] / ret, its Player_Replay.
constexpr uintptr_t kGhostReplayGetter = 0x1007fd50 - kPreferredBase;
constexpr unsigned char kGhostReplayGetterBytes[] = {0x8B, 0x81, 0xEC, 0x00, 0x00, 0x00, 0xC3};
constexpr size_t kGhostReplaySlot = 0x30;

// The initial-delay check: mov eax,[counter] / cmp eax,7D0h. The counter's address is relocated.
constexpr uintptr_t kDelayCheck = 0x101425b9 - kPreferredBase;
constexpr int32_t kDelayFrames = 2000;
// Updates of live riding left before the replay starts: the level must be loaded and the rider
// in the race (the counter starts counting with the race loop).
constexpr int32_t kLiveFrames = 120;

using GhostCopyFn = void*(__fastcall*)(void* ghost, void* edx, void* rider);
using ReplayLoadFn = void(__fastcall*)(void* replay, void* edx, const char* path);
using GetterFn = void*(__fastcall*)(void* self, void* edx);

GhostCopyFn g_ghostCopy = nullptr;
ReplayLoadFn g_replayLoad = nullptr;
std::string g_file;       // ANSI path handed to Player_Replay::Load
std::string g_shownName;  // for the log
int g_ghosts = 0;         // ghosts made since start; only the first plays the file

bool inImage(HMODULE module, uintptr_t offset, size_t size) {
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const char*>(module) + dos->e_lfanew);
  return offset + size <= nt->OptionalHeader.SizeOfImage;
}

bool sehPrologueAt(const unsigned char* p) {
  for (size_t i = 0; i < sizeof(kSehPrologue); ++i) {
    if (kSehMask[i] && p[i] != kSehPrologue[i]) return false;
  }
  return true;
}

void* __fastcall ghostCopyHook(void* ghost, void* edx, void* rider) {
  void* made = g_ghostCopy(ghost, edx, rider);
  if (!made) return made;
  if (++g_ghosts > 1) {
    SLOG("benchmark: ghost %d keeps its live recording (the file goes to the first rider only)", g_ghosts);
    return made;
  }
  auto getter = reinterpret_cast<GetterFn>((*reinterpret_cast<void***>(made))[kGhostReplaySlot / sizeof(void*)]);
  void* replay = getter(made, nullptr);
  if (!replay) {
    SLOG("benchmark: the ghost has no replay object; it keeps the live recording");
    return made;
  }
  g_replayLoad(replay, nullptr, g_file.c_str());
  SLOG("benchmark: the benchmark's ghost now plays %s", g_shownName.c_str());
  return made;
}

std::string lowerAscii(std::string s) {
  for (char& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  return s;
}

std::wstring widen(const std::string& s) {
  int size = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, nullptr, 0);
  std::wstring out(size > 0 ? size - 1 : 0, L'\0');
  if (size > 1) MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, out.data(), size);
  return out;
}

std::string narrow(const std::wstring& s) {
  int size = WideCharToMultiByte(CP_ACP, 0, s.c_str(), -1, nullptr, 0, nullptr, nullptr);
  std::string out(size > 0 ? size - 1 : 0, '\0');
  if (size > 1) WideCharToMultiByte(CP_ACP, 0, s.c_str(), -1, out.data(), size, nullptr, nullptr);
  return out;
}

bool isFile(const std::wstring& path) {
  const DWORD attributes = GetFileAttributesW(path.c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool isAbsolute(const std::string& p) {
  return (p.size() >= 2 && p[1] == ':') || (!p.empty() && (p[0] == '\\' || p[0] == '/'));
}

}  // namespace

Spec parseSpec(const std::string& value) {
  Spec spec;
  const std::string v = lowerAscii(value);
  if (v == "guide") {
    spec.kind = Spec::Kind::Guide;
  } else if (v.size() == 1 && v[0] >= '0' && v[0] <= '4') {
    spec.kind = Spec::Kind::Slot;
    spec.slot = v[0] - '0';
  } else if (!v.empty()) {
    spec.kind = Spec::Kind::Path;
    spec.path = value;
  }
  return spec;
}

bool trackFromPath(const std::string& path, std::string& env, std::string& type, std::string& level) {
  std::vector<std::string> parts;
  std::string part;
  for (char c : path + "/") {
    if (c == '/' || c == '\\') {
      if (!part.empty()) parts.push_back(part);
      part.clear();
    } else {
      part += c;
    }
  }
  // ... Data / Levels / ENV / TYPE / LEVEL / replays / FILE (FILE last)
  if (parts.size() < 7) return false;
  const size_t i = parts.size() - 7;
  if (lowerAscii(parts[i]) != "data" || lowerAscii(parts[i + 1]) != "levels" || lowerAscii(parts[i + 5]) != "replays") {
    return false;
  }
  env = parts[i + 2];
  type = parts[i + 3];
  level = parts[i + 4];
  return true;
}

void prepare(const std::wstring& gameDir, LaunchOptions& options) {
  if (options.benchmarkReplay.empty()) return;
  const Spec spec = parseSpec(options.benchmarkReplay);
  const PlayOptions& play = options.play;
  std::string relative;
  if (spec.kind == Spec::Kind::Path) {
    relative = spec.path;
  } else {
    // play::prepare has settled the track by now (PRACTICE/Tracks/Easy if none was given).
    const std::string folder = "Data\\Levels\\" + play.env + "\\" + play.type + "\\" + play.level + "\\replays\\";
    relative = folder + (spec.kind == Spec::Kind::Guide ? "Guide.dat" : "Replay_" + std::to_string(spec.slot) + ".dat");
  }
  std::wstring full = isAbsolute(relative) ? widen(relative) : gameDir + widen(relative);
  std::replace(full.begin(), full.end(), L'/', L'\\');
  if (!isFile(full)) {
    options.warnings.push_back("--benchmark: no replay file " + relative + " (measuring a live run instead)");
    options.benchmarkReplay.clear();
    return;
  }
  // A short path keeps any non-ANSI characters in the game folder out of the game's char path.
  wchar_t shortPath[MAX_PATH] = {};
  const DWORD length = GetShortPathNameW(full.c_str(), shortPath, MAX_PATH);
  g_file = narrow(length > 0 && length < MAX_PATH ? std::wstring(shortPath) : full);
  g_shownName = relative;
  options.applied.push_back("benchmark replay: " + relative);
}

void install(const LaunchOptions& options) {
  if (options.benchmarkReplay.empty() || g_file.empty()) return;
  HMODULE game = GetModuleHandleA("Supreme_Game.dll");
  if (!game) {
    SLOG("benchmark: Supreme_Game.dll is not loaded; the replay is not installed (a live run is measured)");
    return;
  }
  auto* base = reinterpret_cast<unsigned char*>(game);
  const bool expected =
      inImage(game, kGhostCallSite, sizeof(kGhostCallBytes)) && inImage(game, kDelayCheck, 10) &&
      inImage(game, kGhostCopyCtor, sizeof(kSehPrologue)) && inImage(game, kReplayLoad, sizeof(kSehPrologue)) &&
      inImage(game, kGhostReplayGetter, sizeof(kGhostReplayGetterBytes)) &&
      memcmp(base + kGhostCallSite, kGhostCallBytes, sizeof(kGhostCallBytes)) == 0 &&
      sehPrologueAt(base + kGhostCopyCtor) && sehPrologueAt(base + kReplayLoad) &&
      memcmp(base + kGhostReplayGetter, kGhostReplayGetterBytes, sizeof(kGhostReplayGetterBytes)) == 0 &&
      base[kDelayCheck] == 0xA1 && base[kDelayCheck + 5] == 0x3D &&
      memcmp(base + kDelayCheck + 6, &kDelayFrames, sizeof(kDelayFrames)) == 0;
  if (!expected) {
    SLOG("benchmark: Supreme_Game.dll is not the expected build; the replay is not installed (a live run is measured)");
    return;
  }
  g_ghostCopy = reinterpret_cast<GhostCopyFn>(base + kGhostCopyCtor);
  g_replayLoad = reinterpret_cast<ReplayLoadFn>(base + kReplayLoad);

  unsigned char* call = base + kGhostCallSite + kGhostCallOffset;
  const auto rel =
      static_cast<int32_t>(reinterpret_cast<uintptr_t>(&ghostCopyHook) - reinterpret_cast<uintptr_t>(call + 5));
  DWORD oldProtect = 0;
  if (!VirtualProtect(call + 1, sizeof(rel), PAGE_EXECUTE_READWRITE, &oldProtect)) {
    SLOG("benchmark: VirtualProtect failed (%lu); the replay is not installed (a live run is measured)", GetLastError());
    return;
  }
  memcpy(call + 1, &rel, sizeof(rel));
  VirtualProtect(call + 1, sizeof(rel), oldProtect, &oldProtect);
  FlushInstructionCache(GetCurrentProcess(), call, 5);

  // The delay counter lives in .data (writable); the check names it with its relocated address.
  int32_t* counter = nullptr;
  memcpy(&counter, base + kDelayCheck + 1, sizeof(counter));
  if (reinterpret_cast<unsigned char*>(counter) > base && inImage(game, reinterpret_cast<unsigned char*>(counter) - base, 4) &&
      *counter == 0) {
    *counter = kDelayFrames - kLiveFrames;
    SLOG("benchmark: benchmark's live part shortened to %d updates (counter at +0x%X)", kLiveFrames,
         static_cast<unsigned>(reinterpret_cast<unsigned char*>(counter) - base));
  } else {
    SLOG("benchmark: benchmark delay counter not where expected; the live part keeps its 2000 updates");
  }
  SLOG("benchmark: installed; the benchmark will replay %s", g_shownName.c_str());
}

namespace {

using ShellExecuteAFn = HINSTANCE(WINAPI*)(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, INT);
ShellExecuteAFn g_shellExecute = nullptr;
std::wstring g_gameDir;
bool g_openViewer = false;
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

}  // namespace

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
