// Object collisions against the shipped data (set SUPREME_GAME_DIR): the levels' space models, and the
// replays (recorded game physics) where the rider hits objects. Prints the report quoted in
// engine/docs/physics.md ("Object collisions").
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/vfs.hpp"
#include "level/discovery.hpp"
#include "level/level.hpp"
#include "physics/collision.hpp"
#include "physics/rider.hpp"
#include "physics/tuning.hpp"
#include "physics_replays.hpp"
#include "replay/replay.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::physics;
using namespace supreme::physics::replays;

TEST_CASE("collision: every course's objects give space-model shapes [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  std::map<std::string, level::LevelRef> courses;
  for (const level::LevelRef& ref : level::findLevels(fs)) courses.emplace(ref.courseDir(), ref);
  REQUIRE(!courses.empty());
  std::size_t shapes = 0, triangles = 0, outward = 0, counted = 0, coursesWithShapes = 0;
  for (const auto& [dir, ref] : courses) {
    const level::Level lvl = level::loadLevel(fs, ref);
    std::string summary;
    const CollisionWorld world = buildCollisionWorld(fs, lvl, &summary);
    std::printf("  %-28s %s\n", dir.substr(12).c_str(), summary.c_str());
    if (!world.empty()) ++coursesWithShapes;
    std::map<std::string, std::pair<std::size_t, std::size_t>> perType;
    for (const CollisionShape& s : world.shapes()) {
      auto& pt = perType[s.name];
      for (std::size_t k = 0; k + 2 < s.triangles.size(); k += 3) {
        const Vec3 n = cross(s.triangles[k + 1] - s.triangles[k], s.triangles[k + 2] - s.triangles[k]);
        const Vec3 c = (s.triangles[k] + s.triangles[k + 1] + s.triangles[k + 2]) * (1.0f / 3.0f);
        ++pt.second;
        if (dot(n, c - s.center) > 0.0f) ++pt.first;
      }
    }
    for (const auto& [name, pt] : perType)
      if (pt.first * 2 < pt.second) std::printf("    mostly inward: %s %zu of %zu\n", name.c_str(), pt.first, pt.second);
    for (const CollisionShape& s : world.shapes()) {
      ++shapes;
      triangles += s.triangleCount();
      CHECK(s.radius > 0.0f);
      // Winding: the normal (v1 - v0) x (v2 - v0) points away from the shape's centre.
      for (std::size_t k = 0; k + 2 < s.triangles.size(); k += 3) {
        const Vec3 n = cross(s.triangles[k + 1] - s.triangles[k], s.triangles[k + 2] - s.triangles[k]);
        const Vec3 c = (s.triangles[k] + s.triangles[k + 1] + s.triangles[k + 2]) * (1.0f / 3.0f);
        if (dot(n, n) <= 0.0f) continue;
        ++counted;
        if (dot(n, c - s.center) > 0.0f) ++outward;
      }
    }
  }
  const double outwardShare = counted ? static_cast<double>(outward) / static_cast<double>(counted) : 0.0;
  std::printf("collision shapes: %zu over %zu courses (%zu with shapes), %zu triangles; %.1f %% of the triangle "
              "normals point away from the shape's centre\n",
              shapes, courses.size(), coursesWithShapes, triangles, 100.0 * outwardShare);
  CHECK(shapes > 1000);
  CHECK(outwardShare > 0.8);
}

namespace {

// The outline of a recorded frame in the world: the board outline through the recorded pose's board
// frame, the point above the origin and the head, with the recorded body.
std::array<Vec3, 8> recordedOutline(const ReplayFile& f, std::size_t i, const PoseBoard* board) {
  Mat3 br;
  Vec3 bp{0.0f, 0.5f, 0.0f};
  if (board) board->frame(f, i, br, bp);
  std::array<Vec3, 8> out;
  for (std::size_t k = 0; k < kOutlinePoints.size(); ++k) out[k] = f.r[i] * (br * kOutlinePoints[k] + bp) + f.p[i];
  out[6] = f.r[i] * kAboveOrigin + f.p[i];
  out[7] = f.r[i] * kHeadPoint + f.p[i];
  return out;
}

struct HitWindow {
  const ReplayFile* file;
  std::size_t frame;   // first frame after the recorded crossing
  std::size_t shape;
  float speedLoss;     // recorded speed drop over the hit (m/s)
};

}  // namespace

TEST_CASE("collision: the replays' object hits are reproduced [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  GenericPhysics gen;
  REQUIRE(loadGeneric(fs, gen));
  const std::vector<float> masses = shippedMasses(fs);
  const std::vector<ReplayFile> files = loadReplays(fs);
  const std::optional<PoseBoard> ghostBoard = loadPoseBoard(fs, replay::kGhostRider);
  const std::optional<PoseBoard> guideBoard = loadPoseBoard(fs, replay::kGuideRider);
  std::map<std::string, level::Level> levels;
  std::map<std::string, CollisionWorld> worlds;

  std::size_t candidates = 0;
  std::vector<HitWindow> hits;
  std::vector<std::size_t> found;
  for (const ReplayFile& f : files) {
    if (isHalfpipe(f)) continue;
    const std::string course = f.ref.courseDir();
    if (!levels.count(course)) {
      levels.emplace(course, level::loadLevel(fs, f.ref));
      worlds.emplace(course, buildCollisionWorld(fs, levels.at(course)));
    }
    const CollisionWorld& world = worlds.at(course);
    const PoseBoard* board = f.guide ? (guideBoard ? &*guideBoard : nullptr) : (ghostBoard ? &*ghostBoard : nullptr);
    // Frames where the recorded outline crosses a space model against its normal.
    for (std::size_t k = 2; k + 3 < f.p.size(); ++k) {
      if (length(f.p[k] - f.p[k - 1]) > 1.0f || length(velocityAt(f, k)) < 1.0f) continue;
      world.query(f.p[k], length(f.p[k] - f.p[k - 1]) * 0.5f + 1.3f, found);
      if (found.empty()) continue;
      const std::array<Vec3, 8> a = recordedOutline(f, k - 1, board), b = recordedOutline(f, k, board);
      for (std::size_t index : found) {
        const std::optional<SweepHit> h = sweep(world.shape(index), a, b);
        if (!h || dot(h->normal, velocityAt(f, k)) > 0.0f) continue;
        ++candidates;
        const float loss = length(velocityAt(f, k - 1)) - length(velocityAt(f, k + 2));
        hits.push_back({&f, k, index, loss});
        k += 20;
        break;
      }
    }
  }
  std::printf("replay object crossings: %zu (the recorded outline crosses a space model against its normal); "
              "simulated from 8 ticks before with the recorded control:\n",
              candidates);
  CHECK(candidates > 0);

  // Jolts near objects: a speed change over 3 m/s in one tick within 3 m of a shape (most are the
  // snow's bumps; few are crossings).
  std::size_t jolts = 0, joltsCrossed = 0;
  for (const ReplayFile& f : files) {
    if (isHalfpipe(f)) continue;
    const CollisionWorld& world = worlds.at(f.ref.courseDir());
    for (std::size_t k = 2; k + 2 < f.p.size(); ++k) {
      if (length(f.p[k] - f.p[k - 1]) > 1.0f || length(f.p[k + 1] - f.p[k]) > 1.0f) continue;
      const float dv = length(velocityAt(f, k + 1) - velocityAt(f, k));
      if (dv < 3.0f) continue;
      world.query(f.p[k], 3.0f, found);
      if (found.empty()) continue;
      ++jolts;
      bool crossed = false;
      for (const HitWindow& h : hits)
        if (h.file == &f && h.frame + 3 >= k && h.frame <= k + 3) crossed = true;
      if (crossed) ++joltsCrossed;
      k += 20;
    }
  }
  std::printf("jolts (|dv| > 3 m/s in a tick) within 3 m of a shape: %zu, %zu of them at a detected crossing\n", jolts,
              joltsCrossed);

  // Simulate each hit from 8 ticks before it, with and without the objects.
  std::vector<double> hardWith, hardWithout;
  std::size_t hardHits = 0;
  for (const HitWindow& h : hits) {
    const ReplayFile& f = *h.file;
    const std::size_t s = h.frame - 8, e = h.frame + 20;
    if (s < 2 || e + 1 >= f.p.size()) continue;
    bool ok = true;
    for (std::size_t k = s; k <= e && ok; ++k) ok = length(f.p[k] - f.p[k - 1]) < 1.0f;
    if (!ok) continue;
    const std::string course = f.ref.courseDir();
    const LevelGround ground(levels.at(course));
    const PoseBoard* board = f.guide ? (guideBoard ? &*guideBoard : nullptr) : (ghostBoard ? &*ghostBoard : nullptr);
    PlayerPhysics player;
    player.mass = bestMass(f, masses, gen);
    double endErr[2] = {0, 0}, speedErr[2] = {0, 0};
    int simHits = 0, simFalls = 0;
    float maxImpact = 0.0f;
    for (int withObjects = 0; withObjects < 2; ++withObjects) {
      RiderPhysics rider(gen, player);
      if (withObjects) rider.setCollisionWorld(&worlds.at(course));
      rider.reset(f.p[s], f.r[s], velocityAt(f, s), f.airborne[s] != 0);
      bool fallen = false;
      for (std::size_t k = s; k < e; ++k) {
        if (board) {
          Mat3 br;
          Vec3 bp;
          board->frame(f, k, br, bp);
          rider.setBoardFrame(br, bp);
        }
        RiderInput in;
        in.canting = f.control[k];
        in.steer = 2.0f * f.control[k];
        in.squat = f.squat[k] > 0.5f;
        in.fallen = fallen;
        rider.step(in, &ground);
        if (withObjects) {
          simHits += rider.events().objectHit ? 1 : 0;
          simFalls += rider.events().hitFall ? 1 : 0;
          if (rider.events().objectHit) maxImpact = std::max(maxImpact, length(rider.events().hitImpulse) * kImpactScale);
        }
        if (rider.events().hitFall || rider.events().headHit) fallen = true;
      }
      endErr[withObjects] = length(rider.body().position() - f.p[e]);
      speedErr[withObjects] = std::fabs(length(rider.body().velocity()) - length(velocityAt(f, e)));
    }
    const bool hard = h.speedLoss > 3.0f;
    if (hard) {
      ++hardHits;
      hardWithout.push_back(endErr[0]);
      hardWith.push_back(endErr[1]);
      CHECK(simHits > 0);
      CHECK(endErr[1] < 0.5);
      CHECK(endErr[1] < 0.25 * endErr[0]);
    }
    std::printf("  %-48s %5zu %-16s loss %5.2f m/s | sim: %d hit(s), impact*60 %5.0f%s | 0.2 s after: %.3f m / %5.2f m/s "
                "without objects, %.3f m / %5.2f m/s with\n",
                f.path.c_str() + 12, h.frame, worlds.at(course).shape(h.shape).name.c_str(), static_cast<double>(h.speedLoss),
                simHits, static_cast<double>(maxImpact), simFalls ? " fall" : "     ", endErr[0], speedErr[0], endErr[1],
                speedErr[1]);
  }
  std::sort(hardWith.begin(), hardWith.end());
  std::sort(hardWithout.begin(), hardWithout.end());
  std::printf("hard hits (recorded speed loss > 3 m/s): %zu; position error 0.2 s after: median %.3f m with objects, "
              "%.3f m without\n",
              hardHits, percentile(hardWith, 0.5), percentile(hardWithout, 0.5));
  CHECK(hardHits >= 3);
}
