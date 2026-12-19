#pragma once
// GameFs: read-only access to the player's game folder.
//
// The game was written for Windows and spells the same path in different cases ("Data/Levels",
// "data/levels", "TRACKS", "Tracks") and with either slash. GameFs resolves such game-relative
// paths case-insensitively, one component at a time, so the data works unchanged on Linux and macOS.
// Directory listings are cached; not thread-safe.
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace supreme {

class GameFs {
 public:
  explicit GameFs(std::filesystem::path root);

  const std::filesystem::path& root() const noexcept { return root_; }

  // Real on-disk path for a game-relative path ("data\\levels\\x.txt"), or nullopt if any component
  // is missing. Empty paths and "." components are ignored; ".." is rejected (paths stay inside root).
  std::optional<std::filesystem::path> resolve(std::string_view relative) const;
  bool exists(std::string_view relative) const { return resolve(relative).has_value(); }

  // Whole file contents, or nullopt if it does not exist or cannot be read.
  std::optional<std::vector<std::uint8_t>> readBytes(std::string_view relative) const;
  std::optional<std::string> readText(std::string_view relative) const;

  // Entries (real names) of a game-relative directory; empty if missing.
  std::vector<std::string> list(std::string_view relativeDir) const;

  // Joins game-relative path pieces with '/'.
  static std::string join(std::string_view a, std::string_view b);

 private:
  using Listing = std::map<std::string, std::string>;  // lower-case name -> real name
  const Listing& listing(const std::filesystem::path& dir) const;

  std::filesystem::path root_;
  mutable std::map<std::filesystem::path, Listing> cache_;
};

std::optional<std::vector<std::uint8_t>> readFileBytes(const std::filesystem::path& path);

}  // namespace supreme
