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
  bool fixStockData = true;          // [Fixes] StockData: correct mistakes in the shipped data at load time
  bool profile = false;              // [General] Profile: sample the game thread, log where its time goes
  bool benchmarkNotepad = false;     // [General] Benchmark = notepad: open benchmark.txt and keep running, as stock; exit: end the game
  bool replayKeys = true;            // [General] ReplayKeys: F6 saves a replay, F7 shows the newest saved one
  bool autoSaveReplays = true;       // [General] AutoSaveReplays: save every run when it is over
  bool rivalsFallback = true;        // [Fixes] RivalsFallback: -p rivals take a random AI path, not assert
  bool keepScreenshots = true;       // [Fixes] KeepScreenshots: F4 numbering continues after the existing files
  bool steadyClock = true;           // [Fixes] SteadyClock: sr.dll's clock readings never go backwards
  DeviceFilter deviceFilter = DeviceFilter::Joysticks;
  std::string renderer = "DirectX7";  // [Display] Renderer: driver to use whatever rd_config.txt says, or "config"
  std::string widescreen = "auto";  // auto (from the game resolution), off, pillarbox, or W:H such as 21:9
  bool widenOverlays = true;        // race HUD keeps its proportions
  bool widenMenus = false;          // menus / loading images (flat 4:3 art) are stretched
  bool controllerEnabled = true;    // our pad reader (separate trick button, D-pad, menus)
  int padJump = 2, padTrick = 3, padBoost = 1, padMenu = 10, padCameraF1 = 5, padCameraF2 = 6;
  bool padJumpTricks = true;
  bool padDpad = true, padMenus = true, padRace = false;
  bool padGameWinmm = false;
};

// `overrides` maps "section.key" (lower case) to a value and wins over the .ini file.
Config loadConfig(const std::wstring& iniPath, const std::map<std::string, std::string>& overrides);
const char* toString(DeviceFilter filter);

}  // namespace supreme
