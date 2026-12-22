#include "model/fence.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

#include "core/strings.hpp"

namespace supreme::model {

namespace {

constexpr float kArcStep = 0.005f;        // 0x10163a38: the arc-length walk's parameter step
constexpr float kDirectionStep = 0.01f;   // the direction's chord (as recovery.hpp)
constexpr float kDirectionRetry = 0.05f;
constexpr float kDirectionEnd = 3.5f;
constexpr float kRandScale = 1.0f / 65536.0f;  // 0x10164290

float flatLength(Vec3 a, Vec3 b) {
  const float dx = a.x - b.x, dz = a.z - b.z;
  return std::sqrt(dx * dx + dz * dz);
}

int msvcRand(std::uint32_t& state) {
  state = state * 214013u + 2531011u;
  return static_cast<int>((state >> 16) & 0x7fffu);
}

}  // namespace

std::optional<FenceMeshClass> FenceMeshClass::fromConfig(const config::Segment& s) {
  auto mesh = MeshClass::fromConfig(s);
  if (!mesh) return std::nullopt;
  FenceMeshClass c;
  c.mesh = std::move(*mesh);
  c.idx = s.integer("idx", 0);
  c.splineLengthOffset = static_cast<float>(s.number("spline_length_offset"));
  c.gradientBlendHeight = static_cast<float>(s.number("gradient_blend_height"));
  return c;
}

std::map<int, FenceMeshClass> fenceMeshClasses(const ObjectClasses& classes) {
  std::map<int, FenceMeshClass> out;
  for (const config::Segment* s : classes.segments("Fence_Mesh"))
    if (auto c = FenceMeshClass::fromConfig(*s)) out[c->idx] = std::move(*c);
  return out;
}

std::vector<int> parseFenceIdxList(std::string_view list) {
  std::vector<int> out;
  std::size_t i = 0;
  while (i < list.size()) {
    while (i < list.size() && !(std::isdigit(static_cast<unsigned char>(list[i])) || list[i] == '-')) ++i;
    if (i >= list.size()) break;
    const std::size_t start = i;
    ++i;
    while (i < list.size() && std::isdigit(static_cast<unsigned char>(list[i]))) ++i;
    try {
      out.push_back(std::stoi(std::string(list.substr(start, i - start))));
    } catch (...) {
    }
  }
  return out;
}

namespace fence_spline {

Vec3 point(std::span<const Vec3> c, float p) {
  const int n = static_cast<int>(c.size());
  if (n == 0) return {};
  const int i = static_cast<int>(p);
  const float t = std::max(0.0f, p - static_cast<float>(i));
  auto at = [&](int k) { return c[static_cast<std::size_t>(std::clamp(k, 0, n - 1))]; };
  const float t2 = t * t, t3 = t2 * t;
  const float b0 = 1.0f - 3.0f * t + 3.0f * t2 - t3;
  const float b1 = 4.0f - 6.0f * t2 + 3.0f * t3;
  const float b2 = 1.0f + 3.0f * t + 3.0f * t2 - 3.0f * t3;
  const float b3 = t3;
  const Vec3 a = at(i), b = at(i + 1), cc = at(i + 2), d = at(i + 3);
  return {(b0 * a.x + b1 * b.x + b2 * cc.x + b3 * d.x) / 6.0f, 0.0f, (b0 * a.z + b1 * b.z + b2 * cc.z + b3 * d.z) / 6.0f};
}

Vec3 direction(std::span<const Vec3> c, float p) {
  const float end = static_cast<float>(c.size()) - kDirectionEnd;
  if (p < 0.0f) p = 0.0f;
  else if (p > end) p = end;
  const Vec3 a = point(c, p);
  Vec3 d = point(c, p + kDirectionStep) - a;
  if (d.x == 0.0f && d.z == 0.0f) d = point(c, p + kDirectionRetry) - a;
  const float l = std::sqrt(d.x * d.x + d.z * d.z);
  if (l == 0.0f) return {1.0f, 0.0f, 0.0f};
  return {d.x / l, 0.0f, d.z / l};
}

float advance(std::span<const Vec3> c, float p0, float length) {
  const float n = static_cast<float>(c.size());
  float p = p0, total = 0.0f;
  Vec3 ref = point(c, p0);
  if (length > 0.0f) {
    if (p0 >= n) return 0.0f;
    for (;;) {
      const Vec3 q = point(c, p);
      total += flatLength(q, ref);
      if (total >= length) break;
      p += kArcStep;
      ref = q;
      if (p >= n) break;
    }
  } else if (p0 >= 0.0f) {
    for (;;) {
      const Vec3 q = point(c, p);
      total += flatLength(q, ref);
      if (total >= -length) break;
      p -= kArcStep;
      ref = q;
      if (p < 0.0f) break;
    }
  }
  return p - p0;
}

}  // namespace fence_spline

std::vector<FencePiece> layoutFence(const FenceSpec& fence, const std::function<const FenceMeshInfo*(int)>& info,
                                    std::uint32_t& rng) {
  std::vector<FencePiece> out;
  const std::span<const Vec3> c(fence.controlPoints);
  if (c.size() < 2) return out;
  const float end = static_cast<float>(c.size()) - 1.0f;
  const std::size_t listSize = fence.meshes.size();
  float t = 0.0f;
  std::size_t counter = 0, inTurn = 0;
  float turnLength = 0.0f;
  while (t < end) {
    const int idx = listSize ? (fence.meshes[counter % listSize] & 0xff) : 0;
    const FenceMeshInfo* mesh = info(idx);
    if (!mesh) break;
    FencePiece piece;
    piece.idx = idx;
    piece.start = t;
    piece.scale = fence.scale;
    piece.scale.x += (static_cast<float>(msvcRand(rng)) * kRandScale - 0.5f) * fence.randomScale.x;
    piece.scale.y += (static_cast<float>(msvcRand(rng)) * kRandScale - 0.5f) * fence.randomScale.y;
    piece.scale.z += (static_cast<float>(msvcRand(rng)) * kRandScale - 0.5f) * fence.randomScale.z;
    piece.span = fence_spline::advance(c, t, (mesh->maxX - mesh->minX) * piece.scale.x);
    piece.gap = fence_spline::advance(c, t + piece.span, mesh->splineLengthOffset * piece.scale.x);
    const float length = piece.span + piece.gap;
    ++inTurn;
    turnLength += length;
    if (inTurn >= listSize) {
      if (turnLength <= 0.0f) break;
      inTurn = 0;
      turnLength = 0.0f;
    }
    out.push_back(piece);
    t += length;
    ++counter;
  }
  return out;
}

Mesh bendFencePiece(const Mesh& mesh, const FencePiece& piece, const FenceSpec& fence,
                    const std::function<float(float, float)>& groundHeight) {
  Mesh out = mesh;
  const std::span<const Vec3> c(fence.controlPoints);
  const float minX = mesh.boundsMin.x * piece.scale.x, maxX = mesh.boundsMax.x * piece.scale.x;
  const float width = maxX - minX;
  for (Vec3& v : out.positions) {
    const float along = width != 0.0f ? (v.x * piece.scale.x - minX) / width : 0.0f;
    const float p = along * piece.span + piece.start;
    const Vec3 d = fence_spline::direction(c, p);
    const Vec3 side{-d.z, 0.0f, d.x};  // cross(d, (0, 1, 0))
    const Vec3 q = fence_spline::point(c, p) + side * (v.z * piece.scale.z);
    v = Vec3{q.x, v.y * piece.scale.y + groundHeight(q.x, q.z), q.z} + fence.offset;
  }
  computeNormals(out);
  computeBounds(out);
  return out;
}

void appendMesh(Mesh& dst, const Mesh& src) {
  const auto base = static_cast<std::uint32_t>(dst.positions.size());
  dst.positions.insert(dst.positions.end(), src.positions.begin(), src.positions.end());
  dst.normals.insert(dst.normals.end(), src.normals.begin(), src.normals.end());
  dst.uvs.insert(dst.uvs.end(), src.uvs.begin(), src.uvs.end());
  dst.sourceVertex.insert(dst.sourceVertex.end(), src.sourceVertex.begin(), src.sourceVertex.end());
  dst.smoothing.insert(dst.smoothing.end(), src.smoothing.begin(), src.smoothing.end());
  for (const MeshGroup& g : src.groups) {
    auto it = std::find_if(dst.groups.begin(), dst.groups.end(), [&](const MeshGroup& d) { return d.material == g.material; });
    if (it == dst.groups.end()) {
      MeshGroup ng = g;
      ng.indices.clear();
      dst.groups.push_back(std::move(ng));
      it = dst.groups.end() - 1;
    }
    for (std::uint32_t i : g.indices) it->indices.push_back(i + base);
  }
  computeBounds(dst);
}

}  // namespace supreme::model
