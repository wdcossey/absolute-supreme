#include "file_redirect.hpp"

#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <cstring>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>

#include "iat.hpp"
#include "log.hpp"

namespace supreme::files {
namespace {

using CreateFileA_t = HANDLE(WINAPI*)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
using CreateFileW_t = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);

CreateFileA_t g_realCreateFileA = nullptr;
CreateFileW_t g_realCreateFileW = nullptr;

std::string g_gameDir;  // lower case, backslashes, trailing backslash
std::string g_tempDir;  // %TEMP%\SupremeAsi\<pid>\ (as typed)
std::map<RelativePath, FileOverride> g_overrides;
bool g_musicRedirect = false;
std::set<std::string> g_musicLogged;
std::mutex g_mutex;

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::string trim(const std::string& s) {
  const auto b = s.find_first_not_of(" \t");
  const auto e = s.find_last_not_of(" \t");
  return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
}

std::string narrow(const std::wstring& w) {
  int size = WideCharToMultiByte(CP_ACP, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
  std::string out(size > 0 ? size - 1 : 0, '\0');
  if (size > 1) WideCharToMultiByte(CP_ACP, 0, w.c_str(), -1, out.data(), size, nullptr, nullptr);
  return out;
}

// Returns the overridden relative path for a file name the game passed in, or "".
RelativePath matchOverride(const char* fileName) {
  char full[MAX_PATH * 2];
  if (!fileName || !GetFullPathNameA(fileName, sizeof(full), full, nullptr)) return {};
  std::string path = lower(full);
  std::replace(path.begin(), path.end(), '/', '\\');
  if (path.rfind(g_gameDir, 0) != 0) return {};
  RelativePath rel = path.substr(g_gameDir.size());
  std::replace(rel.begin(), rel.end(), '\\', '/');
  return g_overrides.count(rel) ? rel : RelativePath{};
}

// Files that live on the CD: Main_Menu.dll looks for them with fopen("<drive>:\\" + path) on every
// drive letter until one opens -- the race music (data/music/*.adp, or the paths the 2003
// "Supreme Music Fix" wrote) and the rider animations (data/anims/snow.hms; without it the game
// falls back to the placeholder data/anims/error.hms). If the probed file does not exist but the
// game folder has the same file, return that path so the very first probe succeeds and no disc
// is needed.
std::string matchCdProbe(const char* fileName) {
  if (!g_musicRedirect || !fileName) return {};
  std::string path = lower(fileName);
  std::replace(path.begin(), path.end(), '/', '\\');
  struct Kind { const char* folder; const char* extension; };
  static const Kind kinds[] = {{"\\data\\music\\", ".adp"}, {"\\data\\anims\\", ".hms"}};
  for (const Kind& kind : kinds) {
    const auto at = path.rfind(kind.folder);
    if (at == std::string::npos) continue;
    const std::string name = path.substr(at + strlen(kind.folder));
    if (name.empty() || name.find('\\') != std::string::npos || name.size() < 5 ||
        name.compare(name.size() - 4, 4, kind.extension) != 0) {
      continue;
    }
    if (path.rfind(g_gameDir, 0) == 0) return {};                            // already the real file
    if (GetFileAttributesA(fileName) != INVALID_FILE_ATTRIBUTES) return {};  // a real disc / file wins
    const std::string target = g_gameDir + std::string(kind.folder + 1) + name;
    if (GetFileAttributesA(target.c_str()) == INVALID_FILE_ATTRIBUTES) return {};
    std::lock_guard lock(g_mutex);
    if (g_musicLogged.insert(path).second) SLOG("cd %s -> %s", fileName, target.c_str());
    return target;
  }
  return {};
}

std::string tempPathFor(const RelativePath& rel) {
  std::string flat = rel;
  std::replace(flat.begin(), flat.end(), '/', '_');
  return g_tempDir + flat;
}

std::string readFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

// Builds the merged copy for a read and returns the path the game should open instead.
std::string redirect(const RelativePath& rel, DWORD access) {
  std::lock_guard lock(g_mutex);
  const std::string target = tempPathFor(rel);
  const bool writing = (access & (GENERIC_WRITE | FILE_WRITE_DATA | FILE_APPEND_DATA)) != 0;
  if (!writing) {
    const std::string original = readFile(g_gameDir + std::string(rel.begin(), rel.end()));
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    out << mergeConfig(original, g_overrides[rel]);
  }
  SLOG("%s %s -> %s", writing ? "write" : "read ", rel.c_str(), target.c_str());
  return target;
}

HANDLE WINAPI hookedCreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition,
                                DWORD flags, HANDLE templ) {
  if (const std::string music = matchCdProbe(name); !music.empty()) {
    return g_realCreateFileA(music.c_str(), access, share, sa, disposition, flags, templ);
  }
  const RelativePath rel = matchOverride(name);
  if (!rel.empty()) {
    const std::string target = redirect(rel, access);
    return g_realCreateFileA(target.c_str(), access, share, sa, disposition, flags, templ);
  }
  return g_realCreateFileA(name, access, share, sa, disposition, flags, templ);
}

HANDLE WINAPI hookedCreateFileW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa,
                                DWORD disposition, DWORD flags, HANDLE templ) {
  if (name) {
    const std::string narrowName = narrow(name);
    if (const std::string music = matchCdProbe(narrowName.c_str()); !music.empty()) {
      return g_realCreateFileA(music.c_str(), access, share, sa, disposition, flags, templ);
    }
    const RelativePath rel = matchOverride(narrowName.c_str());
    if (!rel.empty()) {
      const std::string target = redirect(rel, access);
      return g_realCreateFileA(target.c_str(), access, share, sa, disposition, flags, templ);
    }
  }
  return g_realCreateFileW(name, access, share, sa, disposition, flags, templ);
}

// Removes copies left behind by earlier game processes that have exited.
void cleanupOldCopies(const std::string& root) {
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
    const std::string name = entry.path().filename().string();
    if (!entry.is_directory(ec) || name.empty() ||
        !std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
      continue;
    }
    const DWORD pid = static_cast<DWORD>(std::stoul(name));
    if (pid == GetCurrentProcessId()) continue;
    if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
      DWORD exitCode = 0;
      const bool running = GetExitCodeProcess(process, &exitCode) && exitCode == STILL_ACTIVE;
      CloseHandle(process);
      if (running) continue;
    }
    std::filesystem::remove_all(entry.path(), ec);
  }
}

bool isGameModule(HMODULE module) {
  char path[MAX_PATH];
  if (!GetModuleFileNameA(module, path, MAX_PATH)) return false;
  const std::string p = lower(path);
  if (p.rfind(g_gameDir, 0) != 0) return false;
  for (const char* skip : {"supreme.asi", "dxwrapper.dll", "ddraw.dll", "dinput.dll"}) {
    if (p == g_gameDir + skip) return false;
  }
  return true;
}

}  // namespace

std::string mergeConfig(const std::string& original, const FileOverride& override) {
  if (override.replaceWhole) return override.content;

  std::set<std::string> done;
  std::string out;
  std::istringstream in(original);
  std::string line;
  while (std::getline(in, line)) {
    const bool cr = !line.empty() && line.back() == '\r';
    if (cr) line.pop_back();
    const auto eq = line.find('=');
    if (eq != std::string::npos) {
      const std::string key = trim(line.substr(0, eq));
      for (const auto& [k, v] : override.keys) {
        if (_stricmp(k.c_str(), key.c_str()) == 0) {
          line = key + "\t= " + v + ";";
          done.insert(lower(k));
          break;
        }
      }
    }
    out += line + (cr ? "\r\n" : "\n");
  }
  for (const auto& [k, v] : override.keys) {
    if (!done.count(lower(k))) out += k + "\t= " + v + ";\r\n";
  }
  return out;
}

void install(const std::wstring& gameDir, const std::map<RelativePath, FileOverride>& overrides,
             bool musicRedirect) {
  if (overrides.empty() && !musicRedirect) return;

  g_overrides = overrides;
  g_musicRedirect = musicRedirect;
  g_gameDir = lower(narrow(gameDir));
  std::replace(g_gameDir.begin(), g_gameDir.end(), '/', '\\');

  char temp[MAX_PATH];
  GetTempPathA(MAX_PATH, temp);
  g_tempDir = std::string(temp) + "SupremeAsi\\";
  CreateDirectoryA(g_tempDir.c_str(), nullptr);
  cleanupOldCopies(g_tempDir);
  g_tempDir += std::to_string(GetCurrentProcessId()) + "\\";
  CreateDirectoryA(g_tempDir.c_str(), nullptr);

  HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
  g_realCreateFileA = reinterpret_cast<CreateFileA_t>(GetProcAddress(kernel32, "CreateFileA"));
  g_realCreateFileW = reinterpret_cast<CreateFileW_t>(GetProcAddress(kernel32, "CreateFileW"));

  int patched = 0;
  auto patchModule = [&](HMODULE module) {
    patched += patchImportAnyDll(module, "CreateFileA", reinterpret_cast<void*>(&hookedCreateFileA));
    patched += patchImportAnyDll(module, "CreateFileW", reinterpret_cast<void*>(&hookedCreateFileW));
  };

  if (HMODULE msvcrt = GetModuleHandleW(L"msvcrt.dll")) patchModule(msvcrt);

  HMODULE modules[512];
  DWORD needed = 0;
  if (EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &needed)) {
    for (DWORD i = 0; i < needed / sizeof(HMODULE) && i < 512; ++i) {
      if (isGameModule(modules[i])) patchModule(modules[i]);
    }
  }

  for (const auto& [rel, o] : overrides) {
    SLOG("override %s (%s)", rel.c_str(), o.replaceWhole ? "whole file" : "keys");
  }
  SLOG("File redirect: %d imports patched, copies in %s%s", patched, g_tempDir.c_str(),
       musicRedirect ? ", CD files served from the game folder" : "");
}

}  // namespace supreme::files
