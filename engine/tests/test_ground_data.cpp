// Ground contact over bumps against the shipped replays (set SUPREME_GAME_DIR): 1 s windows where the
// recorded rider stays on the snow, simulated tick by tick from the recorded state and controls, counting
// the simulated take-offs. SUPREME_TRACE_GROUND=1 prints the first three windows with a take-off tick by
// tick (height over the terrain, normal speed, simulated and recorded).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "physics_replays.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::physics;
using namespace supreme::physics::replays;

namespace {

struct GroundWindowStats {
  int windows = 0, launched = 0, takeoffs = 0, windowsWithTakeoff = 0, crestWindows = 0, crestTakeoffs = 0, flatTakeoffs = 0, flatWindows = 0;
  std::vector<double> crestRatio;  // per window: the most v^2 kappa / (g cos) along the recorded path
  std::vector<double> airTicks, maxGap, endErr;
};

}  // namespace

TEST_CASE("physics: the rider stays on the snow over bumps [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  GenericPhysics gen;
  REQUIRE(loadGeneric(fs, gen));
  const std::vector<float> masses = shippedMasses(fs);
  const std::vector<ReplayFile> files = loadReplays(fs);
  constexpr std::size_t kLen = 100;
  std::map<std::string, level::Level> levels;
  const std::optional<PoseBoard> ghostBoard = loadPoseBoard(fs, replay::kGhostRider);
  const std::optional<PoseBoard> guideBoard = loadPoseBoard(fs, replay::kGuideRider);
  GroundWindowStats st;
  std::vector<double> recGap;  // recorded height of the body over the terrain minus at window start
  for (const ReplayFile& f : files) {
    if (isHalfpipe(f) || isRamp(f)) continue;
    const std::optional<PoseBoard>& board = f.guide ? guideBoard : ghostBoard;
    const std::string course = f.ref.courseDir();
    if (!levels.count(course)) levels.emplace(course, level::loadLevel(fs, f.ref));
    const LevelGround ground(levels.at(course));
    PlayerPhysics player;
    player.mass = bestMass(f, masses, gen);
    for (std::size_t s = 200; s + kLen + 1 < f.p.size(); s += kLen) {
      bool ok = true;
      for (std::size_t k = s - 20; k <= s + kLen && ok; ++k) ok = !f.airborne[k] && length(f.p[k] - f.p[k - 1]) < 1.0f;
      if (!ok || length(velocityAt(f, s)) < 8.0f) continue;
      RiderSettings settings;
      settings.rideHeight = ground.height(f.p[s].x, f.p[s].z) - f.p[s].y;
      if (settings.rideHeight < 0.2f || settings.rideHeight > 1.5f) continue;
      RiderPhysics rider(gen, player, BoardPhysics{}, settings);
      auto feedBoard = [&](std::size_t i) {
        if (!board) return;
        Mat3 rotation;
        Vec3 position;
        board->frame(f, i, rotation, position);
        rider.setBoardFrame(rotation, position);
      };
      rider.reset(f.p[s], f.r[s], velocityAt(f, s), false);
      feedBoard(s);
      int air = 0, grounded = 0, takeoffs = 0, flight = 0;
      std::size_t takeoffAt = 0;
      double gap = 0.0;
      std::vector<std::string> trace;
      for (std::size_t k = s + 1; k <= s + kLen; ++k) {
        feedBoard(k - 1);
        RiderInput in;
        in.canting = f.control[k - 1];
        in.steer = 2.0f * f.control[k - 1];
        in.squat = f.squat[k - 1] > 0.5f;
        rider.step(in, &ground);
        if (rider.airborne() && k > s + 20) ++air;
        // a take-off after 10 ticks on the snow that stays up for more than 5 ticks
        if (rider.airborne()) {
          if (flight == 0 && grounded >= 10) takeoffAt = k;
          ++flight;
          if (flight == 6 && takeoffAt) ++takeoffs;
          grounded = 0;
        } else {
          flight = 0;
          if (++grounded >= 10) takeoffAt = 0;
        }
        const Vec3 p = rider.body().position();
        const double simH = ground.height(p.x, p.z) - p.y;
        const double recH = ground.height(f.p[k].x, f.p[k].z) - f.p[k].y;
        gap = std::max(gap, simH - recH);
        if (std::getenv("SUPREME_TRACE_GROUND")) {
          const Vec3 n = ground.normal(p.x, p.z);
          const Vec3 nr = ground.normal(f.p[k].x, f.p[k].z);
          const Vec3 vs = rider.body().velocity();
          const Vec3 vr = velocityAt(f, k);
          char buf[256];
          std::snprintf(buf, sizeof buf, "      t%3zu air %d simH %.3f recH %.3f  v.n sim %+.2f rec %+.2f  |v| %.1f/%.1f clear %.3f n.y %.3f",
                        k - s, rider.airborne() ? 1 : 0, simH, recH, static_cast<double>(dot(vs, n)), static_cast<double>(dot(vr, nr)),
                        static_cast<double>(length(vs)), static_cast<double>(length(vr)), static_cast<double>(rider.clearance()), static_cast<double>(n.y));
          trace.push_back(buf);
        }
      }
      static int printed = 0;
      st.takeoffs += takeoffs;
      if (takeoffs) ++st.windowsWithTakeoff;
      if (takeoffs && printed < 3 && !trace.empty()) {
        ++printed;
        std::printf("    %s frame %zu\n", f.path.c_str(), s);
        for (const std::string& t : trace) std::printf("%s\n", t.c_str());
      }
      // The recorded path over convex crests: the normal acceleration it takes to follow the terrain
      // (v^2 times the curvature along the path) against the part of gravity along the normal.
      double worst = 0.0;
      for (std::size_t k = s + 10; k + 10 <= s + kLen; ++k) {
        const Vec3 a = f.p[k - 10], b = f.p[k + 10];
        const Vec3 na = ground.normal(a.x, a.z), nb = ground.normal(b.x, b.z);
        const Vec3 ab = b - a;
        const float dist = length(ab);
        if (dist < 1.0f) continue;
        const float turn = dot(nb - na, ab * (1.0f / dist));  // > 0: the slope steepens (a crest)
        const float kappa = turn / dist;
        const float speed = dist / (20.0f * kDt);
        const float need = speed * speed * kappa;
        const float g = 9.81f * -ground.normal(f.p[k].x, f.p[k].z).y;
        worst = std::max(worst, static_cast<double>(need / g));
      }
      st.crestRatio.push_back(worst);
      if (worst > 1.0) ++st.crestWindows;
      if (worst > 1.0 && takeoffs) ++st.crestTakeoffs;
      if (worst <= 0.5 && takeoffs) ++st.flatTakeoffs;
      if (worst <= 0.5) ++st.flatWindows;
      ++st.windows;
      st.airTicks.push_back(air);
      st.maxGap.push_back(gap);
      st.endErr.push_back(length(rider.body().position() - f.p[s + kLen]));
      if (air > 5) ++st.launched;
    }
  }
  std::sort(st.airTicks.begin(), st.airTicks.end());
  std::sort(st.maxGap.begin(), st.maxGap.end());
  std::sort(st.endErr.begin(), st.endErr.end());
  std::printf("ground windows (1 s, recorded on the snow throughout, faster than 8 m/s): %d\n", st.windows);
  std::printf("  simulated airborne ticks: median %.0f p90 %.0f max %.0f; windows with more than 5: %d\n",
              percentile(st.airTicks, 0.5), percentile(st.airTicks, 0.9), st.airTicks.empty() ? 0.0 : st.airTicks.back(), st.launched);
  std::printf("  take-offs after 10 ticks on the snow (up for more than 5 ticks): %d in %d windows\n", st.takeoffs, st.windowsWithTakeoff);
  std::sort(st.crestRatio.begin(), st.crestRatio.end());
  std::printf("  recorded riders on the snow over crests needing v^2 kappa above g cos(slope): %d windows (ratio median %.2f p90 %.2f max %.1f)\n",
              st.crestWindows, percentile(st.crestRatio, 0.5), percentile(st.crestRatio, 0.9), st.crestRatio.back());
  std::printf("  simulated take-offs: in %d of the %d crest windows (ratio above 1), in %d of the %d gentle windows (ratio 0.5 or less)\n",
              st.crestTakeoffs, st.crestWindows, st.flatTakeoffs, st.flatWindows);
  std::printf("  highest simulated body above the recorded (over the terrain): median %.3f p90 %.3f max %.2f m\n",
              percentile(st.maxGap, 0.5), percentile(st.maxGap, 0.9), st.maxGap.empty() ? 0.0 : st.maxGap.back());
  std::printf("  position after 1 s: median %.3f p90 %.3f m\n", percentile(st.endErr, 0.5), percentile(st.endErr, 0.9));
  REQUIRE(st.windows >= 2500);
  // 1 s windows drift off the recorded line and over crests the recorded rider never rode, so these
  // take-offs overstate the difference (docs/physics.md, "Bumps"; the crest test below is the fair
  // comparison). These bounds only keep it from getting worse (123 take-offs when written).
  CHECK(st.takeoffs <= 140);
  CHECK(percentile(st.airTicks, 0.5) == 0.0);
}


namespace {

// The weight of animation slot s in a blend pose.
float slotWeight(const anim::BlendPose& p, int s) {
  const float a0 = (p.p0.seqA == s ? 1.0f - p.p0.w : 0.0f) + (p.p0.seqB == s ? p.p0.w : 0.0f);
  const float a1 = (p.p1.seqA == s ? 1.0f - p.p1.w : 0.0f) + (p.p1.seqB == s ? p.p1.w : 0.0f);
  return a0 * (1.0f - p.w) + a1 * p.w;
}

// A jump in the recorded animation: the push / ollie slots (5..10) or the start push (16).
bool jumpPose(const anim::BlendPose& p) {
  for (int s = 5; s <= 10; ++s)
    if (slotWeight(p, s) > 0.05f) return true;
  return slotWeight(p, 16) > 0.05f;
}

// v^2 kappa / (g cos(slope)) of a path at frame k (frames k - 10 .. k + 10): above 1 a free body
// leaves the snow there.
double crestRatio(const std::vector<Vec3>& path, std::size_t k, const Ground& ground) {
  const Vec3 a = path[k - 10], b = path[k + 10];
  const Vec3 na = ground.normal(a.x, a.z), nb = ground.normal(b.x, b.z);
  const Vec3 ab = b - a;
  const float dist = length(ab);
  if (dist < 1.0f) return 0.0;
  const float turn = dot(nb - na, ab * (1.0f / dist));  // > 0: the slope steepens (a crest)
  const float speed = dist / (20.0f * kDt);
  const float g = 9.81f * -ground.normal(path[k].x, path[k].z).y;
  return static_cast<double>(speed * speed * (turn / dist) / g);
}

}  // namespace

// The fair version of the test above: every crest a recorded rider rode over on the snow (with no jump
// in the animation), whether the recorded rider and the simulated one (started 0.3 s before it from the
// recorded state, recorded steering) leave the snow there. Windows of 1 s drift off the recorded line
// and over crests the recorded rider never rode; 0.6 s around one crest does not.
TEST_CASE("physics: take-offs over crests at the replays' rate [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  GenericPhysics gen;
  REQUIRE(loadGeneric(fs, gen));
  const std::vector<float> masses = shippedMasses(fs);
  const std::vector<ReplayFile> files = loadReplays(fs);
  std::map<std::string, level::Level> levels;
  const std::optional<PoseBoard> ghostBoard = loadPoseBoard(fs, replay::kGhostRider);
  const std::optional<PoseBoard> guideBoard = loadPoseBoard(fs, replay::kGuideRider);
  constexpr std::size_t kBefore = 30, kAfter = 30;
  struct Bin {
    double lo, hi;
    int crests = 0, recorded = 0, simulated = 0;
  };
  std::array<Bin, 4> bins{{{0.0, 0.5}, {1.0, 1.5}, {1.5, 2.5}, {2.5, 1e9}}};
  std::vector<double> lift;  // simulated minus recorded height over the terrain at the crest
  std::vector<double> recAir, simAir, recTop, simTop;  // both up: flight time (s) and highest point over the terrain
  for (const ReplayFile& f : files) {
    if (isHalfpipe(f) || isRamp(f)) continue;
    const std::optional<PoseBoard>& board = f.guide ? guideBoard : ghostBoard;
    if (!board) continue;
    const std::string course = f.ref.courseDir();
    if (!levels.count(course)) levels.emplace(course, level::loadLevel(fs, f.ref));
    const LevelGround ground(levels.at(course));
    PlayerPhysics player;
    player.mass = bestMass(f, masses, gen);
    std::size_t next = 0;
    for (std::size_t k = 200; k + kAfter + 11 < f.p.size(); ++k) {
      if (k < next) continue;
      const std::size_t s = k - kBefore;
      bool ok = true;
      for (std::size_t i = s - 10; i <= k && ok; ++i)
        ok = !f.airborne[i] && length(f.p[i] - f.p[i - 1]) < 1.0f && !jumpPose(f.pose[i]);
      if (!ok || length(velocityAt(f, k)) < 8.0f) continue;
      const double ratio = crestRatio(f.p, k, ground);
      Bin* bin = nullptr;
      for (Bin& b : bins)
        if (ratio >= b.lo && ratio < b.hi) bin = &b;
      if (!bin) continue;
      // The recorded rider: a flight of more than 5 ticks starting within kAfter ticks, no jump.
      bool recordedUp = false, jumped = false;
      double rAir = 0.0, rTop = 0.0;
      for (std::size_t i = k; i < k + kAfter && !recordedUp; ++i) {
        jumped = jumped || jumpPose(f.pose[i]);
        if (f.airborne[i] && !f.airborne[i - 1]) {
          std::size_t j = i;
          while (j < f.p.size() && f.airborne[j]) {
            rTop = std::max(rTop, static_cast<double>(ground.height(f.p[j].x, f.p[j].z) - f.p[j].y));
            ++j;
          }
          recordedUp = j - i > 5;
          rAir = static_cast<double>(j - i) * kDt;
        }
      }
      if (jumped) continue;
      next = k + 50;
      // The simulated rider from the recorded state, the board frame from the recorded poses moved so
      // that its deepest point is just inside the snow at the start, as on a rider that is riding.
      Mat3 r0;
      Vec3 p0;
      board->frame(f, s, r0, p0);
      double deepest = -1e9;
      for (const Vec3& kp : kBoardPoints) {
        const Vec3 q = r0 * kp + p0;
        const Vec3 w = f.r[s] * Vec3{kp.x, q.y, kp.z} + f.p[s];
        deepest = std::max(deepest, static_cast<double>(w.y - ground.height(w.x, w.z)));
      }
      const float shift = static_cast<float>(0.05 - deepest);
      RiderSettings settings;
      RiderPhysics rider(gen, player, BoardPhysics{}, settings);
      auto feed = [&](std::size_t i) {
        Mat3 rotation;
        Vec3 position;
        board->frame(f, i, rotation, position);
        position.y += shift;
        rider.setBoardFrame(rotation, position);
      };
      rider.reset(f.p[s], f.r[s], velocityAt(f, s), false);
      feed(s);
      bool simUp = false, landed = false;
      int flight = 0;
      double sAir = 0.0, sTop = 0.0;
      for (std::size_t i = s + 1; i <= k + 400 && i + 1 < f.p.size() && !landed; ++i) {
        if (i > k + kAfter && (!simUp || flight == 0)) break;
        feed(std::min(i - 1, k + kAfter));
        RiderInput in;
        in.canting = f.control[i - 1];
        in.steer = 2.0f * f.control[i - 1];
        in.squat = f.squat[i - 1] > 0.5f;
        rider.step(in, &ground);
        if (!rider.airborne() && simUp && flight > 0) {
          landed = true;
          sAir = static_cast<double>(flight) * kDt;
        }
        flight = rider.airborne() ? flight + 1 : 0;
        if (i >= k - 10 && i <= k + kAfter && flight > 5) simUp = true;
        if (simUp && flight > 0) {
          const Vec3 q = rider.body().position();
          sTop = std::max(sTop, static_cast<double>(ground.height(q.x, q.z) - q.y));
        }
        if (i == k) {
          const Vec3 p = rider.body().position();
          lift.push_back((ground.height(p.x, p.z) - p.y) - (ground.height(f.p[k].x, f.p[k].z) - f.p[k].y));
        }
      }
      ++bin->crests;
      if (recordedUp && simUp && landed) {
        recAir.push_back(rAir);
        simAir.push_back(sAir);
        recTop.push_back(rTop);
        simTop.push_back(sTop);
      }
      if (recordedUp) ++bin->recorded;
      if (simUp) ++bin->simulated;
    }
  }
  std::sort(lift.begin(), lift.end());
  std::printf("crests ridden on the snow (no jump; v^2 kappa / g cos(slope) at the crest), take-offs within 0.3 s:\n");
  for (const Bin& b : bins)
    std::printf("  ratio %.1f..%.1f: %4d crests, recorded %3d (%4.1f%%), simulated %3d (%4.1f%%)\n", b.lo, std::min(b.hi, 99.0),
                b.crests, b.recorded, 100.0 * b.recorded / std::max(b.crests, 1), b.simulated, 100.0 * b.simulated / std::max(b.crests, 1));
  std::printf("  simulated minus recorded height over the terrain at the crest: p10 %.3f median %.3f p90 %.3f m\n",
              percentile(lift, 0.1), percentile(lift, 0.5), percentile(lift, 0.9));
  std::sort(recAir.begin(), recAir.end());
  std::sort(simAir.begin(), simAir.end());
  std::sort(recTop.begin(), recTop.end());
  std::sort(simTop.begin(), simTop.end());
  std::printf("  both up (%zu): flight median %.2f / %.2f s (recorded / simulated), p90 %.2f / %.2f s; highest over the terrain median %.2f / %.2f m, p90 %.2f / %.2f m\n",
              recAir.size(), percentile(recAir, 0.5), percentile(simAir, 0.5), percentile(recAir, 0.9), percentile(simAir, 0.9),
              percentile(recTop, 0.5), percentile(simTop, 0.5), percentile(recTop, 0.9), percentile(simTop, 0.9));
  REQUIRE(bins[1].crests >= 100);
  // The game's riders leave the snow over most crests above 1 too (docs/physics.md, "Bumps"); ours did a
  // little more often when written: 62.1% against 53.5% (ratio 1..1.5), 16.7% against 12.8% (gentle),
  // flights 0.74 s against 0.68 s. These keep both directions honest: no more launching, no gluing.
  auto rate = [](int n, int of) { return 100.0 * n / std::max(of, 1); };
  CHECK(rate(bins[1].simulated, bins[1].crests) <= rate(bins[1].recorded, bins[1].crests) + 12.0);
  CHECK(rate(bins[1].simulated, bins[1].crests) >= rate(bins[1].recorded, bins[1].crests) - 15.0);
  CHECK(rate(bins[0].simulated, bins[0].crests) <= rate(bins[0].recorded, bins[0].crests) + 6.0);
  CHECK(rate(bins[2].simulated, bins[2].crests) >= 90.0);
  CHECK(recAir.size() >= 500);
  CHECK(std::abs(percentile(simAir, 0.5) - percentile(recAir, 0.5)) <= 0.15);
}
