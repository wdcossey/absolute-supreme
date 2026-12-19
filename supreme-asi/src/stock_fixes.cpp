#include "stock_fixes.hpp"

#include <cstring>
#include <iterator>
#include <string>

#include "log.hpp"

namespace supreme::fixes {

namespace {

struct KeyFix {
  const char* file;   // relative to the game folder, lower case, forward slashes
  const char* key;
  const char* value;  // raw, written as "key\t= value;"
};

// Pre-baked terrain shadow maps (GitHub issue #1). The engine appends ".bin" to the path.
//  - Village Medium / Hard, day and cloudy, load Easy's map although their own ship
//    (Medium's terrain is a different size altogether; Hard differs where its objects stand).
//  - Forest Medium day names "Tracks/Easy/medium/shadow.qua", which doesn't exist.
//  - Alpine Hard (all weathers) and Medium cloudy / sunset ship no map. All three Alpine
//    courses share one mountain, and Medium's own maps differ from Easy's in under 0.2% of
//    texels, so Easy's map for the same weather stands in.
constexpr KeyFix kFixes[] = {
    {"data/levels/village/tracks/hard/day/level_data.txt", "shadow_map_file",
     "\"data/levels/village/tracks/hard/day/shadow.qua\""},
    {"data/levels/village/tracks/hard/cloudy/level_data.txt", "shadow_map_file",
     "\"data/levels/village/tracks/hard/cloudy/shadow.qua\""},
    {"data/levels/village/tracks/medium/day/level_data.txt", "shadow_map_file",
     "\"data/levels/village/tracks/medium/day/shadow.qua\""},
    {"data/levels/village/tracks/medium/cloudy/level_data.txt", "shadow_map_file",
     "\"data/levels/village/tracks/medium/cloudy/shadow.qua\""},
    {"data/levels/forest/tracks/medium/day/level_data.txt", "shadow_map_file",
     "\"data/levels/forest/tracks/medium/day/shadow.qua\""},
    {"data/levels/alpine/tracks/hard/day/level_data.txt", "shadow_map_file",
     "\"data/levels/alpine/tracks/easy/day/shadow.qua\""},
    {"data/levels/alpine/tracks/hard/night/level_data.txt", "shadow_map_file",
     "\"data/levels/alpine/tracks/easy/night/shadow.qua\""},
    {"data/levels/alpine/tracks/hard/sunset/level_data.txt", "shadow_map_file",
     "\"data/levels/alpine/tracks/easy/sunset/shadow.qua\""},
    {"data/levels/alpine/tracks/hard/cloudy/level_data.txt", "shadow_map_file",
     "\"data/levels/alpine/tracks/easy/cloudy/shadow.qua\""},
    {"data/levels/alpine/tracks/medium/sunset/level_data.txt", "shadow_map_file",
     "\"data/levels/alpine/tracks/easy/sunset/shadow.qua\""},
    {"data/levels/alpine/tracks/medium/cloudy/level_data.txt", "shadow_map_file",
     "\"data/levels/alpine/tracks/easy/cloudy/shadow.qua\""},
};

}  // namespace

int addStockDataFixes(std::map<RelativePath, FileOverride>& files) {
  int added = 0;
  for (const KeyFix& fix : kFixes) {
    FileOverride& o = files[fix.file];
    if (o.replaceWhole) continue;  // the player replaced the whole file
    bool present = false;
    for (const auto& [k, v] : o.keys) present = present || _stricmp(k.c_str(), fix.key) == 0;
    if (present) continue;  // the player's --file override wins
    o.keys[fix.key] = fix.value;
    ++added;
  }
  SLOG("Stock data fixes: %d of %d applied (shadow maps, issue #1)", added, static_cast<int>(std::size(kFixes)));
  return added;
}

}  // namespace supreme::fixes
