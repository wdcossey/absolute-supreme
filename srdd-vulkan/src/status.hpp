// Last driver status, for the test harness (export srDDVulkanGetLastError; sr.dll never calls it).
#pragma once

namespace srdd {

enum Status : int {
  kStatusOk = 0,
  kStatusNoLoader = 1,        // vulkan-1.dll missing
  kStatusNoInstance = 2,      // no Vulkan driver (ICD) or no window-system support
  kStatusNoDevice = 3,        // no GPU with a graphics queue and VK_KHR_swapchain
  kStatusNotPresentable = 4,  // the window cannot be presented to (no present queue, no area, no formats)
  kStatusFailed = 5,          // anything else
};

void setStatus(Status status, const char* format, ...);
Status lastStatus(const char** message);

}  // namespace srdd
