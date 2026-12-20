// srDD_Vulkan's device: the 43-slot srDD interface on top of Vulkan.
//
// Frame model: sr.dll draws into an off-screen colour + depth target at the game's buffer size
// (OpenInfo), so viewports, scissors and read-backs are in the game's own pixels. flipFrame blits that
// target to the swapchain (scaled to the window: borderless fullscreen, windowed, DPI scaling) and
// presents. Each frame slot has a command buffer for uploads (submitted first) and one for drawing,
// a ring buffer for vertices, indices and texture staging, and descriptor pools.
//
// vulkan_device.cpp: queries, context, swapchain, frames, present, bufferOp, accounting
// draw.cpp:          state slots, pipelines, vertex arrays, draws, clears
// texture.cpp:       textures, samplers, palettes, descriptor sets
#pragma once

#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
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

  struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    unsigned char* mapped = nullptr;
    VkDeviceSize size = 0;
    bool coherent = true;
  };

  // Host-visible per-frame memory for vertices, indices and texture staging, reused once the frame's
  // fence has signalled. Grows by adding chunks.
  struct Ring {
    std::vector<Buffer> chunks;
    size_t chunk = 0;
    VkDeviceSize offset = 0;
    VkDeviceSize used = 0;  // this frame, all chunks
  };

  struct Frame {
    VkCommandBuffer cmd = VK_NULL_HANDLE;     // drawing, submitted second
    VkCommandBuffer upload = VK_NULL_HANDLE;  // texture uploads, submitted first
    bool uploadOpen = false;
    VkFence fence = VK_NULL_HANDLE;           // signalled when the slot's last submit is done
    VkSemaphore acquired = VK_NULL_HANDLE;    // swapchain image ready
    uint64_t serial = 0;                      // submit serial the fence belongs to
    Ring ring;
    std::vector<VkDescriptorPool> pools;
    size_t pool = 0;
  };

  struct Image {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
  };

  // A texture on the GPU; srDD::Texture::driverHandle (+0x68) points at one.
  struct TextureObject {
    Image image;
    uint32_t width = 0, height = 0, levels = 0;
    K firstLevel = 0;
    uint64_t usedSerial = 0;  // last submit that may sample it
    bool initialised = false; // every level written once
    const Texture* owner = nullptr;  // the sr.dll texture whose +0x68 points here (a stale handle fails the check)
  };

  struct Deferred {  // freed once submit `serial` has completed
    uint64_t serial;
    TextureObject* texture;
  };

  struct SavedWindow {
    LONG style = 0;
    LONG exStyle = 0;
    WINDOWPLACEMENT placement = {};
  };

  struct PushConstants {  // srdd.vert / srdd.frag
    float projection[16];  // column-major
    float fogColour[4];
    uint32_t flags;
    uint32_t pad[3];
  };
  static_assert(sizeof(PushConstants) == 96);

  // Call accounting: every slot is counted; the first few calls of each are logged.
  bool trace(int slot, const char* format, ...);
  // A warning that can repeat per call: the first kWarnLines of each key are logged, the rest counted
  // and reported in the summary, so the log cannot grow without bound.
  void warn(const char* key, const char* format, ...);
  static constexpr unsigned long kWarnLines = 5;
  std::map<std::string, unsigned long> warnings_;
  std::map<std::string, unsigned long> sourceFormats_;  // textures per source format (Texture +0x04)
  void logSummary(const char* when);

  // Context (vulkan_device.cpp)
  bool createInstance();
  bool createSurface(HWND window);
  bool pickPhysicalDevice();
  bool createDevice();
  bool createDeviceObjects();
  void destroyDeviceObjects();
  void destroyContext();
  void buildModeList();

  // Window, swapchain and the off-screen target
  void enterBorderless();
  void leaveBorderless();
  bool createSwapchain();
  void destroySwapchain();
  bool createTarget();
  void destroyTarget();
  bool windowAlive();

  // Frames
  bool beginRecording();
  void resumeRecording();
  bool submit(bool present, VkSemaphore wait, VkSemaphore signal);
  bool submitAndWait();
  void completed(uint64_t serial);
  bool acquireAndBlit(const Scissor* dst, const Scissor* src, K count);
  void present();
  VkCommandBuffer uploadCommands();
  void* allocate(VkDeviceSize size, VkDeviceSize alignment, VkBuffer& buffer, VkDeviceSize& offset);
  void resetRing(Ring& ring);
  bool createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, Buffer& out);
  void destroyBuffer(Buffer& buffer);
  bool createImage(uint32_t width, uint32_t height, uint32_t levels, VkFormat format, VkImageUsageFlags usage,
                   VkImageAspectFlags aspect, Image& out);
  void destroyImage(Image& image);
  bool readBack();
  void destroyReadback();
  int findMemoryType(uint32_t bits, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred) const;
  void vkError(const char* what, VkResult result);

  // Drawing (draw.cpp)
  bool ensurePass();
  void endPass();
  bool prepareDraw(K primitive);
  VkPipeline pipeline(uint32_t key);
  void destroyPipelines();
  void updatePushConstants();
  void resetDrawState();
  VkRect2D scissorRect() const;

  // Textures (texture.cpp)
  bool createDefaultTexture();
  TextureObject* lookup(Texture* texture);  // the handle at +0x68, or nullptr (also for a stale one)
  TextureObject* upload(Texture* texture);
  void uploadLevels(TextureObject* object, Texture* texture, K level, K x0, K y0, K x1, K y1);
  void destroyTexture(TextureObject* object);
  void deferDestroy(TextureObject* object);
  VkSampler sampler(K modes);
  bool bindTextures();

  VulkanDevice* nextLive_ = nullptr;
  unsigned long calls_[kSlotCount] = {};
  bool summaryWritten_ = false;
  ULONGLONG lastStatsLog_ = 0;

  // Context
  HWND hwnd_ = nullptr;
  VkInstance instance_ = VK_NULL_HANDLE;
  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkPhysicalDevice physical_ = VK_NULL_HANDLE;
  VkPhysicalDeviceProperties properties_ = {};
  VkPhysicalDeviceMemoryProperties memory_ = {};
  bool fillModeNonSolid_ = false;
  bool negativeViewport_ = false;  // VK_KHR_maintenance1: flip y with a negative viewport height
  VkFormat depthFormat_ = VK_FORMAT_UNDEFINED;
  uint32_t queueFamily_ = 0;
  VkDevice device_ = VK_NULL_HANDLE;
  VkQueue queue_ = VK_NULL_HANDLE;
  VkCommandPool pool_ = VK_NULL_HANDLE;
  Frame frames_[kFramesInFlight];
  bool deviceLost_ = false;
  unsigned long vkErrors_ = 0;
  std::vector<WindowInfo> modes_;

  // Pipelines and descriptors (device lifetime)
  VkShaderModule vertexShader_ = VK_NULL_HANDLE;
  VkShaderModule fragmentShader_ = VK_NULL_HANDLE;
  VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
  VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
  VkPipelineCache pipelineCache_ = VK_NULL_HANDLE;
  std::unordered_map<uint32_t, VkPipeline> pipelines_;
  std::unordered_map<K, VkSampler> samplers_;
  TextureObject* white_ = nullptr;  // bound where no texture is
  std::unordered_set<TextureObject*> textures_;
  std::vector<Deferred> deferred_;

  // Window, swapchain and target
  bool windowOpen_ = false;
  bool windowGoneLogged_ = false;
  OpenInfo open_ = {};
  bool fullscreen_ = false;
  SavedWindow saved_;
  VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
  VkFormat format_ = VK_FORMAT_UNDEFINED;
  bool blitToSwapchain_ = true;
  VkExtent2D extent_ = {};
  std::vector<VkImage> images_;
  std::vector<VkSemaphore> presentReady_;  // one per swapchain image
  bool recreate_ = false;
  Image colour_;  // R8G8B8A8_UNORM, game buffer size, kept in COLOR_ATTACHMENT_OPTIMAL
  Image depth_;   // depthFormat_, kept in DEPTH_STENCIL_ATTACHMENT_OPTIMAL
  bool targetFresh_ = false;  // needs its first layout change and clear
  VkRenderPass renderPass_ = VK_NULL_HANDLE;
  VkFramebuffer framebuffer_ = VK_NULL_HANDLE;

  // Frame
  bool recording_ = false;
  bool inPass_ = false;
  unsigned frameIndex_ = 0;
  uint32_t imageIndex_ = 0;
  uint64_t submitSerial_ = 0;     // last submit
  uint64_t completedSerial_ = 0;  // all submits up to this one are done
  unsigned long framesPresented_ = 0;
  unsigned long framesSkipped_ = 0;

  // Read-back (bufferOp spans): colour then depth, copied from the target
  Buffer readback_;
  bool readValid_ = false;

  // State from sr.dll
  ClearValues clear_ = {};
  K swapInterval_ = 1;
  Statistics stats_ = {};
  unsigned long draws_ = 0, triangles_ = 0;
  unsigned long uploads_ = 0, subUploads_ = 0;  // textures created by bindTexture; texSubImage / texImage updates
  unsigned long long uploadedBytes_ = 0;
  K shader_ = 0x0100241b;  // sr.dll's default word (spec 5)
  K cullMode_ = 0;
  K polygonMode_ = 2;
  J polygonOffset_ = 0;
  ViewPort viewport_ = {};
  Scissor scissor_ = {};
  bool scissorSet_ = false;
  float projection_[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};  // row-major, as sent
  Vector4 fogColour_ = {};
  VertexArrayInfo arrays_ = {};  // the pointers are only read inside the next draw calls
  bool arraysSet_ = false;
  TexParms texParms_[2] = {{0x1a1, -1234567.0f}, {0x1a1, -1234567.0f}};
  TextureObject* bound_[2] = {};
  K stage0Env_ = 1;  // env mode 3 keeps the last one (GL); DX7 treats 3 as modulate, see draw.cpp

  // Recorded state in the current command buffer
  VkPipeline boundPipeline_ = VK_NULL_HANDLE;
  bool dynamicDirty_ = true;
  bool pushDirty_ = true;
  bool texturesDirty_ = true;
  PushConstants push_ = {};
  VkDescriptorSet boundSet_ = VK_NULL_HANDLE;  // valid until the frame's pools are reset
  VkImageView setViews_[2] = {};
  VkSampler setSamplers_[2] = {};
};

}  // namespace srdd
