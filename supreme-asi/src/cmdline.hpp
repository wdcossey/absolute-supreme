#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace supreme {

// Lower-case, forward-slash path relative to the game folder, e.g. "data/detail_config.txt".
using RelativePath = std::string;

struct FileOverride {
  std::map<std::string, std::string> keys;  // key -> raw value written as "key\t= value;"
  bool replaceWhole = false;                // replace the entire file content with `content`
  std::string content;
  // Optional whole-text rewrite applied after the key overrides (e.g. the music path fix).
  std::function<std::string(const std::string&)> transform;
  std::string transformName;
};

struct LaunchOptions {
  std::map<RelativePath, FileOverride> files;
  std::map<std::string, std::string> ini;  // "section.key" (lower case) -> value, overrides Supreme.ini
  bool showConfigDialog = false;
  bool help = false;
  std::vector<std::string> applied;   // human-readable list of what was set, for the log
  std::vector<std::string> warnings;  // unknown flags, bad values
};

LaunchOptions parseCommandLine();
std::string usageText();

}  // namespace supreme
