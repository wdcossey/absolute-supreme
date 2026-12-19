#pragma once
// Texture path resolution (formats-models.md §3.5): Resource_Handler::Get_Texture tries
// `<folder of path>/<entry><file name>` for each entry of the list Detail_Control builds from
// Detail_Config.txt's texture_resolution and texture_type; the first existing file wins. For entries in
// a `256/` folder a `.jpg` name is tried as `.TGA` (the 8-bit sets have no JPEGs).
//
//   resolution  Low → vlores, Normal → lores, High → medres, Very high → hires (anything else: medres)
//   "24 Bit":   <res>/24bit/, "" (the folder itself), [lores/24bit/ for Low], tail
//   "256":      <res>/256/, "", <res>/24bit/, medres/256/, tail     (any other type string)
//   tail:       medres/24bit, lores/24bit, hires/24bit, vlores/24bit, medres/256, lores/256, hires/256,
//               vlores/256
//   ("Compressed": <res>/compressed/, "", tail. No compressed folders ship.)
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/image.hpp"

namespace supreme {
class GameFs;
}

namespace supreme::model {

class TextureResolver {
 public:
  // `resolution` and `type` as written in Detail_Config.txt ("Very high", "24 Bit").
  TextureResolver(const GameFs& fs, std::string_view resolution = "Very high", std::string_view type = "24 Bit");

  // The search entries for a setting, e.g. {"hires/24bit/", "", "medres/24bit/", ...}.
  static std::vector<std::string> searchEntries(std::string_view resolution, std::string_view type);
  const std::vector<std::string>& entries() const noexcept { return entries_; }

  struct Resolved {
    std::filesystem::path file;  // the real file on disk
    std::string gamePath;        // the game-relative candidate that matched
    std::string entry;           // the search entry it came from ("" = the folder itself)
  };
  std::optional<Resolved> resolve(std::string_view configuredPath) const;

  // Resolves and decodes (core::decodeImage: RGBA, top row first). nullopt if missing or undecodable.
  std::optional<Image> load(std::string_view configuredPath, std::string* error = nullptr) const;

 private:
  const GameFs& fs_;
  std::vector<std::string> entries_;
};

}  // namespace supreme::model
