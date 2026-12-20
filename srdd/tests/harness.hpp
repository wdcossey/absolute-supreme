// Shared by the harness's source files.
#pragma once

#include <windows.h>

#include <string>

#include "srdd.hpp"

namespace harness {

extern int g_passed;
extern int g_failed;
extern std::string g_logPath;  // the driver's log, srDD_<name>.log next to the DLL
void check(bool ok, const char* format, ...);
void note(const char* format, ...);
void pump();

// render_tests.cpp. Each runs on an open 640x480 windowed device and leaves it open.
void drawTests(srdd::Device* device, const srdd::OpenInfo& open, HWND hwnd);
void textureTests(srdd::Device* device, const srdd::OpenInfo& open, HWND hwnd);
// Minimise / restore on the open device, then a second device whose window is destroyed mid-frame.
void windowTests(srdd::Device* device, const srdd::OpenInfo& open, HWND hwnd, srdd::InitDeviceFn initDevice);

}  // namespace harness
