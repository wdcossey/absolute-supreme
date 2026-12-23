// Test harness for our srDD drivers (srDD_Vulkan.dll, and any other back end on the shared core).
// Loads the driver the way sr.dll does (LoadLibraryA, then GetProcAddress by name for the six
// exports) and calls the device through its vtable. The driver's name is taken from the file name
// (srDD_<name>.dll), so the same tests run against every back end.
//
//   srdd_harness [--interface] [--render] [--fullscreen] [--foreground] [--dll PATH]
//
// --interface  exports, vtable and the query slots; needs no GPU.
// --render     createContext, openWindow (windowed 640x480), clears with read-back, flips, a resize,
//              a reopen, then teardown. Exits 77 (skipped) when the back end finds no device or
//              nothing to present to.
// --fullscreen also opens the window "fullscreen" (borderless over the monitor; the display mode is
//              never changed). Not part of ctest: it covers the screen for a moment.
// --foreground another window has the focus, then openWindow must activate the game's window (the
//              driver's Foreground setting); the focus is given back afterwards. Not part of ctest:
//              it takes the focus for a moment. Other runs set Foreground = 0 so they never take it.
// With no test option, --interface and --render run. The default DLL is srDD_Vulkan.dll next to the exe.
#include <windows.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "harness.hpp"
#include "srdd.hpp"

using namespace srdd;

namespace harness {

int g_passed = 0;
int g_failed = 0;
std::string g_logPath;
SetOptionFn g_setOption = nullptr;
QueryFn g_query = nullptr;
CaptureFn g_capture = nullptr;

bool setOption(const char* key, const char* value) {
  return g_setOption && g_setOption(key, value) == 0;
}

static bool g_softwareRenderer = false;

bool softwareRenderer() { return g_softwareRenderer; }

std::string query(const char* key) {
  char out[256] = {};
  if (!g_query || g_query(key, out, sizeof(out)) != 0) return std::string();
  return out;
}

void check(bool ok, const char* format, ...) {
  char text[512];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  printf("  %s %s\n", ok ? "ok  " : "FAIL", text);
  (ok ? g_passed : g_failed)++;
}

void note(const char* format, ...) {
  va_list args;
  va_start(args, format);
  printf("  ");
  vprintf(format, args);
  printf("\n");
  va_end(args);
}

}  // namespace harness

using namespace harness;

namespace {

constexpr int kSkip = 77;

bool terminated(const char (&s)[64]) {
  return memchr(s, 0, sizeof(s)) != nullptr;
}

struct Driver {
  std::string path;
  HMODULE module = nullptr;
  uintptr_t base = 0, end = 0;
  GetDriverApiVersionFn apiVersion = nullptr;
  GetDriverNameFn name = nullptr;
  ConfigureDriverFn configure = nullptr;
  GetDeviceCountFn deviceCount = nullptr;
  GetDeviceNameFn deviceName = nullptr;
  InitDeviceFn initDevice = nullptr;
  int(__cdecl* lastError)(const char**) = nullptr;
  std::string expectedName;  // from the file name: srDD_<name>.dll
};

// "C:\\x\\srDD_Vulkan.dll" -> "Vulkan"
std::string nameFromPath(const std::string& path) {
  std::string file = path.substr(path.find_last_of("\\/") + 1);
  const size_t dot = file.find_last_of('.');
  if (dot != std::string::npos) file = file.substr(0, dot);
  return file.size() > 5 && _strnicmp(file.c_str(), "srDD_", 5) == 0 ? file.substr(5) : file;
}

bool load(Driver& d) {
  d.module = LoadLibraryA(d.path.c_str());
  check(d.module != nullptr, "LoadLibraryA(%s)", d.path.c_str());
  if (!d.module) return false;
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(d.module);
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const char*>(d.module) + dos->e_lfanew);
  d.base = reinterpret_cast<uintptr_t>(d.module);
  d.end = d.base + nt->OptionalHeader.SizeOfImage;
  d.apiVersion = reinterpret_cast<GetDriverApiVersionFn>(GetProcAddress(d.module, "srDDGetDriverApiVersion"));
  d.name = reinterpret_cast<GetDriverNameFn>(GetProcAddress(d.module, "srDDGetDriverName"));
  d.configure = reinterpret_cast<ConfigureDriverFn>(GetProcAddress(d.module, "srDDConfigureDriver"));
  d.deviceCount = reinterpret_cast<GetDeviceCountFn>(GetProcAddress(d.module, "srDDGetDeviceCount"));
  d.deviceName = reinterpret_cast<GetDeviceNameFn>(GetProcAddress(d.module, "srDDGetDeviceName"));
  d.initDevice = reinterpret_cast<InitDeviceFn>(GetProcAddress(d.module, "srDDInitDevice"));
  d.lastError = reinterpret_cast<int(__cdecl*)(const char**)>(GetProcAddress(d.module, "srDDGetLastStatus"));
  if (!d.lastError) {  // the first srDD_Vulkan builds
    d.lastError = reinterpret_cast<int(__cdecl*)(const char**)>(GetProcAddress(d.module, "srDDVulkanGetLastError"));
  }
  g_setOption = reinterpret_cast<SetOptionFn>(GetProcAddress(d.module, "srDDSetOption"));
  g_query = reinterpret_cast<QueryFn>(GetProcAddress(d.module, "srDDQuery"));
  g_capture = reinterpret_cast<CaptureFn>(GetProcAddress(d.module, "srDDCaptureFrame"));
  const bool all = d.apiVersion && d.name && d.configure && d.deviceCount && d.deviceName && d.initDevice;
  check(all, "the six srDD exports resolve by undecorated name");
  return all;
}

int status(const Driver& d, const char** message) {
  static const char* none = "(no srDDGetLastStatus export)";
  *message = none;
  return d.lastError ? d.lastError(message) : 5;
}

// Calls vtable slot `slot` directly (__thiscall), independent of the shared class declaration, to
// prove the slot numbers rather than only the header's order.
template <typename R, typename... A>
R callSlot(Device* device, int slot, A... args) {
  using Fn = R(__thiscall*)(void*, A...);
  void** vtable = *reinterpret_cast<void***>(device);
  return reinterpret_cast<Fn>(vtable[slot])(device, args...);
}

bool executable(const void* p) {
  MEMORY_BASIC_INFORMATION mbi = {};
  if (!VirtualQuery(p, &mbi, sizeof(mbi))) return false;
  const DWORD x = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
  return (mbi.Protect & x) != 0;
}

std::string logPath(const Driver& d) {
  std::string dir = d.path;
  const size_t slash = dir.find_last_of("\\/");
  dir = slash == std::string::npos ? std::string() : dir.substr(0, slash + 1);
  return dir + "srDD_" + d.expectedName + ".log";
}

std::string readFile(const std::string& path) {
  // The driver still has the log open for writing: share both ways (fopen_s would deny write sharing).
  std::string text;
  HANDLE f = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) return text;
  char buffer[4096];
  DWORD n = 0;
  while (ReadFile(f, buffer, sizeof(buffer), &n, nullptr) && n) text.append(buffer, n);
  CloseHandle(f);
  return text;
}

// sr.dll's defaults before getInfo (initDDInfo), so the test sees what the driver changes.
Info srDefaultInfo() {
  Info info = {};
  info.subPixelBits = 4;
  info.depthBits = 0x10;
  info.unknown10 = 1.0f;
  info.unknown14 = 65536.0f;
  info.unknown1c = 0x100;
  info.colourQuantum = 1.0f / 255.0f;
  info.textureMemory = 0x200000;
  info.textureStages = 1;
  info.minTextureSize = 1;
  info.maxTextureSize = 0x100;
  info.maxAspectRatio = 1;
  snprintf(info.deviceName, sizeof(info.deviceName), "Unknown");
  return info;
}

bool isRgba8(const PixelFormat& f) {
  return f.redBits == 8 && f.redShift == 0 && f.greenBits == 8 && f.greenShift == 8 && f.blueBits == 8 &&
         f.blueShift == 16 && f.alphaBits == 8 && f.alphaShift == 24 && f.type == 0 && f.bytesPerPixelMinus1 == 3;
}

// ---------------------------------------------------------------------------------------------

void interfaceTests(Driver& d) {
  printf("interface (no GPU needed)\n");
  const K version = d.apiVersion();
  check(version >= kApiVersion, "srDDGetDriverApiVersion() = 0x%lx (>= 0x128)", version);
  const char* name = d.name();
  check(name && _stricmp(name, d.expectedName.c_str()) == 0, "srDDGetDriverName() = \"%s\" (the file name says \"%s\")",
        name ? name : "(null)", d.expectedName.c_str());
  d.configure("DISABLENONDISPLAYDEVICES=0,DISABLEPRIMARYHEL=1, ENABLETRIPLEBUFFER=0");
  d.configure(nullptr);
  check(true, "srDDConfigureDriver accepts HMG_3DE's DirectX option string and NULL");
  const K count = d.deviceCount();
  check(count == 1, "srDDGetDeviceCount() = %lu", count);
  check(d.initDevice(1) == nullptr, "srDDInitDevice(1) = NULL");
  Device* device = d.initDevice(0);
  check(device != nullptr, "srDDInitDevice(0) returns a device");
  const char* deviceName = d.deviceName(0);
  check(deviceName && *deviceName, "srDDGetDeviceName(0) = \"%s\" (called after InitDevice, as sr.dll does)",
        deviceName ? deviceName : "(null)");
  check(d.deviceName(1) == nullptr, "srDDGetDeviceName(1) = NULL");
  if (!device) return;

  void** vtable = *reinterpret_cast<void***>(device);
  const auto vt = reinterpret_cast<uintptr_t>(vtable);
  check(vt >= d.base && vt + kSlotCount * sizeof(void*) <= d.end, "vtable at +0x%zx is inside the DLL",
        static_cast<size_t>(vt - d.base));
  int inside = 0;
  for (int i = 0; i < kSlotCount; ++i) {
    const auto p = reinterpret_cast<uintptr_t>(vtable[i]);
    if (p >= d.base && p < d.end && executable(vtable[i])) {
      ++inside;
    } else {
      note("slot %d (%s) -> %p is not code in the DLL", i, kSlotNames[i], vtable[i]);
    }
  }
  check(inside == kSlotCount, "all %d vtable entries point to code in the DLL (%d do)", kSlotCount, inside);

  DriverInfo di = {};
  di.srApiVersion = kApiVersion;
  callSlot<void>(device, 32, &di);
  check(di.driverApiVersion == kApiVersion, "slot 32 getDriverInfo: driver API 0x%lx", di.driverApiVersion);
  check(terminated(di.name) && _stricmp(di.name, d.expectedName.c_str()) == 0, "slot 32 getDriverInfo: name \"%s\"", di.name);
  check(terminated(di.version) && di.version[0], "slot 32 getDriverInfo: version \"%s\", driver id %lu", di.version,
        di.driverId);

  Info info = srDefaultInfo();
  callSlot<void>(device, 1, &info);
  check(info.maxWidth >= 640 && info.maxHeight >= 480, "slot 1 getInfo: max buffer %lux%lu", info.maxWidth, info.maxHeight);
  check(info.textureStages >= 1 && info.textureStages <= 2, "slot 1 getInfo: %lu texture stages", info.textureStages);
  const bool pow2 = info.maxTextureSize && (info.maxTextureSize & (info.maxTextureSize - 1)) == 0;
  check(pow2 && info.maxTextureSize >= 256 && info.maxTextureSize <= 2048,
        "slot 1 getInfo: textures %lu..%lu, aspect up to %lu (sr.dll has 12 mip levels: <= 2048)", info.minTextureSize,
        info.maxTextureSize, info.maxAspectRatio);
  check(info.maxAspectRatio > 1, "slot 1 getInfo: non-square textures allowed (aspect %lu)", info.maxAspectRatio);
  check(info.unknown10 == 1.0f && info.unknown14 == 65536.0f, "slot 1 getInfo: unknown fields left at sr's defaults");
  const bool strings = terminated(info.deviceName) && terminated(info.deviceVendor) && terminated(info.devicePlatform) &&
                       terminated(info.driverName) && terminated(info.driverVendor) && terminated(info.driverVersion) &&
                       terminated(info.hardwareChipset) && terminated(info.hardwareName) && terminated(info.hardwareVendor);
  check(strings, "slot 1 getInfo: strings terminated (device \"%s\", platform \"%s\")", info.deviceName,
        info.devicePlatform);

  WindowInfoList modes = {};
  callSlot<void>(device, 2, &modes);
  check(modes.count > 0 && modes.modes, "slot 2 getWindowList: %lu modes", modes.count);
  bool has640x16 = false, has640x32 = false, hasDesktop = false, sorted = true, depths = true, fits = true;
  DEVMODEW desktop = {};
  desktop.dmSize = sizeof(desktop);
  EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &desktop);
  for (K i = 0; modes.modes && i < modes.count; ++i) {
    const WindowInfo& m = modes.modes[i];
    has640x16 = has640x16 || (m.width == 640 && m.height == 480 && m.bitsPerPixel == 16);
    has640x32 = has640x32 || (m.width == 640 && m.height == 480 && m.bitsPerPixel == 32);
    hasDesktop = hasDesktop || (m.width == desktop.dmPelsWidth && m.height == desktop.dmPelsHeight && m.bitsPerPixel == 32);
    depths = depths && (m.bitsPerPixel == 16 || m.bitsPerPixel == 32);
    fits = fits && m.width <= info.maxWidth && m.height <= info.maxHeight;
    if (i) {
      const WindowInfo& p = modes.modes[i - 1];
      const bool less = p.width < m.width || (p.width == m.width && (p.height < m.height ||
                        (p.height == m.height && p.bitsPerPixel < m.bitsPerPixel)));
      sorted = sorted && less;
    }
  }
  check(has640x16 && has640x32, "slot 2 getWindowList: 640x480 at 16 and 32 bpp");
  check(hasDesktop, "slot 2 getWindowList: the desktop mode %lux%lu at 32 bpp", desktop.dmPelsWidth, desktop.dmPelsHeight);
  check(sorted && depths && fits, "slot 2 getWindowList: sorted, unique, 16/32 bpp, within getInfo's maximum");

  PixelFormatList formats = {};
  callSlot<void>(device, 3, &formats);
  check(formats.count >= 1 && formats.formats && isRgba8(formats.formats[0]), "slot 3 getTextureFormats: %lu format(s), RGBA8 first",
        formats.count);
  PixelFormat buffer = {};
  callSlot<void>(device, 34, &buffer);
  check(isRgba8(buffer), "slot 34 getBufferPixelFormat: RGBA8 (R in the low byte)");

  K stats[12];
  for (K& s : stats) s = 0xa5a5a5a5;
  callSlot<void>(device, 4, reinterpret_cast<Statistics*>(stats));
  check(stats[10] == 0xa5a5a5a5 && stats[11] == 0xa5a5a5a5, "slot 4 getStatistics writes exactly 10 counters");
  const int busy = callSlot<int>(device, 7);
  check(true, "slot 7 isBusy = %d (GL and DX7 return 1)", busy);

  // Everything before a context, and NULL where sr.dll would pass a reference: must not crash.
  device->getInfo(nullptr);
  device->getWindowList(nullptr);
  device->getTextureFormats(nullptr);
  device->getStatistics(nullptr);
  device->getDriverInfo(nullptr);
  device->getBufferPixelFormat(nullptr);
  device->setClearValues(nullptr);
  device->clearBuffers(nullptr);
  device->update(nullptr);
  device->setScissor(nullptr);
  device->setViewPort(nullptr);
  device->setFogColor(nullptr);
  device->setShader(nullptr);
  device->setTextureParameters(0, nullptr);
  device->bindTexture(0, nullptr);
  device->deleteTexture(nullptr);
  device->texImage(nullptr, 0);
  device->texSubImage(nullptr, 0, 0, 0, 1, 1);
  device->setGlobalPalette(nullptr, 0);
  device->bindPalette(nullptr);
  device->deletePalette(nullptr);
  device->preBindTexture(0, nullptr);
  device->setProjectionMatrix(nullptr, 0);
  device->setVertexArrayInfo(nullptr);
  device->drawElements(5, 3, 2, nullptr);
  device->drawArrays(5, 0, 3);
  device->flipFrame(nullptr, nullptr, 0);
  device->beginFrame();
  device->endFrame();
  device->flushFrame();
  device->closeWindow();
  device->deleteContext();
  const Error lockNull = device->bufferOp(nullptr);
  const OpenInfo open = {640, 480, -1};
  OpenResult result = {};
  const Error openNull = device->openWindow(nullptr, &result);
  const Error openNoContext = device->openWindow(&open, &result);
  check(lockNull != kOk && openNull != kOk && openNoContext != kOk,
        "NULL arguments and calls before createContext are harmless (openWindow without a context = %d)",
        static_cast<int>(openNoContext));

  Texture texture = {};
  texture.format = buffer;
  texture.width = texture.height = 4;
  K pixels[16] = {};
  texture.levels[0] = pixels;
  texture.driverHandle = reinterpret_cast<void*>(1);
  device->bindTexture(0, &texture);
  device->deleteTexture(&texture);
  check(texture.driverHandle == nullptr, "deleteTexture clears the driver handle (+0x68)");

  for (int i = 0; i < 10; ++i) device->setShader(nullptr);
  delete device;  // slot 0, flags 1: what sr.dll's scanDevices does
  check(true, "slot 0: device deleted through the scalar deleting destructor");
  const std::string log = readFile(logPath(d));
  check(log.find("call counts (") != std::string::npos && log.find("further calls are only counted") != std::string::npos,
        "the log next to the DLL has the call counts (%s)", logPath(d).c_str());
}

// ---------------------------------------------------------------------------------------------

LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
  if (message == WM_CLOSE) return 0;
  return DefWindowProcW(hwnd, message, wParam, lParam);
}

}  // namespace

void harness::pump() {
  MSG msg;
  while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
}

namespace {

void setClientSize(HWND hwnd, int width, int height) {
  RECT r = {0, 0, width, height};
  AdjustWindowRectEx(&r, static_cast<DWORD>(GetWindowLongW(hwnd, GWL_STYLE)), FALSE,
                     static_cast<DWORD>(GetWindowLongW(hwnd, GWL_EXSTYLE)));
  SetWindowPos(hwnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  pump();
}

struct Colour {
  float r, g, b;
};

// One frame the way sr.dll drives it: begin, clear, (read back), end, flush, flip, statistics.
// Returns the number of mismatching pixels, or -1 if read-back is unavailable.
int frame(Device* device, const OpenInfo& open, HWND hwnd, Colour c, bool readBack) {
  pump();
  device->beginFrame();
  const ViewPort viewport = {0, 0, open.width, open.height, 0.0, 1.0};
  device->setViewPort(&viewport);
  ClearValues values = {};
  values.r = c.r;
  values.g = c.g;
  values.b = c.b;
  values.a = 1.0f;
  values.depth = 1.0;
  device->setClearValues(&values);
  const BufferFlags flags = {3};
  device->clearBuffers(&flags);
  int bad = 0;
  if (readBack) {
    std::vector<K> row(open.width), column(open.height);
    BufferCommand begin = {0, 0, nullptr, 0, 0, 0};
    BufferCommand readRow = {0, 2, row.data(), 0, open.height / 2, open.width};
    BufferCommand readColumn = {0, 6, column.data(), open.width / 3, 0, open.height};
    BufferCommand end = {0, 1, nullptr, 0, 0, 0};
    device->bufferOp(&begin);
    const Error e1 = device->bufferOp(&readRow);
    const Error e2 = device->bufferOp(&readColumn);
    device->bufferOp(&end);
    if (e1 != kOk || e2 != kOk) {
      bad = -1;
    } else {
      const int er = static_cast<int>(std::lround(c.r * 255)), eg = static_cast<int>(std::lround(c.g * 255)),
                eb = static_cast<int>(std::lround(c.b * 255));
      auto off = [&](K p) {
        const int r = static_cast<int>(p & 0xff), g = static_cast<int>((p >> 8) & 0xff), b = static_cast<int>((p >> 16) & 0xff);
        return std::abs(r - er) > 2 || std::abs(g - eg) > 2 || std::abs(b - eb) > 2;
      };
      for (K p : row) bad += off(p);
      for (K p : column) bad += off(p);
      if (bad) note("first pixel read 0x%08lx, expected r %d g %d b %d", row[0], er, eg, eb);
    }
  }
  device->endFrame();
  device->flushFrame();
  RECT client = {};
  GetClientRect(hwnd, &client);
  const Scissor dst = {0, 0, static_cast<K>(client.right), static_cast<K>(client.bottom)};
  const Scissor src = {0, 0, open.width, open.height};
  device->flipFrame(&dst, &src, 1);
  Statistics stats;
  device->getStatistics(&stats);
  return bad;
}

void colourFrames(Device* device, const OpenInfo& open, HWND hwnd, const char* label) {
  static const Colour kColours[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1.0f, 0.5f, 0.25f}};
  static const char* kNames[] = {"red", "green", "blue", "orange"};
  for (int i = 0; i < 4; ++i) {
    const int bad = frame(device, open, hwnd, kColours[i], true);
    if (bad < 0) {
      note("%s: %s frame presented; read-back not available on this swapchain", label, kNames[i]);
    } else {
      check(bad == 0, "%s: %s frame cleared, read back %s", label, kNames[i], bad ? "WRONG" : "matches");
    }
  }
}

int renderTests(Driver& d, bool fullscreen) {
  printf("render (needs a GPU for this back end and a visible window)\n");
  const HINSTANCE instance = GetModuleHandleW(nullptr);
  WNDCLASSW wc = {};
  wc.lpfnWndProc = windowProc;
  wc.hInstance = instance;
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.lpszClassName = L"srDDHarness";
  RegisterClassW(&wc);
  HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"srDD harness", WS_OVERLAPPEDWINDOW, 40, 40, 100, 100,
                              nullptr, nullptr, instance, nullptr);
  if (!hwnd) {
    note("SKIP: could not create a window (error %lu)", GetLastError());
    return kSkip;
  }
  setClientSize(hwnd, 640, 480);
  ShowWindow(hwnd, SW_SHOWNOACTIVATE);
  UpdateWindow(hwnd);
  pump();

  Device* device = d.initDevice(0);
  if (!device) {
    check(false, "srDDInitDevice(0)");
    DestroyWindow(hwnd);
    return 1;
  }
  DriverInfo di = {};
  di.srApiVersion = kApiVersion;
  device->getDriverInfo(&di);  // the srGERD constructor's call

  const char* message = nullptr;
  const Error created = device->createContext(static_cast<K>(reinterpret_cast<UINT_PTR>(hwnd)));
  if (created != kOk) {
    const int s = status(d, &message);
    if (s >= 1 && s <= 4) {
      note("SKIP: createContext = %d: %s", static_cast<int>(created), message);
      delete device;
      DestroyWindow(hwnd);
      return kSkip;
    }
    check(false, "createContext = %d: %s", static_cast<int>(created), message);
    delete device;
    DestroyWindow(hwnd);
    return 1;
  }
  check(true, "createContext(hwnd)");
  Info info = srDefaultInfo();
  device->getInfo(&info);
  g_softwareRenderer = std::string(info.hardwareName).find("Basic Render") != std::string::npos;
  note("GPU: %s (%s), driver %s, id 0x%08lx, max buffer %lux%lu, texture memory %lu MB", info.hardwareName,
       info.hardwareVendor, info.driverVersion, info.hardwareId, info.maxWidth, info.maxHeight, info.textureMemory >> 20);
  PixelFormatList formats = {};
  device->getTextureFormats(&formats);
  WindowInfoList modes = {};
  device->getWindowList(&modes);
  check(modes.count > 0, "getWindowList after createContext: %lu modes", modes.count);
  K stats[10] = {};
  device->setGlobalPalette(stats, 0);
  device->resetStatistics();

  OpenInfo open = {640, 480, -1};
  OpenResult result = {};
  const Error opened = device->openWindow(&open, &result);
  const int s = status(d, &message);
  if (opened != kOk || s == 4) {
    if (s >= 1 && s <= 4) {
      note("SKIP: openWindow = %d: %s", static_cast<int>(opened), message);
      device->deleteContext();
      delete device;
      DestroyWindow(hwnd);
      return kSkip;
    }
    check(false, "openWindow(640x480, windowed) = %d: %s", static_cast<int>(opened), message);
    delete device;
    DestroyWindow(hwnd);
    return 1;
  }
  check(result.backBuffers >= 1 && result.backBuffers <= 3, "openWindow(640x480, windowed): %s, %lu back buffers",
        message, result.backBuffers);

  // sr.dll's clear-and-flip per back buffer after opening (enable flag 0x40).
  for (K i = 0; i < result.backBuffers; ++i) {
    ClearValues black = {};
    black.a = 1.0f;
    device->setClearValues(&black);
    const BufferFlags all = {7};
    device->clearBuffers(&all);
    device->flushFrame();
    const Scissor rect = {0, 0, 640, 480};
    device->flipFrame(&rect, &rect, 1);
  }
  colourFrames(device, open, hwnd, "windowed 640x480");
  drawTests(device, open, hwnd);
  // Again without MSAA: other render targets, and every back end can read this depth buffer.
  if (setOption("AntiAliasing", "0")) {
    device->closeWindow();
    if (device->openWindow(&open, &result) == kOk) {
      note("without MSAA (depth reads: %s)", query("depthReadback").c_str());
      drawTests(device, open, hwnd);
    }
    setOption("AntiAliasing", "8");
    device->closeWindow();
    check(device->openWindow(&open, &result) == kOk, "reopened with 8x MSAA");
  }
  textureTests(device, open, hwnd);
  featureTests(device, open, hwnd);

  LARGE_INTEGER t0, t1, freq;
  QueryPerformanceFrequency(&freq);
  QueryPerformanceCounter(&t0);
  constexpr int kTimed = 120;
  for (int i = 0; i < kTimed; ++i) {
    const float t = static_cast<float>(i) / kTimed;
    frame(device, open, hwnd, {t, 1.0f - t, 0.5f}, false);
  }
  QueryPerformanceCounter(&t1);
  const double seconds = static_cast<double>(t1.QuadPart - t0.QuadPart) / static_cast<double>(freq.QuadPart);
  check(true, "%d more frames in %.2f s (%.0f fps; FIFO, so about the refresh rate)", kTimed, seconds, kTimed / seconds);

  setClientSize(hwnd, 800, 600);
  frame(device, open, hwnd, {0, 0, 0}, false);  // may only notice the resize here
  colourFrames(device, open, hwnd, "after resizing the window to 800x600");

  windowTests(device, open, hwnd, d.initDevice);

  // A mode change, the way sr.dll does it: closeWindow, then openWindow again.
  device->closeWindow();
  const Error reopened = device->openWindow(&open, &result);
  check(reopened == kOk, "closeWindow + openWindow again = %d", static_cast<int>(reopened));
  if (reopened == kOk) colourFrames(device, open, hwnd, "reopened");

  if (fullscreen) {
    device->closeWindow();
    const LONG styleBefore = GetWindowLongW(hwnd, GWL_STYLE);
    RECT rectBefore = {};
    GetWindowRect(hwnd, &rectBefore);
    DEVMODEW desktop = {};
    desktop.dmSize = sizeof(desktop);
    EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &desktop);
    device->getWindowList(&modes);  // its pointer is only valid until the next context
    J index = -1;
    for (K i = 0; i < modes.count; ++i) {
      if (modes.modes[i].width == desktop.dmPelsWidth && modes.modes[i].height == desktop.dmPelsHeight &&
          modes.modes[i].bitsPerPixel == 32)
        index = static_cast<J>(i);
    }
    OpenInfo full = {desktop.dmPelsWidth, desktop.dmPelsHeight, index};
    const Error fe = device->openWindow(&full, &result);
    check(fe == kOk && index >= 0, "openWindow(%lux%lu, mode %ld) = %d", full.width, full.height, index,
          static_cast<int>(fe));
    if (fe == kOk) {
      pump();
      RECT r = {};
      GetWindowRect(hwnd, &r);
      MONITORINFO mi = {sizeof(mi)};
      GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
      check((GetWindowLongW(hwnd, GWL_STYLE) & WS_POPUP) && EqualRect(&r, &mi.rcMonitor),
            "fullscreen = borderless popup over the monitor (%ld,%ld)-(%ld,%ld)", r.left, r.top, r.right, r.bottom);
      DEVMODEW now = {};
      now.dmSize = sizeof(now);
      EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &now);
      check(now.dmPelsWidth == desktop.dmPelsWidth && now.dmPelsHeight == desktop.dmPelsHeight,
            "the display mode was not changed");
      colourFrames(device, full, hwnd, "fullscreen");
      device->closeWindow();
      pump();
      RECT after = {};
      GetWindowRect(hwnd, &after);
      check(GetWindowLongW(hwnd, GWL_STYLE) == styleBefore && EqualRect(&after, &rectBefore),
            "closeWindow restored the window style and position");
    }
    device->openWindow(&open, &result);
  }

  // HMG_3DE's Open_Display order: deleteContext while the window is open, then closeWindow.
  device->deleteContext();
  device->closeWindow();
  check(true, "deleteContext with the window open, then closeWindow (HMG_3DE's order)");
  const Error again = device->createContext(static_cast<K>(reinterpret_cast<UINT_PTR>(hwnd)));
  const Error againOpen = again == kOk ? device->openWindow(&open, &result) : again;
  check(again == kOk && againOpen == kOk, "a second createContext + openWindow on the same window");
  if (againOpen == kOk) colourFrames(device, open, hwnd, "second context");
  device->closeWindow();
  device->deleteContext();
  delete device;
  check(true, "closeWindow, deleteContext, delete");
  DestroyWindow(hwnd);
  pump();
  return 0;
}

}  // namespace

// Hands the foreground to window, the way bringToFront does it, for the test's own windows.
void activate(HWND window) {
  if (!window || !IsWindow(window)) return;
  HWND before = GetForegroundWindow();
  const DWORD self = GetCurrentThreadId();
  const DWORD other = before ? GetWindowThreadProcessId(before, nullptr) : 0;
  const bool attached = other && other != self && AttachThreadInput(self, other, TRUE);
  BringWindowToTop(window);
  SetForegroundWindow(window);
  if (attached) AttachThreadInput(self, other, FALSE);
  pump();
}

// --foreground (opt-in: it takes the focus for a moment). Another window has the foreground (one of
// ours, made active first); openWindow must make the game's window the active one, as DX7 does. The
// window that had the foreground before the test gets it back.
// --hold-focus MS: a helper process for foregroundTest. Shows a window, takes the foreground and keeps
// it until killed or MS pass, so the foreground belongs to another process, as when the game is started
// from a launcher or a background shell.
int holdFocus(DWORD ms) {
  const HINSTANCE instance = GetModuleHandleW(nullptr);
  WNDCLASSW wc = {};
  wc.lpfnWndProc = windowProc;
  wc.hInstance = instance;
  wc.lpszClassName = L"srDDHarnessHoldFocus";
  RegisterClassW(&wc);
  HWND window = CreateWindowExW(0, wc.lpszClassName, L"srDD harness: another program", WS_OVERLAPPEDWINDOW, 80, 80, 320, 200,
                                nullptr, nullptr, instance, nullptr);
  ShowWindow(window, SW_SHOW);
  activate(window);
  const ULONGLONG end = GetTickCount64() + ms;
  while (GetTickCount64() < end && IsWindow(window)) {
    pump();
    Sleep(10);
  }
  return 0;
}

int foregroundTest(Driver& d) {
  printf("foreground (takes the focus for a moment, then gives it back)\n");
  HWND previous = GetForegroundWindow();
  // Another process takes the foreground first: a second harness in --hold-focus mode.
  char exe[MAX_PATH] = {}, command[MAX_PATH + 32] = {};
  GetModuleFileNameA(nullptr, exe, MAX_PATH);
  snprintf(command, sizeof(command), "\"%s\" --hold-focus 8000", exe);
  STARTUPINFOA si = {sizeof(si)};
  PROCESS_INFORMATION pi = {};
  const bool helper = CreateProcessA(nullptr, command, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi) != 0;
  DWORD foregroundPid = 0;
  for (int i = 0; helper && i < 200; ++i) {  // up to 2 s for its window to come up
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundPid);
    if (foregroundPid == pi.dwProcessId) break;
    Sleep(10);
  }
  const bool otherProcess = helper && foregroundPid == pi.dwProcessId;
  const HINSTANCE instance = GetModuleHandleW(nullptr);
  WNDCLASSW wc = {};
  wc.lpfnWndProc = windowProc;
  wc.hInstance = instance;
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.lpszClassName = L"srDDHarnessForeground";
  RegisterClassW(&wc);
  HWND other = CreateWindowExW(0, wc.lpszClassName, L"srDD harness: another window", WS_OVERLAPPEDWINDOW, 80, 80, 320, 200,
                               nullptr, nullptr, instance, nullptr);
  HWND game = CreateWindowExW(0, wc.lpszClassName, L"srDD harness: game window", WS_OVERLAPPEDWINDOW, 40, 40, 100, 100,
                              nullptr, nullptr, instance, nullptr);
  setClientSize(game, 640, 480);
  ShowWindow(game, SW_SHOWNOACTIVATE);
  if (!otherProcess) {  // no helper: one of our own windows, which only tests the easy case
    ShowWindow(other, SW_SHOW);
    activate(other);
  }
  note("before openWindow the foreground is %s", otherProcess                     ? "another process's window"
                                                 : GetForegroundWindow() == other ? "another window of this process"
                                                                                  : "some other program's window");
  Device* device = d.initDevice(0);
  int result = 0;
  if (device && device->createContext(static_cast<K>(reinterpret_cast<UINT_PTR>(game))) == kOk) {
    setOption("Foreground", "1");
    OpenInfo open = {640, 480, -1};
    OpenResult opened = {};
    const Error e = device->openWindow(&open, &opened);
    pump();
    const bool front = GetForegroundWindow() == game;
    check(e == kOk && front && query("foreground") == "1", "openWindow made the game window the foreground window (%s)",
          front ? "yes" : "no");
    check(!(GetWindowLongW(game, GWL_EXSTYLE) & WS_EX_TOPMOST), "and did not make it topmost (Alt+Tab keeps working)");
    device->closeWindow();
    device->deleteContext();
  } else {
    note("SKIP: no context");
    result = kSkip;
  }
  delete device;
  DestroyWindow(game);
  DestroyWindow(other);
  if (helper) {
    TerminateProcess(pi.hProcess, 0);  // the helper this test started
    WaitForSingleObject(pi.hProcess, 2000);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
  }
  activate(previous);
  note("the foreground went back to the window that had it before: %s", GetForegroundWindow() == previous ? "yes" : "no");
  return result;
}

int main(int argc, char** argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  bool runInterface = false, runRender = false, fullscreen = false, runForeground = false;
  Driver d;
  for (int i = 1; i < argc; ++i) {
    if (strcmp(argv[i], "--interface") == 0) runInterface = true;
    else if (strcmp(argv[i], "--render") == 0) runRender = true;
    else if (strcmp(argv[i], "--fullscreen") == 0) runRender = fullscreen = true;
    else if (strcmp(argv[i], "--foreground") == 0) runForeground = true;
    else if (strcmp(argv[i], "--hold-focus") == 0 && i + 1 < argc) return holdFocus(static_cast<DWORD>(atoi(argv[++i])));
    else if (strcmp(argv[i], "--dll") == 0 && i + 1 < argc) d.path = argv[++i];
    else {
      printf("usage: srdd_harness [--interface] [--render] [--fullscreen] [--foreground] [--dll PATH]\n");
      return 2;
    }
  }
  if (!runInterface && !runRender && !runForeground) runInterface = runRender = true;
  if (d.path.empty()) {
    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    d.path = exe;
    d.path = d.path.substr(0, d.path.find_last_of("\\/") + 1) + "srDD_Vulkan.dll";
  }
  d.expectedName = nameFromPath(d.path);
  g_logPath = logPath(d);
  printf("srDD harness: %s (driver \"%s\")\n", d.path.c_str(), d.expectedName.c_str());
  if (!load(d)) {
    printf("FAILED: the driver could not be loaded\n");
    return 1;
  }
  // The driver activates the game's window at openWindow; the tests must not take the owner's focus.
  setOption("Foreground", "0");
  int renderResult = 0;
  if (runForeground) renderResult = foregroundTest(d);
  if (runInterface) interfaceTests(d);
  // What Supreme.asi asks at start-up: it has to agree with a real createContext, and leave nothing behind.
  int probed = 0;
  const auto probe = reinterpret_cast<int(__cdecl*)(const char**)>(GetProcAddress(d.module, "srDDProbe"));
  if (runInterface) check(probe != nullptr, "srDDProbe is exported");
  if (runRender && probe) {
    const char* message = nullptr;
    const ULONGLONG start = GetTickCount64();
    probed = probe(&message);
    note("srDDProbe: status %d (%s), %lu ms", probed, message ? message : "", static_cast<unsigned long>(GetTickCount64() - start));
  }
  if (runRender) renderResult = renderTests(d, fullscreen);
  if (runRender && probe && renderResult == 0) check(probed == 0, "srDDProbe said the driver works here");
  const bool skipped = renderResult == kSkip;
  printf("%d passed, %d failed%s\n", g_passed, g_failed, skipped ? ", render part SKIPPED" : "");
  if (g_failed || (renderResult != 0 && !skipped)) return 1;
  return skipped && !runInterface ? kSkip : 0;
}
