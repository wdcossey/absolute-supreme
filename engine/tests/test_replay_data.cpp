// Replay loader over every shipped Replay_N.dat / Guide.dat (set SUPREME_GAME_DIR).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "anim/character.hpp"
#include "anim/pose.hpp"
#include "anim/rider.hpp"
#include "core/vfs.hpp"
#include "level/discovery.hpp"
#include "level/level.hpp"
#include "replay/replay.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::replay;

namespace {

bool finite(const Frame& f) {
  const float values[] = {f.pose.p0.uA, f.pose.p0.uB, f.pose.p0.w, f.pose.p1.uA, f.pose.p1.uB, f.pose.p1.w,
                          f.pose.w, f.position.x, f.position.y, f.position.z, f.legLeft, f.legRight, f.control};
  for (float v : values)
    if (!std::isfinite(v)) return false;
  for (float v : f.rotation.m)
    if (!std::isfinite(v)) return false;
  return true;
}

bool validPair(const anim::Pair& p) {
  auto unit = [](float v) { return v >= -1e-4f && v <= 1.0f + 1e-4f; };
  return p.seqA >= 0 && p.seqA < anim::kSlotCount && p.seqB >= 0 && p.seqB < anim::kSlotCount && unit(p.uA) &&
         unit(p.uB) && unit(p.w);
}

float orthoError(const anim::Mat3& m) {
  const anim::Mat3 p = m * anim::transpose(m);
  float e = 0.0f;
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) e = std::max(e, std::fabs(p(r, c) - (r == c ? 1.0f : 0.0f)));
  return e;
}

// q-quantile of an already sorted vector (no copies: GCC 15 warns falsely on vector copies here).
double percentile(const std::vector<double>& sorted, double q) {
  if (sorted.empty()) return std::nan("");
  return sorted[static_cast<std::size_t>(q * static_cast<double>(sorted.size() - 1))];
}

struct Course {
  level::LevelRef ref;  // its first weather variant
  CourseReplays files;
};

std::vector<Course> coursesWithReplays(const GameFs& fs) {
  std::map<std::string, Course> courses;
  for (const level::LevelRef& ref : level::findLevels(fs)) {
    const std::string dir = ref.courseDir();
    if (courses.count(dir)) continue;
    Course c{ref, findReplays(fs, dir)};
    if (c.files.any()) courses.emplace(dir, c);
  }
  std::vector<Course> out;
  for (auto& [dir, c] : courses) out.push_back(c);
  return out;
}

}  // namespace

TEST_CASE("replay: every shipped replay and guide file loads and holds together [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  const std::vector<Course> courses = coursesWithReplays(fs);
  CHECK(courses.size() == 16);  // 9 race courses (ghosts and guide), 6 halfpipe / ramp and PRACTICE (guide only)
  int files = 0, guides = 0;
  std::size_t frames = 0;
  for (const Course& course : courses) {
    std::vector<std::string> paths;
    for (const std::string& p : course.files.replays)
      if (!p.empty()) paths.push_back(p);
    if (!course.files.guide.empty()) {
      paths.push_back(course.files.guide);
      ++guides;
    }
    const level::Level level = level::loadLevel(fs, course.ref);
    const level::Terrain& t = level.terrain;
    for (const std::string& path : paths) {
      const auto bytes = fs.readBytes(path);
      REQUIRE(bytes.has_value());
      Replay r;
      try {
        r = parse(*bytes);
      } catch (const std::exception& e) {
        test::reportFailure(__FILE__, __LINE__, path + ": " + e.what());
        continue;
      }
      ++files;
      frames += r.frames.size();
      // Size: header, name, checkpoints, the counted frames and exactly one more, all zero.
      const std::size_t head = kHeaderSize + r.name.size() + 1 + 4 * r.checkpoints.size();
      CHECK(bytes->size() == head + kFrameSize * (r.frames.size() + 1));
      CHECK(r.extraFrames == 1);
      CHECK(r.trailingBytes == 0);
      // That extra record is stale memory from the recorder, but always with a zero position (the end
      // marker playback stops at).
      CHECK(decodeFrame(std::span<const std::uint8_t>(*bytes).last(kFrameSize)).empty());
      CHECK(!r.name.empty());
      CHECK(r.playableFrames() == r.frames.size());
      CHECK(r.frames.size() > 1000);
      // Checkpoints: increasing ticks inside the recording (race: start, split, finish).
      CHECK(!r.checkpoints.empty());
      CHECK(std::is_sorted(r.checkpoints.begin(), r.checkpoints.end()));
      CHECK(r.checkpoints.front() > 0);
      CHECK(static_cast<std::size_t>(r.checkpoints.back()) < r.frames.size());

      std::vector<double> ground, air;
      float maxStep = 0.0f, maxOrtho = 0.0f;
      int bad = 0, outside = 0, badPose = 0, jumps = 0;
      for (std::size_t i = 0; i < r.frames.size(); ++i) {
        const Frame& f = r.frames[i];
        if (!finite(f)) ++bad;
        if (!validPair(f.pose.p0) || !validPair(f.pose.p1) || f.pose.w < -1e-4f || f.pose.w > 1.0001f) ++badPose;
        maxOrtho = std::max(maxOrtho, orthoError(f.rotation));
        if (i > 0) {
          const float step = anim::length(f.position - r.frames[i - 1].position);
          maxStep = std::max(maxStep, step);
          if (step > 1.0f) ++jumps;  // > 100 units/s: [I] the rider was put back on the track
        }
        if (f.position.x < 0 || f.position.z < 0 || f.position.x > t.worldSizeX() || f.position.z > t.worldSizeZ()) ++outside;
        const double h = t.sample(f.position.x, f.position.z) - f.position.y;  // Y down: > 0 above the snow
        (f.airborne ? air : ground).push_back(h);
      }
      CHECK(bad == 0);
      CHECK(badPose == 0);
      CHECK(outside == 0);
      CHECK(maxOrtho < 1e-3f);
      // Riding never exceeds about 50 units/s (0.5 per tick); a few runs were reset onto the track
      // after leaving it (a single jump of up to about 50 units).
      CHECK(jumps <= 3);
      std::sort(ground.begin(), ground.end());
      std::sort(air.begin(), air.end());
      const double g05 = percentile(ground, 0.05), g50 = percentile(ground, 0.5), g95 = percentile(ground, 0.95);
      const double a50 = percentile(air, 0.5), a99 = percentile(air, 0.99), lowest = percentile(ground, 0.0);
      std::printf("  %-55s %-11s %6zu frames %7.2f s, cp %zu, pelvis above snow: ground p5 %.2f p50 %.2f p95 %.2f min %.2f, air p50 %.2f p99 %.2f, step %.3f (%d resets)\n",
                  path.c_str(), r.name.c_str(), r.frames.size(), r.duration(), r.checkpoints.size(), g05, g50, g95, lowest,
                  a50, a99, static_cast<double>(maxStep), jumps);
      // On the snow (not airborne) the pelvis rides 0.3 to 1 unit above our terrain.
      CHECK(g50 > 0.3 && g50 < 1.0);
      CHECK(g95 < 1.5);
      // Known deviation: after the landing, Alpine's ramp guide rides on a flat at y = 144.5, about
      // 32 units below our terrain (which is flat at 112.8 there). The ground there is not what our
      // level loader builds (open question), so only the lower bound is skipped for that file.
      const bool alpineRamp = path.find("Alpine/RAMP") != std::string::npos;
      if (!alpineRamp) CHECK(g05 > 0.2 && lowest > -0.6);
      else CHECK(lowest > -33.0);
    }
  }
  std::printf("  %d replay files (%d guides), %zu frames\n", files, guides, frames);
  CHECK(files == 61);
  CHECK(guides == 16);
}

TEST_CASE("replay: recorded poses evaluate on the riders the game uses [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  anim::CharacterLoader loader(fs);
  for (std::string_view riderName : {kGhostRider, kGuideRider}) {
    const int index = loader.find(riderName);
    REQUIRE(index >= 0);
    const anim::Character ch = loader.load(static_cast<std::size_t>(index));
    const anim::RiderAnimations& anims = *ch.animations;
    const CourseReplays files = findReplays(fs, "Data/Levels/Alpine/Tracks/Easy");
    const std::string& path = riderName == kGuideRider ? files.guide : files.replays[0];
    REQUIRE(!path.empty());
    const Replay r = parse(*fs.readBytes(path));
    int checked = 0;
    for (double tick = 0; tick < static_cast<double>(r.playableFrames()); tick += 97.3) {
      const Sample s = sample(r, tick);
      anim::LocalPose local;
      evaluatePose(s, anims.slots, local);
      anim::WorldPose world = anim::worldPose(anims.skeleton, local, true);
      if (flipped(s)) anim::flipOutput(world, 2);
      bool ok = world.size() == anims.skeleton.size();
      for (const anim::Transform& w : world)
        ok = ok && std::isfinite(w.translation.x) && std::isfinite(w.translation.y) && std::isfinite(w.translation.z);
      CHECK(ok);
      // The pelvis is the model origin; the board stays within reach of it (model units are cm).
      const model::Affine board = ch.boardTransform(world, flipped(s));
      CHECK(model::length(board.t) < 2.5f);
      ++checked;
    }
    CHECK(checked > 100);
  }
}
