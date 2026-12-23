#include "vulkan_backend.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "log.hpp"
#include "shaders.hpp"
#include "status.hpp"
#include "texture_rules.hpp"
#include "vk_util.hpp"

namespace srdd {
namespace {

constexpr uint64_t kAcquireTimeoutNs = 100'000'000ull;  // a frame that cannot get an image is not shown
constexpr uint64_t kFenceTimeoutNs = 5'000'000'000ull;
constexpr unsigned long kMaxLoggedVkErrors = 20;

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

const char* presentModeName(VkPresentModeKHR m) {
  switch (m) {
    case VK_PRESENT_MODE_IMMEDIATE_KHR: return "immediate";
    case VK_PRESENT_MODE_MAILBOX_KHR: return "mailbox";
    case VK_PRESENT_MODE_FIFO_KHR: return "fifo";
    case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "fifo-relaxed";
    default: return "other";
  }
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

}  // namespace

const BackendInfo kBackendInfo = {"Vulkan", "Generic Vulkan", 16, "1.40"};

std::unique_ptr<Backend> createBackend(Diagnostics& diagnostics) {
  return std::make_unique<VulkanBackend>(diagnostics);
}

std::string VulkanBackend::query(const std::string& key) const {
  if (key == "sampleCounts") return std::to_string(caps_.sampleCounts);
  if (key == "fillModeNonSolid") return fillModeNonSolid_ ? "1" : "0";
  if (key == "present") return swapchain_ ? presentModeName(presentMode_) : "none";
  if (key == "maxAnisotropy") return std::to_string(static_cast<int>(caps_.maxAnisotropy));
  if (key == "lastSampler") return lastSampler_ ? *lastSampler_ : std::string();
  if (key == "depthReadback") return samples_ > 1 ? (depthCopyPipeline_ ? "msaa-copy" : "none") : "direct";
  return std::string();
}

void VulkanBackend::vkError(const char* what, VkResult result) {
  if (result == VK_ERROR_DEVICE_LOST) deviceLost_ = true;
  if (++vkErrors_ <= kMaxLoggedVkErrors) {
    VLOG("ERROR: %s failed: %s (%d)%s", what, vk::resultName(result), static_cast<int>(result),
         vkErrors_ == kMaxLoggedVkErrors ? "  [further errors are not logged]" : "");
  }
}

VulkanBackend::~VulkanBackend() {
  if (instance_) destroyContext();
}

// ---------------------------------------------------------------------------------------------
// Context

bool VulkanBackend::createContext(HWND window) {
  if (instance_) destroyContext();
  std::string error;
  if (!vk::loadLoader(error)) {
    setStatus(kStatusNoLoader, "%s", error.c_str());
    VLOG("ERROR: %s", error.c_str());
    return false;
  }
  if (!createInstance() || !createSurface(window) || !pickPhysicalDevice() || !createDevice() || !createDeviceObjects()) {
    destroyContext();
    return false;
  }
  hwnd_ = window;
  return true;
}

bool VulkanBackend::createInstance() {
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

bool VulkanBackend::createSurface(HWND window) {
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

bool VulkanBackend::pickPhysicalDevice() {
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
  for (uint32_t i = 0; i < memory_.memoryTypeCount; ++i) {
    VSTEP("memory type %u: heap %u, flags 0x%x", i, memory_.memoryTypes[i].heapIndex, memory_.memoryTypes[i].propertyFlags);
  }
  char version[64];
  driverVersionString(properties_, version, sizeof(version));
  VLOG("using \"%s\", driver %s, queue family %u", properties_.deviceName, version, queueFamily_);
  return true;
}

bool VulkanBackend::createDevice() {
  VkPhysicalDeviceFeatures supported = {};
  vkGetPhysicalDeviceFeatures(physical_, &supported);
  VkPhysicalDeviceFeatures features = {};
  features.fillModeNonSolid = supported.fillModeNonSolid;  // setPolygonMode points / lines
  fillModeNonSolid_ = supported.fillModeNonSolid == VK_TRUE;
  features.samplerAnisotropy = supported.samplerAnisotropy;  // AnisotropicFiltering
  samplerAnisotropy_ = supported.samplerAnisotropy == VK_TRUE;

  uint32_t extensionCount = 0;
  vkEnumerateDeviceExtensionProperties(physical_, nullptr, &extensionCount, nullptr);
  std::vector<VkExtensionProperties> available(extensionCount);
  vkEnumerateDeviceExtensionProperties(physical_, nullptr, &extensionCount, available.data());
  available.resize(extensionCount);
  for (const VkExtensionProperties& e : available) {
    if (strstr(e.extensionName, "memory") || strstr(e.extensionName, "map")) VSTEP("device extension %s", e.extensionName);
  }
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
  caps_ = BackendCaps();
  caps_.maxImageDimension = properties_.limits.maxImageDimension2D;
  caps_.maxTextureSize = std::min<uint32_t>(properties_.limits.maxImageDimension2D, kMaxTextureSize);
  caps_.subPixelBits = properties_.limits.subPixelPrecisionBits;
  caps_.depthBits = depthFormat_ == VK_FORMAT_D16_UNORM ? 16
                    : (depthFormat_ == VK_FORMAT_X8_D24_UNORM_PACK32 || depthFormat_ == VK_FORMAT_D24_UNORM_S8_UINT) ? 24
                                                                                                               : 32;
  for (uint32_t i = 0; i < memory_.memoryHeapCount; ++i) {
    if (memory_.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) {
      caps_.localMemory = std::max<unsigned long long>(caps_.localMemory, memory_.memoryHeaps[i].size);
    }
  }
  caps_.vendorId = properties_.vendorID;
  caps_.deviceId = properties_.deviceID;
  caps_.driverVersionRaw = properties_.driverVersion;
  snprintf(caps_.deviceName, sizeof(caps_.deviceName), "%s", properties_.deviceName);
  driverVersionString(properties_, caps_.driverVersion, sizeof(caps_.driverVersion));
  caps_.fillModeNonSolid = fillModeNonSolid_;
  caps_.sampleCounts = properties_.limits.framebufferColorSampleCounts & properties_.limits.framebufferDepthSampleCounts;
  caps_.maxAnisotropy = samplerAnisotropy_ ? std::max(1.0f, properties_.limits.maxSamplerAnisotropy) : 1.0f;
  {
    VkFormatProperties fp = {};
    vkGetPhysicalDeviceFormatProperties(physical_, depthFormat_, &fp);
    depthSampled_ = (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0;
  }
  return true;
}

bool VulkanBackend::createDeviceObjects() {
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
  // One combined image sampler, for the MSAA depth copy (and the overlay font).
  VkDescriptorSetLayoutBinding single = {};
  single.binding = 0;
  single.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  single.descriptorCount = 1;
  single.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  VkDescriptorSetLayoutCreateInfo sli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  sli.bindingCount = 1;
  sli.pBindings = &single;
  VkPipelineLayoutCreateInfo spli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  spli.setLayoutCount = 1;
  spli.pSetLayouts = &singleSetLayout_;
  VkSamplerCreateInfo nearest = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  nearest.magFilter = nearest.minFilter = VK_FILTER_NEAREST;
  nearest.addressModeU = nearest.addressModeV = nearest.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  if (!module(shaders::fullscreen(), fullscreenShader_) || !module(shaders::depthCopy(), depthCopyShader_) ||
      vkCreateDescriptorSetLayout(device_, &sli, nullptr, &singleSetLayout_) != VK_SUCCESS ||
      vkCreatePipelineLayout(device_, &spli, nullptr, &singlePipelineLayout_) != VK_SUCCESS ||
      vkCreateSampler(device_, &nearest, nullptr, &nearestSampler_) != VK_SUCCESS) {
    setStatus(kStatusFailed, "could not create the helper pipelines");
    VLOG("ERROR: could not create the helper shaders, layouts or sampler");
    return false;
  }
  if (!createOverlayDevice()) {
    setStatus(kStatusFailed, "could not create the overlay pipeline layout");
    VLOG("ERROR: could not create the overlay shaders or layout");
    return false;
  }
  if (!createDefaultTexture()) {
    setStatus(kStatusFailed, "could not create the default texture");
    VLOG("ERROR: could not create the default texture");
    return false;
  }
  return true;
}

void VulkanBackend::destroyDeviceObjects() {
  if (!device_) return;
  vkDeviceWaitIdle(device_);
  recording_ = false;
  inPass_ = false;
  completed(submitSerial_);
  destroyOverlayDevice();
  const std::vector<TextureObject*> all(textures_.begin(), textures_.end());  // destroyTexture erases from the set
  for (TextureObject* t : all) destroyTextureNow(t);
  textures_.clear();
  deferred_.clear();
  white_ = nullptr;
  for (auto& [modes, s] : samplers_) vkDestroySampler(device_, s, nullptr);
  samplers_.clear();
  samplerInfo_.clear();
  lastSampler_ = nullptr;
  destroyPipelines();
  destroyReadback();
  if (pipelineCache_) vkDestroyPipelineCache(device_, pipelineCache_, nullptr);
  if (pipelineLayout_) vkDestroyPipelineLayout(device_, pipelineLayout_, nullptr);
  if (setLayout_) vkDestroyDescriptorSetLayout(device_, setLayout_, nullptr);
  if (nearestSampler_) vkDestroySampler(device_, nearestSampler_, nullptr);
  if (singlePipelineLayout_) vkDestroyPipelineLayout(device_, singlePipelineLayout_, nullptr);
  if (singleSetLayout_) vkDestroyDescriptorSetLayout(device_, singleSetLayout_, nullptr);
  if (fullscreenShader_) vkDestroyShaderModule(device_, fullscreenShader_, nullptr);
  if (depthCopyShader_) vkDestroyShaderModule(device_, depthCopyShader_, nullptr);
  nearestSampler_ = VK_NULL_HANDLE;
  singlePipelineLayout_ = VK_NULL_HANDLE;
  singleSetLayout_ = VK_NULL_HANDLE;
  fullscreenShader_ = depthCopyShader_ = VK_NULL_HANDLE;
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

void VulkanBackend::destroyContext() {
  if (windowOpen_) closeWindow();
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
  caps_ = BackendCaps();
  hwnd_ = nullptr;
}

// ---------------------------------------------------------------------------------------------
// Window, swapchain and the off-screen target

bool VulkanBackend::windowAlive() {
  if (IsWindow(hwnd_)) return true;
  if (!windowGoneLogged_) {
    windowGoneLogged_ = true;
    VLOG("the game window was destroyed: frames are no longer presented");
  }
  return false;
}

bool VulkanBackend::openWindow(const WindowParams& params) {
  if (windowOpen_) closeWindow();
  hwnd_ = params.hwnd;
  width_ = params.width;
  height_ = params.height;
  fullscreen_ = params.fullscreen;
  windowGoneLogged_ = false;
  samples_ = std::max<uint32_t>(params.samples, 1);
  wantedMode_ = params.present;
  if (!createTarget() || !createSwapchain()) {
    destroyTarget();
    destroySwapchain();
    return false;
  }
  windowOpen_ = true;
  recreate_ = false;
  resetDrawState();
  if (swapchain_) {
    setStatus(kStatusOk, "window open, swapchain %ux%u", extent_.width, extent_.height);
  } else {
    setStatus(kStatusNotPresentable, "window open, but it has no drawable area: frames are not shown");
  }
  return true;
}

bool VulkanBackend::createSwapchain() {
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
  if (caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;  // overlay
  if (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;  // capture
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
  ci.presentMode = chooseMode();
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
  swapCopySource_ = (usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
  vkGetSwapchainImagesKHR(device_, swapchain_, &count, nullptr);
  images_.resize(count);
  vkGetSwapchainImagesKHR(device_, swapchain_, &count, images_.data());
  images_.resize(count);
  presentReady_.assign(count, VK_NULL_HANDLE);
  for (VkSemaphore& s : presentReady_) {
    VkSemaphoreCreateInfo si = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    vkCreateSemaphore(device_, &si, nullptr, &s);
  }
  if (!(usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) || !createOverlayTargets()) {
    destroyOverlayTargets();
    VLOG("WARNING: no overlay on this swapchain (the images cannot be drawn into)");
  }
  VLOG("swapchain %ux%u, %u images, %s, %s%s (game buffer %lux%lu%s)", extent_.width, extent_.height, count,
       formatName(format_), presentModeName(presentMode_), blitToSwapchain_ ? "" : ", NO BLIT SUPPORT: frames are not shown",
       width_, height_, fullscreen_ ? ", fullscreen" : ", windowed");
  return true;
}

void VulkanBackend::destroySwapchain() {
  if (!device_) return;
  if (swapchain_ || !presentReady_.empty()) vkDeviceWaitIdle(device_);
  for (VkSemaphore s : presentReady_) {
    if (s) vkDestroySemaphore(device_, s, nullptr);
  }
  presentReady_.clear();
  destroyOverlayTargets();
  images_.clear();
  if (swapchain_) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
  swapchain_ = VK_NULL_HANDLE;
  extent_ = {};
}

bool VulkanBackend::createTarget() {
  const uint32_t w = width_, h = height_;
  const bool ms = samples_ > 1;
  const auto sampleBits = static_cast<VkSampleCountFlagBits>(samples_);
  // colour_ is always the single-sample image the flip and the read-back use. With MSAA the pass draws
  // into msColour_ and resolves into colour_ each time it ends.
  bool ok = createImage(w, h, 1, VK_FORMAT_R8G8B8A8_UNORM,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                            VK_IMAGE_USAGE_SAMPLED_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, colour_);
  if (ok && ms) {
    ok = createImage(w, h, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                     VK_IMAGE_ASPECT_COLOR_BIT, msColour_, sampleBits);
  }
  if (ok) {
    VkImageUsageFlags depthUsage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    depthUsage |= ms ? (depthSampled_ ? VK_IMAGE_USAGE_SAMPLED_BIT : 0) : VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    ok = createImage(w, h, 1, depthFormat_, depthUsage, depthAspects(depthFormat_), depth_, sampleBits);
  }
  if (!ok) {
    setStatus(kStatusFailed, "could not create the %ux%u frame buffer", w, h);
    VLOG("ERROR: could not create the %ux%u off-screen target (%ux)", w, h, samples_);
    return false;
  }
  VkAttachmentDescription attachments[3] = {};
  attachments[0].format = VK_FORMAT_R8G8B8A8_UNORM;
  attachments[0].samples = sampleBits;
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
  attachments[2] = attachments[0];  // the resolve target (MSAA only): written whole at the end of the pass
  attachments[2].samples = VK_SAMPLE_COUNT_1_BIT;
  attachments[2].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  VkAttachmentReference colourRef = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkAttachmentReference depthRef = {1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
  VkAttachmentReference resolveRef = {2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription subpass = {};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &colourRef;
  subpass.pResolveAttachments = ms ? &resolveRef : nullptr;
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
  deps[0].srcStageMask = attachmentStages | VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
  deps[0].dstStageMask = attachmentStages;
  deps[0].srcAccessMask = attachmentAccess | VK_ACCESS_TRANSFER_WRITE_BIT;
  deps[0].dstAccessMask = attachmentAccess;
  deps[1].srcSubpass = 0;
  deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
  deps[1].srcStageMask = attachmentStages;
  deps[1].dstStageMask = attachmentStages | VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
  deps[1].srcAccessMask = attachmentAccess;
  deps[1].dstAccessMask = attachmentAccess | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
  VkRenderPassCreateInfo rp = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  rp.attachmentCount = ms ? 3 : 2;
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
  VkImageView views[3] = {ms ? msColour_.view : colour_.view, depth_.view, colour_.view};
  VkFramebufferCreateInfo fb = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
  fb.renderPass = renderPass_;
  fb.attachmentCount = ms ? 3 : 2;
  fb.pAttachments = views;
  fb.width = w;
  fb.height = h;
  fb.layers = 1;
  if ((r = vkCreateFramebuffer(device_, &fb, nullptr, &framebuffer_)) != VK_SUCCESS) {
    framebuffer_ = VK_NULL_HANDLE;
    vkError("vkCreateFramebuffer", r);
    return false;
  }
  if (ms && depthSampled_ && !createDepthCopy()) {
    VLOG("WARNING: MSAA depth read-back unavailable (bufferOp depth reads return the far plane)");
    destroyDepthCopy();
  }
  targetFresh_ = true;
  if (ms) {
    VLOG("frame buffer %ux%u (RGBA8 + depth, %ux MSAA resolved to RGBA8), drawn off-screen and scaled to the window at each flip",
         w, h, samples_);
  } else {
    VLOG("frame buffer %ux%u (RGBA8 + depth), drawn off-screen and scaled to the window at each flip", w, h);
  }
  return true;
}

// MSAA depth read-back: a depth image with several samples cannot be copied to a buffer, so a full-screen
// pass writes sample 0 of each pixel into a single-sample R32F image, which is copied instead.
bool VulkanBackend::createDepthCopy() {
  const uint32_t w = width_, h = height_;
  if (!createImage(w, h, 1, VK_FORMAT_R32_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT, depthCopy_)) {
    return false;
  }
  VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  vi.image = depth_.image;
  vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
  vi.format = depthFormat_;
  vi.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};  // sampling reads one aspect
  if (vkCreateImageView(device_, &vi, nullptr, &depthSampleView_) != VK_SUCCESS) {
    depthSampleView_ = VK_NULL_HANDLE;
    return false;
  }
  VkAttachmentDescription a = {};
  a.format = VK_FORMAT_R32_SFLOAT;
  a.samples = VK_SAMPLE_COUNT_1_BIT;
  a.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  a.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  a.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription subpass = {};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &ref;
  VkSubpassDependency deps[2] = {};
  deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
  deps[0].dstSubpass = 0;
  deps[0].srcStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
  deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  deps[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  deps[1].srcSubpass = 0;
  deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
  deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  deps[1].dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
  deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  deps[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  VkRenderPassCreateInfo rp = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  rp.attachmentCount = 1;
  rp.pAttachments = &a;
  rp.subpassCount = 1;
  rp.pSubpasses = &subpass;
  rp.dependencyCount = 2;
  rp.pDependencies = deps;
  if (vkCreateRenderPass(device_, &rp, nullptr, &depthCopyPass_) != VK_SUCCESS) {
    depthCopyPass_ = VK_NULL_HANDLE;
    return false;
  }
  VkFramebufferCreateInfo fb = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
  fb.renderPass = depthCopyPass_;
  fb.attachmentCount = 1;
  fb.pAttachments = &depthCopy_.view;
  fb.width = w;
  fb.height = h;
  fb.layers = 1;
  if (vkCreateFramebuffer(device_, &fb, nullptr, &depthCopyFramebuffer_) != VK_SUCCESS) {
    depthCopyFramebuffer_ = VK_NULL_HANDLE;
    return false;
  }
  VkDescriptorPoolSize size = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
  VkDescriptorPoolCreateInfo pi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pi.maxSets = 1;
  pi.poolSizeCount = 1;
  pi.pPoolSizes = &size;
  if (vkCreateDescriptorPool(device_, &pi, nullptr, &depthCopyPool_) != VK_SUCCESS) {
    depthCopyPool_ = VK_NULL_HANDLE;
    return false;
  }
  VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  ai.descriptorPool = depthCopyPool_;
  ai.descriptorSetCount = 1;
  ai.pSetLayouts = &singleSetLayout_;
  if (vkAllocateDescriptorSets(device_, &ai, &depthCopySet_) != VK_SUCCESS) return false;
  VkDescriptorImageInfo image = {nearestSampler_, depthSampleView_, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
  VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  write.dstSet = depthCopySet_;
  write.descriptorCount = 1;
  write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  write.pImageInfo = &image;
  vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);

  VkPipelineShaderStageCreateInfo stages[2] = {};
  stages[0].sType = stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = fullscreenShader_;
  stages[0].pName = "main";
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = depthCopyShader_;
  stages[1].pName = "main";
  VkPipelineVertexInputStateCreateInfo input = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo assembly = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  const VkViewport viewport = {0, 0, static_cast<float>(w), static_cast<float>(h), 0, 1};
  const VkRect2D scissor = {{0, 0}, {w, h}};
  VkPipelineViewportStateCreateInfo viewportState = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  viewportState.viewportCount = 1;
  viewportState.pViewports = &viewport;
  viewportState.scissorCount = 1;
  viewportState.pScissors = &scissor;
  VkPipelineRasterizationStateCreateInfo raster = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  raster.cullMode = VK_CULL_MODE_NONE;
  raster.lineWidth = 1.0f;
  VkPipelineMultisampleStateCreateInfo multisample = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineColorBlendAttachmentState blend = {};
  blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT;
  VkPipelineColorBlendStateCreateInfo blendState = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  blendState.attachmentCount = 1;
  blendState.pAttachments = &blend;
  VkGraphicsPipelineCreateInfo ci = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  ci.stageCount = 2;
  ci.pStages = stages;
  ci.pVertexInputState = &input;
  ci.pInputAssemblyState = &assembly;
  ci.pViewportState = &viewportState;
  ci.pRasterizationState = &raster;
  ci.pMultisampleState = &multisample;
  ci.pColorBlendState = &blendState;
  ci.layout = singlePipelineLayout_;
  ci.renderPass = depthCopyPass_;
  if (vkCreateGraphicsPipelines(device_, pipelineCache_, 1, &ci, nullptr, &depthCopyPipeline_) != VK_SUCCESS) {
    depthCopyPipeline_ = VK_NULL_HANDLE;
    return false;
  }
  return true;
}

void VulkanBackend::destroyDepthCopy() {
  if (!device_) return;
  if (depthCopyPipeline_) vkDestroyPipeline(device_, depthCopyPipeline_, nullptr);
  if (depthCopyPool_) vkDestroyDescriptorPool(device_, depthCopyPool_, nullptr);
  if (depthCopyFramebuffer_) vkDestroyFramebuffer(device_, depthCopyFramebuffer_, nullptr);
  if (depthCopyPass_) vkDestroyRenderPass(device_, depthCopyPass_, nullptr);
  if (depthSampleView_) vkDestroyImageView(device_, depthSampleView_, nullptr);
  depthCopyPipeline_ = VK_NULL_HANDLE;
  depthCopyPool_ = VK_NULL_HANDLE;
  depthCopySet_ = VK_NULL_HANDLE;
  depthCopyFramebuffer_ = VK_NULL_HANDLE;
  depthCopyPass_ = VK_NULL_HANDLE;
  depthSampleView_ = VK_NULL_HANDLE;
  destroyImage(depthCopy_);
}

void VulkanBackend::destroyTarget() {
  if (!device_) return;
  destroyPipelines();  // they were made for this render pass
  destroyDepthCopy();
  if (framebuffer_) vkDestroyFramebuffer(device_, framebuffer_, nullptr);
  if (renderPass_) vkDestroyRenderPass(device_, renderPass_, nullptr);
  framebuffer_ = VK_NULL_HANDLE;
  renderPass_ = VK_NULL_HANDLE;
  destroyImage(colour_);
  gammaView_ = VK_NULL_HANDLE;  // a new view may get the same handle
  destroyImage(msColour_);
  destroyImage(depth_);
  targetFresh_ = false;
}

void VulkanBackend::closeWindow() {
  if (!windowOpen_) return;
  if (recording_) submitAndWait();  // finish what was drawn; nothing is presented
  recording_ = false;
  if (device_) vkDeviceWaitIdle(device_);
  completed(submitSerial_);
  destroyReadback();
  destroyTarget();
  destroySwapchain();
  windowOpen_ = false;
  fullscreen_ = false;
}

// ---------------------------------------------------------------------------------------------
// Memory

int VulkanBackend::findMemoryType(uint32_t bits, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred) const {
  for (int pass = 0; pass < 2; ++pass) {
    const VkMemoryPropertyFlags want = pass == 0 ? required | preferred : required;
    for (uint32_t i = 0; i < memory_.memoryTypeCount; ++i) {
      if ((bits & (1u << i)) && (memory_.memoryTypes[i].propertyFlags & want) == want) return static_cast<int>(i);
    }
  }
  return -1;
}

bool VulkanBackend::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, Buffer& out) {
  out = Buffer();
  VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bi.size = size;
  bi.usage = usage;
  bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  VSLOW("createBuffer (vkCreateBuffer + vkAllocateMemory + vkMapMemory)");
  VSTEP("createBuffer %llu bytes: vkCreateBuffer", static_cast<unsigned long long>(size));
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
  VSTEP("createBuffer: vkBindBufferMemory + vkMapMemory (memory type %d)", type);
  vkBindBufferMemory(device_, out.buffer, out.memory, 0);
  if ((r = vkMapMemory(device_, out.memory, 0, VK_WHOLE_SIZE, 0, &mapped)) != VK_SUCCESS) {
    vkError("vkMapMemory", r);
    destroyBuffer(out);
    return false;
  }
  out.mapped = static_cast<unsigned char*>(mapped);
  out.size = size;
  // Touch every page once, here, where a stall is easy to place in the log (on the Mac under Wine the
  // first write past the first page of a mapped buffer stalled at the game's first texture upload).
  VSTEP("createBuffer: mapped at %p, touching %llu bytes", mapped, static_cast<unsigned long long>(size));
  for (VkDeviceSize at = 0; at < size; at += 4096) {
    if (at == 4096 || at == 65536 || at == (1u << 20)) VSTEP("createBuffer: touching page at +0x%llx", static_cast<unsigned long long>(at));
    static_cast<volatile unsigned char*>(mapped)[at] = 0;
  }
  VSTEP("createBuffer: all pages touched");
  out.coherent = (memory_.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
  return true;
}

void VulkanBackend::destroyBuffer(Buffer& b) {
  if (device_) {
    if (b.memory) {
      if (b.mapped) vkUnmapMemory(device_, b.memory);
      vkFreeMemory(device_, b.memory, nullptr);
    }
    if (b.buffer) vkDestroyBuffer(device_, b.buffer, nullptr);
  }
  b = Buffer();
}

bool VulkanBackend::createImage(uint32_t width, uint32_t height, uint32_t levels, VkFormat format, VkImageUsageFlags usage,
                                VkImageAspectFlags aspect, Image& out, VkSampleCountFlagBits samples) {
  out = Image();
  VkImageCreateInfo ii = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ii.imageType = VK_IMAGE_TYPE_2D;
  ii.format = format;
  ii.extent = {width, height, 1};
  ii.mipLevels = levels;
  ii.arrayLayers = 1;
  ii.samples = samples;
  ii.tiling = VK_IMAGE_TILING_OPTIMAL;
  ii.usage = usage;
  ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  VkResult r;
  {
    VSLOW("vkCreateImage");
    VSTEP("vkCreateImage %ux%u, %u level(s), format %d", width, height, levels, static_cast<int>(format));
    r = vkCreateImage(device_, &ii, nullptr, &out.image);
  }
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
  if (type >= 0) {
    VSLOW("vkAllocateMemory (image)");
    VSTEP("vkAllocateMemory (image) %llu bytes, memory type %d", static_cast<unsigned long long>(req.size), type);
    r = vkAllocateMemory(device_, &ai, nullptr, &out.memory);
  }
  if (type < 0 || r != VK_SUCCESS) {
    if (type >= 0) vkError("vkAllocateMemory (image)", r);
    out.memory = VK_NULL_HANDLE;
    destroyImage(out);
    return false;
  }
  VSTEP("vkBindImageMemory + vkCreateImageView");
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

void VulkanBackend::destroyImage(Image& image) {
  if (device_) {
    if (image.view) vkDestroyImageView(device_, image.view, nullptr);
    if (image.image) vkDestroyImage(device_, image.image, nullptr);
    if (image.memory) vkFreeMemory(device_, image.memory, nullptr);
  }
  image = Image();
}

void* VulkanBackend::allocate(VkDeviceSize size, VkDeviceSize alignment, VkBuffer& buffer, VkDeviceSize& offset) {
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

void VulkanBackend::resetRing(Ring& ring) {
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

bool VulkanBackend::beginRecording() {
  if (recording_) return true;
  if (!device_ || deviceLost_ || !pool_) return false;
  Frame& f = frames_[frameIndex_];
  VkResult r;
  {
    VSLOW("vkWaitForFences (frame)");
    VSTEP("beginRecording: vkWaitForFences (frame %u)", frameIndex_);
    r = vkWaitForFences(device_, 1, &f.fence, VK_TRUE, kFenceTimeoutNs);
  }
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
  VSTEP("beginRecording: vkResetCommandBuffer + vkBeginCommandBuffer");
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
    if (msColour_.image) {
      imageBarrier(f.cmd, msColour_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
      vkCmdClearColorImage(f.cmd, msColour_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &colourRange);
      imageBarrier(f.cmd, msColour_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    }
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

void VulkanBackend::resumeRecording() {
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

VkCommandBuffer VulkanBackend::uploadCommands() {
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

bool VulkanBackend::submit(VkSemaphore wait, VkSemaphore signal) {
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
  {
    VSLOW("vkQueueSubmit");
    VSTEP("vkQueueSubmit");
    r = vkQueueSubmit(queue_, 1, &si, f.fence);
  }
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

bool VulkanBackend::submitAndWait() {
  Frame& f = frames_[frameIndex_];
  if (!submit(VK_NULL_HANDLE, VK_NULL_HANDLE)) return false;
  VSLOW("submitAndWait (fence)");
  VSTEP("submitAndWait: vkWaitForFences");
  const VkResult r = vkWaitForFences(device_, 1, &f.fence, VK_TRUE, kFenceTimeoutNs);
  if (r != VK_SUCCESS) {
    vkError("vkWaitForFences (wait)", r);
    return false;
  }
  completed(f.serial);
  return true;
}

void VulkanBackend::completed(uint64_t serial) {
  if (serial > completedSerial_) completedSerial_ = serial;
  size_t kept = 0;
  for (const Deferred& d : deferred_) {
    if (d.serial <= completedSerial_) {
      destroyTextureNow(d.texture);
    } else {
      deferred_[kept++] = d;
    }
  }
  deferred_.resize(kept);
}

bool VulkanBackend::acquireAndBlit(const Scissor* dst, const Scissor* src, K count) {
  if (!windowAlive() || IsIconic(hwnd_)) return false;  // closed or minimised: draw, but show nothing
  if (recreate_ || !swapchain_) {
    recreate_ = false;
    if (!createSwapchain() || !swapchain_) return false;
  }
  Frame& f = frames_[frameIndex_];
  VkResult r = VK_SUCCESS;
  for (int attempt = 0; attempt < 2; ++attempt) {
    VSLOW("vkAcquireNextImageKHR");
    VSTEP("vkAcquireNextImageKHR");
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
  const bool corrected = gammaReady();  // drawn with the overlay's pass instead of blitted
  const VkImageLayout readLayout = corrected ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  const VkAccessFlags readAccess = corrected ? VK_ACCESS_SHADER_READ_BIT : VK_ACCESS_TRANSFER_READ_BIT;
  const VkPipelineStageFlags readStage = corrected ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT;
  imageBarrier(cmd, colour_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, readLayout, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
               readAccess, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, readStage);
  gammaBlits_.clear();
  if (blitToSwapchain_ || corrected) {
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
        b.srcOffsets[1] = {static_cast<int32_t>(width_), static_cast<int32_t>(height_), 1};
        b.dstOffsets[1] = {static_cast<int32_t>(extent_.width), static_cast<int32_t>(extent_.height), 1};
      } else {
        auto clampTo = [](K v, uint32_t limit) { return static_cast<int32_t>(std::min<K>(v, limit)); };
        b.srcOffsets[0] = {clampTo(src[i].x0, width_), clampTo(src[i].y0, height_), 0};
        b.srcOffsets[1] = {clampTo(src[i].x1, width_), clampTo(src[i].y1, height_), 1};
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
    if (corrected) {
      gammaBlits_ = blits;
    } else if (!blits.empty()) {
      vkCmdBlitImage(cmd, colour_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     static_cast<uint32_t>(blits.size()), blits.data(), VK_FILTER_LINEAR);
    }
  }
  if (!recordOverlay(cmd)) {
    imageBarrier(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT,
                 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
  }
  imageBarrier(cmd, colour_.image, readLayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, readAccess,
               VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, readStage,
               VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
  recordCapture(cmd);
  return true;
}

void VulkanBackend::presentImage() {
  const uint32_t image = imageIndex_;
  VkPresentInfoKHR pi = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
  pi.waitSemaphoreCount = 1;
  pi.pWaitSemaphores = &presentReady_[image];
  pi.swapchainCount = 1;
  pi.pSwapchains = &swapchain_;
  pi.pImageIndices = &image;
  VkResult r;
  {
    VSLOW("vkQueuePresentKHR");
    VSTEP("vkQueuePresentKHR");
    r = vkQueuePresentKHR(queue_, &pi);
  }
  if (r == VK_SUBOPTIMAL_KHR || r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) {
    recreate_ = true;
  } else if (r != VK_SUCCESS) {
    vkError("vkQueuePresentKHR", r);
    recreate_ = true;
  }
}

void VulkanBackend::beginFrame() {
  if (windowOpen_) beginRecording();
}

void VulkanBackend::setPresentMode(PresentMode mode) {
  if (mode == wantedMode_) return;
  wantedMode_ = mode;
  if (swapchain_) recreate_ = true;  // rebuilt at the next present
}

// The Vulkan mode for wantedMode_, with fallbacks: IMMEDIATE -> MAILBOX -> FIFO, MAILBOX -> FIFO.
// FIFO is always there.
VkPresentModeKHR VulkanBackend::chooseMode() {
  uint32_t count = 0;
  vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &count, nullptr);
  std::vector<VkPresentModeKHR> modes(count);
  if (count) vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &count, modes.data());
  modes.resize(count);
  auto has = [&](VkPresentModeKHR m) { return std::find(modes.begin(), modes.end(), m) != modes.end(); };
  std::vector<VkPresentModeKHR> order;
  if (wantedMode_ == PresentMode::Immediate) order = {VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR};
  if (wantedMode_ == PresentMode::Mailbox) order = {VK_PRESENT_MODE_MAILBOX_KHR};
  for (VkPresentModeKHR m : order) {
    if (has(m)) return presentMode_ = m;
  }
  return presentMode_ = VK_PRESENT_MODE_FIFO_KHR;
}

bool VulkanBackend::present(const Scissor* dst, const Scissor* src, K count) {
  if (!windowOpen_) return false;
  if (!beginRecording()) {
    Sleep(10);
    return false;
  }
  endPass();
  const bool shown = acquireAndBlit(dst, src, count);
  Frame& f = frames_[frameIndex_];
  const bool submitted = submit(shown ? f.acquired : VK_NULL_HANDLE, shown ? presentReady_[imageIndex_] : VK_NULL_HANDLE);
  bool presented = false;
  if (submitted && shown) {
    presentImage();
    finishCapture();
    presented = true;
  } else {
    captureRecorded_ = false;
    if (shown) recreate_ = true;  // the acquired image is lost with the failed submit
    if (!IsWindow(hwnd_) || IsIconic(hwnd_) || !swapchain_) Sleep(10);  // nothing to show: do not spin
  }
  frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;
  return presented;
}

// ---------------------------------------------------------------------------------------------
// Read-back (bufferOp spans): the target is copied back once, the core serves spans from the copy
// until the next draw, clear or flip.

void VulkanBackend::destroyReadback() {
  destroyBuffer(readback_);
}

bool VulkanBackend::readBack(Readback& out) {
  if (!windowOpen_ || !colour_.image || !beginRecording()) return false;
  const VkDeviceSize pixels = static_cast<VkDeviceSize>(width_) * height_;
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
  const bool ms = samples_ > 1;
  if (!ms) {
    imageBarrier(cmd, depth_.image, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 depthAccess, VK_ACCESS_TRANSFER_READ_BIT, depthStages, VK_PIPELINE_STAGE_TRANSFER_BIT, depthAspect);
  } else if (depthCopyPipeline_) {
    // Sample 0 of the MSAA depth into depthCopy_ (R32F), left in TRANSFER_SRC by the pass.
    imageBarrier(cmd, depth_.image, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
                 depthAccess, VK_ACCESS_SHADER_READ_BIT, depthStages, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, depthAspect);
    VkRenderPassBeginInfo bi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    bi.renderPass = depthCopyPass_;
    bi.framebuffer = depthCopyFramebuffer_;
    bi.renderArea = {{0, 0}, {width_, height_}};
    vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, depthCopyPipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, singlePipelineLayout_, 0, 1, &depthCopySet_, 0, nullptr);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
    imageBarrier(cmd, depth_.image, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                 VK_ACCESS_SHADER_READ_BIT, depthAccess, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, depthStages, depthAspect);
  }
  VkBufferImageCopy copies[2] = {};
  copies[0].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  copies[0].imageExtent = {width_, height_, 1};
  copies[1] = copies[0];
  copies[1].bufferOffset = pixels * 4;
  copies[1].imageSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
  vkCmdCopyImageToBuffer(cmd, colour_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback_.buffer, 1, &copies[0]);
  if (!ms) {
    vkCmdCopyImageToBuffer(cmd, depth_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback_.buffer, 1, &copies[1]);
  } else if (depthCopyPipeline_) {
    copies[1].imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    vkCmdCopyImageToBuffer(cmd, depthCopy_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback_.buffer, 1, &copies[1]);
  }
  imageBarrier(cmd, colour_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
               VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
  if (!ms) {
    imageBarrier(cmd, depth_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                 VK_ACCESS_TRANSFER_READ_BIT, depthAccess, VK_PIPELINE_STAGE_TRANSFER_BIT, depthStages, depthAspect);
  }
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
  out.colour = readback_.mapped;
  out.depth = readback_.mapped + pixels * 4;
  if (ms) {
    // The copy pass wrote floats; without it (no sampled depth) report the far plane.
    if (!depthCopyPipeline_) {
      const float farPlane = 1.0f;
      for (VkDeviceSize i = 0; i < pixels; ++i) memcpy(readback_.mapped + (pixels + i) * 4, &farPlane, 4);
    }
    out.colour = readback_.mapped;
    out.depth = readback_.mapped + pixels * 4;
    out.depthFormat = Readback::kFloat32;
    return true;
  }
  out.depthFormat = depthFormat_ == VK_FORMAT_D32_SFLOAT ? Readback::kFloat32
                    : depthFormat_ == VK_FORMAT_D16_UNORM ? Readback::kUnorm16
                                                          : Readback::kUnorm24;
  return true;
}

}  // namespace srdd
