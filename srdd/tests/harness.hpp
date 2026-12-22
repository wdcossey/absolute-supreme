// Shared by the harness's source files.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

#include "srdd.hpp"

namespace harness {

extern int g_passed;
extern int g_failed;
extern std::string g_logPath;
// The driver's settings and what it set up (srDDSetOption / srDDQuery). Empty / false when the DLL lacks
// the exports.
using SetOptionFn = int(__cdecl*)(const char* key, const char* value);
using QueryFn = int(__cdecl*)(const char* key, char* out, int size);
extern SetOptionFn g_setOption;
extern QueryFn g_query;
using CaptureFn = int(__cdecl*)(uint32_t* pixels, int maxPixels, int* width, int* height);
extern CaptureFn g_capture;  // srDDCaptureFrame: the presented image, overlay included
bool setOption(const char* key, const char* value);
bool softwareRenderer();  // Microsoft Basic Render Driver (WARP), as on CI runners
std::string query(const char* key);  // the driver's log, srDD_<name>.log next to the DLL
void check(bool ok, const char* format, ...);
void note(const char* format, ...);
void pump();

// render_tests.cpp. Each runs on an open 640x480 windowed device and leaves it open.
void drawTests(srdd::Device* device, const srdd::OpenInfo& open, HWND hwnd);
void textureTests(srdd::Device* device, const srdd::OpenInfo& open, HWND hwnd);
// feature_tests.cpp: the renderer settings (#41). Reopen the window where a setting needs it and leave
// it open with the defaults.
void featureTests(srdd::Device* device, const srdd::OpenInfo& open, HWND hwnd);
// Minimise / restore on the open device, then a second device whose window is destroyed mid-frame.
void windowTests(srdd::Device* device, const srdd::OpenInfo& open, HWND hwnd, srdd::InitDeviceFn initDevice);

}  // namespace harness
