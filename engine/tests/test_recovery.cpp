// Safety splines and the fall-recovery tracker (physics/recovery.hpp), synthetic.
#include <cmath>

#include "physics/recovery.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::physics;

namespace {

level::Fence line(std::vector<level::Vec3> points, bool safety = true) {
  level::Fence f;
  f.safetySpline = safety;
  f.controlPoints = std::move(points);
  return f;
}

}  // namespace

TEST_CASE("recovery: the safety spline is a uniform cubic B-spline over the control points") {
  const SafetySplines s({line({{0, 0, 0}, {0, 0, 6}, {0, 0, 12}, {0, 0, 18}, {6, 0, 24}}), line({{100, 0, 0}, {100, 0, 1}}, false)}, 0.0f);
  REQUIRE(s.splines().size() == 1);  // only safety splines
  const auto& sp = s.splines()[0];
  // p = 0: (P0 + 4 P1 + P2) / 6; p = 1: (P1 + 4 P2 + P3) / 6
  CHECK_NEAR(SafetySplines::evaluate(sp, 0.0f).z, 6.0, 1e-5);
  CHECK_NEAR(SafetySplines::evaluate(sp, 1.0f).z, 12.0, 1e-5);
  CHECK_NEAR(SafetySplines::evaluate(sp, 2.0f).x, 1.0, 1e-5);  // (P2 + 4 P3 + P4) / 6
  // indices past the end are clamped: p = 4 is the last point
  CHECK_NEAR(SafetySplines::evaluate(sp, 4.0f).x, 6.0, 1e-5);
  const Vec3 d = SafetySplines::direction(sp, 0.5f);
  CHECK_NEAR(d.z, 1.0, 1e-4);
  CHECK_NEAR(d.y, 0.0, 1e-9);
  // the direction's parameter is clamped to n - 3.5 = 1.5
  const Vec3 dEnd = SafetySplines::direction(sp, 3.9f);
  const Vec3 d15 = SafetySplines::direction(sp, 1.5f);
  CHECK_NEAR(dEnd.x, d15.x, 1e-6);
  CHECK_NEAR(dEnd.z, d15.z, 1e-6);
}

TEST_CASE("recovery: the tracker keeps the nearest course point every 10 ticks") {
  const SafetySplines s({line({{0, 0, 0}, {0, 0, 10}, {0, 0, 20}, {0, 0, 30}, {0, 0, 40}, {0, 0, 50}})}, 75.0f);
  RecoveryTracker t(&s);
  CHECK(!t.point());
  t.update({30, 0, 20});  // tick 0: a search
  auto p = t.point();
  REQUIRE(p);
  CHECK_NEAR(p->position.x, 0.0, 1e-4);
  CHECK_NEAR(p->position.z, 20.0, 0.1);
  CHECK_NEAR(p->direction.z, 1.0, 1e-4);  // along the spline, i.e. down the course
  for (int i = 0; i < 9; ++i) t.update({30, 0, 35});  // ticks 1..9: no search
  CHECK_NEAR(t.point()->position.z, 20.0, 0.1);
  t.update({30, 0, 35});  // tick 10
  CHECK_NEAR(t.point()->position.z, 35.0, 0.1);
  // outside every box (75 m): the last point stays
  for (int i = 0; i < 60; ++i) t.update({500, 0, 35});
  CHECK_NEAR(t.point()->position.z, 35.0, 0.1);
  t.reset();
  CHECK(!t.point());
}
