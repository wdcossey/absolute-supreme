#include <windows.h>

#include <string>

#include "cmdline.hpp"
#include "config.hpp"
#include "dialog_skip.hpp"
#include "dinput_filter.hpp"
#include "engine_log.hpp"
#include "file_redirect.hpp"
#include "log.hpp"
#include "music_fix.hpp"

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

  SLOG("==== Supreme.asi loaded (pid %lu)", GetCurrentProcessId());
  SLOG("Command line: %s", GetCommandLineA());
  for (const auto& line : options.applied) SLOG("  option: %s", line.c_str());
  for (const auto& line : options.warnings) SLOG("  WARNING: %s", line.c_str());

  supreme::dialog::install({g_config.skipConfigDialog, options.showConfigDialog, &onGameMain});
  auto fileOverrides = options.files;
  if (g_config.musicFixPaths) {
    auto music = supreme::music::makeOverride(dir);
    if (music.transform) {
      auto& target = fileOverrides["data/music/music_config.txt"];
      target.transform = music.transform;
      target.transformName = music.transformName;
    }
  }
  supreme::files::install(dir, fileOverrides);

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
