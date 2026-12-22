#pragma once
#include <map>
#include <string>

#include "cmdline.hpp"

namespace supreme::renderer {

// The renderer drivers the game ships, and our own (sr.dll loads srDD_<name>.dll).
// Returns the canonical spelling ("DirectX7", ...) or an empty string if `name` is not one of them.
// "DirectX9" is accepted as another name for D3D9.
std::string canonicalName(const std::string& name);

// Our own drivers (srdd/): Vulkan and D3D9. Takes a canonical name.
bool isOurs(const std::string& driver);

struct Options {
  std::string renderer;  // [Display] Renderer: a driver name, or "config" (use rd_config.txt as it is)
};

// Runs from DllMain, before the game reads rd_config.txt:
//  - rd_config.txt is written by Display_Config.exe, not by the installer. With the dialog skipped a fresh
//    install has none and the game stops with "Cant open config file", so create one with safe defaults.
//  - Pin the renderer: if rd_config.txt names another driver, override api_name (and card_id) for this
//    launch through the file redirect. A --renderer / --card override on the command line wins.
// Returns the driver the game will load ("" when Renderer = config and rd_config.txt names none).
std::string prepare(const std::wstring& gameDir, const Options& options,
                    std::map<RelativePath, FileOverride>& files);

// Hooks sr.dll's LoadLibrary / GetProcAddress imports: loads of the other srDD_*.dll drivers are refused
// (only `driver` is loaded, so OpenGL / Glide / software never initialise), the srVP_* (CPU-specific vertex
// pipeline) probes are logged, and the driver's device list is written to Supreme.log once the game has
// opened its device. A card_id beyond the end of the list (another PC or monitor setup, Wine) is reported
// with the list, since the game then stops. An empty `driver` only logs.
void install(const std::string& driver);

}  // namespace supreme::renderer
