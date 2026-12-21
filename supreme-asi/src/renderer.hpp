#pragma once
#include <map>
#include <string>

#include "cmdline.hpp"

namespace supreme::renderer {

// The renderer drivers the game ships (sr.dll loads srDD_<name>.dll).
// Returns the canonical spelling ("DirectX7", ...) or an empty string if `name` is not one of them.
std::string canonicalName(const std::string& name);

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
// sseOnModernCpus ([Fixes] SSEPipeline): srVP_KNI.dll (the SSE pipeline, highest priority) only accepts
// CPU family 6, model 7 (the 1999 Pentium III "Katmai"), so every later CPU, and Rosetta, gets the x87/MMX
// srVP_PentiumII. When set, that check is patched in memory (only after its bytes are verified) so KNI
// accepts any CPU; KNI's own SSE and timing tests still run.
void install(const std::string& driver, bool sseOnModernCpus = false);

}  // namespace supreme::renderer
