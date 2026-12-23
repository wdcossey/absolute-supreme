#include "file_versions.hpp"

#include <windows.h>

#include <cstdio>
#include <vector>

#include "log.hpp"

namespace supreme::versions {
namespace {

std::string stringValue(const std::vector<unsigned char>& info, WORD language, WORD codePage, const char* name) {
  char key[80];
  snprintf(key, sizeof(key), "\\StringFileInfo\\%04x%04x\\%s", language, codePage, name);
  char* text = nullptr;
  UINT length = 0;
  if (!VerQueryValueA(info.data(), key, reinterpret_cast<void**>(&text), &length) || !text || !length) return {};
  return text;
}

}  // namespace

std::string describe(const std::wstring& path) {
  if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return {};
  const std::string none = "no version information";
  // The A functions convert the strings, so the size has to come from them too.
  char narrow[MAX_PATH * 2] = {};
  if (!WideCharToMultiByte(CP_ACP, 0, path.c_str(), -1, narrow, sizeof(narrow), nullptr, nullptr)) return none;
  DWORD ignored = 0;
  const DWORD size = GetFileVersionInfoSizeA(narrow, &ignored);
  if (!size) return none;
  std::vector<unsigned char> info(size);
  if (!GetFileVersionInfoA(narrow, 0, size, info.data())) return none;
  WORD* translation = nullptr;
  UINT length = 0;
  if (!VerQueryValueA(info.data(), "\\VarFileInfo\\Translation", reinterpret_cast<void**>(&translation), &length) ||
      length < 4) {
    return none;
  }
  const std::string product = stringValue(info, translation[0], translation[1], "ProductName");
  const std::string version = stringValue(info, translation[0], translation[1], "FileVersion");
  if (version.empty()) return none;
  return product.empty() ? version : product + " " + version;
}

void logAll(const std::wstring& gameDir) {
  for (const wchar_t* name : {L"dinput.dll", L"Supreme.asi", L"srDD_Vulkan.dll", L"srDD_D3D9.dll", L"srVP_Modern.dll"}) {
    const std::string version = describe(gameDir + name);
    SLOG("version: %-15ls %s", name, version.empty() ? "not in the game folder" : version.c_str());
  }
  for (const wchar_t* name : {L"ddraw.dll", L"dxwrapper.dll"}) {  // no longer ours, but they matter if present
    const std::string version = describe(gameDir + name);
    if (!version.empty()) SLOG("version: %-15ls %s", name, version.c_str());
  }
}

}  // namespace supreme::versions
