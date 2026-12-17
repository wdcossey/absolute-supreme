#include "engine_log.hpp"

#include <windows.h>

#include "log.hpp"

namespace supreme::engine {

void enableLogging() {
  using ToggleLogging = void(__fastcall*)(bool);
  HMODULE kernel = GetModuleHandleW(L"HMG_Kernel.dll");
  auto toggle = kernel ? reinterpret_cast<ToggleLogging>(
                             GetProcAddress(kernel, "?Toggle_Logging@Kernel@Housemarque@@YIX_N@Z"))
                       : nullptr;
  if (!toggle) {
    SLOG("Engine log: Toggle_Logging export not found");
    return;
  }
  toggle(true);
  SLOG("Engine log enabled (HMGEHLOG.TXT)");
}

}  // namespace supreme::engine
