#pragma once
// Where a fallen rider is put back on the course: the safety splines (Supreme_Game.dll Safety_Spline.cpp).
//
// A `Fence` of Object_Data.txt with `safety_spline = 1` builds no fence: it becomes a Safety_Spline
// (0x1003f580 -> 0x10054260), an invisible line along the course. The game follows the rider with a
// "Nearest_Spline" tracker (0x10053d20, updated every tick by 0x10053e30 from the player update
// 0x100849e0): every 10th tick it looks for the nearest point of a safety spline (0x10053f30) and keeps
// that point and the spline's direction there. When a fall has run its course the controller
// (0x10095f40) resets the player (0x10085170) at the kept point, facing along the spline; with no point
// kept yet, where the rider is, facing the way the body points.
//
// The splines [C]: uniform cubic B-splines over the control points (0x1003fc80), parameter p in
// [0, n - 1], point i = trunc(p) blended with i + 1 .. i + 3 (indices clamped to the ends), t = p - i;
// only x and z are used (y comes from the terrain). The direction at p (0x1003fe50) is the flattened
// chord from p to p + 0.01 (p clamped to [0, n - 3.5]; p + 0.05 when that is zero; else +x).
//
// The search [C]: the nearest control point k (in x, z), then the nearest of the points p = k - 3,
// k - 2.95, ..., k + 3 (0x10040000, step 0.05). A local search stays on the spline found last; a global
// search (the first, and then whenever the 50-update counter wraps) tries every spline whose box (its
// samples at steps of 0.01, grown by the margin: Safety_Spline_Class `scale` 150 times 0.5 = 75 m) holds
// the rider's x and z. When no spline's box holds the rider the last point is kept.
#include <optional>
#include <vector>

#include "level/objects.hpp"
#include "physics/body.hpp"

namespace supreme::physics {

class SafetySplines {
 public:
  struct Spline {
    std::vector<Vec3> points;  // control points, y = 0
    float minX = 0, minZ = 0, maxX = 0, maxZ = 0;  // box in x, z (with the margin)
  };

  SafetySplines() = default;
  // The fences with safety_spline set. `margin` grows each spline's box (Safety_Spline_Class scale / 2).
  SafetySplines(const std::vector<level::Fence>& fences, float margin);

  const std::vector<Spline>& splines() const noexcept { return splines_; }
  bool empty() const noexcept { return splines_.empty(); }

  static Vec3 evaluate(const Spline& s, float p);   // y = 0
  static Vec3 direction(const Spline& s, float p);  // unit, y = 0

  // The nearest point (x, z) to `at` on spline `index`, searched around its nearest control point.
  struct Hit {
    int spline = -1;
    float param = 0;
    Vec3 point;      // y = 0
    float distance = 0;
  };
  Hit nearestOn(int index, Vec3 at) const;
  // Over every spline whose box holds `at`; spline = -1 when none does.
  Hit nearest(Vec3 at) const;

 private:
  std::vector<Spline> splines_;
};

// The game's Nearest_Spline tracker.
class RecoveryTracker {
 public:
  explicit RecoveryTracker(const SafetySplines* splines = nullptr) : splines_(splines) {}

  // A player reset (the race start): forget the kept point (0x10053df0). The counters run on.
  void reset();
  // One tick with the rider's position.
  void update(Vec3 position);

  struct Point {
    Vec3 position;   // y = 0: put the rider on the ground there
    Vec3 direction;  // along the spline, y = 0
  };
  // The kept point, if one was found since the last reset.
  std::optional<Point> point() const;
  int spline() const noexcept { return current_; }

 private:
  const SafetySplines* splines_;
  int current_ = -1;
  int tick10_ = 0, tick50_ = 0;
  bool global_ = true;
  bool valid_ = false;
  Point point_;
};

}  // namespace supreme::physics
