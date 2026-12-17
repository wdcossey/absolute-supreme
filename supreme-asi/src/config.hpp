#pragma once
#include <string>

namespace supreme {

enum class DeviceFilter { All, Joysticks, System };

struct Config {
  bool enableLog = true;
  DeviceFilter deviceFilter = DeviceFilter::Joysticks;
};

Config loadConfig(const std::wstring& iniPath);
const char* toString(DeviceFilter filter);

}  // namespace supreme
