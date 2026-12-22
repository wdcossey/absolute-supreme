// Drawing on Direct3D 9: srShader's decoded state (core/shader_state.hpp) as render and texture stage
// states, draws and clears. Every state goes through a cache, so only changes reach the runtime.
#include <algorithm>
#include <cstddef>
#include <cstring>

#include "d3d9_backend.hpp"
#include "log.hpp"

namespace srdd {
namespace {

D3DBLEND srcFactor(uint32_t v) {  // srShader bits 13-14
  static constexpr D3DBLEND kTable[4] = {D3DBLEND_ZERO, D3DBLEND_ONE, D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA};
  return kTable[v & 3];
}

D3DBLEND dstFactor(uint32_t v) {  // srShader bits 5-7 (6 and 7 are folded into 2 and 0 by the core)
  static constexpr D3DBLEND kTable[8] = {D3DBLEND_ZERO,     D3DBLEND_ONE,         D3DBLEND_SRCCOLOR, D3DBLEND_INVSRCCOLOR,
                                         D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA, D3DBLEND_SRCCOLOR, D3DBLEND_ZERO};
  return kTable[v & 7];
}

UINT primitiveCount(K primitive, uint32_t vertices) {
  switch (primitive) {
    case 0: return vertices;
    case 1: return vertices >= 2 ? vertices - 1 : 0;
    case 2: return vertices / 2;
    case 3:
    case 4: return vertices >= 3 ? vertices - 2 : 0;
    default: return vertices / 3;
  }
}

D3DPRIMITIVETYPE primitiveType(K primitive) {
  static constexpr D3DPRIMITIVETYPE kTable[6] = {D3DPT_POINTLIST,     D3DPT_LINESTRIP,   D3DPT_LINELIST,
                                                 D3DPT_TRIANGLESTRIP, D3DPT_TRIANGLEFAN, D3DPT_TRIANGLELIST};
  return kTable[primitive <= 5 ? primitive : 5];
}

DWORD floatBits(float f) {
  DWORD d;
  memcpy(&d, &f, 4);
  return d;
}

}  // namespace

D3DCOLOR d3dColour(const float* rgba) {
  auto byte = [](float v) { return static_cast<DWORD>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
  return D3DCOLOR_ARGB(byte(rgba[3]), byte(rgba[0]), byte(rgba[1]), byte(rgba[2]));
}

// ---------------------------------------------------------------------------------------------
// State cache

void D3D9Backend::setRender(D3DRENDERSTATETYPE state, DWORD value) {
  if (render_[state] == value) return;
  render_[state] = value;
  device_->SetRenderState(state, value);
}

void D3D9Backend::setStage(DWORD stage, D3DTEXTURESTAGESTATETYPE state, DWORD value) {
  if (stage_[stage][state] == value) return;
  stage_[stage][state] = value;
  device_->SetTextureStageState(stage, state, value);
}

void D3D9Backend::setSampler(DWORD stage, D3DSAMPLERSTATETYPE state, DWORD value) {
  if (sampler_[stage][state] == value) return;
  sampler_[stage][state] = value;
  device_->SetSamplerState(stage, state, value);
}

void D3D9Backend::setTexture(DWORD stage, IDirect3DTexture9* texture) {
  if (bound_[stage] == texture) return;
  bound_[stage] = texture;
  device_->SetTexture(stage, texture);
}

void D3D9Backend::resetState() {
  std::fill(std::begin(render_), std::end(render_), kUnknown);
  for (auto& s : stage_) std::fill(std::begin(s), std::end(s), kUnknown);
  for (auto& s : sampler_) std::fill(std::begin(s), std::end(s), kUnknown);
  for (DWORD i = 0; i < 2; ++i) {
    bound_[i] = nullptr;
    device_->SetTexture(i, nullptr);
  }
  programDirty_ = viewDirty_ = constantsDirty_ = true;
  setRender(D3DRS_LIGHTING, FALSE);
  setRender(D3DRS_DITHERENABLE, FALSE);
  setRender(D3DRS_STENCILENABLE, FALSE);
  setRender(D3DRS_FOGTABLEMODE, D3DFOG_NONE);   // the vertex shader's fog output
  setRender(D3DRS_FOGVERTEXMODE, D3DFOG_NONE);
  setRender(D3DRS_SLOPESCALEDEPTHBIAS, 0);
  setRender(D3DRS_MULTISAMPLEANTIALIAS, TRUE);
}

// ---------------------------------------------------------------------------------------------
// srShader as fixed-function state, the way srDD_DirectX7 sets it

void D3D9Backend::applyShaderState(const DrawState& state) {
  const ShaderState& s = state.shader;
  setRender(D3DRS_ZENABLE, D3DZB_TRUE);
  setRender(D3DRS_ZFUNC, s.depthFunc + 1u);  // srShader order = D3DCMP_* - 1
  setRender(D3DRS_ZWRITEENABLE, s.depthWrite ? TRUE : FALSE);
  setRender(D3DRS_COLORWRITEENABLE,
            s.colourWrite ? D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE : 0);
  setRender(D3DRS_ALPHABLENDENABLE, s.blend ? TRUE : FALSE);
  if (s.blend) {
    setRender(D3DRS_SRCBLEND, srcFactor(s.srcBlend));
    setRender(D3DRS_DESTBLEND, dstFactor(s.dstBlend));
  }
  static constexpr DWORD kCull[3] = {D3DCULL_NONE, D3DCULL_CCW, D3DCULL_CW};  // front faces are clockwise
  static constexpr DWORD kFill[3] = {D3DFILL_POINT, D3DFILL_WIREFRAME, D3DFILL_SOLID};
  setRender(D3DRS_CULLMODE, kCull[std::min<uint32_t>(state.cull, 2)]);
  setRender(D3DRS_FILLMODE, kFill[std::min<uint32_t>(state.polygon, 2)]);
  // ZBIAS steps (bigger = nearer) as steps of the 24-bit depth buffer.
  setRender(D3DRS_DEPTHBIAS, floatBits(static_cast<float>(-state.depthBias) / 16777216.0f));

  const bool plain = state.constantColour;  // the edges pass: one colour, nothing else
  setRender(D3DRS_ALPHATESTENABLE, !plain && s.alphaTest ? TRUE : FALSE);
  if (!plain && s.alphaTest) {
    setRender(D3DRS_ALPHAFUNC, D3DCMP_NOTEQUAL);
    setRender(D3DRS_ALPHAREF, s.alphaTest == 2 ? 255 : 0);
  }
  setRender(D3DRS_SPECULARENABLE, !plain && s.specular ? TRUE : FALSE);
  setRender(D3DRS_FOGENABLE, !plain && s.fog ? TRUE : FALSE);
  if (!plain && s.fog) {
    const float fog[4] = {state.fogColour.x, state.fogColour.y, state.fogColour.z, 0.0f};
    setRender(D3DRS_FOGCOLOR, d3dColour(fog));
  }

  // Stage 0. CURRENT is the diffuse colour in the first stage.
  DWORD colourOp = D3DTOP_SELECTARG2, alphaOp = D3DTOP_SELECTARG2, arg1 = D3DTA_TEXTURE;
  if (plain) {
    setRender(D3DRS_TEXTUREFACTOR, d3dColour(state.lineColour));
    arg1 = D3DTA_TFACTOR;
    colourOp = alphaOp = D3DTOP_SELECTARG1;
  } else if (s.texture) {
    colourOp = s.stage0 == 0 ? D3DTOP_SELECTARG1 : s.stage0 == 1 ? D3DTOP_MODULATE : D3DTOP_ADD;
    alphaOp = s.stage0 == 1 ? D3DTOP_MODULATE : D3DTOP_SELECTARG1;
  }
  setStage(0, D3DTSS_COLORARG1, arg1);
  setStage(0, D3DTSS_COLORARG2, D3DTA_CURRENT);
  setStage(0, D3DTSS_COLOROP, colourOp);
  setStage(0, D3DTSS_ALPHAARG1, arg1);
  setStage(0, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
  setStage(0, D3DTSS_ALPHAOP, alphaOp);

  // Stage 1 (detail texture), srShader's colour ops 1-8 and alpha ops 0-3.
  if (plain || !s.texture || !s.stage1) {
    setStage(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    setStage(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    return;
  }
  static constexpr DWORD kColourOps[9] = {D3DTOP_SELECTARG2, D3DTOP_SELECTARG1, D3DTOP_MODULATE,
                                          D3DTOP_ADDSMOOTH,  D3DTOP_ADD,        D3DTOP_SUBTRACT,
                                          D3DTOP_SUBTRACT,   D3DTOP_BLENDTEXTUREALPHA, D3DTOP_BLENDCURRENTALPHA};
  static constexpr DWORD kAlphaOps[4] = {D3DTOP_SELECTARG2, D3DTOP_SELECTARG1, D3DTOP_MODULATE, D3DTOP_ADDSMOOTH};
  const bool swapped = s.stage1Colour == 6;  // current - texture; 5 is texture - current
  setStage(1, D3DTSS_COLORARG1, swapped ? D3DTA_CURRENT : D3DTA_TEXTURE);
  setStage(1, D3DTSS_COLORARG2, swapped ? D3DTA_TEXTURE : D3DTA_CURRENT);
  setStage(1, D3DTSS_COLOROP, kColourOps[s.stage1Colour <= 8 ? s.stage1Colour : 0]);
  setStage(1, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
  setStage(1, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
  setStage(1, D3DTSS_ALPHAOP, kAlphaOps[s.stage1Alpha <= 3 ? s.stage1Alpha : 0]);
}

// Viewport, scissor and the vertex shader's constants. False if nothing of the viewport is on the target.
bool D3D9Backend::applyView(const DrawState& state) {
  // D3D9 refuses a viewport that leaves the render target, so it is cut to the target and the
  // projection scaled to make up for it.
  const ViewPort& vp = state.viewport;
  if (vp.x >= width_ || vp.y >= height_) return false;
  D3DVIEWPORT9 v = {};
  v.X = vp.x;
  v.Y = vp.y;
  v.Width = std::min<DWORD>(vp.width, width_ - vp.x);
  v.Height = std::min<DWORD>(vp.height, height_ - vp.y);
  v.MinZ = static_cast<float>(std::clamp(vp.nearZ, 0.0, 1.0));
  v.MaxZ = static_cast<float>(std::clamp(vp.farZ, 0.0, 1.0));
  const RECT r = {static_cast<LONG>(state.scissor.x), static_cast<LONG>(state.scissor.y),
                  static_cast<LONG>(state.scissor.x + state.scissor.width),
                  static_cast<LONG>(state.scissor.y + state.scissor.height)};
  if (viewDirty_ || memcmp(&v, &viewport_, sizeof(v)) != 0) {
    viewport_ = v;
    device_->SetViewport(&v);
  }
  if (viewDirty_ || memcmp(&r, &scissor_, sizeof(r)) != 0) {
    scissor_ = r;
    device_->SetScissorRect(&r);
  }
  viewDirty_ = false;
  setRender(D3DRS_SCISSORTESTENABLE, TRUE);

  // clip = M * v, M row-major. z goes from -w..w to 0..w. The offsets keep the viewport's own left and
  // top edge in place when it was cut, and move everything half a pixel up and left: D3D9 has pixel
  // centres at whole coordinates, GL, Vulkan and D3D10+ at halves.
  const float w = static_cast<float>(v.Width), h = static_cast<float>(v.Height);
  const float sx = vp.width / w, sy = vp.height / h;
  const float ox = sx - 1.0f - 1.0f / w, oy = 1.0f - sy + 1.0f / h;
  const float* m = state.projection;
  float c[20] = {};
  for (int i = 0; i < 4; ++i) {
    c[i] = sx * m[i] + ox * m[12 + i];
    c[4 + i] = sy * m[4 + i] + oy * m[12 + i];
    c[8 + i] = 0.5f * (m[8 + i] + m[12 + i]);
    c[12 + i] = m[12 + i];
  }
  c[16] = state.shader.stage1Uv1 ? 1.0f : 0.0f;
  if (constantsDirty_ || memcmp(c, constants_, sizeof(c)) != 0) {
    memcpy(constants_, c, sizeof(c));
    constantsDirty_ = false;
    device_->SetVertexShaderConstantF(0, c, 5);
  }
  return true;
}

// ---------------------------------------------------------------------------------------------
// Vertex and index streams

bool D3D9Backend::lockVertices(uint32_t count, Vertex*& out) {
  const uint32_t stride = sizeof(Vertex);
  if (!vertexBuffer_ || count > vertexStream_.size) {
    const uint32_t size = std::max<uint32_t>(count, 65536);
    vertexBuffer_.Reset();
    vertexStream_ = {};
    programDirty_ = true;
    if (!check("CreateVertexBuffer", device_->CreateVertexBuffer(size * stride, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0,
                                                                 D3DPOOL_DEFAULT, &vertexBuffer_, nullptr))) {
      return false;
    }
    vertexStream_.size = size;
  }
  DWORD flags = D3DLOCK_NOOVERWRITE;
  if (vertexStream_.offset == 0 || vertexStream_.offset + count > vertexStream_.size) {
    vertexStream_.offset = 0;
    flags = D3DLOCK_DISCARD;
  }
  void* p = nullptr;
  if (!check("vertex buffer Lock", vertexBuffer_->Lock(vertexStream_.offset * stride, count * stride, &p, flags))) return false;
  firstVertex_ = vertexStream_.offset;
  vertexStream_.offset += count;
  out = static_cast<Vertex*>(p);
  return true;
}

bool D3D9Backend::lockIndices(uint32_t count, uint32_t*& out) {
  if (!indexBuffer_ || count > indexStream_.size) {
    const uint32_t size = std::max<uint32_t>(count, 262144);
    indexBuffer_.Reset();
    indexStream_ = {};
    programDirty_ = true;
    if (!check("CreateIndexBuffer", device_->CreateIndexBuffer(size * 4, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, D3DFMT_INDEX32,
                                                               D3DPOOL_DEFAULT, &indexBuffer_, nullptr))) {
      return false;
    }
    indexStream_.size = size;
  }
  DWORD flags = D3DLOCK_NOOVERWRITE;
  if (indexStream_.offset == 0 || indexStream_.offset + count > indexStream_.size) {
    indexStream_.offset = 0;
    flags = D3DLOCK_DISCARD;
  }
  void* p = nullptr;
  if (!check("index buffer Lock", indexBuffer_->Lock(indexStream_.offset * 4, count * 4, &p, flags))) return false;
  firstIndex_ = indexStream_.offset;
  indexStream_.offset += count;
  out = static_cast<uint32_t*>(p);
  return true;
}

// ---------------------------------------------------------------------------------------------
// Draws and clears

bool D3D9Backend::beginDraw(const DrawState& state, uint32_t vertices, uint32_t indices, DrawBuffers& out) {
  if (!windowOpen_ || !ensureScene() || !applyView(state)) return false;
  applyShaderState(state);
  for (DWORD i = 0; i < 2; ++i) {
    const BackendTexture* t = state.textures[i] ? state.textures[i] : white_;
    setTexture(i, t->texture.Get());
    bindSampler(i, state.samplerModes[i], state.anisotropy);
  }
  lastModes_ = state.samplerModes[0];
  lastAnisotropy_ = state.anisotropy;

  primitive_ = state.primitive;
  drawVertices_ = vertices;
  drawIndices_ = indices;
  points_ = state.primitive == 0 && indices > 0;  // no indexed point lists in D3D9
  if (points_) {
    pointVertices_.resize(vertices);
    pointIndices_.resize(indices);
    out.vertices = pointVertices_.data();
    out.indices = pointIndices_.data();
    return true;
  }
  if (!lockVertices(vertices, out.vertices)) return false;
  if (indices && !lockIndices(indices, out.indices)) {
    vertexBuffer_->Unlock();
    return false;
  }
  return true;
}

void D3D9Backend::endDraw() {
  if (points_) {
    Vertex* v = nullptr;
    if (!lockVertices(drawIndices_, v)) return;
    for (uint32_t i = 0; i < drawIndices_; ++i) v[i] = pointVertices_[pointIndices_[i]];
    drawVertices_ = drawIndices_;
    drawIndices_ = 0;
  }
  vertexBuffer_->Unlock();
  if (drawIndices_) indexBuffer_->Unlock();
  if (programDirty_) {
    programDirty_ = false;
    device_->SetVertexShader(vertexShader_.Get());
    device_->SetPixelShader(nullptr);
    device_->SetVertexDeclaration(declaration_.Get());
    device_->SetStreamSource(0, vertexBuffer_.Get(), 0, sizeof(Vertex));
    device_->SetIndices(indexBuffer_.Get());
  }
  const UINT count = primitiveCount(primitive_, drawIndices_ ? drawIndices_ : drawVertices_);
  if (!count) return;
  const D3DPRIMITIVETYPE type = primitiveType(primitive_);
  if (drawIndices_) {
    check("DrawIndexedPrimitive", device_->DrawIndexedPrimitive(type, static_cast<INT>(firstVertex_), 0, drawVertices_, firstIndex_, count));
  } else {
    check("DrawPrimitive", device_->DrawPrimitive(type, firstVertex_, count));
  }
  resolveStale_ = true;
}

void D3D9Backend::clear(const Rect& rect, const float* rgba, const float* depth) {
  if (!windowOpen_ || !ensureScene()) return;
  // Clear is cut to the viewport and the scissor: open both, the rectangle says what to clear.
  const D3DVIEWPORT9 all = {0, 0, width_, height_, 0.0f, 1.0f};
  device_->SetViewport(&all);
  viewDirty_ = true;
  setRender(D3DRS_SCISSORTESTENABLE, FALSE);
  const D3DRECT r = {static_cast<LONG>(rect.x), static_cast<LONG>(rect.y), static_cast<LONG>(rect.x + rect.width),
                     static_cast<LONG>(rect.y + rect.height)};
  const DWORD flags = (rgba ? D3DCLEAR_TARGET : 0u) | (depth ? D3DCLEAR_ZBUFFER : 0u);
  check("Clear", device_->Clear(1, &r, flags, rgba ? d3dColour(rgba) : 0, depth ? *depth : 1.0f, 0));
  resolveStale_ = true;
}

}  // namespace srdd
