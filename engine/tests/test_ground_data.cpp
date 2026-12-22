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
  // Not solved (docs/physics.md, "Bumps"): the game's riders stay on the snow over crests a free body
  // leaves; ours leave some. These bounds only keep it from getting worse (123 take-offs when written).
  CHECK(st.takeoffs <= 140);
  CHECK(percentile(st.airTicks, 0.5) == 0.0);
}
