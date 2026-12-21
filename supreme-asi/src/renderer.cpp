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
// The five shipped drivers, plus our own srDD_Vulkan.dll (srdd/, opt-in).
constexpr const char* kDrivers[] = {"DirectX7", "DirectX6", "OpenGL", "Glide3x", "Software2", "Vulkan"};

// Device number (card_id) Display_Config.exe picks for the hardware T&L device with dxwrapper's
// device list; for OpenGL and Vulkan the only device is 0. Other drivers keep whatever rd_config.txt says.
const char* defaultCard(const std::string& driver) {
  if (driver == "DirectX7") return "3";
  if (driver == "OpenGL") return "0";
  if (driver == "Vulkan") return "0";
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

// sr.dll's srVectorProcessor::loadBest asks every srVP_*.dll for its priority (srGetVectorProcessorID),
// then, from the highest down, calls srInitVectorProcessor, which returns NULL when the CPU lacks
// what that pipeline needs. The last one that accepts is used. Logged so we can see the pick on
// platforms where it matters (Rosetta is slow at the x87 pipelines, fine with SSE).
using VpIdFn = long(__cdecl*)();
using VpInitFn = void*(__cdecl*)();
VpIdFn g_vpId = nullptr;
VpInitFn g_vpInit = nullptr;
std::string g_vpIdName, g_vpInitName;
std::set<std::string> g_vpIdLogged;
bool g_sseOnModernCpus = false;

// srVP_KNI.dll's CPU check (called from srInitVectorProcessor): after CPUID 1 it requires
// family == 6 (jne -> fail at +0xB0D5) and then model == 7 (je -> accept at +0xB0EB).
void patchKniCpuCheck(HMODULE kni) {
  auto* base = reinterpret_cast<unsigned char*>(kni);
  static const unsigned char kFamilyJne[] = {0x0f, 0x85, 0x26, 0x00, 0x00, 0x00};
  static const unsigned char kModelJe[] = {0x0f, 0x84, 0x05, 0x00, 0x00, 0x00};
  static const unsigned char kNops[] = {0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
  static const unsigned char kJmp[] = {0x90, 0xe9, 0x05, 0x00, 0x00, 0x00};  // nop; jmp to the same target
  unsigned char* family = base + 0xB0D5;
  unsigned char* model = base + 0xB0EB;
  if (memcmp(family, kNops, 6) == 0 && memcmp(model, kJmp, 6) == 0) return;  // already patched (same load)
  if (memcmp(family - 3, "\x83\xf8\x06", 3) != 0 || memcmp(family, kFamilyJne, 6) != 0 ||
      memcmp(model - 3, "\x83\xf8\x07", 3) != 0 || memcmp(model, kModelJe, 6) != 0) {
    SLOG("Renderer: srVP_KNI.dll is not the build we know (CPU check bytes differ); SSEPipeline not applied");
    return;
  }
  DWORD old = 0;
  if (!VirtualProtect(family, model + 6 - family, PAGE_EXECUTE_READWRITE, &old)) return;
  memcpy(family, kNops, 6);
  memcpy(model, kJmp, 6);
  VirtualProtect(family, model + 6 - family, old, &old);
  FlushInstructionCache(GetCurrentProcess(), family, model + 6 - family);
  SLOG("Renderer: srVP_KNI.dll CPU check relaxed in memory (SSEPipeline = 1): it now accepts any CPU with SSE");
}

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
    if (g_sseOnModernCpus && _stricmp(g_vpInitName.c_str(), "srVP_KNI.dll") == 0) patchKniCpuCheck(module);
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
  for (const auto& [key, value] : override.keys) {
    if (_stricmp(key.c_str(), "api_name") == 0) fromCommandLine = unquote(value);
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
    if (override.keys.empty() && !override.replaceWhole) files.erase(kRdConfig);
    SLOG("Renderer: %s (rd_config.txt, [Display] Renderer = config)", configured.c_str());
    return canonicalName(configured);
  }

  std::string pinned = canonicalName(options.renderer);
  if (pinned.empty()) {
    SLOG("WARNING: [Display] Renderer = %s is not a renderer (DirectX7, DirectX6, OpenGL, Glide3x, Software2, "
         "Vulkan or config): using DirectX7",
         options.renderer.c_str());
    pinned = "DirectX7";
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

std::string canonicalName(const std::string& name) {
  for (const char* driver : kDrivers) {
    if (_stricmp(name.c_str(), driver) == 0) return driver;
  }
  return {};
}

std::string prepare(const std::wstring& gameDir, const Options& options,
                    std::map<RelativePath, FileOverride>& files) {
  std::string driver = prepareDriver(gameDir, options, files);
  std::string card = readGameConfigValue(gameDir, kRdConfig, "card_id");
  if (const auto f = files.find(kRdConfig); f != files.end()) {
    for (const auto& [key, value] : f->second.keys) {
      if (_stricmp(key.c_str(), "card_id") == 0) card = unquote(value);
    }
  }
  g_card = card.empty() ? -1 : atoi(card.c_str());
  return driver;
}

void install(const std::string& driver, bool sseOnModernCpus) {
  g_sseOnModernCpus = sseOnModernCpus;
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
