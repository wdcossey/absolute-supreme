#pragma once
#include <map>
#include <string>

#include "cmdline.hpp"

namespace supreme::fixes {

// Corrects mistakes in the game's shipped data files at load time by adding key overrides
// for the file redirect (the files on disk are never changed). An override the player gave
// on the command line (--file) for the same key wins. A fix that stands in for a file some installs
// lack is skipped when `gameDir` has that file. Returns the number of files touched.
int addStockDataFixes(const std::wstring& gameDir, std::map<RelativePath, FileOverride>& files);

}  // namespace supreme::fixes
