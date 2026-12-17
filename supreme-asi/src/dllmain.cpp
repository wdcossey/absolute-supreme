#include <windows.h>

#include <string>

#include "config.hpp"
#include "dinput_filter.hpp"
#include "log.hpp"

namespace {

std::wstring gameDirectory() {
  wchar_t path[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  std::wstring dir(path);
  return dir.substr(0, dir.find_last_of(L"\\/") + 1);
}

void start() {
  const std::wstring dir = gameDirectory();
  const supreme::Config config = supreme::loadConfig(dir + L"Supreme.ini");
  supreme::log::init(dir + L"Supreme.log", config.enableLog);

  SLOG("==== Supreme.asi loaded (pid %lu)", GetCurrentProcessId());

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
