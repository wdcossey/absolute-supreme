#pragma once
// Shared by the replay-driven physics tests (test_physics_data.cpp, test_collision_data.cpp): the
// shipped replays with their courses, the recorded pose's board frame, free-flight extraction and the
// rider mass fit. Needs SUPREME_GAME_DIR at run time.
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

namespace supreme::physics::replays {

// q-quantile of an already sorted vector (taken by reference: GCC 15 warns falsely on copies here).
inline double percentile(const std::vector<double>& sorted, double q) {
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

inline void report(const char* label, Stats& s) {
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

inline std::optional<PoseBoard> loadPoseBoard(const GameFs& fs, std::string_view rider) {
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

inline std::vector<ReplayFile> loadReplays(const GameFs& fs) {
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

inline bool isHalfpipe(const ReplayFile& f) { return f.ref.type.size() == 8 && (f.ref.type[0] == 'H' || f.ref.type[0] == 'h'); }
inline bool isRamp(const ReplayFile& f) { return f.ref.type.size() == 4 && (f.ref.type[0] == 'R' || f.ref.type[0] == 'r'); }

constexpr float kDt = kTickSeconds;
inline Vec3 velocityAt(const ReplayFile& f, std::size_t i) { return (f.p[i] - f.p[i - 1]) * (1.0f / kDt); }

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
inline std::vector<Flight> flights(const ReplayFile& f, float mass, float drag, float cut = 25.0f) {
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
inline std::vector<double> simulateFlight(const ReplayFile& f, const Flight& fl, const GenericPhysics& gen, float mass,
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

inline double median(std::vector<double>& v) {
  std::sort(v.begin(), v.end());
  return percentile(v, 0.5);
}

// The rider's mass is not in the replay. Every shipped plrcnf.txt says 50, 55 or 60; each replay fits one
// of them clearly (millimetres against centimetres), so pick the best by the median landing error.
inline float bestMass(const ReplayFile& f, const std::vector<float>& masses, const GenericPhysics& gen) {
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

inline std::vector<float> shippedMasses(const GameFs& fs) {
  std::vector<float> masses;
  for (const std::string& dir : fs.list("data/characters")) {
    PlayerPhysics p;
    if (!loadPlayer(fs, GameFs::join(GameFs::join("data/characters", dir), "plrcnf.txt"), p)) continue;
    if (std::find(masses.begin(), masses.end(), p.mass) == masses.end()) masses.push_back(p.mass);
  }
  std::sort(masses.begin(), masses.end());
  return masses;
}


}  // namespace supreme::physics::replays
