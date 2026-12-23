#include "d3d9_backend.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "depth_ps.h"
#include "gamma_ps.h"
#include "log.hpp"
#include "overlay.hpp"
#include "scene_vs.h"
#include "status.hpp"
#include "texture_rules.hpp"

namespace srdd {
namespace {

constexpr unsigned long kMaxLoggedErrors = 20;
constexpr D3DFORMAT kIntz = static_cast<D3DFORMAT>(MAKEFOURCC('I', 'N', 'T', 'Z'));  // a depth buffer that can be sampled

struct ScreenVertex {  // pre-transformed, for the overlay and the depth copy
  float x, y, z, rhw;
  D3DCOLOR colour;
  float u, v;
};
constexpr DWORD kScreenFvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;

const char* presentModeName(PresentMode m) {
  return m == PresentMode::Fifo ? "fifo" : m == PresentMode::Mailbox ? "mailbox" : "immediate";
}

}  // namespace

const BackendInfo kBackendInfo = {"D3D9", "Generic Direct3D 9", 17, "9.0"};

std::unique_ptr<Backend> createBackend(Diagnostics& diagnostics) {
  return std::make_unique<D3D9Backend>(diagnostics);
}

std::string D3D9Backend::query(const std::string& key) const {
  if (key == "sampleCounts") return std::to_string(caps_.sampleCounts);
  if (key == "fillModeNonSolid") return caps_.fillModeNonSolid ? "1" : "0";
  if (key == "present") return swapChain_ ? presentModeName(presentMode_) : "none";
  if (key == "maxAnisotropy") return std::to_string(static_cast<int>(caps_.maxAnisotropy));
  if (key == "depthReadback") return samples_ == 1 && depthTexture_ ? "direct" : "none";
  if (key == "lastSampler") {
    const bool on = ((lastModes_ >> 6) & 3) != 0 && lastAnisotropy_ > 1;
    char text[96];
    snprintf(text, sizeof(text), "modes 0x%lx, anisotropyEnable %d, maxAnisotropy %u", lastModes_ & 0x3ff0, on ? 1 : 0,
             on ? lastAnisotropy_ : 1);
    return text;
  }
  return std::string();
}

bool D3D9Backend::check(const char* what, HRESULT hr) {
  if (SUCCEEDED(hr)) return true;
  if (++errors_ <= kMaxLoggedErrors) {
    VLOG("ERROR: %s failed: 0x%08lx%s", what, static_cast<unsigned long>(hr),
         errors_ == kMaxLoggedErrors ? "  [further errors are not logged]" : "");
  }
  return false;
}

D3D9Backend::~D3D9Backend() {
  destroyContext();
}

// ---------------------------------------------------------------------------------------------
// Context

bool D3D9Backend::createContext(HWND window) {
  destroyContext();
  // By plain name: a d3d9.dll next to the game (DXVK) is meant to be used.
  library_ = LoadLibraryW(L"d3d9.dll");
  using CreateFn = HRESULT(WINAPI*)(UINT, IDirect3D9Ex**);
  const auto create = library_ ? reinterpret_cast<CreateFn>(GetProcAddress(library_, "Direct3DCreate9Ex")) : nullptr;
  if (!create) {
    setStatus(kStatusNoLoader, "d3d9.dll with Direct3DCreate9Ex (Windows Vista or later) was not found");
    VLOG("ERROR: d3d9.dll with Direct3DCreate9Ex was not found (error %lu)", GetLastError());
    destroyContext();
    return false;
  }
  if (!check("Direct3DCreate9Ex", create(D3D_SDK_VERSION, &d3d_))) {
    setStatus(kStatusNoInstance, "Direct3DCreate9Ex failed");
    destroyContext();
    return false;
  }
  if (!createDevice(window)) {
    destroyContext();
    return false;
  }
  if (!createDeviceObjects()) {
    setStatus(kStatusFailed, "could not create the Direct3D 9 shaders and buffers");
    destroyContext();
    return false;
  }
  hwnd_ = window;
  return true;
}

bool D3D9Backend::createDevice(HWND window) {
  // An adapter is a monitor in D3D9: take the one the window is on.
  const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY);
  adapter_ = D3DADAPTER_DEFAULT;
  for (UINT i = 0; i < d3d_->GetAdapterCount(); ++i) {
    if (d3d_->GetAdapterMonitor(i) == monitor) adapter_ = i;
  }
  D3DCAPS9 caps = {};
  D3DADAPTER_IDENTIFIER9 id = {};
  if (FAILED(d3d_->GetDeviceCaps(adapter_, D3DDEVTYPE_HAL, &caps)) || FAILED(d3d_->GetAdapterIdentifier(adapter_, 0, &id))) {
    setStatus(kStatusNoDevice, "no Direct3D 9 hardware device");
    VLOG("ERROR: no Direct3D 9 hardware device on adapter %u", adapter_);
    return false;
  }
  if (caps.VertexShaderVersion < D3DVS_VERSION(2, 0) || caps.MaxSimultaneousTextures < 2) {
    setStatus(kStatusNoDevice, "%s: needs vertex shader 2.0 and two texture stages", id.Description);
    VLOG("ERROR: %s: needs vertex shader 2.0 and two texture stages", id.Description);
    return false;
  }
  D3DPRESENT_PARAMETERS pp = {};  // the dummy swap chain; the window's own comes in openWindow
  pp.BackBufferWidth = pp.BackBufferHeight = 1;
  pp.BackBufferFormat = D3DFMT_X8R8G8B8;
  pp.BackBufferCount = 1;
  pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
  pp.hDeviceWindow = window;
  pp.Windowed = TRUE;
  pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
  // FPU_PRESERVE: the core decides the game thread's x87 precision (FpuPrecision, #56).
  const DWORD vertices = (caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT) ? D3DCREATE_HARDWARE_VERTEXPROCESSING
                                                                         : D3DCREATE_SOFTWARE_VERTEXPROCESSING;
  const HRESULT hr = d3d_->CreateDeviceEx(adapter_, D3DDEVTYPE_HAL, window,
                                          vertices | D3DCREATE_FPU_PRESERVE | D3DCREATE_NOWINDOWCHANGES, &pp, nullptr, &device_);
  if (!check("CreateDeviceEx", hr)) {
    setStatus(kStatusNoDevice, "CreateDeviceEx failed: 0x%08lx", static_cast<unsigned long>(hr));
    return false;
  }
  device_->SetMaximumFrameLatency(2);

  depthTexture_ = SUCCEEDED(d3d_->CheckDeviceFormat(adapter_, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_DEPTHSTENCIL,
                                                    D3DRTYPE_TEXTURE, kIntz)) &&
                  SUCCEEDED(d3d_->CheckDeviceFormat(adapter_, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_RENDERTARGET,
                                                    D3DRTYPE_SURFACE, D3DFMT_R32F));
  depthFormat_ = SUCCEEDED(d3d_->CheckDeviceFormat(adapter_, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_DEPTHSTENCIL,
                                                   D3DRTYPE_SURFACE, D3DFMT_D24X8))
                     ? D3DFMT_D24X8
                     : D3DFMT_D24S8;

  caps_ = {};
  caps_.maxImageDimension = std::min<uint32_t>(caps.MaxTextureWidth, caps.MaxTextureHeight);
  caps_.maxTextureSize = std::min<uint32_t>(caps_.maxImageDimension, kMaxTextureSize);
  caps_.depthBits = 24;
  caps_.localMemory = device_->GetAvailableTextureMem();  // an estimate, at most 4 GB
  caps_.vendorId = id.VendorId;
  caps_.deviceId = id.DeviceId;
  caps_.driverVersionRaw = id.DriverVersion.LowPart;
  snprintf(caps_.deviceName, sizeof(caps_.deviceName), "%s", id.Description);
  snprintf(caps_.driverVersion, sizeof(caps_.driverVersion), "%u.%u.%u.%u (Direct3D 9)", HIWORD(id.DriverVersion.HighPart),
           LOWORD(id.DriverVersion.HighPart), HIWORD(id.DriverVersion.LowPart), LOWORD(id.DriverVersion.LowPart));
  caps_.fillModeNonSolid = true;
  caps_.sampleCounts = 1;
  for (uint32_t s = 2; s <= 16; s *= 2) {
    const auto type = static_cast<D3DMULTISAMPLE_TYPE>(s);
    if (SUCCEEDED(d3d_->CheckDeviceMultiSampleType(adapter_, D3DDEVTYPE_HAL, D3DFMT_A8R8G8B8, TRUE, type, nullptr)) &&
        SUCCEEDED(d3d_->CheckDeviceMultiSampleType(adapter_, D3DDEVTYPE_HAL, depthFormat_, TRUE, type, nullptr))) {
      caps_.sampleCounts |= s;
    }
  }
  caps_.maxAnisotropy = (caps.TextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC) ? static_cast<float>(caps.MaxAnisotropy) : 1.0f;
  VLOG("GPU: %s (%s), driver %s, adapter %u; MSAA sample counts 0x%x, anisotropy %.0f, depth reads %s", id.Description,
       id.Driver, caps_.driverVersion, adapter_, caps_.sampleCounts, caps_.maxAnisotropy,
       depthTexture_ ? "without MSAA (INTZ)" : "not available");
  return true;
}

bool D3D9Backend::createDeviceObjects() {
  // Colours are RGBA8 in memory; D3DCOLOR reads them as BGRA and the shader swaps them back.
  const D3DVERTEXELEMENT9 elements[] = {
      {0, offsetof(Vertex, position), D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
      {0, offsetof(Vertex, diffuse), D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0},
      {0, offsetof(Vertex, specular), D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 1},
      {0, offsetof(Vertex, uv0), D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
      {0, offsetof(Vertex, uv1), D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1},
      D3DDECL_END()};
  if (!check("CreateVertexDeclaration", device_->CreateVertexDeclaration(elements, &declaration_)) ||
      !check("CreateVertexShader", device_->CreateVertexShader(reinterpret_cast<const DWORD*>(kSceneVs), &vertexShader_)) ||
      !check("CreateRenderTarget (small reads)",
             device_->CreateRenderTarget(kSmallRead, kSmallRead, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &smallTarget_,
                                         nullptr)) ||
      !check("CreateOffscreenPlainSurface (small reads)",
             device_->CreateOffscreenPlainSurface(kSmallRead, kSmallRead, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &smallCopy_,
                                                  nullptr))) {
    return false;
  }
  if (depthTexture_ &&
      !check("CreatePixelShader", device_->CreatePixelShader(reinterpret_cast<const DWORD*>(kDepthPs), &depthShader_)) ||
      !check("CreatePixelShader (gamma)", device_->CreatePixelShader(reinterpret_cast<const DWORD*>(kGammaPs), &gammaShader_))) {
    depthTexture_ = false;
  }
  const uint32_t white = 0xffffffffu;
  const TextureLevel level = {&white, 1, 1};
  white_ = createTexture(1, 1, 1, &level);
  if (!white_) return false;
  resetState();
  return true;
}

void D3D9Backend::destroyContext() {
  if (device_) {
    closeWindow();
    for (DWORD i = 0; i < 2; ++i) device_->SetTexture(i, nullptr);
  }
  for (BackendTexture* t : textures_) delete t;
  textures_.clear();
  white_ = font_ = nullptr;
  smallTarget_.Reset();
  smallCopy_.Reset();
  vertexBuffer_.Reset();
  indexBuffer_.Reset();
  vertexStream_ = indexStream_ = {};
  declaration_.Reset();
  vertexShader_.Reset();
  depthShader_.Reset();
  gammaShader_.Reset();
  device_.Reset();
  d3d_.Reset();
  if (library_) FreeLibrary(library_);
  library_ = nullptr;
  hwnd_ = nullptr;
}

// ---------------------------------------------------------------------------------------------
// Window

bool D3D9Backend::openWindow(const WindowParams& params) {
  if (windowOpen_) closeWindow();
  hwnd_ = params.hwnd;
  width_ = params.width;
  height_ = params.height;
  fullscreen_ = params.fullscreen;
  samples_ = std::max<uint32_t>(params.samples, 1);
  wantedMode_ = params.present;
  if (!createTarget()) {
    setStatus(kStatusFailed, "could not create the %ux%u frame buffer", width_, height_);
    destroyTarget();
    return false;
  }
  if (!createSwapChain()) {
    setStatus(kStatusNotPresentable, "CreateAdditionalSwapChain failed");
    destroyTarget();
    return false;
  }
  windowOpen_ = true;
  recreate_ = false;
  resetState();
  bindTarget();
  check("Clear", device_->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, D3DCOLOR_ARGB(255, 0, 0, 0), 1.0f, 0));
  resolveStale_ = true;
  if (swapChain_) {
    setStatus(kStatusOk, "window open, swap chain %ux%u", extentWidth_, extentHeight_);
  } else {
    setStatus(kStatusNotPresentable, "window open, but it has no drawable area: frames are not shown");
  }
  return true;
}

bool D3D9Backend::createTarget() {
  const auto type = static_cast<D3DMULTISAMPLE_TYPE>(samples_ > 1 ? samples_ : 0);
  if (!check("CreateRenderTarget", device_->CreateRenderTarget(width_, height_, D3DFMT_A8R8G8B8, type, 0, FALSE, &colour_, nullptr))) {
    return false;
  }
  if (samples_ > 1 && !check("CreateRenderTarget (resolve)",
                             device_->CreateRenderTarget(width_, height_, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE,
                                                         &resolve_, nullptr))) {
    return false;
  }
  if (samples_ == 1 && depthTexture_) {
    if (check("CreateTexture (INTZ)", device_->CreateTexture(width_, height_, 1, D3DUSAGE_DEPTHSTENCIL, kIntz, D3DPOOL_DEFAULT,
                                                             &depthSource_, nullptr))) {
      return check("GetSurfaceLevel", depthSource_->GetSurfaceLevel(0, &depth_));
    }
    depthTexture_ = false;  // a plain depth buffer then
  }
  return check("CreateDepthStencilSurface",
               device_->CreateDepthStencilSurface(width_, height_, depthFormat_, type, 0, FALSE, &depth_, nullptr));
}

void D3D9Backend::destroyTarget() {
  if (device_) {
    // The device holds on to what is bound: go back to its own 1x1 back buffer.
    ComPtr<IDirect3DSurface9> own;
    if (SUCCEEDED(device_->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &own))) device_->SetRenderTarget(0, own.Get());
    device_->SetDepthStencilSurface(nullptr);
  }
  colour_.Reset();
  resolve_.Reset();
  gammaSource_.Reset();
  depth_.Reset();
  depthSource_.Reset();
  colourCopy_.Reset();
  depthTarget_.Reset();
  depthCopy_.Reset();
}

// The window's swap chain, at its client size. True without one while the window has no area.
bool D3D9Backend::createSwapChain() {
  swapChain_.Reset();
  extentWidth_ = extentHeight_ = 0;
  RECT client = {};
  if (!GetClientRect(hwnd_, &client) || client.right <= 0 || client.bottom <= 0 || IsIconic(hwnd_)) return true;
  D3DPRESENT_PARAMETERS pp = {};
  pp.BackBufferWidth = static_cast<UINT>(client.right);
  pp.BackBufferHeight = static_cast<UINT>(client.bottom);
  pp.BackBufferFormat = D3DFMT_X8R8G8B8;
  pp.BackBufferCount = 1;
  pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
  pp.hDeviceWindow = hwnd_;
  pp.Windowed = TRUE;
  // Without vsync the desktop compositor still shows whole frames, the newest one: that is "mailbox".
  // There is no separate mode for it, so mailbox and immediate are the same call here.
  pp.PresentationInterval = wantedMode_ == PresentMode::Fifo ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
  if (!check("CreateAdditionalSwapChain", device_->CreateAdditionalSwapChain(&pp, &swapChain_))) return false;
  presentMode_ = wantedMode_;
  extentWidth_ = pp.BackBufferWidth;
  extentHeight_ = pp.BackBufferHeight;
  VLOG("swap chain %ux%u, %s (game buffer %ux%u, %ux MSAA%s)", extentWidth_, extentHeight_, presentModeName(presentMode_),
       width_, height_, samples_, fullscreen_ ? ", fullscreen" : ", windowed");
  return true;
}

void D3D9Backend::closeWindow() {
  if (!windowOpen_) return;
  endScene();
  destroyTarget();
  swapChain_.Reset();
  extentWidth_ = extentHeight_ = 0;
  windowOpen_ = false;
}

bool D3D9Backend::windowExtent(uint32_t& width, uint32_t& height) const {
  if (!swapChain_) return false;
  width = extentWidth_;
  height = extentHeight_;
  return true;
}

void D3D9Backend::setPresentMode(PresentMode mode) {
  if (mode == wantedMode_) return;
  wantedMode_ = mode;
  recreate_ = true;  // at the next present
}

// ---------------------------------------------------------------------------------------------
// Frames

void D3D9Backend::bindTarget() {
  device_->SetRenderTarget(0, colour_.Get());  // also resets the viewport and the scissor
  device_->SetDepthStencilSurface(depth_.Get());
  viewDirty_ = true;
}

bool D3D9Backend::ensureScene() {
  if (!inScene_) inScene_ = check("BeginScene", device_->BeginScene());
  return inScene_;
}

void D3D9Backend::endScene() {
  if (inScene_) check("EndScene", device_->EndScene());
  inScene_ = false;
}

void D3D9Backend::beginFrame() {
  if (windowOpen_) ensureScene();
}

IDirect3DSurface9* D3D9Backend::resolved() {
  if (samples_ == 1) return colour_.Get();
  if (resolveStale_) {
    if (!check("StretchRect (resolve)", device_->StretchRect(colour_.Get(), nullptr, resolve_.Get(), nullptr, D3DTEXF_NONE))) {
      return nullptr;
    }
    resolveStale_ = false;
  }
  return resolve_.Get();
}

bool D3D9Backend::present(const Scissor* dst, const Scissor* src, K count) {
  if (!windowOpen_) return false;
  auto notShown = [&] {  // closed, minimised or failed: end the frame, and do not spin
    endScene();
    Sleep(10);
    return false;
  };
  if (!IsWindow(hwnd_) || IsIconic(hwnd_)) return notShown();
  RECT client = {};
  GetClientRect(hwnd_, &client);
  if (recreate_ || !swapChain_ || static_cast<uint32_t>(client.right) != extentWidth_ ||
      static_cast<uint32_t>(client.bottom) != extentHeight_) {
    recreate_ = false;
    endScene();
    if (!createSwapChain() || !swapChain_) return notShown();
  }
  ComPtr<IDirect3DSurface9> back;
  if (!ensureScene() || !check("GetBackBuffer", swapChain_->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &back))) return notShown();
  IDirect3DSurface9* image = resolved();
  if (!image) return notShown();
  if (fullscreen_ || !dst || !src || count == 0) {
    const RECT from = {0, 0, static_cast<LONG>(width_), static_cast<LONG>(height_)};
    const RECT to = {0, 0, static_cast<LONG>(extentWidth_), static_cast<LONG>(extentHeight_)};
    if (!drawCorrected(image, from, back.Get(), to)) {
      check("StretchRect", device_->StretchRect(image, nullptr, back.Get(), nullptr, D3DTEXF_LINEAR));
    }
  } else {
    // Window rectangles in client pixels (the swap chain's size) and buffer rectangles.
    device_->ColorFill(back.Get(), nullptr, D3DCOLOR_XRGB(0, 0, 0));
    for (K i = 0; i < count; ++i) {
      auto cut = [](const Scissor& s, uint32_t w, uint32_t h) {
        return RECT{static_cast<LONG>(std::min<K>(s.x0, w)), static_cast<LONG>(std::min<K>(s.y0, h)),
                    static_cast<LONG>(std::min<K>(s.x1, w)), static_cast<LONG>(std::min<K>(s.y1, h))};
      };
      const RECT from = cut(src[i], width_, height_), to = cut(dst[i], extentWidth_, extentHeight_);
      if (from.right <= from.left || from.bottom <= from.top || to.right <= to.left || to.bottom <= to.top) continue;
      if (drawCorrected(image, from, back.Get(), to)) continue;
      check("StretchRect", device_->StretchRect(image, &from, back.Get(), &to, D3DTEXF_LINEAR));
    }
  }
  if (!overlay_.empty()) drawOverlay(back.Get());
  endScene();
  if (captureArmed_) capture(back.Get());
  HRESULT hr;
  {
    VSLOW("Present");
    hr = swapChain_->Present(nullptr, nullptr, nullptr, nullptr, 0);
  }
  if (!check("Present", hr)) {
    recreate_ = true;
    Sleep(10);
    return false;
  }
  if (hr == S_PRESENT_OCCLUDED) Sleep(10);  // Present does not wait for the screen then
  return true;
}

// ---------------------------------------------------------------------------------------------
// 2D drawing: the overlay and the depth copy

void D3D9Backend::fullScreenState() {
  setRender(D3DRS_ZENABLE, D3DZB_FALSE);
  setRender(D3DRS_ZWRITEENABLE, FALSE);
  setRender(D3DRS_ALPHABLENDENABLE, FALSE);
  setRender(D3DRS_ALPHATESTENABLE, FALSE);
  setRender(D3DRS_FOGENABLE, FALSE);
  setRender(D3DRS_SPECULARENABLE, FALSE);
  setRender(D3DRS_CULLMODE, D3DCULL_NONE);
  setRender(D3DRS_FILLMODE, D3DFILL_SOLID);
  setRender(D3DRS_SCISSORTESTENABLE, FALSE);
  setRender(D3DRS_DEPTHBIAS, 0);
  setRender(D3DRS_COLORWRITEENABLE, 0xf);
  bindSampler(0, 0, 1);  // nearest, no mipmaps
  setStage(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
  setStage(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
  device_->SetVertexShader(nullptr);
  device_->SetPixelShader(nullptr);
  device_->SetFVF(kScreenFvf);
  programDirty_ = true;  // the game's draws set their own again
}

bool D3D9Backend::drawCorrected(IDirect3DSurface9* image, const RECT& from, IDirect3DSurface9* backBuffer, const RECT& to) {
  if (gammaExponent_ == 1.0f) return false;
  // The frame buffer is a surface, which cannot be sampled: copy it into a texture of the same size.
  if (!gammaSource_ && !check("CreateTexture (gamma)", device_->CreateTexture(width_, height_, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
                                                                              D3DPOOL_DEFAULT, &gammaSource_, nullptr))) {
    return false;
  }
  ComPtr<IDirect3DSurface9> copy;
  if (!check("GetSurfaceLevel (gamma)", gammaSource_->GetSurfaceLevel(0, &copy)) ||
      !check("StretchRect (gamma)", device_->StretchRect(image, nullptr, copy.Get(), nullptr, D3DTEXF_NONE))) {
    return false;
  }
  device_->SetDepthStencilSurface(nullptr);
  device_->SetRenderTarget(0, backBuffer);
  fullScreenState();
  setSampler(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
  setSampler(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
  setSampler(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
  setSampler(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
  setTexture(0, gammaSource_.Get());
  device_->SetPixelShader(gammaShader_.Get());
  const float constant[4] = {gammaExponent_, 0, 0, 0};
  device_->SetPixelShaderConstantF(0, constant, 1);
  const float x0 = to.left - 0.5f, y0 = to.top - 0.5f, x1 = to.right - 0.5f, y1 = to.bottom - 0.5f;
  const float u0 = static_cast<float>(from.left) / width_, v0 = static_cast<float>(from.top) / height_;
  const float u1 = static_cast<float>(from.right) / width_, v1 = static_cast<float>(from.bottom) / height_;
  const ScreenVertex quad[4] = {{x0, y0, 0, 1, 0, u0, v0}, {x1, y0, 0, 1, 0, u1, v0}, {x0, y1, 0, 1, 0, u0, v1}, {x1, y1, 0, 1, 0, u1, v1}};
  const bool drawn = check("DrawPrimitiveUP (gamma)", device_->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(ScreenVertex)));
  setTexture(0, nullptr);  // it is a render target again next frame
  bindTarget();
  return drawn;
}

void D3D9Backend::setOverlay(const OverlayVertex* vertices, uint32_t count) {
  overlay_.assign(vertices, vertices + count);
}

void D3D9Backend::drawOverlay(IDirect3DSurface9* backBuffer) {
  if (!font_) {
    std::vector<uint32_t> atlas;
    overlayAtlas(atlas);
    const TextureLevel level = {atlas.data(), kAtlasWidth, kAtlasHeight};
    font_ = createTexture(kAtlasWidth, kAtlasHeight, 1, &level);
    if (!font_) return;
  }
  std::vector<ScreenVertex> vertices(overlay_.size());
  for (size_t i = 0; i < overlay_.size(); ++i) {
    const OverlayVertex& o = overlay_[i];
    vertices[i] = {o.x - 0.5f, o.y - 0.5f, 0.0f, 1.0f, swapRedBlue(o.rgba), o.u, o.v};
  }
  device_->SetDepthStencilSurface(nullptr);
  device_->SetRenderTarget(0, backBuffer);
  fullScreenState();
  setRender(D3DRS_ALPHABLENDENABLE, TRUE);
  setRender(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
  setRender(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
  setTexture(0, font_->texture.Get());
  setStage(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
  setStage(0, D3DTSS_COLORARG2, D3DTA_CURRENT);
  setStage(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
  setStage(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
  setStage(0, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
  setStage(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
  check("DrawPrimitiveUP (overlay)", device_->DrawPrimitiveUP(D3DPT_TRIANGLELIST, static_cast<UINT>(vertices.size() / 3),
                                                              vertices.data(), sizeof(ScreenVertex)));
  bindTarget();
}

void D3D9Backend::capture(IDirect3DSurface9* backBuffer) {
  ComPtr<IDirect3DSurface9> copy;
  D3DLOCKED_RECT lock;
  if (!check("CreateOffscreenPlainSurface (capture)",
             device_->CreateOffscreenPlainSurface(extentWidth_, extentHeight_, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, nullptr)) ||
      !check("GetRenderTargetData (capture)", device_->GetRenderTargetData(backBuffer, copy.Get())) ||
      !check("LockRect (capture)", copy->LockRect(&lock, nullptr, D3DLOCK_READONLY))) {
    return;
  }
  captured_.resize(static_cast<size_t>(extentWidth_) * extentHeight_);
  for (uint32_t y = 0; y < extentHeight_; ++y) {
    swapRedBlue(static_cast<const uint8_t*>(lock.pBits) + static_cast<size_t>(y) * lock.Pitch,
                captured_.data() + static_cast<size_t>(y) * extentWidth_, extentWidth_);
  }
  copy->UnlockRect();
  capturedWidth_ = extentWidth_;
  capturedHeight_ = extentHeight_;
  captureArmed_ = false;
  captureReady_ = true;
}

bool D3D9Backend::takeCapture(std::vector<uint32_t>& rgba, uint32_t& width, uint32_t& height) {
  if (!captureReady_) return false;
  captureReady_ = false;
  rgba.swap(captured_);
  captured_.clear();
  width = capturedWidth_;
  height = capturedHeight_;
  return true;
}

// ---------------------------------------------------------------------------------------------
// Read-back

// The game's flare test reads single pixels every frame: copy just those instead of the whole buffer.
bool D3D9Backend::readPixels(const Rect& area, uint32_t* rgba) {
  if (!windowOpen_ || area.width > kSmallRead || area.height > kSmallRead) return false;
  const RECT from = {static_cast<LONG>(area.x), static_cast<LONG>(area.y), static_cast<LONG>(area.x + area.width),
                     static_cast<LONG>(area.y + area.height)};
  const RECT to = {0, 0, static_cast<LONG>(area.width), static_cast<LONG>(area.height)};
  D3DLOCKED_RECT lock;
  if (!check("StretchRect (small read)", device_->StretchRect(colour_.Get(), &from, smallTarget_.Get(), &to, D3DTEXF_NONE)) ||
      !check("GetRenderTargetData (small read)", device_->GetRenderTargetData(smallTarget_.Get(), smallCopy_.Get())) ||
      !check("LockRect (small read)", smallCopy_->LockRect(&lock, &to, D3DLOCK_READONLY))) {
    return false;
  }
  for (uint32_t y = 0; y < area.height; ++y) {
    swapRedBlue(static_cast<const uint8_t*>(lock.pBits) + static_cast<size_t>(y) * lock.Pitch,
                rgba + static_cast<size_t>(y) * area.width, area.width);
  }
  smallCopy_->UnlockRect();
  return true;
}

bool D3D9Backend::readDepth(std::vector<float>& out) {
  if (!depthSource_) return false;
  if (!depthTarget_ &&
      (!check("CreateRenderTarget (depth copy)", device_->CreateRenderTarget(width_, height_, D3DFMT_R32F, D3DMULTISAMPLE_NONE, 0,
                                                                             FALSE, &depthTarget_, nullptr)) ||
       !check("CreateOffscreenPlainSurface (depth copy)",
              device_->CreateOffscreenPlainSurface(width_, height_, D3DFMT_R32F, D3DPOOL_SYSTEMMEM, &depthCopy_, nullptr)))) {
    depthTarget_.Reset();
    return false;
  }
  if (!ensureScene()) return false;
  device_->SetDepthStencilSurface(nullptr);  // it is about to be sampled
  device_->SetRenderTarget(0, depthTarget_.Get());
  fullScreenState();
  device_->SetPixelShader(depthShader_.Get());
  setTexture(0, depthSource_.Get());
  const float r = static_cast<float>(width_) - 0.5f, b = static_cast<float>(height_) - 0.5f;
  const ScreenVertex quad[4] = {{-0.5f, -0.5f, 0, 1, 0, 0, 0}, {r, -0.5f, 0, 1, 0, 1, 0}, {-0.5f, b, 0, 1, 0, 0, 1}, {r, b, 0, 1, 0, 1, 1}};
  const bool drawn = check("DrawPrimitiveUP (depth copy)", device_->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(ScreenVertex)));
  setTexture(0, nullptr);
  bindTarget();
  D3DLOCKED_RECT lock;
  if (!drawn || !check("GetRenderTargetData (depth)", device_->GetRenderTargetData(depthTarget_.Get(), depthCopy_.Get())) ||
      !check("LockRect (depth)", depthCopy_->LockRect(&lock, nullptr, D3DLOCK_READONLY))) {
    return false;
  }
  for (uint32_t y = 0; y < height_; ++y) {
    memcpy(out.data() + static_cast<size_t>(y) * width_, static_cast<const uint8_t*>(lock.pBits) + static_cast<size_t>(y) * lock.Pitch,
           static_cast<size_t>(width_) * 4);
  }
  depthCopy_->UnlockRect();
  return true;
}

bool D3D9Backend::readBack(Readback& out) {
  if (!windowOpen_) return false;
  const size_t pixels = static_cast<size_t>(width_) * height_;
  if (!colourCopy_ && !check("CreateOffscreenPlainSurface (read-back)",
                             device_->CreateOffscreenPlainSurface(width_, height_, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &colourCopy_,
                                                                  nullptr))) {
    return false;
  }
  IDirect3DSurface9* image = resolved();
  D3DLOCKED_RECT lock;
  if (!image || !check("GetRenderTargetData", device_->GetRenderTargetData(image, colourCopy_.Get())) ||
      !check("LockRect (read-back)", colourCopy_->LockRect(&lock, nullptr, D3DLOCK_READONLY))) {
    return false;
  }
  colourRead_.resize(pixels);
  for (uint32_t y = 0; y < height_; ++y) {
    swapRedBlue(static_cast<const uint8_t*>(lock.pBits) + static_cast<size_t>(y) * lock.Pitch,
                colourRead_.data() + static_cast<size_t>(y) * width_, width_);
  }
  colourCopy_->UnlockRect();
  // D3D9 cannot read a multisampled depth buffer; the game never asks (the flare test reads colour).
  depthRead_.resize(pixels);
  if (!readDepth(depthRead_)) std::fill(depthRead_.begin(), depthRead_.end(), 1.0f);  // the far plane
  out.colour = reinterpret_cast<const unsigned char*>(colourRead_.data());
  out.depth = reinterpret_cast<const unsigned char*>(depthRead_.data());
  out.depthFormat = Readback::kFloat32;
  return true;
}

}  // namespace srdd
