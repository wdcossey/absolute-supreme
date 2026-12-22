#include "physics/recovery.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace supreme::physics {

namespace {

constexpr float kSampleStep = 0.01f;      // box samples and the direction chord (0x10164024)
constexpr float kDirectionRetry = 0.05f;  // a second chord when the first is zero
constexpr float kDirectionEnd = 3.5f;     // the direction's parameter stays below n - 3.5
constexpr float kSearchStep = 0.05f;      // tracker +0x2c
constexpr int kSearchSpan = 3;            // control points either side of the nearest one
constexpr int kSearchEvery = 10;          // ticks between searches
constexpr int kGlobalEvery = 50;          // updates between global searches

float flatDistance(Vec3 a, Vec3 b) {
  const float dx = a.x - b.x, dz = a.z - b.z;
  return std::sqrt(dx * dx + dz * dz);
}

}  // namespace

SafetySplines::SafetySplines(const std::vector<level::Fence>& fences, float margin) {
  for (const level::Fence& f : fences) {
    if (!f.safetySpline || f.controlPoints.empty()) continue;
    Spline s;
    for (const level::Vec3& p : f.controlPoints) s.points.push_back({p.x, 0.0f, p.z});
    constexpr float kHuge = std::numeric_limits<float>::max();
    s.minX = s.minZ = kHuge;
    s.maxX = s.maxZ = -kHuge;
    const float end = static_cast<float>(s.points.size()) - 1.0f;
    for (float p = 0.0f; p < end; p += kSampleStep) {
      const Vec3 q = evaluate(s, p);
      s.minX = std::min(s.minX, q.x - margin);
      s.minZ = std::min(s.minZ, q.z - margin);
      s.maxX = std::max(s.maxX, q.x + margin);
      s.maxZ = std::max(s.maxZ, q.z + margin);
    }
    splines_.push_back(std::move(s));
  }
}

Vec3 SafetySplines::evaluate(const Spline& s, float p) {
  const int n = static_cast<int>(s.points.size());
  if (n == 0) return {};
  const int i = static_cast<int>(p);  // truncation, as the game's ftol
  const float t = std::max(0.0f, p - static_cast<float>(i));
  auto at = [&](int k) { return s.points[static_cast<std::size_t>(std::clamp(k, 0, n - 1))]; };
  const float t2 = t * t, t3 = t2 * t;
  const float b0 = 1.0f - 3.0f * t + 3.0f * t2 - t3;
  const float b1 = 4.0f - 6.0f * t2 + 3.0f * t3;
  const float b2 = 1.0f + 3.0f * t + 3.0f * t2 - 3.0f * t3;
  const float b3 = t3;
  const Vec3 a = at(i), b = at(i + 1), c = at(i + 2), d = at(i + 3);
  return {(b0 * a.x + b1 * b.x + b2 * c.x + b3 * d.x) / 6.0f, 0.0f, (b0 * a.z + b1 * b.z + b2 * c.z + b3 * d.z) / 6.0f};
}

Vec3 SafetySplines::direction(const Spline& s, float p) {
  const float end = static_cast<float>(s.points.size()) - kDirectionEnd;
  if (p < 0.0f) p = 0.0f;
  else if (p > end) p = end;
  const Vec3 a = evaluate(s, p);
  Vec3 d = evaluate(s, p + kSampleStep) - a;
  if (d.x == 0.0f && d.z == 0.0f) d = evaluate(s, p + kDirectionRetry) - a;
  const float l = std::sqrt(d.x * d.x + d.z * d.z);
  if (l == 0.0f) return {1.0f, 0.0f, 0.0f};
  return {d.x / l, 0.0f, d.z / l};
}

SafetySplines::Hit SafetySplines::nearestOn(int index, Vec3 at) const {
  Hit hit;
  const Spline& s = splines_[static_cast<std::size_t>(index)];
  int k = 0;
  float best = std::numeric_limits<float>::max();
  for (std::size_t i = 0; i < s.points.size(); ++i) {
    const float d = flatDistance(s.points[i], at);
    if (d < best) {
      best = d;
      k = static_cast<int>(i);
    }
  }
  hit.spline = index;
  hit.param = static_cast<float>(k - kSearchSpan);
  hit.distance = std::numeric_limits<float>::max();
  const float end = static_cast<float>(k + kSearchSpan);
  for (float p = static_cast<float>(k - kSearchSpan); p <= end; p += kSearchStep) {
    const Vec3 q = evaluate(s, p);
    const float d = flatDistance(q, at);
    if (d < hit.distance) {
      hit.distance = d;
      hit.point = q;
      hit.param = p;
    }
  }
  return hit;
}

SafetySplines::Hit SafetySplines::nearest(Vec3 at) const {
  Hit best;
  best.distance = std::numeric_limits<float>::max();
  for (std::size_t i = 0; i < splines_.size(); ++i) {
    const Spline& s = splines_[i];
    if (!(s.minX <= at.x && s.minZ <= at.z && at.x < s.maxX && at.z < s.maxZ)) continue;
    const Hit h = nearestOn(static_cast<int>(i), at);
    if (h.distance < best.distance) best = h;
  }
  return best;
}

void RecoveryTracker::reset() {
  valid_ = false;
  tick10_ = 0;
}

void RecoveryTracker::update(Vec3 position) {
  global_ = global_ || tick50_ == 0;
  if (tick10_ == 0 && splines_ && !splines_->empty()) {
    SafetySplines::Hit hit;
    if (!global_ && current_ >= 0) {
      hit = splines_->nearestOn(current_, position);
    } else {
      hit = splines_->nearest(position);
      current_ = hit.spline;
    }
    if (hit.spline >= 0) {
      point_.position = hit.point;
      point_.direction = SafetySplines::direction(splines_->splines()[static_cast<std::size_t>(hit.spline)], hit.param);
      global_ = false;
      valid_ = true;
    }
  }
  tick50_ = (tick50_ + 1) % kGlobalEvery;
  tick10_ = (tick10_ + 1) % kSearchEvery;
}

std::optional<RecoveryTracker::Point> RecoveryTracker::point() const {
  if (!valid_) return std::nullopt;
  return point_;
}

}  // namespace supreme::physics
