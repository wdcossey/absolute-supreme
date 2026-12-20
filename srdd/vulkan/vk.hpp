// Vulkan, loaded at run time: vulkan-1.dll (the loader that ships with the GPU driver, in SysWOW64
// for 32-bit processes) is opened with LoadLibrary, nothing links vulkan-1.lib. The function pointers
// are globals named like the Vulkan functions (VK_NO_PROTOTYPES leaves those names free).
// One context at a time: createContext reloads the instance and device functions.
#pragma once

#include <windows.h>

#define VK_NO_PROTOTYPES
#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan.h>

#include <string>

#define SRDD_VK_GLOBAL_FUNCTIONS(X) \
  X(vkCreateInstance)               \
  X(vkEnumerateInstanceExtensionProperties)

#define SRDD_VK_INSTANCE_FUNCTIONS(X)            \
  X(vkDestroyInstance)                           \
  X(vkEnumeratePhysicalDevices)                  \
  X(vkGetPhysicalDeviceProperties)               \
  X(vkGetPhysicalDeviceQueueFamilyProperties)    \
  X(vkGetPhysicalDeviceMemoryProperties)         \
  X(vkEnumerateDeviceExtensionProperties)        \
  X(vkCreateDevice)                              \
  X(vkGetDeviceProcAddr)                         \
  X(vkCreateWin32SurfaceKHR)                     \
  X(vkDestroySurfaceKHR)                         \
  X(vkGetPhysicalDeviceSurfaceSupportKHR)        \
  X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)   \
  X(vkGetPhysicalDeviceSurfaceFormatsKHR)        \
  X(vkGetPhysicalDeviceSurfacePresentModesKHR)   \
  X(vkGetPhysicalDeviceFeatures)                 \
  X(vkGetPhysicalDeviceFormatProperties)

#define SRDD_VK_DEVICE_FUNCTIONS(X)   \
  X(vkDestroyDevice)                  \
  X(vkGetDeviceQueue)                 \
  X(vkDeviceWaitIdle)                 \
  X(vkQueueSubmit)                    \
  X(vkCreateSwapchainKHR)             \
  X(vkDestroySwapchainKHR)            \
  X(vkGetSwapchainImagesKHR)          \
  X(vkAcquireNextImageKHR)            \
  X(vkQueuePresentKHR)                \
  X(vkCreateCommandPool)              \
  X(vkDestroyCommandPool)             \
  X(vkAllocateCommandBuffers)         \
  X(vkBeginCommandBuffer)             \
  X(vkEndCommandBuffer)               \
  X(vkResetCommandBuffer)             \
  X(vkCmdPipelineBarrier)             \
  X(vkCmdClearColorImage)             \
  X(vkCmdCopyImageToBuffer)           \
  X(vkCreateFence)                    \
  X(vkDestroyFence)                   \
  X(vkWaitForFences)                  \
  X(vkResetFences)                    \
  X(vkCreateSemaphore)                \
  X(vkDestroySemaphore)               \
  X(vkCreateBuffer)                   \
  X(vkDestroyBuffer)                  \
  X(vkGetBufferMemoryRequirements)    \
  X(vkAllocateMemory)                 \
  X(vkFreeMemory)                     \
  X(vkBindBufferMemory)               \
  X(vkMapMemory)                      \
  X(vkUnmapMemory)                    \
  X(vkInvalidateMappedMemoryRanges)   \
  X(vkFlushMappedMemoryRanges)        \
  X(vkCreateImage)                    \
  X(vkDestroyImage)                   \
  X(vkGetImageMemoryRequirements)     \
  X(vkBindImageMemory)                \
  X(vkCreateImageView)                \
  X(vkDestroyImageView)               \
  X(vkCreateRenderPass)               \
  X(vkDestroyRenderPass)              \
  X(vkCreateFramebuffer)              \
  X(vkDestroyFramebuffer)             \
  X(vkCreateShaderModule)             \
  X(vkDestroyShaderModule)            \
  X(vkCreatePipelineLayout)           \
  X(vkDestroyPipelineLayout)          \
  X(vkCreatePipelineCache)            \
  X(vkDestroyPipelineCache)           \
  X(vkCreateGraphicsPipelines)        \
  X(vkDestroyPipeline)                \
  X(vkCreateDescriptorSetLayout)      \
  X(vkDestroyDescriptorSetLayout)     \
  X(vkCreateDescriptorPool)           \
  X(vkDestroyDescriptorPool)          \
  X(vkResetDescriptorPool)            \
  X(vkAllocateDescriptorSets)         \
  X(vkUpdateDescriptorSets)           \
  X(vkCreateSampler)                  \
  X(vkDestroySampler)                 \
  X(vkCmdBeginRenderPass)             \
  X(vkCmdEndRenderPass)               \
  X(vkCmdBindPipeline)                \
  X(vkCmdBindVertexBuffers)           \
  X(vkCmdBindIndexBuffer)             \
  X(vkCmdBindDescriptorSets)          \
  X(vkCmdDraw)                        \
  X(vkCmdDrawIndexed)                 \
  X(vkCmdSetViewport)                 \
  X(vkCmdSetScissor)                  \
  X(vkCmdSetDepthBias)                \
  X(vkCmdPushConstants)               \
  X(vkCmdClearAttachments)            \
  X(vkCmdClearDepthStencilImage)      \
  X(vkCmdBlitImage)                   \
  X(vkCmdCopyBufferToImage)

#define SRDD_VK_DECLARE(name) extern PFN_##name name;
extern PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr;
SRDD_VK_GLOBAL_FUNCTIONS(SRDD_VK_DECLARE)
SRDD_VK_INSTANCE_FUNCTIONS(SRDD_VK_DECLARE)
SRDD_VK_DEVICE_FUNCTIONS(SRDD_VK_DECLARE)
#undef SRDD_VK_DECLARE

namespace srdd::vk {

// Opens vulkan-1.dll once per process and loads the global functions. False (with a reason) if the
// loader is not installed.
bool loadLoader(std::string& error);
// False (with the first missing name) if the driver does not provide a function.
bool loadInstance(VkInstance instance, std::string& missing);
bool loadDevice(VkDevice device, std::string& missing);

const char* resultName(VkResult result);

}  // namespace srdd::vk
