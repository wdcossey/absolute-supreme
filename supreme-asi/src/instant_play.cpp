#include "instant_play.hpp"

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <string_view>

#include "log.hpp"

namespace supreme::play {
namespace {

constexpr const char* kLevelConfig = "data/level_config.txt";
constexpr const char* kAiConfig = "data/characters/ai_config.txt";

std::wstring widen(const std::string& s) {
  int size = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, nullptr, 0);
  std::wstring out(size > 0 ? size - 1 : 0, L'\0');
  if (size > 1) MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, out.data(), size);
  return out;
}

bool isDirectory(const std::wstring& path) {
  const DWORD attributes = GetFileAttributesW(path.c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool isFile(const std::wstring& path) {
  const DWORD attributes = GetFileAttributesW(path.c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

void setKey(LaunchOptions& o, const char* file, const char* key, const std::string& value) {
  o.files[file].keys[key] = value;
  o.applied.push_back(std::string(file) + ": " + key + " = " + value);
}

std::string quoted(const std::string& s) { return "\"" + s + "\""; }

// The game's WinMain only enables instant play when lpCmdLine *starts* with -p.
// With the shared MSVCRT, the CRT startup in Supreme.exe takes lpCmdLine from
// msvcrt!_acmdln, so pointing that at a copy with "-p " inserted is enough.
void insertInstantPlayFlag() {
  HMODULE crt = GetModuleHandleW(L"msvcrt.dll");
  auto acmdln = crt ? reinterpret_cast<char**>(GetProcAddress(crt, "_acmdln")) : nullptr;
  if (!acmdln || !*acmdln) {
    SLOG("instant play: msvcrt!_acmdln not found, cannot add -p");
    return;
  }
  const std::string_view cmd(*acmdln);
  size_t programEnd = 0;
  if (!cmd.empty() && cmd[0] == '"') {
    programEnd = cmd.find('"', 1);
    programEnd = programEnd == std::string_view::npos ? cmd.size() : programEnd + 1;
  } else {
    while (programEnd < cmd.size() && cmd[programEnd] != ' ' && cmd[programEnd] != '\t') ++programEnd;
  }
  size_t argsStart = programEnd;
  while (argsStart < cmd.size() && (cmd[argsStart] == ' ' || cmd[argsStart] == '\t')) ++argsStart;
  const std::string_view args = cmd.substr(argsStart);
  if (args.size() >= 2 && args[0] == '-' && (args[1] == 'p' || args[1] == 'P')) return;

  static std::string patched;  // must outlive the process start-up
  patched = std::string(cmd.substr(0, programEnd)) + " -p " + std::string(args);
  *acmdln = patched.data();
  SLOG("instant play: game command line is now: %s", patched.c_str());
}

// --- Rivals fallback (issue #5) ------------------------------------------------------
// Supreme_Game.dll addresses at its preferred base. Basic_Controller::Reset (0x100953b0),
// the race controller behind -p, gives each rival the first unraced AI path or else asks
// the AI manager for a path rated near a band (0x10127980). That lookup searches +-21
// rating buckets and returns an empty handle when nothing is close; Reset hands the result
// straight to the AI player (0x1012a1a0), which asserts "path_ != 0". Menu races
// (Race_Controller::Reset, 0x1007a0c0) call the manager's random-path pick (0x101272b0)
// when the lookup comes back empty. We redirect the -p call to a wrapper that does the same.
constexpr uintptr_t kPreferredBase = 0x10000000;
// 0x10095794..0x100957b0, no relocations in it:
//   mov ecx,[ebp+34h]   ; the AI manager
//   sub esp,0Ch         ; room for the path handle, passed to the AI player by value
//   mov eax,esp / mov [esp+48h],esp / add edx,esi
//   push edx            ; wanted rating
//   push eax            ; where to build the handle
//   call 10127980       ; <- patched
//   mov ecx,edi / call 1012a1a0
constexpr uintptr_t kCallSiteBlock = 0x10095794 - kPreferredBase;
constexpr unsigned char kCallSiteBytes[] = {0x8B, 0x4D, 0x34, 0x83, 0xEC, 0x0C, 0x8B, 0xC4, 0x89, 0x64,
                                            0x24, 0x48, 0x03, 0xD6, 0x52, 0x50, 0xE8, 0xD7, 0x21, 0x09,
                                            0x00, 0x8B, 0xCF, 0xE8, 0xF0, 0x49, 0x09, 0x00};
constexpr size_t kCallOffset = 0x10;  // the E8 (call rel32) at 0x100957a4
constexpr uintptr_t kRatedLookup = 0x10127980 - kPreferredBase;
constexpr uintptr_t kRandomPath = 0x101272b0 - kPreferredBase;
// push ecx / push esi / mov esi,ecx / mov eax,[esi+4] / test eax,eax / push edi / mov dword [esp+8],0
constexpr unsigned char kRandomPathPrologue[] = {0x51, 0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x04, 0x85, 0xC0,
                                                 0x57, 0xC7, 0x44, 0x24, 0x08, 0x00, 0x00, 0x00, 0x00};

// The AI manager's path handle (12 bytes): a reference-linked smart pointer. `path` is the
// AI path; `link` joins every handle that shares it in a ring. Empty = no path, link
// pointing at itself, nothing allocated.
struct PathLink {
  PathLink* next;
  PathLink* prev;
};
struct PathHandle {
  void* path;
  PathLink link;
};
static_assert(sizeof(PathHandle) == 12);

// Both are __thiscall (manager in ecx, callee pops) and build the handle in the memory the
// caller passes (`out`, uninitialised), returning `out`. A __fastcall with an unused edx
// has the same ABI.
using RatedLookupFn = PathHandle*(__fastcall*)(void* manager, void* edx, PathHandle* out, int rating);
using RandomPathFn = PathHandle*(__fastcall*)(void* manager, void* edx, PathHandle* out);

RatedLookupFn g_ratedLookup = nullptr;
RandomPathFn g_randomPath = nullptr;

PathHandle* __fastcall ratedLookupHook(void* manager, void* edx, PathHandle* out, int rating) {
  g_ratedLookup(manager, edx, out, rating);
  if (out->path == nullptr && out->link.next == &out->link) {
    // An empty handle owns nothing and nothing links to it, so building over it is safe.
    g_randomPath(manager, edx, out);
    if (out->path) {
      SLOG("rivals: no AI path near rating %d, using a random path", rating);
    } else {
      SLOG("rivals: no AI path near rating %d and no random path either", rating);
    }
  }
  return out;
}

bool inImage(HMODULE module, uintptr_t offset, size_t size) {
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const char*>(module) + dos->e_lfanew);
  return offset + size <= nt->OptionalHeader.SizeOfImage;
}

}  // namespace

void prepare(const std::wstring& gameDir, LaunchOptions& options) {
  PlayOptions& play = options.play;
  if (!play.enabled) return;

  const bool trackGiven = !play.env.empty();
  const bool levelConfigOnDisk = isFile(gameDir + L"Data\\Level_Config.txt");

  if (trackGiven || !levelConfigOnDisk) {
    // Without Data/Level_Config.txt the game falls back to special/tracks/hotels, a
    // developer level that was never shipped, and stops with a kernel error.
    auto trackDir = [&] {
      return gameDir + L"Data\\Levels\\" + widen(play.env) + L"\\" + widen(play.type) + L"\\" + widen(play.level);
    };
    if (trackGiven && !isDirectory(trackDir())) {
      options.warnings.push_back("--play: no such track Data/Levels/" + play.env + "/" + play.type + "/" + play.level +
                                 " (using the practice track)");
      play.env.clear();
    }
    if (play.env.empty()) {
      play.env = "PRACTICE";
      play.type = "Tracks";
      play.level = "Easy";
    }
    if (play.time.empty()) play.time = "day";
    if (!isDirectory(trackDir() + L"\\" + widen(play.time))) {
      options.warnings.push_back("--time: " + play.env + "/" + play.type + "/" + play.level + " has no '" + play.time +
                                 "' variant (using day)");
      play.time = "day";
    }
    setKey(options, kLevelConfig, "default_env", quoted(play.env));
    setKey(options, kLevelConfig, "default_type", quoted(play.type));
    setKey(options, kLevelConfig, "default_level", quoted(play.level));
    setKey(options, kLevelConfig, "default_daytime", quoted(play.time));
  } else if (!play.time.empty()) {
    setKey(options, kLevelConfig, "default_daytime", quoted(play.time));
  }

  // Instant play adds ai_player_count rivals, each wanting an AI path near a random
  // skill rating; when a track has none close enough the game asserts
  // (AI_Player.cpp: path_ != 0). --play therefore rides solo unless --rivals is given.
  // ([Fixes] RivalsFallback removes the assert; the default stays until that is tested.)
  if (play.rivals >= 0) {
    setKey(options, kAiConfig, "ai_player_count", std::to_string(play.rivals));
  } else if (play.viaFlag) {
    setKey(options, kAiConfig, "ai_player_count", "0");
  }

  if (play.viaFlag) insertInstantPlayFlag();
}

void installRivalsFallback() {
  HMODULE game = GetModuleHandleA("Supreme_Game.dll");
  if (!game) {
    SLOG("rivals fallback: Supreme_Game.dll is not loaded; not installed");
    return;
  }
  auto* base = reinterpret_cast<unsigned char*>(game);
  if (!inImage(game, kCallSiteBlock, sizeof(kCallSiteBytes)) ||
      !inImage(game, kRandomPath, sizeof(kRandomPathPrologue)) ||
      memcmp(base + kCallSiteBlock, kCallSiteBytes, sizeof(kCallSiteBytes)) != 0 ||
      memcmp(base + kRandomPath, kRandomPathPrologue, sizeof(kRandomPathPrologue)) != 0) {
    SLOG("rivals fallback: Supreme_Game.dll is not the expected build; not installed");
    return;
  }
  unsigned char* call = base + kCallSiteBlock + kCallOffset;
  g_ratedLookup = reinterpret_cast<RatedLookupFn>(base + kRatedLookup);
  g_randomPath = reinterpret_cast<RandomPathFn>(base + kRandomPath);

  const auto rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&ratedLookupHook) -
                                        reinterpret_cast<uintptr_t>(call + 5));
  DWORD oldProtect = 0;
  if (!VirtualProtect(call + 1, sizeof(rel), PAGE_EXECUTE_READWRITE, &oldProtect)) {
    SLOG("rivals fallback: VirtualProtect failed (%lu); not installed", GetLastError());
    return;
  }
  memcpy(call + 1, &rel, sizeof(rel));
  VirtualProtect(call + 1, sizeof(rel), oldProtect, &oldProtect);
  FlushInstructionCache(GetCurrentProcess(), call, 5);
  SLOG("rivals fallback: installed (Supreme_Game.dll at %p, call at +0x%X)", static_cast<void*>(base),
       static_cast<unsigned>(kCallSiteBlock + kCallOffset));
}

}  // namespace supreme::play
