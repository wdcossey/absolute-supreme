#include "vulkan_device.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "log.hpp"
#include "shaders.hpp"
#include "status.hpp"
#include "vk_util.hpp"

namespace srdd {
namespace {

constexpr int kDetailedCalls = 3;  // calls logged per slot before only counting
constexpr uint64_t kAcquireTimeoutNs = 100'000'000ull;  // a frame that cannot get an image is not shown
constexpr uint64_t kFenceTimeoutNs = 5'000'000'000ull;
constexpr unsigned long kMaxLoggedVkErrors = 20;
constexpr K kDriverId = 16;  // e_driverID: DX7 2, GL 3; sr.dll only sorts devices by it
constexpr K kMaxTextureSize = 2048;  // srDD::Texture has 12 level pointers: 2048 down to 1
constexpr ULONGLONG kStatsIntervalMs = 60'000;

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

void driverVersionString(const VkPhysicalDeviceProperties& p, char* out, size_t size) {
  const uint32_t v = p.driverVersion;
  if (p.vendorID == 0x10de) {
    snprintf(out, size, "%u.%u (Vulkan %u.%u.%u)", (v >> 22) & 0x3ff, (v >> 14) & 0xff, VK_API_VERSION_MAJOR(p.apiVersion),
             VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion));
  } else if (p.vendorID == 0x8086) {
    snprintf(out, size, "%u.%u (Vulkan %u.%u.%u)", v >> 14, v & 0x3fff, VK_API_VERSION_MAJOR(p.apiVersion),
             VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion));
  } else {
    snprintf(out, size, "%u.%u.%u (Vulkan %u.%u.%u)", VK_API_VERSION_MAJOR(v), VK_API_VERSION_MINOR(v),
             VK_API_VERSION_PATCH(v), VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion),
             VK_API_VERSION_PATCH(p.apiVersion));
  }
}

bool hasExtension(const std::vector<VkExtensionProperties>& list, const char* name) {
  for (const auto& e : list) {
    if (strcmp(e.extensionName, name) == 0) return true;
  }
  return false;
}

const char* formatName(VkFormat f) {
  switch (f) {
    case VK_FORMAT_B8G8R8A8_UNORM: return "B8G8R8A8_UNORM";
    case VK_FORMAT_B8G8R8A8_SRGB: return "B8G8R8A8_SRGB";
    case VK_FORMAT_R8G8B8A8_UNORM: return "R8G8B8A8_UNORM";
    case VK_FORMAT_R8G8B8A8_SRGB: return "R8G8B8A8_SRGB";
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32: return "A2B10G10R10_UNORM";
    case VK_FORMAT_R16G16B16A16_SFLOAT: return "R16G16B16A16_SFLOAT";
    default: return "other";
  }
}

SRWLOCK g_liveLock = SRWLOCK_INIT;
VulkanDevice* g_live = nullptr;

}  // namespace

// ---------------------------------------------------------------------------------------------
// Call accounting

bool VulkanDevice::trace(int slot, const char* format, ...) {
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

void VulkanDevice::logSummary(const char* when) {
  VLOG("call counts (%s; %lu frames presented, %lu not shown, %lu draws, %lu triangles, %lu textures uploaded "
       "(%llu KB), %lu sub-image updates, %zu pipelines):",
       when, framesPresented_, framesSkipped_, draws_, triangles_, uploads_, uploadedBytes_ / 1024, subUploads_,
       pipelines_.size());
  for (int slot = 0; slot < kSlotCount; ++slot) {
    if (calls_[slot]) VLOG("  %2d %-22s %10lu%s", slot, kSlotNames[slot], calls_[slot], kImplemented[slot] ? "" : "  (no-op)");
  }
  if (!sourceFormats_.empty()) {
    VLOG("  textures uploaded by source format (sr.dll converted them to RGBA8):");
    for (const auto& [format, count] : sourceFormats_) VLOG("    %-48s %10lu", format.c_str(), count);
  }
  for (const auto& [key, count] : warnings_) {
    if (count > kWarnLines) VLOG("  warning \"%s\": %lu times (the first %lu logged)", key.c_str(), count, kWarnLines);
  }
}

void VulkanDevice::warn(const char* key, const char* format, ...) {
  unsigned long& n = warnings_[key];
  if (++n > kWarnLines) return;
  char text[512];
  va_list list;
  va_start(list, format);
  vsnprintf(text, sizeof(text), format, list);
  va_end(list);
  VLOG("WARNING: %s%s", text, n == kWarnLines ? "  [further ones are only counted]" : "");
}

void VulkanDevice::vkError(const char* what, VkResult result) {
  if (result == VK_ERROR_DEVICE_LOST) deviceLost_ = true;
  if (++vkErrors_ <= kMaxLoggedVkErrors) {
    VLOG("ERROR: %s failed: %s (%d)%s", what, vk::resultName(result), static_cast<int>(result),
         vkErrors_ == kMaxLoggedVkErrors ? "  [further errors are not logged]" : "");
  }
}

// ---------------------------------------------------------------------------------------------
// Construction

VulkanDevice::VulkanDevice() {
  clear_.a = 1.0f;
  clear_.depth = 1.0;
  AcquireSRWLockExclusive(&g_liveLock);
  nextLive_ = g_live;
  g_live = this;
  ReleaseSRWLockExclusive(&g_liveLock);
  VLOG("device created");
}

VulkanDevice::~VulkanDevice() {
  ++calls_[0];
  if (instance_) deleteContext();
  if (!summaryWritten_) logSummary("device deleted");
  summaryWritten_ = true;
  AcquireSRWLockExclusive(&g_liveLock);
  for (VulkanDevice** p = &g_live; *p; p = &(*p)->nextLive_) {
    if (*p == this) {
      *p = nextLive_;
      break;
    }
  }
  ReleaseSRWLockExclusive(&g_liveLock);
  VLOG("device destroyed");
}

void VulkanDevice::logLiveSummaries() {
  if (!TryAcquireSRWLockExclusive(&g_liveLock)) return;  // called at process exit: never wait
  for (VulkanDevice* d = g_live; d; d = d->nextLive_) {
    if (!d->summaryWritten_) d->logSummary("process exit");
    d->summaryWritten_ = true;
  }
  ReleaseSRWLockExclusive(&g_liveLock);
}

// ---------------------------------------------------------------------------------------------
// Queries

void VulkanDevice::getDriverInfo(DriverInfo* info) {
  trace(32, "sr api 0x%lx, debug %lu", info ? info->srApiVersion : 0, info ? info->debug : 0);
  if (!info) return;
  info->driverApiVersion = kApiVersion;
  info->driverId = kDriverId;
  copyString(info->name, "Vulkan");
  copyString(info->version, "1.40");
}

void VulkanDevice::getInfo(Info* info) {
  trace(1, nullptr);
  if (!info) return;
  const bool known = physical_ != VK_NULL_HANDLE;
  const VkPhysicalDeviceLimits& limits = properties_.limits;
  const K maxDim = known ? std::min<K>(limits.maxImageDimension2D, 16384) : 16384;
  info->maxWidth = maxDim;
  info->maxHeight = maxDim;
  info->subPixelBits = known ? limits.subPixelPrecisionBits : 8;
  switch (depthFormat_) {
    case VK_FORMAT_D16_UNORM: info->depthBits = 16; break;
    case VK_FORMAT_X8_D24_UNORM_PACK32:
    case VK_FORMAT_D24_UNORM_S8_UINT: info->depthBits = 24; break;
    default: info->depthBits = 32; break;
  }
  info->flags = 0x60;  // as GL: sr may drop its texture copy after bindTexture; always build mip chains
  K textureMemory = 0x10000000;  // 256 MB cap: plenty for a 1999 game, and a safe u32 for sr.dll
  if (known) {
    VkDeviceSize local = 0;
    for (uint32_t i = 0; i < memory_.memoryHeapCount; ++i) {
      if (memory_.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) local = std::max(local, memory_.memoryHeaps[i].size);
    }
    if (local && local < textureMemory) textureMemory = static_cast<K>(local);
  }
  info->textureMemory = textureMemory;
  info->textureStages = 2;
  info->minTextureSize = 1;
  info->maxTextureSize = known ? std::min<K>(limits.maxImageDimension2D, kMaxTextureSize) : kMaxTextureSize;
  info->maxAspectRatio = info->maxTextureSize;  // any rectangle; 1 would make sr.dll pad to squares
  info->hardwareId = known ? (properties_.vendorID << 16) | (properties_.deviceID & 0xffff) : 0;
  copyString(info->deviceName, "Vulkan");
  copyString(info->deviceVendor, "absolute-supreme");
  copyString(info->devicePlatform, "Win32");
  copyString(info->driverName, "srDD_Vulkan");
  if (known) {
    char version[64];
    driverVersionString(properties_, version, sizeof(version));
    copyString(info->driverVendor, vendorName(properties_.vendorID));
    copyString(info->driverVersion, version);
    copyString(info->hardwareChipset, properties_.deviceName);
    copyString(info->hardwareName, properties_.deviceName);
    copyString(info->hardwareVendor, vendorName(properties_.vendorID));
  } else {
    copyString(info->driverVendor, "Unknown");
    copyString(info->driverVersion, "Unknown");
    copyString(info->hardwareChipset, "Unknown");
    copyString(info->hardwareName, "Unknown");
    copyString(info->hardwareVendor, "Unknown");
  }
}

void VulkanDevice::buildModeList() {
  const K maxDim = physical_ ? std::min<K>(properties_.limits.maxImageDimension2D, 16384) : 16384;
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

void VulkanDevice::getWindowList(WindowInfoList* list) {
  trace(2, nullptr);
  if (!list) return;
  if (modes_.empty()) buildModeList();
  list->modes = modes_.data();  // sr.dll copies the entries during the call
  list->count = static_cast<K>(modes_.size());
}

void VulkanDevice::getTextureFormats(PixelFormatList* list) {
  trace(3, nullptr);
  if (!list) return;
  // RGBA8 only. sr.dll converts every image to the best match in this list (evaluateTexturePixelFormat
  // picks it, createNewTexture converts into it through srPixelConvert, which reads direct, luminance and
  // colour-index sources), so 16-bit, 24-bit, L8 and palettised images (the sky) all arrive as RGBA8 and
  // the palette slots are never needed. Texture.format still describes the source image (texture.cpp).
  static PixelFormat formats[] = {kRgba8};
  list->formats = formats;
  list->count = 1;
}

void VulkanDevice::getBufferPixelFormat(PixelFormat* format) {
  trace(34, nullptr);
  if (format) *format = kRgba8;
}

void VulkanDevice::getStatistics(Statistics* stats) {
  trace(4, nullptr);
  if (stats) *stats = stats_;
}

void VulkanDevice::resetStatistics() {
  trace(5, nullptr);
  stats_ = {};
}

void VulkanDevice::extCommand(K command, void* data, K size) {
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

int VulkanDevice::isBusy() {
  trace(7, nullptr);
  return 1;  // as GL and DX7; sr.dll 1.42 never calls it (spec 2.2)
}

// ---------------------------------------------------------------------------------------------
// Context

Error VulkanDevice::createContext(K hwnd) {
  trace(30, "hwnd 0x%08lx", hwnd);
  if (instance_) deleteContext();
  HWND window = reinterpret_cast<HWND>(static_cast<UINT_PTR>(hwnd));
  if (!IsWindow(window)) {
    setStatus(kStatusFailed, "createContext: 0x%08lx is not a window", hwnd);
    VLOG("ERROR: createContext: 0x%08lx is not a window", hwnd);
    return kInvalidWindowHandle;
  }
  std::string error;
  if (!vk::loadLoader(error)) {
    setStatus(kStatusNoLoader, "%s", error.c_str());
    VLOG("ERROR: %s", error.c_str());
    return kContextCreationFailed;
  }
  if (!createInstance() || !createSurface(window) || !pickPhysicalDevice() || !createDevice() || !createDeviceObjects()) {
    destroyContext();
    return kContextCreationFailed;
  }
  hwnd_ = window;
  buildModeList();
  setStatus(kStatusOk, "context on %s", properties_.deviceName);
  VLOG("createContext: ready (%zu display modes listed)", modes_.size());
  return kOk;
}

bool VulkanDevice::createInstance() {
  uint32_t count = 0;
  vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
  std::vector<VkExtensionProperties> extensions(count);
  vkEnumerateInstanceExtensionProperties(nullptr, &count, extensions.data());
  extensions.resize(count);
  if (!hasExtension(extensions, VK_KHR_SURFACE_EXTENSION_NAME) ||
      !hasExtension(extensions, VK_KHR_WIN32_SURFACE_EXTENSION_NAME)) {
    setStatus(kStatusNoInstance, "no Vulkan driver with Win32 surface support (VK_KHR_win32_surface missing)");
    VLOG("ERROR: no Vulkan driver with Win32 surface support (VK_KHR_win32_surface missing)");
    return false;
  }
  const char* enabled[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
  VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "Supreme Snowboarding";
  app.applicationVersion = VK_MAKE_API_VERSION(0, 1, 35, 0);
  app.pEngineName = "SurRender 3D (srDD_Vulkan)";
  app.engineVersion = VK_MAKE_API_VERSION(0, 1, 42, 0);
  app.apiVersion = VK_API_VERSION_1_0;
  VkInstanceCreateInfo ci = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ci.pApplicationInfo = &app;
  ci.enabledExtensionCount = 2;
  ci.ppEnabledExtensionNames = enabled;
  const VkResult r = vkCreateInstance(&ci, nullptr, &instance_);
  if (r != VK_SUCCESS) {
    instance_ = VK_NULL_HANDLE;
    setStatus(kStatusNoInstance, "vkCreateInstance failed: %s (no Vulkan driver?)", vk::resultName(r));
    VLOG("ERROR: vkCreateInstance failed: %s (%d)", vk::resultName(r), static_cast<int>(r));
    return false;
  }
  std::string missing;
  if (!vk::loadInstance(instance_, missing)) {
    setStatus(kStatusNoInstance, "instance function %s missing", missing.c_str());
    VLOG("ERROR: instance function %s missing", missing.c_str());
    return false;
  }
  return true;
}

bool VulkanDevice::createSurface(HWND window) {
  VkWin32SurfaceCreateInfoKHR ci = {VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
  ci.hinstance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
  if (!ci.hinstance) ci.hinstance = GetModuleHandleW(nullptr);
  ci.hwnd = window;
  const VkResult r = vkCreateWin32SurfaceKHR(instance_, &ci, nullptr, &surface_);
  if (r != VK_SUCCESS) {
    surface_ = VK_NULL_HANDLE;
    setStatus(kStatusNotPresentable, "vkCreateWin32SurfaceKHR failed: %s", vk::resultName(r));
    VLOG("ERROR: vkCreateWin32SurfaceKHR failed: %s (%d)", vk::resultName(r), static_cast<int>(r));
    return false;
  }
  return true;
}

bool VulkanDevice::pickPhysicalDevice() {
  uint32_t count = 0;
  vkEnumeratePhysicalDevices(instance_, &count, nullptr);
  std::vector<VkPhysicalDevice> devices(count);
  if (count) vkEnumeratePhysicalDevices(instance_, &count, devices.data());
  devices.resize(count);
  if (devices.empty()) {
    setStatus(kStatusNoDevice, "no Vulkan devices");
    VLOG("ERROR: no Vulkan devices");
    return false;
  }
  int bestScore = -1;
  bool anyGraphics = false;
  for (VkPhysicalDevice device : devices) {
    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(device, &p);
    uint32_t extensionCount = 0;
    vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, nullptr);
    std::vector<VkExtensionProperties> extensions(extensionCount);
    vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, extensions.data());
    extensions.resize(extensionCount);
    uint32_t familyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, nullptr);
    std::vector<VkQueueFamilyProperties> families(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, families.data());
    int family = -1;
    bool graphics = false;
    for (uint32_t i = 0; i < familyCount && family < 0; ++i) {
      if (!(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
      graphics = true;
      VkBool32 present = VK_FALSE;
      vkGetPhysicalDeviceSurfaceSupportKHR(device, i, surface_, &present);
      if (present) family = static_cast<int>(i);
    }
    const bool swapchain = hasExtension(extensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    anyGraphics = anyGraphics || (graphics && swapchain);
    int score = -1;
    if (family >= 0 && swapchain) {
      switch (p.deviceType) {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: score = 4; break;
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: score = 3; break;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: score = 2; break;
        default: score = 1; break;
      }
    }
    VLOG("  GPU \"%s\" (type %d, %04x:%04x, Vulkan %u.%u.%u): %s", p.deviceName, static_cast<int>(p.deviceType),
         p.vendorID, p.deviceID, VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion),
         VK_API_VERSION_PATCH(p.apiVersion),
         score >= 0 ? "usable" : !swapchain ? "no VK_KHR_swapchain" : !graphics ? "no graphics queue" : "cannot present to the window");
    if (score > bestScore) {
      bestScore = score;
      physical_ = device;
      properties_ = p;
      queueFamily_ = static_cast<uint32_t>(family);
    }
  }
  if (bestScore < 0) {
    physical_ = VK_NULL_HANDLE;
    if (anyGraphics) {
      setStatus(kStatusNotPresentable, "no GPU can present to this window");
      VLOG("ERROR: no GPU can present to this window");
    } else {
      setStatus(kStatusNoDevice, "no GPU with a graphics queue and VK_KHR_swapchain");
      VLOG("ERROR: no GPU with a graphics queue and VK_KHR_swapchain");
    }
    return false;
  }
  vkGetPhysicalDeviceMemoryProperties(physical_, &memory_);
  char version[64];
  driverVersionString(properties_, version, sizeof(version));
  VLOG("using \"%s\", driver %s, queue family %u", properties_.deviceName, version, queueFamily_);
  return true;
}

bool VulkanDevice::createDevice() {
  VkPhysicalDeviceFeatures supported = {};
  vkGetPhysicalDeviceFeatures(physical_, &supported);
  VkPhysicalDeviceFeatures features = {};
  features.fillModeNonSolid = supported.fillModeNonSolid;  // setPolygonMode points / lines
  fillModeNonSolid_ = supported.fillModeNonSolid == VK_TRUE;

  uint32_t extensionCount = 0;
  vkEnumerateDeviceExtensionProperties(physical_, nullptr, &extensionCount, nullptr);
  std::vector<VkExtensionProperties> available(extensionCount);
  vkEnumerateDeviceExtensionProperties(physical_, nullptr, &extensionCount, available.data());
  available.resize(extensionCount);
  std::vector<const char*> extensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
  // A negative viewport height flips y the GL way (spec 7.3); without it the projection flips y instead.
  negativeViewport_ = hasExtension(available, VK_KHR_MAINTENANCE1_EXTENSION_NAME);
  if (negativeViewport_) extensions.push_back(VK_KHR_MAINTENANCE1_EXTENSION_NAME);

  depthFormat_ = VK_FORMAT_UNDEFINED;
  for (VkFormat f : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_X8_D24_UNORM_PACK32, VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D16_UNORM}) {
    VkFormatProperties fp = {};
    vkGetPhysicalDeviceFormatProperties(physical_, f, &fp);
    const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if ((fp.optimalTilingFeatures & need) == need) {
      depthFormat_ = f;
      break;
    }
  }
  if (depthFormat_ == VK_FORMAT_UNDEFINED) {
    setStatus(kStatusFailed, "no depth buffer format");
    VLOG("ERROR: no usable depth format");
    return false;
  }

  const float priority = 1.0f;
  VkDeviceQueueCreateInfo queue = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  queue.queueFamilyIndex = queueFamily_;
  queue.queueCount = 1;
  queue.pQueuePriorities = &priority;
  VkDeviceCreateInfo ci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  ci.queueCreateInfoCount = 1;
  ci.pQueueCreateInfos = &queue;
  ci.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
  ci.ppEnabledExtensionNames = extensions.data();
  ci.pEnabledFeatures = &features;
  VkResult r = vkCreateDevice(physical_, &ci, nullptr, &device_);
  if (r != VK_SUCCESS) {
    device_ = VK_NULL_HANDLE;
    setStatus(kStatusFailed, "vkCreateDevice failed: %s", vk::resultName(r));
    VLOG("ERROR: vkCreateDevice failed: %s (%d)", vk::resultName(r), static_cast<int>(r));
    return false;
  }
  std::string missing;
  if (!vk::loadDevice(device_, missing)) {
    setStatus(kStatusFailed, "device function %s missing", missing.c_str());
    VLOG("ERROR: device function %s missing", missing.c_str());
    return false;
  }
  vkGetDeviceQueue(device_, queueFamily_, 0, &queue_);
  deviceLost_ = false;
  VLOG("device: depth %s, %s viewport y flip, polygon modes %s",
       depthFormat_ == VK_FORMAT_D32_SFLOAT ? "D32_SFLOAT" : depthFormat_ == VK_FORMAT_D16_UNORM ? "D16" : "D24",
       negativeViewport_ ? "negative-height" : "projection", fillModeNonSolid_ ? "points/lines/fill" : "fill only");
  return true;
}

bool VulkanDevice::createDeviceObjects() {
  VkResult r;
  VkCommandPoolCreateInfo pool = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pool.queueFamilyIndex = queueFamily_;
  if ((r = vkCreateCommandPool(device_, &pool, nullptr, &pool_)) != VK_SUCCESS) {
    pool_ = VK_NULL_HANDLE;
    setStatus(kStatusFailed, "vkCreateCommandPool failed: %s", vk::resultName(r));
    return false;
  }
  for (Frame& f : frames_) {
    VkCommandBuffer buffers[2] = {};
    VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = pool_;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 2;
    VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VkSemaphoreCreateInfo si = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    if (vkAllocateCommandBuffers(device_, &ai, buffers) != VK_SUCCESS ||
        vkCreateFence(device_, &fi, nullptr, &f.fence) != VK_SUCCESS ||
        vkCreateSemaphore(device_, &si, nullptr, &f.acquired) != VK_SUCCESS) {
      setStatus(kStatusFailed, "could not create per-frame objects");
      VLOG("ERROR: could not create per-frame objects");
      return false;
    }
    f.cmd = buffers[0];
    f.upload = buffers[1];
  }

  auto module = [&](shaders::Code code, VkShaderModule& out) {
    VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = code.bytes;
    mi.pCode = code.words;
    return vkCreateShaderModule(device_, &mi, nullptr, &out) == VK_SUCCESS;
  };
  VkDescriptorSetLayoutBinding bindings[2] = {};
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  }
  VkDescriptorSetLayoutCreateInfo li = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  li.bindingCount = 2;
  li.pBindings = bindings;
  VkPushConstantRange range = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PushConstants)};
  VkPipelineCacheCreateInfo pc = {VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
  if (!module(shaders::vertex(), vertexShader_) || !module(shaders::fragment(), fragmentShader_) ||
      vkCreateDescriptorSetLayout(device_, &li, nullptr, &setLayout_) != VK_SUCCESS) {
    setStatus(kStatusFailed, "could not create the shaders");
    VLOG("ERROR: could not create the shader modules or descriptor layout");
    return false;
  }
  VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pli.setLayoutCount = 1;
  pli.pSetLayouts = &setLayout_;
  pli.pushConstantRangeCount = 1;
  pli.pPushConstantRanges = &range;
  if (vkCreatePipelineLayout(device_, &pli, nullptr, &pipelineLayout_) != VK_SUCCESS ||
      vkCreatePipelineCache(device_, &pc, nullptr, &pipelineCache_) != VK_SUCCESS) {
    setStatus(kStatusFailed, "could not create the pipeline layout");
    VLOG("ERROR: could not create the pipeline layout");
    return false;
  }
  if (!createDefaultTexture()) {
    setStatus(kStatusFailed, "could not create the default texture");
    VLOG("ERROR: could not create the default texture");
    return false;
  }
  return true;
}

void VulkanDevice::destroyDeviceObjects() {
  if (!device_) return;
  vkDeviceWaitIdle(device_);
  recording_ = false;
  inPass_ = false;
  completed(submitSerial_);
  const std::vector<TextureObject*> all(textures_.begin(), textures_.end());  // destroyTexture erases from the set
  for (TextureObject* t : all) destroyTexture(t);
  textures_.clear();
  deferred_.clear();
  white_ = nullptr;
  bound_[0] = bound_[1] = nullptr;
  for (auto& [modes, s] : samplers_) vkDestroySampler(device_, s, nullptr);
  samplers_.clear();
  destroyPipelines();
  destroyReadback();
  if (pipelineCache_) vkDestroyPipelineCache(device_, pipelineCache_, nullptr);
  if (pipelineLayout_) vkDestroyPipelineLayout(device_, pipelineLayout_, nullptr);
  if (setLayout_) vkDestroyDescriptorSetLayout(device_, setLayout_, nullptr);
  if (vertexShader_) vkDestroyShaderModule(device_, vertexShader_, nullptr);
  if (fragmentShader_) vkDestroyShaderModule(device_, fragmentShader_, nullptr);
  pipelineCache_ = VK_NULL_HANDLE;
  pipelineLayout_ = VK_NULL_HANDLE;
  setLayout_ = VK_NULL_HANDLE;
  vertexShader_ = fragmentShader_ = VK_NULL_HANDLE;
  for (Frame& f : frames_) {
    for (Buffer& b : f.ring.chunks) destroyBuffer(b);
    for (VkDescriptorPool p : f.pools) vkDestroyDescriptorPool(device_, p, nullptr);
    if (f.fence) vkDestroyFence(device_, f.fence, nullptr);
    if (f.acquired) vkDestroySemaphore(device_, f.acquired, nullptr);
    f = Frame();  // command buffers go with the pool
  }
  if (pool_) vkDestroyCommandPool(device_, pool_, nullptr);
  pool_ = VK_NULL_HANDLE;
}

void VulkanDevice::destroyContext() {
  destroyDeviceObjects();
  if (device_) vkDestroyDevice(device_, nullptr);
  if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
  if (instance_) vkDestroyInstance(instance_, nullptr);
  device_ = VK_NULL_HANDLE;
  queue_ = VK_NULL_HANDLE;
  surface_ = VK_NULL_HANDLE;
  instance_ = VK_NULL_HANDLE;
  physical_ = VK_NULL_HANDLE;
  properties_ = {};
  memory_ = {};
  hwnd_ = nullptr;
}

void VulkanDevice::deleteContext() {
  trace(31, nullptr);
  if (windowOpen_) closeWindow();  // sr.dll closes first, but HMG_3DE's Open_Display deletes first
  destroyContext();
}

// ---------------------------------------------------------------------------------------------
// Window, swapchain and the off-screen target

void VulkanDevice::enterBorderless() {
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

void VulkanDevice::leaveBorderless() {
  if (!IsWindow(hwnd_)) return;  // closed from outside
  SetWindowLongW(hwnd_, GWL_STYLE, saved_.style);
  SetWindowLongW(hwnd_, GWL_EXSTYLE, saved_.exStyle);
  SetWindowPlacement(hwnd_, &saved_.placement);
  SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER);
}

bool VulkanDevice::windowAlive() {
  if (IsWindow(hwnd_)) return true;
  if (!windowGoneLogged_) {
    windowGoneLogged_ = true;
    VLOG("the game window was destroyed: frames are no longer presented");
  }
  return false;
}

Error VulkanDevice::openWindow(const OpenInfo* info, OpenResult* result) {
  trace(8, "%lux%lu, mode %ld", info ? info->width : 0, info ? info->height : 0, info ? info->modeIndex : 0);
  if (!info) return kInvalidValue;
  if (!device_) {
    VLOG("ERROR: openWindow without a context");
    return kNoContext;
  }
  if (windowOpen_) closeWindow();
  const K maxDim = std::min<K>(properties_.limits.maxImageDimension2D, 16384);
  if (info->width == 0 || info->height == 0 || info->width > maxDim || info->height > maxDim || info->modeIndex < -1 ||
      (info->modeIndex >= 0 && static_cast<size_t>(info->modeIndex) >= modes_.size())) {
    VLOG("ERROR: openWindow: invalid size or mode index");
    return kInvalidValue;
  }
  open_ = *info;
  fullscreen_ = info->modeIndex >= 0;
  windowGoneLogged_ = false;
  if (fullscreen_) enterBorderless();
  if (!createTarget() || !createSwapchain()) {
    destroyTarget();
    destroySwapchain();
    if (fullscreen_) leaveBorderless();
    return kWindowOpenFailed;
  }
  windowOpen_ = true;
  recreate_ = false;
  readValid_ = false;
  resetDrawState();
  // sr.dll's state after openWindow (spec 5): default shader word, whole-buffer viewport and scissor.
  shader_ = 0x0100241b;
  viewport_ = {0, 0, open_.width, open_.height, 0.0, 1.0};
  scissor_ = {0, 0, open_.width, open_.height};
  if (result) result->backBuffers = 2;
  if (swapchain_) {
    setStatus(kStatusOk, "window open, swapchain %ux%u", extent_.width, extent_.height);
  } else {
    setStatus(kStatusNotPresentable, "window open, but it has no drawable area: frames are not shown");
  }
  return kOk;
}

bool VulkanDevice::createSwapchain() {
  VkSurfaceCapabilitiesKHR caps;
  VkResult r = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_, surface_, &caps);
  if (r != VK_SUCCESS) {
    setStatus(kStatusNotPresentable, "surface capabilities: %s", vk::resultName(r));
    vkError("vkGetPhysicalDeviceSurfaceCapabilitiesKHR", r);
    return false;
  }
  VkExtent2D extent = caps.currentExtent;
  if (extent.width == 0xffffffffu) {
    RECT client = {};
    GetClientRect(hwnd_, &client);
    extent.width = std::clamp(static_cast<uint32_t>(client.right), caps.minImageExtent.width, caps.maxImageExtent.width);
    extent.height = std::clamp(static_cast<uint32_t>(client.bottom), caps.minImageExtent.height, caps.maxImageExtent.height);
  }
  if (extent.width == 0 || extent.height == 0) {
    destroySwapchain();  // minimised: frames are skipped until the window has an area again
    return true;
  }
  if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
    setStatus(kStatusNotPresentable, "swapchain images cannot be written by transfers (no TRANSFER_DST usage)");
    VLOG("ERROR: swapchain images do not support TRANSFER_DST");
    return false;
  }

  uint32_t count = 0;
  vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &count, nullptr);
  std::vector<VkSurfaceFormatKHR> formats(count);
  if (count) vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &count, formats.data());
  formats.resize(count);
  if (formats.empty()) {
    setStatus(kStatusNotPresentable, "the surface offers no formats");
    VLOG("ERROR: the surface offers no formats");
    return false;
  }
  VkSurfaceFormatKHR chosen = formats[0];
  for (VkFormat wanted : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM}) {
    const auto it = std::find_if(formats.begin(), formats.end(), [&](const VkSurfaceFormatKHR& f) {
      return f.format == wanted && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    });
    if (it != formats.end()) {
      chosen = *it;
      break;
    }
  }

  VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  if (caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  VkFormatProperties fp = {};
  vkGetPhysicalDeviceFormatProperties(physical_, chosen.format, &fp);
  const bool blit = (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT) != 0;

  uint32_t images = std::max(caps.minImageCount + 1, 2u);
  if (caps.maxImageCount) images = std::min(images, caps.maxImageCount);
  VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  if (!(caps.supportedCompositeAlpha & alpha)) {
    for (VkCompositeAlphaFlagBitsKHR a : {VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                                          VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR}) {
      if (caps.supportedCompositeAlpha & a) {
        alpha = a;
        break;
      }
    }
  }

  if (device_) vkDeviceWaitIdle(device_);
  VkSwapchainCreateInfoKHR ci = {VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
  ci.surface = surface_;
  ci.minImageCount = images;
  ci.imageFormat = chosen.format;
  ci.imageColorSpace = chosen.colorSpace;
  ci.imageExtent = extent;
  ci.imageArrayLayers = 1;
  ci.imageUsage = usage;
  ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                                                                                        : caps.currentTransform;
  ci.compositeAlpha = alpha;
  ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;  // always available; vsync (see update())
  ci.clipped = VK_TRUE;
  ci.oldSwapchain = swapchain_;
  VkSwapchainKHR created = VK_NULL_HANDLE;
  r = vkCreateSwapchainKHR(device_, &ci, nullptr, &created);
  destroySwapchain();  // the old one (retired by oldSwapchain either way)
  if (r != VK_SUCCESS) {
    setStatus(kStatusNotPresentable, "vkCreateSwapchainKHR failed: %s", vk::resultName(r));
    vkError("vkCreateSwapchainKHR", r);
    return false;
  }
  swapchain_ = created;
  format_ = chosen.format;
  extent_ = extent;
  blitToSwapchain_ = blit;
  vkGetSwapchainImagesKHR(device_, swapchain_, &count, nullptr);
  images_.resize(count);
  vkGetSwapchainImagesKHR(device_, swapchain_, &count, images_.data());
  images_.resize(count);
  presentReady_.assign(count, VK_NULL_HANDLE);
  for (VkSemaphore& s : presentReady_) {
    VkSemaphoreCreateInfo si = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    vkCreateSemaphore(device_, &si, nullptr, &s);
  }
  VLOG("swapchain %ux%u, %u images, %s, FIFO%s (game buffer %lux%lu%s)", extent_.width, extent_.height,
       count, formatName(format_), blitToSwapchain_ ? "" : ", NO BLIT SUPPORT: frames are not shown", open_.width, open_.height,
       fullscreen_ ? ", fullscreen" : ", windowed");
  return true;
}

void VulkanDevice::destroySwapchain() {
  if (!device_) return;
  if (swapchain_ || !presentReady_.empty()) vkDeviceWaitIdle(device_);
  for (VkSemaphore s : presentReady_) {
    if (s) vkDestroySemaphore(device_, s, nullptr);
  }
  presentReady_.clear();
  images_.clear();
  if (swapchain_) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
  swapchain_ = VK_NULL_HANDLE;
  extent_ = {};
}

bool VulkanDevice::createTarget() {
  const uint32_t w = open_.width, h = open_.height;
  if (!createImage(w, h, 1, VK_FORMAT_R8G8B8A8_UNORM,
                   VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                       VK_IMAGE_USAGE_SAMPLED_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT, colour_) ||
      !createImage(w, h, 1, depthFormat_,
                   VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                   depthAspects(depthFormat_), depth_)) {
    setStatus(kStatusFailed, "could not create the %ux%u frame buffer", w, h);
    VLOG("ERROR: could not create the %ux%u off-screen target", w, h);
    return false;
  }
  VkAttachmentDescription attachments[2] = {};
  attachments[0].format = VK_FORMAT_R8G8B8A8_UNORM;
  attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
  attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
  attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachments[0].initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  attachments[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  attachments[1] = attachments[0];
  attachments[1].format = depthFormat_;
  attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
  attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
  attachments[1].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
  attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
  VkAttachmentReference colourRef = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkAttachmentReference depthRef = {1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
  VkSubpassDescription subpass = {};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &colourRef;
  subpass.pDepthStencilAttachment = &depthRef;
  // The pass is begun and ended many times a frame (around read-backs, uploads, the final blit):
  // order it against the previous instance and against transfers on both sides.
  const VkPipelineStageFlags attachmentStages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                                VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                                VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
  const VkAccessFlags attachmentAccess = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                         VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                         VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
  VkSubpassDependency deps[2] = {};
  deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
  deps[0].dstSubpass = 0;
  deps[0].srcStageMask = attachmentStages | VK_PIPELINE_STAGE_TRANSFER_BIT;
  deps[0].dstStageMask = attachmentStages;
  deps[0].srcAccessMask = attachmentAccess | VK_ACCESS_TRANSFER_WRITE_BIT;
  deps[0].dstAccessMask = attachmentAccess;
  deps[1].srcSubpass = 0;
  deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
  deps[1].srcStageMask = attachmentStages;
  deps[1].dstStageMask = attachmentStages | VK_PIPELINE_STAGE_TRANSFER_BIT;
  deps[1].srcAccessMask = attachmentAccess;
  deps[1].dstAccessMask = attachmentAccess | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
  VkRenderPassCreateInfo rp = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  rp.attachmentCount = 2;
  rp.pAttachments = attachments;
  rp.subpassCount = 1;
  rp.pSubpasses = &subpass;
  rp.dependencyCount = 2;
  rp.pDependencies = deps;
  VkResult r = vkCreateRenderPass(device_, &rp, nullptr, &renderPass_);
  if (r != VK_SUCCESS) {
    renderPass_ = VK_NULL_HANDLE;
    vkError("vkCreateRenderPass", r);
    return false;
  }
  VkImageView views[2] = {colour_.view, depth_.view};
  VkFramebufferCreateInfo fb = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
  fb.renderPass = renderPass_;
  fb.attachmentCount = 2;
  fb.pAttachments = views;
  fb.width = w;
  fb.height = h;
  fb.layers = 1;
  if ((r = vkCreateFramebuffer(device_, &fb, nullptr, &framebuffer_)) != VK_SUCCESS) {
    framebuffer_ = VK_NULL_HANDLE;
    vkError("vkCreateFramebuffer", r);
    return false;
  }
  targetFresh_ = true;
  VLOG("frame buffer %ux%u (RGBA8 + depth), drawn off-screen and scaled to the window at each flip", w, h);
  return true;
}

void VulkanDevice::destroyTarget() {
  if (!device_) return;
  destroyPipelines();  // they were made for this render pass
  if (framebuffer_) vkDestroyFramebuffer(device_, framebuffer_, nullptr);
  if (renderPass_) vkDestroyRenderPass(device_, renderPass_, nullptr);
  framebuffer_ = VK_NULL_HANDLE;
  renderPass_ = VK_NULL_HANDLE;
  destroyImage(colour_);
  destroyImage(depth_);
  targetFresh_ = false;
}

void VulkanDevice::closeWindow() {
  trace(9, nullptr);
  if (!windowOpen_) return;
  if (recording_) submitAndWait();  // finish what was drawn; nothing is presented
  recording_ = false;
  if (device_) vkDeviceWaitIdle(device_);
  completed(submitSerial_);
  destroyReadback();
  destroyTarget();
  destroySwapchain();
  if (fullscreen_) leaveBorderless();
  windowOpen_ = false;
  fullscreen_ = false;
  logSummary("closeWindow");
}

// ---------------------------------------------------------------------------------------------
// Memory

int VulkanDevice::findMemoryType(uint32_t bits, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred) const {
  for (int pass = 0; pass < 2; ++pass) {
    const VkMemoryPropertyFlags want = pass == 0 ? required | preferred : required;
    for (uint32_t i = 0; i < memory_.memoryTypeCount; ++i) {
      if ((bits & (1u << i)) && (memory_.memoryTypes[i].propertyFlags & want) == want) return static_cast<int>(i);
    }
  }
  return -1;
}

bool VulkanDevice::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, Buffer& out) {
  out = Buffer();
  VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bi.size = size;
  bi.usage = usage;
  bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  VkResult r = vkCreateBuffer(device_, &bi, nullptr, &out.buffer);
  if (r != VK_SUCCESS) {
    out.buffer = VK_NULL_HANDLE;
    vkError("vkCreateBuffer", r);
    return false;
  }
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(device_, out.buffer, &req);
  const int type = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                                  VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
  VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  ai.allocationSize = req.size;
  ai.memoryTypeIndex = static_cast<uint32_t>(type);
  void* mapped = nullptr;
  if (type < 0 || (r = vkAllocateMemory(device_, &ai, nullptr, &out.memory)) != VK_SUCCESS) {
    if (type >= 0) vkError("vkAllocateMemory (buffer)", r);
    out.memory = VK_NULL_HANDLE;
    destroyBuffer(out);
    return false;
  }
  vkBindBufferMemory(device_, out.buffer, out.memory, 0);
  if ((r = vkMapMemory(device_, out.memory, 0, VK_WHOLE_SIZE, 0, &mapped)) != VK_SUCCESS) {
    vkError("vkMapMemory", r);
    destroyBuffer(out);
    return false;
  }
  out.mapped = static_cast<unsigned char*>(mapped);
  out.size = size;
  out.coherent = (memory_.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
  return true;
}

void VulkanDevice::destroyBuffer(Buffer& b) {
  if (device_) {
    if (b.memory) {
      if (b.mapped) vkUnmapMemory(device_, b.memory);
      vkFreeMemory(device_, b.memory, nullptr);
    }
    if (b.buffer) vkDestroyBuffer(device_, b.buffer, nullptr);
  }
  b = Buffer();
}

bool VulkanDevice::createImage(uint32_t width, uint32_t height, uint32_t levels, VkFormat format, VkImageUsageFlags usage,
                               VkImageAspectFlags aspect, Image& out) {
  out = Image();
  VkImageCreateInfo ii = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ii.imageType = VK_IMAGE_TYPE_2D;
  ii.format = format;
  ii.extent = {width, height, 1};
  ii.mipLevels = levels;
  ii.arrayLayers = 1;
  ii.samples = VK_SAMPLE_COUNT_1_BIT;
  ii.tiling = VK_IMAGE_TILING_OPTIMAL;
  ii.usage = usage;
  ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  VkResult r = vkCreateImage(device_, &ii, nullptr, &out.image);
  if (r != VK_SUCCESS) {
    out.image = VK_NULL_HANDLE;
    vkError("vkCreateImage", r);
    return false;
  }
  VkMemoryRequirements req;
  vkGetImageMemoryRequirements(device_, out.image, &req);
  const int type = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
  VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  ai.allocationSize = req.size;
  ai.memoryTypeIndex = static_cast<uint32_t>(type);
  if (type < 0 || (r = vkAllocateMemory(device_, &ai, nullptr, &out.memory)) != VK_SUCCESS) {
    if (type >= 0) vkError("vkAllocateMemory (image)", r);
    out.memory = VK_NULL_HANDLE;
    destroyImage(out);
    return false;
  }
  vkBindImageMemory(device_, out.image, out.memory, 0);
  VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  vi.image = out.image;
  vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
  vi.format = format;
  vi.subresourceRange = {aspect, 0, levels, 0, 1};
  if ((r = vkCreateImageView(device_, &vi, nullptr, &out.view)) != VK_SUCCESS) {
    out.view = VK_NULL_HANDLE;
    vkError("vkCreateImageView", r);
    destroyImage(out);
    return false;
  }
  return true;
}

void VulkanDevice::destroyImage(Image& image) {
  if (device_) {
    if (image.view) vkDestroyImageView(device_, image.view, nullptr);
    if (image.image) vkDestroyImage(device_, image.image, nullptr);
    if (image.memory) vkFreeMemory(device_, image.memory, nullptr);
  }
  image = Image();
}

void* VulkanDevice::allocate(VkDeviceSize size, VkDeviceSize alignment, VkBuffer& buffer, VkDeviceSize& offset) {
  constexpr VkDeviceSize kChunk = 8u << 20;
  Ring& ring = frames_[frameIndex_].ring;
  for (;;) {
    if (ring.chunk < ring.chunks.size()) {
      Buffer& b = ring.chunks[ring.chunk];
      const VkDeviceSize at = alignUp(ring.offset, alignment);
      if (at + size <= b.size) {
        ring.offset = at + size;
        ring.used += size;
        buffer = b.buffer;
        offset = at;
        return b.mapped + at;
      }
      ++ring.chunk;
      ring.offset = 0;
      continue;
    }
    Buffer b;
    const VkDeviceSize want = std::max(kChunk, alignUp(size * 2, kChunk));
    if (!createBuffer(want, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, b)) {
      return nullptr;
    }
    ring.chunks.push_back(b);
    ring.chunk = ring.chunks.size() - 1;
    ring.offset = 0;
  }
}

void VulkanDevice::resetRing(Ring& ring) {
  // Keep the memory for the next frame, but give back what a level load's texture uploads grew it to.
  VkDeviceSize total = 0;
  for (const Buffer& b : ring.chunks) total += b.size;
  if (ring.chunks.size() > 1 && total > (64u << 20) && ring.used < (16u << 20)) {
    for (size_t i = 1; i < ring.chunks.size(); ++i) destroyBuffer(ring.chunks[i]);
    ring.chunks.resize(1);
  }
  ring.chunk = 0;
  ring.offset = 0;
  ring.used = 0;
}

// ---------------------------------------------------------------------------------------------
// Frames

bool VulkanDevice::beginRecording() {
  if (recording_) return true;
  if (!device_ || deviceLost_ || !pool_) return false;
  Frame& f = frames_[frameIndex_];
  const VkResult r = vkWaitForFences(device_, 1, &f.fence, VK_TRUE, kFenceTimeoutNs);
  if (r != VK_SUCCESS) {
    vkError("vkWaitForFences (frame)", r);
    return false;
  }
  completed(f.serial);
  resetRing(f.ring);
  for (VkDescriptorPool p : f.pools) vkResetDescriptorPool(device_, p, 0);
  f.pool = 0;
  boundSet_ = VK_NULL_HANDLE;
  f.uploadOpen = false;
  vkResetCommandBuffer(f.cmd, 0);
  VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(f.cmd, &begin);
  recording_ = true;
  inPass_ = false;
  resetDrawState();
  if (targetFresh_ && colour_.image) {
    // First use of a new target: defined contents (black, depth 1) and the layouts the pass expects.
    targetFresh_ = false;
    const VkImageAspectFlags depthAspect = depthAspects(depthFormat_);
    imageBarrier(f.cmd, colour_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                 VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    imageBarrier(f.cmd, depth_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                 VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, depthAspect);
    VkClearColorValue black = {};
    black.float32[3] = 1.0f;
    const VkImageSubresourceRange colourRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(f.cmd, colour_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &colourRange);
    const VkClearDepthStencilValue farthest = {1.0f, 0};
    const VkImageSubresourceRange depthRange = {depthAspect, 0, 1, 0, 1};
    vkCmdClearDepthStencilImage(f.cmd, depth_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &farthest, 1, &depthRange);
    imageBarrier(f.cmd, colour_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    imageBarrier(f.cmd, depth_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                 VK_ACCESS_TRANSFER_WRITE_BIT,
                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                 VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, depthAspect);
  }
  return true;
}

// Continues the same frame after submitAndWait: a fresh command buffer, but the ring buffer and the
// descriptor sets stay (the GPU is done with them, and later draws may still refer to them).
void VulkanDevice::resumeRecording() {
  Frame& f = frames_[frameIndex_];
  vkResetCommandBuffer(f.cmd, 0);
  VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(f.cmd, &begin);
  f.uploadOpen = false;
  recording_ = true;
  inPass_ = false;
  resetDrawState();
}

VkCommandBuffer VulkanDevice::uploadCommands() {
  Frame& f = frames_[frameIndex_];
  if (!f.uploadOpen) {
    vkResetCommandBuffer(f.upload, 0);
    VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(f.upload, &begin);
    f.uploadOpen = true;
  }
  return f.upload;
}

bool VulkanDevice::submit(bool, VkSemaphore wait, VkSemaphore signal) {
  Frame& f = frames_[frameIndex_];
  endPass();
  recording_ = false;
  VkCommandBuffer buffers[2];
  uint32_t count = 0;
  if (f.uploadOpen) {
    vkEndCommandBuffer(f.upload);
    buffers[count++] = f.upload;
    f.uploadOpen = false;
  }
  VkResult r = vkEndCommandBuffer(f.cmd);
  if (r != VK_SUCCESS) {
    vkError("vkEndCommandBuffer", r);
    return false;
  }
  buffers[count++] = f.cmd;
  for (const Buffer& b : f.ring.chunks) {
    if (b.coherent) continue;
    VkMappedMemoryRange range = {VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
    range.memory = b.memory;
    range.size = VK_WHOLE_SIZE;
    vkFlushMappedMemoryRanges(device_, 1, &range);
  }
  const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TRANSFER_BIT;  // the blit
  VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
  if (wait) {
    si.waitSemaphoreCount = 1;
    si.pWaitSemaphores = &wait;
    si.pWaitDstStageMask = &waitStage;
  }
  si.commandBufferCount = count;
  si.pCommandBuffers = buffers;
  if (signal) {
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores = &signal;
  }
  vkResetFences(device_, 1, &f.fence);
  r = vkQueueSubmit(queue_, 1, &si, f.fence);
  f.serial = ++submitSerial_;
  if (r != VK_SUCCESS) {
    vkError("vkQueueSubmit", r);
    // Leave the fence signalled so the next frame does not wait forever, and replace the acquire
    // semaphore if the failed submit was to consume it.
    vkQueueSubmit(queue_, 0, nullptr, f.fence);
    if (wait) {
      vkDeviceWaitIdle(device_);
      vkDestroySemaphore(device_, f.acquired, nullptr);
      VkSemaphoreCreateInfo sci = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
      vkCreateSemaphore(device_, &sci, nullptr, &f.acquired);
    }
    return false;
  }
  return true;
}

// Runs everything recorded so far and waits for it; the frame slot stays the same. Recording is
// left closed: call resumeRecording() to go on with the frame.
bool VulkanDevice::submitAndWait() {
  Frame& f = frames_[frameIndex_];
  if (!submit(false, VK_NULL_HANDLE, VK_NULL_HANDLE)) return false;
  const VkResult r = vkWaitForFences(device_, 1, &f.fence, VK_TRUE, kFenceTimeoutNs);
  if (r != VK_SUCCESS) {
    vkError("vkWaitForFences (wait)", r);
    return false;
  }
  completed(f.serial);
  return true;
}

void VulkanDevice::completed(uint64_t serial) {
  if (serial > completedSerial_) completedSerial_ = serial;
  size_t kept = 0;
  for (const Deferred& d : deferred_) {
    if (d.serial <= completedSerial_) {
      destroyTexture(d.texture);
    } else {
      deferred_[kept++] = d;
    }
  }
  deferred_.resize(kept);
}

bool VulkanDevice::acquireAndBlit(const Scissor* dst, const Scissor* src, K count) {
  if (!windowAlive() || IsIconic(hwnd_)) return false;  // closed or minimised: draw, but show nothing
  if (recreate_ || !swapchain_) {
    recreate_ = false;
    if (!createSwapchain() || !swapchain_) return false;
  }
  Frame& f = frames_[frameIndex_];
  VkResult r = VK_SUCCESS;
  for (int attempt = 0; attempt < 2; ++attempt) {
    r = vkAcquireNextImageKHR(device_, swapchain_, kAcquireTimeoutNs, f.acquired, VK_NULL_HANDLE, &imageIndex_);
    if (r != VK_ERROR_OUT_OF_DATE_KHR) break;
    if (!createSwapchain() || !swapchain_) return false;
  }
  if (r == VK_SUBOPTIMAL_KHR) {
    recreate_ = true;  // present this one, then rebuild
  } else if (r != VK_SUCCESS) {
    if (r == VK_ERROR_SURFACE_LOST_KHR) {
      destroySwapchain();
    } else if (r != VK_TIMEOUT && r != VK_NOT_READY) {
      vkError("vkAcquireNextImageKHR", r);
    }
    return false;
  }

  VkCommandBuffer cmd = f.cmd;
  VkImage image = images_[imageIndex_];
  imageBarrier(cmd, image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  VkClearColorValue black = {};
  black.float32[3] = 1.0f;
  const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdClearColorImage(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
  imageBarrier(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
               VK_PIPELINE_STAGE_TRANSFER_BIT);
  imageBarrier(cmd, colour_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
               VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  if (blitToSwapchain_) {
    // sr.dll passes window rectangles (client pixels) and buffer rectangles; fullscreen and the usual
    // windowed case are one pair covering both. The swapchain can differ from the client area (DPI
    // virtualisation), so window coordinates are scaled to it.
    RECT client = {};
    GetClientRect(hwnd_, &client);
    const double sx = client.right > 0 ? static_cast<double>(extent_.width) / client.right : 1.0;
    const double sy = client.bottom > 0 ? static_cast<double>(extent_.height) / client.bottom : 1.0;
    std::vector<VkImageBlit> blits;
    const bool whole = fullscreen_ || !dst || !src || count == 0;
    for (K i = 0; i < (whole ? 1 : count); ++i) {
      VkImageBlit b = {};
      b.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
      b.dstSubresource = b.srcSubresource;
      if (whole) {
        b.srcOffsets[1] = {static_cast<int32_t>(open_.width), static_cast<int32_t>(open_.height), 1};
        b.dstOffsets[1] = {static_cast<int32_t>(extent_.width), static_cast<int32_t>(extent_.height), 1};
      } else {
        auto clampTo = [](K v, uint32_t limit) { return static_cast<int32_t>(std::min<K>(v, limit)); };
        b.srcOffsets[0] = {clampTo(src[i].x0, open_.width), clampTo(src[i].y0, open_.height), 0};
        b.srcOffsets[1] = {clampTo(src[i].x1, open_.width), clampTo(src[i].y1, open_.height), 1};
        b.dstOffsets[0] = {clampTo(static_cast<K>(dst[i].x0 * sx + 0.5), extent_.width),
                           clampTo(static_cast<K>(dst[i].y0 * sy + 0.5), extent_.height), 0};
        b.dstOffsets[1] = {clampTo(static_cast<K>(dst[i].x1 * sx + 0.5), extent_.width),
                           clampTo(static_cast<K>(dst[i].y1 * sy + 0.5), extent_.height), 1};
        if (b.srcOffsets[1].x <= b.srcOffsets[0].x || b.srcOffsets[1].y <= b.srcOffsets[0].y ||
            b.dstOffsets[1].x <= b.dstOffsets[0].x || b.dstOffsets[1].y <= b.dstOffsets[0].y) {
          continue;
        }
      }
      blits.push_back(b);
    }
    if (!blits.empty()) {
      vkCmdBlitImage(cmd, colour_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     static_cast<uint32_t>(blits.size()), blits.data(), VK_FILTER_LINEAR);
    }
  }
  imageBarrier(cmd, colour_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
               VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
  imageBarrier(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT,
               0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
  return true;
}

void VulkanDevice::present() {
  const uint32_t image = imageIndex_;
  VkPresentInfoKHR pi = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
  pi.waitSemaphoreCount = 1;
  pi.pWaitSemaphores = &presentReady_[image];
  pi.swapchainCount = 1;
  pi.pSwapchains = &swapchain_;
  pi.pImageIndices = &image;
  const VkResult r = vkQueuePresentKHR(queue_, &pi);
  if (r == VK_SUBOPTIMAL_KHR || r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) {
    recreate_ = true;
  } else if (r != VK_SUCCESS) {
    vkError("vkQueuePresentKHR", r);
    recreate_ = true;
  }
  ++framesPresented_;
}

void VulkanDevice::beginFrame() {
  trace(10, nullptr);
  if (windowOpen_) beginRecording();
}

void VulkanDevice::endFrame() {
  trace(11, nullptr);
}

void VulkanDevice::flushFrame() {
  trace(12, nullptr);
}

void VulkanDevice::flipFrame(const Scissor* dst, const Scissor* src, K count) {
  if (trace(13, "%lu rectangle(s)", count) && dst && src && count) {
    VLOG("  window (%lu,%lu)-(%lu,%lu) <- buffer (%lu,%lu)-(%lu,%lu)", dst->x0, dst->y0, dst->x1, dst->y1, src->x0,
         src->y0, src->x1, src->y1);
  }
  if (!windowOpen_) return;
  if (!beginRecording()) {
    ++framesSkipped_;
    Sleep(10);
    return;
  }
  endPass();
  const bool shown = acquireAndBlit(dst, src, count);
  Frame& f = frames_[frameIndex_];
  const bool submitted = submit(true, shown ? f.acquired : VK_NULL_HANDLE, shown ? presentReady_[imageIndex_] : VK_NULL_HANDLE);
  if (submitted && shown) {
    present();
  } else {
    if (shown) recreate_ = true;  // the acquired image is lost with the failed submit
    ++framesSkipped_;
    if (!IsWindow(hwnd_) || IsIconic(hwnd_) || !swapchain_) Sleep(10);  // nothing to show: do not spin
  }
  frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;
  readValid_ = false;

  const ULONGLONG now = GetTickCount64();
  if (!lastStatsLog_) lastStatsLog_ = now;
  if (now - lastStatsLog_ >= kStatsIntervalMs) {
    lastStatsLog_ = now;
    VLOG("still running: %lu frames presented, %lu not shown, %lu draws, %lu triangles, %zu pipelines, %zu textures",
         framesPresented_, framesSkipped_, draws_, triangles_, pipelines_.size(), textures_.size());
  }
}

void VulkanDevice::setClearValues(const ClearValues* values) {
  if (!values) {
    trace(19, "null");
    return;
  }
  trace(19, "rgba %.3f %.3f %.3f %.3f, depth %.3f, stencil %lu", values->r, values->g, values->b, values->a,
        values->depth, values->stencil);
  clear_ = *values;
}

// ---------------------------------------------------------------------------------------------
// Frame buffer access (bufferOp). Reads copy the off-screen target (game buffer pixels) back once
// and serve spans from that copy until the next draw or clear. Writes are phase 4 (no-ops).

void VulkanDevice::destroyReadback() {
  destroyBuffer(readback_);
  readValid_ = false;
}

bool VulkanDevice::readBack() {
  if (readValid_) return true;
  if (!windowOpen_ || !colour_.image || !beginRecording()) return false;
  const VkDeviceSize pixels = static_cast<VkDeviceSize>(open_.width) * open_.height;
  const VkDeviceSize size = pixels * 8;  // RGBA8, then 4 bytes of depth (D16 uses 2)
  if (readback_.size < size) {
    destroyReadback();
    if (!createBuffer(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, readback_)) return false;
  }
  endPass();
  VkCommandBuffer cmd = frames_[frameIndex_].cmd;
  const VkImageAspectFlags depthAspect = depthAspects(depthFormat_);
  const VkAccessFlags depthAccess = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
  const VkPipelineStageFlags depthStages = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
  imageBarrier(cmd, colour_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
               VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  imageBarrier(cmd, depth_.image, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               depthAccess, VK_ACCESS_TRANSFER_READ_BIT, depthStages, VK_PIPELINE_STAGE_TRANSFER_BIT, depthAspect);
  VkBufferImageCopy copies[2] = {};
  copies[0].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  copies[0].imageExtent = {open_.width, open_.height, 1};
  copies[1] = copies[0];
  copies[1].bufferOffset = pixels * 4;
  copies[1].imageSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
  vkCmdCopyImageToBuffer(cmd, colour_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback_.buffer, 1, &copies[0]);
  vkCmdCopyImageToBuffer(cmd, depth_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback_.buffer, 1, &copies[1]);
  imageBarrier(cmd, colour_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
               VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
  imageBarrier(cmd, depth_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
               VK_ACCESS_TRANSFER_READ_BIT, depthAccess, VK_PIPELINE_STAGE_TRANSFER_BIT, depthStages, depthAspect);
  VkBufferMemoryBarrier host = {VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
  host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
  host.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  host.buffer = readback_.buffer;
  host.size = VK_WHOLE_SIZE;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1, &host, 0, nullptr);
  const bool ok = submitAndWait();
  resumeRecording();
  if (!ok) return false;
  if (!readback_.coherent) {
    VkMappedMemoryRange range = {VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
    range.memory = readback_.memory;
    range.size = VK_WHOLE_SIZE;
    vkInvalidateMappedMemoryRanges(device_, 1, &range);
  }
  readValid_ = true;
  return true;
}

Error VulkanDevice::bufferOp(const BufferCommand* command) {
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
    case 3: case 4: case 5: case 7: case 8: case 9:  // writes, fills, blended writes: phase 4
      return kOk;
    default:
      return kInvalidValue;
  }
  if (!command->data || !windowOpen_ || (command->buffer != 0 && command->buffer != 1)) return kInvalidValue;
  const bool vertical = command->op == 6;
  const uint64_t endX = static_cast<uint64_t>(command->x) + (vertical ? 1 : command->count);
  const uint64_t endY = static_cast<uint64_t>(command->y) + (vertical ? command->count : 1);
  if (endX > open_.width || endY > open_.height) return kInvalidValue;
  if (!readBack()) return kBufferLockFailed;
  const size_t pixels = static_cast<size_t>(open_.width) * open_.height;
  for (K i = 0; i < command->count; ++i) {
    const size_t x = command->x + (vertical ? 0 : i), y = command->y + (vertical ? i : 0);
    const size_t at = y * open_.width + x;
    if (command->buffer == 0) {
      unsigned long p;
      memcpy(&p, readback_.mapped + at * 4, 4);  // RGBA8 = getBufferPixelFormat
      static_cast<unsigned long*>(command->data)[i] = p;
    } else {
      float z;
      if (depthFormat_ == VK_FORMAT_D32_SFLOAT) {
        memcpy(&z, readback_.mapped + pixels * 4 + at * 4, 4);
      } else if (depthFormat_ == VK_FORMAT_D16_UNORM) {
        uint16_t v;
        memcpy(&v, readback_.mapped + pixels * 4 + at * 2, 2);
        z = v / 65535.0f;
      } else {
        uint32_t v;
        memcpy(&v, readback_.mapped + pixels * 4 + at * 4, 4);
        z = static_cast<float>(v & 0xffffff) / 16777215.0f;
      }
      static_cast<float*>(command->data)[i] = z;
    }
  }
  return kOk;
}

// ---------------------------------------------------------------------------------------------
// Remaining slots

void VulkanDevice::update(const Update* u) {
  if (!u) {
    trace(16, "null");
    return;
  }
  trace(16, "changed 0x%lx, swap interval %lu, gamma %.2f %.2f %.2f, anti-alias %lu", u->changed, u->swapInterval,
        u->gamma[0], u->gamma[1], u->gamma[2], u->antiAlias);
  if ((u->changed & 2) && u->swapInterval != swapInterval_) {
    swapInterval_ = u->swapInterval;
    warn("swap interval", "swap interval %lu requested; this driver always presents with FIFO (vsync) for now", swapInterval_);
  }
}

void VulkanDevice::fence() {
  trace(33, nullptr);  // the arrays are copied inside each draw call, so they are never read later
}

void VulkanDevice::preBindTexture(K stage, Texture* t) {
  trace(35, "stage %lu, %p", stage, static_cast<void*>(t));
}

}  // namespace srdd
