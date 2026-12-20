// Render tests: drive the driver the way sr.dll does (state slots, VertexArrayInfo, drawElements /
// drawArrays) and read the result back through bufferOp, the frame buffer access sr.dll itself uses.
// The off-screen frame buffer is the game's buffer size, so pixel coordinates are exact.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

#include <share.h>

#include "harness.hpp"

using namespace srdd;

namespace harness {
namespace {

// srShader words (spec 3.10).
constexpr K kDepthLess = 1, kDepthLessEqual = 3, kDepthAlways = 7;
constexpr K kDither = 1u << 24;

K shaderWord(K depthFunc, bool depthWrite, bool colourWrite, K src, K dst, bool alphaTest = false) {
  return depthFunc | (depthWrite ? 8u : 0u) | (colourWrite ? 16u : 0u) | dst << 5 | 1u << 10 /* modulate */ | src << 13 |
         (alphaTest ? 1u << 23 : 0u) | kDither;
}
const K kOpaque = shaderWord(kDepthLessEqual, true, true, 1, 0);  // sr.dll's default without texturing

struct Rgb {
  int r, g, b;
};

bool matches(K pixel, Rgb c, int tolerance = 3) {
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

const float kRed[4] = {1, 0, 0, 1}, kGreen[4] = {0, 1, 0, 1}, kBlue[4] = {0, 0, 1, 1}, kYellow[4] = {1, 1, 0, 1};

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

const char* hex(K p) {  // a read-back RGBA8 pixel (R in the low byte) as RRGGBB
  static char buffers[4][16];
  static int next = 0;
  char* b = buffers[next++ & 3];
  snprintf(b, 16, "%02lx%02lx%02lx", p & 0xff, (p >> 8) & 0xff, (p >> 16) & 0xff);  // RRGGBB
  return b;
}

}  // namespace

void drawTests(Device* device, const OpenInfo& open, HWND hwnd) {
  printf("geometry (phase 2)\n");
  Painter p(device, open, hwnd);

  // 1. A coloured triangle through drawElements, identity projection: NDC y up, top-left buffer origin.
  {
    p.begin(0, 0, 0);
    Mesh m;
    m.add(-0.5f, -0.5f, 0, kRed);
    m.add(0.0f, 0.5f, 0, kRed);
    m.add(0.5f, -0.5f, 0, kRed);
    p.draw(m, {0, 1, 2});
    const K centre = p.pixel(320, 240), apex = p.pixel(320, 130), above = p.pixel(320, 110), base = p.pixel(320, 350),
            corner = p.pixel(10, 10);
    check(matches(centre, {255, 0, 0}) && matches(apex, {255, 0, 0}) && matches(base, {255, 0, 0}),
          "drawElements: red triangle drawn (centre %s, near the apex %s, near the base %s)", hex(centre), hex(apex), hex(base));
    check(matches(above, {0, 0, 0}) && matches(corner, {0, 0, 0}),
          "drawElements: apex (NDC y +0.5) at buffer row 120, nothing above it or in the corner (%s, %s)", hex(above), hex(corner));
    p.end();
  }

  // 2. Projection: a known matrix moves the triangle; a GL frustum divides by w and gives GL depth.
  {
    p.begin(0, 0, 0);
    Matrix4 shift = Painter::identity();
    shift.m[0] = 0.5f;  // x' = 0.5 x + 0.5 w (row-major, clip = M v)
    shift.m[3] = 0.5f;
    p.projection(shift, 6);
    Mesh m;
    m.add(-0.5f, -0.5f, 0, kGreen);
    m.add(0.0f, 0.5f, 0, kGreen);
    m.add(0.5f, -0.5f, 0, kGreen);
    p.draw(m, {0, 1, 2});
    const K right = p.pixel(480, 240), left = p.pixel(160, 240), middle = p.pixel(320, 240);
    check(matches(right, {0, 255, 0}) && matches(left, {0, 0, 0}) && matches(middle, {0, 0, 0}),
          "projection row-major: x' = x/2 + 1/2 puts the triangle at x = 480 (480: %s, 320: %s, 160: %s)", hex(right),
          hex(middle), hex(left));
    p.end();

    p.begin(0, 0, 0);
    // glFrustum(-1, 1, -1, 1, 1, 10), row-major with column vectors.
    const float n = 1, f = 10;
    Matrix4 frustum = {{n, 0, 0, 0, 0, n, 0, 0, 0, 0, -(f + n) / (f - n), -2 * f * n / (f - n), 0, 0, -1, 0}};
    p.projection(frustum, 6);
    Mesh q;  // a small quad around eye-space (0.5, 0, -2): NDC x 0.25 -> pixel 400; depth 0.5556
    q.add(0.4f, -0.1f, -2, kYellow);
    q.add(0.4f, 0.1f, -2, kYellow);
    q.add(0.6f, 0.1f, -2, kYellow);
    q.add(0.6f, -0.1f, -2, kYellow);
    p.draw(q, {0, 1, 2, 0, 2, 3});
    const K at = p.pixel(400, 240), off = p.pixel(320, 240);
    const float z = p.depth(400, 240);
    check(matches(at, {255, 255, 0}) && matches(off, {0, 0, 0}), "perspective: eye (0.5, 0, -2) lands at pixel 400 (%s; 320: %s)",
          hex(at), hex(off));
    check(std::fabs(z - 0.5556f) < 0.002f, "perspective: GL depth (z_ndc + 1) / 2 = 0.5556 in the depth buffer (read %.4f)", z);
    p.end();
  }

  // 3. Winding and culling: front faces are clockwise on screen (GL glFrontFace(GL_CW), D3DCULL_CCW).
  {
    Mesh m;
    m.add(0.0f, 0.5f, 0, kRed);    // top
    m.add(0.5f, -0.5f, 0, kRed);   // bottom right
    m.add(-0.5f, -0.5f, 0, kRed);  // bottom left: top -> right -> left is clockwise on screen
    const std::vector<unsigned long> cw = {0, 1, 2}, ccw = {0, 2, 1};
    bool ok[4];
    K seen[4];
    const K modes[4] = {1, 1, 2, 2};
    const std::vector<unsigned long>* order[4] = {&cw, &ccw, &cw, &ccw};
    for (int i = 0; i < 4; ++i) {
      p.begin(0, 0, 0);
      p.device()->setCullMode(modes[i]);
      p.draw(m, *order[i]);
      seen[i] = p.pixel(320, 240);
      const bool drawn = matches(seen[i], {255, 0, 0});
      ok[i] = (i == 0 || i == 3) ? drawn : matches(seen[i], {0, 0, 0});
      p.end();
    }
    check(ok[0] && ok[1], "cull mode 1 (back): the clockwise triangle is drawn (%s), the counter-clockwise one culled (%s)",
          hex(seen[0]), hex(seen[1]));
    check(ok[2] && ok[3], "cull mode 2 (front): the clockwise triangle is culled (%s), the counter-clockwise one drawn (%s)",
          hex(seen[2]), hex(seen[3]));
  }

  // 4. Depth: test and write from the shader word.
  {
    p.begin(0, 0, 0);
    p.shader(shaderWord(kDepthLess, true, true, 1, 0));
    p.fill(0.5f, kGreen);   // depth 0.75
    p.fill(-0.5f, kRed);    // depth 0.25: nearer, passes
    p.fill(0.8f, kBlue);    // depth 0.9: farther, fails
    const K first = p.pixel(320, 240);
    const float z = p.depth(320, 240);
    p.shader(shaderWord(kDepthAlways, false, true, 1, 0));
    p.fill(0.9f, kYellow);  // always passes, writes no depth
    const K always = p.pixel(320, 240);
    const float z2 = p.depth(320, 240);
    p.shader(shaderWord(kDepthLess, true, true, 1, 0));
    p.fill(0.0f, kGreen);   // depth 0.5 vs 0.25: fails, so depth write was really off
    const K last = p.pixel(320, 240);
    check(matches(first, {255, 0, 0}) && std::fabs(z - 0.25f) < 0.001f,
          "depth less + write: the nearest of three quads wins (%s), depth buffer 0.25 (%.4f)", hex(first), z);
    check(matches(always, {255, 255, 0}) && std::fabs(z2 - 0.25f) < 0.001f && matches(last, {255, 255, 0}),
          "depth always without write: drawn over (%s), depth stays 0.25 (%.4f), a farther quad still fails (%s)",
          hex(always), z2, hex(last));
    p.end();
  }

  // 5. Scissor: draws and clears stay inside it (top-left origin, right/bottom exclusive).
  {
    p.begin(0, 0, 0);
    const Scissor box = {100, 50, 300, 150};
    p.device()->setScissor(&box);
    p.clear(0, 0, 1, 1);
    const K clearedIn = p.pixel(100, 50), clearedEdge = p.pixel(299, 149), clearedOut = p.pixel(300, 150),
            clearedLeft = p.pixel(99, 100);
    p.fill(0.0f, kRed);
    const K drawnIn = p.pixel(200, 100), drawnOut = p.pixel(200, 200), drawnRight = p.pixel(300, 100);
    check(matches(clearedIn, {0, 0, 255}) && matches(clearedEdge, {0, 0, 255}) && matches(clearedOut, {0, 0, 0}) &&
              matches(clearedLeft, {0, 0, 0}),
          "scissor (100,50)-(300,150): the clear stays inside (%s %s | %s %s)", hex(clearedIn), hex(clearedEdge),
          hex(clearedOut), hex(clearedLeft));
    check(matches(drawnIn, {255, 0, 0}) && matches(drawnOut, {0, 0, 0}) && matches(drawnRight, {0, 0, 0}),
          "scissor: a full-screen quad is cut to it (%s | %s %s)", hex(drawnIn), hex(drawnOut), hex(drawnRight));
    p.end();
  }

  // 6. A viewport sub-rectangle (top-left origin): the top-right quadrant.
  {
    p.begin(0, 0, 0);
    const ViewPort quadrant = {320, 0, 320, 240, 0.0, 1.0};
    p.device()->setViewPort(&quadrant);
    p.fill(0.0f, kGreen);
    const K in0 = p.pixel(320, 0), in1 = p.pixel(639, 239), in2 = p.pixel(480, 120);
    const K outLeft = p.pixel(319, 120), outBelow = p.pixel(480, 240), outFar = p.pixel(160, 360);
    check(matches(in0, {0, 255, 0}) && matches(in1, {0, 255, 0}) && matches(in2, {0, 255, 0}),
          "viewport (320,0 320x240): fills the top-right quadrant (%s %s %s)", hex(in0), hex(in1), hex(in2));
    check(matches(outLeft, {0, 0, 0}) && matches(outBelow, {0, 0, 0}) && matches(outFar, {0, 0, 0}),
          "viewport: nothing outside it (%s %s %s)", hex(outLeft), hex(outBelow), hex(outFar));
    p.end();
  }

  // 7. Blending, alpha test, colour write.
  {
    const float halfRed[4] = {1, 0, 0, 0.5f}, clearGreen[4] = {0, 1, 0, 0}, opaqueGreen[4] = {0, 1, 0, 1},
                halfGreen[4] = {0, 1, 0, 0.5f};
    p.begin(0, 0, 1);
    p.shader(shaderWord(kDepthAlways, false, true, 2, 5));  // src alpha, 1 - src alpha
    p.fill(0, halfRed);
    const K alpha = p.pixel(320, 240);
    p.shader(shaderWord(kDepthAlways, false, true, 1, 1));  // one, one
    p.fill(0, kGreen);
    const K additive = p.pixel(320, 240);
    check(matches(alpha, {128, 0, 128}), "blend src alpha / 1 - src alpha: half red over blue = %s (80 00 80)", hex(alpha));
    check(matches(additive, {128, 255, 128}), "blend one / one: + green = %s (80 ff 80)", hex(additive));
    p.end();

    p.begin(0, 0, 1);
    p.shader(shaderWord(kDepthAlways, false, true, 1, 0, true));  // alpha test, no blending
    p.quad(-1, -1, 0, 1, 0, clearGreen);                           // left half: alpha 0, discarded
    p.quad(0, -1, 1, 1, 0, halfGreen);                             // right half: alpha 0.5, drawn
    const K discarded = p.pixel(160, 240), kept = p.pixel(480, 240);
    check(matches(discarded, {0, 0, 255}) && matches(kept, {0, 255, 0}),
          "alpha test: alpha 0 discarded (%s), alpha 0.5 drawn (%s)", hex(discarded), hex(kept));
    p.shader(shaderWord(kDepthAlways, false, true, 3, 4, true));  // 1 - src alpha source: alpha 1 is discarded
    p.quad(-1, -1, 0, 1, 0, opaqueGreen);
    const K discardedOne = p.pixel(160, 240);
    check(matches(discardedOne, {0, 0, 255}), "alpha test with a 1 - src alpha source: alpha 1 discarded (%s)", hex(discardedOne));
    p.shader(shaderWord(kDepthAlways, false, false, 1, 0));  // colour write off
    p.fill(0, kRed);
    const K masked = p.pixel(160, 240);
    check(matches(masked, {0, 0, 255}), "colour write off: nothing changes (%s)", hex(masked));
    p.end();
  }

  // 8. Byte colours: a constant colour (stride 0, Dust_Model) and a per-vertex array.
  {
    p.begin(0, 0, 0);
    std::vector<float> position = {-1, -1, 0, 1, -1, 1, 0, 1, 1, 1, 0, 1, 1, -1, 0, 1};
    std::vector<float> uv = {0, 1, 0, 0, 1, 0, 1, 1};
    const unsigned char orange[4] = {255, 128, 0, 255};
    VertexArrayInfo info = {};
    info.mask = 0x12;  // what the game sends: diffuse + uv0, position bit clear (positions are always used)
    info.vertexCount = 4;
    info.clip = 0x3f;
    info.components[0] = 4, info.type[0] = 1, info.stride[0] = 16, info.data[0] = position.data();
    info.components[1] = 4, info.type[1] = 0, info.stride[1] = 0, info.data[1] = orange;
    info.components[4] = 2, info.type[4] = 1, info.stride[4] = 8, info.data[4] = uv.data();
    const unsigned long indices[6] = {0, 1, 2, 0, 2, 3};
    p.device()->setVertexArrayInfo(&info);
    p.device()->drawElements(5, 6, 2, indices);
    const K constant = p.pixel(320, 240);
    check(matches(constant, {255, 128, 0}),
          "mask 0x12 as in-game (no position bit), ubyte constant colour (stride 0): ff8000 drawn as ff8000 (%s)",
          hex(constant));
    const unsigned char perVertex[16] = {0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255};
    info.stride[1] = 4;
    info.data[1] = perVertex;
    p.device()->setVertexArrayInfo(&info);
    p.device()->drawElements(5, 6, 2, indices);
    const K bytes = p.pixel(320, 240);
    check(matches(bytes, {0, 0, 255}), "ubyte colour array: byte 0 is red, byte 2 blue (%s)", hex(bytes));
    p.end();
  }

  // 9. Other primitives and index types, and drawArrays.
  {
    p.begin(0, 0, 0);
    Mesh strip;  // a quad on the left as a triangle strip, u16 indices
    strip.add(-1, -1, 0, kRed);
    strip.add(-1, 1, 0, kRed);
    strip.add(0, -1, 0, kRed);
    strip.add(0, 1, 0, kRed);
    const unsigned short s16[4] = {0, 1, 2, 3};
    p.device()->setVertexArrayInfo(strip.arrays());
    p.device()->drawElements(3, 4, 1, s16);
    Mesh fan;  // a quad on the right as a fan, u8 indices
    fan.add(0, -1, 0, kGreen);
    fan.add(0, 1, 0, kGreen);
    fan.add(1, 1, 0, kGreen);
    fan.add(1, -1, 0, kGreen);
    const unsigned char f8[4] = {0, 1, 2, 3};
    p.device()->setVertexArrayInfo(fan.arrays());
    p.device()->drawElements(4, 4, 0, f8);
    const K left = p.pixel(160, 240), right = p.pixel(480, 240);
    check(matches(left, {255, 0, 0}) && matches(right, {0, 255, 0}), "triangle strip with u16 indices (%s), fan with u8 indices (%s)",
          hex(left), hex(right));
    Mesh list;  // drawArrays from vertex 3: a triangle in the middle
    list.add(9, 9, 0, kRed);
    list.add(9, 9, 0, kRed);
    list.add(9, 9, 0, kRed);
    list.add(-0.2f, -0.2f, 0, kBlue);
    list.add(0.0f, 0.2f, 0, kBlue);
    list.add(0.2f, -0.2f, 0, kBlue);
    p.device()->setVertexArrayInfo(list.arrays());
    p.device()->drawArrays(5, 3, 3);
    const K middle = p.pixel(320, 240);
    check(matches(middle, {0, 0, 255}), "drawArrays(list, first 3, 3) (%s)", hex(middle));
    p.end();
  }

  // 10. Polygon offset (ZBIAS): a positive offset pulls an equal-depth quad in front.
  {
    p.begin(0, 0, 0);
    p.shader(shaderWord(kDepthLess, true, true, 1, 0));
    p.fill(0.0f, kGreen);
    p.fill(0.0f, kRed);  // same depth, LESS: fails
    const K without = p.pixel(320, 240);
    p.device()->setPolygonOffset(4);
    p.fill(0.0f, kBlue);
    const K with = p.pixel(320, 240);
    check(matches(without, {0, 255, 0}) && matches(with, {0, 0, 255}),
          "polygon offset: equal depth fails LESS (%s), offset 4 passes (%s)", hex(without), hex(with));
    p.end();
  }

  // 11. Specular add and vertex fog (factor in specular.w / the fog array, colour from setFogColor).
  {
    p.begin(0, 0, 0);
    const float darkRed[4] = {0.25f, 0, 0, 1};
    Mesh m;
    m.add(-1, -1, 0, darkRed);
    m.add(-1, 1, 0, darkRed);
    m.add(1, 1, 0, darkRed);
    m.add(1, -1, 0, darkRed);
    m.specular = {0, 0.5f, 0, 1, 0, 0.5f, 0, 1, 0, 0.5f, 0, 1, 0, 0.5f, 0, 1};
    p.shader(shaderWord(kDepthAlways, false, true, 1, 0) | 1u << 12);  // specular on
    p.draw(m, {0, 1, 2, 0, 2, 3});
    const K specular = p.pixel(320, 240);
    for (int i = 0; i < 4; ++i) m.specular[i * 4 + 3] = 0.25f;  // fog factor 0.25: 75 % fog colour
    const Vector4 fog = {0, 0, 1, 1};
    p.device()->setFogColor(&fog);
    p.shader(shaderWord(kDepthAlways, false, true, 1, 0) | 1u << 8);  // fog on, no specular
    p.draw(m, {0, 1, 2, 0, 2, 3});
    const K fogged = p.pixel(320, 240);
    p.shader(shaderWord(kDepthAlways, false, true, 1, 0) | 2u << 8);  // black fog
    p.draw(m, {0, 1, 2, 0, 2, 3});
    const K black = p.pixel(320, 240);
    check(matches(specular, {64, 128, 0}), "specular add: 40 00 00 + 00 80 00 = %s", hex(specular));
    check(matches(fogged, {16, 0, 191}) && matches(black, {16, 0, 0}),
          "fog factor 0.25: blue fog %s (10 00 bf), black fog (mode 2) %s (10 00 00)", hex(fogged), hex(black));
    p.end();
  }
}

void textureTests(Device* device, const OpenInfo& open, HWND hwnd) {
  printf("textures (phase 3)\n");
  Painter p(device, open, hwnd);
  PixelFormatList formats = {};
  device->getTextureFormats(&formats);
  if (!formats.formats || formats.count == 0) {
    check(false, "getTextureFormats lists a format");
    return;
  }
  const PixelFormat rgba8 = formats.formats[0];
  const float white[4] = {1, 1, 1, 1};
  constexpr K kTexture = 1u << 15, kEnvMask = 3u << 10;
  const K replace = (shaderWord(kDepthAlways, false, true, 1, 0) & ~kEnvMask) | kTexture;  // env 0: texture colour
  const K modulate = shaderWord(kDepthAlways, false, true, 1, 0) | kTexture;               // env 1: texture * diffuse
  auto rgba = [](int r, int g, int b) { return static_cast<K>(r | g << 8 | b << 16 | 0xff << 24); };
  auto makeTexture = [&](Texture& t, K width, K height, K levels) {
    t = {};
    t.format = rgba8;
    t.width = width;
    t.height = height;
    t.firstLevel = 0;
    t.lastLevel = levels - 1;
    t.formatIndex = 0;
    for (K l = 0; l < levels; ++l) t.bytes += (width >> l ? width >> l : 1) * (height >> l ? height >> l : 1) * 4;
  };
  const TexParms nearest = {0, -1234567.0f};  // nearest, no mipmaps, repeat
  device->setTextureParameters(0, &nearest);
  device->setTextureParameters(1, &nearest);

  // 1. A 4x4 checkerboard of four colours, uploaded by bindTexture; texel (0, 0) at the top left.
  std::vector<K> board(16);
  const K colours[4] = {rgba(255, 0, 0), rgba(0, 255, 0), rgba(0, 0, 255), rgba(255, 255, 255)};
  for (int y = 0; y < 4; ++y) {
    for (int x = 0; x < 4; ++x) board[y * 4 + x] = colours[(x + y) % 2 + (y >= 2 ? 2 : 0)];
  }
  Texture checker;
  makeTexture(checker, 4, 4, 1);
  checker.levels[0] = board.data();
  p.begin(0, 0, 0);
  device->bindTexture(0, &checker);
  const bool handle = checker.driverHandle != nullptr;
  for (K& texel : board) texel = rgba(9, 9, 9);  // sr.dll may free its copy after the bind (Info flag 0x20)
  p.shader(replace);
  p.fill(0, white);
  bool cells = true;
  char seen[64] = {};
  for (int y = 0; y < 4; ++y) {
    for (int x = 0; x < 4; ++x) {
      const K c = colours[(x + y) % 2 + (y >= 2 ? 2 : 0)];
      const K got = p.pixel(static_cast<K>(x * 160 + 80), static_cast<K>(y * 120 + 60));
      cells = cells && matches(got, {static_cast<int>(c & 0xff), static_cast<int>((c >> 8) & 0xff), static_cast<int>((c >> 16) & 0xff)});
      if (y == 0 && x < 2) snprintf(seen + strlen(seen), sizeof(seen) - strlen(seen), "%s ", hex(got));
    }
  }
  check(handle, "bindTexture sets the driver handle (+0x68)");
  check(cells, "checkerboard 4x4, nearest: all 16 cells right, texel (0,0) top left (%s...); uploaded at the bind, "
        "the CPU copy was overwritten before the draw", seen);
  p.end();

  // 2. Modulate (env 1) with the vertex colour, and the stage-1 detail texture (colour op 2, modulate).
  {
    std::vector<K> orangePixels(4, rgba(255, 128, 0)), cyanPixels(4, rgba(128, 255, 255));
    Texture orange, cyan;
    makeTexture(orange, 2, 2, 1);
    makeTexture(cyan, 2, 2, 1);
    orange.levels[0] = orangePixels.data();
    cyan.levels[0] = cyanPixels.data();
    p.begin(0, 0, 0);
    device->bindTexture(0, &orange);
    p.shader(modulate);
    const float halfGrey[4] = {0.5f, 0.5f, 0.5f, 1};
    p.fill(0, halfGrey);
    const K modulated = p.pixel(320, 240);
    device->bindTexture(1, &cyan);
    p.shader(replace | 2u << 25);
    p.fill(0, white);
    const K detail = p.pixel(320, 240);
    device->bindTexture(1, nullptr);
    check(matches(modulated, {128, 64, 0}), "env modulate: ff8000 x 50 %% grey = %s (804000)", hex(modulated));
    check(matches(detail, {128, 128, 0}), "stage 1 modulate (detail texture): ff8000 x 80ffff = %s (808000)", hex(detail));
    p.end();
    device->deleteTexture(&orange);
    device->deleteTexture(&cyan);
  }

  // 3. A mip chain: 4x4, 2x2, 1x1, each level one colour; the level is picked by the minification.
  {
    std::vector<K> l0(16, rgba(255, 0, 0)), l1(4, rgba(0, 255, 0)), l2(1, rgba(0, 0, 255));
    Texture mip;
    makeTexture(mip, 4, 4, 3);
    mip.levels[0] = l0.data();
    mip.levels[1] = l1.data();
    mip.levels[2] = l2.data();
    const TexParms mipNearest = {1u << 8, 0.0f};  // nearest, nearest mipmap
    device->setTextureParameters(0, &mipNearest);
    p.begin(0, 0, 0);
    device->bindTexture(0, &mip);
    p.shader(replace);
    auto pixelQuad = [&](int x, int y, int size) {  // a size x size pixel square at (x, y), uv 0..1
      const float x0 = x / 320.0f - 1, x1 = (x + size) / 320.0f - 1, y0 = 1 - y / 240.0f, y1 = 1 - (y + size) / 240.0f;
      p.quad(x0, y1, x1, y0, 0, white);
    };
    pixelQuad(100, 100, 4);  // 4 texels over 4 pixels: level 0
    pixelQuad(200, 100, 2);  // level 1
    pixelQuad(300, 100, 1);  // level 2
    const K a = p.pixel(101, 101), b = p.pixel(200, 100), c = p.pixel(300, 100);
    check(matches(a, {255, 0, 0}) && matches(b, {0, 255, 0}) && matches(c, {0, 0, 255}),
          "mip chain 4x4/2x2/1x1 uploaded: 1:1 shows level 0 (%s), 2:1 level 1 (%s), 4:1 level 2 (%s)", hex(a), hex(b), hex(c));
    p.end();
    device->setTextureParameters(0, &nearest);
    device->deleteTexture(&mip);
  }

  // 4. texSubImage: a 2x2 corner of level 0 (x1, y1 exclusive), between frames and inside a frame.
  {
    for (int i = 0; i < 16; ++i) board[i] = rgba(255, 0, 0);
    Texture sub;
    makeTexture(sub, 4, 4, 1);
    sub.levels[0] = board.data();
    p.begin(0, 0, 0);
    device->bindTexture(0, &sub);
    p.shader(replace);
    p.fill(0, white);
    p.end();
    for (int y = 0; y < 2; ++y) {
      for (int x = 2; x < 4; ++x) board[y * 4 + x] = rgba(0, 0, 255);
    }
    device->texSubImage(&sub, 0, 2, 0, 4, 2);
    p.begin(0, 0, 0);
    device->bindTexture(0, &sub);
    p.shader(replace);
    p.fill(0, white);
    const K corner = p.pixel(560, 60), left = p.pixel(240, 60), below = p.pixel(560, 300);
    check(matches(corner, {0, 0, 255}) && matches(left, {255, 0, 0}) && matches(below, {255, 0, 0}),
          "texSubImage (2,0)-(4,2): top-right corner updated (%s), texels beside (%s) and below (%s) unchanged", hex(corner),
          hex(left), hex(below));
    // In the same frame: the left half drawn before the update keeps the old texels.
    p.quad(-1, -1, 0, 1, 0, white);
    for (K& texel : board) texel = rgba(0, 255, 0);
    device->texSubImage(&sub, 0, 0, 0, 4, 4);
    p.quad(0, -1, 1, 1, 0, white);
    const K before = p.pixel(160, 300), after = p.pixel(480, 300);
    check(matches(before, {255, 0, 0}) && matches(after, {0, 255, 0}),
          "texSubImage inside a frame: draws before it keep the old texels (%s), draws after see the new (%s)", hex(before),
          hex(after));
    p.end();
    device->deleteTexture(&sub);
    check(sub.driverHandle == nullptr, "deleteTexture clears the handle");
  }

  // 5. Source formats as the game sends them (in-game counts: 24-bit 485k binds, 16-bit 138k, palettised
  //    4.8k, L8 3). sr.dll converts every image to the listed RGBA8 and passes the *source* format at
  //    +0x04, with formatIndex 0. The driver must use formatIndex and the RGBA8 data, never reinterpret
  //    the pixels by +0x04. Each source image is converted here the way srPixelConvert does (bits
  //    replicated up to 8, no alpha = opaque, indices through the palette bound just before).
  {
    struct Source {
      const char* name;
      PixelFormat format;
      std::vector<unsigned char> pixels;  // 2x2, little-endian pixels in the source format
    };
    auto pack = [](std::initializer_list<unsigned> values, int bytes) {
      std::vector<unsigned char> out;
      for (unsigned v : values) {
        for (int b = 0; b < bytes; ++b) out.push_back(static_cast<unsigned char>(v >> (8 * b)));
      }
      return out;
    };
    const K palette[4] = {0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffff80};  // 0xAARRGGBB
    Palette pal = {const_cast<K*>(palette), 4, nullptr};
    const Source sources[] = {
        {"RGB565", {5, 11, 6, 5, 5, 0, 0, 0, 0, 1}, pack({0xf800, 0x07e0, 0x001f, 0x8410}, 2)},
        {"ARGB1555", {5, 10, 5, 5, 5, 0, 1, 15, 0, 1}, pack({0xfc00, 0x83e0, 0x801f, 0xc210}, 2)},
        {"ARGB4444", {4, 8, 4, 4, 4, 0, 4, 12, 0, 1}, pack({0xff00, 0xf0f0, 0xf00f, 0xf888}, 2)},
        {"RGB888 (24-bit)", {8, 16, 8, 8, 8, 0, 0, 0, 0, 2}, pack({0xff0000, 0x00ff00, 0x0000ff, 0x808080}, 3)},
        {"L8", {8, 0, 0, 0, 0, 0, 0, 0, 2, 0}, pack({0x00, 0x40, 0x80, 0xff}, 1)},
        {"8-bit palettised", {8, 0, 0, 0, 0, 0, 0, 0, 3, 0}, pack({0, 1, 2, 3}, 1)},
    };
    auto expand = [](unsigned v, unsigned bits) -> int {
      if (bits == 0) return 255;
      v &= (1u << bits) - 1;
      unsigned out = 0;
      for (int shift = 8 - static_cast<int>(bits); shift > -static_cast<int>(bits); shift -= static_cast<int>(bits)) {
        out |= shift >= 0 ? v << shift : v >> -shift;
      }
      return static_cast<int>(out & 0xff);
    };
    for (const Source& s : sources) {
      const PixelFormat& f = s.format;
      const int bpp = static_cast<int>(f.bytesPerPixelMinus1 + 1);
      std::vector<K> converted(4);
      Rgb want[4];
      for (int i = 0; i < 4; ++i) {
        unsigned v = 0;
        for (int b = 0; b < bpp; ++b) v |= static_cast<unsigned>(s.pixels[i * bpp + b]) << (8 * b);
        int r, g, b, a;
        if (f.type == 3) {
          const K c = palette[v & 0xff];
          a = static_cast<int>(c >> 24), r = static_cast<int>((c >> 16) & 0xff), g = static_cast<int>((c >> 8) & 0xff),
          b = static_cast<int>(c & 0xff);
        } else if (f.type == 2) {
          r = g = b = expand(v >> f.redShift, f.redBits);
          a = expand(v >> f.alphaShift, f.alphaBits);
        } else {
          r = expand(v >> f.redShift, f.redBits), g = expand(v >> f.greenShift, f.greenBits),
          b = expand(v >> f.blueShift, f.blueBits), a = expand(v >> f.alphaShift, f.alphaBits);
        }
        converted[i] = static_cast<K>(r | g << 8 | b << 16 | a << 24);
        want[i] = {r, g, b};
      }
      Texture t;
      makeTexture(t, 2, 2, 1);
      t.format = f;  // the source format, as sr.dll's evaluateTexturePixelFormat stores it
      t.levels[0] = converted.data();
      p.begin(0, 0, 0);
      if (f.type == 3) device->bindPalette(&pal);  // changeTexture binds the palette first
      device->bindTexture(0, &t);
      p.shader(replace);
      p.fill(0, white);
      bool ok = t.driverHandle != nullptr;
      char texels[64] = {};
      const K at[4][2] = {{160, 120}, {480, 120}, {160, 360}, {480, 360}};
      for (int i = 0; i < 4; ++i) {
        const K got = p.pixel(at[i][0], at[i][1]);
        ok = ok && matches(got, want[i]);
        snprintf(texels + strlen(texels), sizeof(texels) - strlen(texels), "%s%s", i ? " " : "", hex(got));
      }
      check(ok, "source format %s (type %lu, %d byte(s)) sent as RGBA8: uploaded, 4 texels right (%s)", s.name, f.type, bpp, texels);
      p.end();
      device->deleteTexture(&t);
    }
    if (pal.driverHandle) device->deletePalette(&pal);
  }

  // 6. A non-square chain whose last level is 0 bytes in sr.dll (4x1: 4x1, 2x0, 1x0 by sr.dll's sizes).
  {
    std::vector<K> l0(4, rgba(255, 128, 0));
    Texture strip;
    makeTexture(strip, 4, 1, 3);
    strip.bytes = 16;  // what allocTextureData gives: 4x1x4 + 2x0x4 + 1x0x4
    strip.levels[0] = l0.data();
    strip.levels[1] = l0.data() + 4;  // sr.dll's pointers into a 0-byte tail
    strip.levels[2] = l0.data() + 4;
    p.begin(0, 0, 0);
    device->bindTexture(0, &strip);
    p.shader(replace);
    p.fill(0, white);
    const K got = p.pixel(320, 240);
    check(strip.driverHandle != nullptr && matches(got, {255, 128, 0}),
          "4x1 with levels 0-2 (sr.dll's last two levels are 0 bytes): uploaded without reading past the data (%s)", hex(got));
    p.end();
    device->deleteTexture(&strip);
  }

  // 7. Per-call warnings are rate-limited: 200 binds of a texture that cannot be uploaded log at most 5 lines.
  {
    Texture bad;
    makeTexture(bad, 4, 4, 1);
    bad.formatIndex = 7;
    std::vector<K> pixels(16, rgba(1, 2, 3));
    bad.levels[0] = pixels.data();
    p.begin(0, 0, 0);
    for (int i = 0; i < 200; ++i) device->bindTexture(0, &bad);
    device->bindTexture(0, nullptr);
    p.end();
    char path[MAX_PATH] = {};
    GetModuleFileNameA(GetModuleHandleA("srDD_Vulkan.dll"), path, MAX_PATH);
    if (char* slash = strrchr(path, '\\')) strcpy_s(slash + 1, MAX_PATH - (slash + 1 - path), "srDD_Vulkan.log");
    int lines = 0;
    if (FILE* log = _fsopen(path, "rb", _SH_DENYNO)) {  // the driver has it open for writing
      char line[1024];
      while (fgets(line, sizeof(line), log)) {
        if (strstr(line, "format index 7")) ++lines;
      }
      fclose(log);
    }
    check(lines >= 1 && lines <= 5, "200 binds of an unusable texture: %d warning line(s) in srDD_Vulkan.log (at most 5)", lines);
  }

  // 8. A format the driver did not offer is not uploaded; it draws white, not garbage.
  {
    Texture bad;
    makeTexture(bad, 4, 4, 1);
    bad.formatIndex = 5;
    p.begin(0, 0, 0);
    device->bindTexture(0, &bad);
    const float green[4] = {0, 1, 0, 1};
    p.shader(modulate);
    p.fill(0, green);
    const K got = p.pixel(320, 240);
    check(matches(got, {0, 255, 0}) && bad.driverHandle == nullptr,
          "a format the driver did not offer: not uploaded, drawn with the white texture (%s)", hex(got));
    device->bindTexture(0, nullptr);
    p.end();
  }
}

void windowTests(Device* device, const OpenInfo& open, HWND hwnd, InitDeviceFn initDevice) {
  printf("window state\n");
  Painter p(device, open, hwnd);
  LARGE_INTEGER freq, t0, t1;
  QueryPerformanceFrequency(&freq);
  auto ms = [&]() { return 1000.0 * static_cast<double>(t1.QuadPart - t0.QuadPart) / static_cast<double>(freq.QuadPart); };

  // Minimised: frames are drawn but not shown, and every call returns promptly.
  ShowWindow(hwnd, SW_MINIMIZE);
  pump();
  double worst = 0;
  for (int i = 0; i < 10; ++i) {
    QueryPerformanceCounter(&t0);
    p.begin(0, 1, 0);
    p.fill(0, kRed);
    p.end();
    QueryPerformanceCounter(&t1);
    worst = std::max(worst, ms());
  }
  check(worst < 250.0, "minimised: 10 frames, the slowest took %.1f ms (nothing blocks)", worst);
  ShowWindow(hwnd, SW_SHOWNOACTIVATE);
  pump();
  bool restored = true;
  for (int i = 0; i < 4; ++i) {
    p.begin(0, 0, 0);
    p.fill(0, i & 1 ? kGreen : kBlue);
    restored = restored && matches(p.pixel(320, 240), i & 1 ? Rgb{0, 255, 0} : Rgb{0, 0, 255});
    p.end();
  }
  check(restored, "restored: frames are drawn and presented again");

  // A second device whose window is destroyed in the middle of a frame (closed from outside).
  WNDCLASSW wc = {};
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"srDDVulkanHarnessClose";
  RegisterClassW(&wc);
  HWND doomed = CreateWindowExW(0, wc.lpszClassName, L"srDD_Vulkan harness (closing)", WS_OVERLAPPEDWINDOW, 80, 80, 336,
                                279, nullptr, nullptr, wc.hInstance, nullptr);
  ShowWindow(doomed, SW_SHOWNOACTIVATE);
  pump();
  Device* second = initDevice(0);
  const OpenInfo small = {320, 240, -1};
  OpenResult result = {};
  const bool up = second && second->createContext(static_cast<K>(reinterpret_cast<UINT_PTR>(doomed))) == kOk &&
                  second->openWindow(&small, &result) == kOk;
  check(up, "second device on another window");
  if (up) {
    Painter q(second, small, doomed);
    q.begin(0, 0, 1);
    q.fill(0, kRed);
    q.end();
    QueryPerformanceCounter(&t0);
    q.begin(0, 0, 1);
    q.fill(0, kRed);
    DestroyWindow(doomed);  // mid-frame
    pump();
    q.fill(0, kGreen);
    q.end();
    for (int i = 0; i < 5; ++i) {  // sr.dll keeps calling flipFrame (it only checks isWindowOpen)
      q.begin(0, 0, 0);
      q.fill(0, kGreen);
      q.end();
    }
    QueryPerformanceCounter(&t1);
    const double frames = ms();
    QueryPerformanceCounter(&t0);
    second->closeWindow();
    second->deleteContext();
    QueryPerformanceCounter(&t1);
    check(frames < 1000.0 && ms() < 1000.0,
          "window destroyed mid-frame: 6 more frames in %.1f ms, closeWindow + deleteContext in %.1f ms (no hang)", frames, ms());
  }
  delete second;
  if (IsWindow(doomed)) DestroyWindow(doomed);
  pump();
}

}  // namespace harness
