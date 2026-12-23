// The six srDD exports sr.dll looks up by name (spec 1.3), plus the harness's exports (status,
// settings, queries, frame capture).
// Shared by every back end; srDD.def.in keeps the names undecorated.
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "backend.hpp"
#include "config.hpp"
#include "core_device.hpp"
#include "fpu.hpp"
#include "log.hpp"
#include "srdd.hpp"
#include "status.hpp"

namespace srdd {
namespace {
SRWLOCK g_statusLock = SRWLOCK_INIT;
Status g_status = kStatusOk;
char g_message[256] = "no context yet";
char g_messageCopy[256] = "";
}  // namespace

void setStatus(Status status, const char* format, ...) {
  AcquireSRWLockExclusive(&g_statusLock);
  g_status = status;
  va_list args;
  va_start(args, format);
  vsnprintf(g_message, sizeof(g_message), format, args);
  va_end(args);
  ReleaseSRWLockExclusive(&g_statusLock);
}

Status lastStatus(const char** message) {
  AcquireSRWLockExclusive(&g_statusLock);
  const Status status = g_status;
  snprintf(g_messageCopy, sizeof(g_messageCopy), "%s", g_message);
  ReleaseSRWLockExclusive(&g_statusLock);
  if (message) *message = g_messageCopy;
  return status;
}

}  // namespace srdd

using srdd::K;

extern "C" {

K __cdecl srDDGetDriverApiVersion() {
  return srdd::kApiVersion;
}

const char* __cdecl srDDGetDriverName() {
  return srdd::kBackendInfo.name;  // must match the file name suffix and rd_config.txt's api_name
}

void __cdecl srDDConfigureDriver(const char* options) {
  // HMG_3DE passes the DirectX option string to every driver; nothing in it applies here.
  VLOG("srDDConfigureDriver(\"%s\"): ignored", options ? options : "(null)");
}

K __cdecl srDDGetDeviceCount() {
  return 1;  // the GPU is picked in createContext, when there is a window to present to
}

const char* __cdecl srDDGetDeviceName(K index) {
  return index == 0 ? srdd::kBackendInfo.deviceName : nullptr;
}

srdd::Device* __cdecl srDDInitDevice(K index) {
  VLOG("srDDInitDevice(%lu)", index);
  if (index != 0) return nullptr;
  return new (std::nothrow) srdd::CoreDevice();
}

// Not part of the srDD interface: the status of the last createContext / openWindow, for the
// harness to tell "no GPU / API here" (skip) from a real failure. Also exported as
// srDD<name>GetLastError (srDDVulkanGetLastError), its earlier name.
int __cdecl srDDGetLastStatus(const char** message) {
  return static_cast<int>(srdd::lastStatus(message));
}

// Not part of the srDD interface: can this back end run here? Creates a context on a hidden window, as the
// game's createContext would, and releases it. Returns a Status (0 = usable). Supreme.asi asks at start-up
// and falls back to another renderer.
int __cdecl srDDProbe(const char** message) {
  srdd::fpu::Guard fpuGuard;
  HWND window = CreateWindowExA(0, "STATIC", "", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, nullptr, nullptr);
  if (!window) {
    srdd::setStatus(srdd::kStatusFailed, "probe: no window (error %lu)", GetLastError());
    return static_cast<int>(srdd::lastStatus(message));
  }
  srdd::loadConfig();
  {
    srdd::Diagnostics diagnostics;
    const auto backend = srdd::createBackend(diagnostics);
    if (backend->createContext(window)) {
      srdd::setStatus(srdd::kStatusOk, "%s", backend->caps().deviceName);
      backend->destroyContext();
    }
  }
  DestroyWindow(window);
  const srdd::Status status = srdd::lastStatus(message);
  VLOG("srDDProbe: %s (status %d)", status == srdd::kStatusOk ? "usable" : "not usable", static_cast<int>(status));
  return static_cast<int>(status);
}

// Not part of the srDD interface either: sets a [Renderer] setting as the ini or a hotkey would
// (AntiAliasing applies at the next openWindow). 0 = done, 1 = unknown key or bad value (logged).
int __cdecl srDDSetOption(const char* key, const char* value) {
  if (!key || !value) return 1;
  srdd::loadConfig();  // so a later first device does not read the ini over this
  if (_stricmp(key, "Hotkey") == 0) {  // the harness: a hotkey's action, as if pressed
    srdd::CoreDevice* device = srdd::CoreDevice::newest();
    return device && device->hotkey(value) ? 0 : 1;
  }
  std::string error;
  if (!srdd::applyConfigValue(srdd::config(), key, value, error)) {
    VLOG("srDDSetOption: %s", error.c_str());
    return 1;
  }
  VLOG("srDDSetOption(%s = %s): %s", key, value, srdd::describeConfig(srdd::config()).c_str());
  return 0;
}

// What the newest device actually uses ("samples", ...), for the harness. Writes a terminated string;
// 0 = answered, 1 = unknown key or no device.
int __cdecl srDDQuery(const char* key, char* out, int size) {
  if (!key || !out || size <= 0) return 1;
  out[0] = 0;
  srdd::CoreDevice* device = srdd::CoreDevice::newest();
  const std::string answer = device ? device->query(key) : std::string();
  if (answer.empty()) return 1;
  snprintf(out, static_cast<size_t>(size), "%s", answer.c_str());
  return 0;
}

// Debug capture of the presented image (overlay included), for the harness: 0 = copied (RGBA8, rows top
// first, *width x *height), 1 = none yet (one is armed: flip, then call again), 2 = too small or no device.
int __cdecl srDDCaptureFrame(uint32_t* pixels, int maxPixels, int* width, int* height) {
  srdd::CoreDevice* device = srdd::CoreDevice::newest();
  if (!device || !width || !height) return 2;
  std::vector<uint32_t> rgba;
  uint32_t w = 0, h = 0;
  if (!device->captureFrame(rgba, w, h)) return 1;
  *width = static_cast<int>(w);
  *height = static_cast<int>(h);
  if (!pixels || maxPixels < 0 || rgba.size() > static_cast<size_t>(maxPixels)) return 2;
  memcpy(pixels, rgba.data(), rgba.size() * 4);
  return 0;
}

}  // extern "C"

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(module);
  if (reason == DLL_PROCESS_DETACH) {
    srdd::log::setExiting();
    srdd::CoreDevice::logLiveSummaries();  // the game may exit without deleting its device
    VLOG("unloaded");
  }
  return TRUE;
}
