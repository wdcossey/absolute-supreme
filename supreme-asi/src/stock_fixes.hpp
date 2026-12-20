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

// True if the player's overrides for a file already cover the built-in fix `fixKey`
// ("key" or block-scoped "Block.key"; case-insensitive): the player gave the same name, or the
// plain key, which they mean for the whole file (a built-in block-scoped fix would otherwise
// win inside its block). A player's block-scoped override of a plain fix key leaves the fix in
// place; the player's one still wins in its block, being more specific.
bool overriddenByPlayer(const FileOverride& o, const std::string& fixKey);

}  // namespace supreme::fixes
