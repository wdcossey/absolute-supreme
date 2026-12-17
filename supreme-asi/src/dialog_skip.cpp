#include "dialog_skip.hpp"

#include <windows.h>
#include <process.h>

#include <cstdarg>
#include <cstring>
#include <vector>

#include "iat.hpp"
#include "log.hpp"

namespace supreme::dialog {
namespace {

bool isDisplayConfig(const char* path) {
  if (!path) return false;
  const char* name = strrchr(path, '\\');
  name = name ? name + 1 : path;
  return _stricmp(name, "Display_Config.exe") == 0;
}

bool shiftHeld() { return (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0; }

intptr_t __cdecl hookedSpawnl(int mode, const char* command, const char* arg0, ...) {
  if (isDisplayConfig(command)) {
    if (!shiftHeld()) {
      SLOG("Display_Config.exe skipped (hold Shift at start-up to show it)");
      return 0;
    }
    SLOG("Shift held: showing Display_Config.exe");
  }

  std::vector<const char*> argv{arg0};
  va_list args;
  va_start(args, arg0);
  for (const char* arg = arg0; arg;) {
    arg = va_arg(args, const char*);
    argv.push_back(arg);
  }
  va_end(args);

  intptr_t result = _spawnv(mode, command, argv.data());
  SLOG("_spawnl(%d, \"%s\") -> %ld", mode, command ? command : "(null)", static_cast<long>(result));
  return result;
}

}  // namespace

bool install() {
  void* previous = patchImport(GetModuleHandleW(nullptr), "MSVCRT.dll", "_spawnl",
                               reinterpret_cast<void*>(&hookedSpawnl));
  SLOG("Config dialog skip: %s", previous ? "installed" : "MSVCRT!_spawnl import not found");
  return previous != nullptr;
}

}  // namespace supreme::dialog
