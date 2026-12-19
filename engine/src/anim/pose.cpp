#include "anim/pose.hpp"

#include <stdexcept>

namespace supreme::anim {

namespace {

// Index k of the key interval [k, k + 1] used at time t (t already clamped to [0, length]).
// The game searches with t_k <= t < t_k+1; at or past the last key it would read past the end, so we
// use the last interval (fraction 1) there instead.
std::size_t findInterval(const std::vector<Key>& keys, float t) noexcept {
  const std::size_t last = keys.size() - 1;
  if (t >= keys[last].time) return last - 1;
  std::size_t lo = 0, hi = last;  // keys[lo].time <= t < keys[hi].time (or t before the first key)
  while (hi - lo > 1) {
    const std::size_t mid = lo + (hi - lo) / 2;
    if (keys[mid].time <= t)
      lo = mid;
    else
      hi = mid;
  }
  return lo;
}

}  // namespace

void sampleTime(const Sequence& sequence, float seconds, LocalPose& out) {
  float t = seconds;
  if (sequence.length < t) t = sequence.length;
  if (t < 0.0f) t = 0.0f;
  out.resize(sequence.bones.size());
  for (std::size_t b = 0; b < sequence.bones.size(); ++b) {
    const std::vector<Key>& keys = sequence.bones[b].keys;
    const std::size_t k = findInterval(keys, t);
    const Key& k0 = keys[k];
    const Key& k1 = keys[k + 1];
    const float span = k1.time - k0.time;
    float f = span > 0.0f ? (t - k0.time) / span : 0.0f;
    if (f < 0.0f) f = 0.0f;
    if (f > 1.0f) f = 1.0f;
    out[b].rotation = nlerp(k0.rotation, k1.rotation, f);
    out[b].offset = lerp(k0.offset, k1.offset, f);
  }
}

void sample(const Sequence& sequence, float u, LocalPose& out) { sampleTime(sequence, u * sequence.length, out); }

LocalPose sample(const Sequence& sequence, float u) {
  LocalPose out;
  sample(sequence, u, out);
  return out;
}

void interpolate(const LocalPose& a, const LocalPose& b, float w, LocalPose& out) {
  if (a.size() != b.size()) throw std::invalid_argument("interpolate: poses differ in size");
  out.resize(a.size());
  for (std::size_t i = 0; i < a.size(); ++i) {
    out[i].rotation = nlerp(a[i].rotation, b[i].rotation, w);
    out[i].offset = lerp(a[i].offset, b[i].offset, w);
  }
}

LocalPose blend(std::span<const LocalPose* const> poses, std::span<const float> weights) {
  if (poses.size() != weights.size() || poses.empty()) throw std::invalid_argument("blend: need one weight per pose");
  LocalPose acc;
  float total = 0.0f;
  for (std::size_t i = 0; i < poses.size(); ++i) {
    const float w = weights[i];
    if (!(w > 0.0f)) continue;
    if (total == 0.0f) {
      acc = *poses[i];
    } else {
      LocalPose next;
      interpolate(acc, *poses[i], w / (total + w), next);
      acc = std::move(next);
    }
    total += w;
  }
  if (total == 0.0f) throw std::invalid_argument("blend: no positive weight");
  return acc;
}

WorldPose worldPose(const Skeleton& skeleton, const LocalPose& pose, bool dropRootTranslation) {
  if (pose.size() != skeleton.size()) throw std::invalid_argument("worldPose: pose does not match the skeleton");
  WorldPose world(pose.size());
  for (std::size_t i : skeleton.order()) {
    const Mat3 r = matrixFromQuat(pose[i].rotation);
    const int p = skeleton.parent(i);
    if (p < 0) {
      world[i].rotation = r;
      world[i].translation = dropRootTranslation ? Vec3{} : pose[i].offset;
    } else {
      const Transform& parent = world[static_cast<std::size_t>(p)];
      world[i].rotation = parent.rotation * r;
      world[i].translation = parent.rotation * pose[i].offset + parent.translation;
    }
  }
  return world;
}

void flipOutput(WorldPose& pose, int axis) {
  if (axis < 0 || axis > 2) throw std::invalid_argument("flipOutput: axis must be 0, 1 or 2");
  for (Transform& t : pose) {
    for (int c = 0; c < 3; ++c) t.rotation(axis, c) = -t.rotation(axis, c);
    t.translation[static_cast<std::size_t>(axis)] = -t.translation[static_cast<std::size_t>(axis)];
  }
}

}  // namespace supreme::anim
