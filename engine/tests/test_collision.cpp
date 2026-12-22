// Object collisions: the narrow phase and the rider's response (synthetic shapes, no game data).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <utility>
#include <vector>

#include "physics/collision.hpp"
#include "physics/rider.hpp"
#include "physics/tuning.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::physics;

namespace {

// An axis-aligned box as a shape: two triangles a face, wound so that (v1 - v0) x (v2 - v0) points out.
CollisionShape box(Vec3 lo, Vec3 hi, const char* name = "box") {
  CollisionShape s;
  s.name = name;
  const Vec3 c = (lo + hi) * 0.5f;
  auto corner = [&](int i) { return Vec3{i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z}; };
  const int faces[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
  for (const auto& f : faces) {
    Vec3 q[4];
    for (int k = 0; k < 4; ++k) q[k] = corner(f[k]);
    const Vec3 n = cross(q[1] - q[0], q[2] - q[0]);
    const Vec3 mid = (q[0] + q[2]) * 0.5f;
    if (dot(n, mid - c) < 0.0f) std::swap(q[1], q[3]);
    for (int t : {0, 1, 2, 0, 2, 3}) s.triangles.push_back(q[t]);
  }
  s.finish();
  return s;
}

GenericPhysics quiet() {
  GenericPhysics g;
  g.normal_friction_coeff = 0.0f;
  g.air_fluid_friction_coeff = 0.0f;
  g.air_fluid_friction_coeff_fall = 0.0f;
  g.board_friction_coeff = 0.0f;
  g.board_canting_friction_coeff = 0.0f;
  g.reference_speed_factor = 0.0f;
  return g;
}

PlayerPhysics player60() {
  PlayerPhysics p;
  p.mass = 60.0f;
  p.fluid_friction_coeff = 0.0f;
  return p;
}

}  // namespace

TEST_CASE("collision: a segment crosses a triangle inside it or on its edges, from either side") {
  const Vec3 v0{0, 0, 0}, v1{1, 0, 0}, v2{0, 1, 0};
  Vec3 hit;
  CHECK(segmentTriangle({0.2f, 0.3f, -1.0f}, {0.2f, 0.3f, 1.0f}, v0, v1, v2, hit));
  CHECK_NEAR(hit.x, 0.2, 1e-6);
  CHECK_NEAR(hit.z, 0.0, 1e-6);
  CHECK(segmentTriangle({0.2f, 0.3f, 3.0f}, {0.2f, 0.3f, -1.0f}, v0, v1, v2, hit));  // the other way
  CHECK(segmentTriangle({0.5f, 0.5f, -1.0f}, {0.5f, 0.5f, 1.0f}, v0, v1, v2, hit));  // on the edge
  CHECK(!segmentTriangle({0.6f, 0.6f, -1.0f}, {0.6f, 0.6f, 1.0f}, v0, v1, v2, hit)); // outside
  CHECK(!segmentTriangle({0.2f, 0.2f, -1.0f}, {0.2f, 0.2f, -0.1f}, v0, v1, v2, hit)); // short of the plane
  CHECK(!segmentTriangle({0.2f, 0.2f, -1.0f}, {0.4f, 0.2f, -1.0f}, v0, v1, v2, hit)); // parallel
}

TEST_CASE("collision: the sweep takes the earliest crossing against a triangle's normal") {
  const CollisionShape b = box({-1, -1, 2}, {1, 1, 4});
  CHECK_NEAR(b.radius, std::sqrt(3.0), 1e-5);
  // Two points moving +z into the face z = 2 (normal -z); the second gets there first.
  const Vec3 from[2] = {{0, 0, 0}, {0.5f, 0, 1}};
  const Vec3 to[2] = {{0, 0, 2.5f}, {0.5f, 0, 3}};
  const std::optional<SweepHit> h = sweep(b, from, to);
  REQUIRE(h.has_value());
  CHECK(h->point == 1);
  CHECK_NEAR(h->t, 0.5, 1e-5);
  CHECK(h->normal.z < 0.0f);
  // Leaving through the far face (moving along its normal) and missing are not hits.
  const Vec3 out0[1] = {{0, 0, 3.5f}}, out1[1] = {{0, 0, 4.5f}};
  CHECK(!sweep(b, out0, out1).has_value());
  const Vec3 miss0[1] = {{3, 0, 0}}, miss1[1] = {{3, 0, 5}};
  CHECK(!sweep(b, miss0, miss1).has_value());
}

TEST_CASE("collision: a ray crossing a shape an odd number of times starts inside") {
  const CollisionShape b = box({-1, -1, -1}, {1, 1, 1});
  const RayHit in = castRay(b, {0.2f, 0.7f, 0.1f}, {0.01f, 10.0f, 0.02f});
  CHECK(in.inside());
  CHECK(in.crossings == 1);
  CHECK_NEAR(in.distance, 0.3, 1e-3);
  CHECK(in.normal.y > 0.0f);
  const RayHit through = castRay(b, {0.2f, -3.0f, 0.1f}, {0.01f, 10.0f, 0.02f});
  CHECK(!through.inside());
  CHECK(through.crossings == 2);
  CHECK(castRay(b, {5, 0, 0}, {0, 10, 0}).crossings == 0);
}

TEST_CASE("collision: the push direction is the normal of the triangle nearest to the point") {
  const CollisionShape b = box({-2, -1, -2}, {2, 1, 2});
  const std::optional<Vec3> top = nearestNormal(b, {0.3f, -0.9f, 0.2f}, nullptr);  // near y = -1 (up)
  REQUIRE(top.has_value());
  CHECK_NEAR(top->y, -1.0, 1e-5);
  const std::optional<Vec3> side = nearestNormal(b, {1.9f, 0.0f, 0.0f}, nullptr);
  REQUIRE(side.has_value());
  CHECK_NEAR(side->x, 1.0, 1e-5);
  // Triangles with every corner under the ground (y above it, Y down) do not count: with the ground at
  // y = -1.5 the whole box is buried and nothing is left.
  PlaneGround ground(-1.5f, 0.0f, 0.0f);
  CHECK(!nearestNormal(b, {0.3f, -0.9f, 0.2f}, &ground).has_value());
}

TEST_CASE("collision: the world returns the shapes whose bounding sphere meets the query") {
  CollisionWorld w;
  w.add(box({-1, -1, -1}, {1, 1, 1}, "a"));
  w.add(box({40, -1, 40}, {42, 1, 42}, "b"));
  w.add(box({-100, -1, 3}, {100, 1, 4}, "long"));  // spans many grid cells
  std::vector<std::size_t> found;
  w.query({0, 0, 0}, 0.5f, found);
  CHECK(found.size() == 2);  // a and the long box's sphere (radius 100)
  w.query({41, 0, 41}, 0.1f, found);
  REQUIRE(found.size() == 2);
  CHECK(found[0] == 1);
  CHECK(found[1] == 2);
  w.query({0, 0, 500}, 1.0f, found);
  CHECK(found.empty());
}

TEST_CASE("collision: a rider flying into a wall is stopped by one impulse and falls") {
  // A wall 1 m ahead (z = 1), the rider moving +z at 15 m/s, no gravity, no snow.
  CollisionWorld w;
  w.add(box({-3, -3, 1}, {3, 3, 2}));
  RiderSettings s;
  s.gravity = 0.0f;
  RiderPhysics r(quiet(), player60(), BoardPhysics{}, s);
  r.setCollisionWorld(&w);
  r.reset({0, 0, 0}, Mat3{}, {0, 0, 15}, true);
  int hits = 0;
  bool fell = false;
  float noseMax = -1e30f;
  for (int i = 0; i < 40; ++i) {
    r.step({}, nullptr);
    hits += r.events().objectHit ? 1 : 0;
    fell = fell || r.events().hitFall;
    noseMax = std::max(noseMax, r.body().position().z + 0.55f);
  }
  CHECK(hits >= 1);
  // J = -1.1 m (v.n - 0.5) n = 17.05 m/s * m back; the impact (17.05 * 60) is over fall_impulse_limit 700.
  CHECK(fell);
  // The speed left is scaled by what the impulse kept (2.05 / 15): the rider barely bounces back.
  CHECK(r.body().velocity().z <= 0.0f);
  CHECK(length(r.body().velocity()) < 1.0f);
  std::printf("  wall: nose reached z = %.3f (wall at 1)\n", static_cast<double>(noseMax));
  // The swept outline is where the pose put the board at the start of the tick, a tick behind the body:
  // the body's nose gets up to one tick's move (0.15 m) past the wall.
  CHECK(noseMax < 1.0f + 15.0f * kTickSeconds + 0.01f);
  // Without the world the rider flies through.
  RiderPhysics free(quiet(), player60(), BoardPhysics{}, s);
  free.reset({0, 0, 0}, Mat3{}, {0, 0, 15}, true);
  for (int i = 0; i < 40; ++i) free.step({}, nullptr);
  CHECK(free.body().position().z > 3.0f);
}

TEST_CASE("collision: a slow brush is a hit without a fall; the board rests on an object like on snow") {
  CollisionWorld w;
  w.add(box({-3, -3, 1}, {3, 3, 2}));
  RiderSettings s;
  s.gravity = 0.0f;
  RiderPhysics slow(quiet(), player60(), BoardPhysics{}, s);
  slow.setCollisionWorld(&w);
  slow.reset({0, 0, 0}, Mat3{}, {0, 0, 2}, true);
  bool hit = false, fell = false;
  for (int i = 0; i < 60; ++i) {
    slow.step({}, nullptr);
    hit = hit || slow.events().objectHit;
    fell = fell || slow.events().hitFall;
  }
  CHECK(hit);
  CHECK(!fell);  // (2 + 0.5) * 1.1 * 60 = 165 < 700

  // A block whose top is at y = 0, the snow 10 m below it: the rider stands on the block.
  CollisionWorld top;
  top.add(box({-5, 0, -5}, {5, 4, 5}));
  PlaneGround snow(10.0f, 0.0f, 0.0f);
  RiderPhysics r(quiet(), player60());
  r.setCollisionWorld(&top);
  // The board's middle point (0.6 m under the origin) 0.05 m into the top.
  r.reset({0, -0.55f, 0}, Mat3{}, {}, false);
  int contacts = 0;
  for (int i = 0; i < 200; ++i) {
    r.step({}, &snow);
    contacts += r.events().objectContact ? 1 : 0;
  }
  CHECK(contacts > 150);
  CHECK(r.body().position().y < 0.0f);  // still on top, not in the snow at 10
  CHECK(r.body().position().y > -0.7f);
}
