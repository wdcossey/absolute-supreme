// Imports DINPUT.dll statically, like the game: checks that the loader next to it was used, that it had
// loaded Supreme.asi before the program's own code ran, and that DirectInput still works through it.
#include <windows.h>
#include <dinput.h>

#include <cstdio>
#include <string>

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++g_failures;
}

bool pluginLoaded() {
  char value[16] = {};
  return GetEnvironmentVariableA("LOADER_TEST_PLUGIN", value, sizeof(value)) != 0;
}

const bool g_loadedBeforeMain = pluginLoaded();  // runs in the C runtime's start-up, before main

}  // namespace

int main() {
  check(g_loadedBeforeMain, "Supreme.asi was loaded before the program's own code ran");

  wchar_t exe[MAX_PATH] = {}, dll[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  HMODULE loader = GetModuleHandleW(L"dinput.dll");
  GetModuleFileNameW(loader, dll, MAX_PATH);
  const std::wstring folder = std::wstring(exe).substr(0, std::wstring(exe).find_last_of(L'\\'));
  check(_wcsnicmp(dll, folder.c_str(), folder.size()) == 0, "dinput.dll is the one next to the program");

  for (const char* name : {"DirectInputCreateA", "DirectInputCreateW", "DirectInputCreateEx", "DllCanUnloadNow",
                           "DllGetClassObject", "DllRegisterServer", "DllUnregisterServer"}) {
    check(GetProcAddress(loader, name) != nullptr, name);
  }

  // Creates DirectInput only; no devices are enumerated.
  IDirectInputA* input = nullptr;
  const HRESULT hr = DirectInputCreateA(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, &input, nullptr);
  check(SUCCEEDED(hr) && input, "DirectInputCreateA (version 5) gives an IDirectInput");
  if (input) {
    IDirectInputDeviceA* keyboard = nullptr;
    check(SUCCEEDED(input->CreateDevice(GUID_SysKeyboard, &keyboard, nullptr)) && keyboard, "it creates the system keyboard");
    if (keyboard) keyboard->Release();
    input->Release();
  }
  return g_failures ? 1 : 0;
}
