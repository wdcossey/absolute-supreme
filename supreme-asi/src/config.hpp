#pragma once
#include <map>
#include <string>

namespace supreme {

enum class DeviceFilter { All, Joysticks, System };

struct Config {
  bool enableLog = true;
  bool engineLog = false;
  bool skipConfigDialog = true;
  bool musicFixPaths = true;
  DeviceFilter deviceFilter = DeviceFilter::Joysticks;
  std::string widescreen = "auto";  // auto (from the game resolution), off, or W:H such as 21:9
  bool widenOverlays = true;        // HUD / loading images keep their proportions
};

// `overrides` maps "section.key" (lower case) to a value and wins over the .ini file.
Config loadConfig(const std::wstring& iniPath, const std::map<std::string, std::string>& overrides);
const char* toString(DeviceFilter filter);

}  // namespace supreme
