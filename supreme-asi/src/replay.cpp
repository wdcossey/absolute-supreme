#include "replay.hpp"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <vector>

#include "iat.hpp"
#include "log.hpp"

namespace supreme::replay {
namespace {

// --- How the game replays (Supreme_Game.dll, addresses at its preferred base) --------------------
// Supreme::Set_Replay_Mode (0x101417e0) hands the player handler the Replay_Controller, whose attach
// method (0x10094f70) replaces every rider with a Ghost_Player copied from the rider (0x1007fd90,
// Ghost_Player(const Player&)): the ghost gets a copy of the rider's Player_Replay, i.e. what was
// recorded live. A replay that reaches its end starts over by itself (0x1009eb60).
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

// Supreme::Cycle, one game update: at 0x1013fe8b it reads the "in a race" flag, mov al,[flag] / test al,al.
constexpr uintptr_t kRaceFlagRead = 0x1013fe8b - kPreferredBase;
// The game object: mov eax,[pointer] / ret. Its string at +0x98 (text pointer at +0x9c) is the current
// track's replays folder, Data/Levels/ENV/TYPE/LEVEL/Replays/.
constexpr uintptr_t kGameGetter = 0x1009e4a0 - kPreferredBase;
constexpr size_t kReplaysFolderText = 0x9c;

// Updates of live riding before --replay takes over: the rider must be in the race.
constexpr int kLiveUpdates = 120;

// Supreme::Cycle again: the controller behind -p / --play (Basic_Controller) counts 4 seconds after the
// finish, then Cycle switches to the replay itself, without Supreme.exe:
//   mov ecx,[esi+14h] / call 10095350 (time is up?) / test al,al / je +7 / mov ecx,esi / call 101417e0
constexpr uintptr_t kFinishCallSite = 0x1013ff2f - kPreferredBase;
constexpr unsigned char kFinishCallBytes[] = {0x8B, 0x4E, 0x14, 0xE8, 0x19, 0x54, 0xF5, 0xFF, 0x84, 0xC0,
                                              0x74, 0x07, 0x8B, 0xCE, 0xE8, 0x9E, 0x18, 0x00, 0x00};
constexpr size_t kFinishCallOffset = 14;  // the second E8

// Exported members of Supreme. They are __fastcall members (QAI): this in ecx, the first argument in edx.
constexpr const char* kCycleName = "?Cycle@Supreme@Supreme_Snowboarding@Housemarque@@QAIXVTime@Kernel@3@@Z";
constexpr const char* kSaveName = "?Save_Replay@Supreme@Supreme_Snowboarding@Housemarque@@QAIXPBD@Z";
constexpr const char* kReplayModeName = "?Set_Replay_Mode@Supreme@Supreme_Snowboarding@Housemarque@@QAIXXZ";
constexpr const char* kGameModeName = "?Get_Game_Mode@Supreme@Supreme_Snowboarding@Housemarque@@QAIHXZ";
// Main_Menu.dll: one update of the menus, the pause menu and the dialogs. Those run their own loop
// (Supreme.exe 0x423920 / 0x454140) without Supreme::Cycle, so F6 has to be read here as well.
constexpr const char* kMenuCycleName = "?Cycle@Menu@Main_Menu@Housemarque@@QAIXXZ";

using GhostCopyFn = void*(__fastcall*)(void* ghost, void* edx, void* rider);
using ReplayLoadFn = void(__fastcall*)(void* replay, void* edx, const char* path);
using GetterFn = void*(__fastcall*)(void* self, void* edx);
// Kernel::Time is 8 bytes, passed by value on the stack (ret 8).
using CycleFn = void(__fastcall*)(void* supreme, void* edx, uint32_t timeLow, uint32_t timeHigh);
using SaveFn = void(__fastcall*)(void* supreme, const char* path);
using ReplayModeFn = void(__fastcall*)(void* supreme);
using GameModeFn = int(__fastcall*)(void* supreme);
using MenuCycleFn = void(__fastcall*)(void* menu);

GhostCopyFn g_ghostCopy = nullptr;
ReplayLoadFn g_replayLoad = nullptr;
File g_next;  // what the next first ghost plays

std::wstring g_gameDir;
CycleFn g_cycle = nullptr;
SaveFn g_save = nullptr;
ReplayModeFn g_replayMode = nullptr;
GameModeFn g_gameMode = nullptr;
MenuCycleFn g_menuCycle = nullptr;
void* g_supreme = nullptr;  // from the last Supreme::Cycle
const unsigned char* g_inRace = nullptr;
void** g_game = nullptr;
File g_startWith;  // --replay, until it has started
int g_liveUpdates = 0;
bool g_hotkeys = false;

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

// A short path keeps any non-ANSI characters in the game folder out of the game's char path.
std::string gamePathOf(const std::wstring& existing) {
  wchar_t shortPath[MAX_PATH] = {};
  const DWORD length = GetShortPathNameW(existing.c_str(), shortPath, MAX_PATH);
  return narrow(length > 0 && length < MAX_PATH ? std::wstring(shortPath) : existing);
}

// The most recently written .dat below `folder` (relative to the game folder); empty if there is none.
std::wstring newestReplay(const std::wstring& gameDir, const std::wstring& folder) {
  namespace fs = std::filesystem;
  std::error_code error;
  std::wstring best;
  fs::file_time_type bestTime{};
  for (fs::recursive_directory_iterator it(gameDir + folder, error), end; !error && it != end; it.increment(error)) {
    std::error_code ignored;
    if (!it->is_regular_file(ignored) || _wcsicmp(it->path().extension().c_str(), L".dat") != 0) continue;
    const auto time = it->last_write_time(ignored);
    if (ignored || (!best.empty() && time <= bestTime)) continue;
    best = it->path().wstring().substr(gameDir.size());
    bestTime = time;
  }
  return best;
}

void* __fastcall ghostCopyHook(void* ghost, void* edx, void* rider) {
  void* made = g_ghostCopy(ghost, edx, rider);
  if (!made || g_next.gamePath.empty()) return made;
  const File file = g_next;
  g_next = {};
  auto getter = reinterpret_cast<GetterFn>((*reinterpret_cast<void***>(made))[kGhostReplaySlot / sizeof(void*)]);
  void* replay = getter(made, nullptr);
  if (!replay) {
    SLOG("replay: the ghost has no replay object; it keeps the live recording");
    return made;
  }
  g_replayLoad(replay, nullptr, file.gamePath.c_str());
  SLOG("replay: the ghost now plays %s", file.shown.c_str());
  return made;
}

// Points the `call rel32` at `call` to `target`. The caller has verified the bytes.
bool redirectCall(unsigned char* call, const void* target) {
  const auto rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(target) - reinterpret_cast<uintptr_t>(call + 5));
  DWORD oldProtect = 0;
  if (!VirtualProtect(call + 1, sizeof(rel), PAGE_EXECUTE_READWRITE, &oldProtect)) return false;
  memcpy(call + 1, &rel, sizeof(rel));
  VirtualProtect(call + 1, sizeof(rel), oldProtect, &oldProtect);
  FlushInstructionCache(GetCurrentProcess(), call, 5);
  return true;
}

bool installGhostHook() {
  static int state = 0;  // 0 not tried, 1 installed, -1 not possible
  if (state) return state > 0;
  state = -1;
  HMODULE game = GetModuleHandleA("Supreme_Game.dll");
  if (!game) {
    SLOG("replay: Supreme_Game.dll is not loaded; replay files can't be played");
    return false;
  }
  auto* base = reinterpret_cast<unsigned char*>(game);
  const bool expected =
      inImage(game, kGhostCallSite, sizeof(kGhostCallBytes)) && inImage(game, kGhostCopyCtor, sizeof(kSehPrologue)) &&
      inImage(game, kReplayLoad, sizeof(kSehPrologue)) &&
      inImage(game, kGhostReplayGetter, sizeof(kGhostReplayGetterBytes)) &&
      memcmp(base + kGhostCallSite, kGhostCallBytes, sizeof(kGhostCallBytes)) == 0 &&
      sehPrologueAt(base + kGhostCopyCtor) && sehPrologueAt(base + kReplayLoad) &&
      memcmp(base + kGhostReplayGetter, kGhostReplayGetterBytes, sizeof(kGhostReplayGetterBytes)) == 0;
  if (!expected) {
    SLOG("replay: Supreme_Game.dll is not the expected build; replay files can't be played");
    return false;
  }
  g_ghostCopy = reinterpret_cast<GhostCopyFn>(base + kGhostCopyCtor);
  g_replayLoad = reinterpret_cast<ReplayLoadFn>(base + kReplayLoad);

  if (!redirectCall(base + kGhostCallSite + kGhostCallOffset, reinterpret_cast<const void*>(&ghostCopyHook))) {
    SLOG("replay: VirtualProtect failed (%lu); replay files can't be played", GetLastError());
    return false;
  }
  state = 1;
  return true;
}

// Replays\ENV\TYPE\LEVEL\ for the track being ridden; empty if the game's folder string looks wrong.
std::wstring savedFolderOfTrack() {
  const char* game = static_cast<const char*>(*g_game);
  if (!game) return {};
  const char* text = nullptr;
  memcpy(&text, game + kReplaysFolderText, sizeof(text));
  std::string env, type, level;
  if (!text || !trackFromPath(std::string(text) + "/x", env, type, level)) return {};
  return L"Replays\\" + widen(env) + L"\\" + widen(type) + L"\\" + widen(level) + L"\\";
}

// `automatic`: at the end of a run, without the beep that answers F6.
void saveNow(void* supreme, bool automatic) {
  const std::wstring folder = savedFolderOfTrack();
  if (folder.empty()) {
    SLOG("replay: can't tell which track this is; nothing saved");
    MessageBeep(MB_ICONHAND);
    return;
  }
  std::error_code error;
  std::filesystem::create_directories(g_gameDir + folder, error);
  SYSTEMTIME t;
  GetLocalTime(&t);
  char name[40];
  snprintf(name, sizeof(name), "%04u%02u%02u-%02u%02u%02u.dat", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
  // The folder exists, the file doesn't yet: only the folder can be shortened.
  g_save(supreme, (gamePathOf(g_gameDir + folder) + name).c_str());

  const std::string shown = narrow(folder) + name;
  WIN32_FILE_ATTRIBUTE_DATA data{};
  if (GetFileAttributesExW((g_gameDir + folder + widen(name)).c_str(), GetFileExInfoStandard, &data) && data.nFileSizeLow) {
    SLOG("replay: %s %s (%lu bytes)", automatic ? "run over, saved" : "saved", shown.c_str(), data.nFileSizeLow);
    if (!automatic) MessageBeep(MB_OK);
  } else {
    SLOG("replay: the game did not write %s", shown.c_str());
    MessageBeep(MB_ICONHAND);
  }
}

void watchNewest(void* supreme) {
  const std::wstring folder = savedFolderOfTrack();
  const std::wstring newest = folder.empty() ? std::wstring() : newestReplay(g_gameDir, folder);
  if (g_gameMode(supreme) != 0 || newest.empty()) {
    SLOG("replay: F7: %s", newest.empty() ? "no saved replay for this track" : "already in a replay (restart the race first)");
    MessageBeep(MB_ICONHAND);
    return;
  }
  if (playInNextReplay({gamePathOf(g_gameDir + newest), narrow(newest)})) g_replayMode(supreme);
}

// True once per key press while the game has the focus.
bool pressed(int key, bool& wasDown) {
  DWORD process = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &process);
  const bool down = process == GetCurrentProcessId() && (GetAsyncKeyState(key) & 0x8000) != 0;
  const bool now = down && !wasDown;
  wasDown = down;
  return now;
}

// F6. Called from both loops; only one of them sees a given press.
void pollSaveKey() {
  static bool wasDown = false;
  if (g_hotkeys && pressed(VK_F6, wasDown)) saveNow(g_supreme, false);
}

// Supreme.exe switches to replay mode when a run is over (0x426da0, shared by every kind of game, after
// its dialogs) and for "replay" in the pause menu. The live riders, with the whole ride, still exist here.
// Our own switches call the DLL directly and don't come through this import.
void __fastcall replayModeHook(void* supreme) {
  if (*g_inRace && g_gameMode(supreme) == 0) {
    saveNow(supreme, true);
  } else {
    SLOG("replay: run over, nothing to save (in race: %d, mode %d)", *g_inRace, g_gameMode(supreme));
  }
  g_replayMode(supreme);
}

// The switch inside Supreme::Cycle (kFinishCallSite), only reached while riding. When it comes first,
// Supreme.exe's own switch finds the game already in replay mode.
void __fastcall finishHook(void* supreme) {
  saveNow(supreme, true);
  g_replayMode(supreme);
}

void __fastcall menuCycleHook(void* menu) {
  g_menuCycle(menu);
  if (g_supreme && *g_inRace) pollSaveKey();
}

void __fastcall cycleHook(void* supreme, void* edx, uint32_t timeLow, uint32_t timeHigh) {
  g_cycle(supreme, edx, timeLow, timeHigh);
  g_supreme = supreme;
  if (!*g_inRace) return;
  if (!g_startWith.gamePath.empty() && g_gameMode(supreme) == 0 && ++g_liveUpdates >= kLiveUpdates) {
    const File file = g_startWith;
    g_startWith = {};
    if (playInNextReplay(file)) g_replayMode(supreme);
  }
  pollSaveKey();
  static bool f7 = false;
  if (g_hotkeys && pressed(VK_F7, f7)) watchNewest(supreme);
}

}  // namespace

Spec parseSpec(const std::string& value) {
  Spec spec;
  const std::string v = lowerAscii(value);
  if (v == "last") {
    spec.kind = Spec::Kind::Last;
  } else if (v == "guide") {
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
  size_t track = 0;  // index of ENV
  const size_t n = parts.size();
  if (n >= 7 && lowerAscii(parts[n - 7]) == "data" && lowerAscii(parts[n - 6]) == "levels" &&
      lowerAscii(parts[n - 2]) == "replays") {
    track = n - 5;  // Data / Levels / ENV / TYPE / LEVEL / replays / FILE
  } else if (n >= 5 && lowerAscii(parts[n - 5]) == "replays") {
    track = n - 4;  // Replays / ENV / TYPE / LEVEL / FILE
  } else {
    return false;
  }
  env = parts[track];
  type = parts[track + 1];
  level = parts[track + 2];
  return true;
}

void settleLast(const std::wstring& gameDir, LaunchOptions& options) {
  for (std::string* value : {&options.replay, &options.benchmarkReplay}) {
    if (parseSpec(*value).kind != Spec::Kind::Last) continue;
    PlayOptions& play = options.play;
    // With --play: the newest of that track.
    const std::wstring folder = play.env.empty() ? std::wstring(L"Replays\\")
                                                 : L"Replays\\" + widen(play.env) + L"\\" + widen(play.type) + L"\\" +
                                                       widen(play.level) + L"\\";
    const std::string newest = narrow(newestReplay(gameDir, folder));
    if (newest.empty()) continue;  // resolve() reports it
    *value = newest;
    if (play.env.empty()) trackFromPath(newest, play.env, play.type, play.level);
  }
}

File resolve(const std::wstring& gameDir, const std::string& value, const PlayOptions& play) {
  const Spec spec = parseSpec(value);
  File file;
  if (spec.kind == Spec::Kind::Last) {
    file.shown = "(nothing saved in Replays yet: press F6 in a race)";
    return file;
  }
  if (spec.kind == Spec::Kind::Path) {
    file.shown = spec.path;
  } else {
    // play::prepare has settled the track by now (PRACTICE/Tracks/Easy if none was given).
    file.shown = "Data\\Levels\\" + play.env + "\\" + play.type + "\\" + play.level + "\\replays\\" +
                 (spec.kind == Spec::Kind::Guide ? "Guide.dat" : "Replay_" + std::to_string(spec.slot) + ".dat");
  }
  std::wstring full = isAbsolute(file.shown) ? widen(file.shown) : gameDir + widen(file.shown);
  std::replace(full.begin(), full.end(), L'/', L'\\');
  if (isFile(full)) file.gamePath = gamePathOf(full);
  return file;
}

void prepare(const std::wstring& gameDir, LaunchOptions& options) {
  if (options.replay.empty()) return;
  if (options.benchmark) {
    options.warnings.push_back("--replay is ignored with --benchmark (use --benchmark " + options.replay + ")");
    options.replay.clear();
    return;
  }
  g_startWith = resolve(gameDir, options.replay, options.play);
  if (g_startWith.gamePath.empty()) {
    options.warnings.push_back("--replay: no replay file " + g_startWith.shown + " (starting a normal ride)");
    options.replay.clear();
    return;
  }
  options.applied.push_back("replay: " + g_startWith.shown);
}

bool playInNextReplay(const File& file) {
  if (!installGhostHook()) return false;
  g_next = file;
  return true;
}

void install(const std::wstring& gameDir, const LaunchOptions& options, bool hotkeys, bool autoSave) {
  if (options.replay.empty()) g_startWith = {};
  if (g_startWith.gamePath.empty() && !hotkeys && !autoSave) return;
  HMODULE game = GetModuleHandleA("Supreme_Game.dll");
  if (!game) {
    SLOG("replay: Supreme_Game.dll is not loaded; --replay, F6 and F7 are off");
    return;
  }
  auto* base = reinterpret_cast<unsigned char*>(game);
  const unsigned char* flag = base + kRaceFlagRead;  // A0 <address> 84 C0
  const unsigned char* getter = base + kGameGetter;  // A1 <address> C3
  g_save = reinterpret_cast<SaveFn>(GetProcAddress(game, kSaveName));
  g_replayMode = reinterpret_cast<ReplayModeFn>(GetProcAddress(game, kReplayModeName));
  g_gameMode = reinterpret_cast<GameModeFn>(GetProcAddress(game, kGameModeName));
  if (!g_save || !g_replayMode || !g_gameMode || !inImage(game, kRaceFlagRead, 7) || !inImage(game, kGameGetter, 6) ||
      flag[0] != 0xA0 || flag[5] != 0x84 || flag[6] != 0xC0 || getter[0] != 0xA1 || getter[5] != 0xC3) {
    SLOG("replay: Supreme_Game.dll is not the expected build; --replay, F6 and F7 are off");
    return;
  }
  memcpy(&g_inRace, flag + 1, sizeof(g_inRace));  // relocated addresses
  memcpy(&g_game, getter + 1, sizeof(g_game));
  g_gameDir = gameDir;
  g_hotkeys = hotkeys;
  // The hook runs only once the import is patched, and the game isn't running yet.
  g_cycle = reinterpret_cast<CycleFn>(GetProcAddress(game, kCycleName));
  if (!g_cycle || !patchImport(GetModuleHandleW(nullptr), "Supreme_Game.dll", kCycleName, reinterpret_cast<void*>(&cycleHook))) {
    SLOG("replay: Supreme::Cycle import not found in the game's exe; --replay, F6 and F7 are off");
    return;
  }
  HMODULE exe = GetModuleHandleW(nullptr);
  if (hotkeys) {
    HMODULE menu = GetModuleHandleA("Main_Menu.dll");
    g_menuCycle = menu ? reinterpret_cast<MenuCycleFn>(GetProcAddress(menu, kMenuCycleName)) : nullptr;
    if (!g_menuCycle || !patchImport(exe, "Main_Menu.dll", kMenuCycleName, reinterpret_cast<void*>(&menuCycleHook))) {
      SLOG("replay: Menu::Cycle import not found; F6 does nothing while a menu is open");
    }
  }
  if (autoSave && !patchImport(exe, "Supreme_Game.dll", kReplayModeName, reinterpret_cast<void*>(&replayModeHook))) {
    SLOG("replay: Supreme::Set_Replay_Mode import not found; finished runs are not saved");
    autoSave = false;
  }
  if (autoSave && (!inImage(game, kFinishCallSite, sizeof(kFinishCallBytes)) ||
                   memcmp(base + kFinishCallSite, kFinishCallBytes, sizeof(kFinishCallBytes)) != 0 ||
                   !redirectCall(base + kFinishCallSite + kFinishCallOffset, reinterpret_cast<const void*>(&finishHook)))) {
    SLOG("replay: the switch in Supreme::Cycle was not patched; finished --play runs are not saved");
  }
  SLOG("replay: installed (%s, %s%s)", hotkeys ? "F6 saves, F7 shows the newest saved replay" : "keys off",
       autoSave ? "finished runs are saved" : "finished runs are not saved",
       g_startWith.gamePath.empty() ? "" : (", starting with " + g_startWith.shown).c_str());
}

}  // namespace supreme::replay
