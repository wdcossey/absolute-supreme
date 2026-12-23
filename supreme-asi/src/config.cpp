#include "config.hpp"

#include <windows.h>

#include <cstdlib>

namespace supreme {
namespace {

std::wstring widen(const char* ascii) {
  std::wstring out;
  for (; *ascii; ++ascii) out.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*ascii)));
  return out;
}

class IniReader {
 public:
  IniReader(const std::wstring& path, const std::map<std::string, std::string>& overrides)
      : path_(path), overrides_(overrides) {}

  std::string get(const char* section, const char* key, const char* fallback) const {
    std::string id = std::string(section) + "." + key;
    for (auto& c : id) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    if (const auto it = overrides_.find(id); it != overrides_.end()) return it->second;

    wchar_t value[256] = {};
    GetPrivateProfileStringW(widen(section).c_str(), widen(key).c_str(), widen(fallback).c_str(), value, 256,
                             path_.c_str());
    char narrowValue[256] = {};
    WideCharToMultiByte(CP_ACP, 0, value, -1, narrowValue, sizeof(narrowValue), nullptr, nullptr);
    return narrowValue;
  }

  bool getBool(const char* section, const char* key, bool fallback) const {
    const std::string v = get(section, key, fallback ? "1" : "0");
    return !(v == "0" || _stricmp(v.c_str(), "false") == 0 || _stricmp(v.c_str(), "off") == 0 ||
             _stricmp(v.c_str(), "no") == 0);
  }

 private:
  std::wstring path_;
  const std::map<std::string, std::string>& overrides_;
};

}  // namespace

Config loadConfig(const std::wstring& iniPath, const std::map<std::string, std::string>& overrides) {
  const IniReader ini(iniPath, overrides);
  Config config;
  config.enableLog = ini.getBool("General", "EnableLog", true);
  config.engineLog = ini.getBool("General", "EngineLog", false);
  config.profile = ini.getBool("General", "Profile", false);
  config.benchmarkNotepad = _stricmp(ini.get("General", "Benchmark", "exit").c_str(), "notepad") == 0;
  config.replayKeys = ini.getBool("General", "ReplayKeys", true);
  config.autoSaveReplays = ini.getBool("General", "AutoSaveReplays", true);
  config.skipConfigDialog = ini.getBool("General", "SkipConfigDialog", true);
  // [CD] Redirect; [Music] FixPaths is the older name of the same switch.
  config.musicFixPaths = ini.getBool("CD", "Redirect", ini.getBool("Music", "FixPaths", true));
  config.fixStockData = ini.getBool("Fixes", "StockData", true);
  config.rivalsFallback = ini.getBool("Fixes", "RivalsFallback", true);
  config.keepScreenshots = ini.getBool("Fixes", "KeepScreenshots", true);
  config.steadyClock = ini.getBool("Fixes", "SteadyClock", true);

  config.renderer = ini.get("Display", "Renderer", "DirectX7");
  config.widescreen = ini.get("Display", "Widescreen", "auto");
  config.widenOverlays = _stricmp(ini.get("Display", "Overlays", "keep").c_str(), "stretch") != 0;
  config.widenMenus = _stricmp(ini.get("Display", "Menus", "stretch").c_str(), "keep") == 0;

  config.controllerEnabled = ini.getBool("Controller", "Enabled", true);
  config.padJump = atoi(ini.get("Controller", "Jump", "2").c_str());
  config.padTrick = atoi(ini.get("Controller", "Trick", "3").c_str());
  config.padJumpTricks = ini.getBool("Controller", "JumpTricks", true);
  config.padBoost = atoi(ini.get("Controller", "Boost", "1").c_str());
  config.padMenu = atoi(ini.get("Controller", "Menu", "10").c_str());
  config.padCameraF1 = atoi(ini.get("Controller", "CameraF1", "5").c_str());
  config.padCameraF2 = atoi(ini.get("Controller", "CameraF2", "6").c_str());
  config.padDpad = ini.getBool("Controller", "DPad", true);
  config.padMenus = ini.getBool("Controller", "Menus", true);
  config.padRace = ini.getBool("Controller", "Race", false);
  config.padGameWinmm = ini.getBool("Controller", "GameWinmmPad", false);

  const std::string filter = ini.get("DirectInput", "DeviceFilter", "joysticks");
  if (_stricmp(filter.c_str(), "all") == 0) {
    config.deviceFilter = DeviceFilter::All;
  } else if (_stricmp(filter.c_str(), "system") == 0) {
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
