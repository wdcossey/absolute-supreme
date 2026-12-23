#include "core_device.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "config.hpp"
#include "log.hpp"
#include "png.hpp"
#include "status.hpp"
#include "texture_rules.hpp"

namespace srdd {
namespace {

constexpr int kDetailedCalls = 3;  // calls logged per slot before only counting
constexpr ULONGLONG kStatsIntervalMs = 10'000;  // one "still running" line (fps, slowest frame)
constexpr K kTextureFormats = 1;   // getTextureFormats: RGBA8

// Slots that do something; the rest are counted no-ops.
constexpr bool kImplemented[kSlotCount] = {
    true,  true,  true,  true,  true,  true,  false, true,  true,  true,   // 0-9
    true,  true,  true,  true,  true,  true,  false, true,  true,  true,   // 10-19
    true,  true,  true,  true,  true,  true,  true,  false, false, false,  // 20-29
    true,  true,  true,  true,  true,  false, true,  true,  true,  true,   // 30-39
    true,  true,  true,                                                    // 40-42
};

// Every buffer and texture format is RGBA8: R in the low byte (spec 3.4).
constexpr PixelFormat kRgba8 = {8, 0, 8, 8, 8, 16, 8, 24, 0, 3};

void copyString(char (&dst)[64], const char* src) {
  snprintf(dst, sizeof(dst), "%s", src ? src : "");
}

const char* vendorName(uint32_t id) {
  switch (id) {
    case 0x10de: return "NVIDIA";
    case 0x1002: return "AMD";
    case 0x8086: return "Intel";
    case 0x13b5: return "ARM";
    case 0x5143: return "Qualcomm";
    case 0x1010: return "ImgTec";
    case 0x106b: return "Apple";
    case 0x10005: return "Mesa";
    default: return "Unknown";
  }
}

uint32_t triangles(K primitive, uint32_t vertices) {
  switch (primitive) {
    case 3:
    case 4: return vertices >= 3 ? vertices - 2 : 0;
    case 5: return vertices / 3;
    default: return 0;
  }
}

SRWLOCK g_liveLock = SRWLOCK_INIT;
CoreDevice* g_live = nullptr;

}  // namespace

// ---------------------------------------------------------------------------------------------
// Diagnostics

void Diagnostics::warn(const char* key, const char* format, ...) {
  unsigned long& n = warnings_[key];
  if (++n > kWarnLines) return;
  char text[512];
  va_list list;
  va_start(list, format);
  vsnprintf(text, sizeof(text), format, list);
  va_end(list);
  VLOG("WARNING: %s%s", text, n == kWarnLines ? "  [further ones are only counted]" : "");
}

void Diagnostics::logSummary() const {
  for (const auto& [key, count] : warnings_) {
    if (count > kWarnLines) VLOG("  warning \"%s\": %lu times (the first %lu logged)", key.c_str(), count, kWarnLines);
  }
}

// ---------------------------------------------------------------------------------------------
// Call accounting

bool CoreDevice::trace(int slot, const char* format, ...) {
  const unsigned long n = ++calls_[slot];
  if (n > kDetailedCalls) return false;
  char args[512] = "";
  if (format) {
    va_list list;
    va_start(list, format);
    vsnprintf(args, sizeof(args), format, list);
    va_end(list);
  }
  VLOG("%s%s(%s)%s", kImplemented[slot] ? "" : "no-op ", kSlotNames[slot], args,
       n == kDetailedCalls ? "  [further calls are only counted]" : "");
  return true;
}

void CoreDevice::logSummary(const char* when) {
  VLOG("call counts (%s; %lu frames presented, %lu not shown, %lu draws, %lu triangles, %lu textures uploaded "
       "(%llu KB), %lu sub-image updates, %zu pipelines):",
       when, framesPresented_, framesSkipped_, draws_, triangles_, uploads_, uploadedBytes_ / 1024, subUploads_,
       backend_ ? backend_->pipelineCount() : 0);
  for (int slot = 0; slot < kSlotCount; ++slot) {
    if (calls_[slot]) VLOG("  %2d %-22s %10lu%s", slot, kSlotNames[slot], calls_[slot], kImplemented[slot] ? "" : "  (no-op)");
  }
  if (!sourceFormats_.empty()) {
    VLOG("  textures uploaded by source format (sr.dll converted them to RGBA8):");
    for (const auto& [format, count] : sourceFormats_) VLOG("    %-48s %10lu", format.c_str(), count);
  }
  if (fpu::restoredCount()) {
    VLOG("  x87 control word put back after driver calls: %lu time(s) (last found: %s)", fpu::restoredCount(),
         fpu::describe(fpu::lastChanged()));
  } else {
    VLOG("  x87 control word: never changed by a driver call");
  }
  diagnostics_.logSummary();
}

// ---------------------------------------------------------------------------------------------
// Construction

CoreDevice::CoreDevice() : backend_(createBackend(diagnostics_)) {
  loadConfig();  // once per process: [Renderer] in Supreme.ini, SRDD_* environment variables
  clear_.a = 1.0f;
  clear_.depth = 1.0;
  AcquireSRWLockExclusive(&g_liveLock);
  nextLive_ = g_live;
  g_live = this;
  ReleaseSRWLockExclusive(&g_liveLock);
  VLOG("device created; settings: %s", describeConfig(config()).c_str());
}

CoreDevice::~CoreDevice() {
  ++calls_[0];
  if (backend_->hasContext()) deleteContext();
  if (!summaryWritten_) logSummary("device deleted");
  summaryWritten_ = true;
  AcquireSRWLockExclusive(&g_liveLock);
  for (CoreDevice** p = &g_live; *p; p = &(*p)->nextLive_) {
    if (*p == this) {
      *p = nextLive_;
      break;
    }
  }
  ReleaseSRWLockExclusive(&g_liveLock);
  destroyTextures();
  backend_.reset();
  VLOG("device destroyed");
}

void CoreDevice::updateOverlay() {
  const RendererConfig& c = config();
  uint32_t width = 0, height = 0;
  if (c.overlay != OverlayMode::Off && backend_->windowExtent(width, height)) {
    OverlayStats s;
    s.renderer = kBackendInfo.name;
    s.draws = draws_ - drawsAtFlip_;
    s.triangles = triangles_ - trianglesAtFlip_;
    s.uploads = uploads_ + subUploads_ - uploadsAtFlip_;
    s.pipelines = backend_->pipelineCount();
    s.newPipelines = s.pipelines >= pipelinesAtFlip_ ? s.pipelines - pipelinesAtFlip_ : 0;
    s.samples = samples_;
    s.anisotropy = std::max<uint32_t>(1, std::min(c.anisotropy, static_cast<uint32_t>(backend_->caps().maxAnisotropy)));
    const std::string present = backend_->query("present");
    s.present = present.c_str();
    s.wireframe = c.wireframe;
    s.debugView = c.debugView;
    s.bufferWidth = open_.width;
    s.bufferHeight = open_.height;
    overlay_.build(c.overlay, s, width, height, overlayVertices_);
    backend_->setOverlay(overlayVertices_.data(), static_cast<uint32_t>(overlayVertices_.size()));
    overlayShown_ = true;
  } else if (overlayShown_) {
    backend_->setOverlay(nullptr, 0);
    overlayShown_ = false;
  }
  drawsAtFlip_ = draws_;
  trianglesAtFlip_ = triangles_;
  uploadsAtFlip_ = uploads_ + subUploads_;
  pipelinesAtFlip_ = backend_->pipelineCount();
}

// Hotkeys, polled once a frame with GetAsyncKeyState and acted on when pressed (not held), only while
// the game's window is the foreground window. The game's own keys (arrows, Shift, Ctrl, Alt, Esc, Enter,
// F1/F2, E in debug mode) are not used, nor F10 (Windows' menu key).
//   F8  VSync: on -> mailbox -> off -> on
//   F9  Overlay: off -> fps -> graph -> stats -> off
//   F11 Wireframe: off -> edges -> wireframe -> off
//   Shift+F11 DebugView: off -> mips -> overdraw -> off
//   F12 screenshot
void CoreDevice::pollHotkeys() {
  static constexpr int kKeys[4] = {VK_F8, VK_F9, VK_F11, VK_F12};
  static constexpr const char* kNames[4] = {"F8", "F9", "F11", "F12"};
  const bool focused = config().hotkeys && hwnd_ && GetForegroundWindow() == GetAncestor(hwnd_, GA_ROOT);
  for (int i = 0; i < 4; ++i) {
    const bool down = focused && (GetAsyncKeyState(kKeys[i]) & 0x8000) != 0;
    if (down && !keyDown_[i]) {
      const bool shifted = kKeys[i] == VK_F11 && (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
      hotkey(shifted ? "Shift+F11" : kNames[i]);
    }
    keyDown_[i] = down;
  }
}

bool CoreDevice::hotkey(const std::string& name) {
  RendererConfig& c = config();
  if (name == "F8") {
    c.vsync = c.vsync == VSync::On ? VSync::Mailbox : c.vsync == VSync::Mailbox ? VSync::Off : VSync::On;
    VLOG("hotkey F8: VSync %s (takes effect at this flip)", vsyncName(c.vsync));
  } else if (name == "F9") {
    c.overlay = c.overlay == OverlayMode::Off     ? OverlayMode::Fps
                : c.overlay == OverlayMode::Fps   ? OverlayMode::Graph
                : c.overlay == OverlayMode::Graph ? OverlayMode::Stats
                                                  : OverlayMode::Off;
    VLOG("hotkey F9: Overlay %s", overlayName(c.overlay));
  } else if (name == "F11") {
    c.wireframe = c.wireframe == WireMode::Off   ? WireMode::Edges
                  : c.wireframe == WireMode::Edges ? WireMode::Wireframe
                                                   : WireMode::Off;
    VLOG("hotkey F11: Wireframe %s%s", wireName(c.wireframe),
         backend_->caps().fillModeNonSolid ? "" : " (this GPU has no line fill mode: no effect)");
  } else if (name == "Shift+F11") {
    c.debugView = c.debugView == DebugView::Off    ? DebugView::Mips
                  : c.debugView == DebugView::Mips ? DebugView::Overdraw
                                                   : DebugView::Off;
    VLOG("hotkey Shift+F11: DebugView %s", debugViewName(c.debugView));
  } else if (name == "F12") {
    screenshotPending_ = true;  // the frame being drawn, at its flip
  } else {
    return false;
  }
  return true;
}

// The finished game frame (the resolved frame buffer, without the overlay) as a PNG next to the exe.
void CoreDevice::takeScreenshot() {
  screenshotPending_ = false;
  if (!readBack() || !readback_.colour) {
    VLOG("hotkey F12: screenshot failed (no read-back)");
    return;
  }
  std::vector<uint32_t> rgba(static_cast<size_t>(open_.width) * open_.height);
  memcpy(rgba.data(), readback_.colour, rgba.size() * 4);
  const std::wstring path = saveScreenshot(rgba.data(), open_.width, open_.height);
  if (path.empty()) {
    VLOG("hotkey F12: screenshot failed (could not write screenshots\\*.png next to the exe)");
  } else {
    VLOG("hotkey F12: screenshot %lux%lu saved to %ls", open_.width, open_.height, path.c_str());
  }
  lastScreenshot_ = path;
}

bool CoreDevice::captureFrame(std::vector<uint32_t>& rgba, uint32_t& width, uint32_t& height) {
  if (backend_->takeCapture(rgba, width, height)) return true;
  backend_->armCapture();
  return false;
}

PresentMode CoreDevice::presentMode() const {
  switch (config().vsync) {
    case VSync::Off: return PresentMode::Immediate;
    case VSync::Mailbox: return PresentMode::Mailbox;
    case VSync::Game: return swapInterval_ == 0 ? PresentMode::Immediate : PresentMode::Fifo;
    default: return PresentMode::Fifo;
  }
}

CoreDevice* CoreDevice::newest() {
  return g_live;
}

std::string CoreDevice::query(const std::string& key) const {
  if (key == "samples") return std::to_string(windowOpen_ ? samples_ : 0);
  if (key == "VSync") return vsyncName(config().vsync);
  if (key == "lastScreenshot") {
    char narrow[MAX_PATH * 2] = {};
    WideCharToMultiByte(CP_UTF8, 0, lastScreenshot_.c_str(), -1, narrow, sizeof(narrow), nullptr, nullptr);
    return narrow;
  }
  if (key == "Overlay") return overlayName(config().overlay);
  if (key == "Wireframe") return wireName(config().wireframe);
  if (key == "DebugView") return debugViewName(config().debugView);
  if (key == "foreground") return hwnd_ && GetForegroundWindow() == GetAncestor(hwnd_, GA_ROOT) ? "1" : "0";
  return backend_->query(key);
}

void CoreDevice::logLiveSummaries() {
  if (!TryAcquireSRWLockExclusive(&g_liveLock)) return;  // called at process exit: never wait
  for (CoreDevice* d = g_live; d; d = d->nextLive_) {
    if (!d->summaryWritten_) d->logSummary("process exit");
    d->summaryWritten_ = true;
  }
  ReleaseSRWLockExclusive(&g_liveLock);
}

// ---------------------------------------------------------------------------------------------
// Queries

void CoreDevice::getDriverInfo(DriverInfo* info) {
  trace(32, "sr api 0x%lx, debug %lu", info ? info->srApiVersion : 0, info ? info->debug : 0);
  if (!info) return;
  info->driverApiVersion = kApiVersion;
  info->driverId = kBackendInfo.driverId;
  copyString(info->name, kBackendInfo.name);
  copyString(info->version, kBackendInfo.version);
}

void CoreDevice::getInfo(Info* info) {
  trace(1, nullptr);
  if (!info) return;
  const bool known = backend_->hasContext();
  const BackendCaps& caps = backend_->caps();
  const K maxDim = known ? std::min<K>(caps.maxImageDimension, 16384) : 16384;
  info->maxWidth = maxDim;
  info->maxHeight = maxDim;
  info->subPixelBits = known ? caps.subPixelBits : 8;
  info->depthBits = known ? caps.depthBits : 32;
  info->flags = 0x60;  // as GL: sr may drop its texture copy after bindTexture; always build mip chains
  K textureMemory = 0x10000000;  // 256 MB cap: plenty for a 1999 game, and a safe u32 for sr.dll
  if (known && caps.localMemory && caps.localMemory < textureMemory) textureMemory = static_cast<K>(caps.localMemory);
  info->textureMemory = textureMemory;
  info->textureStages = 2;
  info->minTextureSize = 1;
  info->maxTextureSize = known ? std::min<K>(caps.maxTextureSize, kMaxTextureSize) : kMaxTextureSize;
  info->maxAspectRatio = info->maxTextureSize;  // any rectangle; 1 would make sr.dll pad to squares
  info->hardwareId = known ? (caps.vendorId << 16) | (caps.deviceId & 0xffff) : 0;
  copyString(info->deviceName, kBackendInfo.name);
  copyString(info->deviceVendor, "wdcossey");
  copyString(info->devicePlatform, "Win32");
  char driverName[64];
  snprintf(driverName, sizeof(driverName), "srDD_%s", kBackendInfo.name);
  copyString(info->driverName, driverName);
  if (known) {
    copyString(info->driverVendor, vendorName(caps.vendorId));
    copyString(info->driverVersion, caps.driverVersion);
    copyString(info->hardwareChipset, caps.deviceName);
    copyString(info->hardwareName, caps.deviceName);
    copyString(info->hardwareVendor, vendorName(caps.vendorId));
  } else {
    copyString(info->driverVendor, "Unknown");
    copyString(info->driverVersion, "Unknown");
    copyString(info->hardwareChipset, "Unknown");
    copyString(info->hardwareName, "Unknown");
    copyString(info->hardwareVendor, "Unknown");
  }
}

void CoreDevice::buildModeList() {
  const K maxDim = backend_->hasContext() ? std::min<K>(backend_->caps().maxImageDimension, 16384) : 16384;
  // Common modes, every mode the desktop driver lists, and the current desktop mode. The driver never
  // changes the display mode (fullscreen is a borderless window), so any size works; listing many
  // means rd_config.txt's resolution is found (HMG_3DE matches width, height and depth exactly).
  static constexpr K kCommon[][2] = {
      {640, 480},   {800, 600},   {1024, 768},  {1152, 864},  {1280, 720},  {1280, 800},  {1280, 960},
      {1280, 1024}, {1360, 768},  {1366, 768},  {1440, 900},  {1600, 900},  {1600, 1200}, {1680, 1050},
      {1920, 1080}, {1920, 1200}, {2560, 1080}, {2560, 1440}, {2560, 1600}, {3440, 1440}, {3840, 1600},
      {3840, 2160}, {5120, 1440}, {5120, 2160}, {5120, 2880},
  };
  std::vector<std::pair<K, K>> sizes;
  for (const auto& s : kCommon) sizes.emplace_back(s[0], s[1]);
  DEVMODEW mode = {};
  mode.dmSize = sizeof(mode);
  for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &mode); ++i) sizes.emplace_back(mode.dmPelsWidth, mode.dmPelsHeight);
  if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode)) sizes.emplace_back(mode.dmPelsWidth, mode.dmPelsHeight);

  modes_.clear();
  for (const auto& [w, h] : sizes) {
    if (w < 320 || h < 200 || w > maxDim || h > maxDim) continue;
    modes_.push_back({w, h, 16});  // rd_config.txt's depth must match too; offer both
    modes_.push_back({w, h, 32});
  }
  std::sort(modes_.begin(), modes_.end(), [](const WindowInfo& a, const WindowInfo& b) {
    if (a.width != b.width) return a.width < b.width;
    if (a.height != b.height) return a.height < b.height;
    return a.bitsPerPixel < b.bitsPerPixel;
  });
  modes_.erase(std::unique(modes_.begin(), modes_.end(),
                           [](const WindowInfo& a, const WindowInfo& b) {
                             return a.width == b.width && a.height == b.height && a.bitsPerPixel == b.bitsPerPixel;
                           }),
               modes_.end());
}

void CoreDevice::getWindowList(WindowInfoList* list) {
  trace(2, nullptr);
  if (!list) return;
  if (modes_.empty()) buildModeList();
  list->modes = modes_.data();  // sr.dll copies the entries during the call
  list->count = static_cast<K>(modes_.size());
}

void CoreDevice::getTextureFormats(PixelFormatList* list) {
  trace(3, nullptr);
  if (!list) return;
  // RGBA8 only. sr.dll converts every image to the best match in this list (evaluateTexturePixelFormat
  // picks it, createNewTexture converts into it through srPixelConvert, which reads direct, luminance and
  // colour-index sources), so 16-bit, 24-bit, L8 and palettised images (the sky) all arrive as RGBA8 and
  // the palette slots are never needed. Texture.format still describes the source image (see upload).
  static PixelFormat formats[] = {kRgba8};
  list->formats = formats;
  list->count = 1;
}

void CoreDevice::getBufferPixelFormat(PixelFormat* format) {
  trace(34, nullptr);
  if (format) *format = kRgba8;
}

void CoreDevice::getStatistics(Statistics* stats) {
  trace(4, nullptr);
  if (stats) *stats = stats_;
}

void CoreDevice::resetStatistics() {
  trace(5, nullptr);
  stats_ = {};
}

void CoreDevice::extCommand(K command, void* data, K size) {
  // 0xF01 (20 bytes) is HMG_3DE's Engine::Send_Message_To_SR: Supreme.exe's window procedure forwards
  // WM_ACTIVATEAPP as {hwnd, message, wParam, lParam, handled}. A driver that sets "handled" makes
  // HMG_3DE minimise the window on deactivation and restore it as topmost on activation; DX7 and GL
  // leave it at 0, and so does this driver (the window is borderless, not exclusive).
  // 0xF00 (16 bytes) is Engine::Set_Fog_Range ({1, ?, ?, 1.0}); both stock drivers ignore it too.
  if (command == 0xf01 && data && size >= 16) {
    const auto* m = static_cast<const K*>(data);
    trace(6, "0x%lx: window message 0x%lx (%s), wParam %lu, lParam 0x%lx", command, m[1],
          m[1] == WM_ACTIVATEAPP ? "WM_ACTIVATEAPP" : "?", m[2], m[3]);
  } else {
    trace(6, "0x%lx, %p, %lu", command, data, size);
  }
}

int CoreDevice::isBusy() {
  trace(7, nullptr);
  return 1;  // as GL and DX7; sr.dll 1.42 never calls it (spec 2.2)
}

// ---------------------------------------------------------------------------------------------
// Context

Error CoreDevice::createContext(K hwnd) {
  trace(30, "hwnd 0x%08lx", hwnd);
  if (backend_->hasContext()) deleteContext();
  HWND window = reinterpret_cast<HWND>(static_cast<UINT_PTR>(hwnd));
  if (!IsWindow(window)) {
    setStatus(kStatusFailed, "createContext: 0x%08lx is not a window", hwnd);
    VLOG("ERROR: createContext: 0x%08lx is not a window", hwnd);
    return kInvalidWindowHandle;
  }
  {
    fpu::Guard fpuGuard;
    if (!backend_->createContext(window)) return kContextCreationFailed;
  }
  hwnd_ = window;
  // As Direct3D 7 when its device is created: the game's x87 maths at 24-bit precision (#56).
  const std::string was = fpu::describe(fpu::controlWord());
  if (config().fpu24) {
    fpu::setPrecision24();
    VLOG("x87 FPU on the game thread: %s -> %s (FpuPrecision = 24, as Direct3D 7)", was.c_str(),
         fpu::describe(fpu::controlWord()));
  } else {
    VLOG("x87 FPU on the game thread: %s (FpuPrecision = keep)", was.c_str());
  }
  buildModeList();
  setStatus(kStatusOk, "context on %s", backend_->caps().deviceName);
  VLOG("createContext: ready (%zu display modes listed)", modes_.size());
  return kOk;
}

void CoreDevice::destroyTextures() {
  for (CoreTexture* t : textures_) delete t;  // the back end freed the GPU side with its context
  textures_.clear();
  mipTextures_.clear();
  bound_[0] = bound_[1] = nullptr;
}

void CoreDevice::deleteContext() {
  trace(31, nullptr);
  if (windowOpen_) closeWindow();  // sr.dll closes first, but HMG_3DE's Open_Display deletes first
  {
    fpu::Guard fpuGuard;
    backend_->destroyContext();
  }
  destroyTextures();
  hwnd_ = nullptr;
}

// ---------------------------------------------------------------------------------------------
// Window

void CoreDevice::enterBorderless() {
  saved_.style = GetWindowLongW(hwnd_, GWL_STYLE);
  saved_.exStyle = GetWindowLongW(hwnd_, GWL_EXSTYLE);
  saved_.placement = {sizeof(WINDOWPLACEMENT)};
  GetWindowPlacement(hwnd_, &saved_.placement);
  MONITORINFO monitor = {sizeof(MONITORINFO)};
  GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTOPRIMARY), &monitor);
  const RECT& r = monitor.rcMonitor;
  SetWindowLongW(hwnd_, GWL_STYLE,
                 (saved_.style & ~static_cast<LONG>(WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) |
                     static_cast<LONG>(WS_POPUP | WS_VISIBLE));
  SetWindowLongW(hwnd_, GWL_EXSTYLE,
                 saved_.exStyle & ~static_cast<LONG>(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE));
  SetWindowPos(hwnd_, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top,
               SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOOWNERZORDER);
  VLOG("fullscreen: borderless window over the monitor (%ld,%ld %ldx%ld); the display mode is not changed", r.left,
       r.top, r.right - r.left, r.bottom - r.top);
}

void CoreDevice::leaveBorderless() {
  if (!IsWindow(hwnd_)) return;  // closed from outside
  SetWindowLongW(hwnd_, GWL_STYLE, saved_.style);
  SetWindowLongW(hwnd_, GWL_EXSTYLE, saved_.exStyle);
  SetWindowPlacement(hwnd_, &saved_.placement);
  SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER);
}

// Makes the game's window the active foreground window, as DX7's exclusive mode does when the game
// starts. The game reads input through DirectInput, which needs the foreground, and the hotkeys check it.
// Windows only lets the process with the last input take the foreground, so a game started from
// another program (a launcher, a background shell) would otherwise stay behind it: attaching to the
// foreground thread's input for the call lifts that. A minimise/restore is the last resort. HWND_TOP,
// never HWND_TOPMOST, so Alt+Tab keeps working.
bool CoreDevice::bringToFront() {
  HWND root = GetAncestor(hwnd_, GA_ROOT);
  if (!root || !IsWindow(root)) return false;
  const bool wasFront = GetForegroundWindow() == root;
  ShowWindow(root, IsIconic(root) ? SW_RESTORE : SW_SHOW);
  SetWindowPos(root, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
  HWND before = GetForegroundWindow();
  const char* how = wasFront ? "it already was" : "ShowWindow / SetWindowPos";
  if (before != root) {
    const DWORD self = GetCurrentThreadId();
    const DWORD owner = GetWindowThreadProcessId(root, nullptr);
    const DWORD foreground = before ? GetWindowThreadProcessId(before, nullptr) : 0;
    const bool attached = foreground && foreground != self && AttachThreadInput(self, foreground, TRUE);
    BringWindowToTop(root);
    SetForegroundWindow(root);
    if (owner == self) {
      SetActiveWindow(root);
      SetFocus(root);
    }
    if (attached) AttachThreadInput(self, foreground, FALSE);
    how = attached ? "attached to the foreground thread's input" : "SetForegroundWindow";
    if (GetForegroundWindow() != root) {
      ShowWindow(root, SW_MINIMIZE);
      ShowWindow(root, SW_RESTORE);
      SetForegroundWindow(root);
      how = "minimise / restore";
    }
  }
  const bool front = GetForegroundWindow() == root;
  char title[96] = {};
  if (!front && GetForegroundWindow()) GetWindowTextA(GetForegroundWindow(), title, sizeof(title));
  if (front) {
    VLOG("foreground: the game window is the active window (%s)", how);
  } else {
    VLOG("WARNING: foreground: could not activate the game window; \"%s\" keeps the foreground (click the game window)",
         title);
  }
  return front;
}

Error CoreDevice::openWindow(const OpenInfo* info, OpenResult* result) {
  trace(8, "%lux%lu, mode %ld", info ? info->width : 0, info ? info->height : 0, info ? info->modeIndex : 0);
  if (!info) return kInvalidValue;
  if (!backend_->hasContext()) {
    VLOG("ERROR: openWindow without a context");
    return kNoContext;
  }
  if (windowOpen_) closeWindow();
  const K maxDim = std::min<K>(backend_->caps().maxImageDimension, 16384);
  if (info->width == 0 || info->height == 0 || info->width > maxDim || info->height > maxDim || info->modeIndex < -1 ||
      (info->modeIndex >= 0 && static_cast<size_t>(info->modeIndex) >= modes_.size())) {
    VLOG("ERROR: openWindow: invalid size or mode index");
    return kInvalidValue;
  }
  open_ = *info;
  fullscreen_ = info->modeIndex >= 0;
  if (fullscreen_) enterBorderless();
  if (config().foreground) bringToFront();
  WindowParams params;
  params.hwnd = hwnd_;
  params.width = open_.width;
  params.height = open_.height;
  params.fullscreen = fullscreen_;
  // MSAA: the largest count the device has that is not above the setting.
  const uint32_t wanted = config().antiAliasing;
  params.samples = 1;
  for (uint32_t s = 16; s >= 2; s /= 2) {
    if (s <= wanted && (backend_->caps().sampleCounts & s)) {
      params.samples = s;
      break;
    }
  }
  VLOG("anti-aliasing: %ux requested (AntiAliasing), %s", wanted,
       params.samples > 1 ? (std::to_string(params.samples) + "x MSAA").c_str() : "off");
  samples_ = params.samples;
  params.present = presentMode();
  bool opened;
  {
    fpu::Guard fpuGuard;
    opened = backend_->openWindow(params);
  }
  if (!opened) {
    if (fullscreen_) leaveBorderless();
    return kWindowOpenFailed;
  }
  windowOpen_ = true;
  invalidateRead();
  // sr.dll's state after openWindow (spec 5): default shader word, whole-buffer viewport and scissor.
  shader_ = kDefaultShader;
  viewport_ = {0, 0, open_.width, open_.height, 0.0, 1.0};
  scissor_ = {0, 0, open_.width, open_.height};
  if (result) result->backBuffers = 2;
  return kOk;
}

void CoreDevice::closeWindow() {
  trace(9, nullptr);
  if (!windowOpen_) return;
  {
    fpu::Guard fpuGuard;
    backend_->closeWindow();
  }
  invalidateRead();
  if (fullscreen_) leaveBorderless();
  windowOpen_ = false;
  fullscreen_ = false;
  logSummary("closeWindow");
}

// ---------------------------------------------------------------------------------------------
// Frames

void CoreDevice::beginFrame() {
  trace(10, nullptr);
  if (!windowOpen_) return;
  fpu::Guard fpuGuard;
  backend_->beginFrame();
}

void CoreDevice::endFrame() {
  trace(11, nullptr);
}

void CoreDevice::flushFrame() {
  trace(12, nullptr);
}

void CoreDevice::flipFrame(const Scissor* dst, const Scissor* src, K count) {
  if (trace(13, "%lu rectangle(s)", count) && dst && src && count) {
    VLOG("  window (%lu,%lu)-(%lu,%lu) <- buffer (%lu,%lu)-(%lu,%lu)", dst->x0, dst->y0, dst->x1, dst->y1, src->x0,
         src->y0, src->x1, src->y1);
  }
  if (!windowOpen_) return;
  VSLOW("flipFrame", 100.0);
  TimeIn timing(driverMs_[kTimeFlip]);
  VSTEP("flipFrame: present");
  const double flipAt = log::nowMs();
  if (lastFlipMs_ > 0 && flipAt - lastFlipMs_ > slowestFrameMs_) slowestFrameMs_ = flipAt - lastFlipMs_;
  lastFlipMs_ = flipAt;
  pollHotkeys();
  if (screenshotPending_) takeScreenshot();
  backend_->setPresentMode(presentMode());
  backend_->setGammaExponent(1.0f / config().gamma);
  overlay_.frame();
  updateOverlay();
  if (backend_->present(dst, src, count)) {
    ++framesPresented_;
  } else {
    ++framesSkipped_;
  }
  overdrawCleared_ = false;
  invalidateRead();

  const ULONGLONG now = GetTickCount64();
  if (!lastStatsLog_) lastStatsLog_ = now;
  if (now - lastStatsLog_ >= kStatsIntervalMs) {
    const unsigned long frames = framesPresented_ - framesAtStats_;
    VLOG("still running: %.1f fps over the last %.0f s (slowest frame %.0f ms); %lu frames presented, %lu not shown, "
         "%lu draws, %lu triangles, %zu pipelines, %zu textures",
         frames * 1000.0 / static_cast<double>(now - lastStatsLog_), (now - lastStatsLog_) / 1000.0, slowestFrameMs_,
         framesPresented_, framesSkipped_, draws_, triangles_, backend_->pipelineCount(), backend_->textureCount());
    const double perFrame = frames ? 1.0 / frames : 0.0;
    const double inDriver = driverMs_[kTimeDraw] + driverMs_[kTimeFlip] + driverMs_[kTimeBuffer] + driverMs_[kTimeTexture] +
                            driverMs_[kTimeClear];
    VLOG("  in the driver: %.1f ms per frame (draws %.1f, flip %.1f, buffer reads %.1f, textures %.1f, clears %.1f); "
         "the rest of the frame time is the game's own",
         inDriver * perFrame, driverMs_[kTimeDraw] * perFrame, driverMs_[kTimeFlip] * perFrame, driverMs_[kTimeBuffer] * perFrame,
         driverMs_[kTimeTexture] * perFrame, driverMs_[kTimeClear] * perFrame);
    for (double& ms : driverMs_) ms = 0;
    lastStatsLog_ = now;
    framesAtStats_ = framesPresented_;
    slowestFrameMs_ = 0;
  }
}

void CoreDevice::setClearValues(const ClearValues* values) {
  if (!values) {
    trace(19, "null");
    return;
  }
  trace(19, "rgba %.3f %.3f %.3f %.3f, depth %.3f, stencil %lu", values->r, values->g, values->b, values->a,
        values->depth, values->stencil);
  clear_ = *values;
}

void CoreDevice::clearBuffers(const BufferFlags* flags) {
  TimeIn timing(driverMs_[kTimeClear]);
  const K bits = flags ? flags->bits : 0;
  trace(14, "0x%lx", bits);
  // Colour (bit 0) and depth (bit 1); there is no stencil buffer (bit 2), as in DX7's clear.
  // The clear covers the scissor rectangle (DX7 clears with the scissor as its one rectangle).
  if (!windowOpen_ || !(bits & 3)) return;
  const K x0 = std::min<K>(scissor_.x0, open_.width), y0 = std::min<K>(scissor_.y0, open_.height);
  const K x1 = std::min<K>(scissor_.x1, open_.width), y1 = std::min<K>(scissor_.y1, open_.height);
  if (x1 <= x0 || y1 <= y0) return;
  const Rect rect = {x0, y0, x1 - x0, y1 - y0};
  float rgba[4] = {std::clamp(clear_.r, 0.0f, 1.0f), std::clamp(clear_.g, 0.0f, 1.0f), std::clamp(clear_.b, 0.0f, 1.0f),
                         std::clamp(clear_.a, 0.0f, 1.0f)};
  if (config().debugView == DebugView::Overdraw) rgba[0] = rgba[1] = rgba[2] = 0;  // counts start at black
  const float depth = static_cast<float>(std::clamp(clear_.depth, 0.0, 1.0));
  backend_->clear(rect, (bits & 1) ? rgba : nullptr, (bits & 2) ? &depth : nullptr);
  invalidateRead();
}

// ---------------------------------------------------------------------------------------------
// Frame buffer access (bufferOp). Reads use the back end's copy of the frame buffer (game buffer
// pixels), made once and served until the next draw, clear or flip. Writes are not done yet (no-ops).

bool CoreDevice::readBack() {
  if (readValid_) return true;
  if (!windowOpen_) return false;
  readback_ = {};
  if (!backend_->readBack(readback_)) return false;
  readValid_ = true;
  return true;
}

Error CoreDevice::bufferOp(const BufferCommand* command) {
  TimeIn timing(driverMs_[kTimeBuffer]);
  if (!command) {
    trace(15, "null");
    return kInvalidValue;
  }
  // sr.dll's _lockBuffer / _unlockBuffer fill only buffer and op for 0 and 1; the rest is stack garbage.
  if (command->op <= 1) {
    trace(15, "buffer %lu, op %lu (%s)", command->buffer, command->op, command->op ? "end" : "begin");
  } else {
    trace(15, "buffer %lu, op %lu, (%lu,%lu), %lu", command->buffer, command->op, command->x, command->y, command->count);
  }
  switch (command->op) {
    case 0:  // begin direct access
    case 1:  // end
      return kOk;
    case 2:  // read a horizontal span
    case 6:  // read a vertical span
      break;
    case 3: case 4: case 5: case 7: case 8: case 9:  // writes, fills, blended writes: not done yet
      return kOk;
    default:
      return kInvalidValue;
  }
  if (!command->data || !windowOpen_ || (command->buffer != 0 && command->buffer != 1)) return kInvalidValue;
  const bool vertical = command->op == 6;
  const uint64_t endX = static_cast<uint64_t>(command->x) + (vertical ? 1 : command->count);
  const uint64_t endY = static_cast<uint64_t>(command->y) + (vertical ? command->count : 1);
  if (endX > open_.width || endY > open_.height) return kInvalidValue;
  // A few pixels: let the back end copy just those. Not for ever, though: many small reads of one
  // image are cheaper from a copy of all of it.
  if (command->buffer == 0 && !readValid_ && command->count >= 1 && command->count <= 64 && smallReads_ < kMaxSmallReads) {
    const Rect area = {static_cast<uint32_t>(command->x), static_cast<uint32_t>(command->y),
                       vertical ? 1 : static_cast<uint32_t>(command->count), vertical ? static_cast<uint32_t>(command->count) : 1};
    ++smallReads_;
    if (backend_->readPixels(area, static_cast<uint32_t*>(command->data))) return kOk;
  }
  if (!readBack()) return kBufferLockFailed;
  for (K i = 0; i < command->count; ++i) {
    const size_t x = command->x + (vertical ? 0 : i), y = command->y + (vertical ? i : 0);
    const size_t at = y * open_.width + x;
    if (command->buffer == 0) {
      unsigned long p;
      memcpy(&p, readback_.colour + at * 4, 4);  // RGBA8 = getBufferPixelFormat
      static_cast<unsigned long*>(command->data)[i] = p;
    } else {
      float z;
      if (readback_.depthFormat == Readback::kFloat32) {
        memcpy(&z, readback_.depth + at * 4, 4);
      } else if (readback_.depthFormat == Readback::kUnorm16) {
        uint16_t v;
        memcpy(&v, readback_.depth + at * 2, 2);
        z = v / 65535.0f;
      } else {
        uint32_t v;
        memcpy(&v, readback_.depth + at * 4, 4);
        z = static_cast<float>(v & 0xffffff) / 16777215.0f;
      }
      static_cast<float*>(command->data)[i] = z;
    }
  }
  return kOk;
}

// ---------------------------------------------------------------------------------------------
// State slots

void CoreDevice::setScissor(const Scissor* s) {
  if (!s) {
    trace(17, "null");
    return;
  }
  trace(17, "(%lu,%lu)-(%lu,%lu)", s->x0, s->y0, s->x1, s->y1);
  scissor_ = *s;
}

void CoreDevice::setViewPort(const ViewPort* v) {
  if (!v) {
    trace(18, "null");
    return;
  }
  trace(18, "%lu,%lu %lux%lu, depth %.3f-%.3f", v->x, v->y, v->width, v->height, v->nearZ, v->farZ);
  viewport_ = *v;
}

void CoreDevice::setFogColor(const Vector4* c) {
  if (!c) {
    trace(20, "null");
    return;
  }
  trace(20, "%.3f %.3f %.3f %.3f", c->x, c->y, c->z, c->w);
  fogColour_ = *c;
}

void CoreDevice::setShader(const Shader* s) {
  trace(21, "0x%08lx", s ? s->bits : 0);
  if (s) shader_ = s->bits;
}

void CoreDevice::setCullMode(K mode) {
  trace(37, "%lu", mode);
  if (mode <= 2) cullMode_ = mode;
}

void CoreDevice::setPolygonMode(K mode) {
  trace(36, "%lu", mode);
  if (mode <= 2) polygonMode_ = mode;
}

void CoreDevice::setPolygonOffset(J offset) {
  trace(42, "%ld", offset);
  polygonOffset_ = offset;
}

void CoreDevice::setProjectionMatrix(const Matrix4* m, K type) {
  if (!m) {
    trace(38, "null, type %lu", type);
    return;
  }
  trace(38, "type %lu, rows %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f", type,
        m->m[0], m->m[1], m->m[2], m->m[3], m->m[4], m->m[5], m->m[6], m->m[7], m->m[8], m->m[9], m->m[10], m->m[11],
        m->m[12], m->m[13], m->m[14], m->m[15]);
  memcpy(projection_, m->m, sizeof(projection_));
}

void CoreDevice::setVertexArrayInfo(const VertexArrayInfo* v) {
  if (!v) {
    trace(39, "null");
    return;
  }
  trace(39, "mask 0x%lx, %lu vertices, clip 0x%lx; position %lux%s/%lu, diffuse %lux%s/%lu, uv0 %lux%s/%lu", v->mask,
        v->vertexCount, v->clip, v->components[0], v->type[0] ? "f" : "ub", v->stride[0], v->components[1],
        v->type[1] ? "f" : "ub", v->stride[1], v->components[4], v->type[4] ? "f" : "ub", v->stride[4]);
  // The struct is copied; the arrays it points at are read (and copied) only inside the draw calls that
  // follow, while sr.dll guarantees them (spec 4.4). Nothing is kept past a draw.
  arrays_ = *v;
  arraysSet_ = true;
}

// ---------------------------------------------------------------------------------------------
// Draws

bool CoreDevice::drawState(K primitive, DrawState& s) {
  if (!windowOpen_ || !arraysSet_ || primitive > 5) return false;
  if (viewport_.width == 0 || viewport_.height == 0) return false;
  // The scissor and the viewport both clip (DX7 sets the D3D viewport to their intersection).
  const K x0 = std::min<K>(scissor_.x0, open_.width), y0 = std::min<K>(scissor_.y0, open_.height);
  const K x1 = std::min<K>(scissor_.x1, open_.width), y1 = std::min<K>(scissor_.y1, open_.height);
  if (x1 <= x0 || y1 <= y0) return false;
  s.primitive = primitive;
  s.shader = decodeShader(shader_, bound_[1] != nullptr, hasArray(arrays_, kUv1));
  s.cull = static_cast<uint32_t>(cullMode_);
  s.polygon = backend_->caps().fillModeNonSolid ? static_cast<uint32_t>(polygonMode_) : 2;
  // Wireframe (debug view): filled triangles are drawn as their edges.
  if (config().wireframe == WireMode::Wireframe && backend_->caps().fillModeNonSolid && s.polygon == 2) s.polygon = 1;
  s.depthBias = polygonOffset_;
  s.viewport = viewport_;
  s.scissor = {x0, y0, x1 - x0, y1 - y0};
  s.projection = projection_;
  s.fogColour = s.shader.fog == 1 ? fogColour_ : Vector4{};
  for (int i = 0; i < 2; ++i) {
    s.textures[i] = bound_[i] ? bound_[i]->gpu : nullptr;
    s.samplerModes[i] = texParms_[i].modes;
  }
  // Anisotropic filtering: the setting, clamped to the device. The back end applies it only where the
  // game asked for a linear minification filter, so nearest-filtered textures stay as they were.
  const uint32_t deviceMax = static_cast<uint32_t>(backend_->caps().maxAnisotropy);
  s.anisotropy = std::max<uint32_t>(1, std::min(config().anisotropy, deviceMax));
  return true;
}

// Wireframe = edges (debug view): after a filled triangle draw, the same draw again as its edges (polygon
// mode line) in one colour, translucent black, so the scene keeps its look and the triangles show on top.
// The lines are depth-tested LEQUAL with a small bias towards the eye, so they sit on the surfaces that
// are visible and not on hidden ones; they do not write depth. Draws that ignore depth (ALWAYS) keep it.
bool CoreDevice::edgeState(const DrawState& s, DrawState& e) const {
  if (config().wireframe != WireMode::Edges || !backend_->caps().fillModeNonSolid) return false;
  if (s.primitive < 3 || s.polygon != 2 || !s.shader.colourWrite) return false;  // triangles that draw colour
  e = s;
  e.polygon = 1;
  const uint8_t depthFunc = s.shader.depthFunc == 7 ? 7 : 3;
  e.shader = ShaderState{};
  e.shader.depthFunc = depthFunc;
  e.shader.depthWrite = false;
  e.shader.srcBlend = 2;  // src alpha
  e.shader.dstBlend = 5;  // 1 - src alpha
  e.shader.blend = true;
  e.depthBias = s.depthBias + kEdgeDepthBias;
  e.constantColour = true;
  e.lineColour[3] = kEdgeAlpha;  // black
  return true;
}

// DebugView = overdraw: every draw adds the same dim colour where it passes the depth test, so a pixel's
// brightness is the number of times it was drawn: dark brown once, then orange, yellow and white. The game
// clears only depth in a race (the sky covers the rest), so the first draw of a frame clears the colour.
// Cut-out textures count as whole triangles, as the GPU has to look at every pixel of them.
void CoreDevice::overdrawState(DrawState& s) {
  if (config().debugView != DebugView::Overdraw) return;
  if (!overdrawCleared_) {
    overdrawCleared_ = true;
    const float black[4] = {0, 0, 0, 1};
    backend_->clear({0, 0, static_cast<uint32_t>(open_.width), static_cast<uint32_t>(open_.height)}, black, nullptr);
  }
  if (!s.shader.colourWrite) return;
  const uint8_t depthFunc = s.shader.depthFunc;
  const bool depthWrite = s.shader.depthWrite;
  s.shader = ShaderState{};
  s.shader.depthFunc = depthFunc;
  s.shader.depthWrite = depthWrite;
  s.shader.srcBlend = 1;  // one, one
  s.shader.dstBlend = 1;
  s.shader.blend = true;
  s.constantColour = true;
  s.lineColour[0] = 28 / 255.0f;
  s.lineColour[1] = 14 / 255.0f;
  s.lineColour[2] = 5 / 255.0f;
  s.lineColour[3] = 1.0f;
}

// DebugView = mips: after a textured draw, the same draw again with a texture of the same size whose levels
// are plain colours, over the pixels the first one has just written (depth EQUAL, so holes in cut-out
// textures stay holes). The GPU picks the level as it did for the real texture. Draws that do not write
// depth (particles, the HUD) are left alone.
bool CoreDevice::mipState(const DrawState& s, DrawState& m) {
  if (config().debugView != DebugView::Mips || s.primitive < 3 || s.polygon != 2) return false;
  if (!s.shader.texture || !s.shader.colourWrite || !s.shader.depthWrite || !bound_[0]) return false;
  BackendTexture* tint = mipTexture(bound_[0]->width, bound_[0]->height, bound_[0]->levels);
  if (!tint) return false;
  m = s;
  m.shader = ShaderState{};
  m.shader.depthFunc = 2;  // equal
  m.shader.depthWrite = false;
  m.shader.srcBlend = 2;  // src alpha
  m.shader.dstBlend = 5;  // 1 - src alpha
  m.shader.blend = true;
  m.shader.texture = true;
  m.shader.stage0 = 0;  // the texture's colour and alpha
  m.textures[0] = tint;
  m.textures[1] = nullptr;
  return true;
}

// Level 0 (full detail) red, then yellow, green, cyan, blue, magenta, grey from level 6; a texture without
// mipmaps white. 60% opaque.
BackendTexture* CoreDevice::mipTexture(uint32_t width, uint32_t height, uint32_t levels) {
  static constexpr uint32_t kColours[7] = {0x990000ffu, 0x9900ffffu, 0x9900ff00u, 0x99ffff00u, 0x99ff0000u, 0x99ff00ffu, 0x99808080u};
  const uint64_t key = static_cast<uint64_t>(width) << 32 | static_cast<uint64_t>(height) << 8 | levels;
  if (const auto found = mipTextures_.find(key); found != mipTextures_.end()) return found->second;
  std::vector<std::vector<uint32_t>> texels(levels);
  std::vector<TextureLevel> chain(levels);
  for (uint32_t i = 0; i < levels; ++i) {
    const uint32_t w = std::max(1u, width >> i), h = std::max(1u, height >> i);
    texels[i].assign(static_cast<size_t>(w) * h, levels == 1 ? 0x99ffffffu : kColours[std::min(i, 6u)]);
    chain[i] = {texels[i].data(), w, h};
  }
  return mipTextures_[key] = backend_->createTexture(width, height, levels, chain.data());
}

void CoreDevice::drawElements(K primitive, K count, K indexType, const void* indices) {
  TimeIn timing(driverMs_[kTimeDraw]);
  trace(40, "primitive %lu, %lu indices, type %lu, %p", primitive, count, indexType, indices);
  if (!indices || count == 0 || count > (1u << 24) || indexType > 2) return;
  uint32_t lowest = 0, highest = 0;
  indexRange(indexType, indices, count, lowest, highest);
  const uint32_t vertices = highest - lowest + 1;
  if (vertices > (1u << 24)) return;
  DrawState state;
  if (!drawState(primitive, state)) return;
  auto submit = [&](const DrawState& s) {
    DrawBuffers buffers;
    if (!backend_->beginDraw(s, vertices, count, buffers)) return false;
    convertVertices(arrays_, lowest, vertices, buffers.vertices);
    rebaseIndices(indexType, indices, count, lowest, buffers.indices);
    backend_->endDraw();
    return true;
  };
  const DrawState asked = state;
  overdrawState(state);
  if (!submit(state)) return;
  if (DrawState tint; mipState(asked, tint)) submit(tint);
  if (DrawState edges; edgeState(asked, edges)) submit(edges);
  ++draws_;
  triangles_ += triangles(primitive, count);
  stats_.counters[6] += triangles(primitive, count);
  stats_.counters[7] += count;
  invalidateRead();
}

void CoreDevice::drawArrays(K primitive, J first, K count) {
  TimeIn timing(driverMs_[kTimeDraw]);
  trace(41, "primitive %lu, first %ld, %lu", primitive, first, count);
  if (first < 0 || count == 0 || count > (1u << 24)) return;
  DrawState state;
  if (!drawState(primitive, state)) return;
  auto submit = [&](const DrawState& s) {
    DrawBuffers buffers;
    if (!backend_->beginDraw(s, count, 0, buffers)) return false;
    convertVertices(arrays_, static_cast<uint32_t>(first), count, buffers.vertices);
    backend_->endDraw();
    return true;
  };
  const DrawState asked = state;
  overdrawState(state);
  if (!submit(state)) return;
  if (DrawState tint; mipState(asked, tint)) submit(tint);
  if (DrawState edges; edgeState(asked, edges)) submit(edges);
  ++draws_;
  triangles_ += triangles(primitive, count);
  stats_.counters[6] += triangles(primitive, count);
  stats_.counters[7] += count;
  invalidateRead();
}

// ---------------------------------------------------------------------------------------------
// Textures
//
// sr.dll uploads in bindTexture (spec 3.5): a texture whose +0x68 handle is NULL gets an image with
// every level from firstLevel to lastLevel. Info flag 0x20 lets sr.dll free its pixel copy right after
// the bind, so the levels are read there and then. texSubImage re-sends a rectangle; texImage (never
// called by sr.dll 1.42) a whole level.
//
// The pixels are in the format getTextureFormats listed at Texture.formatIndex: sr.dll's createNewTexture
// converts every image into it (srColorSurface on the matched format, filled by the texture's
// getMipmapData), and allocTextureData sizes the levels with that format's bytes per pixel. Texture.format
// (+0x04) describes the *source* image (16-bit, 24-bit, L8, palettised, ...), not the data: GL's bindTexture
// ignores it and picks its upload format from formatIndex alone. This driver lists RGBA8 only, so the data
// is always RGBA8; the source format is only counted for the log.

CoreDevice::CoreTexture* CoreDevice::lookup(Texture* t) {
  auto* obj = static_cast<CoreTexture*>(t->driverHandle);
  if (!obj) return nullptr;
  if (!textures_.count(obj) || obj->owner != t) {
    diagnostics_.warn("stale texture handle", "texture %p: stale handle %p (from an earlier context), uploading again",
                      static_cast<void*>(t), static_cast<void*>(obj));
    t->driverHandle = nullptr;
    return nullptr;
  }
  return obj;
}

CoreDevice::CoreTexture* CoreDevice::upload(Texture* t) {
  TimeIn timing(driverMs_[kTimeTexture]);
  VSLOW("texture upload (bindTexture)");
  if (t->formatIndex >= kTextureFormats) {
    diagnostics_.warn("texture format index",
                      "texture %p: format index %lu is not in the list this driver gave (%lu entries); drawn white",
                      static_cast<void*>(t), t->formatIndex, kTextureFormats);
    return nullptr;
  }
  if (t->width == 0 || t->height == 0 || t->width > 16384 || t->height > 16384 || t->lastLevel < t->firstLevel ||
      t->lastLevel >= kMaxTextureLevels) {
    diagnostics_.warn("texture size", "texture %p: unusable size %lux%lu, levels %lu-%lu; drawn white", static_cast<void*>(t),
                      t->width, t->height, t->firstLevel, t->lastLevel);
    return nullptr;
  }
  // sr.dll's allocation, if it says (Texture.bytes = allocTextureData's size): never read past it.
  const unsigned long long expected = rgba8ChainBytes(t->width, t->height, t->firstLevel, t->lastLevel);
  if (t->bytes && t->bytes < expected) {
    diagnostics_.warn("texture bytes",
                      "texture %p: %lux%lu levels %lu-%lu needs %llu bytes as RGBA8 but sr.dll allocated %lu; drawn white",
                      static_cast<void*>(t), t->width, t->height, t->firstLevel, t->lastLevel, expected, t->bytes);
    return nullptr;
  }
  const uint32_t levelCount = static_cast<uint32_t>(t->lastLevel - t->firstLevel + 1);
  // The tail of a non-square chain: sr.dll has 0 bytes for it (one side reached 0), the GPU needs at
  // least 1x1. Those levels repeat the first texel of the last level that had pixels.
  auto isEmpty = [&](K level) {
    return srLevelSize(t->width, level, t->firstLevel) == 0 || srLevelSize(t->height, level, t->firstLevel) == 0;
  };
  size_t tailTexels = 0;
  for (K level = t->firstLevel; level <= t->lastLevel; ++level) {
    if (isEmpty(level)) tailTexels += static_cast<size_t>(gpuLevelSize(t->width, level, t->firstLevel)) * gpuLevelSize(t->height, level, t->firstLevel);
  }
  std::vector<uint32_t> tails(tailTexels);
  TextureLevel levels[kMaxTextureLevels] = {};
  uint32_t lastTexel = 0xffffffffu;
  size_t tailAt = 0;
  K missing = 0;
  for (K level = t->firstLevel; level <= t->lastLevel; ++level) {
    TextureLevel& l = levels[level - t->firstLevel];
    l.width = gpuLevelSize(t->width, level, t->firstLevel);
    l.height = gpuLevelSize(t->height, level, t->firstLevel);
    if (isEmpty(level)) {
      uint32_t* texels = tails.data() + tailAt;
      std::fill(texels, texels + static_cast<size_t>(l.width) * l.height, lastTexel);
      tailAt += static_cast<size_t>(l.width) * l.height;
      l.data = texels;
    } else if (!t->levels[level]) {
      ++missing;
      l.data = nullptr;
    } else {
      l.data = t->levels[level];
      memcpy(&lastTexel, t->levels[level], 4);
    }
  }
  BackendTexture* gpu = backend_->createTexture(static_cast<uint32_t>(t->width), static_cast<uint32_t>(t->height), levelCount, levels);
  VSTEP("upload: backend createTexture returned %p", static_cast<void*>(gpu));
  if (!gpu) return nullptr;
  auto* obj = new CoreTexture();
  obj->gpu = gpu;
  obj->width = static_cast<uint32_t>(t->width);
  obj->height = static_cast<uint32_t>(t->height);
  obj->levels = levelCount;
  obj->firstLevel = t->firstLevel;
  obj->owner = t;
  obj->initialised = missing == 0;
  textures_.insert(obj);
  t->driverHandle = obj;
  ++sourceFormats_[describeFormat(t->format)];
  if (missing) {
    diagnostics_.warn("texture levels missing", "texture %p: %lu of %u levels had no pixels at the first bind",
                      static_cast<void*>(t), missing, obj->levels);
  }
  ++uploads_;
  uploadedBytes_ += t->bytes;
  return obj;
}

void CoreDevice::uploadLevels(CoreTexture* obj, Texture* t, K level, K x0, K y0, K x1, K y1) {
  if (level < obj->firstLevel || level >= obj->firstLevel + obj->levels || !t->levels[level]) return;
  // The level's rows as sr.dll lays them out: pitch = (width >> n) * 4, height >> n rows.
  const K w = srLevelSize(obj->width, level, obj->firstLevel), h = srLevelSize(obj->height, level, obj->firstLevel);
  x1 = std::min<K>(x1, w);
  y1 = std::min<K>(y1, h);
  if (x0 >= x1 || y0 >= y1) return;
  const auto* src = static_cast<const unsigned char*>(t->levels[level]) + (static_cast<size_t>(y0) * w + x0) * 4;
  if (backend_->updateTexture(obj->gpu, static_cast<uint32_t>(level - obj->firstLevel), static_cast<uint32_t>(x0),
                              static_cast<uint32_t>(y0), static_cast<uint32_t>(x1 - x0), static_cast<uint32_t>(y1 - y0), src,
                              static_cast<uint32_t>(w * 4))) {
    ++subUploads_;
  }
}

void CoreDevice::releaseTexture(CoreTexture* obj) {
  for (CoreTexture*& b : bound_) {
    if (b == obj) b = nullptr;
  }
  backend_->destroyTexture(obj->gpu);
  textures_.erase(obj);
  delete obj;
}

void CoreDevice::setTextureParameters(K stage, const TexParms* p) {
  trace(22, "stage %lu, modes 0x%lx", stage, p ? p->modes : 0);
  if (p && stage < 2) texParms_[stage] = *p;
}

void CoreDevice::bindTexture(K stage, Texture* t) {
  if (t) {
    trace(23, "stage %lu, %p handle %p, %lux%lu, levels %lu-%lu, format %lu", stage, static_cast<void*>(t), t->driverHandle,
          t->width, t->height, t->firstLevel, t->lastLevel, t->formatIndex);
  } else {
    trace(23, "stage %lu, null", stage);
  }
  if (stage >= 2 || !backend_->hasContext()) return;
  CoreTexture* obj = nullptr;
  if (t) {
    obj = lookup(t);
    if (!obj) obj = upload(t);
  }
  bound_[stage] = obj;
}

void CoreDevice::deleteTexture(Texture* t) {
  trace(24, "%p handle %p", static_cast<void*>(t), t ? t->driverHandle : nullptr);
  if (!t) return;
  if (CoreTexture* obj = t->driverHandle ? lookup(t) : nullptr) releaseTexture(obj);
  t->driverHandle = nullptr;
}

void CoreDevice::texImage(Texture* t, K level) {
  TimeIn timing(driverMs_[kTimeTexture]);
  trace(25, "%p, level %lu", static_cast<void*>(t), level);
  if (!t || !backend_->hasContext()) return;
  if (CoreTexture* obj = lookup(t)) uploadLevels(obj, t, level, 0, 0, ~0ul, ~0ul);
}

void CoreDevice::texSubImage(Texture* t, K level, K x0, K y0, K x1, K y1) {
  TimeIn timing(driverMs_[kTimeTexture]);
  trace(26, "%p, level %lu, (%lu,%lu)-(%lu,%lu)", static_cast<void*>(t), level, x0, y0, x1, y1);
  if (!t || !backend_->hasContext()) return;
  if (CoreTexture* obj = lookup(t)) uploadLevels(obj, t, level, x0, y0, x1, y1);  // not uploaded yet: the bind will
}

void CoreDevice::setGlobalPalette(K* argb, K count) {
  trace(27, "%p, %lu colours", static_cast<void*>(argb), count);
}

void CoreDevice::bindPalette(Palette* p) {
  trace(28, "%p, %lu colours", static_cast<void*>(p), p ? p->count : 0);
}

void CoreDevice::deletePalette(Palette* p) {
  trace(29, "%p", static_cast<void*>(p));
  if (p) p->driverHandle = nullptr;
}

// ---------------------------------------------------------------------------------------------
// Remaining slots

void CoreDevice::update(const Update* u) {
  if (!u) {
    trace(16, "null");
    return;
  }
  trace(16, "changed 0x%lx, swap interval %lu, gamma %.2f %.2f %.2f, anti-alias %lu", u->changed, u->swapInterval,
        u->gamma[0], u->gamma[1], u->gamma[2], u->antiAlias);
  if ((u->changed & 2) && u->swapInterval != swapInterval_) {
    // The game asks for 0 (uncapped) before it opens its window; VSync decides whether that is honoured.
    swapInterval_ = u->swapInterval;
    diagnostics_.warn("swap interval", "swap interval %lu requested; VSync = %s, so frames are presented %s", swapInterval_,
                      vsyncName(config().vsync),
                      config().vsync == VSync::Game ? (swapInterval_ ? "with vsync" : "without vsync")
                      : config().vsync == VSync::On ? "with vsync (FIFO)"
                                                    : "without vsync");
  }
}

void CoreDevice::fence() {
  trace(33, nullptr);  // the arrays are copied inside each draw call, so they are never read later
}

void CoreDevice::preBindTexture(K stage, Texture* t) {
  trace(35, "stage %lu, %p", stage, static_cast<void*>(t));
}

}  // namespace srdd
