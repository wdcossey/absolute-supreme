#include "instant_play.hpp"

#include <windows.h>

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
  if (play.rivals >= 0) {
    setKey(options, kAiConfig, "ai_player_count", std::to_string(play.rivals));
  } else if (play.viaFlag) {
    setKey(options, kAiConfig, "ai_player_count", "0");
  }

  if (play.viaFlag) insertInstantPlayFlag();
}

}  // namespace supreme::play
