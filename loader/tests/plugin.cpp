// Stands in for Supreme.asi: says, through the environment, that it was loaded.
#include <windows.h>

BOOL APIENTRY DllMain(HMODULE, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) SetEnvironmentVariableA("LOADER_TEST_PLUGIN", "loaded");
  return TRUE;
}
