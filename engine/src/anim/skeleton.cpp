#include "anim/skeleton.hpp"

#include <cmath>
#include <numbers>

#include "core/bytes.hpp"

namespace supreme::anim {

namespace {

std::string readCString(ByteReader& r) {
  std::string s;
  for (;;) {
    const char c = static_cast<char>(r.u8());
    if (c == '\0') return s;
    s.push_back(c);
  }
}

void expectTag(ByteReader& r, std::string_view tag) {
  const std::size_t at = r.offset();
  const std::string s = readCString(r);
  if (s != tag)
    throw FormatError("expected \"" + std::string(tag) + "\" at offset " + std::to_string(at) + ", got \"" + s + "\"");
}

}  // namespace

// ---- Sequence -----------------------------------------------------------------------------------

Sequence Sequence::parse(std::span<const std::uint8_t> bytes, std::size_t* bytesRead) {
  ByteReader r(bytes);
  expectTag(r, "BONE");
  const std::uint32_t count = r.u32();
  Sequence seq;
  seq.length = r.f32();
  expectTag(r, "SIGN");
  // Each bone needs at least name, parent, two u32 and two keys: a cheap sanity bound on the count.
  if (count > r.remaining() / 66) throw FormatError("bone count " + std::to_string(count) + " exceeds the file size");
  seq.bones.reserve(count);
  for (std::uint32_t b = 0; b < count; ++b) {
    BoneTrack track;
    track.name = readCString(r);
    track.parent = readCString(r);
    const std::uint32_t keys = r.u32();
    track.flag = r.u32();
    if (keys < 2) throw FormatError("bone \"" + track.name + "\" has " + std::to_string(keys) + " keys (needs at least 2)");
    if (keys > r.remaining() / 28) throw FormatError("bone \"" + track.name + "\" key count exceeds the file size");
    track.keys.resize(keys);
    for (Key& k : track.keys) {
      k.time = r.f32();
      const float rx = r.f32(), ry = r.f32(), rz = r.f32();
      k.offset.x = r.f32();
      k.offset.y = r.f32();
      k.offset.z = r.f32();
      k.rotation = quatFromMatrix(rotZYX(rz, ry, rx));
    }
    expectTag(r, "SIGN");
    seq.bones.push_back(std::move(track));
  }
  expectTag(r, "SIGN");
  if (bytesRead) *bytesRead = r.offset();
  return seq;
}

int Sequence::find(std::string_view name) const noexcept {
  for (std::size_t i = 0; i < bones.size(); ++i)
    if (bones[i].name == name) return static_cast<int>(i);
  return -1;
}

Sequence Sequence::bind(const Skeleton& skeleton) const {
  if (bones.size() != skeleton.size())
    throw BindError("sequence has " + std::to_string(bones.size()) + " bones, the skeleton " +
                    std::to_string(skeleton.size()));
  Sequence out;
  out.length = length;
  out.bones.reserve(bones.size());
  for (std::size_t i = 0; i < skeleton.size(); ++i) {
    const int j = find(skeleton.name(i));
    if (j < 0) throw BindError("sequence has no bone \"" + skeleton.name(i) + "\"");
    out.bones.push_back(bones[static_cast<std::size_t>(j)]);
  }
  return out;
}

std::size_t Sequence::optimize(float minDot, float maxDistance) {
  std::size_t removed = 0;
  for (BoneTrack& track : bones) {
    std::vector<Key>& keys = track.keys;
    if (keys.size() < 3) continue;
    std::vector<Key> kept;
    kept.reserve(keys.size());
    kept.push_back(keys[0]);
    for (std::size_t b = 1; b + 1 < keys.size(); ++b) {
      const Key& a = kept.back();
      const Key& mid = keys[b];
      const Key& c = keys[b + 1];
      const float f = (mid.time - a.time) / (c.time - a.time);
      const Quat q = nlerp(a.rotation, c.rotation, f);
      const Vec3 p = lerp(a.offset, c.offset, f);
      const bool redundant = anim::length(p - mid.offset) <= maxDistance && dot(q, mid.rotation) >= minDot;
      if (redundant)
        ++removed;
      else
        kept.push_back(mid);
    }
    kept.push_back(keys.back());
    keys = std::move(kept);
  }
  return removed;
}

void Sequence::rotateBone(std::size_t bone, const Mat3& m) {
  for (Key& k : bones.at(bone).keys) k.rotation = quatFromMatrix(m * matrixFromQuat(k.rotation));
}

Mat3 gameRootRotation() noexcept {
  return rotZY(std::numbers::pi_v<float> / 2.0f, -std::numbers::pi_v<float> / 2.0f);
}

// ---- Skeleton -----------------------------------------------------------------------------------

Skeleton Skeleton::fromSequence(const Sequence& defSkl) {
  Skeleton s;
  const std::size_t n = defSkl.bones.size();
  s.names_.reserve(n);
  for (const BoneTrack& b : defSkl.bones) s.names_.push_back(b.name);
  s.parents_.assign(n, -1);
  s.leaf_.assign(n, 1);
  for (std::size_t i = 0; i < n; ++i) {
    const int p = s.find(defSkl.bones[i].parent);
    s.parents_[i] = p;
    if (p >= 0) {
      s.leaf_[static_cast<std::size_t>(p)] = 0;
    } else if (s.root_ < 0) {
      s.root_ = static_cast<int>(i);
    }
  }
  if (s.root_ < 0) throw BindError("hierarchy has no root bone");

  // Parents before children (depth-first from each root); a bone never reached is part of a cycle.
  std::vector<std::vector<std::size_t>> children(n);
  for (std::size_t i = 0; i < n; ++i)
    if (s.parents_[i] >= 0) children[static_cast<std::size_t>(s.parents_[i])].push_back(i);
  std::vector<std::size_t> stack;
  for (std::size_t i = n; i-- > 0;)
    if (s.parents_[i] < 0) stack.push_back(i);
  while (!stack.empty()) {
    const std::size_t i = stack.back();
    stack.pop_back();
    s.order_.push_back(i);
    for (std::size_t c = children[i].size(); c-- > 0;) stack.push_back(children[i][c]);
  }
  if (s.order_.size() != n) throw BindError("hierarchy has a parent cycle");
  return s;
}

int Skeleton::find(std::string_view name) const noexcept {
  for (std::size_t i = 0; i < names_.size(); ++i)
    if (names_[i] == name) return static_cast<int>(i);
  return -1;
}

}  // namespace supreme::anim
