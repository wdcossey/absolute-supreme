#include "config.hpp"

#include <windows.h>

namespace supreme {

Config loadConfig(const std::wstring& iniPath) {
  Config config;
  const wchar_t* ini = iniPath.c_str();

  config.enableLog = GetPrivateProfileIntW(L"General", L"EnableLog", 1, ini) != 0;
  config.skipConfigDialog = GetPrivateProfileIntW(L"General", L"SkipConfigDialog", 1, ini) != 0;

  wchar_t filter[32] = {};
  GetPrivateProfileStringW(L"DirectInput", L"DeviceFilter", L"joysticks", filter, 32, ini);
  if (_wcsicmp(filter, L"all") == 0) {
    config.deviceFilter = DeviceFilter::All;
  } else if (_wcsicmp(filter, L"system") == 0) {
    config.deviceFilter = DeviceFilter::System;
  } else {
    config.deviceFilter = DeviceFilter::Joysticks;
  }
  return config;
}

const char* toString(DeviceFilter filter) {
  switch (filter) {
    case DeviceFilter::All: return "all";
    case DeviceFilter::System: return "system";
    case DeviceFilter::Joysticks: return "joysticks";
  }
  return "?";
}

}  // namespace supreme
