// The fall recovery against the shipped replays (set SUPREME_GAME_DIR): a replay shows a fall's
// reset as a jump of the recorded position; the tracker run over the recorded path must predict it.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "core/strings.hpp"
#include "model/objects.hpp"
#include "physics/recovery.hpp"
#include "physics_replays.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::physics;
using namespace supreme::physics::replays;

TEST_CASE("recovery: fall resets in the replays land on the tracked safety-spline point [data]") {
  REQUIRE_GAME_DIR();
  GameFs fs(test::gameDir());
  const model::ObjectClasses classes = model::ObjectClasses::load(fs);
  float margin = 0.0f;
  if (const config::Segment* c = classes.segment("Safety_Spline_Class")) margin = static_cast<float>(c->number("scale")) * 0.5f;
  CHECK_NEAR(margin, 75.0, 1e-6);
  std::vector<double> posErr, dirErr;
  int resets = 0, noPoint = 0;
  std::string lastCourse;
  std::optional<level::Level> level;
  std::optional<SafetySplines> splines;
  for (const ReplayFile& f : loadReplays(fs)) {
    if (f.ref.courseDir() != lastCourse) {
      lastCourse = f.ref.courseDir();
      level = level::loadLevel(fs, f.ref);
      splines.emplace(level->objects.fences, margin);
    }
    RecoveryTracker tracker(&*splines);
    tracker.reset();
    for (std::size_t i = 1; i < f.p.size(); ++i) {
      const Vec3 d = f.p[i] - f.p[i - 1];
      const bool jump = std::sqrt(d.x * d.x + d.z * d.z) > 2.0f;
      if (jump && i > 1) {
        ++resets;
        const auto pt = tracker.point();
        if (!pt) {
          ++noPoint;
        } else {
          const float ex = pt->position.x - f.p[i].x, ez = pt->position.z - f.p[i].z;
          posErr.push_back(std::sqrt(ex * ex + ez * ez));
          // the body's forward column against the spline direction
          // the body's forward column against the spline direction, negated for a switch (mirrored) stance:
          // the game negates the direction when the request's flag +0x39 is set, which is the replay's
          // flipped pose
          const float sign = f.pose[i].flipped ? -1.0f : 1.0f;
          const Vec3 fwd{f.r[i].m[2] * sign, 0.0f, f.r[i].m[8] * sign};
          const float lf = std::sqrt(fwd.x * fwd.x + fwd.z * fwd.z);
          if (lf > 0.1f) {
            const float c = (fwd.x * pt->direction.x + fwd.z * pt->direction.z) / lf;
            dirErr.push_back(std::acos(std::clamp(c, -1.0f, 1.0f)) * 57.29578);
          }
          std::printf("    %s frame %zu (flipped %d/%d): jump %.1f m, tracked point off by %.2f m, heading %.1f deg\n", f.path.c_str(), i, f.pose[i - 1].flipped ? 1 : 0, f.pose[i].flipped ? 1 : 0,
                      static_cast<double>(std::sqrt(d.x * d.x + d.z * d.z)), posErr.back(), dirErr.empty() ? -1.0 : dirErr.back());
        }
      }
      tracker.update(f.p[i]);
    }
  }
  std::sort(posErr.begin(), posErr.end());
  std::sort(dirErr.begin(), dirErr.end());
  std::printf("recovery: %d resets in the replays, %d without a tracked point; position error median %.2f p90 %.2f max %.2f m; heading median %.1f p90 %.1f deg\n",
              resets, noPoint, percentile(posErr, 0.5), percentile(posErr, 0.9), posErr.empty() ? 0.0 : posErr.back(),
              percentile(dirErr, 0.5), percentile(dirErr, 0.9));
  CHECK(resets == 13);
  CHECK(noPoint == 0);
  CHECK(!posErr.empty() && posErr.back() < 0.05);
  CHECK(!dirErr.empty() && dirErr.back() < 10.0);
}
