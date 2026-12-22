#pragma once

namespace supreme::vulkan_window {

// Two window fixes for our own renderers (srDD_Vulkan.dll, srDD_D3D9.dll), installed only when the game is
// pinned to one of them.
//
// DPI: each sizes its swapchain from the window's client area. In a DPI-unaware process
// Windows reports a scaled-down client area and stretches the picture (3840x2160 at 150 % reads as
// 2560x1440), so the process is made per-monitor DPI aware before the game creates its window. A
// process that is already aware (an AppCompat "high DPI" flag, a manifest) is left alone, and the log
// says so. Nothing is written to the registry.
//
// Closing: Supreme.exe has no quit handling. Its window procedure answers WM_DESTROY with
// PostQuitMessage, but its message pump ignores WM_QUIT, so closing the window from outside (the
// taskbar, Alt+F4 after Alt+Tab) leaves the game running without a window. The game window is
// subclassed and WM_CLOSE ends the process.
void install();

}  // namespace supreme::vulkan_window
