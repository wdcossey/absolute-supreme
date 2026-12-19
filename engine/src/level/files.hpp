#pragma once
// File helpers shared by the level loaders: read a game-relative file or config, turning every
// failure into a LevelError that names the file.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/bytes.hpp"
#include "core/config.hpp"
#include "core/vfs.hpp"
#include "level/types.hpp"

namespace supreme::level {

// Whole file; throws LevelError("not found") when it does not exist.
std::vector<std::uint8_t> readRequired(const GameFs& fs, const std::string& path);

// Parses a config file; throws LevelError when it is missing or malformed.
ConfigDoc loadConfig(const GameFs& fs, const std::string& path);
// Parses a config file; nullptr when it is missing (still throws when it is malformed).
ConfigDoc loadOptionalConfig(const GameFs& fs, const std::string& path);
// Parses config text held in memory (throws LevelError naming `path` when malformed).
ConfigDoc parseConfig(std::string_view text, const std::string& path);

// Runs `body`, rethrowing FormatError / config::ParseError as LevelError for `path`.
template <typename F>
auto withPath(const std::string& path, F&& body) -> decltype(body()) {
  try {
    return body();
  } catch (const FormatError& e) {
    throw LevelError(path, e.what());
  } catch (const config::ParseError& e) {
    throw LevelError(path, e.what());
  }
}

}  // namespace supreme::level
