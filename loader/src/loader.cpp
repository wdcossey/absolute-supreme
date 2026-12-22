// dinput.dll next to Supreme.exe: loads Supreme.asi and passes DirectInput on to Windows' own dinput.dll.
//
// HMG_Cetsup_DI.dll imports DINPUT.dll statically, so Windows loads this DLL while the process starts:
// before Supreme.exe's C runtime reads the command line and before the game creates DirectInput, which is
// where the fixes have to be in place. Loading a DLL from DllMain is normally best avoided; here it is the
// point, and Supreme.asi only patches memory and reads its settings at that stage.
#include <windows.h>
#include <unknwn.h>

#include <cstdio>
#include <string>

#include "supreme_version.h"

namespace {

HMODULE g_self = nullptr;
HMODULE g_system = nullptr;
INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;

std::wstring ownFolder() {
  wchar_t path[MAX_PATH] = {};
  const DWORD length = GetModuleFileNameW(g_self, path, MAX_PATH);
  if (!length || length >= MAX_PATH) return {};
  const std::wstring full(path);
  return full.substr(0, full.find_last_of(L"\\/") + 1);
}

// Only written when something failed: without Supreme.asi there is no Supreme.log to say so.
void logFailure(const char* what, DWORD error) {
  char line[256];
  SYSTEMTIME now = {};
  GetLocalTime(&now);
  const int length = snprintf(line, sizeof(line), "%04u-%02u-%02u %02u:%02u:%02u loader " SUPREME_BUILD_VERSION ": %s (error %lu)\r\n", now.wYear, now.wMonth,
                              now.wDay, now.wHour, now.wMinute, now.wSecond, what, error);
  OutputDebugStringA(line);
  HANDLE file = CreateFileW((ownFolder() + L"Supreme-loader.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return;
  DWORD written = 0;
  if (length > 0) WriteFile(file, line, static_cast<DWORD>(length), &written, nullptr);
  CloseHandle(file);
}

BOOL CALLBACK loadSystemDinput(PINIT_ONCE, PVOID, PVOID*) {
  wchar_t folder[MAX_PATH] = {};
  const UINT length = GetSystemDirectoryW(folder, MAX_PATH);
  if (length && length < MAX_PATH) g_system = LoadLibraryW((std::wstring(folder) + L"\\dinput.dll").c_str());
  if (g_system == g_self) g_system = nullptr;  // never call ourselves
  if (!g_system) logFailure("The system's dinput.dll could not be loaded", GetLastError());
  return TRUE;
}

// On the first call, not in DllMain: nothing needs DirectInput before the game asks for it.
template <typename Fn>
Fn systemFunction(const char* name) {
  InitOnceExecuteOnce(&g_once, loadSystemDinput, nullptr, nullptr);
  return g_system ? reinterpret_cast<Fn>(GetProcAddress(g_system, name)) : nullptr;
}

}  // namespace

extern "C" {

HRESULT WINAPI proxyDirectInputCreateA(HINSTANCE instance, DWORD version, void** out, IUnknown* outer) {
  const auto fn = systemFunction<decltype(&proxyDirectInputCreateA)>("DirectInputCreateA");
  return fn ? fn(instance, version, out, outer) : E_FAIL;
}

HRESULT WINAPI proxyDirectInputCreateW(HINSTANCE instance, DWORD version, void** out, IUnknown* outer) {
  const auto fn = systemFunction<decltype(&proxyDirectInputCreateW)>("DirectInputCreateW");
  return fn ? fn(instance, version, out, outer) : E_FAIL;
}

HRESULT WINAPI proxyDirectInputCreateEx(HINSTANCE instance, DWORD version, REFIID iid, void** out, IUnknown* outer) {
  const auto fn = systemFunction<decltype(&proxyDirectInputCreateEx)>("DirectInputCreateEx");
  return fn ? fn(instance, version, iid, out, outer) : E_FAIL;
}

HRESULT WINAPI proxyDllCanUnloadNow() { return S_FALSE; }

HRESULT WINAPI proxyDllGetClassObject(REFCLSID clsid, REFIID iid, void** out) {
  const auto fn = systemFunction<decltype(&proxyDllGetClassObject)>("DllGetClassObject");
  return fn ? fn(clsid, iid, out) : CLASS_E_CLASSNOTAVAILABLE;
}

// Registering DirectInput is Windows' business, not this copy's.
HRESULT WINAPI proxyDllRegisterServer() { return E_NOTIMPL; }
HRESULT WINAPI proxyDllUnregisterServer() { return E_NOTIMPL; }

}  // extern "C"

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    g_self = module;
    DisableThreadLibraryCalls(module);
    if (!LoadLibraryW((ownFolder() + L"Supreme.asi").c_str())) {
      logFailure("Supreme.asi could not be loaded: the game runs without the fixes", GetLastError());
    }
  }
  return TRUE;  // the game can start either way
}
