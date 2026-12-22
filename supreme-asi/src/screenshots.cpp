#include "screenshots.hpp"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>

#include "log.hpp"

namespace supreme::screenshots {
namespace {

constexpr uintptr_t kPreferredBase = 0x10000000;

// Supreme_Game.dll reads each counter with `mov eax,[counter]`, just before the sprintf of the file name.
// The counters are zero-initialised globals that nothing else writes. `code` is what follows the
// (relocated) address.
struct Counter {
  const char* prefix;
  uintptr_t read;  // the A1 of mov eax,[counter]
  unsigned char code[4];
};
constexpr Counter kCounters[] = {
    {"pic", 0x101424ca - kPreferredBase, {0x8B, 0xC8, 0x40, 0x51}},  // mov ecx,eax / inc eax / push ecx
    {"img", 0x1014244d - kPreferredBase, {0x8B, 0xC8, 0x51, 0x8D}},  // mov ecx,eax / push ecx / lea edx,..
};

std::vector<std::string> filesIn(const std::wstring& folder) {
  std::vector<std::string> names;
  WIN32_FIND_DATAW found = {};
  HANDLE search = FindFirstFileW((folder + L"*.tga").c_str(), &found);
  if (search == INVALID_HANDLE_VALUE) return names;
  do {
    std::string name;
    for (const wchar_t* c = found.cFileName; *c; ++c) name.push_back(*c < 128 ? static_cast<char>(*c) : '?');
    names.push_back(name);
  } while (FindNextFileW(search, &found));
  FindClose(search);
  return names;
}

}  // namespace

int nextNumber(const std::vector<std::string>& names, const std::string& prefix) {
  int next = 0;
  for (std::string name : names) {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name.size() < prefix.size() + 5 || name.compare(0, prefix.size(), prefix) != 0 ||
        name.compare(name.size() - 4, 4, ".tga") != 0) {
      continue;
    }
    const std::string digits = name.substr(prefix.size(), name.size() - 4 - prefix.size());
    if (digits.size() > 8 || !std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
      continue;
    }
    next = std::max(next, std::stoi(digits) + 1);
  }
  return next;
}

void install(const std::wstring& gameDir) {
  HMODULE game = GetModuleHandleA("Supreme_Game.dll");
  if (!game) return;
  auto* base = reinterpret_cast<unsigned char*>(game);
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
  const uintptr_t size = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew)->OptionalHeader.SizeOfImage;
  const std::vector<std::string> names = filesIn(gameDir + L"images\\");
  for (const Counter& c : kCounters) {
    if (c.read + 5 + sizeof(c.code) > size || base[c.read] != 0xA1 || memcmp(base + c.read + 5, c.code, sizeof(c.code)) != 0) {
      SLOG("screenshots: Supreme_Game.dll is not the expected build; %s*.tga numbering starts at 0", c.prefix);
      continue;
    }
    uintptr_t address = 0;
    memcpy(&address, base + c.read + 1, 4);
    const uintptr_t offset = address - reinterpret_cast<uintptr_t>(base);
    if (offset > size - sizeof(int)) continue;
    const int next = nextNumber(names, c.prefix);
    if (next == 0) continue;
    *reinterpret_cast<int*>(address) = next;
    SLOG("screenshots: the next images\\%s number is %05d", c.prefix, next);
  }
}

}  // namespace supreme::screenshots
