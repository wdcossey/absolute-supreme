#include "replay/replay.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/strings.hpp"

namespace supreme::replay {

namespace {

// Frame field offsets (bytes) in the record.
constexpr std::size_t kPose0 = 0x00, kPose1 = 0x14, kPoseW = 0x28, kPosition = 0x2c, kRotation = 0x38,
                      kLegLeft = 0x5c, kLegRight = 0x60, kFlipped = 0x64, kControl = 0x68, kAirborne = 0x6c;

template <typename T>
T get(std::span<const std::uint8_t> b, std::size_t offset) {
  T v;
  std::memcpy(&v, b.data() + offset, sizeof(T));
  return v;
}
template <typename T>
void put(std::span<std::uint8_t> b, std::size_t offset, T v) {
  std::memcpy(b.data() + offset, &v, sizeof(T));
}

anim::Pair getPair(std::span<const std::uint8_t> b, std::size_t o) {
  anim::Pair p;
  p.seqA = get<std::int32_t>(b, o);
  p.seqB = get<std::int32_t>(b, o + 4);
  p.uA = get<float>(b, o + 8);
  p.uB = get<float>(b, o + 12);
  p.w = get<float>(b, o + 16);
  return p;
}
void putPair(std::span<std::uint8_t> b, std::size_t o, const anim::Pair& p) {
  put<std::int32_t>(b, o, p.seqA);
  put<std::int32_t>(b, o + 4, p.seqB);
  put<float>(b, o + 8, p.uA);
  put<float>(b, o + 12, p.uB);
  put<float>(b, o + 16, p.w);
}

void putI32(std::vector<std::uint8_t>& out, std::int32_t v) {
  std::uint8_t b[4];
  std::memcpy(b, &v, 4);
  out.insert(out.end(), b, b + 4);
}

}  // namespace

Frame decodeFrame(std::span<const std::uint8_t> b) {
  if (b.size() < kFrameSize) throw FormatError("replay frame needs " + std::to_string(kFrameSize) + " bytes");
  Frame f;
  f.pose.p0 = getPair(b, kPose0);
  f.pose.p1 = getPair(b, kPose1);
  f.pose.w = get<float>(b, kPoseW);
  f.pose.flipped = b[kFlipped] != 0;
  f.position = {get<float>(b, kPosition), get<float>(b, kPosition + 4), get<float>(b, kPosition + 8)};
  for (std::size_t i = 0; i < 9; ++i) f.rotation.m[i] = get<float>(b, kRotation + 4 * i);
  f.legLeft = get<float>(b, kLegLeft);
  f.legRight = get<float>(b, kLegRight);
  f.control = get<float>(b, kControl);
  f.airborne = b[kAirborne] != 0;
  return f;
}

void encodeFrame(const Frame& f, std::span<std::uint8_t> b) {
  if (b.size() < kFrameSize) throw FormatError("replay frame needs " + std::to_string(kFrameSize) + " bytes");
  std::fill_n(b.begin(), kFrameSize, std::uint8_t{0});
  putPair(b, kPose0, f.pose.p0);
  putPair(b, kPose1, f.pose.p1);
  put<float>(b, kPoseW, f.pose.w);
  put<float>(b, kPosition, f.position.x);
  put<float>(b, kPosition + 4, f.position.y);
  put<float>(b, kPosition + 8, f.position.z);
  for (std::size_t i = 0; i < 9; ++i) put<float>(b, kRotation + 4 * i, f.rotation.m[i]);
  put<float>(b, kLegLeft, f.legLeft);
  put<float>(b, kLegRight, f.legRight);
  b[kFlipped] = f.pose.flipped ? 1 : 0;
  put<float>(b, kControl, f.control);
  b[kAirborne] = f.airborne ? 1 : 0;
}

Replay parse(std::span<const std::uint8_t> bytes) {
  ByteReader r(bytes);
  const std::int32_t version = r.i32();
  const std::int32_t count = r.i32();
  if (version != kVersion)
    throw FormatError("replay version " + std::to_string(version) + " (the game reads only " + std::to_string(kVersion) + ")");
  const std::int32_t nameLength = r.i32();  // bytes including the terminating zero
  const std::int32_t nameElement = r.i32();
  const std::int32_t checkpointCount = r.i32();
  const std::int32_t checkpointElement = r.i32();
  if (count < 0 || nameLength < 0 || nameElement < 0 || checkpointCount < 0)
    throw FormatError("replay header has a negative count");
  if (checkpointCount > 0 && checkpointElement != 4)
    throw FormatError("replay checkpoints of " + std::to_string(checkpointElement) + " bytes (expected 4)");

  Replay out;
  const auto name = r.bytes(static_cast<std::size_t>(nameLength) * static_cast<std::size_t>(nameElement));
  // The game takes the name only when its elements are bytes (else it keeps a default name).
  if (nameElement == 1) {
    const auto end = std::find(name.begin(), name.end(), std::uint8_t{0});
    out.name.assign(name.begin(), end);
  }
  out.checkpoints.reserve(static_cast<std::size_t>(checkpointCount));
  for (std::int32_t i = 0; i < checkpointCount; ++i) out.checkpoints.push_back(r.i32());

  const std::size_t frames = static_cast<std::size_t>(count);
  if (frames > r.remaining() / kFrameSize)
    throw FormatError("replay says " + std::to_string(frames) + " frames but has room for " +
                      std::to_string(r.remaining() / kFrameSize));
  out.frames.reserve(frames);
  for (std::size_t i = 0; i < frames; ++i) out.frames.push_back(decodeFrame(r.bytes(kFrameSize)));
  out.extraFrames = r.remaining() / kFrameSize;
  out.trailingBytes = r.remaining() % kFrameSize;
  return out;
}

std::vector<std::uint8_t> serialize(const Replay& replay) {
  std::vector<std::uint8_t> out;
  const std::size_t nameBytes = replay.name.size() + 1;
  out.reserve(kHeaderSize + nameBytes + 4 * replay.checkpoints.size() +
              kFrameSize * (replay.frames.size() + replay.extraFrames));
  putI32(out, kVersion);
  putI32(out, static_cast<std::int32_t>(replay.frames.size()));
  putI32(out, static_cast<std::int32_t>(nameBytes));
  putI32(out, 1);
  putI32(out, static_cast<std::int32_t>(replay.checkpoints.size()));
  putI32(out, 4);
  out.insert(out.end(), replay.name.begin(), replay.name.end());
  out.push_back(0);
  for (std::int32_t c : replay.checkpoints) putI32(out, c);
  for (const Frame& f : replay.frames) {
    const std::size_t at = out.size();
    out.resize(at + kFrameSize);
    encodeFrame(f, std::span<std::uint8_t>(out).subspan(at, kFrameSize));
  }
  out.resize(out.size() + kFrameSize * replay.extraFrames + replay.trailingBytes, 0);
  return out;
}

std::size_t Replay::playableFrames() const noexcept {
  const auto it = std::find_if(frames.begin(), frames.end(), [](const Frame& f) { return f.empty(); });
  return static_cast<std::size_t>(it - frames.begin());
}

double Replay::duration() const noexcept {
  const std::size_t n = playableFrames();
  return n > 1 ? static_cast<double>(n - 1) * kTickSeconds : 0.0;
}

double Replay::raceTime(double tick) const noexcept {
  if (checkpoints.empty()) return 0.0;
  const double first = checkpoints.front();
  const std::int32_t last = checkpoints.back();
  if (last != 0 && static_cast<double>(last) < tick) return (last - first) * kTickSeconds;
  return std::max(0.0, (tick - first) * kTickSeconds);
}

anim::Mat3 gramSchmidt(const anim::Mat3& m) noexcept {
  auto row = [&](int r) { return anim::Vec3{m.m[3 * r], m.m[3 * r + 1], m.m[3 * r + 2]}; };
  auto unit = [](anim::Vec3 v) {
    const float l = anim::length(v);
    return l > 0.0f ? v * (1.0f / l) : v;
  };
  const anim::Vec3 r0 = unit(row(0));
  anim::Vec3 r1 = row(1);
  r1 = unit(r1 - r0 * anim::dot(r1, r0));
  anim::Vec3 r2 = row(2);
  r2 = unit(r2 - r0 * anim::dot(r2, r0) - r1 * anim::dot(r2, r1));
  return {{r0.x, r0.y, r0.z, r1.x, r1.y, r1.z, r2.x, r2.y, r2.z}};
}

Sample sample(const Replay& replay, double tick) {
  const std::size_t n = replay.playableFrames();
  if (n == 0) throw FormatError("replay has no playable frames");
  const double last = static_cast<double>(n - 1);
  const double p = std::isfinite(tick) ? std::clamp(tick, 0.0, last) : 0.0;
  Sample s;
  s.index = static_cast<std::size_t>(std::floor(p));
  if (s.index >= n - 1) {
    s.index = n - 1;
    s.fraction = 0.0f;
  } else {
    s.fraction = static_cast<float>(p - static_cast<double>(s.index));
  }
  s.finished = p >= last;
  s.current = &replay.frames[s.index];
  s.next = &replay.frames[std::min(s.index + 1, n - 1)];
  const float f = s.fraction;
  s.position = anim::lerp(s.current->position, s.next->position, f);
  anim::Mat3 r;
  for (std::size_t i = 0; i < 9; ++i) r.m[i] = s.current->rotation.m[i] * (1.0f - f) + s.next->rotation.m[i] * f;
  s.rotation = gramSchmidt(r);
  s.legLeft = s.current->legLeft * (1.0f - f) + s.next->legLeft * f;
  s.legRight = s.current->legRight * (1.0f - f) + s.next->legRight * f;
  return s;
}

void evaluatePose(const Sample& s, const std::array<anim::Sequence, anim::kSlotCount>& slots, anim::LocalPose& out) {
  if (s.current->pose.flipped == s.next->pose.flipped && s.fraction != 0.0f) {
    anim::LocalPose a, b;
    anim::evaluate(s.current->pose, slots, a);
    anim::evaluate(s.next->pose, slots, b);
    anim::interpolate(a, b, s.fraction, out);
  } else {
    anim::evaluate(s.next->pose, slots, out);
  }
}

bool CourseReplays::any() const noexcept {
  if (!guide.empty()) return true;
  return std::any_of(replays.begin(), replays.end(), [](const std::string& p) { return !p.empty(); });
}

CourseReplays findReplays(const GameFs& fs, std::string_view courseDir) {
  CourseReplays out;
  std::string dir;
  for (const std::string& e : fs.list(courseDir))
    if (equalsIgnoreCase(e, "replays")) dir = GameFs::join(courseDir, e);
  if (dir.empty()) return out;
  for (const std::string& e : fs.list(dir)) {
    const std::string lower = toLowerAscii(e);
    if (lower == "guide.dat") out.guide = GameFs::join(dir, e);
    for (std::size_t n = 0; n < out.replays.size(); ++n)
      if (lower == "replay_" + std::to_string(n) + ".dat") out.replays[n] = GameFs::join(dir, e);
  }
  return out;
}

}  // namespace supreme::replay
