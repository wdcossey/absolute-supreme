// Unit tests for the leg IK (anim/leg_ik.hpp) and the material lookup it uses (no game data needed).
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "anim/leg_ik.hpp"
#include "anim/math.hpp"
#include "anim/pose.hpp"
#include "anim/skeleton.hpp"
#include "level/materials.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::anim;

namespace {

constexpr float kPi = std::numbers::pi_v<float>;

float distance(Vec3 a, Vec3 b) { return length(a - b); }

// A leg in the game's riding shape (file units, Y down): hip at the origin, knee forward (+x) and
// down, ankle below the hip.
constexpr Vec3 kHip{0.0f, 0.0f, 0.0f}, kKnee{25.0f, 40.0f, 3.0f}, kAnkle{0.0f, 80.0f, 0.0f};

// Places the leg's knee and ankle after applying a solution the way Rotate_Base does: the thigh turns
// by its rotation about the hip, the shin's world direction by its own rotation.
void applyToLeg(const LegRotations& r, Vec3& knee, Vec3& ankle) {
  knee = kHip + spin(r.thigh) * (kKnee - kHip);
  ankle = knee + spin(r.shin) * (kAnkle - kKnee);
}

Sequence hierarchy(const std::vector<std::pair<std::string, std::string>>& bones) {
  Sequence s;
  for (const auto& [name, parent] : bones) s.bones.push_back(BoneTrack{name, parent, 0, {}});
  return s;
}

// A two-legged skeleton with the game's bone names and a toe under each foot.
struct TestRig {
  Skeleton skeleton;
  LocalPose pose;
  LegIkBones bones;
};

TestRig makeRig(float kneeForward = 25.0f) {
  TestRig rig;
  rig.skeleton = Skeleton::fromSequence(hierarchy({{"Bip01", ""},
                                                   {"Bip01 R Thigh", "Bip01"},
                                                   {"Bip01 R Calf", "Bip01 R Thigh"},
                                                   {"Bip01 R Foot", "Bip01 R Calf"},
                                                   {"Bip01 R Toe0", "Bip01 R Foot"},
                                                   {"Bip01 L Thigh", "Bip01"},
                                                   {"Bip01 L Calf", "Bip01 L Thigh"},
                                                   {"Bip01 L Foot", "Bip01 L Calf"},
                                                   {"Bip01 L Toe0", "Bip01 L Foot"}}));
  rig.pose.resize(rig.skeleton.size());
  auto set = [&](const char* name, Vec3 offset, Quat q = {}) {
    rig.pose[static_cast<std::size_t>(rig.skeleton.find(name))] = {q, offset};
  };
  // Some arbitrary but proper local rotations so that frames are not all identity.
  const Quat tilt = quatFromMatrix(rotZYX(0.2f, -0.1f, 0.3f));
  set("Bip01", {}, quatFromMatrix(rotZYX(0.05f, 0.0f, 0.0f)));
  set("Bip01 R Thigh", {0.0f, 5.0f, -20.0f}, tilt);
  set("Bip01 L Thigh", {0.0f, 5.0f, 20.0f}, tilt);
  for (const char* side : {"R", "L"}) {
    const std::string s = side;
    // The calf keeps the thigh's frame, so the leg is a known bent shape: D = 80, L1 = L2 = 47.2.
    set(("Bip01 " + s + " Calf").c_str(), {kneeForward, 40.0f, 0.0f});
    set(("Bip01 " + s + " Foot").c_str(), {-kneeForward, 40.0f, 0.0f}, quatFromMatrix(rotZYX(0.3f, 0.2f, -0.1f)));
    set(("Bip01 " + s + " Toe0").c_str(), {10.0f, 6.0f, 0.0f});
  }
  rig.bones = *LegIkBones::find(rig.skeleton);
  return rig;
}

float maxAbsDiff(const Mat3& a, const Mat3& b) {
  float m = 0.0f;
  for (int i = 0; i < 9; ++i) m = std::fmax(m, std::fabs(a.m[i] - b.m[i]));
  return m;
}

}  // namespace

TEST_CASE("leg ik: spin is a right-handed rotation by |v|") {
  const Mat3 r = spin({0.0f, 0.0f, kPi / 2});
  const Vec3 x = r * Vec3{1.0f, 0.0f, 0.0f};
  CHECK_NEAR(x.x, 0.0, 1e-6);
  CHECK_NEAR(x.y, 1.0, 1e-6);  // x turns to y about +z
  const Mat3 id = spin({});
  CHECK(maxAbsDiff(id, Mat3{}) == 0.0f);
}

TEST_CASE("leg ik: the solver reaches D - amount and keeps the hip-ankle direction") {
  const float d0 = distance(kHip, kAnkle);
  for (float amount : {5.0f, 12.0f, -3.0f, 0.5f}) {
    const LegRotations r = solveLeg(kHip, kKnee, kAnkle, amount);
    REQUIRE(r.solved);
    CHECK_NEAR(r.targetDistance, d0 - amount, 1e-4);
    Vec3 knee, ankle;
    applyToLeg(r, knee, ankle);
    CHECK_NEAR(distance(kHip, ankle), d0 - amount, 2e-3);
    // Bone lengths stay, the ankle stays on the old hip-ankle line, the knee bends the same way.
    CHECK_NEAR(distance(kHip, knee), distance(kHip, kKnee), 1e-3);
    CHECK_NEAR(distance(knee, ankle), distance(kKnee, kAnkle), 1e-3);
    const Vec3 dir = (ankle - kHip) * (1.0f / distance(kHip, ankle));
    CHECK_NEAR(dir.x, 0.0, 1e-4);
    CHECK_NEAR(dir.z, 0.0, 1e-4);
    CHECK(knee.x > 0.0f);  // still forward: no backwards knee
    // The foot's rotation cancels: the foot keeps its world orientation.
    CHECK(length(r.foot) < 1e-5f);
  }
}

TEST_CASE("leg ik: the target distance is clamped") {
  const float l1 = distance(kHip, kKnee), l2 = distance(kKnee, kAnkle);
  const LegRotations shortest = solveLeg(kHip, kKnee, kAnkle, 500.0f);
  CHECK_NEAR(shortest.targetDistance, 25.0, 1e-5);  // min_dist
  const LegRotations longest = solveLeg(kHip, kKnee, kAnkle, -500.0f);
  CHECK_NEAR(longest.targetDistance, l1 + l2 - 10.0f, 1e-4);  // never straighter than max_dist_delta
  LegIkConfig cfg;
  cfg.minDist = 70.0f;
  CHECK_NEAR(solveLeg(kHip, kKnee, kAnkle, 50.0f, cfg).targetDistance, 70.0, 1e-5);
  // A straight leg has no plane: no rotation (the game would produce NaNs).
  CHECK(!solveLeg({0, 0, 0}, {0, 40, 0}, {0, 80, 0}, 5.0f).solved);
}

TEST_CASE("leg ik: zero amount is no change") {
  const LegRotations r = solveLeg(kHip, kKnee, kAnkle, 0.0f);
  REQUIRE(r.solved);
  CHECK(length(r.thigh) < 1e-5f);
  CHECK(length(r.shin) < 1e-5f);

  // A leg inside the clamps stays where it is (up to the quaternion round trip of Rotate_Base).
  TestRig rig = makeRig();
  const WorldPose plain = worldPose(rig.skeleton, rig.pose, true);
  const WorldPose world = applyLegIk(rig.skeleton, rig.bones, {}, rig.pose, 0.0f, 0.0f, true);
  for (std::size_t i = 0; i < plain.size(); ++i) {
    CHECK(maxAbsDiff(world[i].rotation, plain[i].rotation) < 1e-5f);
    CHECK(length(world[i].translation - plain[i].translation) < 1e-4f);
  }
}

TEST_CASE("leg ik: rotationBetween turns u onto v") {
  const Vec3 u{1.0f, 0.0f, 0.0f};
  for (float angle : {0.01f, 0.3f, 1.0f, 1.4f}) {
    const Vec3 v{std::cos(angle), std::sin(angle) * 0.6f, std::sin(angle) * 0.8f};
    const Vec3 r = rotationBetween(u, v);
    CHECK_NEAR(length(r), angle, 1e-4);
    const Vec3 w = spin(r) * u;
    CHECK_NEAR(w.x, v.x, 1e-5);
    CHECK_NEAR(w.y, v.y, 1e-5);
    CHECK_NEAR(w.z, v.z, 1e-5);
  }
  // Below 1e-4 the game does not turn at all.
  const Vec3 tiny = rotationBetween(u, {1.0f, 5e-5f, 0.0f});
  CHECK(tiny.x == 0.0f && tiny.y == 0.0f && tiny.z == 0.0f);
}

TEST_CASE("leg ik: applyLegIk shortens both legs, keeps bones and foot orientation") {
  TestRig rig = makeRig();
  const WorldPose pre = worldPose(rig.skeleton, rig.pose, true);
  const float amount = 6.0f;
  const WorldPose world = applyLegIk(rig.skeleton, rig.bones, {}, rig.pose, amount, amount, true);
  // The world pose returned is the local pose's.
  const WorldPose again = worldPose(rig.skeleton, rig.pose, true);
  for (std::size_t i = 0; i < world.size(); ++i) CHECK(maxAbsDiff(world[i].rotation, again[i].rotation) < 1e-6f);

  for (const LegBones& leg : {rig.bones.right, rig.bones.left}) {
    const float d0 = distance(pre[leg.hip].translation, pre[leg.ankle].translation);
    CHECK_NEAR(distance(world[leg.hip].translation, world[leg.ankle].translation), d0 - amount, 5e-3);
    CHECK_NEAR(distance(world[leg.hip].translation, world[leg.knee].translation),
               distance(pre[leg.hip].translation, pre[leg.knee].translation), 1e-3);
    CHECK_NEAR(distance(world[leg.knee].translation, world[leg.ankle].translation),
               distance(pre[leg.knee].translation, pre[leg.ankle].translation), 1e-3);
    // Symmetric legs, equal amounts: the ankle line keeps its direction, so the feet keep their
    // world orientation (and the toes, with unchanged local rotations, follow).
    CHECK(maxAbsDiff(world[leg.ankle].rotation, pre[leg.ankle].rotation) < 1e-4f);
    const std::size_t toe = leg.ankle + 1;
    CHECK(maxAbsDiff(world[toe].rotation, pre[toe].rotation) < 1e-4f);
    // The hip does not move.
    CHECK(distance(world[leg.hip].translation, pre[leg.hip].translation) < 1e-5f);
  }
}

TEST_CASE("leg ik: unequal amounts turn the feet with the ankle line") {
  TestRig rig = makeRig();
  const WorldPose pre = worldPose(rig.skeleton, rig.pose, true);
  const WorldPose world = applyLegIk(rig.skeleton, rig.bones, {}, rig.pose, 10.0f, -4.0f, true);
  const LegBones& l = rig.bones.left;
  const LegBones& r = rig.bones.right;
  auto unit = [](Vec3 v) { return v * (1.0f / length(v)); };
  const Vec3 before = unit(pre[l.ankle].translation - pre[r.ankle].translation);
  const Vec3 after = unit(world[l.ankle].translation - world[r.ankle].translation);
  // Each foot's world rotation is the pre-IK one turned by the rotation from `before` to `after`.
  const Mat3 turn = spin(rotationBetween(before, after));
  CHECK(maxAbsDiff(world[l.ankle].rotation, turn * pre[l.ankle].rotation) < 2e-4f);
  CHECK(maxAbsDiff(world[r.ankle].rotation, turn * pre[r.ankle].rotation) < 2e-4f);
  // The left leg got shorter, the right one longer.
  CHECK(distance(world[l.hip].translation, world[l.ankle].translation) <
        distance(pre[l.hip].translation, pre[l.ankle].translation));
  CHECK(distance(world[r.hip].translation, world[r.ankle].translation) >
        distance(pre[r.hip].translation, pre[r.ankle].translation));
}

TEST_CASE("leg ik: bones are found by name") {
  TestRig rig = makeRig();
  CHECK(rig.skeleton.name(rig.bones.right.hip) == "Bip01 R Thigh");
  CHECK(rig.skeleton.name(rig.bones.left.ankle) == "Bip01 L Foot");
  LegIkConfig cfg;
  cfg.leftAnkle = "Bip01 L Nope";
  CHECK(!LegIkBones::find(rig.skeleton, cfg).has_value());
}

TEST_CASE("leg ik: foot push and board edge factor") {
  CHECK(footPush(10.0f, 10.5f) == 0.0f);                  // above the snow, no contact
  CHECK_NEAR(footPush(10.25f, 10.0f), 0.25, 1e-6);        // in the snow
  CHECK_NEAR(footPush(10.25f, 10.0f, 0.4f), 0.4, 1e-6);   // contact deeper than the snow
  CHECK_NEAR(footPush(10.25f, 10.0f, 0.1f), 0.25, 1e-6);  // snow deeper than the contact
  CHECK_NEAR(footPush(9.0f, 10.0f, 0.3f), 0.3, 1e-6);     // contact only

  // A flat board (feet along z, triangle towards +x, all at the same y): factor 0.
  CHECK_NEAR(boardEdgeFactor({0, 90, 21}, {0, 90, -21}, {13, 90, 23}), 0.0, 1e-6);
  // Rolled by 30 degrees about the board's long axis: sin 30.
  const float a = kPi / 6;
  CHECK_NEAR(boardEdgeFactor({0, 90, 21}, {0, 90, -21}, {13 * std::cos(a), 90 + 13 * std::sin(a), 23}), 0.5, 1e-5);
}

TEST_CASE("leg ik: foot adapter relaxes to 0.05 when not adapting") {
  FootAdapter fa;
  FootInput in;  // adapt = false, tremor = false
  const GroundHeight ground = [](float, float) { return 0.0f; };
  FootOutput out;
  for (int i = 0; i < 20; ++i) out = fa.tick(in, ground);
  CHECK_NEAR(fa.leftTarget(), 0.05, 1e-6);
  CHECK_NEAR(fa.rightTarget(), 0.05, 1e-6);
  CHECK_NEAR(out.legLeft, 0.0, 1e-6);
  CHECK_NEAR(out.legRight, 0.0, 1e-6);
  CHECK_NEAR(out.bodyOffset, 0.05, 1e-6);  // the body rises 0.05
  // Every second tick only, by 0.035: after one tick 0.035, after two still 0.035.
  FootAdapter fb;
  fb.tick(in, ground);
  CHECK_NEAR(fb.leftTarget(), 0.035, 1e-6);
  fb.tick(in, ground);
  CHECK_NEAR(fb.leftTarget(), 0.035, 1e-6);
}

TEST_CASE("leg ik: foot adapter on soft snow, penetration and edge") {
  FootTuning tuning;
  tuning.foot_offset = 0.175f;
  FootInput in;
  in.adapt = true;
  in.rotation = Mat3{};
  in.position = {100.0f, 50.0f, 200.0f};
  in.leftFoot = {0.0f, 0.8f, 0.2f};    // left foot forward
  in.rightFoot = {0.0f, 0.8f, -0.2f};
  in.forward = {0.0f, 0.0f, 1.0f};
  in.velocity = {0.0f, 0.0f, 10.0f};  // nose first: relief 0.5 for the left foot, 0.25 for the right
  in.softness = 0.6f;
  in.edgeFactor = 0.5f;
  in.boardWidth = 0.3f;  // edge lift 0.075
  // Ground 51.0 under the left foot (its test point is at 50.975: above), 50.9 under the right (in by 0.075).
  const GroundHeight ground = [](float, float z) { return z > 200.0f ? 51.0f : 50.9f; };

  FootAdapter fa(tuning);
  for (int i = 0; i < 200; ++i) fa.tick(in, ground);
  const float expectLeft = 0.075f + 0.0f + (0.5f - 1.0f) * 0.6f;   // -0.225
  const float expectRight = 0.075f + 0.075f + (0.25f - 1.0f) * 0.6f;  // -0.3
  CHECK_NEAR(fa.leftTarget(), expectLeft, 1e-5);
  CHECK_NEAR(fa.rightTarget(), expectRight, 1e-5);
  const FootOutput out = fa.tick(in, ground);
  // The average is below -0.1: the body drops by 0.1 only, the legs keep the rest.
  CHECK_NEAR(out.bodyOffset, -0.1, 1e-6);
  CHECK_NEAR(out.legLeft, expectLeft + 0.1f, 1e-5);
  CHECK_NEAR(out.legRight, expectRight + 0.1f, 1e-5);

  // Switch stance swaps which foot leads.
  in.switchStance = true;
  FootAdapter fs(tuning);
  for (int i = 0; i < 200; ++i) fs.tick(in, ground);
  CHECK_NEAR(fs.leftTarget(), 0.075f + (0.25f - 1.0f) * 0.6f, 1e-5);
  CHECK_NEAR(fs.rightTarget(), 0.075f + 0.075f + (0.5f - 1.0f) * 0.6f, 1e-5);
}

TEST_CASE("leg ik: tremor stays within its amplitude and fades in with speed") {
  FootTuning tuning;  // defaults: amplitude 0.015 .. 0.032, speed 6 .. 28, acceleration 10 .. 20
  tuning.tremor_relative_freq = 0.001f;  // fine phase steps, so the wave reaches its peaks
  FootAdapter fa(tuning);
  FootInput in;
  in.tremor = true;
  in.speed = 30.0f;         // past tremor_damp_end_speed: full
  in.acceleration = 20.0f;  // tremor_damp_end_acc: full
  const GroundHeight ground = [](float, float) { return 0.0f; };
  float lo = 0.0f, hi = 0.0f;
  for (int i = 0; i < 3000; ++i) {
    const FootOutput out = fa.tick(in, ground);
    const float bump = out.legLeft - (fa.leftTarget() - out.bodyOffset);
    CHECK_NEAR(out.legLeft - out.legRight, 0.0, 1e-6);  // both legs alike
    lo = std::fmin(lo, bump);
    hi = std::fmax(hi, bump);
    CHECK(fa.tremorAmplitude() <= tuning.tremor_max_amplitude + 1e-6f);
  }
  CHECK(hi > tuning.tremor_min_amplitude * 0.9f);
  CHECK(lo < -tuning.tremor_min_amplitude * 0.9f);
  CHECK(hi <= tuning.tremor_max_amplitude + 1e-6f);
  CHECK(lo >= -tuning.tremor_max_amplitude - 1e-6f);
  // Below tremor_damp_start_speed there is none.
  FootAdapter slow(tuning);
  in.speed = 5.0f;
  for (int i = 0; i < 500; ++i) {
    const FootOutput out = slow.tick(in, ground);
    CHECK_NEAR(out.legLeft, slow.leftTarget() - out.bodyOffset, 1e-7);
  }
}

TEST_CASE("leg ik: material sample at a world point") {
  level::MaterialMap map;
  map.patchesX = map.patchesZ = 1;
  map.width = map.height = 16;
  map.w0.assign(256, 255);
  map.m0.assign(256, 0);
  map.m1.assign(256, 0);
  const std::size_t i = map.index(4, 8);
  map.w0[i] = 51;
  map.m0[i] = 3;
  map.m1[i] = 7;
  // World 160 x 160: texel = round(p / 10).
  level::MaterialSample s = level::sampleMaterial(map, 160.0f, 160.0f, 41.0f, 79.0f);
  CHECK(s.m0 == 3);
  CHECK(s.m1 == 7);
  CHECK_NEAR(s.w0, 0.2, 1e-6);
  CHECK_NEAR(s.w1, 0.8, 1e-6);
  s = level::sampleMaterial(map, 160.0f, 160.0f, 45.0f, 80.0f);  // 4.5 rounds to even: 4
  CHECK(s.m0 == 3);
  s = level::sampleMaterial(map, 160.0f, 160.0f, -50.0f, 1000.0f);  // clamped
  CHECK(s.m0 == 0);
  CHECK_NEAR(s.w0, 1.0, 1e-6);
}
