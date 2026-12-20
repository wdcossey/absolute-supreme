// Unit tests for the replay module (no game data needed).
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "anim/math.hpp"
#include "anim/pose.hpp"
#include "anim/rider.hpp"
#include "core/bytes.hpp"
#include "replay/replay.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::replay;

namespace {

void putI32(std::vector<std::uint8_t>& out, std::int32_t v) {
  std::uint8_t b[4];
  std::memcpy(b, &v, 4);
  out.insert(out.end(), b, b + 4);
}
void putF32(std::vector<std::uint8_t>& out, float v) {
  std::uint8_t b[4];
  std::memcpy(b, &v, 4);
  out.insert(out.end(), b, b + 4);
}

// One record written field by field at the offsets the game uses (independent of encodeFrame).
std::vector<std::uint8_t> rawFrame(float x, float y, float z, std::uint8_t flipped, std::uint8_t airborne) {
  std::vector<std::uint8_t> out;
  for (std::int32_t pair = 0; pair < 2; ++pair) {  // +0x00, +0x14
    putI32(out, 1 + 2 * pair);
    putI32(out, 2 + 2 * pair);
    putF32(out, 0.25f);
    putF32(out, 0.5f);
    putF32(out, 0.75f);
  }
  putF32(out, 0.125f);              // +0x28
  putF32(out, x);                   // +0x2c
  putF32(out, y);
  putF32(out, z);
  for (int i = 0; i < 9; ++i) putF32(out, i % 4 == 0 ? 1.0f : 0.0f);  // +0x38 identity
  putF32(out, 0.03f);               // +0x5c
  putF32(out, -0.02f);              // +0x60
  out.push_back(flipped);           // +0x64
  out.insert(out.end(), {0xAA, 0xBB, 0xCC});  // padding (the game writes whatever is there)
  putF32(out, -0.25f);              // +0x68
  out.push_back(airborne);          // +0x6c
  return out;
}

std::vector<std::uint8_t> rawFile(std::int32_t version, std::int32_t count, const char* name,
                                  const std::vector<std::int32_t>& checkpoints, int records) {
  std::vector<std::uint8_t> out;
  const auto nameLength = static_cast<std::int32_t>(std::strlen(name) + 1);
  for (std::int32_t v : {version, count, nameLength, 1, static_cast<std::int32_t>(checkpoints.size()), 4}) putI32(out, v);
  out.insert(out.end(), name, name + nameLength);
  for (std::int32_t c : checkpoints) putI32(out, c);
  for (int i = 0; i < records; ++i) {
    const auto f = rawFrame(10.0f + static_cast<float>(i), -5.0f, 100.0f + 2.0f * static_cast<float>(i), 0, i % 2 ? 1 : 0);
    out.insert(out.end(), f.begin(), f.end());
  }
  return out;
}

Frame frameAt(float x, float y, float z) {
  Frame f;
  f.position = {x, y, z};
  return f;
}

// A slot table whose sequence k moves one bone's origin from (0, 0, 0) to (k, 0, 0) over one second,
// so a sampled offset tells which sequence and time were used.
std::array<anim::Sequence, anim::kSlotCount> rampSlots() {
  std::array<anim::Sequence, anim::kSlotCount> slots;
  for (int k = 0; k < anim::kSlotCount; ++k) {
    anim::Sequence& s = slots[static_cast<std::size_t>(k)];
    s.length = 1.0f;
    anim::BoneTrack bone;
    bone.name = "root";
    bone.keys.push_back({0.0f, {}, {0.0f, 0.0f, 0.0f}});
    bone.keys.push_back({1.0f, {}, {static_cast<float>(k), 0.0f, 0.0f}});
    s.bones.push_back(bone);
  }
  return slots;
}

anim::BlendPose single(int seq, float u) {
  anim::BlendPose p;
  p.p0 = p.p1 = {seq, seq, u, u, 0.0f};
  return p;
}

}  // namespace

TEST_CASE("replay: header, name, checkpoints and frame fields at their offsets") {
  const auto bytes = rawFile(5, 3, "psycho sam", {450, 2958, 11252}, 4);
  CHECK(bytes.size() == kHeaderSize + 11 + 12 + 4 * kFrameSize);
  const Replay r = parse(bytes);
  CHECK(r.name == "psycho sam");
  REQUIRE(r.checkpoints.size() == 3);
  CHECK(r.checkpoints[0] == 450);
  CHECK(r.checkpoints[2] == 11252);
  REQUIRE(r.frames.size() == 3);
  CHECK(r.extraFrames == 1);
  CHECK(r.trailingBytes == 0);
  const Frame& f = r.frames[1];
  CHECK(f.pose.p0.seqA == 1);
  CHECK(f.pose.p0.seqB == 2);
  CHECK(f.pose.p1.seqA == 3);
  CHECK(f.pose.p1.seqB == 4);
  CHECK_NEAR(f.pose.p0.uA, 0.25, 0);
  CHECK_NEAR(f.pose.p0.uB, 0.5, 0);
  CHECK_NEAR(f.pose.p1.w, 0.75, 0);
  CHECK_NEAR(f.pose.w, 0.125, 0);
  CHECK_NEAR(f.position.x, 11.0, 0);
  CHECK_NEAR(f.position.y, -5.0, 0);
  CHECK_NEAR(f.position.z, 102.0, 0);
  CHECK_NEAR(f.rotation(0, 0), 1.0, 0);
  CHECK_NEAR(f.rotation(1, 1), 1.0, 0);
  CHECK_NEAR(f.rotation(0, 1), 0.0, 0);
  CHECK_NEAR(f.legLeft, 0.03, 1e-7);
  CHECK_NEAR(f.legRight, -0.02, 1e-7);
  CHECK(!f.pose.flipped);
  CHECK_NEAR(f.control, -0.25, 0);
  CHECK(f.airborne);
  CHECK(!r.frames[0].airborne);
}

TEST_CASE("replay: serialize is the inverse of parse") {
  const auto bytes = rawFile(5, 3, "Guide", {12, 34}, 4);
  Replay r = parse(bytes);
  // The padding bytes after +0x64 are not kept; everything else round-trips.
  std::vector<std::uint8_t> again = serialize(r);
  REQUIRE(again.size() == bytes.size());
  const Replay r2 = parse(again);
  CHECK(r2.name == r.name);
  CHECK(r2.checkpoints == r.checkpoints);
  REQUIRE(r2.frames.size() == r.frames.size());
  for (std::size_t i = 0; i < r.frames.size(); ++i) {
    std::array<std::uint8_t, kFrameSize> a{}, b{};
    encodeFrame(r.frames[i], a);
    encodeFrame(r2.frames[i], b);
    CHECK(a == b);
  }
  CHECK(r2.extraFrames == 1);
}

TEST_CASE("replay: malformed files throw") {
  CHECK_THROWS(parse(rawFile(4, 3, "x", {}, 4)));      // old versions are refused, as by the game
  CHECK_THROWS(parse(rawFile(5, 5, "x", {}, 4)));      // more frames than the file holds
  CHECK_THROWS(parse(rawFile(5, -1, "x", {}, 4)));
  auto bytes = rawFile(5, 3, "x", {1}, 4);
  CHECK_THROWS(parse(std::span<const std::uint8_t>(bytes).first(20)));  // inside the header
  CHECK_THROWS(parse(std::span<const std::uint8_t>(bytes).first(kHeaderSize + 1)));  // inside the name
  bytes[20] = 2;  // checkpoint element size
  CHECK_THROWS(parse(bytes));
  std::vector<std::uint8_t> empty;
  CHECK_THROWS(parse(empty));
}

TEST_CASE("replay: names of non-byte elements are ignored, trailing bytes are counted") {
  auto bytes = rawFile(5, 2, "ab", {}, 2);
  bytes[8] = 1;   // name length 1 ...
  bytes[12] = 3;  // ... of 3-byte elements: still 3 bytes ("ab\0"), but the game keeps its default
  const Replay r = parse(bytes);
  CHECK(r.name.empty());
  CHECK(r.frames.size() == 2);
  bytes.push_back(7);
  CHECK(parse(bytes).trailingBytes == 1);
}

TEST_CASE("replay: playback stops at the first empty frame") {
  Replay r;
  r.frames = {frameAt(1, 2, 3), frameAt(2, 2, 3), frameAt(0, 0, 0), frameAt(4, 2, 3)};
  CHECK(r.playableFrames() == 2);
  CHECK_NEAR(r.duration(), 0.01, 1e-12);
  const Sample s = sample(r, 10.0);
  CHECK(s.index == 1);
  CHECK(s.finished);
  CHECK_NEAR(s.position.x, 2.0, 0);
  Replay none;
  none.frames = {frameAt(0, 0, 0)};
  CHECK(none.playableFrames() == 0);
  CHECK_THROWS(sample(none, 0.0));
}

TEST_CASE("replay: sampling interpolates position, legs and rotation between ticks") {
  Replay r;
  Frame a = frameAt(0, 0, 0.5f), b = frameAt(10, -2, 0.5f), c = frameAt(20, -4, 0.5f);
  a.legLeft = 0.1f;
  b.legLeft = 0.3f;
  a.legRight = -0.1f;
  // b rotated 90 degrees about y relative to a (identity).
  b.rotation = {{0, 0, 1, 0, 1, 0, -1, 0, 0}};
  c.rotation = b.rotation;
  r.frames = {a, b, c};

  Sample s = sample(r, 0.25);
  CHECK(s.index == 0);
  CHECK_NEAR(s.fraction, 0.25, 1e-7);
  CHECK(s.current == &r.frames[0]);
  CHECK(s.next == &r.frames[1]);
  CHECK_NEAR(s.position.x, 2.5, 1e-6);
  CHECK_NEAR(s.position.y, -0.5, 1e-6);
  CHECK_NEAR(s.legLeft, 0.15, 1e-6);
  CHECK_NEAR(s.legRight, -0.075, 1e-6);
  CHECK(!s.finished);
  // Halfway between identity and the 90-degree turn: lerp + Gram-Schmidt gives 45 degrees.
  s = sample(r, 0.5);
  const float h = std::sqrt(0.5f);
  CHECK_NEAR(s.rotation(0, 0), h, 1e-6);
  CHECK_NEAR(s.rotation(0, 2), h, 1e-6);
  CHECK_NEAR(s.rotation(2, 0), -h, 1e-6);
  CHECK_NEAR(s.rotation(2, 2), h, 1e-6);
  CHECK_NEAR(s.rotation(1, 1), 1.0, 1e-6);

  s = sample(r, 1.0);  // exactly on a tick
  CHECK(s.index == 1);
  CHECK_NEAR(s.fraction, 0.0, 0);
  CHECK_NEAR(s.position.x, 10.0, 0);
  s = sample(r, -3.0);  // clamped to the start
  CHECK(s.index == 0);
  CHECK_NEAR(s.position.x, 0.0, 0);
  s = sample(r, 2.0);  // the last frame
  CHECK(s.index == 2);
  CHECK(s.next == s.current);
  CHECK(s.finished);
}

TEST_CASE("replay: gramSchmidt orthonormalises rows in order") {
  const anim::Mat3 m{{2, 0, 0, 1, 3, 0, 1, 1, 0.5f}};
  const anim::Mat3 g = gramSchmidt(m);
  auto row = [&](int i) { return anim::Vec3{g(i, 0), g(i, 1), g(i, 2)}; };
  CHECK_NEAR(g(0, 0), 1.0, 1e-7);  // row 0 keeps its direction
  for (int i = 0; i < 3; ++i) {
    CHECK_NEAR(anim::length(row(i)), 1.0, 1e-6);
    for (int j = i + 1; j < 3; ++j) CHECK_NEAR(anim::dot(row(i), row(j)), 0.0, 1e-6);
  }
  CHECK_NEAR(g(1, 1), 1.0, 1e-6);  // row 1 loses its row-0 part
  CHECK_NEAR(g(2, 2), 1.0, 1e-6);
}

TEST_CASE("replay: race clock runs from the first checkpoint and stops at the last") {
  Replay r;
  r.checkpoints = {450, 2958, 11252};
  CHECK_NEAR(r.raceTime(0), 0.0, 0);
  CHECK_NEAR(r.raceTime(450), 0.0, 0);
  CHECK_NEAR(r.raceTime(1450), 10.0, 1e-9);
  CHECK_NEAR(r.raceTime(11252), 108.02, 1e-9);
  CHECK_NEAR(r.raceTime(11500), 108.02, 1e-9);
  r.checkpoints.back() = 0;  // finish not reached: the clock keeps running
  CHECK_NEAR(r.raceTime(11500), 110.5, 1e-9);
  r.checkpoints.clear();
  CHECK_NEAR(r.raceTime(500), 0.0, 0);
}

TEST_CASE("replay: the drawn pose blends both frames, or takes the next one alone") {
  const auto slots = rampSlots();
  Replay r;
  Frame a = frameAt(1, 1, 1), b = frameAt(2, 1, 1);
  a.pose = single(2, 0.5f);  // bone at x = 1
  b.pose = single(4, 0.5f);  // bone at x = 2
  r.frames = {a, b};
  anim::LocalPose out;
  evaluatePose(sample(r, 0.25), slots, out);
  REQUIRE(out.size() == 1);
  CHECK_NEAR(out[0].offset.x, 1.25, 1e-6);
  evaluatePose(sample(r, 0.0), slots, out);  // fraction 0: frame i + 1 (FUN_1008dcd0)
  CHECK_NEAR(out[0].offset.x, 2.0, 1e-6);
  r.frames[1].pose.flipped = true;  // mirror flags differ: no blend
  const Sample s = sample(r, 0.25);
  evaluatePose(s, slots, out);
  CHECK_NEAR(out[0].offset.x, 2.0, 1e-6);
  CHECK(flipped(s));
}
