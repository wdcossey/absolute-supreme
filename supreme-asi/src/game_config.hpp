#pragma once
#include <string>

namespace supreme {

// Reads `key = value;` from one of the game's own text configs (e.g. "rd_config.txt"), relative to the
// game folder. Surrounding quotes are stripped. Returns an empty string if the file or key is missing.
std::string readGameConfigValue(const std::wstring& gameDir, const char* file, const char* key);

}  // namespace supreme
