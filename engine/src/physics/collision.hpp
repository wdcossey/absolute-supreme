#pragma once
// Collisions with level objects (Supreme_Game.dll Player_Physics.cpp; engine/docs/physics.md, "Object
// collisions").
//
// The game collides the rider with the *space models* of placed objects: the mesh a trimesh config names
// in hx_mesh_name_space_model (149 shipped configs: trees, rocks, fences, ramps, huts, ...). Every mesh
// part of a placed object becomes a Polygon_Model_Space_Object; the ones whose trimesh has a space model
// are solid (Physics::mass 100000 > 0). There are no spheres, boxes or cylinders: the narrow phase is
// always points against triangles.
//
//   - a sweep (step 8 of the tick): eight points of the rider (the board outline, a point above the
//     origin and the head) move from where they were to where they are; the first one to cross a
//     triangle against its normal is the hit (FUN_10002a80, FUN_1011ae00);
//   - an inside test (steps 9 and 12): a point is inside a shape when a ray from it crosses the shape's
//     triangles an odd number of times (FUN_10002d50, FUN_10003c10); the nearest crossing gives a depth
//     and a normal;
//   - a push direction (step 12): the normal of the triangle nearest to the points' centroid
//     (FUN_10003000, FUN_10003cf0).
//
// Shapes are kept in world coordinates (the game tests in the object's frame; the results are the same
// except for the resting depth, which it measures in unscaled object units: CollisionShape::scale).
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "physics/body.hpp"

namespace supreme {
class GameFs;
}
namespace supreme::level {
struct Level;
}

namespace supreme::physics {

class Ground;

// One placed space model.
struct CollisionShape {
  std::string name;              // the object type ("Tree_Fir_2"), for reports
  std::vector<Vec3> triangles;   // world coordinates, three corners per triangle, in the mesh's winding:
                                 // the normal (v1 - v0) x (v2 - v0) points out of the object
  Vec3 center;                   // bounding sphere (FUN_10133650: the centre and half diagonal of the
  float radius = 0.0f;           //   box around the space model and the visible mesh)
  Vec3 boundsMin, boundsMax;     // box around the triangles
  float scale = 1.0f;            // the instance's scale (srNode scale)

  std::size_t triangleCount() const noexcept { return triangles.size() / 3; }
  // Box around the triangles; and, when radius is 0, the bounding sphere from that box.
  void finish();
};

// The level's shapes and a grid over them for the broad phase.
class CollisionWorld {
 public:
  std::size_t add(CollisionShape shape);
  // FUN_1009bef0: the shapes whose bounding sphere overlaps the sphere (centre, radius), in the order
  // they were added (the game asks its octree, then keeps |c - centre| < r + radius).
  void query(Vec3 center, float radius, std::vector<std::size_t>& out) const;

  const CollisionShape& shape(std::size_t i) const noexcept { return shapes_[i]; }
  const std::vector<CollisionShape>& shapes() const noexcept { return shapes_; }
  std::size_t size() const noexcept { return shapes_.size(); }
  bool empty() const noexcept { return shapes_.empty(); }

 private:
  static constexpr float kCell = 16.0f;
  static std::int64_t key(int cx, int cz) noexcept {
    return (static_cast<std::int64_t>(cx) << 32) ^ static_cast<std::uint32_t>(cz);
  }
  std::vector<CollisionShape> shapes_;
  std::unordered_map<std::int64_t, std::vector<std::uint32_t>> cells_;
  mutable std::vector<std::uint32_t> stamp_;  // query de-duplication
  mutable std::uint32_t queryId_ = 0;
};

// FUN_1011ae00 (Collision_Primitive_Generic; the 3DNow! twin computes the same): the segment a -> b
// against the triangle (v0, v1, v2). The segment must reach the triangle's plane (both directions count)
// and the crossing must lie inside the triangle or on its edges. hit = the crossing.
bool segmentTriangle(Vec3 a, Vec3 b, Vec3 v0, Vec3 v1, Vec3 v2, Vec3& hit) noexcept;

// The first crossing of a shape by moving points (FUN_10002a80): from[i] -> to[i] crossing a triangle
// against its normal ((to - from) . n <= 0), the smallest fraction t of the move winning.
struct SweepHit {
  float t = 0.0f;       // fraction of the move from from[point] to to[point]
  Vec3 normal;          // the triangle's normal, not normalised
  std::size_t point = 0;
};
std::optional<SweepHit> sweep(const CollisionShape& shape, std::span<const Vec3> from, std::span<const Vec3> to) noexcept;

// A ray against a shape (FUN_10002d50): how many triangles the segment from -> from + ray crosses, and
// the nearest crossing (distance in metres, the triangle's normal, not normalised). Odd = inside.
struct RayHit {
  int crossings = 0;
  float distance = 0.0f;
  Vec3 normal;
  bool inside() const noexcept { return (crossings & 1) != 0; }
};
RayHit castRay(const CollisionShape& shape, Vec3 from, Vec3 ray) noexcept;

// FUN_10003000 + FUN_10003cf0: the unit normal of the triangle nearest to p (ties within 1e-4 m^2
// averaged). Triangles with all three corners under the ground are skipped. nullopt: none left.
std::optional<Vec3> nearestNormal(const CollisionShape& shape, Vec3 p, const Ground* ground) noexcept;

// The collision shapes of a loaded level: every mesh part of every placed object whose trimesh config
// names a space model, placed like the renderer places the visible mesh (position, quat, uniform_scale).
// Not included yet: the fences (meshes swept along a spline; their Fence_Mesh trimeshes do have space
// models, but the engine does not build fence meshes yet). report (optional) gets a one-line summary.
CollisionWorld buildCollisionWorld(const GameFs& fs, const level::Level& level, std::string* report = nullptr);

}  // namespace supreme::physics
