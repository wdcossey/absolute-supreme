#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "cmdline.hpp"
#include "config.hpp"
#include "controller.hpp"
#include "crash_report.hpp"
#include "dialog_skip.hpp"
#include "dinput_filter.hpp"
#include "engine_log.hpp"
#include "file_redirect.hpp"
#include "file_versions.hpp"
#include "supreme_version.h"
#include "game_config.hpp"
#include "instant_play.hpp"
#include "benchmark.hpp"
#include "log.hpp"
#include "profiler.hpp"
#include "renderer.hpp"
#include "replay.hpp"
#include "screenshots.hpp"
#include "stock_fixes.hpp"
#include "timer_fix.hpp"
#include "vulkan_window.hpp"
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
  return supreme::readGameConfigValue(dir, file, key);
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
  supreme::versions::logAll(directoryOf(exePath()));
  if (!g_options.warnings.empty()) {
    std::string text = "Some command-line options were not understood:\n\n";
    for (const auto& w : g_options.warnings) text += "  " + w + "\n";
    text += "\nThe game will start without them. Use --help for the list of options.";
    MessageBoxA(nullptr, text.c_str(), "Supreme Snowboarding - Supreme.asi", MB_OK | MB_ICONWARNING);
  }
  supreme::crash::install();
  for (const auto& [key, value] : supreme::renderer::checkDriver(directoryOf(exePath()))) {
    supreme::files::setKey("rd_config.txt", key, value);
  }
  if (g_config.engineLog) {
    // The engine truncates HMGEHLOG.TXT at every start: keep the previous run's (a crash's) as .prev.
    MoveFileExW(L"HMGEHLOG.TXT", L"HMGEHLOG.prev.TXT", MOVEFILE_REPLACE_EXISTING);
    supreme::engine::enableLogging();
  }
  if (g_config.profile) supreme::profiler::startForCurrentThread();  // this is the game's WinMain thread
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

  SLOG("==== Supreme.asi %s loaded (pid %lu)", SUPREME_BUILD_VERSION, GetCurrentProcessId());
  checkTextureSets(dir);
  supreme::replay::settleLast(dir, g_options);  // before play::prepare: it may name the track
  supreme::play::prepare(dir, g_options);  // still in DllMain: before Supreme.exe's CRT reads the command line
  supreme::benchmark::prepare(dir, g_options);  // after play::prepare: the track is settled
  supreme::replay::prepare(dir, g_options);
  SLOG("Command line: %s", GetCommandLineA());
  for (const auto& line : options.applied) SLOG("  option: %s", line.c_str());
  for (const auto& line : options.warnings) SLOG("  WARNING: %s", line.c_str());

  supreme::dialog::install({g_config.skipConfigDialog, options.showConfigDialog, &onGameMain});
  const std::string driver = supreme::renderer::prepare(dir, {g_config.renderer}, g_options.files);
  if (g_config.fixStockData) supreme::fixes::addStockDataFixes(dir, g_options.files);
  supreme::files::install(dir, options.files, g_config.musicFixPaths);
  supreme::renderer::install(_stricmp(g_config.renderer.c_str(), "config") == 0 ? std::string() : driver);
  if (supreme::renderer::isOurs(driver)) supreme::vulkan_window::install();  // DPI awareness, quit on close
  if (g_config.rivalsFallback) {
    supreme::play::installRivalsFallback();
  } else {
    SLOG("rivals fallback: off (RivalsFallback = 0)");
  }
  supreme::benchmark::install(g_options);
  supreme::benchmark::installOutput(dir, g_config.benchmarkNotepad);
  supreme::benchmark::installRestartGuard(g_options, g_config.benchmarkNotepad);
  if (g_config.keepScreenshots) supreme::screenshots::install(dir);
  if (g_config.steadyClock) supreme::timer::install();
  supreme::replay::install(dir, g_options, g_config.replayKeys, g_config.autoSaveReplays);
  const bool pillarbox = _stricmp(g_config.widescreen.c_str(), "pillarbox") == 0;
  supreme::widescreen::install(
      {pillarbox ? 0.0 : widescreenAspect(dir), g_config.widenOverlays, g_config.widenMenus, pillarbox});
  supreme::controller::install({g_config.controllerEnabled, g_config.padJump, g_config.padTrick, g_config.padJumpTricks,
                                g_config.padBoost,
                                g_config.padMenu, g_config.padCameraF1, g_config.padCameraF2, g_config.padDpad,
                                g_config.padMenus, g_config.padRace, g_config.padGameWinmm});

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
