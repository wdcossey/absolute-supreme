#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "cmdline.hpp"
#include "config.hpp"
#include "controller.hpp"
#include "dialog_skip.hpp"
#include "dinput_filter.hpp"
#include "engine_log.hpp"
#include "file_redirect.hpp"
#include "instant_play.hpp"
#include "log.hpp"
#include "stock_fixes.hpp"
#include "widescreen.hpp"

namespace {

supreme::Config g_config;
supreme::LaunchOptions g_options;

std::wstring exePath() {
  wchar_t path[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  return path;
}

std::wstring directoryOf(const std::wstring& path) { return path.substr(0, path.find_last_of(L"\\/") + 1); }
std::wstring fileNameOf(const std::wstring& path) { return path.substr(path.find_last_of(L"\\/") + 1); }

// Reads `key = value;` from one of the game's text configs, letting a launch override win.
std::string gameConfigValue(const std::wstring& dir, const char* file, const char* key) {
  if (const auto f = g_options.files.find(file); f != g_options.files.end()) {
    if (const auto k = f->second.keys.find(key); k != f->second.keys.end()) return k->second;
  }
  std::wstring path = dir;
  for (const char* c = file; *c; ++c) path.push_back(*c == '/' ? L'\\' : static_cast<wchar_t>(*c));
  FILE* in = nullptr;
  if (_wfopen_s(&in, path.c_str(), L"r") != 0 || !in) return {};
  std::string value;
  char line[256];
  const size_t keyLength = strlen(key);
  while (fgets(line, sizeof(line), in)) {
    const char* p = line;
    while (*p == ' ' || *p == '\t') ++p;
    if (_strnicmp(p, key, keyLength) != 0) continue;
    p += keyLength;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p != '=') continue;
    ++p;
    while (*p == ' ' || *p == '\t' || *p == '"') ++p;
    while (*p && *p != ';' && *p != '"' && *p != '\r' && *p != '\n') value.push_back(*p++);
    while (!value.empty() && value.back() == ' ') value.pop_back();
    break;
  }
  fclose(in);
  return value;
}

double widescreenAspect(const std::wstring& dir) {
  const std::string& setting = g_config.widescreen;
  if (_stricmp(setting.c_str(), "off") == 0) return 0.0;
  if (const auto colon = setting.find(':'); colon != std::string::npos) {
    const double w = atof(setting.substr(0, colon).c_str());
    const double h = atof(setting.substr(colon + 1).c_str());
    return h > 0 ? w / h : 0.0;
  }
  const double w = atof(gameConfigValue(dir, "rd_config.txt", "width").c_str());
  const double h = atof(gameConfigValue(dir, "rd_config.txt", "height").c_str());
  return h > 0 ? w / h : 0.0;
}

// Runs once Supreme.exe's WinMain is executing (all DLLs initialised): safe for
// message boxes and for calling into the Housemarque DLLs.
void onGameMain() {
  if (g_options.help) {
    MessageBoxA(nullptr, supreme::usageText().c_str(), "Supreme Snowboarding - Supreme.asi", MB_OK | MB_ICONINFORMATION);
    ExitProcess(0);
  }
  if (!g_options.warnings.empty()) {
    std::string text = "Some command-line options were not understood:\n\n";
    for (const auto& w : g_options.warnings) text += "  " + w + "\n";
    text += "\nThe game will start without them. Use --help for the list of options.";
    MessageBoxA(nullptr, text.c_str(), "Supreme Snowboarding - Supreme.asi", MB_OK | MB_ICONWARNING);
  }
  if (g_config.engineLog) supreme::engine::enableLogging();
}

// A full install has every texture set (hires / medres / lores / vlores, in 24bit and 256). A trimmed
// copy without the medres sets still runs, but every texture without a hires version then falls back to
// the blurrier lores set (GitHub issue #20), so say so in the log.
void checkTextureSets(const std::wstring& dir) {
  const DWORD attributes = GetFileAttributesW((dir + L"Data\\General\\Ground_Textures\\medres").c_str());
  if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) return;
  SLOG("WARNING: Data\\General\\Ground_Textures\\medres is missing. This looks like a trimmed install: textures "
       "without a hires version will use the lores set. Add the missing texture files from the CD (README, "
       "'Install the game').");
}

void start() {
  const std::wstring exe = exePath();
  const std::wstring dir = directoryOf(exe);
  const std::wstring exeName = fileNameOf(exe);
  const bool isGame = _wcsnicmp(exeName.c_str(), L"Supreme", 7) == 0;  // Supreme.exe, Supreme_v1.035.exe, ...

  if (isGame) g_options = supreme::parseCommandLine();
  const supreme::LaunchOptions& options = g_options;
  g_config = supreme::loadConfig(dir + L"Supreme.ini", options.ini);
  supreme::log::init(dir + L"Supreme.log", g_config.enableLog);

  if (!isGame) {
    SLOG("Supreme.asi loaded into %ls (pid %lu): not the game, staying idle", exeName.c_str(), GetCurrentProcessId());
    return;
  }

  SLOG("==== Supreme.asi %s loaded (pid %lu)", SUPREME_VERSION, GetCurrentProcessId());
  checkTextureSets(dir);
  supreme::play::prepare(dir, g_options);  // still in DllMain: before Supreme.exe's CRT reads the command line
  SLOG("Command line: %s", GetCommandLineA());
  for (const auto& line : options.applied) SLOG("  option: %s", line.c_str());
  for (const auto& line : options.warnings) SLOG("  WARNING: %s", line.c_str());

  supreme::dialog::install({g_config.skipConfigDialog, options.showConfigDialog, &onGameMain});
  if (g_config.fixStockData) supreme::fixes::addStockDataFixes(dir, g_options.files);
  supreme::files::install(dir, options.files, g_config.musicFixPaths);
  const bool pillarbox = _stricmp(g_config.widescreen.c_str(), "pillarbox") == 0;
  supreme::widescreen::install(
      {pillarbox ? 0.0 : widescreenAspect(dir), g_config.widenOverlays, g_config.widenMenus, pillarbox});
  supreme::controller::install({g_config.controllerEnabled, g_config.padJump, g_config.padTrick, g_config.padJumpTricks,
                                g_config.padBoost,
                                g_config.padMenu, g_config.padCameraF1, g_config.padCameraF2, g_config.padDpad,
                                g_config.padMenus, g_config.padRace});

  if (g_config.deviceFilter != supreme::DeviceFilter::All) {
    supreme::dinput::install(g_config.deviceFilter);
  } else {
    SLOG("DirectInput filter disabled (DeviceFilter = all)");
  }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(module);
    start();
  }
  return TRUE;
}
