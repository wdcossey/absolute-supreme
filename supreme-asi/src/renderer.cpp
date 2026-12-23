#include "renderer.hpp"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

#include "game_config.hpp"
#include "iat.hpp"
#include "log.hpp"

namespace supreme::renderer {
namespace {

constexpr const char* kRdConfig = "rd_config.txt";
// The five shipped drivers, plus our own srDD_Vulkan.dll and srDD_D3D9.dll (srdd/; Vulkan is the default).
constexpr const char* kDrivers[] = {"DirectX7", "DirectX6", "OpenGL", "Glide3x", "Software2", "Vulkan", "D3D9"};
constexpr const char* kDefaultDriver = "Vulkan";

// Other names we accept for a driver. The game loads srDD_<api_name>.dll, so it must never see these.
struct Alias {
  const char* name;
  const char* driver;
};
constexpr Alias kAliases[] = {{"DirectX9", "D3D9"}};

// Device number (card_id) Display_Config.exe picks for the hardware T&L device with one display; for OpenGL, Vulkan and D3D9 the only device is 0. Other drivers keep whatever rd_config.txt says.
const char* defaultCard(const std::string& driver) {
  if (driver == "DirectX7") return "3";
  if (driver == "OpenGL") return "0";
  if (isOurs(driver)) return "0";
  return nullptr;
}

std::string unquote(std::string value) {
  while (!value.empty() && (value.front() == '"' || value.front() == ' ')) value.erase(value.begin());
  while (!value.empty() && (value.back() == '"' || value.back() == ' ')) value.pop_back();
  return value;
}

void createDefaultRdConfig(const std::wstring& path) {
  DEVMODEW mode = {};
  mode.dmSize = sizeof(mode);
  unsigned width = 1920, height = 1080;
  if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode) && mode.dmPelsWidth && mode.dmPelsHeight) {
    width = mode.dmPelsWidth;
    height = mode.dmPelsHeight;
  }
  char text[256];
  const int length = snprintf(text, sizeof(text),
                              "api_name\t= \"DirectX7\";\r\nwidth\t= %u;\r\nheight\t= %u;\r\ndepth\t= 32;\r\n"
                              "card_id\t= 3;\r\nfullscreen\t= 1;\r\n",
                              width, height);
  HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    SLOG("WARNING: rd_config.txt is missing and could not be created (error %lu); the game will stop with "
         "'Cant open config file'. Run Display_Config.exe once (hold Shift at start-up, or --config).",
         GetLastError());
    return;
  }
  DWORD written = 0;
  WriteFile(file, text, static_cast<DWORD>(length), &written, nullptr);
  CloseHandle(file);
  SLOG("rd_config.txt was missing (Display_Config.exe writes it): created it with DirectX7, %ux%u, 32 bit, "
       "card 3, fullscreen",
       width, height);
}

// ---- sr.dll hooks ----

using LoadLibraryAFn = HMODULE(WINAPI*)(LPCSTR);
using LoadLibraryExAFn = HMODULE(WINAPI*)(LPCSTR, HANDLE, DWORD);
using GetProcAddressFn = FARPROC(WINAPI*)(HMODULE, LPCSTR);
using GetDeviceCountFn = int(__cdecl*)();
using GetDeviceNameFn = const char*(__cdecl*)(int);
using InitDeviceFn = void*(__cdecl*)(int);

bool g_mayFallBack = false;  // the driver comes from Supreme.ini, so another one may stand in for it
std::string g_driver;  // canonical driver name; empty: only log
LoadLibraryAFn g_loadLibraryA = nullptr;
LoadLibraryExAFn g_loadLibraryExA = nullptr;
GetProcAddressFn g_getProcAddress = nullptr;
HMODULE g_driverModule = nullptr;
InitDeviceFn g_initDevice = nullptr;
GetDeviceCountFn g_getDeviceCount = nullptr;
int g_card = -1;  // card_id the game will ask for (rd_config.txt or override); -1: unknown
std::set<std::string> g_loggedPipelines;

const char* fileNameOf(const char* path) {
  const char* name = path;
  for (const char* p = path; *p; ++p) {
    if (*p == '\\' || *p == '/') name = p + 1;
  }
  return name;
}

// "srDD_OpenGL.dll" -> "OpenGL"; false if `name` is not a renderer driver.
bool driverOf(const char* name, std::string& driver) {
  if (_strnicmp(name, "srDD_", 5) != 0) return false;
  driver = name + 5;
  if (const auto dot = driver.rfind('.'); dot != std::string::npos) driver.erase(dot);
  return true;
}

// Returns true if the load must be refused.
bool screenLoad(const char* path) {
  if (!path) return false;
  const char* name = fileNameOf(path);
  std::string driver;
  if (driverOf(name, driver)) {
    if (!g_driver.empty() && _stricmp(driver.c_str(), g_driver.c_str()) != 0) {
      SLOG("Renderer: not loading %s (pinned to %s, [Display] Renderer)", name, g_driver.c_str());
      return true;
    }
    SLOG("Renderer: loading %s", name);
  } else if (_strnicmp(name, "srVP_", 5) == 0) {
    // sr.dll probes every pipeline (twice) to pick the best for the CPU; log each name once.
    if (g_loggedPipelines.insert(name).second) SLOG("Renderer: probing vertex pipeline %s", name);
  }
  return false;
}

HMODULE WINAPI hookedLoadLibraryA(LPCSTR path) {
  if (screenLoad(path)) {
    SetLastError(ERROR_MOD_NOT_FOUND);
    return nullptr;
  }
  return g_loadLibraryA(path);
}

HMODULE WINAPI hookedLoadLibraryExA(LPCSTR path, HANDLE file, DWORD flags) {
  if (screenLoad(path)) {
    SetLastError(ERROR_MOD_NOT_FOUND);
    return nullptr;
  }
  return g_loadLibraryExA(path, file, flags);
}

int __cdecl hookedGetDeviceCount() {
  const int count = g_getDeviceCount();
  if (g_card >= count) {
    SLOG("WARNING: card_id %d is not in %s's device list (%d devices): the game will not start. Set card_id in "
         "rd_config.txt (or --card N) to one of the devices below, or run Display_Config.exe once.",
         g_card, g_driver.c_str(), count);
    const auto getName = reinterpret_cast<GetDeviceNameFn>(g_getProcAddress(g_driverModule, "srDDGetDeviceName"));
    for (int i = 0; i < count && getName; ++i) {
      const char* name = getName(i);
      SLOG("  device %d: %s", i, name ? name : "(null)");
    }
  }
  return count;
}

void* __cdecl hookedInitDevice(int index) {
  void* device = g_initDevice(index);
  // Names only after the device is up: the same order the game itself uses (sr.dll asks for the name next).
  const auto getName = reinterpret_cast<GetDeviceNameFn>(g_getProcAddress(g_driverModule, "srDDGetDeviceName"));
  const int count = g_getDeviceCount ? g_getDeviceCount() : 0;
  SLOG("Renderer: %s device %d of %d%s", g_driver.empty() ? "driver" : g_driver.c_str(), index, count,
       device ? "" : ": FAILED to initialise");
  for (int i = 0; i < count && getName; ++i) {
    const char* name = getName(i);
    // srDDGetDeviceName may return a shared buffer: print it before the next call.
    SLOG("  device %d: %s%s", i, name ? name : "(null)", i == index ? "   <- card_id" : "");
  }
  return device;
}

// sr.dll's srVectorProcessor::loadBest goes through every srVP_*.dll next to it: it asks each for its
// priority (srGetVectorProcessorID) and, when that is at least the best so far, calls its
// srInitVectorProcessor, which returns NULL when the CPU lacks what that pipeline needs. The highest
// priority that accepts is used. Logged so we can see the pick on
// platforms where it matters (Rosetta is slow at the x87 pipelines, fine with SSE).
using VpIdFn = long(__cdecl*)();
using VpInitFn = void*(__cdecl*)();
VpIdFn g_vpId = nullptr;
VpInitFn g_vpInit = nullptr;
std::string g_vpIdName, g_vpInitName;
std::set<std::string> g_vpIdLogged;

long __cdecl hookedVpId() {
  const long id = g_vpId ? g_vpId() : -1;
  if (g_vpIdLogged.insert(g_vpIdName).second) SLOG("Renderer: vertex pipeline %s: priority %ld", g_vpIdName.c_str(), id);
  return id;
}

void* __cdecl hookedVpInit() {
  void* vp = g_vpInit ? g_vpInit() : nullptr;
  SLOG("Renderer: vertex pipeline %s %s", g_vpInitName.c_str(),
       vp ? "accepts this CPU (in use unless a higher priority one accepts too)" : "declines this CPU");
  return vp;
}

FARPROC WINAPI hookedGetProcAddress(HMODULE module, LPCSTR name) {
  FARPROC proc = g_getProcAddress(module, name);
  if (!proc || reinterpret_cast<ULONG_PTR>(name) <= 0xffff) return proc;
  if (strcmp(name, "srGetVectorProcessorID") == 0 || strcmp(name, "srInitVectorProcessor") == 0) {
    char vpPath[MAX_PATH] = {};
    GetModuleFileNameA(module, vpPath, MAX_PATH);
    if (name[2] == 'G') {
      g_vpId = reinterpret_cast<VpIdFn>(proc);
      g_vpIdName = fileNameOf(vpPath);
      return reinterpret_cast<FARPROC>(&hookedVpId);
    }
    g_vpInit = reinterpret_cast<VpInitFn>(proc);
    g_vpInitName = fileNameOf(vpPath);
    return reinterpret_cast<FARPROC>(&hookedVpInit);
  }
  const bool init = strcmp(name, "srDDInitDevice") == 0, count = strcmp(name, "srDDGetDeviceCount") == 0;
  if (!init && !count) return proc;
  char path[MAX_PATH] = {};
  GetModuleFileNameA(module, path, MAX_PATH);
  std::string driver;
  if (!driverOf(fileNameOf(path), driver)) return proc;
  if (!g_driver.empty() && _stricmp(driver.c_str(), g_driver.c_str()) != 0) return proc;
  if (count) {
    g_driverModule = module;
    g_getDeviceCount = reinterpret_cast<GetDeviceCountFn>(proc);
    return reinterpret_cast<FARPROC>(&hookedGetDeviceCount);
  }
  g_driverModule = module;
  g_getDeviceCount = reinterpret_cast<GetDeviceCountFn>(g_getProcAddress(module, "srDDGetDeviceCount"));
  g_initDevice = reinterpret_cast<InitDeviceFn>(proc);
  return reinterpret_cast<FARPROC>(&hookedInitDevice);
}

// Works out the driver for this launch and adds the rd_config.txt overrides that pin it.
std::string prepareDriver(const std::wstring& gameDir, const Options& options,
                          std::map<RelativePath, FileOverride>& files) {
  const std::wstring path = gameDir + L"rd_config.txt";
  if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) createDefaultRdConfig(path);

  const std::string configured = unquote(readGameConfigValue(gameDir, kRdConfig, "api_name"));
  FileOverride& override = files[kRdConfig];
  std::string fromCommandLine;
  for (auto& [key, value] : override.keys) {
    if (_stricmp(key.c_str(), "api_name") != 0) continue;
    fromCommandLine = unquote(value);
    if (const std::string driver = canonicalName(fromCommandLine); !driver.empty()) value = "\"" + driver + "\"";
  }
  bool cardGiven = false;
  for (const auto& [key, value] : override.keys) cardGiven = cardGiven || _stricmp(key.c_str(), "card_id") == 0;

  if (!fromCommandLine.empty()) {
    const std::string driver = canonicalName(fromCommandLine);
    SLOG("Renderer: %s (--renderer)", fromCommandLine.c_str());
    if (!cardGiven && !driver.empty() && driver != canonicalName(configured)) {
      if (const char* card = defaultCard(driver)) override.keys["card_id"] = card;
    }
    return driver.empty() ? fromCommandLine : driver;
  }

  if (_stricmp(options.renderer.c_str(), "config") == 0) {
    const std::string driver = canonicalName(configured);
    if (!driver.empty() && _stricmp(driver.c_str(), configured.c_str()) != 0) {
      override.keys["api_name"] = "\"" + driver + "\"";  // rd_config.txt was edited by hand to an alias
    }
    if (override.keys.empty() && !override.replaceWhole) files.erase(kRdConfig);
    SLOG("Renderer: %s (rd_config.txt, [Display] Renderer = config)", configured.c_str());
    return driver;
  }

  std::string pinned = canonicalName(options.renderer);
  if (pinned.empty()) {
    SLOG("WARNING: [Display] Renderer = %s is not a renderer (DirectX7, DirectX6, OpenGL, Glide3x, Software2, "
         "Vulkan, DirectX9 / D3D9 or config): using %s",
         options.renderer.c_str(), kDefaultDriver);
    pinned = kDefaultDriver;
  }
  g_mayFallBack = isOurs(pinned);
  pinned = firstUsable(gameDir, pinned, nullptr);  // the files; checkDriver tests the driver itself later
  if (isOurs(pinned)) {
    // Always through the override, also when rd_config.txt agrees, so that checkDriver can change it.
    override.keys["api_name"] = "\"" + pinned + "\"";
    if (!cardGiven) override.keys["card_id"] = defaultCard(pinned);
    SLOG("Renderer: %s (rd_config.txt says '%s'; the file is not changed)", pinned.c_str(), configured.c_str());
    return pinned;
  }
  if (_stricmp(configured.c_str(), pinned.c_str()) == 0) {
    if (override.keys.empty() && !override.replaceWhole) files.erase(kRdConfig);
    SLOG("Renderer: %s (pinned, rd_config.txt agrees)", pinned.c_str());
    return pinned;
  }
  override.keys["api_name"] = "\"" + pinned + "\"";
  if (!cardGiven) {
    if (const char* card = defaultCard(pinned)) override.keys["card_id"] = card;
  }
  SLOG("Renderer: pinned to %s; rd_config.txt says '%s' (overridden for this launch, the file is not changed)",
       pinned.c_str(), configured.c_str());
  return pinned;
}
}  // namespace

bool isOurs(const std::string& driver) {
  return driver == "Vulkan" || driver == "D3D9";
}

std::string canonicalName(const std::string& name) {
  for (const char* driver : kDrivers) {
    if (_stricmp(name.c_str(), driver) == 0) return driver;
  }
  for (const Alias& alias : kAliases) {
    if (_stricmp(name.c_str(), alias.name) == 0) return alias.driver;
  }
  return {};
}

std::string firstUsable(const std::wstring& gameDir, std::string driver, const Probe& probe) {
  while (isOurs(driver)) {
    const std::string next = driver == "Vulkan" ? "D3D9" : "DirectX7";
    const std::wstring dll = gameDir + L"srDD_" + std::wstring(driver.begin(), driver.end()) + L".dll";
    std::string detail;
    if (GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES) {
      detail = "srDD_" + driver + ".dll is not in the game folder";
    } else if (!probe || probe(driver, detail)) {
      if (probe) SLOG("Renderer: %s works here (%s)", driver.c_str(), detail.c_str());
      return driver;
    }
    SLOG("WARNING: Renderer: %s can't be used (%s): trying %s", driver.c_str(), detail.c_str(), next.c_str());
    driver = next;
  }
  return driver;
}

std::map<std::string, std::string> checkDriver(const std::wstring& gameDir) {
  if (!g_mayFallBack || !isOurs(g_driver)) return {};
  const std::string driver = firstUsable(gameDir, g_driver, [&](const std::string& name, std::string& detail) {
    const std::wstring dll = gameDir + L"srDD_" + std::wstring(name.begin(), name.end()) + L".dll";
    HMODULE module = LoadLibraryW(dll.c_str());
    if (!module) {
      detail = "it does not load, error " + std::to_string(GetLastError());
      return false;
    }
    using ProbeFn = int(__cdecl*)(const char**);
    const auto probe = reinterpret_cast<ProbeFn>(GetProcAddress(module, "srDDProbe"));
    if (!probe) {  // an older build of the driver: nothing to ask
      detail = "not tested";
      return true;
    }
    const char* message = nullptr;
    const bool usable = probe(&message) == 0;
    detail = message ? message : "";
    if (!usable) FreeLibrary(module);
    return usable;  // else it stays loaded: sr.dll loads the same file next
  });
  if (driver == g_driver) return {};
  g_driver = driver;
  std::map<std::string, std::string> keys = {{"api_name", "\"" + driver + "\""}};
  if (const char* card = defaultCard(driver)) {
    keys["card_id"] = card;
    g_card = atoi(card);
  }
  return keys;
}

std::string prepare(const std::wstring& gameDir, const Options& options,
                    std::map<RelativePath, FileOverride>& files) {
  g_mayFallBack = false;
  std::string driver = prepareDriver(gameDir, options, files);
  if ((driver == "DirectX7" || driver == "DirectX6") &&
      GetFileAttributesW((gameDir + L"ddraw.dll").c_str()) == INVALID_FILE_ATTRIBUTES) {
    SLOG("Renderer: %s runs on Windows' own DirectDraw (dxwrapper is no longer part of this package): exclusive "
         "fullscreen, no anti-aliasing. Renderer = Vulkan or D3D9 is recommended", driver.c_str());
  }
  std::string card = readGameConfigValue(gameDir, kRdConfig, "card_id");
  if (const auto f = files.find(kRdConfig); f != files.end()) {
    for (const auto& [key, value] : f->second.keys) {
      if (_stricmp(key.c_str(), "card_id") == 0) card = unquote(value);
    }
  }
  g_card = card.empty() ? -1 : atoi(card.c_str());
  return driver;
}

void install(const std::string& driver) {
  g_driver = driver;
  HMODULE sr = GetModuleHandleW(L"sr.dll");
  if (!sr) {
    SLOG("Renderer: sr.dll is not loaded yet, driver hooks not installed");
    return;
  }
  g_loadLibraryA = reinterpret_cast<LoadLibraryAFn>(
      patchImport(sr, "KERNEL32.dll", "LoadLibraryA", reinterpret_cast<void*>(&hookedLoadLibraryA)));
  g_loadLibraryExA = reinterpret_cast<LoadLibraryExAFn>(
      patchImport(sr, "KERNEL32.dll", "LoadLibraryExA", reinterpret_cast<void*>(&hookedLoadLibraryExA)));
  g_getProcAddress = reinterpret_cast<GetProcAddressFn>(
      patchImport(sr, "KERNEL32.dll", "GetProcAddress", reinterpret_cast<void*>(&hookedGetProcAddress)));
  // An import sr.dll does not have is called directly by the hooks that need it.
  if (!g_loadLibraryA) g_loadLibraryA = &LoadLibraryA;
  if (!g_loadLibraryExA) g_loadLibraryExA = &LoadLibraryExA;
  if (!g_getProcAddress) g_getProcAddress = &GetProcAddress;
  SLOG("Renderer: sr.dll driver hooks installed (%s)", driver.empty() ? "log only" : driver.c_str());
}

}  // namespace supreme::renderer
