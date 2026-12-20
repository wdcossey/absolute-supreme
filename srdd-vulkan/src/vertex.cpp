#include "vertex.hpp"

#include <cstring>
#include <initializer_list>

namespace srdd {
namespace {

inline uint8_t toByte(float v) {
  if (!(v > 0.0f)) return 0;  // also NaN
  if (v >= 1.0f) return 255;
  return static_cast<uint8_t>(v * 255.0f + 0.5f);
}

inline float readFloat(const unsigned char* p, K type, K component) {
  if (type == 0) return static_cast<float>(p[component]) * (1.0f / 255.0f);
  float v;
  memcpy(&v, p + component * 4, 4);
  return v;
}

inline uint8_t readByte(const unsigned char* p, K type, K component) {
  if (type == 0) return p[component];
  float v;
  memcpy(&v, p + component * 4, 4);
  return toByte(v);
}

struct Source {
  const unsigned char* base = nullptr;
  K stride = 0;
  K components = 0;
  K type = 1;
  const unsigned char* at(uint32_t i) const { return base + static_cast<size_t>(stride) * i; }
};

Source source(const VertexArrayInfo& info, int i, uint32_t first) {
  Source s;
  s.base = static_cast<const unsigned char*>(info.data[i]);
  s.stride = info.stride[i];
  s.components = info.components[i];
  s.type = info.type[i] == 0 ? 0 : 1;
  if (s.stride) s.base += static_cast<size_t>(s.stride) * first;
  return s;
}

}  // namespace

bool hasArray(const VertexArrayInfo& info, int i) {
  // Positions are always there: the game sends mask 0x12 (diffuse + uv0) for its geometry, bit 0 clear,
  // and DX7's setVertexArrayInfo (0x10006630) never tests bit 0.
  const bool enabled = i == kPosition || (info.mask & (1u << i));
  return enabled && info.data[i] && info.components[i] > 0;
}

void convertVertices(const VertexArrayInfo& info, uint32_t first, uint32_t count, Vertex* out) {
  // Defaults: position (0, 0, 0, 1), white, no specular, no fog, uv (0, 0).
  for (uint32_t v = 0; v < count; ++v) {
    Vertex& o = out[v];
    o.position[0] = o.position[1] = o.position[2] = 0.0f;
    o.position[3] = 1.0f;
    o.diffuse[0] = o.diffuse[1] = o.diffuse[2] = o.diffuse[3] = 255;
    o.specular[0] = o.specular[1] = o.specular[2] = 0;
    o.specular[3] = 255;
    o.uv0[0] = o.uv0[1] = o.uv1[0] = o.uv1[1] = 0.0f;
  }

  if (hasArray(info, kPosition)) {
    const Source s = source(info, kPosition, first);
    const K n = s.components > 4 ? 4 : s.components;
    for (uint32_t v = 0; v < count; ++v) {
      const unsigned char* p = s.at(v);
      for (K c = 0; c < n; ++c) out[v].position[c] = readFloat(p, s.type, c);
    }
  }

  if (hasArray(info, kDiffuse)) {
    const Source s = source(info, kDiffuse, first);
    const K n = s.components > 4 ? 4 : s.components;
    uint8_t constant[4] = {255, 255, 255, 255};
    // Byte colours are R, G, B, A in memory: GL reads them that way, and DX7 converts byte 0 to red.
    for (K c = 0; c < n; ++c) constant[c] = readByte(s.base, s.type, c);
    for (uint32_t v = 0; v < count; ++v) {
      if (s.stride) {
        const unsigned char* p = s.at(v);
        for (K c = 0; c < n; ++c) out[v].diffuse[c] = readByte(p, s.type, c);
      } else {
        memcpy(out[v].diffuse, constant, 4);
      }
    }
  }

  if (hasArray(info, kSpecular)) {
    const Source s = source(info, kSpecular, first);
    // RGB, plus the fog factor in the 4th component when there are four (DX7: specular.w is fog).
    const K n = s.components > 4 ? 4 : s.components;
    for (uint32_t v = 0; v < count; ++v) {
      const unsigned char* p = s.stride ? s.at(v) : s.base;
      for (K c = 0; c < n; ++c) out[v].specular[c] = readByte(p, s.type, c);
    }
  }

  if (hasArray(info, kFog)) {  // the Renderer path points this at specular + 12 (spec 4.3)
    const Source s = source(info, kFog, first);
    for (uint32_t v = 0; v < count; ++v) out[v].specular[3] = readByte(s.stride ? s.at(v) : s.base, s.type, 0);
  }

  for (int i : {kUv0, kUv1}) {
    if (!hasArray(info, i)) continue;
    const Source s = source(info, i, first);
    const K n = s.components > 2 ? 2 : s.components;
    for (uint32_t v = 0; v < count; ++v) {
      const unsigned char* p = s.stride ? s.at(v) : s.base;  // GL decides this on the colour stride (spec 2.3)
      float* uv = i == kUv0 ? out[v].uv0 : out[v].uv1;
      for (K c = 0; c < n; ++c) uv[c] = readFloat(p, s.type, c);
    }
  }
}

bool indexRange(K indexType, const void* indices, uint32_t count, uint32_t& lowest, uint32_t& highest) {
  lowest = 0xffffffffu;
  highest = 0;
  auto scan = [&](const auto* p) {
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t v = p[i];
      if (v < lowest) lowest = v;
      if (v > highest) highest = v;
    }
  };
  switch (indexType) {
    case 0: scan(static_cast<const uint8_t*>(indices)); break;
    case 1: scan(static_cast<const uint16_t*>(indices)); break;
    case 2: scan(static_cast<const uint32_t*>(indices)); break;
    default: return false;
  }
  if (count == 0) lowest = highest = 0;
  return true;
}

void rebaseIndices(K indexType, const void* indices, uint32_t count, uint32_t base, uint32_t* out) {
  auto copy = [&](const auto* p) {
    for (uint32_t i = 0; i < count; ++i) out[i] = static_cast<uint32_t>(p[i]) - base;
  };
  switch (indexType) {
    case 0: copy(static_cast<const uint8_t*>(indices)); break;
    case 1: copy(static_cast<const uint16_t*>(indices)); break;
    default: copy(static_cast<const uint32_t*>(indices)); break;
  }
}

}  // namespace srdd
