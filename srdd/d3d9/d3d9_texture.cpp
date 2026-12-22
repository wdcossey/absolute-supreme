// Textures and samplers on Direct3D 9. The core has checked the sizes and prepared the levels
// (core/texture_rules.hpp). Pixels arrive as RGBA8 and are stored as A8R8G8B8, which every GPU has.
#include <algorithm>

#include "d3d9_backend.hpp"
#include "log.hpp"

namespace srdd {

void swapRedBlue(const void* src, void* dst, size_t pixels) {
  const auto* s = static_cast<const uint32_t*>(src);
  auto* d = static_cast<uint32_t*>(dst);
  for (size_t i = 0; i < pixels; ++i) d[i] = swapRedBlue(s[i]);
}

void D3D9Backend::bindSampler(DWORD stage, K modes, uint32_t anisotropy) {
  const bool linearMin = ((modes >> 6) & 3) != 0;
  // Anisotropic filtering only where the game filters linearly: nearest stays nearest.
  const bool anisotropic = linearMin && anisotropy > 1;
  const K mip = (modes >> 8) & 3;
  setSampler(stage, D3DSAMP_MAGFILTER, ((modes >> 4) & 3) ? D3DTEXF_LINEAR : D3DTEXF_POINT);
  setSampler(stage, D3DSAMP_MINFILTER, anisotropic ? D3DTEXF_ANISOTROPIC : linearMin ? D3DTEXF_LINEAR : D3DTEXF_POINT);
  setSampler(stage, D3DSAMP_MIPFILTER, mip == 0 ? D3DTEXF_NONE : mip == 2 ? D3DTEXF_LINEAR : D3DTEXF_POINT);
  setSampler(stage, D3DSAMP_MAXANISOTROPY, anisotropic ? anisotropy : 1);
  setSampler(stage, D3DSAMP_ADDRESSU, ((modes >> 10) & 3) == 1 ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
  setSampler(stage, D3DSAMP_ADDRESSV, ((modes >> 12) & 3) == 1 ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
}

BackendTexture* D3D9Backend::createTexture(uint32_t width, uint32_t height, uint32_t levels, const TextureLevel* data) {
  VSLOW("createTexture (D3D9)");
  if (!device_) return nullptr;
  // Filled in system memory and copied over; the runtime keeps the copy in order with the draws.
  ComPtr<IDirect3DTexture9> staging, texture;
  if (!check("CreateTexture (staging)", device_->CreateTexture(width, height, levels, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM,
                                                               &staging, nullptr)) ||
      !check("CreateTexture", device_->CreateTexture(width, height, levels, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &texture,
                                                     nullptr))) {
    return nullptr;
  }
  for (uint32_t level = 0; level < levels; ++level) {
    const TextureLevel& l = data[level];
    if (!l.data) continue;
    D3DLOCKED_RECT lock;
    if (!check("texture LockRect", staging->LockRect(level, &lock, nullptr, 0))) return nullptr;
    for (uint32_t y = 0; y < l.height; ++y) {
      swapRedBlue(static_cast<const uint8_t*>(l.data) + static_cast<size_t>(y) * l.width * 4,
                  static_cast<uint8_t*>(lock.pBits) + static_cast<size_t>(y) * lock.Pitch, l.width);
    }
    staging->UnlockRect(level);
  }
  if (!check("UpdateTexture", device_->UpdateTexture(staging.Get(), texture.Get()))) return nullptr;
  auto* t = new BackendTexture{texture, width, height, levels};
  textures_.insert(t);
  return t;
}

bool D3D9Backend::updateTexture(BackendTexture* t, uint32_t level, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                                const void* pixels, uint32_t pitch) {
  if (!t || level >= t->levels || !device_) return false;
  ComPtr<IDirect3DSurface9> staging, target;
  if (!check("CreateOffscreenPlainSurface", device_->CreateOffscreenPlainSurface(width, height, D3DFMT_A8R8G8B8,
                                                                                 D3DPOOL_SYSTEMMEM, &staging, nullptr)) ||
      !check("GetSurfaceLevel", t->texture->GetSurfaceLevel(level, &target))) {
    return false;
  }
  D3DLOCKED_RECT lock;
  if (!check("update LockRect", staging->LockRect(&lock, nullptr, 0))) return false;
  for (uint32_t row = 0; row < height; ++row) {
    swapRedBlue(static_cast<const uint8_t*>(pixels) + static_cast<size_t>(row) * pitch,
                static_cast<uint8_t*>(lock.pBits) + static_cast<size_t>(row) * lock.Pitch, width);
  }
  staging->UnlockRect();
  const POINT at = {static_cast<LONG>(x), static_cast<LONG>(y)};
  return check("UpdateSurface", device_->UpdateSurface(staging.Get(), nullptr, target.Get(), &at));
}

void D3D9Backend::destroyTexture(BackendTexture* t) {
  if (!t) return;
  for (DWORD i = 0; i < 2; ++i) {
    if (bound_[i] == t->texture.Get()) setTexture(i, nullptr);  // a later texture may get the same address
  }
  textures_.erase(t);
  delete t;  // the runtime keeps it alive until the GPU is done with it
}

}  // namespace srdd
