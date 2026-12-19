// Unit tests for the rider animation module (no game data needed).
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numbers>
#include <string>
#include <vector>

#include "anim/math.hpp"
#include "anim/morph.hpp"
#include "anim/pose.hpp"
#include "anim/rider.hpp"
#include "anim/skeleton.hpp"
#include "core/bytes.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::anim;

namespace {

constexpr float kPi = std::numbers::pi_v<float>;

// Builds a .skl file in memory.
struct SklKey {
  float t, rx, ry, rz, tx, ty, tz;
};
struct SklBone {
  std::string name, parent;
  std::vector<SklKey> keys;
};

void putString(std::vector<std::uint8_t>& out, const std::string& s) {
  out.insert(out.end(), s.begin(), s.end());
  out.push_back(0);
}
template <typename T>
void putValue(std::vector<std::uint8_t>& out, T v) {
  std::uint8_t b[sizeof(T)];
  std::memcpy(b, &v, sizeof(T));
  out.insert(out.end(), b, b + sizeof(T));
}

std::vector<std::uint8_t> makeSkl(float length, const std::vector<SklBone>& bones) {
  std::vector<std::uint8_t> out;
  putString(out, "BONE");
  putValue<std::uint32_t>(out, static_cast<std::uint32_t>(bones.size()));
  putValue<float>(out, length);
  putString(out, "SIGN");
  bool first = true;
  for (const SklBone& b : bones) {
    putString(out, b.name);
    putString(out, b.parent);
    putValue<std::uint32_t>(out, static_cast<std::uint32_t>(b.keys.size()));
    putValue<std::uint32_t>(out, first ? 1u : 0u);
    first = false;
    for (const SklKey& k : b.keys)
      for (float v : {k.t, k.rx, k.ry, k.rz, k.tx, k.ty, k.tz}) putValue<float>(out, v);
    putString(out, "SIGN");
  }
  putString(out, "SIGN");
  return out;
}

Mat3 rotX(float a) { return {{1, 0, 0, 0, std::cos(a), -std::sin(a), 0, std::sin(a), std::cos(a)}}; }
Mat3 rotY(float a) { return {{std::cos(a), 0, std::sin(a), 0, 1, 0, -std::sin(a), 0, std::cos(a)}}; }
Mat3 rotZ(float a) { return {{std::cos(a), -std::sin(a), 0, std::sin(a), std::cos(a), 0, 0, 0, 1}}; }

float maxDiff(const Mat3& a, const Mat3& b) {
  float d = 0.0f;
  for (int i = 0; i < 9; ++i) d = std::fmax(d, std::fabs(a.m[i] - b.m[i]));
  return d;
}

float angleZ(const Quat& q) { return 2.0f * std::atan2(q.z, q.w); }

// A 3-bone chain listed child-first, to exercise the parent-before-child ordering.
std::vector<SklBone> chainBones() {
  return {
      {"Tip", "Mid", {{0, 0, 0, 0, 5, 0, 0}, {0.04f, 0, 0, 0, 5, 0, 0}}},
      {"Root", "Scene Root", {{0, 0, 0, kPi / 2, 1, 2, 3}, {0.04f, 0, 0, kPi / 2, 1, 2, 3}}},
      {"Mid", "Root", {{0, 0, 0, 0, 10, 0, 0}, {0.04f, 0, 0, 0, 10, 0, 0}}},
  };
}

}  // namespace

TEST_CASE("anim: Euler keys are R = Rz * Ry * Rx (3ds Max XYZ)") {
  const float rx = 0.3f, ry = -0.5f, rz = 1.1f;
  const Mat3 expected = rotZ(rz) * rotY(ry) * rotX(rx);
  CHECK(maxDiff(rotZYX(rz, ry, rx), expected) < 1e-6f);

  // Through the .skl reader: the stored quaternion must give back the same matrix...
  const auto bytes = makeSkl(0.04f, {{"Bip01", "Scene Root", {{0, rx, ry, rz, 0, 0, 0}, {0.04f, rx, ry, rz, 0, 0, 0}}}});
  const Sequence seq = Sequence::parse(bytes);
  REQUIRE(seq.bones.size() == 1);
  const Mat3 got = matrixFromQuat(seq.bones[0].keys[0].rotation);
  CHECK(maxDiff(got, expected) < 1e-5f);
  // ...and differ clearly from the other orders.
  CHECK(maxDiff(got, rotX(rx) * rotY(ry) * rotZ(rz)) > 0.1f);
  CHECK(maxDiff(got, rotZ(rx) * rotY(ry) * rotX(rz)) > 0.1f);
  // A unit vector along x ends up at column 0 of Rz*Ry: (cz*cy, sz*cy, -sy).
  const Vec3 v = got * Vec3{1, 0, 0};
  CHECK_NEAR(v.x, std::cos(rz) * std::cos(ry), 1e-5);
  CHECK_NEAR(v.y, std::sin(rz) * std::cos(ry), 1e-5);
  CHECK_NEAR(v.z, -std::sin(ry), 1e-5);
}

TEST_CASE("anim: matrix/quaternion round trip covers every branch") {
  const Mat3 cases[] = {rotZYX(0.2f, 0.1f, -0.3f), rotX(3.0f), rotY(3.0f), rotZ(3.0f), rotZYX(2.5f, -0.4f, 2.9f),
                        rotZY(kPi / 2, -kPi / 2)};
  for (const Mat3& m : cases) {
    const Quat q = quatFromMatrix(m);
    CHECK_NEAR(dot(q, q), 1.0, 1e-5);
    CHECK(maxDiff(matrixFromQuat(q), m) < 1e-5f);
  }
}

TEST_CASE("anim: .skl parsing and malformed files") {
  const auto good = makeSkl(0.08f, chainBones());
  std::size_t used = 0;
  const Sequence seq = Sequence::parse(good, &used);
  CHECK(used == good.size());
  CHECK_NEAR(seq.length, 0.08, 1e-7);
  REQUIRE(seq.bones.size() == 3);
  CHECK(seq.bones[1].name == "Root");
  CHECK(seq.bones[1].parent == "Scene Root");
  CHECK(seq.bones[1].flag == 0u);
  CHECK(seq.bones[0].flag == 1u);
  CHECK(seq.find("Mid") == 2);
  CHECK(seq.find("mid") == -1);

  std::vector<std::uint8_t> bad = good;
  bad[0] = 'X';
  CHECK_THROWS(Sequence::parse(bad));
  bad = good;
  bad.resize(bad.size() - 3);
  CHECK_THROWS(Sequence::parse(bad));
  // A bone with a single key is rejected, like the game's loader does.
  CHECK_THROWS(Sequence::parse(makeSkl(0.0f, {{"A", "B", {{0, 0, 0, 0, 0, 0, 0}}}})));
}

TEST_CASE("anim: sampling uses nlerp between keys and lerp for offsets") {
  // Root rotates 0 -> 90 deg about z over the first interval, then 90 -> 180 deg.
  const auto bytes = makeSkl(0.08f, {{"Bip01", "Scene Root",
                                      {{0.0f, 0, 0, 0, 0, 0, 0},
                                       {0.04f, 0, 0, kPi / 2, 4, 0, 0},
                                       {0.08f, 0, 0, kPi, 4, 8, 0}}}});
  const Sequence seq = Sequence::parse(bytes);
  LocalPose pose;

  sampleTime(seq, 0.02f, pose);  // f = 0.5: nlerp is exact at the midpoint
  CHECK_NEAR(angleZ(pose[0].rotation), kPi / 4, 1e-5);
  CHECK_NEAR(pose[0].offset.x, 2.0, 1e-5);

  sampleTime(seq, 0.03f, pose);  // f = 0.75: normalised linear blend, not slerp
  {
    const Quat q0 = seq.bones[0].keys[0].rotation, q1 = seq.bones[0].keys[1].rotation;
    Quat e{0.25f * q0.w + 0.75f * q1.w, 0.25f * q0.x + 0.75f * q1.x, 0.25f * q0.y + 0.75f * q1.y,
           0.25f * q0.z + 0.75f * q1.z};
    const float n = std::sqrt(dot(e, e));
    CHECK_NEAR(pose[0].rotation.w, e.w / n, 1e-6);
    CHECK_NEAR(pose[0].rotation.z, e.z / n, 1e-6);
    CHECK(std::fabs(angleZ(pose[0].rotation) - 0.75f * kPi / 2) > 1e-3f);  // differs from slerp
    CHECK_NEAR(pose[0].offset.x, 3.0, 1e-5);
  }

  sampleTime(seq, 0.06f, pose);  // second interval
  CHECK_NEAR(std::fabs(angleZ(pose[0].rotation)), 3 * kPi / 4, 1e-5);
  CHECK_NEAR(pose[0].offset.y, 4.0, 1e-5);

  sample(seq, 0.25f, pose);  // normalised time: 0.25 * 0.08 s = 0.02 s
  CHECK_NEAR(angleZ(pose[0].rotation), kPi / 4, 1e-5);

  sampleTime(seq, 1.0f, pose);  // clamped to the length
  CHECK_NEAR(pose[0].offset.y, 8.0, 1e-5);
  sampleTime(seq, -1.0f, pose);
  CHECK_NEAR(pose[0].offset.x, 0.0, 1e-6);
  CHECK_NEAR(pose[0].rotation.w, 1.0, 1e-6);
}

TEST_CASE("anim: nlerp takes the short way when quaternion signs differ") {
  const Quat a = quatFromMatrix(rotZ(0.2f));
  Quat b = quatFromMatrix(rotZ(0.6f));
  b = {-b.w, -b.x, -b.y, -b.z};  // same rotation, other hemisphere
  const Quat m = nlerp(a, b, 0.5f);
  CHECK(maxDiff(matrixFromQuat(m), rotZ(0.4f)) < 1e-5f);
}

TEST_CASE("anim: hierarchy composition and binding by name") {
  const Sequence raw = Sequence::parse(makeSkl(0.04f, chainBones()));
  const Skeleton skel = Skeleton::fromSequence(raw);
  REQUIRE(skel.size() == 3);
  CHECK(skel.root() == 1);
  CHECK(skel.parent(1) == -1);
  CHECK(skel.parent(2) == 1);
  CHECK(skel.parent(0) == 2);
  CHECK(skel.isLeaf(0));
  CHECK(!skel.isLeaf(1));
  CHECK(!skel.isLeaf(2));
  REQUIRE(skel.order().size() == 3);
  CHECK(skel.order()[0] == 1);
  CHECK(skel.order()[1] == 2);
  CHECK(skel.order()[2] == 0);

  // A sequence listing the bones in another order binds by name.
  const auto other = makeSkl(0.04f, {chainBones()[2], chainBones()[0], chainBones()[1]});
  const Sequence bound = Sequence::parse(other).bind(skel);
  CHECK(bound.bones[0].name == "Tip");
  CHECK(bound.bones[1].name == "Root");
  CHECK(bound.bones[2].name == "Mid");

  const WorldPose w = worldPose(skel, sample(bound, 0.0f));
  // Root: Rz(90) at (1, 2, 3). Mid: (1, 2, 3) + Rz(90) * (10, 0, 0) = (1, 12, 3). Tip: (1, 17, 3).
  CHECK_NEAR(w[1].translation.x, 1.0, 1e-5);
  CHECK_NEAR(w[2].translation.x, 1.0, 1e-5);
  CHECK_NEAR(w[2].translation.y, 12.0, 1e-5);
  CHECK_NEAR(w[2].translation.z, 3.0, 1e-5);
  CHECK_NEAR(w[0].translation.y, 17.0, 1e-5);
  CHECK(maxDiff(w[0].rotation, rotZ(kPi / 2)) < 1e-6f);
  // Skinning a point in the tip's frame: (1, 0, 0) -> (1, 17, 3) + Rz(90) (1, 0, 0) = (1, 18, 3).
  const Vec3 p = w[0].apply({1, 0, 0});
  CHECK_NEAR(p.y, 18.0, 1e-5);

  const WorldPose dropped = worldPose(skel, sample(bound, 0.0f), true);
  CHECK_NEAR(dropped[1].translation.z, 0.0, 1e-7);
  CHECK_NEAR(dropped[0].translation.y, 15.0, 1e-5);

  // Wrong bone count or a missing name fails to bind.
  CHECK_THROWS(Sequence::parse(makeSkl(0.04f, {chainBones()[0], chainBones()[1]})).bind(skel));
  std::vector<SklBone> renamed = chainBones();
  renamed[0].name = "Other";
  CHECK_THROWS(Sequence::parse(makeSkl(0.04f, renamed)).bind(skel));
  // No root, or a cycle, is not a valid hierarchy.
  std::vector<SklBone> cyclic = chainBones();
  cyclic[1].parent = "Tip";
  CHECK_THROWS(Skeleton::fromSequence(Sequence::parse(makeSkl(0.04f, cyclic))));
}

TEST_CASE("anim: the root Rotate matrix is Rz(90) * Ry(-90) and touches only root rotations") {
  const Mat3 m = gameRootRotation();
  const Mat3 expected{{0, -1, 0, 0, 0, -1, 1, 0, 0}};
  CHECK(maxDiff(m, expected) < 1e-6f);
  const Vec3 v = m * Vec3{1, 2, 3};  // Max (x, y, z) -> (-y, -z, x)
  CHECK_NEAR(v.x, -2.0, 1e-5);
  CHECK_NEAR(v.y, -3.0, 1e-5);
  CHECK_NEAR(v.z, 1.0, 1e-5);

  const Sequence raw = Sequence::parse(makeSkl(0.04f, chainBones()));
  const Skeleton skel = Skeleton::fromSequence(raw);
  Sequence rotated = raw.bind(skel);
  const Sequence plain = rotated;
  rotated.rotateBone(static_cast<std::size_t>(skel.root()), m);
  const WorldPose a = worldPose(skel, sample(plain, 0.5f));
  const WorldPose b = worldPose(skel, sample(rotated, 0.5f));
  const Vec3 rootT = a[1].translation;
  CHECK_NEAR(b[1].translation.x, rootT.x, 1e-6);  // root translation untouched
  for (std::size_t i = 0; i < 3; ++i) {
    CHECK(maxDiff(b[i].rotation, m * a[i].rotation) < 1e-5f);
    const Vec3 e = m * (a[i].translation - rootT) + rootT;
    CHECK_NEAR(b[i].translation.x, e.x, 1e-4);
    CHECK_NEAR(b[i].translation.y, e.y, 1e-4);
    CHECK_NEAR(b[i].translation.z, e.z, 1e-4);
  }
  // Offsets of the keys are unchanged.
  CHECK_NEAR(rotated.bones[2].keys[0].offset.x, 10.0, 1e-7);
}

TEST_CASE("anim: Optimize drops keys that interpolation reproduces") {
  // Linear offset motion and constant rotation over 5 keys, plus a bump on a second bone.
  std::vector<SklKey> linear, bump;
  for (int i = 0; i < 5; ++i) {
    const float t = 0.04f * static_cast<float>(i);
    linear.push_back({t, 0, 0, 0.1f, static_cast<float>(i), 0, 0});
    bump.push_back({t, 0, 0, 0, 0, i == 2 ? 1.0f : 0.0f, 0});
  }
  Sequence seq = Sequence::parse(makeSkl(0.16f, {{"Bip01", "Scene Root", linear}, {"B", "Bip01", bump}}));
  const std::size_t removed = seq.optimize();
  CHECK(removed == 3);
  REQUIRE(seq.bones[0].keys.size() == 2);
  CHECK_NEAR(seq.bones[0].keys[1].time, 0.16, 1e-6);
  // Around the bump no key lies on the line between its neighbours, so all stay.
  CHECK(seq.bones[1].keys.size() == 5);
  LocalPose pose;
  sampleTime(seq, 0.1f, pose);
  CHECK_NEAR(pose[0].offset.x, 2.5, 1e-5);
}

TEST_CASE("anim: blending, interpolation and the output mirror") {
  LocalPose a(1), b(1);
  a[0] = {quatFromMatrix(rotZ(0.0f)), {0, 0, 0}};
  b[0] = {quatFromMatrix(rotZ(1.0f)), {2, 4, 6}};
  LocalPose mid;
  interpolate(a, b, 0.5f, mid);
  CHECK_NEAR(angleZ(mid[0].rotation), 0.5, 1e-5);
  CHECK_NEAR(mid[0].offset.y, 2.0, 1e-6);

  const LocalPose* poses[] = {&a, &b};
  const float w[] = {0.25f, 0.75f};
  const LocalPose blended = blend(poses, w);
  LocalPose direct;
  interpolate(a, b, 0.75f, direct);
  CHECK_NEAR(blended[0].offset.z, direct[0].offset.z, 1e-6);
  CHECK_NEAR(blended[0].rotation.z, direct[0].rotation.z, 1e-6);
  const float none[] = {0.0f, 0.0f};
  CHECK_THROWS(blend(poses, none));

  WorldPose world(1);
  world[0].rotation = rotZ(0.3f);
  world[0].translation = {1, 2, 3};
  flipOutput(world, 2);
  CHECK_NEAR(world[0].translation.z, -3.0, 1e-7);
  CHECK_NEAR(world[0].rotation(2, 2), -1.0, 1e-6);
  CHECK_NEAR(world[0].rotation(0, 0), std::cos(0.3f), 1e-6);
}

TEST_CASE("anim: approach and the slot / trick tables") {
  float x = 0.0f;
  approach(x, 1.0f, 0.3f);
  CHECK_NEAR(x, 0.3, 1e-7);
  approach(x, -1.0f, 0.5f);
  CHECK_NEAR(x, -0.2, 1e-6);
  approach(x, -0.1f, 0.5f);
  CHECK_NEAR(x, -0.1, 1e-7);

  CHECK(slotHandle(0) == "canting_down0");
  CHECK(slotHandle(27) == "null_trick");
  CHECK(slotHandle(43) == "trick15");
  CHECK(slotOfHandle("TRICK7") == 35);
  CHECK(slotOfHandle("nope") == -1);
  CHECK(trickName(8) == "Indy");
  CHECK(trickName(16) == "Candle");
  CHECK(trickName(0).empty());
  CHECK(trickSlot(1) == 28);
}

TEST_CASE("anim: morph_cnf and the bone config parse") {
  const auto morph = config::parse("trick_morphing_speed = 0.015;\nollie_trans_speed = 0.45;\n");
  const MorphConfig c = MorphConfig::parse(morph);
  CHECK_NEAR(c.trick_morphing_speed, 0.015, 1e-7);
  CHECK_NEAR(c.ollie_trans_speed, 0.45, 1e-7);
  CHECK_NEAR(c.on_air_morphing_speed, 0.06, 1e-7);  // game default
  CHECK(MorphConfig::fields().size() == 32);

  const auto bone = config::parse(
      "bone_config { config_name = \"v\"; def_skl = \"a.skl\"; info_skin = \"h.skn\"; };\n"
      "info_skin { skin_point { handle = \"point_head\"; }; };\n"
      "sequence_data { seq { handle = \"trick7\"; filename = \"indy.skl\"; break_point = 0.56 ;};\n"
      "                seq { handle = \"null_trick\"; filename = \"d.skl\"; }; };\n");
  const BoneConfig bc = BoneConfig::parse(bone);
  CHECK(bc.defSkl == "a.skl");
  CHECK(bc.skinPoints.size() == 1);
  REQUIRE(bc.sequences.size() == 2);
  REQUIRE(bc.find("Trick7"));
  CHECK_NEAR(bc.find("trick7")->breakPoint, 0.56, 1e-6);
  CHECK_NEAR(bc.find("null_trick")->breakPoint, 0.0, 1e-9);
}

TEST_CASE("anim: the Trick state holds at the break point, releases and chains") {
  MorphConfig config;  // game defaults: trick_morphing 0.03, trick_trans 0.0625
  GenericTuning tuning;
  std::array<float, kSlotCount> breaks{};
  breaks[static_cast<std::size_t>(trickSlot(8))] = 0.56f;
  breaks[static_cast<std::size_t>(trickSlot(3))] = 0.73f;
  MorphMachine m(config, tuning, breaks);
  m.reset(kTrick);
  MorphInput in;
  in.state = kTrick;
  in.trick = 8;
  m.state(kTrick).enter(MorphContext{config, tuning, breaks, in, false, 0});

  for (int i = 0; i < 40; ++i) m.tick(in);  // 40 * 0.03 > 0.56: held at the break point
  CHECK(m.pose().p0.seqA == trickSlot(8));
  CHECK_NEAR(m.pose().p0.uA, 0.56, 1e-6);
  CHECK(m.pose().w == 0.0f);

  in.trick = 3;  // another grab: phase 1 plays Indy on to the end, then cross-fades to Nosegrab
  int ticks = 0;
  while (m.pose().p0.seqB != trickSlot(3) && ticks < 100) {
    m.tick(in);
    ++ticks;
  }
  // 1 tick notices the change, 15 play from 0.56 to 1.0 in steps of 0.03, 1 is the first chain tick.
  CHECK(ticks == 17);
  CHECK(m.pose().p0.seqA == trickSlot(8));
  CHECK_NEAR(m.pose().p0.uA, 1.0, 1e-7);
  CHECK_NEAR(m.pose().p0.uB, 0.0, 1e-7);
  CHECK_NEAR(m.pose().p0.w, 0.125, 1e-6);  // phase 2 steps by 2 * trick_trans_speed
  m.tick(in);
  CHECK_NEAR(m.pose().p0.w, 0.25, 1e-6);
  for (int i = 0; i < 10; ++i) m.tick(in);
  CHECK(m.pose().p0.seqA == trickSlot(3));
  CHECK(m.pose().p0.seqB == trickSlot(3));

  // Released before reaching the hold: rewinds to the start, then chains to the null trick.
  in.trick = 0;
  int guard = 0;
  while (m.pose().p0.seqB != trickSlot(0) && guard++ < 100) m.tick(in);
  CHECK(guard < 100);
  CHECK(m.currentState() == kTrick);
}

TEST_CASE("anim: the machine cross-fades states and cuts out of a stance change") {
  MorphConfig config;
  config.on_air_trans_speed = 0.25f;
  config.landing_trans_speed = 0.5f;
  GenericTuning tuning;
  tuning.stance_simple_ms = 0.5f;
  std::array<float, kSlotCount> breaks{};
  MorphMachine m(config, tuning, breaks);
  m.reset(kOnAir);
  MorphInput in;
  in.state = kOnAir;
  m.tick(in);
  CHECK(m.pose().p0.seqA == slot::kOnAir);
  CHECK_NEAR(m.pose().p0.uA, 0.06, 1e-6);

  in.state = kLanding;  // On_Air may switch as soon as a change is requested
  in.airborne = false;
  m.tick(in);
  CHECK(m.inTransition());
  CHECK(m.transitionTo() == kLanding);
  m.tick(in);  // first transition tick: weight 0, from On_Air's exit to Landing's entry
  CHECK(m.pose().p0.seqA == slot::kOnAir);
  CHECK(m.pose().p1.seqA == slot::kLanding);
  CHECK_NEAR(m.pose().w, 0.0, 1e-7);
  m.tick(in);
  CHECK_NEAR(m.pose().w, 0.5, 1e-7);
  CHECK(m.inTransition());  // t = 1.0: not yet > 1
  m.tick(in);
  CHECK_NEAR(m.pose().w, 1.0, 1e-7);
  CHECK(!m.inTransition());
  CHECK(m.currentState() == kLanding);

  // Stance change: plays, and when it hands over, the mirror flag flips without a cross-fade.
  m.reset(kStanceSimple);
  in = MorphInput{};
  in.state = kStanceSimple;
  in.switchStance = true;
  m.tick(in);
  m.tick(in);  // u = 1.0
  CHECK(!m.flipped());
  in.state = kNorm;
  m.tick(in);  // change requested, can switch: transition starts
  CHECK(m.inTransition());
  m.tick(in);  // leaving Stance_Simple cuts the transition and latches the stance
  CHECK(!m.inTransition());
  CHECK(m.flipped());
  CHECK(m.pose().flipped);
  CHECK(m.currentState() == kNorm);
}

TEST_CASE("anim: Norm, Push and Fall pick their sequences") {
  MorphConfig config;
  GenericTuning tuning;
  tuning.canting_damp_off_speed = 10.0f;
  std::array<float, kSlotCount> breaks{};
  MorphMachine m(config, tuning, breaks);

  MorphInput in;
  in.state = kNorm;
  in.speed = 20.0f;
  in.steer = 1.0f;
  for (int i = 0; i < 200; ++i) m.tick(in);
  // Full steer: turn -> 1, time 0.5 - 0.5 * turn = 0. At speed 20 the tilt ramp gives exactly 1,
  // which the game files under "tilt >= 1": the _tilt pair blended with the squat by tilt - 1 = 0.
  CHECK(m.pose().p0.seqA == slot::kCantingDown0Tilt);
  CHECK(m.pose().p0.seqB == slot::kCantingDown1Tilt);
  CHECK_NEAR(m.pose().p0.uA, 0.0, 1e-5);
  CHECK(m.pose().w == 0.0f);
  in.speed = 13.0f;  // tilt ramp (10, 0) -> (16, 1): 0.5
  for (int i = 0; i < 200; ++i) m.tick(in);
  CHECK(m.pose().p0.seqA == slot::kCantingDown0);
  CHECK(m.pose().p1.seqA == slot::kCantingDown0Tilt);
  CHECK_NEAR(m.pose().w, 0.5, 1e-5);
  in.speed = 20.0f;
  in.crouch = true;  // squat
  for (int i = 0; i < 200; ++i) m.tick(in);
  CHECK(m.pose().p1.seqA == slot::kCantingSquat);
  CHECK(m.pose().w == 1.0f);

  const MorphContext ctx{config, tuning, breaks, in, false, 0};
  auto push = makeState(kPush, config);
  in.flip = 0.5f;
  in.spin = 0.2f;
  push->enter(ctx);
  CHECK(push->entryPose().seqA == slot::kBackFlipPush);
  in.flip = 0.0f;
  in.spin = -0.3f;
  push->enter(ctx);
  CHECK(push->entryPose().seqA == slot::kFrontsideSpinPush);
  in.switchStance = true;
  push->enter(ctx);
  CHECK(push->entryPose().seqA == slot::kBacksideSpinPush);
  in.spin = 0.01f;
  push->enter(ctx);
  CHECK(push->entryPose().seqA == slot::kPush);

  auto fall = makeState(kFall, config);
  in = MorphInput{};
  in.height = 2.0f;  // halfway between fall_air_blend_start_height 1 and end 3
  in.fallRate = 1.0f;
  fall->enter(ctx);
  CHECK(fall->entryPose().seqA == slot::kFallFallingFace);
  CHECK_NEAR(fall->entryPose().w, 0.0, 1e-7);  // rate > 0: face
  BlendPose out;
  fall->update(ctx, false, out);  // height > 1: sub-transition to the roll
  CHECK(out.p1.seqA == slot::kFallRoll);
  CHECK_NEAR(out.p1.w, 0.5, 1e-6);  // air blend from the height ramp
}
