#pragma once
#include <string>

namespace supreme::versions {

// "ProductName FileVersion" from a file's version resource, "no version information" if it has none, or
// empty if the file is not there.
std::string describe(const std::wstring& path);

// Writes the version of each of our files in the game folder to the log, and of ddraw.dll / dxwrapper.dll if
// they are there: a mix of builds is then easy to see in a bug report. Call from WinMain, not DllMain.
void logAll(const std::wstring& gameDir);

}  // namespace supreme::versions
