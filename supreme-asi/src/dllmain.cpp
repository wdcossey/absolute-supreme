#include <windows.h>

#include <string>

#include "config.hpp"
#include "dialog_skip.hpp"
#include "dinput_filter.hpp"
#include "log.hpp"

namespace {

std::wstring exePath() {
  wchar_t path[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  return path;
}

std::wstring directoryOf(const std::wstring& path) { return path.substr(0, path.find_last_of(L"\\/") + 1); }
std::wstring fileNameOf(const std::wstring& path) { return path.substr(path.find_last_of(L"\\/") + 1); }

void start() {
  const std::wstring exe = exePath();
  const std::wstring dir = directoryOf(exe);
  const supreme::Config config = supreme::loadConfig(dir + L"Supreme.ini");
  supreme::log::init(dir + L"Supreme.log", config.enableLog);

  const std::wstring exeName = fileNameOf(exe);
  if (_wcsnicmp(exeName.c_str(), L"Supreme", 7) != 0) {  // Supreme.exe, Supreme_v1.035.exe, SupremeDemo.exe
    SLOG("Supreme.asi loaded into %ls (pid %lu): not the game, staying idle", exeName.c_str(), GetCurrentProcessId());
    return;
  }

  SLOG("==== Supreme.asi loaded (pid %lu)", GetCurrentProcessId());

  if (config.skipConfigDialog) {
    supreme::dialog::install();
  }

  if (config.deviceFilter != supreme::DeviceFilter::All) {
    supreme::dinput::install(config.deviceFilter);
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
