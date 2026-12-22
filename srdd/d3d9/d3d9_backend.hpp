// srDD_D3D9's back end: the Backend interface (core/backend.hpp) on Direct3D 9Ex.
//
// Frame model: sr.dll draws into an off-screen colour + depth target at the game's buffer size;
// present() resolves it (MSAA), scales it into the window's swap chain and presents that. The device's own
// swap chain is a 1x1 dummy: the window gets an additional one, so a resize or a new vsync setting only
// replaces that swap chain. The device is never Reset, and textures live as long as the context.
//
// Pixels go through the fixed-function texture stages, the same operations srDD_DirectX7 sets; only
// the projection is a (vs_2_0) vertex shader, because sr.dll's positions are float4 and its matrix is GL's.
//
// d3d9_backend.cpp: context, swap chain, target, frames, present, overlay, read-back
// d3d9_draw.cpp:    state, draws, clears
// d3d9_texture.cpp: textures and samplers
#pragma once

#include <d3d9.h>
#include <wrl/client.h>

#include <string>
#include <unordered_set>
#include <vector>

#include "backend.hpp"

namespace srdd {

template <class T>
using ComPtr = Microsoft::WRL::ComPtr<T>;

struct BackendTexture {
  ComPtr<IDirect3DTexture9> texture;  // A8R8G8B8, default pool
  uint32_t width = 0, height = 0, levels = 0;
};

class D3D9Backend final : public Backend {
 public:
  explicit D3D9Backend(Diagnostics& diagnostics) : Backend(diagnostics) {}
  ~D3D9Backend() override;

  bool createContext(HWND window) override;
  void destroyContext() override;
  bool hasContext() const override { return device_ != nullptr; }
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
  bool readPixels(const Rect& area, uint32_t* rgba) override;
  BackendTexture* createTexture(uint32_t width, uint32_t height, uint32_t levels, const TextureLevel* data) override;
  bool updateTexture(BackendTexture* texture, uint32_t level, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                     const void* pixels, uint32_t pitch) override;
  void destroyTexture(BackendTexture* texture) override;
  size_t pipelineCount() const override { return 0; }  // D3D9 has no pipeline objects
  size_t textureCount() const override { return textures_.size(); }
  std::string query(const std::string& key) const override;

 private:
  static constexpr uint32_t kSmallRead = 64;  // readPixels: the largest side

  // A dynamic buffer filled front to back: NOOVERWRITE while there is room, DISCARD when it wraps.
  struct Stream {
    uint32_t size = 0, offset = 0;
  };

  bool check(const char* what, HRESULT hr);  // logs a failure (rate limited); true on success

  // d3d9_backend.cpp
  bool createDevice(HWND window);
  bool createDeviceObjects();
  bool createTarget();
  void destroyTarget();
  bool createSwapChain();
  bool ensureScene();
  void endScene();
  void bindTarget();
  IDirect3DSurface9* resolved();  // the single-sample colour image, up to date
  void drawOverlay(IDirect3DSurface9* backBuffer);
  // Draws part of image into part of the back buffer with the gamma correction. False: use StretchRect.
  bool drawCorrected(IDirect3DSurface9* image, const RECT& from, IDirect3DSurface9* backBuffer, const RECT& to);
  void capture(IDirect3DSurface9* backBuffer);
  bool readDepth(std::vector<float>& out);
  void fullScreenState();  // plain fixed-function 2D drawing: no depth, blend, fog or culling

  // d3d9_draw.cpp
  void resetState();  // forgets the cached state and sets what never changes
  void setRender(D3DRENDERSTATETYPE state, DWORD value);
  void setStage(DWORD stage, D3DTEXTURESTAGESTATETYPE state, DWORD value);
  void setSampler(DWORD stage, D3DSAMPLERSTATETYPE state, DWORD value);
  void setTexture(DWORD stage, IDirect3DTexture9* texture);
  void applyShaderState(const DrawState& state);
  bool applyView(const DrawState& state);
  bool lockVertices(uint32_t count, Vertex*& out);
  bool lockIndices(uint32_t count, uint32_t*& out);

  // d3d9_texture.cpp
  void bindSampler(DWORD stage, K modes, uint32_t anisotropy);

  BackendCaps caps_;
  HMODULE library_ = nullptr;
  ComPtr<IDirect3D9Ex> d3d_;
  ComPtr<IDirect3DDevice9Ex> device_;
  UINT adapter_ = 0;
  D3DFORMAT depthFormat_ = D3DFMT_D24X8;
  bool depthTexture_ = false;  // INTZ + R32F: depth can be read back without MSAA
  unsigned long errors_ = 0;

  ComPtr<IDirect3DVertexShader9> vertexShader_;
  ComPtr<IDirect3DPixelShader9> depthShader_, gammaShader_;
  ComPtr<IDirect3DVertexDeclaration9> declaration_;
  ComPtr<IDirect3DVertexBuffer9> vertexBuffer_;
  ComPtr<IDirect3DIndexBuffer9> indexBuffer_;
  Stream vertexStream_, indexStream_;
  BackendTexture* white_ = nullptr;
  std::unordered_set<BackendTexture*> textures_;

  // Window
  HWND hwnd_ = nullptr;
  bool windowOpen_ = false;
  bool fullscreen_ = false;
  uint32_t width_ = 0, height_ = 0;  // the game's buffer
  uint32_t samples_ = 1;
  PresentMode wantedMode_ = PresentMode::Fifo, presentMode_ = PresentMode::Fifo;
  bool recreate_ = false;
  ComPtr<IDirect3DSwapChain9> swapChain_;
  uint32_t extentWidth_ = 0, extentHeight_ = 0;
  ComPtr<IDirect3DSurface9> colour_;      // what the game draws into (multisampled with MSAA)
  ComPtr<IDirect3DSurface9> resolve_;     // MSAA only: the single-sample copy
  bool resolveStale_ = true;
  float gammaExponent_ = 1.0f;
  ComPtr<IDirect3DTexture9> gammaSource_;  // a copy of the frame to sample, only while the exponent is not 1
  ComPtr<IDirect3DTexture9> depthSource_;  // INTZ, without MSAA
  ComPtr<IDirect3DSurface9> depth_;

  // Read-back and capture
  ComPtr<IDirect3DSurface9> colourCopy_, depthTarget_, depthCopy_, smallTarget_, smallCopy_;
  std::vector<uint32_t> colourRead_;
  std::vector<float> depthRead_;
  bool captureArmed_ = false, captureReady_ = false;
  std::vector<uint32_t> captured_;
  uint32_t capturedWidth_ = 0, capturedHeight_ = 0;

  // Overlay
  std::vector<OverlayVertex> overlay_;
  BackendTexture* font_ = nullptr;

  // Device state as last set
  static constexpr DWORD kUnknown = 0xdeadbeef;
  bool inScene_ = false;
  bool programDirty_ = true, viewDirty_ = true, constantsDirty_ = true;
  DWORD render_[256] = {};
  DWORD stage_[2][33] = {};
  DWORD sampler_[2][14] = {};
  IDirect3DTexture9* bound_[2] = {};
  float constants_[20] = {};
  D3DVIEWPORT9 viewport_ = {};
  RECT scissor_ = {};
  K lastModes_ = 0;             // stage 0's sampler in the last draw, for srDDQuery("lastSampler")
  uint32_t lastAnisotropy_ = 0;

  // The draw between beginDraw and endDraw
  K primitive_ = 5;
  uint32_t drawVertices_ = 0, drawIndices_ = 0;
  uint32_t firstVertex_ = 0, firstIndex_ = 0;
  std::vector<Vertex> pointVertices_;  // indexed points: D3D9 cannot draw them, so they are expanded
  std::vector<uint32_t> pointIndices_;
  bool points_ = false;
};

// RGBA8 (R in the low byte) <-> A8R8G8B8 / D3DCOLOR.
inline uint32_t swapRedBlue(uint32_t p) { return (p & 0xff00ff00u) | (p >> 16 & 0xffu) | (p & 0xffu) << 16; }
void swapRedBlue(const void* src, void* dst, size_t pixels);
D3DCOLOR d3dColour(const float* rgba);

}  // namespace srdd
