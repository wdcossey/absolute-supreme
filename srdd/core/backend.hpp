// The interface between the shared srDD core and one graphics API.
//
// The core (CoreDevice, core_device.cpp) implements the 43 srDD slots: argument checks, call counts
// and the log, srShader decoding, vertex conversion, texture size rules, bufferOp, the window mode
// list, borderless fullscreen and statistics. A back end only talks to its API: it owns the context,
// the off-screen frame buffer at the game's size, the swapchain, pipelines, textures and read-back.
// See README.md ("Back ends") for how a Direct3D 9 back end maps onto these calls.
#pragma once

#include <windows.h>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "shader_state.hpp"
#include "srdd.hpp"
#include "vertex.hpp"

namespace srdd {

// Rate-limited warnings for a device: the first kWarnLines of each key are logged, the rest counted and
// reported in the summary, so the log cannot grow without bound.
class Diagnostics {
 public:
  static constexpr unsigned long kWarnLines = 5;
  void warn(const char* key, const char* format, ...);
  void logSummary() const;

 private:
  std::map<std::string, unsigned long> warnings_;
};

// What each back end DLL says about itself (defined in the back end).
struct BackendInfo {
  const char* name;        // "Vulkan": srDDGetDriverName, srDD_<name>.dll, srDD_<name>.log, rd_config's api_name
  const char* deviceName;  // srDDGetDeviceName(0)
  K driverId;              // DriverInfo.driverId (e_driverID: DX7 2, GL 3); sr.dll only sorts devices by it
  const char* version;     // DriverInfo.version
};
extern const BackendInfo kBackendInfo;

// Filled by createContext.
struct BackendCaps {
  uint32_t maxImageDimension = 16384;  // largest frame buffer
  uint32_t maxTextureSize = 2048;      // already clamped to kMaxTextureSize
  uint32_t subPixelBits = 8;
  uint32_t depthBits = 32;
  unsigned long long localMemory = 0;  // largest device-local heap, 0 if unknown
  uint32_t vendorId = 0, deviceId = 0;  // PCI ids
  uint32_t driverVersionRaw = 0;
  char deviceName[256] = "";
  char driverVersion[64] = "";
  bool fillModeNonSolid = false;       // setPolygonMode points / lines
  uint32_t sampleCounts = 1;           // MSAA sample counts the frame buffer can have, a bit per count (1 | 2 | 4 | 8 ...)
  float maxAnisotropy = 1.0f;          // 1 = no anisotropic filtering
};

// The overlay (FPS, frame times, stats): a triangle list in window (swapchain) pixels, top-left origin,
// textured from the font atlas (overlayAtlas in overlay.hpp; u, v in 0..1) and multiplied by rgba
// (R in the low byte). The back end draws it over each presented image, after the game frame.
struct OverlayVertex {
  float x, y, u, v;
  uint32_t rgba;
};

// How frames are presented: FIFO waits for the vertical blank (vsync), MAILBOX replaces the waiting
// frame (no tearing, not capped), IMMEDIATE does not wait (may tear). A back end falls back to what it has.
enum class PresentMode { Fifo, Mailbox, Immediate };

struct WindowParams {
  HWND hwnd = nullptr;
  uint32_t width = 0, height = 0;  // the game's buffer
  bool fullscreen = false;         // the core has made the window a borderless popup over its monitor
  PresentMode present = PresentMode::Fifo;
  uint32_t samples = 1;            // MSAA samples (a count in caps().sampleCounts); the read-back and the
                                   // flip use the resolved image
};

struct Rect {  // top-left origin, in game buffer pixels, already clamped to the buffer
  uint32_t x = 0, y = 0, width = 0, height = 0;
};

// The back end's texture object; each back end defines it.
struct BackendTexture;

// One level for createTexture: RGBA8 rows, tightly packed. data == nullptr: sr.dll had no pixels for it.
struct TextureLevel {
  const void* data;
  uint32_t width, height;
};

// Everything one draw needs, decoded by the core.
struct DrawState {
  K primitive = 5;           // e_primitive 0-5: points, line strip, lines, triangle strip, fan, triangles
  ShaderState shader;
  uint32_t cull = 0;         // 0 none, 1 back (D3DCULL_CCW: front faces are clockwise), 2 front
  uint32_t polygon = 2;      // 0 points, 1 lines, 2 fill (already 2 if the device cannot do the others)
  int32_t depthBias = 0;     // setPolygonOffset: D3D ZBIAS, bigger = nearer
  ViewPort viewport = {};
  Rect scissor;              // not empty
  const float* projection = nullptr;  // 16 floats, row-major with column vectors, as sr.dll sends it
  Vector4 fogColour = {};    // zero for black fog
  BackendTexture* textures[2] = {};  // nullptr = nothing bound (sample white)
  K samplerModes[2] = {};    // TexParms.modes per stage
  bool constantColour = false;  // the edges pass and the overdraw view: every fragment is lineColour (no texture, fog or alpha test)
  float lineColour[4] = {};
  uint32_t anisotropy = 1;   // max anisotropy for samplers whose minification filter is linear (1 = off)
};

struct DrawBuffers {
  Vertex* vertices = nullptr;
  uint32_t* indices = nullptr;
};

// The frame buffer as read back for bufferOp, valid until the next draw, clear or flip.
struct Readback {
  enum DepthFormat { kFloat32, kUnorm16, kUnorm24 };  // kUnorm24: 24 bits in the low bits of 32
  const unsigned char* colour = nullptr;  // RGBA8 (getBufferPixelFormat), width x height, top row first
  const unsigned char* depth = nullptr;   // width x height, 4 bytes a pixel (2 for kUnorm16)
  DepthFormat depthFormat = kFloat32;
};

class Backend {
 public:
  explicit Backend(Diagnostics& diagnostics) : diagnostics_(diagnostics) {}
  virtual ~Backend() = default;
  Backend(const Backend&) = delete;
  Backend& operator=(const Backend&) = delete;

  // Context. createContext returns false with setStatus() called and everything released.
  virtual bool createContext(HWND window) = 0;
  virtual void destroyContext() = 0;  // waits for the GPU and frees every texture
  virtual bool hasContext() const = 0;
  virtual const BackendCaps& caps() const = 0;

  // The game's frame buffer and the swapchain. openWindow sets the status (presentable or not).
  virtual bool openWindow(const WindowParams& params) = 0;
  virtual void closeWindow() = 0;  // finishes what was drawn, presents nothing

  // Frame
  virtual void beginFrame() = 0;
  // Scales the frame buffer into the window and presents. True if a frame was handed to the display.
  virtual bool present(const Scissor* dst, const Scissor* src, K count) = 0;
  // Takes effect at the next present (the swapchain is rebuilt if the mode changes).
  virtual void setPresentMode(PresentMode mode) = 0;
  // Colours are raised to this power as they are presented (1 = unchanged). The frame buffer itself, and so
  // bufferOp reads and screenshots, stay as the game drew them; so does the overlay.
  virtual void setGammaExponent(float exponent) = 0;
  // The size of what present draws into (the swapchain), or false while there is none (minimised).
  virtual bool windowExtent(uint32_t& width, uint32_t& height) const = 0;
  // Drawn at every present until replaced; count 0 turns it off. The vertices are copied.
  virtual void setOverlay(const OverlayVertex* vertices, uint32_t count) = 0;
  // Debug capture of the next presented image (overlay included), RGBA8 rows top first. armCapture asks
  // for one; takeCapture hands it over once a present has made it.
  virtual void armCapture() = 0;
  virtual bool takeCapture(std::vector<uint32_t>& rgba, uint32_t& width, uint32_t& height) = 0;
  // A clear of colour and/or depth (nullptr = leave it) limited to rect.
  virtual void clear(const Rect& rect, const float* rgba, const float* depth) = 0;
  // Sets up a draw and returns room for its vertices (and u32 indices if indices > 0); the core fills
  // them, then calls endDraw. False: nothing to draw (no frame, a pipeline that failed, ...).
  virtual bool beginDraw(const DrawState& state, uint32_t vertices, uint32_t indices, DrawBuffers& out) = 0;
  virtual void endDraw() = 0;
  virtual bool readBack(Readback& out) = 0;
  // Optional shortcut for a few colour pixels (the game's flare test reads single ones every race frame):
  // copies area as tightly packed RGBA8. False = not done, the core then uses readBack.
  virtual bool readPixels(const Rect& area, uint32_t* rgba) {
    (void)area, (void)rgba;
    return false;
  }

  // Textures (RGBA8 only)
  virtual BackendTexture* createTexture(uint32_t width, uint32_t height, uint32_t levels, const TextureLevel* data) = 0;
  // A rectangle of one level (0 = the first level of the texture); pitch in bytes. False if not done.
  virtual bool updateTexture(BackendTexture* texture, uint32_t level, uint32_t x, uint32_t y, uint32_t width,
                             uint32_t height, const void* pixels, uint32_t pitch) = 0;
  virtual void destroyTexture(BackendTexture* texture) = 0;  // once the GPU is done with it

  // Accounting for the log
  virtual size_t pipelineCount() const = 0;
  virtual size_t textureCount() const = 0;
  // For the harness (srDDQuery): what the back end actually set up, e.g. "samples". "" if unknown.
  virtual std::string query(const std::string& key) const = 0;

 protected:
  Diagnostics& diagnostics_;
};

std::unique_ptr<Backend> createBackend(Diagnostics& diagnostics);  // defined in the back end

}  // namespace srdd
