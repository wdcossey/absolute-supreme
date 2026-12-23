// The srDD device shared by every back end: the 43 slots in sr.dll's order, on top of a Backend.
//
// The core keeps sr.dll's state (shader word, viewport, scissor, projection, arrays, texture
// parameters), checks every argument, converts the client vertex arrays, applies the texture level
// rules, serves bufferOp from the back end's read-back, makes fullscreen a borderless window, and
// counts calls (the log summary). The back end only draws.
#pragma once

#include "fpu.hpp"
#include "log.hpp"

#include <map>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include "backend.hpp"
#include "overlay.hpp"
#include "srdd.hpp"

namespace srdd {

class CoreDevice final : public Device {
 public:
  CoreDevice();
  ~CoreDevice() override;
  CoreDevice(const CoreDevice&) = delete;
  CoreDevice& operator=(const CoreDevice&) = delete;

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
  // The device created last, or nullptr (for the harness exports).
  static CoreDevice* newest();
  // srDDQuery: settings in effect (e.g. "samples"), then whatever the back end answers.
  std::string query(const std::string& key) const;
  // srDDCaptureFrame: the last presented image if one was captured (true), else asks for the next.
  bool captureFrame(std::vector<uint32_t>& rgba, uint32_t& width, uint32_t& height);
  // A hotkey's action ("F8", "F9", "F11", "Shift+F11", "F12"), as if pressed; false for another name.
  bool hotkey(const std::string& name);

 private:
  // A texture sr.dll knows: Texture::driverHandle (+0x68) points at one.
  struct CoreTexture {
    BackendTexture* gpu = nullptr;
    uint32_t width = 0, height = 0, levels = 0;
    K firstLevel = 0;
    bool initialised = false;        // every level written once
    const Texture* owner = nullptr;  // the sr.dll texture whose +0x68 points here (a stale handle fails the check)
  };

  struct SavedWindow {
    LONG style = 0;
    LONG exStyle = 0;
    WINDOWPLACEMENT placement = {};
  };

  // Call accounting: every slot is counted; the first few calls of each are logged.
  bool trace(int slot, const char* format, ...);
  void logSummary(const char* when);

  void buildModeList();
  void enterBorderless();
  bool bringToFront();  // openWindow: the game window becomes the active foreground window
  void leaveBorderless();
  void destroyTextures();

  bool drawState(K primitive, DrawState& out);
  bool edgeState(const DrawState& fill, DrawState& out) const;  // Wireframe = edges: the second pass, if any
  void overdrawState(DrawState& state);                       // DebugView = overdraw: changes the draw itself
  bool mipState(const DrawState& fill, DrawState& out);       // DebugView = mips: the tint pass, if any
  BackendTexture* mipTexture(uint32_t width, uint32_t height, uint32_t levels);
  static constexpr int32_t kEdgeDepthBias = 2;  // polygon offset units towards the eye
  static constexpr float kEdgeAlpha = 0.6f;
  PresentMode presentMode() const;  // from VSync and the game's swap interval
  void updateOverlay();             // before each present
  void pollHotkeys();               // each flip, while the game window has the focus
  bool readBack();
  void invalidateRead() {  // the frame buffer changed
    readValid_ = false;
    smallReads_ = 0;
  }

  CoreTexture* lookup(Texture* texture);  // the handle at +0x68, or nullptr (also for a stale one)
  CoreTexture* upload(Texture* texture);
  void uploadLevels(CoreTexture* object, Texture* texture, K level, K x0, K y0, K x1, K y1);
  void releaseTexture(CoreTexture* object);

  Diagnostics diagnostics_;
  std::unique_ptr<Backend> backend_;
  CoreDevice* nextLive_ = nullptr;
  unsigned long calls_[kSlotCount] = {};
  bool summaryWritten_ = false;
  ULONGLONG lastStatsLog_ = 0;
  unsigned long framesAtStats_ = 0;
  double lastFlipMs_ = 0, slowestFrameMs_ = 0;
  // Time spent inside the driver since the last "still running" line, by kind (ms): tells the game's own
  // CPU time apart from the driver's when a platform is slow.
  enum TimeKind { kTimeDraw, kTimeFlip, kTimeBuffer, kTimeTexture, kTimeClear, kTimeKinds };
  double driverMs_[kTimeKinds] = {};
  struct TimeIn {
    double& total;
    double start;
    fpu::Guard fpuGuard;  // whatever the driver does to the x87 control word stays in the driver (#56)
    explicit TimeIn(double& t) : total(t), start(log::nowMs()) {}
    ~TimeIn() { total += log::nowMs() - start; }
    TimeIn(const TimeIn&) = delete;
    TimeIn& operator=(const TimeIn&) = delete;
  };
  std::map<std::string, unsigned long> sourceFormats_;  // textures per source format (Texture +0x04)

  // Context and window
  HWND hwnd_ = nullptr;
  std::vector<WindowInfo> modes_;
  bool windowOpen_ = false;
  OpenInfo open_ = {};
  bool fullscreen_ = false;
  uint32_t samples_ = 1;  // MSAA samples of the open frame buffer
  SavedWindow saved_;
  bool readValid_ = false;
  static constexpr int kMaxSmallReads = 64;  // Backend::readPixels calls per image, then the whole buffer is copied
  int smallReads_ = 0;
  Readback readback_;

  // Textures
  std::unordered_set<CoreTexture*> textures_;
  CoreTexture* bound_[2] = {};
  std::map<uint64_t, BackendTexture*> mipTextures_;  // DebugView = mips: one colour per level, by size
  bool overdrawCleared_ = false;  // DebugView = overdraw: this frame started from black

  // Accounting
  unsigned long framesPresented_ = 0, framesSkipped_ = 0;
  unsigned long draws_ = 0, triangles_ = 0;
  unsigned long uploads_ = 0, subUploads_ = 0;  // textures created by bindTexture; texSubImage / texImage updates
  unsigned long long uploadedBytes_ = 0;
  Statistics stats_ = {};
  // The overlay, and the counters at the previous flip (per-frame numbers)
  Overlay overlay_;
  std::vector<OverlayVertex> overlayVertices_;
  bool overlayShown_ = false;
  unsigned long drawsAtFlip_ = 0, trianglesAtFlip_ = 0, uploadsAtFlip_ = 0;
  size_t pipelinesAtFlip_ = 0;
  bool keyDown_[4] = {};  // F8, F9, F11, F12 at the last poll
  bool screenshotPending_ = false;  // F12: saved at the next flip, before it presents
  void takeScreenshot();
  std::wstring lastScreenshot_;

  // State from sr.dll
  ClearValues clear_ = {};
  K swapInterval_ = 1;
  K shader_ = kDefaultShader;
  K cullMode_ = 0;
  K polygonMode_ = 2;
  J polygonOffset_ = 0;
  ViewPort viewport_ = {};
  Scissor scissor_ = {};
  float projection_[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};  // row-major, as sent
  Vector4 fogColour_ = {};
  VertexArrayInfo arrays_ = {};  // the pointers are only read inside the next draw calls
  bool arraysSet_ = false;
  TexParms texParms_[2] = {{0x1a1, -1234567.0f}, {0x1a1, -1234567.0f}};
};

}  // namespace srdd
