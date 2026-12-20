#include "game_config.hpp"

#include <cstdio>
#include <cstring>

namespace supreme {

std::string readGameConfigValue(const std::wstring& gameDir, const char* file, const char* key) {
  std::wstring path = gameDir;
  for (const char* c = file; *c; ++c) path.push_back(*c == '/' ? L'\\' : static_cast<wchar_t>(*c));
  FILE* in = nullptr;
  if (_wfopen_s(&in, path.c_str(), L"r") != 0 || !in) return {};
  std::string value;
  char line[256];
  const size_t keyLength = strlen(key);
  while (fgets(line, sizeof(line), in)) {
    const char* p = line;
    while (*p == ' ' || *p == '\t') ++p;
    if (_strnicmp(p, key, keyLength) != 0) continue;
    p += keyLength;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p != '=') continue;
    ++p;
    while (*p == ' ' || *p == '\t' || *p == '"') ++p;
    while (*p && *p != ';' && *p != '"' && *p != '\r' && *p != '\n') value.push_back(*p++);
    while (!value.empty() && value.back() == ' ') value.pop_back();
    break;
  }
  fclose(in);
  return value;
}

}  // namespace supreme
