// Last driver status, for the test harness (export srDDGetLastStatus; sr.dll never calls it).
#pragma once

namespace srdd {

enum Status : int {
  kStatusOk = 0,
  kStatusNoLoader = 1,        // the API's runtime is missing (vulkan-1.dll, d3d9.dll)
  kStatusNoInstance = 2,      // no driver for the API (Vulkan ICD) or no window-system support
  kStatusNoDevice = 3,        // no usable GPU (Vulkan: a graphics queue and VK_KHR_swapchain)
  kStatusNotPresentable = 4,  // the window cannot be presented to (no present queue, no area, no formats)
  kStatusFailed = 5,          // anything else
};

void setStatus(Status status, const char* format, ...);
Status lastStatus(const char** message);

}  // namespace srdd
