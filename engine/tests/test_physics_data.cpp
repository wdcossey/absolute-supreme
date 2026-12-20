// Rider physics against the shipped replays (set SUPREME_GAME_DIR). Prints the validation report quoted in
// engine/docs/physics.md.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/vfs.hpp"
#include "level/discovery.hpp"
#include "level/level.hpp"
#include "physics/rider.hpp"
#include "physics/tuning.hpp"
#include "replay/replay.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::physics;

namespace {

// q-quantile of an already sorted vector (taken by reference: GCC 15 warns falsely on copies here).
double percentile(const std::vector<double>& sorted, double q) {
  if (sorted.empty()) return std::nan("");
  return sorted[static_cast<std::size_t>(q * static_cast<double>(sorted.size() - 1))];
}

struct Stats {
  std::vector<double> perTick, atEnd;
  void sort() {
    std::sort(perTick.begin(), perTick.end());
    std::sort(atEnd.begin(), atEnd.end());
  }
};

void report(const char* label, Stats& s) {
  s.sort();
  std::printf("  %-9s %5zu segments  per tick: median %.4f p95 %.3f m  end: median %.4f p75 %.4f p90 %.3f p95 %.3f max %.2f m\n",
              label, s.atEnd.size(), percentile(s.perTick, 0.5), percentile(s.perTick, 0.95), percentile(s.atEnd, 0.5),
              percentile(s.atEnd, 0.75), percentile(s.atEnd, 0.9), percentile(s.atEnd, 0.95),
              s.atEnd.empty() ? 0.0 : s.atEnd.back());
}

struct ReplayFile {
  level::LevelRef ref;  // first weather variant of the course
  std::string path;
  std::vector<Vec3> p;          // recorded positions
  std::vector<Mat3> r;          // recorded rotations
  std::vector<float> control;   // recorded control (canting) value
  std::vector<char> airborne;
  std::vector<float> squat;     // blend weight towards the canting_squat pose (pose.w on the ground)
};

std::vector<ReplayFile> loadReplays(const GameFs& fs) {
  std::map<std::string, level::LevelRef> courses;
  for (const level::LevelRef& ref : level::findLevels(fs)) courses.emplace(ref.courseDir(), ref);
  std::vector<ReplayFile> out;
  for (const auto& [dir, ref] : courses) {
    const replay::CourseReplays files = replay::findReplays(fs, dir);
    std::vector<std::string> paths(files.replays.begin(), files.replays.end());
    paths.push_back(files.guide);
    for (const std::string& path : paths) {
      if (path.empty()) continue;
      const auto bytes = fs.readBytes(path);
      if (!bytes) continue;
      const replay::Replay rep = replay::parse(*bytes);
      ReplayFile f{ref, path, {}, {}, {}, {}, {}};
      for (const replay::Frame& fr : rep.frames) {
        f.p.push_back(fr.position);
        f.r.push_back(fr.rotation);
        f.control.push_back(fr.control);
        f.airborne.push_back(fr.airborne ? 1 : 0);
        f.squat.push_back(fr.pose.p1.seqA == 4 ? fr.pose.w : 0.0f);
      }
      out.push_back(std::move(f));
    }
  }
  return out;
}

bool isHalfpipe(const ReplayFile& f) { return f.ref.type.size() == 8 && (f.ref.type[0] == 'H' || f.ref.type[0] == 'h'); }
bool isRamp(const ReplayFile& f) { return f.ref.type.size() == 4 && (f.ref.type[0] == 'R' || f.ref.type[0] == 'r'); }

constexpr float kDt = kTickSeconds;
Vec3 velocityAt(const ReplayFile& f, std::size_t i) { return (f.p[i] - f.p[i - 1]) * (1.0f / kDt); }

// A flight to simulate: frames [start, end], start = take-off + kSkip.
struct Flight {
  std::size_t start, end;
};

// Ticks skipped after take-off: the jump push (jump_move_time_len 0.04 s = 4 ticks of position shift) and
// the contact blend still act there.
constexpr std::size_t kSkip = 6;

// Airborne runs of at least 10 frames (not from frame 0: replays start with a hold before the race), cut
// short where the recorded path stops being free flight: an acceleration more than 25 m/s^2 off gravity
// plus drag means a collision, a fall or the halfpipe wall.
std::vector<Flight> flights(const ReplayFile& f, float mass, float drag) {
  std::vector<Flight> out;
  const std::size_t n = f.p.size();
  for (std::size_t i = 0; i < n;) {
    if (!f.airborne[i]) {
      ++i;
      continue;
    }
    std::size_t j = i;
    while (j < n && f.airborne[j]) ++j;
    const std::size_t a = i, b = j;
    i = j;
    if (a == 0 || b - a < 10 || a + kSkip + 5 > b - 1) continue;
    const std::size_t s = a + kSkip;
    std::size_t e = b - 1;
    bool teleport = false;
    for (std::size_t k = s; k <= e; ++k) {
      const Vec3 d = f.p[k] - f.p[k - 1];
      if (std::fabs(d.x) > 1.0f || std::fabs(d.y) > 1.0f || std::fabs(d.z) > 1.0f) teleport = true;
    }
    if (teleport) continue;
    for (std::size_t k = s + 1; k < e; ++k) {
      const Vec3 v0 = velocityAt(f, k), v1 = velocityAt(f, k + 1);
      const Vec3 free = v0 * (-drag / mass) + Vec3{0.0f, kGravity, 0.0f};
      if (length((v1 - v0) * (1.0f / kDt) - free) > 25.0f) {
        e = k;
        break;
      }
    }
    if (e >= s + 5) out.push_back({s, e});
  }
  return out;
}

// Simulates a flight from its recorded take-off state; errors per tick (frames start+1 .. end).
std::vector<double> simulateFlight(const ReplayFile& f, const Flight& fl, const GenericPhysics& gen, float mass) {
  PlayerPhysics player;
  player.mass = mass;
  RiderSettings settings;
  settings.halfpipe = isHalfpipe(f);
  RiderPhysics rider(gen, player, BoardPhysics{}, settings);
  rider.reset(f.p[fl.start], f.r[fl.start], velocityAt(f, fl.start), true);
  std::vector<double> err;
  for (std::size_t k = fl.start + 1; k <= fl.end; ++k) {
    rider.step({}, nullptr);
    err.push_back(length(rider.body().position() - f.p[k]));
  }
  return err;
}

double median(std::vector<double>& v) {
  std::sort(v.begin(), v.end());
  return percentile(v, 0.5);
}

// The rider's mass is not in the replay. Every shipped plrcnf.txt says 50, 55 or 60; each replay fits one
// of them clearly (millimetres against centimetres), so pick the best by the median landing error.
float bestMass(const ReplayFile& f, const std::vector<float>& masses, const GenericPhysics& gen) {
  float best = masses.empty() ? 70.0f : masses.front();
  double bestErr = 1e30;
  for (float m : masses) {
    std::vector<double> ends;
    for (const Flight& fl : flights(f, m, gen.air_fluid_friction_coeff)) ends.push_back(simulateFlight(f, fl, gen, m).back());
    if (ends.empty()) continue;
    const double e = median(ends);
    if (e < bestErr) {
      bestErr = e;
      best = m;
    }
  }
  return best;
}

std::vector<float> shippedMasses(const GameFs& fs) {
  std::vector<float> masses;
  for (const std::string& dir : fs.list("data/characters")) {
    PlayerPhysics p;
    if (!loadPlayer(fs, GameFs::join(GameFs::join("data/characters", dir), "plrcnf.txt"), p)) continue;
    if (std::find(masses.begin(), masses.end(), p.mass) == masses.end()) masses.push_back(p.mass);
  }
  std::sort(masses.begin(), masses.end());
  return masses;
}

}  // namespace

TEST_CASE("physics: flights from take-off to landing follow the replays [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  GenericPhysics gen;
  REQUIRE(loadGeneric(fs, gen));
  const std::vector<float> masses = shippedMasses(fs);
  REQUIRE(!masses.empty());
  const std::vector<ReplayFile> files = loadReplays(fs);
  REQUIRE(files.size() >= 50);

  Stats tracks, halfpipe, ramp;
  std::size_t total = 0;
  for (const ReplayFile& f : files) {
    const float m = bestMass(f, masses, gen);
    Stats& s = isHalfpipe(f) ? halfpipe : (isRamp(f) ? ramp : tracks);
    for (const Flight& fl : flights(f, m, gen.air_fluid_friction_coeff)) {
      const std::vector<double> err = simulateFlight(f, fl, gen, m);
      s.perTick.insert(s.perTick.end(), err.begin(), err.end());
      s.atEnd.push_back(err.back());
      ++total;
    }
  }
  std::printf("physics flight validation (%zu replays, %zu flights, masses from the shipped plrcnf.txt):\n", files.size(),
              total);
  report("Tracks", tracks);
  report("HALFPIPE", halfpipe);
  report("RAMP", ramp);

  REQUIRE(tracks.atEnd.size() >= 1000);
  // Gravity, drag and the reference-speed pull reproduce track flights to millimetres. The tail is mid-air
  // trick input (no pull while spinning), collisions the cut misses and falls.
  CHECK(percentile(tracks.atEnd, 0.5) < 0.01);
  CHECK(percentile(tracks.atEnd, 0.75) < 0.02);
  CHECK(percentile(tracks.atEnd, 0.9) < 0.05);
  CHECK(percentile(tracks.perTick, 0.5) < 0.005);
}

TEST_CASE("physics: straight runs on the snow follow the replays [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  GenericPhysics gen;
  REQUIRE(loadGeneric(fs, gen));
  const std::vector<float> masses = shippedMasses(fs);
  const std::vector<ReplayFile> files = loadReplays(fs);

  constexpr std::size_t kLen = 100;  // 1 s
  constexpr std::size_t kPerFile = 6;
  Stats pos, freeFall;
  std::vector<double> speedErr, speedChange;
  double signedErr = 0.0;
  std::map<std::string, level::Level> levels;
  for (const ReplayFile& f : files) {
    if (isHalfpipe(f) || isRamp(f)) continue;
    const std::string course = f.ref.courseDir();
    if (!levels.count(course)) levels.emplace(course, level::loadLevel(fs, f.ref));
    const level::Level& lvl = levels.at(course);
    const LevelGround ground(lvl);
    const float m = bestMass(f, masses, gen);
    PlayerPhysics player;
    player.mass = m;
    std::size_t taken = 0;
    // Windows of kLen ground ticks, not near the start, with the board flat (|control| < 0.02), a steady
    // heading (< 2 degrees of turn) and no jolts.
    for (std::size_t s = 200; s + kLen + 1 < f.p.size() && taken < kPerFile; s += 10) {
      bool ok = true;
      for (std::size_t k = s - 20; k <= s + kLen && ok; ++k)
        ok = !f.airborne[k] && std::fabs(f.control[k]) < 0.02f && length(f.p[k] - f.p[k - 1]) < 1.0f;
      if (!ok) continue;
      const Vec3 h0{f.r[s].m[2], f.r[s].m[5], f.r[s].m[8]}, h1{f.r[s + kLen].m[2], f.r[s + kLen].m[5], f.r[s + kLen].m[8]};
      if (dot(h0, h1) < std::cos(2.0f * 3.14159265f / 180.0f)) continue;
      const float speed0 = length(velocityAt(f, s));
      if (speed0 < 5.0f) continue;

      RiderSettings settings;
      settings.rideHeight = ground.height(f.p[s].x, f.p[s].z) - f.p[s].y;
      if (settings.rideHeight < 0.2f || settings.rideHeight > 1.5f) continue;
      RiderPhysics rider(gen, player, BoardPhysics{}, settings);
      rider.reset(f.p[s], f.r[s], velocityAt(f, s), false);
      for (std::size_t k = s + 1; k <= s + kLen; ++k) {
        RiderInput in;
        in.canting = f.control[k - 1];
        // The crouch flag is not recorded; the pose's blend towards canting_squat shows it.
        in.squat = f.squat[k - 1] > 0.5f;
        // Rotation is not simulated yet: the board axis comes from the recording.
        rider.body().setRotation(f.r[k - 1]);
        rider.step(in, &ground);
        const double e = length(rider.body().position() - f.p[k]);
        pos.perTick.push_back(e);
      }
      pos.atEnd.push_back(length(rider.body().position() - f.p[s + kLen]));
      const float speed1 = length(velocityAt(f, s + kLen));
      speedErr.push_back(std::fabs(length(rider.body().velocity()) - speed1));
      signedErr += length(rider.body().velocity()) - speed1;
      speedChange.push_back(std::fabs(speed1 - speed0));
      ++taken;
      s += kLen;
    }
  }
  std::sort(speedErr.begin(), speedErr.end());
  std::sort(speedChange.begin(), speedChange.end());
  std::printf("physics ground validation (straight 1 s runs on the Tracks courses):\n");
  report("ground", pos);
  std::printf("  speed after 1 s: error median %.3f p90 %.3f m/s (recorded speed change median %.3f m/s)\n",
              percentile(speedErr, 0.5), percentile(speedErr, 0.9), percentile(speedChange, 0.5));
  REQUIRE(!pos.atEnd.empty());
  std::printf("  mean signed speed error %+.3f m/s (simulated minus recorded)\n",
              signedErr / static_cast<double>(pos.atEnd.size()));
  REQUIRE(pos.atEnd.size() >= 50);
  // Without steering, jumps or the real board contact this is a loose check: the forces explain most of
  // the recorded speed change (median 1.3 m/s over 1 s), not all of it.
  CHECK(percentile(pos.atEnd, 0.5) < 0.3);
  CHECK(percentile(speedErr, 0.5) < 0.4);
  CHECK(percentile(speedErr, 0.5) < 0.5 * percentile(speedChange, 0.5));
}

TEST_CASE("physics: the Alpine ramp's run-out plateau is newer than its guide and objects [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  auto lower = [](std::string s) {
    for (char& c : s) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return s;
  };
  std::optional<level::LevelRef> ramp;
  for (const level::LevelRef& ref : level::findLevels(fs))
    if (lower(ref.env) == "alpine" && lower(ref.type) == "ramp" && lower(ref.difficulty) == "easy") {
      ramp = ref;
      break;
    }
  REQUIRE(ramp.has_value());
  const level::Level lvl = level::loadLevel(fs, *ramp);
  const level::Terrain& t = lvl.terrain;

  // The kicker height map is clipped: one value is its maximum (the lowest ground, Y down) over a large
  // area; after the (small) delta map is subtracted that area is flat to within half a metre.
  float top = -1e30f;
  for (int z = 0; z < t.height(); ++z)
    for (int x = 0; x < t.width(); ++x) top = std::max(top, t.vertexHeight(x, z));
  int atTop = 0;
  for (int z = 0; z < t.height(); ++z)
    for (int x = 0; x < t.width(); ++x) atTop += t.vertexHeight(x, z) >= top - 0.5f ? 1 : 0;

  // The guide rides on in the run-out ~30 m below that plateau (ghosts have no physics).
  const replay::CourseReplays files = replay::findReplays(fs, ramp->courseDir());
  REQUIRE(!files.guide.empty());
  const replay::Replay guide = replay::parse(*fs.readBytes(files.guide));
  std::vector<double> below;
  for (std::size_t i = 1800; i < guide.playableFrames(); ++i) {
    const Vec3 p = guide.frames[i].position;
    below.push_back(p.y - t.sample(p.x, p.z));
  }
  std::sort(below.begin(), below.end());

  // Objects standing on the plateau were placed on an older, deeper run-out: their stale editor y is
  // 10+ m below the ground the game snaps them to; elsewhere the two agree within a few metres.
  int onPlateau = 0, staleOnPlateau = 0;
  for (const level::PlacedObject& o : lvl.objects.objects) {
    if (t.sample(o.loc.x, o.loc.z) < top - 0.5) continue;
    ++onPlateau;
    if (o.loc.y - o.position.y > 10.0f) ++staleOnPlateau;
  }
  std::printf("Alpine ramp: plateau at y %.2f over %d of %d grid cells; guide after frame 1800 is %.1f m (median) "
              "below it; %d of %d plateau objects have a stale y 10+ m lower\n",
              top, atTop, t.width() * t.height(), percentile(below, 0.5), staleOnPlateau, onPlateau);
  CHECK(atTop > 5000);
  CHECK(percentile(below, 0.5) > 20.0);
  CHECK(onPlateau > 0);
  CHECK(staleOnPlateau == onPlateau);
}
