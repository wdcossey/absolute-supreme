// The six srDD exports sr.dll looks up by name (spec 1.3), plus one for the test harness.
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <new>

#include "log.hpp"
#include "srdd.hpp"
#include "status.hpp"
#include "vulkan_device.hpp"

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
  return "Vulkan";  // must match the file name suffix and rd_config.txt's api_name
}

void __cdecl srDDConfigureDriver(const char* options) {
  // HMG_3DE passes the DirectX option string to every driver; nothing here applies to Vulkan.
  VLOG("srDDConfigureDriver(\"%s\"): ignored", options ? options : "(null)");
}

K __cdecl srDDGetDeviceCount() {
  return 1;  // the GPU is picked in createContext, when there is a window to present to
}

const char* __cdecl srDDGetDeviceName(K index) {
  return index == 0 ? "Generic Vulkan" : nullptr;
}

srdd::Device* __cdecl srDDInitDevice(K index) {
  VLOG("srDDInitDevice(%lu)", index);
  if (index != 0) return nullptr;
  return new (std::nothrow) srdd::VulkanDevice();
}

// Not part of the srDD interface: the status of the last createContext / openWindow, for the
// harness to tell "no Vulkan here" (skip) from a real failure.
int __cdecl srDDVulkanGetLastError(const char** message) {
  return static_cast<int>(srdd::lastStatus(message));
}

}  // extern "C"

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(module);
  if (reason == DLL_PROCESS_DETACH) {
    srdd::log::setExiting();
    srdd::VulkanDevice::logLiveSummaries();  // the game may exit without deleting its device
    VLOG("unloaded");
  }
  return TRUE;
}
