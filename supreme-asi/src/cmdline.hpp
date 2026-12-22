#pragma once
#include <map>
#include <string>
#include <vector>

namespace supreme {

// Lower-case, forward-slash path relative to the game folder, e.g. "data/detail_config.txt".
using RelativePath = std::string;

struct FileOverride {
  // key -> raw value written as "key\t= value;". A key may be block-scoped ("Block.key",
  // "Outer.Inner.key"); see files::mergeConfig in file_redirect.hpp.
  std::map<std::string, std::string> keys;
  bool replaceWhole = false;                // replace the entire file content with `content`
  std::string content;
};

// Instant play: the game's developer -p flag (skip the menus, straight onto a track).
struct PlayOptions {
  bool enabled = false;   // -p or --play given
  bool viaFlag = false;   // --play given (we add -p to the game's command line if needed)
  std::string env, type, level, time;
  int rivals = -1;        // -1: not set
};

struct LaunchOptions {
  std::map<RelativePath, FileOverride> files;
  std::map<std::string, std::string> ini;  // "section.key" (lower case) -> value, overrides Supreme.ini
  PlayOptions play;
  bool benchmark = false;       // --benchmark: the game's benchmark mode (see benchmark.hpp)
  std::string benchmarkReplay;  // --benchmark WHAT: the replay to measure; empty: a live run
  std::string replay;           // --replay WHAT: start in this replay (see replay.hpp)
  bool showConfigDialog = false;
  bool help = false;
  std::vector<std::string> applied;   // human-readable list of what was set, for the log
  std::vector<std::string> warnings;  // unknown flags, bad values
};

LaunchOptions parseCommandLine();
// The same for an argument list without the program name (parseCommandLine uses it; tests too).
LaunchOptions parseArguments(const std::vector<std::string>& args);
std::string usageText();

}  // namespace supreme
