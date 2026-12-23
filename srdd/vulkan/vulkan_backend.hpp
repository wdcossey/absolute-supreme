// srDD_Vulkan's back end: the Backend interface (core/backend.hpp) on Vulkan.
//
// Frame model: sr.dll draws into an off-screen colour + depth target at the game's buffer size, so
// viewports, scissors and read-backs are in the game's own pixels. present() blits that target to the
// swapchain (scaled to the window: borderless fullscreen, windowed, DPI scaling) and presents. Each
// frame slot has a command buffer for uploads (submitted first) and one for drawing, a ring buffer for
// vertices, indices and texture staging, and descriptor pools.
//
// vulkan_backend.cpp: context, swapchain, target, frames, present, read-back
// vulkan_draw.cpp:    pipelines, push constants, draws and clears
// vulkan_texture.cpp: textures, samplers, descriptor sets
// vulkan_overlay.cpp: the overlay over the presented image, frame capture
#pragma once

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "backend.hpp"
#include "vk.hpp"

namespace srdd {

struct VulkanImage {
  VkImage image = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;
};

struct BackendTexture {
  VulkanImage image;
  uint32_t width = 0, height = 0, levels = 0;
  uint64_t usedSerial = 0;  // last submit that may sample it
};

class VulkanBackend final : public Backend {
 public:
  explicit VulkanBackend(Diagnostics& diagnostics) : Backend(diagnostics) {}
  ~VulkanBackend() override;

  bool createContext(HWND window) override;
  void destroyContext() override;
  bool hasContext() const override { return instance_ != VK_NULL_HANDLE; }
  const BackendCaps& caps() const override { return caps_; }
  bool openWindow(const WindowParams& params) override;
  void closeWindow() override;
  void beginFrame() override;
  bool present(const Scissor* dst, const Scissor* src, K count) override;
  void setPresentMode(PresentMode mode) override;
  void setGammaExponent(float exponent) override { gammaExponent_ = exponent; }
  bool windowExtent(uint32_t& width, uint32_t& height) const override;
  void setOverlay(const OverlayVertex* vertices, uint32_t count) override;
  void armCapture() override { captureArmed_ = true; }
  bool takeCapture(std::vector<uint32_t>& rgba, uint32_t& width, uint32_t& height) override;
  void clear(const Rect& rect, const float* rgba, const float* depth) override;
  bool beginDraw(const DrawState& state, uint32_t vertices, uint32_t indices, DrawBuffers& out) override;
  void endDraw() override;
  bool readBack(Readback& out) override;
  BackendTexture* createTexture(uint32_t width, uint32_t height, uint32_t levels, const TextureLevel* data) override;
  bool updateTexture(BackendTexture* texture, uint32_t level, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                     const void* pixels, uint32_t pitch) override;
  void destroyTexture(BackendTexture* texture) override;
  size_t pipelineCount() const override { return pipelines_.size(); }
  size_t textureCount() const override { return textures_.size(); }
  std::string query(const std::string& key) const override;

 private:
  static constexpr unsigned kFramesInFlight = 2;
  using TextureObject = BackendTexture;
  using Image = VulkanImage;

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

  struct Deferred {  // freed once submit `serial` has completed
    uint64_t serial;
    TextureObject* texture;
  };

  struct PushConstants {  // srdd.vert / srdd.frag
    float projection[16];  // column-major
    float fogColour[4];
    uint32_t flags;
    uint32_t pad[3];
  };
  static_assert(sizeof(PushConstants) == 96);

  // Context (vulkan_backend.cpp)
  bool createInstance();
  bool createSurface(HWND window);
  bool pickPhysicalDevice();
  bool createDevice();
  bool createDeviceObjects();
  void destroyDeviceObjects();

  // Swapchain and the off-screen target
  bool createSwapchain();
  VkPresentModeKHR chooseMode();
  void destroySwapchain();
  bool createTarget();
  void destroyTarget();
  bool createDepthCopy();
  void destroyDepthCopy();
  bool windowAlive();

  // Frames
  bool beginRecording();
  void resumeRecording();
  bool submit(VkSemaphore wait, VkSemaphore signal);
  bool submitAndWait();
  void completed(uint64_t serial);
  bool acquireAndBlit(const Scissor* dst, const Scissor* src, K count);
  void presentImage();
  VkCommandBuffer uploadCommands();
  void* allocate(VkDeviceSize size, VkDeviceSize alignment, VkBuffer& buffer, VkDeviceSize& offset);
  void resetRing(Ring& ring);
  bool createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, Buffer& out);
  void destroyBuffer(Buffer& buffer);
  bool createImage(uint32_t width, uint32_t height, uint32_t levels, VkFormat format, VkImageUsageFlags usage,
                   VkImageAspectFlags aspect, Image& out, VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT);
  void destroyImage(Image& image);
  void destroyReadback();
  int findMemoryType(uint32_t bits, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred) const;
  void vkError(const char* what, VkResult result);

  // Drawing (vulkan_draw.cpp)
  bool ensurePass();
  void endPass();
  VkPipeline pipeline(uint32_t key);
  void destroyPipelines();
  void updatePushConstants(const DrawState& state);
  void resetDrawState();

  // Textures (vulkan_texture.cpp)
  bool createDefaultTexture();
  void destroyTextureNow(TextureObject* object);
  VkSampler sampler(K modes, uint32_t anisotropy);
  bool bindTextures(const DrawState& state);

  // Overlay and capture (vulkan_overlay.cpp)
  bool createOverlayDevice();      // shaders, layout (device lifetime)
  void destroyOverlayDevice();
  bool createOverlayTargets();     // views, pass, framebuffers, pipeline (swapchain lifetime)
  void destroyOverlayTargets();
  bool ensureFont();
  bool gammaReady();                        // a gamma correction is wanted and can be drawn
  // Swapchain image TRANSFER_DST -> PRESENT_SRC, with the gamma pass (gammaBlits_) and the overlay drawn.
  bool recordOverlay(VkCommandBuffer cmd);
  void recordCapture(VkCommandBuffer cmd);  // PRESENT_SRC image -> captureBuffer_
  void finishCapture();                     // after the submit

  BackendCaps caps_;

  // Context
  HWND hwnd_ = nullptr;
  VkInstance instance_ = VK_NULL_HANDLE;
  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkPhysicalDevice physical_ = VK_NULL_HANDLE;
  VkPhysicalDeviceProperties properties_ = {};
  VkPhysicalDeviceMemoryProperties memory_ = {};
  bool fillModeNonSolid_ = false;
  bool samplerAnisotropy_ = false;
  bool negativeViewport_ = false;  // VK_KHR_maintenance1: flip y with a negative viewport height
  VkFormat depthFormat_ = VK_FORMAT_UNDEFINED;
  bool depthSampled_ = false;  // the depth format can be sampled (MSAA depth read-back)
  uint32_t queueFamily_ = 0;
  VkDevice device_ = VK_NULL_HANDLE;
  VkQueue queue_ = VK_NULL_HANDLE;
  VkCommandPool pool_ = VK_NULL_HANDLE;
  Frame frames_[kFramesInFlight];
  bool deviceLost_ = false;
  unsigned long vkErrors_ = 0;

  // Pipelines and descriptors (device lifetime)
  VkShaderModule vertexShader_ = VK_NULL_HANDLE;
  VkShaderModule fragmentShader_ = VK_NULL_HANDLE;
  VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
  VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
  VkPipelineCache pipelineCache_ = VK_NULL_HANDLE;
  VkShaderModule fullscreenShader_ = VK_NULL_HANDLE;   // a full-screen triangle
  VkShaderModule depthCopyShader_ = VK_NULL_HANDLE;    // MSAA depth sample 0 -> R32F
  VkDescriptorSetLayout singleSetLayout_ = VK_NULL_HANDLE;  // one combined image sampler
  VkPipelineLayout singlePipelineLayout_ = VK_NULL_HANDLE;
  VkSampler nearestSampler_ = VK_NULL_HANDLE;
  std::unordered_map<uint32_t, VkPipeline> pipelines_;
  std::unordered_map<K, VkSampler> samplers_;  // by modes | anisotropy << 16
  std::unordered_map<VkSampler, std::string> samplerInfo_;  // its creation info, for srDDQuery
  const std::string* lastSampler_ = nullptr;  // stage 0's sampler in the last draw
  TextureObject* white_ = nullptr;  // bound where no texture is
  std::unordered_set<TextureObject*> textures_;
  std::vector<Deferred> deferred_;

  // Window, swapchain and target
  bool windowOpen_ = false;
  bool windowGoneLogged_ = false;
  uint32_t width_ = 0, height_ = 0;  // the game's buffer
  bool fullscreen_ = false;
  VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
  PresentMode wantedMode_ = PresentMode::Fifo;
  VkPresentModeKHR presentMode_ = VK_PRESENT_MODE_FIFO_KHR;  // the swapchain's
  VkFormat format_ = VK_FORMAT_UNDEFINED;
  bool blitToSwapchain_ = true;
  VkExtent2D extent_ = {};
  std::vector<VkImage> images_;
  std::vector<VkSemaphore> presentReady_;  // one per swapchain image
  bool recreate_ = false;
  uint32_t samples_ = 1;  // MSAA samples of the target
  Image colour_;  // R8G8B8A8_UNORM, game buffer size, kept in COLOR_ATTACHMENT_OPTIMAL; the resolve target with MSAA
  Image msColour_;  // MSAA only: what the pass draws into, kept in COLOR_ATTACHMENT_OPTIMAL
  Image depth_;   // depthFormat_ (multisampled with MSAA), kept in DEPTH_STENCIL_ATTACHMENT_OPTIMAL
  // MSAA depth read-back (createDepthCopy)
  Image depthCopy_;
  VkImageView depthSampleView_ = VK_NULL_HANDLE;
  VkRenderPass depthCopyPass_ = VK_NULL_HANDLE;
  VkFramebuffer depthCopyFramebuffer_ = VK_NULL_HANDLE;
  VkDescriptorPool depthCopyPool_ = VK_NULL_HANDLE;
  VkDescriptorSet depthCopySet_ = VK_NULL_HANDLE;
  VkPipeline depthCopyPipeline_ = VK_NULL_HANDLE;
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

  // Overlay (swapchain images) and capture
  std::vector<OverlayVertex> overlay_;
  VkShaderModule overlayVertex_ = VK_NULL_HANDLE, overlayFragment_ = VK_NULL_HANDLE;
  VkPipelineLayout overlayLayout_ = VK_NULL_HANDLE;
  VkDescriptorPool overlayPool_ = VK_NULL_HANDLE;
  VkDescriptorSet fontSet_ = VK_NULL_HANDLE;
  TextureObject* font_ = nullptr;  // not in textures_ (not one of the game's)
  VkRenderPass overlayPass_ = VK_NULL_HANDLE;
  VkPipeline overlayPipeline_ = VK_NULL_HANDLE;
  // The gamma pass: colour_ drawn into the window instead of blitted, only while the exponent is not 1
  float gammaExponent_ = 1.0f;
  VkShaderModule gammaFragment_ = VK_NULL_HANDLE;
  VkSampler linearSampler_ = VK_NULL_HANDLE;
  VkPipeline gammaPipeline_ = VK_NULL_HANDLE;
  VkDescriptorSet gammaSet_ = VK_NULL_HANDLE;
  VkImageView gammaView_ = VK_NULL_HANDLE;  // the view gammaSet_ refers to
  std::vector<VkImageBlit> gammaBlits_;     // this frame's rectangles
  std::vector<VkImageView> swapViews_;
  std::vector<VkFramebuffer> swapFramebuffers_;
  bool swapCopySource_ = false;  // swapchain images have TRANSFER_SRC (capture)
  bool captureArmed_ = false, captureRecorded_ = false, captureReady_ = false;
  Buffer captureBuffer_;
  std::vector<uint32_t> captured_;
  uint32_t capturedWidth_ = 0, capturedHeight_ = 0;

  // Read-back (bufferOp spans): colour then depth, copied from the target
  Buffer readback_;

  // The draw between beginDraw and endDraw
  VkBuffer drawVertexBuffer_ = VK_NULL_HANDLE, drawIndexBuffer_ = VK_NULL_HANDLE;
  VkDeviceSize drawVertexOffset_ = 0, drawIndexOffset_ = 0;
  uint32_t drawVertices_ = 0, drawIndices_ = 0;

  // Recorded state in the current command buffer
  VkPipeline boundPipeline_ = VK_NULL_HANDLE;
  bool dynamicDirty_ = true;
  bool pushDirty_ = true;
  bool texturesDirty_ = true;
  ViewPort lastViewport_ = {};
  Rect lastScissor_;
  int32_t lastDepthBias_ = 0;
  PushConstants push_ = {};
  VkDescriptorSet boundSet_ = VK_NULL_HANDLE;  // valid until the frame's pools are reset
  VkImageView setViews_[2] = {};
  VkSampler setSamplers_[2] = {};
};

}  // namespace srdd
