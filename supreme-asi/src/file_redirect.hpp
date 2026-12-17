#pragma once
#include <string>

#include "cmdline.hpp"

namespace supreme::files {

// Redirects the game's opens of overridden config files to merged copies in
// %TEMP%\SupremeAsi\<pid>\ (original file + command-line overrides). The files in
// the game folder are never modified; writes to an overridden file go to the copy.
// Does nothing if there are no file overrides.
void install(const std::wstring& gameDir, const std::map<RelativePath, FileOverride>& overrides);

// Exposed for tests: apply key overrides to config text of the form "key\t= value;".
std::string mergeConfig(const std::string& original, const FileOverride& override);

}  // namespace supreme::files
