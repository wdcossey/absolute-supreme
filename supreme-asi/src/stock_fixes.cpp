#include "stock_fixes.hpp"

#include <windows.h>

#include <cstring>
#include <iterator>
#include <string>

#include "file_redirect.hpp"
#include "log.hpp"

namespace supreme::fixes {

namespace {

struct KeyFix {
  const char* file;   // relative to the game folder, lower case, forward slashes
  const char* key;    // "key" or block-scoped "Block.key" (see files::mergeConfig)
  const char* value;  // raw, written as "key\t= value;"
  const char* unlessExists = nullptr;  // skip the fix if this file (relative, like `file`) is there
};

// Pre-baked terrain shadow maps (GitHub issue #1). The engine appends ".bin" to the path.
//  - Village Medium / Hard, day and cloudy, load Easy's map although their own ship
//    (Medium's terrain is a different size altogether; Hard differs where its objects stand).
//  - Forest Medium day names "Tracks/Easy/medium/shadow.qua", which doesn't exist.
//  - Alpine: a full CD install has the course's own map for Hard day / night / cloudy and Medium
//    cloudy / sunset (Level_Data names them correctly); trimmed installs don't, and Hard sunset is
//    missing everywhere. Only where the course's own map is missing, Easy's map for the same
//    weather stands in: all three Alpine courses share one mountain, and Medium's own maps differ
//    from Easy's in under 0.2% of texels.
//  - Village Easy day / cloudy ship maps of the wrong size (320x1088, Hard's; the terrain needs
//    448x1536), and the engine drops a wrong-size map: no baked shadows (issue #23). No correct
//    map ships, so these point at a file that doesn't exist yet: the game then generates the map
//    from the level's sun and objects and saves it there on the first run (one new file per
//    weather, added next to the shipped one). Its generator reproduces the shipped maps closely
//    (maps it made for Alpine match the shipped Easy ones in 84-96% of shadowed texels).
constexpr KeyFix kFixes[] = {
    {"data/levels/village/tracks/easy/day/level_data.txt", "shadow_map_file",
     "\"data/levels/village/tracks/easy/day/shadow_generated.qua\""},
    {"data/levels/village/tracks/easy/cloudy/level_data.txt", "shadow_map_file",
     "\"data/levels/village/tracks/easy/cloudy/shadow_generated.qua\""},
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
     "\"data/levels/alpine/tracks/easy/day/shadow.qua\"", "data/levels/alpine/tracks/hard/day/shadow.qua.bin"},
    {"data/levels/alpine/tracks/hard/night/level_data.txt", "shadow_map_file",
     "\"data/levels/alpine/tracks/easy/night/shadow.qua\"", "data/levels/alpine/tracks/hard/night/shadow.qua.bin"},
    {"data/levels/alpine/tracks/hard/sunset/level_data.txt", "shadow_map_file",
     "\"data/levels/alpine/tracks/easy/sunset/shadow.qua\"", "data/levels/alpine/tracks/hard/sunset/shadow.qua.bin"},
    {"data/levels/alpine/tracks/hard/cloudy/level_data.txt", "shadow_map_file",
     "\"data/levels/alpine/tracks/easy/cloudy/shadow.qua\"", "data/levels/alpine/tracks/hard/cloudy/shadow.qua.bin"},
    {"data/levels/alpine/tracks/medium/sunset/level_data.txt", "shadow_map_file",
     "\"data/levels/alpine/tracks/easy/sunset/shadow.qua\"", "data/levels/alpine/tracks/medium/sunset/shadow.qua.bin"},
    {"data/levels/alpine/tracks/medium/cloudy/level_data.txt", "shadow_map_file",
     "\"data/levels/alpine/tracks/easy/cloudy/shadow.qua\"", "data/levels/alpine/tracks/medium/cloudy/shadow.qua.bin"},
};

bool exists(const std::wstring& gameDir, const char* relative) {
  std::wstring path = gameDir;
  for (const char* c = relative; *c; ++c) path.push_back(*c == '/' ? L'\\' : static_cast<wchar_t>(*c));
  return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

}  // namespace

bool overriddenByPlayer(const FileOverride& o, const std::string& fixKey) {
  const files::ScopedKey fix = files::parseScopedKey(fixKey);
  for (const auto& [k, v] : o.keys) {
    if (_stricmp(k.c_str(), fixKey.c_str()) == 0 || _stricmp(k.c_str(), fix.key.c_str()) == 0) return true;
  }
  return false;
}

int addStockDataFixes(const std::wstring& gameDir, std::map<RelativePath, FileOverride>& files) {
  int added = 0, notNeeded = 0;
  for (const KeyFix& fix : kFixes) {
    if (fix.unlessExists && exists(gameDir, fix.unlessExists)) {
      ++notNeeded;  // this install has the file the fix stands in for
      continue;
    }
    FileOverride& o = files[fix.file];
    if (o.replaceWhole) continue;  // the player replaced the whole file
    if (overriddenByPlayer(o, fix.key)) continue;  // the player's --file override wins
    o.keys[fix.key] = fix.value;
    ++added;
  }
  SLOG("Stock data fixes: %d of %d applied, %d not needed on this install (shadow maps, issues #1 and #23)", added,
       static_cast<int>(std::size(kFixes)), notNeeded);
  return added;
}

}  // namespace supreme::fixes
