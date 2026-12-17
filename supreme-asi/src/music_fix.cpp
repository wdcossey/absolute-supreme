#include "music_fix.hpp"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <sstream>

#include "log.hpp"

namespace supreme::music {
namespace {

std::string narrow(const std::wstring& w) {
  int size = WideCharToMultiByte(CP_ACP, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
  std::string out(size > 0 ? size - 1 : 0, '\0');
  if (size > 1) WideCharToMultiByte(CP_ACP, 0, w.c_str(), -1, out.data(), size, nullptr, nullptr);
  return out;
}

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

// "C:\Games\Supreme\" -> "Games/Supreme/"; "" for UNC paths or a drive root.
std::string rootRelative(const std::wstring& gameDir) {
  std::string dir = narrow(gameDir);
  std::replace(dir.begin(), dir.end(), '\\', '/');
  if (dir.size() < 3 || dir[1] != ':' || dir[2] != '/') return {};
  dir = dir.substr(3);
  if (!dir.empty() && dir.back() != '/') dir += '/';
  return dir;
}

}  // namespace

std::string rewritePaths(const std::string& config, const std::string& gameRootRelative) {
  std::istringstream in(config);
  std::string out, line;
  int changed = 0;
  while (std::getline(in, line)) {
    const bool cr = !line.empty() && line.back() == '\r';
    if (cr) line.pop_back();
    const auto eq = line.find('=');
    const auto open = line.find('"', eq == std::string::npos ? 0 : eq);
    const auto close = open == std::string::npos ? std::string::npos : line.find('"', open + 1);
    if (eq != std::string::npos && close != std::string::npos &&
        lower(line.substr(0, eq)).find("filename") != std::string::npos) {
      std::string value = line.substr(open + 1, close - open - 1);
      std::replace(value.begin(), value.end(), '\\', '/');
      const auto at = lower(value).rfind("data/music/");
      if (at != std::string::npos) {
        line = line.substr(0, open + 1) + gameRootRelative + value.substr(at) + line.substr(close);
        ++changed;
      }
    }
    out += line + (cr ? "\r\n" : "\n");
  }
  SLOG("Music fix: %d track paths now point at /%s", changed, gameRootRelative.c_str());
  return out;
}

FileOverride makeOverride(const std::wstring& gameDir) {
  FileOverride override;
  const std::string root = rootRelative(gameDir);
  if (root.empty()) {
    SLOG("Music fix: game folder is not on a drive letter path, leaving music_config.txt alone");
    return override;
  }
  override.transformName = "music path fix";
  override.transform = [root](const std::string& text) { return rewritePaths(text, root); };
  return override;
}

}  // namespace supreme::music
