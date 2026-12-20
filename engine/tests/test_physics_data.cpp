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
  std::vector<anim::BlendPose> pose;  // the recorded animation blend
  std::vector<float> legLeft, legRight;
  bool guide = false;           // Guide.dat (rider Guide) or a ghost (rider Vincent)
};

// The board frame in the body for a recorded frame, as the game's pose gives it to the physics: the
// frame's blend pose, the leg IK with its recorded amounts, the mirror, then the board from the foot
// points (anim::Character::boardTransform), with the scale taken out.
struct PoseBoard {
  anim::Character character;
  std::optional<anim::LegIkBones> bones;
  anim::LegIkConfig config;

  void frame(const ReplayFile& f, std::size_t i, Mat3& rotation, Vec3& position) const {
    const anim::RiderAnimations& anims = *character.animations;
    anim::LocalPose local;
    anim::evaluate(f.pose[i], anims.slots, local);
    const float scale = character.player.uniformScale;
    anim::WorldPose world = bones ? anim::applyLegIk(anims.skeleton, *bones, config, local, f.legLeft[i] / scale,
                                                     f.legRight[i] / scale, true)
                                  : anim::worldPose(anims.skeleton, local, true);
    if (f.pose[i].flipped) anim::flipOutput(world, 2);
    const model::Affine t = character.boardTransform(world, f.pose[i].flipped);
    for (int c = 0; c < 3; ++c) {
      const float l = std::sqrt(t.r(0, c) * t.r(0, c) + t.r(1, c) * t.r(1, c) + t.r(2, c) * t.r(2, c));
      for (int row = 0; row < 3; ++row) rotation.m[3 * row + c] = t.r(row, c) / l;
    }
    position = {t.t.x, t.t.y, t.t.z};
  }
};

std::optional<PoseBoard> loadPoseBoard(const GameFs& fs, std::string_view rider) {
  anim::CharacterLoader loader(fs);
  const int index = loader.find(rider);
  if (index < 0) return std::nullopt;
  try {
    PoseBoard b{loader.load(static_cast<std::size_t>(index)), std::nullopt, {}};
    b.bones = anim::LegIkBones::find(b.character.animations->skeleton, b.config);
    return b;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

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
      ReplayFile f{ref, path, {}, {}, {}, {}, {}, {}, {}, {}, path == files.guide};
      for (const replay::Frame& fr : rep.frames) {
        f.p.push_back(fr.position);
        f.r.push_back(fr.rotation);
        f.control.push_back(fr.control);
        f.airborne.push_back(fr.airborne ? 1 : 0);
        f.squat.push_back(fr.pose.p1.seqA == 4 ? fr.pose.w : 0.0f);
        f.pose.push_back(fr.pose);
        f.legLeft.push_back(fr.legLeft);
        f.legRight.push_back(fr.legRight);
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
std::vector<Flight> flights(const ReplayFile& f, float mass, float drag, float cut = 25.0f) {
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
      if (length((v1 - v0) * (1.0f / kDt) - free) > cut) {
        e = k;
        break;
      }
    }
    if (e >= s + 5) out.push_back({s, e});
  }
  return out;
}

// Simulates a flight from its recorded take-off state; errors per tick (frames start+1 .. end).
std::vector<double> simulateFlight(const ReplayFile& f, const Flight& fl, const GenericPhysics& gen, float mass,
                                   const std::vector<Vec3>* fixplanes = nullptr) {
  PlayerPhysics player;
  player.mass = mass;
  RiderSettings settings;
  settings.halfpipe = isHalfpipe(f);
  RiderPhysics rider(gen, player, BoardPhysics{}, settings);
  rider.reset(f.p[fl.start], f.r[fl.start], velocityAt(f, fl.start), true);
  if (fixplanes) rider.setFixplanePoints(*fixplanes);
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
