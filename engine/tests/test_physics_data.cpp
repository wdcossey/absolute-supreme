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

#include "anim/character.hpp"
#include "anim/leg_ik.hpp"
#include "anim/morph.hpp"
#include "anim/pose.hpp"
#include "core/vfs.hpp"
#include "level/discovery.hpp"
#include "level/level.hpp"
#include "physics/body.hpp"
#include "physics/rider.hpp"
#include "physics/tuning.hpp"
#include "physics_replays.hpp"
#include "replay/replay.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::physics;

using namespace supreme::physics::replays;

TEST_CASE("physics: flights from take-off to landing follow the replays [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  GenericPhysics gen;
  REQUIRE(loadGeneric(fs, gen));
  const std::vector<float> masses = shippedMasses(fs);
  REQUIRE(!masses.empty());
  const std::vector<ReplayFile> files = loadReplays(fs);
  REQUIRE(files.size() >= 50);

  Stats tracks, halfpipe, ramp, pipeFree, pipePlanes;
  std::size_t total = 0;
  std::size_t fixplanePoints = 0;
  for (const ReplayFile& f : files) {
    const float m = bestMass(f, masses, gen);
    if (isHalfpipe(f)) {
      // The halfpipe's fixplanes (Fixplane_Point objects); its flights are mostly not free, so here
      // they are cut only at teleports, and run with and without the planes.
      const level::Level lvl = level::loadLevel(fs, f.ref);
      std::vector<Vec3> points;
      for (std::size_t i : lvl.objects.ofType("Fixplane_Point")) {
        const level::Vec3 p = lvl.objects.objects[i].position;
        points.push_back({p.x, p.y, p.z});
      }
      fixplanePoints += points.size();
      for (const Flight& fl : flights(f, m, gen.air_fluid_friction_coeff, 1e9f)) {
        const std::vector<double> a = simulateFlight(f, fl, gen, m);
        const std::vector<double> b = simulateFlight(f, fl, gen, m, &points);
        pipeFree.perTick.insert(pipeFree.perTick.end(), a.begin(), a.end());
        pipeFree.atEnd.push_back(a.back());
        pipePlanes.perTick.insert(pipePlanes.perTick.end(), b.begin(), b.end());
        pipePlanes.atEnd.push_back(b.back());
      }
    }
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
  std::printf("halfpipe flights cut only at teleports (%zu fixplane points over the halfpipe levels):\n", fixplanePoints);
  report("no planes", pipeFree);
  report("planes", pipePlanes);

  REQUIRE(tracks.atEnd.size() >= 1000);
  // Gravity, drag and the reference-speed pull reproduce track flights to millimetres. The tail is mid-air
  // trick input (no pull while spinning), collisions the cut misses and falls.
  CHECK(percentile(tracks.atEnd, 0.5) < 0.01);
  CHECK(percentile(tracks.atEnd, 0.75) < 0.02);
  CHECK(percentile(tracks.atEnd, 0.9) < 0.05);
  CHECK(percentile(tracks.perTick, 0.5) < 0.005);
  // The fixplane spring explains much of the halfpipe airs (the rotation helper FUN_10080bb0 and the
  // walls are not modelled).
  if (!pipePlanes.atEnd.empty()) {
    CHECK(percentile(pipePlanes.atEnd, 0.5) < 0.5 * percentile(pipeFree.atEnd, 0.5));
    CHECK(percentile(pipePlanes.perTick, 0.5) < 0.5 * percentile(pipeFree.perTick, 0.5));
  }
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
  std::vector<double> speedErr, speedChange, headingErr;
  double signedErr = 0.0;
  std::map<std::string, level::Level> levels;
  const std::optional<PoseBoard> ghostBoard = loadPoseBoard(fs, replay::kGhostRider);
  const std::optional<PoseBoard> guideBoard = loadPoseBoard(fs, replay::kGuideRider);
  for (const ReplayFile& f : files) {
    if (isHalfpipe(f) || isRamp(f)) continue;
    const std::optional<PoseBoard>& board = f.guide ? guideBoard : ghostBoard;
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
      // The board points follow the recorded pose (blend, leg IK, mirror, board from the feet), as the
      // game feeds them from its own pose each tick; without the rider files the default frame
      // (rideHeight) stands in.
      auto feedBoard = [&](std::size_t i) {
        if (!board) return;
        Mat3 rotation;
        Vec3 position;
        board->frame(f, i, rotation, position);
        rider.setBoardFrame(rotation, position);
      };
      rider.reset(f.p[s], f.r[s], velocityAt(f, s), false);
      feedBoard(s);
      for (std::size_t k = s + 1; k <= s + kLen; ++k) {
        feedBoard(k - 1);
        RiderInput in;
        // The recorded control is the controller's canting value, half the steering input.
        in.canting = f.control[k - 1];
        in.steer = 2.0f * f.control[k - 1];
        // The crouch flag is not recorded; the pose's blend towards canting_squat shows it.
        in.squat = f.squat[k - 1] > 0.5f;
        rider.step(in, &ground);
        pos.perTick.push_back(length(rider.body().position() - f.p[k]));
      }
      pos.atEnd.push_back(length(rider.body().position() - f.p[s + kLen]));
      const Mat3& sim = rider.body().rotation();
      const Mat3& rec = f.r[s + kLen];
      const float cosHeading = sim.m[2] * rec.m[2] + sim.m[5] * rec.m[5] + sim.m[8] * rec.m[8];
      headingErr.push_back(std::acos(std::clamp(cosHeading, -1.0f, 1.0f)) * 180.0 / 3.14159265);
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
  std::sort(headingErr.begin(), headingErr.end());
  std::printf("physics ground validation (straight 1 s runs on the Tracks courses):\n");
  report("ground", pos);
  std::printf("  speed after 1 s: error median %.3f p90 %.3f m/s (recorded speed change median %.3f m/s)\n",
              percentile(speedErr, 0.5), percentile(speedErr, 0.9), percentile(speedChange, 0.5));
  REQUIRE(!pos.atEnd.empty());
  std::printf("  mean signed speed error %+.3f m/s (simulated minus recorded)\n",
              signedErr / static_cast<double>(pos.atEnd.size()));
  std::printf("  heading after 1 s (simulated rotation): error median %.2f p90 %.2f max %.1f degrees; board from %s\n",
              percentile(headingErr, 0.5), percentile(headingErr, 0.9), headingErr.back(),
              ghostBoard ? "the recorded pose" : "the default frame");
  REQUIRE(pos.atEnd.size() >= 50);
  // The rotation runs free (contact pose, steering torque) from the first frame; the forces explain most
  // of the recorded speed change (median 1.3 m/s over 1 s), not all of it.
  CHECK(percentile(pos.atEnd, 0.5) < 0.3);
  CHECK(percentile(speedErr, 0.5) < 0.4);
  CHECK(percentile(speedErr, 0.5) < 0.5 * percentile(speedChange, 0.5));
}

namespace {

// Angle between two rotations, degrees.
double angleBetween(const Mat3& a, const Mat3& b) {
  double tr = 0.0;
  for (int i = 0; i < 9; ++i) tr += static_cast<double>(a.m[i]) * b.m[i];  // trace(a^T b)
  return std::acos(std::clamp((tr - 1.0) * 0.5, -1.0, 1.0)) * 180.0 / 3.14159265358979;
}

// The angular velocity that turns frame i into frame i + 1 with the game's integrator
// (R' = R + dt [w]x R): [w]x = (R' - R) / dt * R^T.
Vec3 angularVelocityAt(const ReplayFile& f, std::size_t i) {
  Mat3 d;
  for (int k = 0; k < 9; ++k) d.m[k] = (f.r[i + 1].m[k] - f.r[i].m[k]) / kDt;
  const Mat3 w = d * anim::transpose(f.r[i]);
  return {0.5f * (w.m[7] - w.m[5]), 0.5f * (w.m[2] - w.m[6]), 0.5f * (w.m[3] - w.m[1])};
}

double heading(const Mat3& a, const Mat3& b) {
  const float c = a.m[2] * b.m[2] + a.m[5] * b.m[5] + a.m[8] * b.m[8];
  return std::acos(std::clamp(c, -1.0f, 1.0f)) * 180.0 / 3.14159265;
}

void sortAll(std::initializer_list<std::vector<double>*> vs) {
  for (std::vector<double>* v : vs) std::sort(v->begin(), v->end());
}

}  // namespace

TEST_CASE("physics: rotations in the air and on the snow follow the replays [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  GenericPhysics gen;
  REQUIRE(loadGeneric(fs, gen));
  const std::vector<float> masses = shippedMasses(fs);
  const std::vector<ReplayFile> files = loadReplays(fs);
  std::map<std::string, level::Level> levels;

  // 1. Flights on the Tracks courses with no input: from the take-off rotation and spin, (a) a free rigid
  //    body (L constant), (b) the game's air step (L damped 0.9954 a tick, righting towards the landing
  //    target).
  std::vector<double> freeEnd, gameEnd, gameTick, recordedTurn;
  std::size_t needInput = 0, flightsSeen = 0;
  for (const ReplayFile& f : files) {
    if (isHalfpipe(f) || isRamp(f)) continue;
    const std::string course = f.ref.courseDir();
    if (!levels.count(course)) levels.emplace(course, level::loadLevel(fs, f.ref));
    const LevelGround ground(levels.at(course));
    const float m = bestMass(f, masses, gen);
    PlayerPhysics player;
    player.mass = m;
    for (const Flight& fl : flights(f, m, gen.air_fluid_friction_coeff)) {
      if (fl.end - fl.start < 20) continue;
      const Vec3 w0 = angularVelocityAt(f, fl.start);
      RigidBody free;
      free.reset(m, Vec3{kInertiaBox.x * m / 12.0f, kInertiaBox.y * m / 12.0f, kInertiaBox.z * m / 12.0f}, f.p[fl.start],
                 f.r[fl.start], {});
      free.setAngularVelocity(w0);
      RiderPhysics rider(gen, player);
      rider.reset(f.p[fl.start], f.r[fl.start], velocityAt(f, fl.start), true);
      rider.body().setAngularVelocity(w0);
      for (std::size_t k = fl.start + 1; k <= fl.end; ++k) {
        free.integrate({}, kDt);
        free.orthonormalize();
        rider.step({}, &ground);
        gameTick.push_back(angleBetween(rider.body().rotation(), f.r[k]));
      }
      freeEnd.push_back(angleBetween(free.rotation(), f.r[fl.end]));
      gameEnd.push_back(angleBetween(rider.body().rotation(), f.r[fl.end]));
      recordedTurn.push_back(angleBetween(f.r[fl.start], f.r[fl.end]));
      ++flightsSeen;
      if (gameEnd.back() > 10.0) ++needInput;
    }
  }
  sortAll({&freeEnd, &gameEnd, &gameTick, &recordedTurn});
  std::printf("physics rotation validation, %zu Tracks flights of 0.2 s or more, no input:\n", flightsSeen);
  std::printf("  recorded rotation take-off to landing: median %.2f p90 %.1f degrees\n", percentile(recordedTurn, 0.5),
              percentile(recordedTurn, 0.9));
  std::printf("  free rigid body:  error at landing median %.2f p75 %.2f p90 %.1f degrees\n", percentile(freeEnd, 0.5),
              percentile(freeEnd, 0.75), percentile(freeEnd, 0.9));
  std::printf("  game air step:    error at landing median %.2f p75 %.2f p90 %.1f degrees (per tick median %.2f)\n",
              percentile(gameEnd, 0.5), percentile(gameEnd, 0.75), percentile(gameEnd, 0.9), percentile(gameTick, 0.5));
  std::printf("  over 10 degrees off (input must act: air control, spin / flip): %zu of %zu\n", needInput, flightsSeen);
  REQUIRE(flightsSeen >= 300);
  CHECK(percentile(gameEnd, 0.5) < percentile(freeEnd, 0.5));
  CHECK(percentile(gameEnd, 0.5) < 5.0);

  // 2. Turning on the snow: 0.5 s windows on the ground where the recorded heading turns by 5 degrees or
  //    more; the heading after 0.5 s with steer = 2 * the recorded control, and with no steering.
  const std::optional<PoseBoard> ghostBoard = loadPoseBoard(fs, replay::kGhostRider);
  const std::optional<PoseBoard> guideBoard = loadPoseBoard(fs, replay::kGuideRider);
  constexpr std::size_t kLen = 50;
  std::vector<double> steered, unsteered, turned;
  for (const ReplayFile& f : files) {
    if (isHalfpipe(f) || isRamp(f)) continue;
    const std::optional<PoseBoard>& board = f.guide ? guideBoard : ghostBoard;
    const LevelGround ground(levels.at(f.ref.courseDir()));
    PlayerPhysics player;
    player.mass = bestMass(f, masses, gen);
    std::size_t taken = 0;
    for (std::size_t s = 200; s + kLen + 1 < f.p.size() && taken < 6; s += 10) {
      bool ok = true;
      for (std::size_t k = s - 20; k <= s + kLen && ok; ++k)
        ok = !f.airborne[k] && length(f.p[k] - f.p[k - 1]) < 1.0f && length(velocityAt(f, k)) > 5.0f;
      if (!ok || heading(f.r[s], f.r[s + kLen]) < 5.0) continue;
      RiderSettings settings;
      settings.rideHeight = ground.height(f.p[s].x, f.p[s].z) - f.p[s].y;
      if (settings.rideHeight < 0.2f || settings.rideHeight > 1.5f) continue;
      for (int withSteer = 0; withSteer < 2; ++withSteer) {
        RiderPhysics rider(gen, player, BoardPhysics{}, settings);
        rider.reset(f.p[s], f.r[s], velocityAt(f, s), false);
        rider.body().setAngularVelocity(angularVelocityAt(f, s - 1));
        for (std::size_t k = s; k < s + kLen; ++k) {
          if (board) {
            Mat3 rotation;
            Vec3 position;
            board->frame(f, k, rotation, position);
            rider.setBoardFrame(rotation, position);
          }
          RiderInput in;
          in.canting = f.control[k];
          in.steer = withSteer ? 2.0f * f.control[k] : 0.0f;
          in.squat = f.squat[k] > 0.5f;
          rider.step(in, &ground);
        }
        (withSteer ? steered : unsteered).push_back(heading(rider.body().rotation(), f.r[s + kLen]));
      }
      turned.push_back(heading(f.r[s], f.r[s + kLen]));
      ++taken;
      s += kLen;
    }
  }
  sortAll({&steered, &unsteered, &turned});
  std::printf("  turns on the snow: %zu windows of 0.5 s, recorded heading change median %.1f degrees\n", turned.size(),
              percentile(turned, 0.5));
  std::printf("    heading error with steer = 2 * control: median %.2f p75 %.2f p90 %.1f degrees\n", percentile(steered, 0.5),
              percentile(steered, 0.75), percentile(steered, 0.9));
  std::printf("    heading error without steering:          median %.2f p75 %.2f p90 %.1f degrees\n",
              percentile(unsteered, 0.5), percentile(unsteered, 0.75), percentile(unsteered, 0.9));
  REQUIRE(turned.size() >= 50);
  // The recorded spin at the window start carries most of the turn; the steering torque (sign and size
  // checked: -1x and 2x are both worse) explains part of the rest.
  CHECK(percentile(steered, 0.5) < percentile(unsteered, 0.5));
  CHECK(percentile(steered, 0.9) < percentile(unsteered, 0.9));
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
