#include "vk.hpp"

#define SRDD_VK_DEFINE(name) PFN_##name name = nullptr;
PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = nullptr;
SRDD_VK_GLOBAL_FUNCTIONS(SRDD_VK_DEFINE)
SRDD_VK_INSTANCE_FUNCTIONS(SRDD_VK_DEFINE)
SRDD_VK_DEVICE_FUNCTIONS(SRDD_VK_DEFINE)
#undef SRDD_VK_DEFINE

namespace srdd::vk {
namespace {
HMODULE g_loader = nullptr;
}

bool loadLoader(std::string& error) {
  if (vkGetInstanceProcAddr) return true;
  if (!g_loader) g_loader = LoadLibraryW(L"vulkan-1.dll");
  if (!g_loader) {
    error = "vulkan-1.dll not found (error " + std::to_string(GetLastError()) +
            "): no 32-bit Vulkan loader; update the GPU driver";
    return false;
  }
  vkGetInstanceProcAddr =
      reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(g_loader, "vkGetInstanceProcAddr"));
  if (!vkGetInstanceProcAddr) {
    error = "vulkan-1.dll has no vkGetInstanceProcAddr";
    return false;
  }
#define SRDD_VK_LOAD(name)                                                                  \
  name = reinterpret_cast<PFN_##name>(vkGetInstanceProcAddr(VK_NULL_HANDLE, #name));        \
  if (!name) {                                                                              \
    error = "vulkan-1.dll does not provide " #name;                                         \
    vkGetInstanceProcAddr = nullptr;                                                        \
    return false;                                                                           \
  }
  SRDD_VK_GLOBAL_FUNCTIONS(SRDD_VK_LOAD)
#undef SRDD_VK_LOAD
  return true;
}

bool loadInstance(VkInstance instance, std::string& missing) {
#define SRDD_VK_LOAD(name)                                                       \
  name = reinterpret_cast<PFN_##name>(vkGetInstanceProcAddr(instance, #name));   \
  if (!name) {                                                                   \
    missing = #name;                                                             \
    return false;                                                                \
  }
  SRDD_VK_INSTANCE_FUNCTIONS(SRDD_VK_LOAD)
#undef SRDD_VK_LOAD
  return true;
}

bool loadDevice(VkDevice device, std::string& missing) {
#define SRDD_VK_LOAD(name)                                                  \
  name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name));  \
  if (!name) {                                                              \
    missing = #name;                                                        \
    return false;                                                           \
  }
  SRDD_VK_DEVICE_FUNCTIONS(SRDD_VK_LOAD)
#undef SRDD_VK_LOAD
  return true;
}

const char* resultName(VkResult result) {
  switch (result) {
    case VK_SUCCESS: return "VK_SUCCESS";
    case VK_NOT_READY: return "VK_NOT_READY";
    case VK_TIMEOUT: return "VK_TIMEOUT";
    case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
    case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
    case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
    case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
    case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
    case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
    case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
    case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
    case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
    case VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT: return "VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT";
    default: return "VkResult(other)";
  }
}

}  // namespace srdd::vk
