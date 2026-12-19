#pragma once
#include <map>

#include "cmdline.hpp"

namespace supreme::fixes {

// Corrects mistakes in the game's shipped data files at load time by adding key overrides
// for the file redirect (the files on disk are never changed). An override the player gave
// on the command line (--file) for the same key wins. Returns the number of files touched.
int addStockDataFixes(std::map<RelativePath, FileOverride>& files);

}  // namespace supreme::fixes
