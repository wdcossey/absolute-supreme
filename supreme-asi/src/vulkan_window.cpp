#include "vulkan_window.hpp"

#include <windows.h>

#include "iat.hpp"
#include "log.hpp"

namespace supreme::vulkan_window {
namespace {

// Declared here so the build does not depend on the SDK's _WIN32_WINNT.
using SetProcessDpiAwarenessContextFn = BOOL(WINAPI*)(HANDLE);
using GetThreadDpiAwarenessContextFn = HANDLE(WINAPI*)();
using GetAwarenessFromDpiAwarenessContextFn = int(WINAPI*)(HANDLE);
using SetProcessDPIAwareFn = BOOL(WINAPI*)();
using IsProcessDPIAwareFn = BOOL(WINAPI*)();
const HANDLE kPerMonitorAwareV2 = reinterpret_cast<HANDLE>(static_cast<LONG_PTR>(-4));  // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2

const char* awarenessName(int awareness) {
  switch (awareness) {
    case 0: return "unaware";
    case 1: return "system aware";
    case 2: return "per-monitor aware";
    default: return "unknown";
  }
}

void makeDpiAware() {
  HMODULE user32 = GetModuleHandleW(L"user32.dll");
  if (!user32) user32 = LoadLibraryW(L"user32.dll");
  if (!user32) return;
  const auto getContext =
      reinterpret_cast<GetThreadDpiAwarenessContextFn>(GetProcAddress(user32, "GetThreadDpiAwarenessContext"));
  const auto getAwareness = reinterpret_cast<GetAwarenessFromDpiAwarenessContextFn>(
      GetProcAddress(user32, "GetAwarenessFromDpiAwarenessContext"));
  const auto setContext =
      reinterpret_cast<SetProcessDpiAwarenessContextFn>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
  const auto isAware = reinterpret_cast<IsProcessDPIAwareFn>(GetProcAddress(user32, "IsProcessDPIAware"));
  const auto setAware = reinterpret_cast<SetProcessDPIAwareFn>(GetProcAddress(user32, "SetProcessDPIAware"));

  if (getContext && getAwareness) {
    const int awareness = getAwareness(getContext());
    if (awareness > 0) {
      SLOG("DPI: the process is already %s (a compatibility setting or manifest); left as it is", awarenessName(awareness));
      return;
    }
  } else if (isAware && isAware()) {
    SLOG("DPI: the process is already DPI aware; left as it is");
    return;
  }
  if (setContext && setContext(kPerMonitorAwareV2)) {
    SLOG("DPI: made the process per-monitor DPI aware (v2) for srDD_Vulkan.dll, so the window's size is in real pixels");
    return;
  }
  const DWORD error = GetLastError();
  if (setAware && setAware()) {
    SLOG("DPI: made the process system DPI aware for srDD_Vulkan.dll (per-monitor failed, error %lu)", error);
    return;
  }
  SLOG("WARNING: DPI: could not make the process DPI aware (error %lu); with display scaling above 100 %% the "
       "Vulkan renderer gets a scaled-down window",
       error);
}

using CreateWindowExAFn = HWND(WINAPI*)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
CreateWindowExAFn g_createWindowExA = nullptr;
WNDPROC g_gameProc = nullptr;
HWND g_gameWindow = nullptr;

LRESULT CALLBACK gameWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
  // Only WM_CLOSE (the user closing the window: Alt+F4, the taskbar). Supreme.exe's message pump
  // (0x455920) ignores WM_QUIT, so without this the game runs on with no window. WM_DESTROY is left
  // alone: the game's own exit path may destroy the window before its remaining clean-up runs.
  if (message == WM_CLOSE && hwnd == g_gameWindow) {
    SLOG("Window: closed (WM_CLOSE): the game has no quit handling of its own, ending the process");
    ExitProcess(0);
  }
  return CallWindowProcA(g_gameProc, hwnd, message, wParam, lParam);
}

HWND WINAPI hookedCreateWindowExA(DWORD exStyle, LPCSTR className, LPCSTR title, DWORD style, int x, int y, int width,
                                  int height, HWND parent, HMENU menu, HINSTANCE instance, LPVOID param) {
  HWND hwnd = g_createWindowExA(exStyle, className, title, style, x, y, width, height, parent, menu, instance, param);
  // Supreme.exe creates one window, class "Supreme", at 0x4019c2 (WinMain).
  const bool game = reinterpret_cast<ULONG_PTR>(className) > 0xffff && lstrcmpiA(className, "Supreme") == 0;
  if (hwnd && game && !g_gameWindow) {
    g_gameWindow = hwnd;
    g_gameProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrA(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&gameWindowProc)));
    char name[64] = "?";
    if (reinterpret_cast<ULONG_PTR>(className) > 0xffff) lstrcpynA(name, className, sizeof(name));
    SLOG("Window: game window created (class \"%s\"): closing it ends the process", name);
  }
  return hwnd;
}

}  // namespace

void install() {
  makeDpiAware();
  HMODULE exe = GetModuleHandleW(nullptr);
  g_createWindowExA = reinterpret_cast<CreateWindowExAFn>(
      patchImport(exe, "USER32.dll", "CreateWindowExA", reinterpret_cast<void*>(&hookedCreateWindowExA)));
  if (!g_createWindowExA) SLOG("WARNING: Window: CreateWindowExA import not found in the exe; closing the window will not quit");
}

}  // namespace supreme::vulkan_window
