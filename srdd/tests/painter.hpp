// Shared by the render and feature tests: srShader words, client meshes as sr.dll builds them, and
// Painter, which drives a frame the way sr.dll does and reads pixels back through bufferOp.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "harness.hpp"

namespace harness {

using namespace srdd;


// srShader words (spec 3.10).
constexpr K kDepthLess = 1, kDepthLessEqual = 3, kDepthAlways = 7;
constexpr K kDither = 1u << 24;

inline K shaderWord(K depthFunc, bool depthWrite, bool colourWrite, K src, K dst, bool alphaTest = false) {
  return depthFunc | (depthWrite ? 8u : 0u) | (colourWrite ? 16u : 0u) | dst << 5 | 1u << 10 /* modulate */ | src << 13 |
         (alphaTest ? 1u << 23 : 0u) | kDither;
}
inline const K kOpaque = shaderWord(kDepthLessEqual, true, true, 1, 0);  // sr.dll's default without texturing

struct Rgb {
  int r, g, b;
};

inline bool matches(K pixel, Rgb c, int tolerance = 3) {
  const int r = static_cast<int>(pixel & 0xff), g = static_cast<int>((pixel >> 8) & 0xff),
            b = static_cast<int>((pixel >> 16) & 0xff);
  return std::abs(r - c.r) <= tolerance && std::abs(g - c.g) <= tolerance && std::abs(b - c.b) <= tolerance;
}

// Client-side geometry, as sr.dll's callers build it: separate arrays plus a VertexArrayInfo.
struct Mesh {
  std::vector<float> position;  // x y z w
  std::vector<float> colour;    // r g b a
  std::vector<float> specular;  // r g b fog
  std::vector<float> uv;
  VertexArrayInfo info = {};

  void add(float x, float y, float z, const float rgba[4], float u = 0, float v = 0) {
    position.insert(position.end(), {x, y, z, 1.0f});
    colour.insert(colour.end(), rgba, rgba + 4);
    uv.insert(uv.end(), {u, v});
  }
  const VertexArrayInfo* arrays() {
    info = {};
    info.mask = 1 | 2 | 16;
    info.vertexCount = static_cast<K>(position.size() / 4);
    info.clip = 0x3f;
    info.components[0] = 4, info.type[0] = 1, info.stride[0] = 16, info.data[0] = position.data();
    info.components[1] = 4, info.type[1] = 1, info.stride[1] = 16, info.data[1] = colour.data();
    info.components[4] = 2, info.type[4] = 1, info.stride[4] = 8, info.data[4] = uv.data();
    if (!specular.empty()) {
      info.mask |= 4 | 8;  // the Renderer path: specular float4, fog = specular + 12 (spec 4.3)
      info.components[2] = 4, info.type[2] = 1, info.stride[2] = 16, info.data[2] = specular.data();
      info.components[3] = 1, info.type[3] = 1, info.stride[3] = 16, info.data[3] = specular.data() + 3;
    }
    return &info;
  }
};

inline const float kRed[4] = {1, 0, 0, 1}, kGreen[4] = {0, 1, 0, 1}, kBlue[4] = {0, 0, 1, 1}, kYellow[4] = {1, 1, 0, 1};

class Painter {
 public:
  Painter(Device* d, const OpenInfo& open, HWND hwnd) : d_(d), w_(open.width), h_(open.height), hwnd_(hwnd) {}

  // A frame as sr.dll starts one: beginFrame, view state, clear.
  void begin(float r, float g, float b) {
    pump();
    d_->beginFrame();
    reset();
    clear(r, g, b, 3);
  }
  void reset() {
    const ViewPort viewport = {0, 0, w_, h_, 0.0, 1.0};
    d_->setViewPort(&viewport);
    const Scissor all = {0, 0, w_, h_};
    d_->setScissor(&all);
    projection(identity());
    d_->setCullMode(0);
    d_->setPolygonMode(2);
    d_->setPolygonOffset(0);
    shader(kOpaque);
  }
  void clear(float r, float g, float b, K flags, double depth = 1.0) {
    ClearValues values = {};
    values.r = r, values.g = g, values.b = b, values.a = 1.0f, values.depth = depth;
    d_->setClearValues(&values);
    const BufferFlags f = {flags};
    d_->clearBuffers(&f);
  }
  void end() {
    d_->endFrame();
    d_->flushFrame();
    RECT client = {};
    GetClientRect(hwnd_, &client);
    const Scissor dst = {0, 0, static_cast<K>(client.right), static_cast<K>(client.bottom)};
    const Scissor src = {0, 0, w_, h_};
    d_->flipFrame(&dst, &src, 1);
    Statistics stats;
    d_->getStatistics(&stats);
  }
  void shader(K bits) {
    const Shader s = {bits};
    d_->setShader(&s);
  }
  static Matrix4 identity() { return {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}; }
  void projection(const Matrix4& m, K type = 4) { d_->setProjectionMatrix(&m, type); }

  // Triangles (prim 5) with u32 indices: the common sr.dll draw.
  void draw(Mesh& mesh, const std::vector<unsigned long>& indices, K primitive = 5) {
    d_->setVertexArrayInfo(mesh.arrays());
    d_->drawElements(primitive, static_cast<K>(indices.size()), 2, indices.data());
  }
  // A screen-filling quad (two triangles) at depth z, in NDC with the identity projection.
  void quad(float x0, float y0, float x1, float y1, float z, const float rgba[4]) {
    Mesh m;
    m.add(x0, y0, z, rgba, 0, 1);
    m.add(x0, y1, z, rgba, 0, 0);
    m.add(x1, y1, z, rgba, 1, 0);
    m.add(x1, y0, z, rgba, 1, 1);
    draw(m, {0, 1, 2, 0, 2, 3});
  }
  void fill(float z, const float rgba[4]) { quad(-1, -1, 1, 1, z, rgba); }

  K pixel(K x, K y) {
    K p = 0;
    const BufferCommand read = {0, 2, &p, x, y, 1};
    if (d_->bufferOp(&read) != kOk) return 0xdeadbeef;
    return p;
  }
  float depth(K x, K y) {
    float z = -1.0f;
    const BufferCommand read = {1, 2, &z, x, y, 1};
    d_->bufferOp(&read);
    return z;
  }
  K width() const { return w_; }
  K height() const { return h_; }
  Device* device() const { return d_; }

 private:
  Device* d_;
  K w_, h_;
  HWND hwnd_;
};

inline const char* hex(K p) {  // a read-back RGBA8 pixel (R in the low byte) as RRGGBB
  static char buffers[4][16];
  static int next = 0;
  char* b = buffers[next++ & 3];
  snprintf(b, 16, "%02lx%02lx%02lx", p & 0xff, (p >> 8) & 0xff, (p >> 16) & 0xff);  // RRGGBB
  return b;
}

}  // namespace harness
