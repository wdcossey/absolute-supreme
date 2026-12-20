// Rider physics on synthetic input (no game data).
#include <cmath>
#include <cstring>

#include "core/config.hpp"
#include "physics/body.hpp"
#include "physics/rider.hpp"
#include "physics/tuning.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::physics;

namespace {

// Tuning with every force off, so a test can switch on just the one it looks at.
GenericPhysics quietGeneric() {
  GenericPhysics g;
  g.normal_friction_coeff = 0.0f;
  g.air_fluid_friction_coeff = 0.0f;
  g.air_fluid_friction_coeff_fall = 0.0f;
  g.board_friction_coeff = 0.0f;
  g.board_canting_friction_coeff = 0.0f;
  g.reference_speed_factor = 0.0f;
  g.halfpipe_reference_speed_factor = 0.0f;
  return g;
}

PlayerPhysics quietPlayer(float mass = 60.0f) {
  PlayerPhysics p;
  p.mass = mass;
  p.fluid_friction_coeff = 0.0f;
  return p;
}

RiderSettings noGravity(bool halfpipe = false) {
  RiderSettings s;
  s.halfpipe = halfpipe;
  s.gravity = 0.0f;
  return s;
}

float speedOf(const RiderPhysics& r) { return length(r.body().velocity()); }
// Speed as |P| / m. On the ground the two differ: the contact sets v from the move along the surface but
// keeps the size of P (FUN_10015dc0).
float momentumSpeed(const RiderPhysics& r) { return length(r.body().momentum()) * r.body().inverseMass(); }

// A slope that stops: y = slope * z up to z = edge, then a drop (Y down) and flat.
class StepGround final : public Ground {
 public:
  StepGround(float slope, float edge, float drop) : slope_(slope), edge_(edge), drop_(drop) {}
  float height(float, float z) const override { return z < edge_ ? slope_ * z : slope_ * edge_ + drop_; }
  MaterialPhysics material(float, float) const override { return {}; }

 private:
  float slope_, edge_, drop_;
};

// Puts the rider on a plane y = sx x + sz z: body axes on the surface (nose downhill along z), the board
// points resting at the 0.1 m skin depth, moving downhill at the given speed.
void placeOnPlane(RiderPhysics& r, float slope, float z, float speed) {
  const float norm = std::sqrt(1.0f + slope * slope);
  const Vec3 fwd{0.0f, slope / norm, 1.0f / norm}, down{0.0f, 1.0f / norm, -slope / norm}, right{1.0f, 0.0f, 0.0f};
  const Mat3 rot{{right.x, down.x, fwd.x, right.y, down.y, fwd.y, right.z, down.z, fwd.z}};
  // The middle point is at (0, rideHeight, 0) in the body; put it 0.1 m under the surface.
  const Vec3 mid = rot * Vec3{0.0f, r.settings().rideHeight, 0.0f};
  const Vec3 surface{0.0f, slope * z, z};
  r.reset(surface + down * 0.1f - mid, rot, fwd * speed, false);
}

}  // namespace

TEST_CASE("physics: the integrator is semi-implicit Euler") {
  RigidBody b;
  b.reset(2.0f, {1, 1, 1}, {1, 2, 3}, Mat3{}, {0.5f, 0, -1});
  const Vec3 f{4, -2, 0};  // a = (2, -1, 0)
  const int n = 50;
  const float dt = 0.01f;
  for (int i = 0; i < n; ++i) b.integrate({&f, 1}, dt);
  // v_n = v0 + n a dt; x_n = x0 + n dt v0 + a dt^2 n (n + 1) / 2 (the new velocity moves the body).
  const double k = dt * dt * n * (n + 1) / 2.0;
  CHECK_NEAR(b.velocity().x, 0.5 + n * 2 * dt, 1e-5);
  CHECK_NEAR(b.velocity().y, -n * dt, 1e-5);
  CHECK_NEAR(b.position().x, 1 + n * dt * 0.5 + 2 * k, 1e-4);
  CHECK_NEAR(b.position().y, 2 - k, 1e-4);
  CHECK_NEAR(b.position().z, 3 - n * dt, 1e-4);
  CHECK_NEAR(b.momentum().x, 2.0 * b.velocity().x, 1e-5);
  // undo puts back the state before the last step.
  const Vec3 before = b.position();
  b.integrate({&f, 1}, dt);
  b.undo();
  CHECK(b.position().x == before.x && b.position().y == before.y && b.position().z == before.z);
}

TEST_CASE("physics: setPose takes the direction of the move and keeps the momentum's size") {
  RigidBody b;
  b.reset(10.0f, {1, 1, 1}, {0, 0, 0}, Mat3{}, {0, 0, 5});
  b.integrate({}, 0.01f);                // moves to z = 0.05, P = (0, 0, 50)
  b.setPose({0.03f, 0, 0.04f}, Mat3{});  // pushed sideways
  CHECK_NEAR(b.velocity().x, 3.0, 1e-4);  // (x - x_before) / dt
  CHECK_NEAR(b.velocity().z, 4.0, 1e-4);
  CHECK_NEAR(length(b.momentum()), 50.0, 1e-3);
  CHECK_NEAR(b.momentum().x, 30.0, 1e-3);
  // setMomentumMagnitude scales P only; v is left for the next integrate to recompute.
  b.setMomentumMagnitude(100.0f);
  CHECK_NEAR(length(b.momentum()), 100.0, 1e-3);
  CHECK_NEAR(b.velocity().x, 3.0, 1e-4);
}

TEST_CASE("physics: angular momentum is clamped and turns the rotation") {
  RigidBody b;
  b.reset(1.0f, {1, 1, 1}, {}, Mat3{}, {});
  b.addAngularMomentum({0, 0, 10});
  b.clampAngularMomentum(2.0f);
  CHECK_NEAR(length(b.angularMomentum()), 2.0, 1e-5);
  b.addAngularMomentum({});  // recompute w from the clamped L
  CHECK_NEAR(b.angularVelocity().z, 2.0, 1e-5);
  for (int i = 0; i < 100; ++i) {
    b.integrate({}, 0.01f);
    b.orthonormalize();
  }
  // About 2 rad around z after 1 s (first-order steps).
  const float angle = std::atan2(b.rotation().m[3], b.rotation().m[0]);
  CHECK_NEAR(angle, 2.0, 0.05);
}

TEST_CASE("physics: flight is gravity plus linear air drag") {
  GenericPhysics g = quietGeneric();
  g.air_fluid_friction_coeff = 4.0f;
  const float m = 55.0f;
  RiderPhysics r(g, quietPlayer(m));
  const Vec3 v0{3, -8, 30};  // rising (v.y < 0): no reference-speed pull
  r.reset({100, -50, 200}, Mat3{}, v0, true);
  // Reference in double: v' = v (1 - c dt) + g dt (0, 1, 0), x' = x + v' dt, c = k / m.
  double vx = v0.x, vy = v0.y, vz = v0.z, x = 100, y = -50, z = 200;
  const double c = 4.0 / m, dt = 0.01;
  for (int i = 0; i < 60; ++i) {  // still rising after 60 ticks
    r.step({}, nullptr);
    vx = vx * (1 - c * dt);
    vy = vy * (1 - c * dt) + 9.81 * dt;
    vz = vz * (1 - c * dt);
    x += vx * dt;
    y += vy * dt;
    z += vz * dt;
  }
  CHECK(r.airborne());
  CHECK_NEAR(r.body().position().x, x, 1e-3);
  CHECK_NEAR(r.body().position().y, y, 1e-3);
  CHECK_NEAR(r.body().position().z, z, 1e-3);
  CHECK_NEAR(r.body().velocity().y, vy, 1e-4);
}

TEST_CASE("physics: moving downwards pulls the speed towards the reference speed") {
  GenericPhysics g = quietGeneric();
  g.reference_speed = 20.0f;
  g.reference_speed_factor = 0.001f;
  RiderPhysics r(g, quietPlayer(), BoardPhysics{}, noGravity());
  r.reset({}, Mat3{}, {0, 3, 39}, true);  // v.y > 0
  const double s0 = std::sqrt(9.0 + 39.0 * 39.0);
  for (int i = 0; i < 200; ++i) r.step({}, nullptr);
  // Each tick closes 0.1 % of the gap.
  const double expected = 20.0 + (s0 - 20.0) * std::pow(0.999, 200);
  CHECK_NEAR(speedOf(r), expected, 0.02);
  // Moving upwards: no pull.
  r.reset({}, Mat3{}, {0, -3, 39}, true);
  for (int i = 0; i < 200; ++i) r.step({}, nullptr);
  CHECK_NEAR(speedOf(r), s0, 1e-3);
  // Neither while fallen.
  r.reset({}, Mat3{}, {0, 3, 39}, true);
  RiderInput fallen;
  fallen.fallen = true;
  for (int i = 0; i < 200; ++i) r.step(fallen, nullptr);
  CHECK_NEAR(speedOf(r), s0, 1e-3);
  // The halfpipe flag switches to the halfpipe keys.
  g.halfpipe_reference_speed = 16.0f;
  g.halfpipe_reference_speed_factor = 0.002f;
  RiderPhysics hp(g, quietPlayer(), BoardPhysics{}, noGravity(true));
  CHECK_NEAR(hp.referenceSpeed(), 16.0, 1e-6);
  CHECK_NEAR(hp.referenceFactor(), 0.002, 1e-9);
}

TEST_CASE("physics: fallen riders get the fall air drag") {
  GenericPhysics g = quietGeneric();
  g.air_fluid_friction_coeff = 4.0f;
  g.air_fluid_friction_coeff_fall = 14.0f;
  RiderPhysics r(g, quietPlayer(50.0f), BoardPhysics{}, noGravity());
  RiderInput in;
  in.fallen = true;
  r.reset({}, Mat3{}, {0, 0, 10}, true);
  r.step(in, nullptr);
  CHECK_NEAR(r.body().velocity().z, 10.0 * (1.0 - 14.0 / 50.0 * 0.01), 1e-5);
}

TEST_CASE("physics: sliding down a frictionless slope gains g sin(theta)") {
  const float slope = 0.25f;  // y = 0.25 z: downhill is +z (Y down)
  PlaneGround ground(0.0f, 0.0f, slope);
  RiderPhysics r(quietGeneric(), quietPlayer());
  const float s = 5.0f;
  placeOnPlane(r, slope, 10.0f, s);
  for (int i = 0; i < 100; ++i) r.step({}, &ground);
  CHECK(!r.airborne());
  // Moving downhill, the reference-speed step sets |P| = m |v| at the start of every tick (here with
  // factor 0), so the part of g dt across the slope that the contact keeps in |P| is dropped again: the
  // speed grows by g sin(theta) per second.
  const double sinTheta = slope / std::sqrt(1.0 + slope * slope);
  CHECK_NEAR(momentumSpeed(r), s + 9.81 * sinTheta, 0.02);
  CHECK_NEAR(speedOf(r), s + 9.81 * sinTheta, 0.02);
  // The board points stay at the skin: about 0.1 m into the snow (pushed back to it every tick).
  for (std::size_t i = 0; i < 3; ++i) {
    const Vec3 p = r.body().rotation() * r.contactPoints()[i] + r.body().position();
    CHECK_NEAR(p.y - ground.height(p.x, p.z), 0.1, 0.005);
  }
  // The body stays square to the slope.
  CHECK_NEAR(r.body().rotation().m[4], 1.0 / std::sqrt(1.0 + slope * slope), 1e-3);
}

TEST_CASE("physics: Coulomb friction is mu g, fluid friction linear in speed") {
  PlaneGround flat(0.0f, 0.0f, 0.0f, MaterialPhysics{2.0f, 0.5f, 1.0f, 0.0f});
  GenericPhysics g = quietGeneric();
  g.normal_friction_coeff = 0.05f;
  RiderPhysics r(g, quietPlayer());
  r.reset({0, -0.5f, 0}, Mat3{}, {0, 0, 10}, false);
  for (int i = 0; i < 100; ++i) r.step({}, &flat);
  // mu = 0.05 * material friction_factor 2 = 0.1: -0.981 m/s per second, plus the bit of the tick's
  // g dt that the contact turns into speed (|P| is kept): sqrt((s - mu g dt)^2 + (g dt)^2).
  const double gdt = 9.81 * 0.01;
  double expected = 10.0;
  for (int i = 0; i < 100; ++i) expected = std::hypot(expected - 0.1 * gdt, gdt);
  CHECK_NEAR(momentumSpeed(r), expected, 5e-3);
  CHECK_NEAR(momentumSpeed(r), 10.0 - 0.1 * 9.81, 0.06);

  PlayerPhysics p = quietPlayer(50.0f);
  p.fluid_friction_coeff = 3.0f;
  RiderPhysics f(quietGeneric(), p);
  f.reset({0, -0.5f, 0}, Mat3{}, {0, 0, 10}, false);
  // k = 3 * fluid_friction_factor 0.5 = 1.5 N s/m on 50 kg. The drag reads v (the move along the
  // ground, u); |P| (S) keeps the turned g dt as above.
  auto fluidReference = [&](double k) {
    double S = 10.0, u = 10.0;
    for (int i = 0; i < 100; ++i) {
      u = S - k / 50.0 * u * 0.01;
      S = std::hypot(u, gdt);
    }
    return S;
  };
  for (int i = 0; i < 100; ++i) f.step({}, &flat);
  CHECK_NEAR(momentumSpeed(f), fluidReference(1.5), 5e-3);
  CHECK_NEAR(momentumSpeed(f), 10.0 * std::pow(1.0 - 1.5 / 50.0 * 0.01, 100), 0.06);
  // Crouched: times squat_fluid_friction_factor (0.5 by default).
  RiderInput squat;
  squat.squat = true;
  f.reset({0, -0.5f, 0}, Mat3{}, {0, 0, 10}, false);
  for (int i = 0; i < 100; ++i) f.step(squat, &flat);
  CHECK_NEAR(momentumSpeed(f), fluidReference(0.75), 5e-3);
}

TEST_CASE("physics: edge grip damps sliding across the board") {
  PlaneGround flat(0.0f, 0.0f, 0.0f);
  GenericPhysics g = quietGeneric();
  g.board_friction_coeff = 0.5f;
  g.board_friction_scale = 3.3f;
  RiderPhysics r(g, quietPlayer());
  CHECK_NEAR(r.gripFalloff(5.0f), 1.0, 1e-6);
  CHECK_NEAR(r.gripFalloff(17.0f), 1.0, 1e-6);
  CHECK_NEAR(r.gripFalloff(26.0f), 1.0 - 0.85 * 0.5, 1e-5);
  CHECK_NEAR(r.gripFalloff(99.0f), 0.15, 1e-6);
  // Board along z (identity rotation: across axis = x). Sliding along x at 4 m/s.
  r.reset({0, -0.5f, 0}, Mat3{}, {4, 0, 0}, false);
  r.step({}, &flat);
  CHECK_NEAR(r.body().velocity().x, 4.0 * (1.0 - 0.5 * 3.3 * 0.01), 1e-4);
  // Riding along the board: no grip force.
  r.reset({0, -0.5f, 0}, Mat3{}, {0, 0, 4}, false);
  r.step({}, &flat);
  CHECK_NEAR(length(r.lastForces().grip), 0.0, 1e-6);
  // Steering turns the grip axis about the model y axis by board_dir_scale * steer.
  RiderInput steer;
  steer.steer = 1.0f;
  r.reset({0, -0.5f, 0}, Mat3{}, {0, 0, 4}, false);
  r.step(steer, &flat);
  CHECK(length(r.lastForces().grip) > 1.0f);
  // No grip while fallen.
  RiderInput fallen;
  fallen.fallen = true;
  r.reset({0, -0.5f, 0}, Mat3{}, {4, 0, 0}, false);
  r.step(fallen, &flat);
  CHECK_NEAR(length(r.lastForces().grip), 0.0, 1e-6);
}

TEST_CASE("physics: leaving a ledge makes the rider airborne until it lands") {
  StepGround ground(0.3f, 20.0f, 3.0f);
  RiderPhysics r(quietGeneric(), quietPlayer());
  placeOnPlane(r, 0.3f, 15.0f, 10.0f);
  bool wasAirborne = false, landed = false;
  for (int i = 0; i < 300 && !landed; ++i) {
    r.step({}, &ground);
    if (r.airborne()) wasAirborne = true;
    if (wasAirborne && !r.airborne()) landed = true;
  }
  CHECK(wasAirborne);
  CHECK(landed);
  CHECK(r.body().position().z > 20.0f);
}

TEST_CASE("physics: the tick is deterministic") {
  const GenericPhysics g;  // the game's defaults, every force on
  PlaneGround ground(0.0f, 0.02f, 0.3f, MaterialPhysics{1.0f, 1.0f, 1.2f, 0.0f});
  auto run = [&]() {
    RiderPhysics r(g, PlayerPhysics{});
    r.reset({5, ground.height(5, 5) - 0.6f, 5}, Mat3{}, {1, 2, 8}, false);
    RiderInput in;
    for (int i = 0; i < 500; ++i) {
      in.steer = std::sin(static_cast<float>(i) * 0.01f);
      in.canting = 0.2f * std::cos(static_cast<float>(i) * 0.02f);
      r.step(in, &ground);
    }
    return r.body().position();
  };
  const Vec3 a = run(), b = run();
  CHECK(std::memcmp(&a, &b, sizeof a) == 0);
}

TEST_CASE("physics: tuning keys and defaults") {
  const config::Segment root = config::parse(
      "normal_friction_coeff = 0.075; air_fluid_friction_coeff = 4; reference_speed = 22;\n"
      "mass = 55; fluid_friction_coeff = 2.5; norm_friction_scale = 1.5; friction_factor = 3;");
  const GenericPhysics g = GenericPhysics::parse(root);
  CHECK_NEAR(g.normal_friction_coeff, 0.075, 1e-7);
  CHECK_NEAR(g.reference_speed, 22.0, 1e-7);
  CHECK_NEAR(g.reference_speed_factor, 0.001, 1e-9);  // default
  CHECK_NEAR(g.board_friction_scale, 200.0, 1e-6);    // default (the shipped file says 3.3)
  const PlayerPhysics p = PlayerPhysics::parse(root);
  CHECK_NEAR(p.mass, 55.0, 1e-7);
  CHECK_NEAR(p.fluid_friction_coeff, 2.5, 1e-7);
  CHECK_NEAR(p.max_jump_impulse, 450.0, 1e-7);
  CHECK_NEAR(BoardPhysics::parse(root).norm_friction_scale, 1.5, 1e-7);
  const MaterialPhysics m = MaterialPhysics::parse(root);
  CHECK_NEAR(m.friction_factor, 3.0, 1e-7);
  CHECK_NEAR(m.direction_friction_factor, 1.0, 1e-7);
  const MaterialPhysics mixed = MaterialPhysics::mix(m, 0.25f, MaterialPhysics{}, 0.75f);
  CHECK_NEAR(mixed.friction_factor, 1.5, 1e-6);
}

TEST_CASE("physics: the board points take only their depth from the board frame") {
  RiderPhysics r(quietGeneric(), quietPlayer());
  // The default board frame puts the board points rideHeight under the origin.
  const auto& p0 = r.contactPoints();
  CHECK_NEAR(p0[0].y, r.settings().rideHeight, 1e-6);
  CHECK_NEAR(p0[1].z, 0.42, 1e-6);
  CHECK_NEAR(p0[2].z, -0.42, 1e-6);
  CHECK_NEAR(p0[3].y, -0.6, 1e-6);
  // A board frame tilted nose-down by 0.1 rad and 0.2 lower: x and z stay the table's, y follows.
  const float a = 0.1f;
  const Mat3 tilt{{1, 0, 0, 0, std::cos(a), std::sin(a), 0, -std::sin(a), std::cos(a)}};
  r.setBoardFrame(tilt, {0.0f, 0.7f, 0.0f});
  PlaneGround far(0.0f, 0.0f, 0.0f);
  r.reset({0, -100, 0}, Mat3{}, {}, true);
  r.setBoardFrame(tilt, {0.0f, 0.7f, 0.0f});
  r.step({}, &far);  // first tick after a reset: taken as they are
  const Vec3 nose = tilt * kBoardPoints[1] + Vec3{0.0f, 0.7f, 0.0f};
  CHECK_NEAR(r.contactPoints()[1].y, nose.y, 1e-5);
  CHECK_NEAR(r.contactPoints()[1].z, 0.42, 1e-6);
  // Afterwards 0.25 new + 0.75 old.
  r.setBoardFrame(Mat3{}, {0.0f, 0.9f, 0.0f});
  r.step({}, &far);
  CHECK_NEAR(r.contactPoints()[0].y, 0.25 * 1.0 + 0.75 * (0.1 * std::cos(a) + 0.7), 1e-5);
}

TEST_CASE("physics: rotationBetween turns one direction onto another") {
  const Vec3 a{0, 0, 1}, b{1, 0, 1};
  const Vec3 t = rotationBetween(a, b) * a;
  CHECK_NEAR(t.x, std::sqrt(0.5), 1e-5);
  CHECK_NEAR(t.z, std::sqrt(0.5), 1e-5);
  const Mat3 same = rotationBetween(a, a * 3.0f);
  CHECK(same.m[0] == 1.0f && same.m[4] == 1.0f && same.m[8] == 1.0f);
  // The angle comes from asin of the cross product: 135 degrees apart turns by 45.
  const Vec3 back = rotationBetween(a, Vec3{1, 0, -1}) * a;
  CHECK_NEAR(back.x, std::sqrt(0.5), 1e-5);
  CHECK_NEAR(back.z, std::sqrt(0.5), 1e-5);
}

TEST_CASE("physics: inertia is a 0.65 x 1.7 x 0.85 m box") {
  RiderPhysics r(quietGeneric(), quietPlayer(60.0f));
  const Vec3 i = r.body().inertia();
  CHECK_NEAR(i.x, (1.7 * 1.7 + 0.85 * 0.85) * 60.0 / 12.0, 1e-3);
  CHECK_NEAR(i.y, (0.65 * 0.65 + 0.85 * 0.85) * 60.0 / 12.0, 1e-3);
  CHECK_NEAR(i.z, (0.65 * 0.65 + 1.7 * 1.7) * 60.0 / 12.0, 1e-3);
}

TEST_CASE("physics: steering turns the rider about its down axis") {
  PlaneGround flat(0.0f, 0.0f, 0.0f);
  const GenericPhysics g = quietGeneric();
  RiderPhysics r(g, quietPlayer());
  r.reset({0, -0.5f, 0}, Mat3{}, {0, 0, 5}, false);
  RiderInput in;
  in.steer = 0.5f;
  for (int i = 0; i < 50; ++i) r.step(in, &flat);
  // On the ground the target is reached at once: L = 0.95 * m * turning_factor * board_dir_scale * steer
  // (no falloff below 17 m/s), about the down axis; positive steer turns the nose to the right (+x).
  const double expectedL = 0.95 * 60.0 * g.turning_factor * g.board_dir_scale * 0.5;
  const Vec3 l = r.body().angularMomentum();
  CHECK_NEAR(l.y, expectedL, 0.02 * expectedL);
  CHECK(r.body().rotation().m[2] > 0.1f);
  // In the air steering needs the air-control factor.
  RiderPhysics air(g, quietPlayer(), BoardPhysics{}, noGravity());
  air.reset({0, -100, 0}, Mat3{}, {0, 0, 5}, true);
  for (int i = 0; i < 10; ++i) air.step(in, nullptr);
  CHECK_NEAR(length(air.body().angularMomentum()), 0.0, 1e-6);
  in.airControl = 1.0f;
  in.updown = 1.0f;
  air.step(in, nullptr);
  // First tick: L = 0.9954 * m * turning_factor * (board_dir_scale_air * steer down - updown_dir_scale * right).
  const double k = 0.9954 * 60.0 * g.turning_factor;
  CHECK_NEAR(air.body().angularMomentum().y, k * g.board_dir_scale_air * 0.5, 1e-3);
  CHECK_NEAR(air.body().angularMomentum().x, -k * g.updown_dir_scale, 1e-3);
}

TEST_CASE("physics: in the air the rider rights itself towards the target") {
  PlaneGround ground(0.0f, 0.0f, 0.0f);
  RiderPhysics r(quietGeneric(), quietPlayer(), BoardPhysics{}, noGravity());
  const float a = 0.5f;  // rolled 0.5 rad about the nose
  const Mat3 roll{{std::cos(a), -std::sin(a), 0, std::sin(a), std::cos(a), 0, 0, 0, 1}};
  r.reset({0, -100, 0}, roll, {0, 0, 5}, true);
  // The torque is small (0.05 m, blended in at 1 % a tick): 0.5 rad take about 4.5 s.
  for (int i = 0; i < 100; ++i) r.step({}, &ground);
  CHECK(r.body().angularMomentum().z < -1.0f);  // rolling back
  for (int i = 0; i < 350; ++i) r.step({}, &ground);
  CHECK(r.airborne());
  CHECK(r.body().rotation().m[4] > std::cos(0.1f));  // the down axis is back near vertical
  // Without a ground there is no contact step and no righting.
  r.reset({0, -100, 0}, roll, {0, 0, 5}, true);
  for (int i = 0; i < 300; ++i) r.step({}, nullptr);
  CHECK_NEAR(r.body().rotation().m[4], std::cos(a), 1e-4);
}

TEST_CASE("physics: a jump is an impulse along the up axis plus the spin and flip") {
  PlaneGround flat(0.0f, 0.0f, 0.0f);
  const GenericPhysics g = quietGeneric();
  const PlayerPhysics p = quietPlayer();
  RiderPhysics r(g, p);
  r.reset({0, -0.5f, 0}, Mat3{}, {0, 0, 10}, false);
  r.step({}, &flat);
  const float vy = r.body().velocity().y;
  RiderInput in;
  in.jump = 1.0f;
  in.spin = 0.5f;
  r.step(in, &flat);
  // Full power: max_jump_impulse / m upwards (-y); the filtered acceleration is about zero on the flat.
  CHECK_NEAR(r.body().momentum().y * r.body().inverseMass(), vy - p.max_jump_impulse / p.mass, 0.15);
  CHECK_NEAR(r.body().angularMomentum().y, p.mass * 0.5 * g.spin_scale, 1e-3);
  // The power never goes under jump_init_magnitude_factor.
  r.reset({0, -0.5f, 0}, Mat3{}, {0, 0, 10}, false);
  r.step({}, &flat);
  in = {};
  in.jump = 0.01f;
  const float before = r.body().momentum().y;
  r.step(in, &flat);
  CHECK(r.body().momentum().y - before < -0.9f * p.max_jump_impulse * g.jump_init_magnitude_factor);
  // The push moves the body up without giving it velocity.
  r.reset({0, -0.5f, 0}, Mat3{}, {0, 0, 10}, false);
  in = {};
  in.jumpPush = true;
  const float y0 = r.body().position().y;
  r.step(in, &flat);
  CHECK(r.body().position().y < y0 - 0.5f * g.jump_move_up / (g.jump_move_time_len * 100.0f));
}

TEST_CASE("physics: landing keeps the momentum along the ground and reports the impact") {
  PlaneGround flat(0.0f, 0.0f, 0.0f);
  RiderPhysics r(quietGeneric(), quietPlayer());
  r.reset({0, -0.62f, 0}, Mat3{}, {0, 6, 8}, true);
  bool landed = false;
  for (int i = 0; i < 5 && !landed; ++i) {
    r.step({}, &flat);
    landed = r.events().landed;
  }
  REQUIRE(landed);
  // |P| times f^3, f = |v along the ground| / |v| = 0.8 (the falling speed has grown a little since).
  CHECK(momentumSpeed(r) < 10.0f * 0.8f * 0.8f * 0.8f * 1.05f);
  CHECK(momentumSpeed(r) > 10.0f * 0.75f * 0.75f * 0.75f);
  // The impact is the lost momentum per kg in the body frame: mostly upwards (-y), a little backwards.
  const Vec3 imp = r.events().landingImpulse;
  // At f = 0.8: v (f - 1) = (0, -1.2, -1.6) per kg, x and z times 0.7, over 0.4 * 0.8^2 + 0.6.
  CHECK_NEAR(imp.y, -1.2 / 0.856, 0.1);
  CHECK_NEAR(imp.z, -1.6 * 0.7 / 0.856, 0.1);
  CHECK(!r.airborne());
}

TEST_CASE("physics: the head in the snow is reported") {
  PlaneGround flat(0.0f, 0.0f, 0.0f);
  RiderPhysics r(quietGeneric(), quietPlayer());
  // Upside down (rolled 180 degrees), the head point 0.6 under the origin points into the snow.
  const Mat3 flipped{{-1, 0, 0, 0, -1, 0, 0, 0, 1}};
  r.reset({0, -0.55f, 0}, flipped, {0, 0, 5}, false);
  r.step({}, &flat);
  CHECK(r.events().headHit);
}

TEST_CASE("physics: halfpipe fixplanes pull the rider onto the lip's plane") {
  RiderSettings s = noGravity(true);
  RiderPhysics r(quietGeneric(), quietPlayer(), BoardPhysics{}, s);
  r.setFixplanePoints({{-10, 5, 0}, {10, -3, 0}, {50, 0, 50}});  // the odd third point is dropped
  // Normal (b - a) x up = +z here: the distance is z, within the segment only.
  CHECK_NEAR(r.fixplaneDistance(0, {3, -7, 0.5f}), 0.5, 1e-6);
  CHECK(r.fixplaneDistance(0, {10.5f, 0, 0.5f}) > 1e30f);
  CHECK(r.fixplaneDistance(1, {0, 0, 0}) > 1e30f);
  // 0.5 m in front (inside hjf_plane_pos_width 0.7), at rest: an impulse of hjf_p_factor * 0.5 * m.
  r.reset({0, -50, 0.5f}, Mat3{}, {}, true);
  r.setFixplanePoints({{-10, 0, 0}, {10, 0, 0}});
  r.step({}, nullptr);
  CHECK_NEAR(r.body().velocity().z, -0.5, 1e-4);
  // The damping (hjf_d_factor) takes the speed across back out and the spring sets it again: with
  // both factors -1 the velocity across is minus the distance, an exponential approach (1 % a tick).
  r.step({}, nullptr);
  CHECK_NEAR(r.body().velocity().z, -0.495, 1e-3);
  for (int i = 0; i < 98; ++i) r.step({}, nullptr);
  CHECK_NEAR(r.body().position().z, 0.5 * std::pow(0.99, 100), 0.01);
  // Out of range (1 m in front) or not on a halfpipe: nothing.
  r.reset({0, -50, 1.0f}, Mat3{}, {}, true);
  r.step({}, nullptr);
  CHECK_NEAR(r.body().velocity().z, 0.0, 1e-6);
  RiderPhysics flat(quietGeneric(), quietPlayer(), BoardPhysics{}, noGravity(false));
  flat.setFixplanePoints({{-10, 0, 0}, {10, 0, 0}});
  flat.reset({0, -50, 0.5f}, Mat3{}, {}, true);
  flat.step({}, nullptr);
  CHECK_NEAR(flat.body().velocity().z, 0.0, 1e-6);
}
