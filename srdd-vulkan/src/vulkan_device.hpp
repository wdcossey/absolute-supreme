// srDD_Vulkan's device: the 43-slot srDD interface on top of Vulkan. Phase 1 (spec 7.2): context,
// swapchain, clear and present; everything else is a counted no-op.
#pragma once

#include <vector>

#include "srdd.hpp"
#include "vk.hpp"

namespace srdd {

class VulkanDevice final : public Device {
 public:
  VulkanDevice();
  ~VulkanDevice() override;
  VulkanDevice(const VulkanDevice&) = delete;
  VulkanDevice& operator=(const VulkanDevice&) = delete;

  void getInfo(Info* info) override;
  void getWindowList(WindowInfoList* list) override;
  void getTextureFormats(PixelFormatList* list) override;
  void getStatistics(Statistics* stats) override;
  void resetStatistics() override;
  void extCommand(K command, void* data, K size) override;
  int isBusy() override;
  Error openWindow(const OpenInfo* info, OpenResult* result) override;
  void closeWindow() override;
  void beginFrame() override;
  void endFrame() override;
  void flushFrame() override;
  void flipFrame(const Scissor* dst, const Scissor* src, K count) override;
  void clearBuffers(const BufferFlags* flags) override;
  Error bufferOp(const BufferCommand* command) override;
  void update(const Update* update) override;
  void setScissor(const Scissor* scissor) override;
  void setViewPort(const ViewPort* viewport) override;
  void setClearValues(const ClearValues* values) override;
  void setFogColor(const Vector4* colour) override;
  void setShader(const Shader* shader) override;
  void setTextureParameters(K stage, const TexParms* parms) override;
  void bindTexture(K stage, Texture* texture) override;
  void deleteTexture(Texture* texture) override;
  void texImage(Texture* texture, K level) override;
  void texSubImage(Texture* texture, K level, K x0, K y0, K x1, K y1) override;
  void setGlobalPalette(K* argb, K count) override;
  void bindPalette(Palette* palette) override;
  void deletePalette(Palette* palette) override;
  Error createContext(K hwnd) override;
  void deleteContext() override;
  void getDriverInfo(DriverInfo* info) override;
  void fence() override;
  void getBufferPixelFormat(PixelFormat* format) override;
  void preBindTexture(K stage, Texture* texture) override;
  void setPolygonMode(K mode) override;
  void setCullMode(K mode) override;
  void setProjectionMatrix(const Matrix4* matrix, K type) override;
  void setVertexArrayInfo(const VertexArrayInfo* info) override;
  void drawElements(K primitive, K count, K indexType, const void* indices) override;
  void drawArrays(K primitive, J first, K count) override;
  void setPolygonOffset(J offset) override;

  // Writes the call counts of every device still alive (at DLL unload, if sr.dll never deleted them).
  static void logLiveSummaries();

 private:
  static constexpr unsigned kFramesInFlight = 2;

  struct Frame {
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;         // signalled when the frame's last submit is done
    VkSemaphore acquired = VK_NULL_HANDLE;  // swapchain image ready
  };

  struct SavedWindow {
    LONG style = 0;
    LONG exStyle = 0;
    WINDOWPLACEMENT placement = {};
  };

  // Call accounting: every slot is counted; the first few calls of each are logged.
  bool trace(int slot, const char* format, ...);
  void logSummary();

  // Context
  bool createInstance();
  bool createSurface(HWND window);
  bool pickPhysicalDevice();
  bool createDevice();
  void destroyContext();
  void buildModeList();

  // Window and swapchain
  void enterBorderless();
  void leaveBorderless();
  bool createSwapchain();
  void destroySwapchain();
  bool recreateSwapchain();

  // Frame
  bool ensureFrame();
  void recordClear(float r, float g, float b, float a);
  bool submit(bool signalPresent);
  void submitFrame();
  bool readBack();
  void destroyReadback();
  int findMemoryType(uint32_t bits, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred) const;
  void vkError(const char* what, VkResult result);

  VulkanDevice* nextLive_ = nullptr;
  unsigned long calls_[kSlotCount] = {};
  bool summaryWritten_ = false;

  // Context
  HWND hwnd_ = nullptr;
  VkInstance instance_ = VK_NULL_HANDLE;
  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkPhysicalDevice physical_ = VK_NULL_HANDLE;
  VkPhysicalDeviceProperties properties_ = {};
  VkPhysicalDeviceMemoryProperties memory_ = {};
  uint32_t queueFamily_ = 0;
  VkDevice device_ = VK_NULL_HANDLE;
  VkQueue queue_ = VK_NULL_HANDLE;
  VkCommandPool pool_ = VK_NULL_HANDLE;
  Frame frames_[kFramesInFlight];
  bool deviceLost_ = false;
  unsigned long vkErrors_ = 0;
  std::vector<WindowInfo> modes_;

  // Window and swapchain
  bool windowOpen_ = false;
  OpenInfo open_ = {};
  bool fullscreen_ = false;
  SavedWindow saved_;
  VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
  VkFormat format_ = VK_FORMAT_UNDEFINED;
  VkExtent2D extent_ = {};
  std::vector<VkImage> images_;
  std::vector<VkSemaphore> presentReady_;  // one per swapchain image
  bool canReadBack_ = false;
  bool recreate_ = false;

  // Frame
  bool frameActive_ = false;
  unsigned frameIndex_ = 0;
  uint32_t imageIndex_ = 0;
  bool acquireWaited_ = false;
  bool colourCleared_ = false;
  unsigned long framesPresented_ = 0;
  unsigned long framesSkipped_ = 0;

  // Read-back (bufferOp spans)
  VkBuffer readBuffer_ = VK_NULL_HANDLE;
  VkDeviceMemory readMemory_ = VK_NULL_HANDLE;
  VkDeviceSize readSize_ = 0;
  bool readCoherent_ = false;
  void* readPointer_ = nullptr;
  bool readValid_ = false;

  // State from sr.dll
  ClearValues clear_ = {};
  K swapInterval_ = 1;
  Statistics stats_ = {};
};

}  // namespace srdd
