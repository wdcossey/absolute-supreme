#include "physics/collision.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <map>

#include "core/strings.hpp"
#include "level/level.hpp"
#include "model/objects.hpp"
#include "physics/rider.hpp"

namespace supreme::physics {

// ---- shapes and the broad phase ---------------------------------------------------------------

void CollisionShape::finish() {
  if (triangles.empty()) {
    boundsMin = boundsMax = center;
    return;
  }
  boundsMin = boundsMax = triangles.front();
  for (const Vec3& v : triangles) {
    boundsMin = {std::min(boundsMin.x, v.x), std::min(boundsMin.y, v.y), std::min(boundsMin.z, v.z)};
    boundsMax = {std::max(boundsMax.x, v.x), std::max(boundsMax.y, v.y), std::max(boundsMax.z, v.z)};
  }
  if (radius <= 0.0f) {
    center = (boundsMin + boundsMax) * 0.5f;
    radius = length(boundsMax - boundsMin) * 0.5f;
  }
}

std::size_t CollisionWorld::add(CollisionShape shape) {
  const std::size_t index = shapes_.size();
  const float r = shape.radius;
  const int x0 = static_cast<int>(std::floor((shape.center.x - r) / kCell));
  const int x1 = static_cast<int>(std::floor((shape.center.x + r) / kCell));
  const int z0 = static_cast<int>(std::floor((shape.center.z - r) / kCell));
  const int z1 = static_cast<int>(std::floor((shape.center.z + r) / kCell));
  for (int cx = x0; cx <= x1; ++cx)
    for (int cz = z0; cz <= z1; ++cz) cells_[key(cx, cz)].push_back(static_cast<std::uint32_t>(index));
  shapes_.push_back(std::move(shape));
  stamp_.push_back(0);
  return index;
}

void CollisionWorld::query(Vec3 center, float radius, std::vector<std::size_t>& out) const {
  out.clear();
  if (shapes_.empty()) return;
  if (++queryId_ == 0) {
    std::fill(stamp_.begin(), stamp_.end(), 0u);
    queryId_ = 1;
  }
  const int x0 = static_cast<int>(std::floor((center.x - radius) / kCell));
  const int x1 = static_cast<int>(std::floor((center.x + radius) / kCell));
  const int z0 = static_cast<int>(std::floor((center.z - radius) / kCell));
  const int z1 = static_cast<int>(std::floor((center.z + radius) / kCell));
  for (int cx = x0; cx <= x1; ++cx)
    for (int cz = z0; cz <= z1; ++cz) {
      const auto it = cells_.find(key(cx, cz));
      if (it == cells_.end()) continue;
      for (std::uint32_t i : it->second) {
        if (stamp_[i] == queryId_) continue;
        stamp_[i] = queryId_;
        const CollisionShape& s = shapes_[i];
        const Vec3 d = s.center - center;
        const float reach = s.radius + radius;
        if (dot(d, d) < reach * reach) out.push_back(i);
      }
    }
  std::sort(out.begin(), out.end());
}

// ---- narrow phase -----------------------------------------------------------------------------

bool segmentTriangle(Vec3 a, Vec3 b, Vec3 v0, Vec3 v1, Vec3 v2, Vec3& hit) noexcept {
  // The caller's plane: n = (v1 - v0) x (v2 - v0), d = n . v0 (FUN_10002a80 / FUN_10002d50).
  const Vec3 n = cross(v1 - v0, v2 - v0);
  const float d = dot(n, v0);
  const float denom = dot(b - a, n);
  if (denom == 0.0f) return false;
  const float num = d - dot(n, a);
  if (denom > 0.0f) {
    if (num > denom || num < 0.0f) return false;
  } else {
    if (num < denom || num > 0.0f) return false;
  }
  hit = (b - a) * (num / denom) + a;
  // Inside or on the edges: the three edge cross products point the same way.
  const Vec3 c1 = cross(v1 - v0, hit - v0);
  const Vec3 c2 = cross(v2 - v1, hit - v1);
  const Vec3 c3 = cross(v0 - v2, hit - v2);
  return dot(c1, c3) >= 0.0f && dot(c1, c2) >= 0.0f;
}

std::optional<SweepHit> sweep(const CollisionShape& shape, std::span<const Vec3> from, std::span<const Vec3> to) noexcept {
  const std::size_t n = std::min(from.size(), to.size());
  // The swept box of all points against the shape's box first (the game culls per partition block).
  Vec3 lo = from.empty() ? Vec3{} : from[0], hi = lo;
  for (std::size_t i = 0; i < n; ++i)
    for (const Vec3& p : {from[i], to[i]}) {
      lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
      hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
  if (n == 0 || hi.x < shape.boundsMin.x || lo.x > shape.boundsMax.x || hi.y < shape.boundsMin.y ||
      lo.y > shape.boundsMax.y || hi.z < shape.boundsMin.z || lo.z > shape.boundsMax.z)
    return std::nullopt;
  std::optional<SweepHit> best;
  float bestT = FLT_MAX;
  const std::vector<Vec3>& t = shape.triangles;
  for (std::size_t k = 0; k + 2 < t.size(); k += 3) {
    const Vec3 v0 = t[k], v1 = t[k + 1], v2 = t[k + 2];
    const Vec3 normal = cross(v1 - v0, v2 - v0);
    for (std::size_t i = 0; i < n; ++i) {
      Vec3 hit;
      if (!segmentTriangle(from[i], to[i], v0, v1, v2, hit)) continue;
      // t = |hit - from| / |to - from|; a point that hardly moved hits at 0 (FUN_10002a80: 1e-5 m^2).
      const Vec3 move = to[i] - from[i];
      const float move2 = dot(move, move);
      float frac = 0.0f;
      if (move2 >= 1e-5f) frac = length(hit - from[i]) / std::sqrt(move2);
      if (frac < bestT && dot(move, normal) <= 0.0f) {
        bestT = frac;
        best = SweepHit{frac, normal, i};
      }
    }
  }
  return best;
}

RayHit castRay(const CollisionShape& shape, Vec3 from, Vec3 ray) noexcept {
  RayHit out;
  const Vec3 to = from + ray;
  const Vec3 lo{std::min(from.x, to.x), std::min(from.y, to.y), std::min(from.z, to.z)};
  const Vec3 hi{std::max(from.x, to.x), std::max(from.y, to.y), std::max(from.z, to.z)};
  if (hi.x < shape.boundsMin.x || lo.x > shape.boundsMax.x || hi.y < shape.boundsMin.y || lo.y > shape.boundsMax.y ||
      hi.z < shape.boundsMin.z || lo.z > shape.boundsMax.z)
    return out;
  float best = FLT_MAX;
  const std::vector<Vec3>& t = shape.triangles;
  for (std::size_t k = 0; k + 2 < t.size(); k += 3) {
    Vec3 hit;
    if (!segmentTriangle(from, to, t[k], t[k + 1], t[k + 2], hit)) continue;
    ++out.crossings;
    const Vec3 d = from - hit;
    const float d2 = dot(d, d);
    if (d2 < best) {
      best = d2;
      out.normal = cross(t[k + 1] - t[k], t[k + 2] - t[k]);
    }
  }
  if (out.crossings > 0) out.distance = std::sqrt(best);
  return out;
}

namespace {

// Squared distance from p to the triangle (the minimum of the plane distance inside the triangle, the
// three edges and the three corners: FUN_10002210, FUN_100023a0, V3_V3_Sub_Norm).
float triangleDistance2(Vec3 p, Vec3 a, Vec3 b, Vec3 c) noexcept {
  const Vec3 n = cross(b - a, c - a);
  const float n2 = dot(n, n);
  float best = FLT_MAX;
  if (n2 > 0.0f) {
    const float s = dot(p - a, n);
    const Vec3 q = p - n * (s / n2);
    const Vec3 c1 = cross(b - a, q - a), c2 = cross(c - b, q - b), c3 = cross(a - c, q - c);
    if (dot(c1, n) >= 0.0f && dot(c2, n) >= 0.0f && dot(c3, n) >= 0.0f) best = s * s / n2;
  }
  auto edge = [&](Vec3 e0, Vec3 e1) {
    const Vec3 e = e1 - e0;
    const float e2 = dot(e, e);
    const float u = e2 > 0.0f ? std::clamp(dot(p - e0, e) / e2, 0.0f, 1.0f) : 0.0f;
    const Vec3 d = p - (e0 + e * u);
    best = std::min(best, dot(d, d));
  };
  edge(a, b);
  edge(b, c);
  edge(c, a);
  return best;
}

}  // namespace

std::optional<Vec3> nearestNormal(const CollisionShape& shape, Vec3 p, const Ground* ground) noexcept {
  float best = FLT_MAX;
  Vec3 normal;
  int count = 0;
  const std::vector<Vec3>& t = shape.triangles;
  for (std::size_t k = 0; k + 2 < t.size(); k += 3) {
    const Vec3 a = t[k], b = t[k + 1], c = t[k + 2];
    const float d = triangleDistance2(p, a, b, c);
    const bool tie = (d - best) * (d - best) < 1e-4f && best < FLT_MAX;
    if (!tie && !(d < best)) continue;
    // Only triangles with a corner above the ground count (Y down: above = smaller y).
    bool above = ground == nullptr;
    for (const Vec3& v : {a, b, c})
      if (!above && v.y < ground->height(v.x, v.z)) above = true;
    if (!above) continue;
    const Vec3 n = cross(b - a, c - a);
    if (tie) {
      normal = normal + n;
      ++count;
    } else {
      best = d;
      normal = n;
      count = 1;
    }
  }
  if (count == 0) return std::nullopt;
  const float l2 = dot(normal, normal);
  if (!(l2 > 0.0f)) return std::nullopt;
  return normal * (1.0f / std::sqrt(l2));
}

// ---- building the level's shapes --------------------------------------------------------------

CollisionWorld buildCollisionWorld(const GameFs& fs, const level::Level& level, std::string* report) {
  CollisionWorld world;
  const model::ObjectClasses classes = model::ObjectClasses::load(fs, toLowerAscii(level.ref.weather));
  model::ModelLoader loader = model::ModelLoader::forLevelObjects(fs);

  // Per object type: the space models of its parts (model space, metres) and the box of each part's
  // space and visible meshes (the Trimesh bounding sphere, FUN_10133650).
  struct Part {
    std::vector<model::Vec3> triangles;
    model::Vec3 boxMin, boxMax;
  };
  std::map<std::string, std::vector<Part>> byType;
  std::size_t shapes = 0, triangles = 0, typesWithShapes = 0;
  for (const level::PlacedObject& o : level.objects.objects) {
    const std::string lower = toLowerAscii(o.type);
    auto it = byType.find(lower);
    if (it == byType.end()) {
      std::vector<Part> parts;
      for (const model::MeshClass& mc : classes.meshClasses(o.type)) {
        if (toLowerAscii(mc.trimeshFile).find("/objects/editor_") != std::string::npos) continue;
        std::optional<model::Model> space = loader.load(mc.trimeshFile, mc.materialFile, -1);
        if (!space || space->trimesh.spaceModel.empty() || space->mesh.positions.empty()) continue;
        Part part;
        const model::Mesh& mesh = space->mesh;
        for (const model::MeshGroup& g : mesh.groups)
          for (std::uint32_t idx : g.indices) part.triangles.push_back(mesh.positions[idx]);
        if (part.triangles.empty()) continue;
        part.boxMin = mesh.boundsMin;
        part.boxMax = mesh.boundsMax;
        if (std::optional<model::Model> visible = loader.load(mc.trimeshFile, mc.materialFile, 0);
            visible && !visible->mesh.positions.empty()) {
          const model::Mesh& v = visible->mesh;
          part.boxMin = {std::min(part.boxMin.x, v.boundsMin.x), std::min(part.boxMin.y, v.boundsMin.y),
                         std::min(part.boxMin.z, v.boundsMin.z)};
          part.boxMax = {std::max(part.boxMax.x, v.boundsMax.x), std::max(part.boxMax.y, v.boundsMax.y),
                         std::max(part.boxMax.z, v.boundsMax.z)};
        }
        parts.push_back(std::move(part));
      }
      if (!parts.empty()) ++typesWithShapes;
      it = byType.emplace(lower, std::move(parts)).first;
    }
    if (it->second.empty()) continue;
    const auto q = o.quat.matrix();
    Mat3 r;
    for (std::size_t i = 0; i < 9; ++i) r.m[i] = q[i];
    const float s = o.uniformScale;
    const Vec3 at{o.position.x, o.position.y, o.position.z};
    auto place = [&](model::Vec3 v) { return r * (Vec3{v.x, v.y, v.z} * s) + at; };
    for (const Part& part : it->second) {
      CollisionShape shape;
      shape.name = o.type;
      shape.scale = s;
      shape.triangles.reserve(part.triangles.size());
      for (const model::Vec3& v : part.triangles) shape.triangles.push_back(place(v));
      shape.center = place((part.boxMin + part.boxMax) * 0.5f);
      shape.radius = length(Vec3{part.boxMax.x - part.boxMin.x, part.boxMax.y - part.boxMin.y,
                                 part.boxMax.z - part.boxMin.z}) * 0.5f * std::fabs(s);
      shape.finish();
      triangles += shape.triangleCount();
      ++shapes;
      world.add(std::move(shape));
    }
  }
  if (report) {
    char buf[160];
    std::snprintf(buf, sizeof buf, "%zu collision shapes (%zu triangles) from %zu object types", shapes, triangles,
                  typesWithShapes);
    *report = buf;
  }
  return world;
}

}  // namespace supreme::physics
