#include "vulkan_device.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "log.hpp"
#include "status.hpp"

namespace srdd {
namespace {

constexpr int kDetailedCalls = 3;  // calls logged per slot before only counting
constexpr uint64_t kAcquireTimeoutNs = 1'000'000'000ull;
constexpr uint64_t kFenceTimeoutNs = 5'000'000'000ull;
constexpr unsigned long kMaxLoggedVkErrors = 20;
constexpr K kDriverId = 16;  // e_driverID: DX7 2, GL 3; sr.dll only sorts devices by it
constexpr K kMaxTextureSize = 2048;  // srDD::Texture has 12 level pointers: 2048 down to 1

// Slots phase 1 implements; the rest are counted no-ops.
constexpr bool kImplemented[kSlotCount] = {
    true,  true,  true,  true,  true,  true,  false, false, true,  true,   // 0-9
    true,  true,  true,  true,  true,  true,  false, false, false, true,   // 10-19
    false, false, false, false, false, false, false, false, false, false,  // 20-29
    true,  true,  true,  false, true,  false, false, false, false, false,  // 30-39
    false, false, false,                                                   // 40-42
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

void imageBarrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags srcAccess,
                  VkAccessFlags dstAccess, VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage) {
  VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  b.srcAccessMask = srcAccess;
  b.dstAccessMask = dstAccess;
  b.oldLayout = from;
  b.newLayout = to;
  b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image;
  b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
}

bool readableFormat(VkFormat f) {
  return f == VK_FORMAT_B8G8R8A8_UNORM || f == VK_FORMAT_B8G8R8A8_SRGB || f == VK_FORMAT_R8G8B8A8_UNORM ||
         f == VK_FORMAT_R8G8B8A8_SRGB;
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

void VulkanDevice::logSummary() {
  if (summaryWritten_) return;
  summaryWritten_ = true;
  VLOG("call counts for this device (%lu frames presented, %lu skipped):", framesPresented_, framesSkipped_);
  for (int slot = 0; slot < kSlotCount; ++slot) {
    if (calls_[slot]) VLOG("  %2d %-22s %10lu%s", slot, kSlotNames[slot], calls_[slot], kImplemented[slot] ? "" : "  (no-op)");
  }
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
  logSummary();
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
  for (VulkanDevice* d = g_live; d; d = d->nextLive_) d->logSummary();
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
  info->depthBits = 32;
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
  trace(6, "%lu, %p, %lu", command, data, size);
}

int VulkanDevice::isBusy() {
  trace(7, nullptr);
  return 1;  // as GL and DX7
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
  if (!createInstance() || !createSurface(window) || !pickPhysicalDevice() || !createDevice()) {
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
  const float priority = 1.0f;
  VkDeviceQueueCreateInfo queue = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  queue.queueFamilyIndex = queueFamily_;
  queue.queueCount = 1;
  queue.pQueuePriorities = &priority;
  const char* extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
  VkDeviceCreateInfo ci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  ci.queueCreateInfoCount = 1;
  ci.pQueueCreateInfos = &queue;
  ci.enabledExtensionCount = 1;
  ci.ppEnabledExtensionNames = extensions;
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

  VkCommandPoolCreateInfo pool = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pool.queueFamilyIndex = queueFamily_;
  if ((r = vkCreateCommandPool(device_, &pool, nullptr, &pool_)) != VK_SUCCESS) {
    pool_ = VK_NULL_HANDLE;
    setStatus(kStatusFailed, "vkCreateCommandPool failed: %s", vk::resultName(r));
    return false;
  }
  for (Frame& f : frames_) {
    VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = pool_;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VkSemaphoreCreateInfo si = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    if (vkAllocateCommandBuffers(device_, &ai, &f.cmd) != VK_SUCCESS ||
        vkCreateFence(device_, &fi, nullptr, &f.fence) != VK_SUCCESS ||
        vkCreateSemaphore(device_, &si, nullptr, &f.acquired) != VK_SUCCESS) {
      setStatus(kStatusFailed, "could not create per-frame objects");
      VLOG("ERROR: could not create per-frame objects");
      return false;
    }
  }
  deviceLost_ = false;
  return true;
}

void VulkanDevice::destroyContext() {
  if (device_) {
    vkDeviceWaitIdle(device_);
    for (Frame& f : frames_) {
      if (f.fence) vkDestroyFence(device_, f.fence, nullptr);
      if (f.acquired) vkDestroySemaphore(device_, f.acquired, nullptr);
      f = {};  // command buffers go with the pool
    }
    if (pool_) vkDestroyCommandPool(device_, pool_, nullptr);
    vkDestroyDevice(device_, nullptr);
  }
  if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
  if (instance_) vkDestroyInstance(instance_, nullptr);
  pool_ = VK_NULL_HANDLE;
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
// Window and swapchain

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
  SetWindowLongW(hwnd_, GWL_STYLE, saved_.style);
  SetWindowLongW(hwnd_, GWL_EXSTYLE, saved_.exStyle);
  SetWindowPlacement(hwnd_, &saved_.placement);
  SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER);
}

Error VulkanDevice::openWindow(const OpenInfo* info, OpenResult* result) {
  trace(8, "%lux%lu, mode %ld", info ? info->width : 0, info ? info->height : 0, info ? info->modeIndex : 0);
  if (!info) return kInvalidValue;
  if (!device_) {
    VLOG("ERROR: openWindow without a context");
    return kNoContext;
  }
  if (windowOpen_) closeWindow();
  if (info->width == 0 || info->height == 0 || info->modeIndex < -1 ||
      (info->modeIndex >= 0 && static_cast<size_t>(info->modeIndex) >= modes_.size())) {
    VLOG("ERROR: openWindow: invalid size or mode index");
    return kInvalidValue;
  }
  open_ = *info;
  fullscreen_ = info->modeIndex >= 0;
  if (fullscreen_) enterBorderless();
  if (!createSwapchain()) {
    if (fullscreen_) leaveBorderless();
    return kWindowOpenFailed;
  }
  windowOpen_ = true;
  frameActive_ = false;
  recreate_ = false;
  readValid_ = false;
  if (result) result->backBuffers = 2;
  if (swapchain_) {
    setStatus(kStatusOk, "window open, swapchain %ux%u", extent_.width, extent_.height);
  } else {
    setStatus(kStatusNotPresentable, "window open, but it has no drawable area: frames are skipped");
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
    setStatus(kStatusNotPresentable, "swapchain images cannot be cleared (no TRANSFER_DST usage)");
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
  const bool readable = (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) && readableFormat(chosen.format);
  if (readable) usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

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
  canReadBack_ = readable;
  vkGetSwapchainImagesKHR(device_, swapchain_, &count, nullptr);
  images_.resize(count);
  vkGetSwapchainImagesKHR(device_, swapchain_, &count, images_.data());
  images_.resize(count);
  presentReady_.assign(count, VK_NULL_HANDLE);
  for (VkSemaphore& s : presentReady_) {
    VkSemaphoreCreateInfo si = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    vkCreateSemaphore(device_, &si, nullptr, &s);
  }
  VLOG("swapchain %ux%u, %u images, %s, FIFO, read-back %s (game buffer %lux%lu%s)", extent_.width, extent_.height,
       count, formatName(format_), canReadBack_ ? "yes" : "no", open_.width, open_.height,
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

bool VulkanDevice::recreateSwapchain() {
  recreate_ = false;
  readValid_ = false;
  return createSwapchain();
}

void VulkanDevice::closeWindow() {
  trace(9, nullptr);
  if (!windowOpen_) return;
  if (frameActive_) submitFrame();
  if (device_) vkDeviceWaitIdle(device_);
  destroyReadback();
  destroySwapchain();
  if (fullscreen_) leaveBorderless();
  windowOpen_ = false;
  fullscreen_ = false;
  frameActive_ = false;
}

// ---------------------------------------------------------------------------------------------
// Frames

bool VulkanDevice::ensureFrame() {
  if (frameActive_) return true;
  if (!windowOpen_ || deviceLost_) return false;
  if (recreate_ || !swapchain_) {
    if (!recreateSwapchain() || !swapchain_) return false;
  }
  Frame& f = frames_[frameIndex_];
  VkResult r = vkWaitForFences(device_, 1, &f.fence, VK_TRUE, kFenceTimeoutNs);
  if (r != VK_SUCCESS) {
    vkError("vkWaitForFences (frame)", r);
    return false;
  }
  for (int attempt = 0; attempt < 2; ++attempt) {
    r = vkAcquireNextImageKHR(device_, swapchain_, kAcquireTimeoutNs, f.acquired, VK_NULL_HANDLE, &imageIndex_);
    if (r != VK_ERROR_OUT_OF_DATE_KHR) break;
    if (!recreateSwapchain() || !swapchain_) return false;
  }
  if (r == VK_SUBOPTIMAL_KHR) {
    recreate_ = true;  // present this one, then rebuild
  } else if (r != VK_SUCCESS) {
    if (r != VK_TIMEOUT && r != VK_NOT_READY) vkError("vkAcquireNextImageKHR", r);
    return false;
  }
  vkResetCommandBuffer(f.cmd, 0);
  VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(f.cmd, &begin);
  // The acquire wait happens at the transfer stage, so the layout change is ordered after it.
  imageBarrier(f.cmd, images_[imageIndex_], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
               VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  frameActive_ = true;
  acquireWaited_ = false;
  colourCleared_ = false;
  readValid_ = false;
  return true;
}

void VulkanDevice::recordClear(float r, float g, float b, float a) {
  if (!ensureFrame()) return;
  VkCommandBuffer cmd = frames_[frameIndex_].cmd;
  VkImage image = images_[imageIndex_];
  if (colourCleared_) {
    imageBarrier(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                 VK_PIPELINE_STAGE_TRANSFER_BIT);
  }
  VkClearColorValue colour = {};
  colour.float32[0] = std::clamp(r, 0.0f, 1.0f);
  colour.float32[1] = std::clamp(g, 0.0f, 1.0f);
  colour.float32[2] = std::clamp(b, 0.0f, 1.0f);
  colour.float32[3] = std::clamp(a, 0.0f, 1.0f);
  const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdClearColorImage(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &colour, 1, &range);
  colourCleared_ = true;
  readValid_ = false;
}

bool VulkanDevice::submit(bool signalPresent) {
  Frame& f = frames_[frameIndex_];
  VkResult r = vkEndCommandBuffer(f.cmd);
  if (r != VK_SUCCESS) {
    vkError("vkEndCommandBuffer", r);
    return false;
  }
  const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
  VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
  if (!acquireWaited_) {
    si.waitSemaphoreCount = 1;
    si.pWaitSemaphores = &f.acquired;
    si.pWaitDstStageMask = &waitStage;
  }
  si.commandBufferCount = 1;
  si.pCommandBuffers = &f.cmd;
  if (signalPresent) {
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores = &presentReady_[imageIndex_];
  }
  vkResetFences(device_, 1, &f.fence);
  r = vkQueueSubmit(queue_, 1, &si, f.fence);
  if (r != VK_SUCCESS) {
    vkError("vkQueueSubmit", r);
    // Leave the fence signalled so the next frame does not wait forever, and replace the acquire
    // semaphore if the failed submit was to consume it.
    vkQueueSubmit(queue_, 0, nullptr, f.fence);
    if (!acquireWaited_) {
      vkDeviceWaitIdle(device_);
      vkDestroySemaphore(device_, f.acquired, nullptr);
      VkSemaphoreCreateInfo sci = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
      vkCreateSemaphore(device_, &sci, nullptr, &f.acquired);
    }
    return false;
  }
  acquireWaited_ = true;
  return true;
}

void VulkanDevice::submitFrame() {
  if (!frameActive_) return;
  Frame& f = frames_[frameIndex_];
  if (!colourCleared_) recordClear(0.0f, 0.0f, 0.0f, 1.0f);  // never show undefined contents
  imageBarrier(f.cmd, images_[imageIndex_], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
               VK_ACCESS_TRANSFER_WRITE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
  frameActive_ = false;
  const bool submitted = submit(true);
  const uint32_t image = imageIndex_;
  frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;
  if (!submitted) {
    // The image stays acquired and nothing will signal its semaphore: rebuild the swapchain.
    recreate_ = true;
    return;
  }
  VkPresentInfoKHR pi = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
  pi.waitSemaphoreCount = 1;
  pi.pWaitSemaphores = &presentReady_[image];
  pi.swapchainCount = 1;
  pi.pSwapchains = &swapchain_;
  pi.pImageIndices = &image;
  const VkResult r = vkQueuePresentKHR(queue_, &pi);
  if (r == VK_SUBOPTIMAL_KHR || r == VK_ERROR_OUT_OF_DATE_KHR) {
    recreate_ = true;
  } else if (r != VK_SUCCESS) {
    vkError("vkQueuePresentKHR", r);
    recreate_ = true;
  }
  ++framesPresented_;
}

void VulkanDevice::beginFrame() {
  trace(10, nullptr);
  ensureFrame();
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
  // Phase 1 presents the whole swapchain image; partial windowed flips come with the off-screen buffer.
  if (!ensureFrame()) {
    ++framesSkipped_;
    Sleep(15);  // minimised or not presentable: do not spin
    return;
  }
  submitFrame();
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

void VulkanDevice::clearBuffers(const BufferFlags* flags) {
  const K bits = flags ? flags->bits : 0;
  trace(14, "0x%lx", bits);
  // Phase 1 has no depth or stencil buffer; colour clears fill the whole image (no scissor yet).
  if (bits & 1) recordClear(clear_.r, clear_.g, clear_.b, clear_.a);
}

// ---------------------------------------------------------------------------------------------
// Frame buffer access (bufferOp). Reads are served from a copy of the current swapchain image, so
// screenshots and the harness can check what was drawn; writes are counted no-ops in phase 1.

int VulkanDevice::findMemoryType(uint32_t bits, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred) const {
  for (int pass = 0; pass < 2; ++pass) {
    const VkMemoryPropertyFlags want = pass == 0 ? required | preferred : required;
    for (uint32_t i = 0; i < memory_.memoryTypeCount; ++i) {
      if ((bits & (1u << i)) && (memory_.memoryTypes[i].propertyFlags & want) == want) return static_cast<int>(i);
    }
  }
  return -1;
}

void VulkanDevice::destroyReadback() {
  if (!device_) return;
  if (readMemory_) {
    if (readPointer_) vkUnmapMemory(device_, readMemory_);
    vkFreeMemory(device_, readMemory_, nullptr);
  }
  if (readBuffer_) vkDestroyBuffer(device_, readBuffer_, nullptr);
  readBuffer_ = VK_NULL_HANDLE;
  readMemory_ = VK_NULL_HANDLE;
  readPointer_ = nullptr;
  readSize_ = 0;
  readValid_ = false;
}

bool VulkanDevice::readBack() {
  if (readValid_) return true;
  if (!frameActive_ || !canReadBack_) return false;
  const VkDeviceSize size = static_cast<VkDeviceSize>(extent_.width) * extent_.height * 4;
  if (size > readSize_) {
    destroyReadback();
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult r = vkCreateBuffer(device_, &bi, nullptr, &readBuffer_);
    if (r != VK_SUCCESS) {
      readBuffer_ = VK_NULL_HANDLE;
      vkError("vkCreateBuffer (read-back)", r);
      return false;
    }
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device_, readBuffer_, &req);
    const int type = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    if (type < 0) {
      VLOG("ERROR: no host-visible memory for read-back");
      destroyReadback();
      return false;
    }
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = static_cast<uint32_t>(type);
    if ((r = vkAllocateMemory(device_, &ai, nullptr, &readMemory_)) != VK_SUCCESS) {
      readMemory_ = VK_NULL_HANDLE;
      vkError("vkAllocateMemory (read-back)", r);
      destroyReadback();
      return false;
    }
    vkBindBufferMemory(device_, readBuffer_, readMemory_, 0);
    if ((r = vkMapMemory(device_, readMemory_, 0, VK_WHOLE_SIZE, 0, &readPointer_)) != VK_SUCCESS) {
      readPointer_ = nullptr;
      vkError("vkMapMemory (read-back)", r);
      destroyReadback();
      return false;
    }
    readCoherent_ = (memory_.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
    readSize_ = size;
  }

  Frame& f = frames_[frameIndex_];
  VkImage image = images_[imageIndex_];
  imageBarrier(f.cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
               VK_PIPELINE_STAGE_TRANSFER_BIT);
  VkBufferImageCopy copy = {};
  copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  copy.imageExtent = {extent_.width, extent_.height, 1};
  vkCmdCopyImageToBuffer(f.cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readBuffer_, 1, &copy);
  imageBarrier(f.cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
               VK_PIPELINE_STAGE_TRANSFER_BIT);
  VkBufferMemoryBarrier host = {VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
  host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
  host.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  host.buffer = readBuffer_;
  host.size = VK_WHOLE_SIZE;
  vkCmdPipelineBarrier(f.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1, &host, 0,
                       nullptr);
  // Run what is recorded so far, wait, and carry on with the same frame in a fresh command buffer.
  if (!submit(false)) {
    frameActive_ = false;  // the image is lost for this frame; the next frame rebuilds
    recreate_ = true;
    return false;
  }
  const VkResult r = vkWaitForFences(device_, 1, &f.fence, VK_TRUE, kFenceTimeoutNs);
  VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkResetCommandBuffer(f.cmd, 0);
  vkBeginCommandBuffer(f.cmd, &begin);
  if (r != VK_SUCCESS) {
    vkError("vkWaitForFences (read-back)", r);
    return false;
  }
  if (!readCoherent_) {
    VkMappedMemoryRange range = {VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
    range.memory = readMemory_;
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
  trace(15, "buffer %lu, op %lu, (%lu,%lu), %lu", command->buffer, command->op, command->x, command->y, command->count);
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
  if (!command->data || !windowOpen_ || open_.width == 0 || open_.height == 0) return kInvalidValue;
  const bool vertical = command->op == 6;
  const K endX = command->x + (vertical ? 1 : command->count);
  const K endY = command->y + (vertical ? command->count : 1);
  if (endX > open_.width || endY > open_.height) return kInvalidValue;
  if (command->buffer == 1) {  // depth: there is none yet; report the clear depth
    float* out = static_cast<float*>(command->data);
    for (K i = 0; i < command->count; ++i) out[i] = static_cast<float>(clear_.depth);
    return kOk;
  }
  if (command->buffer != 0) return kInvalidValue;
  if (!readBack()) return kBufferLockFailed;
  const auto* pixels = static_cast<const unsigned char*>(readPointer_);
  const bool bgr = format_ == VK_FORMAT_B8G8R8A8_UNORM || format_ == VK_FORMAT_B8G8R8A8_SRGB;
  auto* out = static_cast<unsigned long*>(command->data);
  for (K i = 0; i < command->count; ++i) {
    // Game buffer coordinates, scaled to the swapchain image (they differ in fullscreen).
    const K bx = command->x + (vertical ? 0 : i), by = command->y + (vertical ? i : 0);
    const uint32_t ix = static_cast<uint32_t>((static_cast<uint64_t>(bx) * extent_.width) / open_.width);
    const uint32_t iy = static_cast<uint32_t>((static_cast<uint64_t>(by) * extent_.height) / open_.height);
    const unsigned char* p = pixels + (static_cast<size_t>(iy) * extent_.width + ix) * 4;
    const unsigned long r = bgr ? p[2] : p[0], g = p[1], b = bgr ? p[0] : p[2], a = p[3];
    out[i] = r | (g << 8) | (b << 16) | (a << 24);  // RGBA8, R in the low byte (getBufferPixelFormat)
  }
  return kOk;
}

// ---------------------------------------------------------------------------------------------
// Phase 2-4 slots: counted no-ops. Nothing keeps sr.dll's pointers (spec 7.3).

void VulkanDevice::update(const Update* u) {
  if (!u) {
    trace(16, "null");
    return;
  }
  trace(16, "changed 0x%lx, swap interval %lu, gamma %.2f %.2f %.2f, anti-alias %lu", u->changed, u->swapInterval,
        u->gamma[0], u->gamma[1], u->gamma[2], u->antiAlias);
  if ((u->changed & 2) && u->swapInterval != swapInterval_) {
    swapInterval_ = u->swapInterval;
    VLOG("swap interval %lu requested; phase 1 always presents with FIFO (vsync)", swapInterval_);
  }
}

void VulkanDevice::setScissor(const Scissor* s) {
  if (s) trace(17, "(%lu,%lu)-(%lu,%lu)", s->x0, s->y0, s->x1, s->y1); else trace(17, "null");
}

void VulkanDevice::setViewPort(const ViewPort* v) {
  if (v) trace(18, "%lu,%lu %lux%lu, depth %.3f-%.3f", v->x, v->y, v->width, v->height, v->nearZ, v->farZ);
  else trace(18, "null");
}

void VulkanDevice::setFogColor(const Vector4* c) {
  if (c) trace(20, "%.3f %.3f %.3f %.3f", c->x, c->y, c->z, c->w); else trace(20, "null");
}

void VulkanDevice::setShader(const Shader* s) {
  trace(21, "0x%08lx", s ? s->bits : 0);
}

void VulkanDevice::setTextureParameters(K stage, const TexParms* p) {
  trace(22, "stage %lu, modes 0x%lx", stage, p ? p->modes : 0);
}

void VulkanDevice::bindTexture(K stage, Texture* t) {
  if (t) trace(23, "stage %lu, %lux%lu, levels %lu-%lu, format %lu", stage, t->width, t->height, t->firstLevel, t->lastLevel, t->formatIndex);
  else trace(23, "stage %lu, null", stage);
}

void VulkanDevice::deleteTexture(Texture* t) {
  trace(24, "%p", static_cast<void*>(t));
  if (t) t->driverHandle = nullptr;
}

void VulkanDevice::texImage(Texture* t, K level) {
  trace(25, "%p, level %lu", static_cast<void*>(t), level);
}

void VulkanDevice::texSubImage(Texture* t, K level, K x0, K y0, K x1, K y1) {
  trace(26, "%p, level %lu, (%lu,%lu)-(%lu,%lu)", static_cast<void*>(t), level, x0, y0, x1, y1);
}

void VulkanDevice::setGlobalPalette(K* argb, K count) {
  trace(27, "%p, %lu colours", static_cast<void*>(argb), count);
}

void VulkanDevice::bindPalette(Palette* p) {
  trace(28, "%p, %lu colours", static_cast<void*>(p), p ? p->count : 0);
}

void VulkanDevice::deletePalette(Palette* p) {
  trace(29, "%p", static_cast<void*>(p));
  if (p) p->driverHandle = nullptr;
}

void VulkanDevice::fence() {
  trace(33, nullptr);  // phase 1 keeps no vertex data, so there is nothing to wait for
}

void VulkanDevice::preBindTexture(K stage, Texture* t) {
  trace(35, "stage %lu, %p", stage, static_cast<void*>(t));
}

void VulkanDevice::setPolygonMode(K mode) {
  trace(36, "%lu", mode);
}

void VulkanDevice::setCullMode(K mode) {
  trace(37, "%lu", mode);
}

void VulkanDevice::setProjectionMatrix(const Matrix4* m, K type) {
  if (m) trace(38, "type %lu, row 0 %.3f %.3f %.3f %.3f", type, m->m[0], m->m[1], m->m[2], m->m[3]);
  else trace(38, "null, type %lu", type);
}

void VulkanDevice::setVertexArrayInfo(const VertexArrayInfo* v) {
  if (v) trace(39, "mask 0x%lx, %lu vertices, clip 0x%lx", v->mask, v->vertexCount, v->clip);
  else trace(39, "null");
}

void VulkanDevice::drawElements(K primitive, K count, K indexType, const void* indices) {
  trace(40, "primitive %lu, %lu indices, type %lu, %p", primitive, count, indexType, indices);
}

void VulkanDevice::drawArrays(K primitive, J first, K count) {
  trace(41, "primitive %lu, first %ld, %lu", primitive, first, count);
}

void VulkanDevice::setPolygonOffset(J offset) {
  trace(42, "%ld", offset);
}

}  // namespace srdd
