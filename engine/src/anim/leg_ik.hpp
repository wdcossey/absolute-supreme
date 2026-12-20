#pragma once
// The rider's leg IK: the feet adapt to the snow (Supreme_Game.dll; issue #14).
//
// Two parts, both run by the bone-mesh object that also owns the morph machine:
//
// 1. FootAdapter (per simulation tick, after the machine has evaluated its pose; FUN_1008e5d0 and
//    FUN_1008e9d0, called from the tick FUN_1008d770). It produces one "leg amount" per leg (game
//    units, positive = shorten the leg, i.e. lift that foot towards the hip) and a body offset that is
//    subtracted from the rider's world y. Inputs: where the feet are over the terrain, how far the
//    board is on its edge, how soft the snow is under the rider, the rider's speed and stance.
//
// 2. applyLegIk (per rendered frame, FUN_1007e550 with the solver FUN_1007e090; called from the
//    renderer FUN_1008dcd0 after the blend pose is evaluated and BEFORE the switch-stance mirror). Per
//    leg a two-bone solve in the leg's own plane brings the hip-ankle distance from D to D - amount
//    (clamped), keeping the hip-ankle direction and the foot's world orientation; then both feet are
//    turned by the rotation that carries the old left-minus-right ankle direction onto the new one, so
//    the board (which hangs off the foot points) follows the legs.
//
// Units: the Frame is in file units (about cm), so the renderer divides the leg amounts by the
// rider's uniform_scale ([bone mesh +0x170] = plrcnf.txt +0x70) before calling the IK; min_dist and
// max_dist_delta are file units too.
//
// Everything here is our own implementation of the behaviour read from the game's code; the game's
// float order is kept where it is cheap to do so.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>

#include "anim/math.hpp"
#include "anim/pose.hpp"
#include "anim/skeleton.hpp"
#include "core/config.hpp"

namespace supreme::anim {

// ---- the solver -----------------------------------------------------------------------------------

// The IK object's settings (Config_Base constructed by FUN_1007da40 at bone mesh +0xe0; no shipped
// file sets any of these keys, so the defaults are what the game uses).
struct LegIkConfig {
  float minDist = 25.0f;       // min_dist (+0x84): the hip-ankle distance never goes below this
  float maxDistDelta = 10.0f;  // max_dist_delta (+0x88): ... nor above L1 + L2 - this
  std::string rightHip = "Bip01 R Thigh", rightKnee = "Bip01 R Calf", rightAnkle = "Bip01 R Foot";  // hir/kir/fir_name
  std::string leftHip = "Bip01 L Thigh", leftKnee = "Bip01 L Calf", leftAnkle = "Bip01 L Foot";     // hil/kil/fil_name

  static LegIkConfig parse(const config::Segment& root);
};

struct LegBones {
  std::size_t hip = 0, knee = 0, ankle = 0;
};

// The six bones of a skeleton, or nothing if one is missing.
struct LegIkBones {
  LegBones right, left;
  static std::optional<LegIkBones> find(const Skeleton& skeleton, const LegIkConfig& config = {});
};

// One leg's solution: rotation vectors (axis * angle, radians) for the thigh, the shin and the foot,
// applied as world rotations relative to the pre-IK pose (see rotateBase).
struct LegRotations {
  Vec3 thigh, shin, foot;
  float targetDistance = 0.0f;  // T, the hip-ankle distance the solve aims for
  bool solved = false;          // false for a straight (or degenerate) leg: no plane, no rotation
};

// FUN_1007e090. hip/knee/ankle are the bones' positions in the (unmirrored) model frame, `amount` the
// leg amount in the same units. With N = normalize((K - H) x (A - H)), L1 = |H - K|, L2 = |K - A|,
// D = |H - A| and T = clamp(D - amount, minDist, L1 + L2 - maxDistDelta) (the upper bound first):
//   a = acos((L1^2 + D^2 - L2^2) / (2 D L1))   hip angle,  k = acos((L1^2 + L2^2 - D^2) / (2 L1 L2))
//   knee angle, c = pi - a - k ankle angle (cosines clamped to [-1, 1]); a1, k1, c1 the same with T.
//   thigh = -N (a1 - a0),  shin = -N ((a1 - a0) + (k1 - k0)),  foot = -N (shin angle + (c1 - c0)) (= 0).
// The game would produce NaNs for a perfectly straight leg (N = 0/0); we return solved = false.
LegRotations solveLeg(Vec3 hip, Vec3 knee, Vec3 ankle, float amount, const LegIkConfig& config = {});

// HMG_HTL_2!M3x3_V3_Spin: the rotation matrix of a rotation vector (right-handed, angle = |v|).
Mat3 spin(Vec3 rotationVector);

// FUN_1007e430: the rotation vector that turns unit vector u towards unit vector v about u x v by
// asin(|u x v|) (|u x v| clamped to 1). Zero when |u x v| < 1e-4. (Turns of more than 90 degrees come
// out as their supplement, like the game's; they do not occur here.)
Vec3 rotationBetween(Vec3 u, Vec3 v);

// Frame::Rotate_Base(R, bone) (HMG_BNI 0x10003560) on our poses: the bone's new world rotation is
// R * base, its local rotation becomes parentWorld^T * that (as a quaternion, quatFromMatrix), and the
// world pose is recomputed so the bone's descendants follow with their local rotations. `base` is the
// bone's world rotation as the game's lazily updated Frame would hold it (see applyLegIk).
void rotateBase(const Skeleton& skeleton, LocalPose& local, WorldPose& world, std::size_t bone, const Mat3& r,
                const Mat3& base, bool dropRootTranslation);

// FUN_1007e550 on a local pose (unmirrored; mirror the resulting world pose afterwards if needed).
// legLeft / legRight are the leg amounts in file units. Order as in the game: right leg (solve, then
// thigh, shin, foot), left leg, then the ankle correction on the left foot and the right foot. The
// game's Frame recomputes a bone's world transform only when that bone is dirty, so Rotate_Base on the
// shin and the foot multiplies the solver's rotation onto their PRE-IK world rotations; the correction
// sees the updated feet. Returns the world pose (unmirrored). Like the game it always solves: a leg
// whose pose is outside the clamps (straighter than L1 + L2 - max_dist_delta or shorter than min_dist)
// is moved even with amount 0.
WorldPose applyLegIk(const Skeleton& skeleton, const LegIkBones& bones, const LegIkConfig& config, LocalPose& local,
                     float legLeft, float legRight, bool dropRootTranslation);

// ---- the foot adapter -----------------------------------------------------------------------------

// The keys of Data/Characters/plrgencnf.txt (Generic_Config, loader FUN_100904f0) the adapter reads.
// Defaults are the game's (used when a key is missing).
struct FootTuning {
  float foot_offset = 0.2f;               // +0x78: the ground test point is this far below the ankle (world y)
  float tremor_max_amplitude = 0.032f;    // +0xd4
  float tremor_min_amplitude = 0.015f;    // +0xd8
  float tremor_relative_freq = 0.01f;     // +0xdc: tremor phase step per tick per unit of speed
  float tremor_damp_start_speed = 6.0f;   // +0xe0: the tremor fades in from 0 at this speed ...
  float tremor_damp_end_speed = 28.0f;    // +0xe4: ... to 1 at this one
  float tremor_damp_start_acc = 10.0f;    // +0xe8: second factor rel_min_acc at this acceleration ...
  float tremor_damp_end_acc = 20.0f;      // +0xec: ... to 1 at this one
  float tremor_damp_rel_min_acc = 0.5f;   // +0xf0 (the shipped file sets 1: the factor is then always 1)

  static FootTuning parse(const config::Segment& root);
};

// The player's per-point contact values (player +0xa4 + 4 i) count as a contact when <= 1.7014117e38
// (0x1016acd4, half of FLT_MAX); anything above means none. kNoContact is such a value.
inline constexpr float kNoContact = std::numeric_limits<float>::max();
inline constexpr float kContactLimit = 1.7014117e38f;

// FUN_1009dfc0(player, point, i): how far a foot is pushed up. d = point.y - groundY (Y down, so d >= 0
// means the point is in the snow); `contact` is the physics' value for that contact point (player
// +0xa8 left, +0xac right; kNoContact when there is none). Result: max(d, contact) when d >= 0 and in
// contact, d when only d >= 0, contact when only in contact, else 0.
float footPush(float pointY, float groundY, float contact = kNoContact);

// FUN_1008e4c0: |y| of the board's unit across-axis in model space, from the three board points
// (point_lfoot, point_rfoot, point_board_triangle; in any common scale): 0 = board flat, 1 = on edge.
// c = (p0 - p1) x ((p0 - p2) x (p1 - p2)), result |c.y / |c||.
float boardEdgeFactor(Vec3 lfoot, Vec3 rfoot, Vec3 triangle);

// Everything the adapter reads in one tick. Field names say where the game takes each value.
struct FootInput {
  // FUN_1008d770 passes (state slot-7 flag) && !airborne. When false the legs relax to 0.05 each.
  bool adapt = false;
  // The tremor runs when on the ground and request +0x98 is clear (FUN_1008d770).
  bool tremor = false;
  bool switchStance = false;  // bone mesh +0x284 (the stance latched when leaving Stance_Simple)

  // Foot bones' world positions in model space (Frame::Offset of fil / fir after the tick's mirror),
  // already multiplied by uniform_scale, i.e. game units.
  Vec3 leftFoot, rightFoot;
  Mat3 rotation;  // the rider's rotation (snapshot +0x38 = player +0x3cc)
  Vec3 position;  // the rider's position (snapshot +0x2c = player +0x3b4), before this tick's offsets

  float edgeFactor = 0.0f;  // boardEdgeFactor of this tick's board points
  float boardWidth = 0.0f;  // board +0x48: twice the half-width of the scaled board mesh (game units)
  // Snow softness under the rider: w0/255 * snow_depth_player[m0] + w1/255 * snow_depth_player[m1]
  // of the material map texel at the rider's x, z (FUN_10050c60/ca0/ce0, land material +0x2c).
  float softness = 0.0f;

  Vec3 forward;   // player +0x3a8: the rider's z axis (column 2 of the rotation; the board's nose)
  Vec3 velocity;  // player +0x37c: the velocity
  float speed = 0.0f;         // player +0x394 = |velocity|
  float acceleration = 0.0f;  // player +0x3a4 = |player +0x220| (named by the tremor_damp_*_acc keys)

  float contactLeft = kNoContact, contactRight = kNoContact;  // see footPush
};

struct FootOutput {
  float legLeft = 0.0f, legRight = 0.0f;  // snapshot +0x5c, +0x60 (game units)
  float bodyOffset = 0.0f;  // m: subtract from the rider's world y (Y down: > 0 lifts the body)
};

// Ground height (world y, Y down) at world (x, z): the terrain's sample().
using GroundHeight = std::function<float(float x, float z)>;

class FootAdapter {
 public:
  explicit FootAdapter(const FootTuning& tuning = {}) : tuning_(tuning) {}

  // One simulation tick: FUN_1008e5d0 (targets updated every 2nd tick) then FUN_1008e9d0 (tremor).
  FootOutput tick(const FootInput& input, const GroundHeight& ground);

  void reset();
  const FootTuning& tuning() const noexcept { return tuning_; }
  void setTuning(const FootTuning& tuning) { tuning_ = tuning; }

  // State, for tests and debugging.
  float rightTarget() const noexcept { return right_; }  // bone mesh +0x254
  float leftTarget() const noexcept { return left_; }    // bone mesh +0x258
  float tremorPhase() const noexcept { return phase_; }  // +0x27c
  float tremorAmplitude() const noexcept { return amplitude_; }  // +0x280

 private:
  int rand15();  // the CRT rand() sequence (MSVC LCG), seeded with 1

  FootTuning tuning_;
  std::uint32_t ticks_ = 0;  // +0x28c
  float right_ = 0.0f, left_ = 0.0f;
  float phase_ = 0.0f, amplitude_ = 0.0f;  // [I] the game never initialises these; 0 here
  std::uint32_t seed_ = 1;
};

}  // namespace supreme::anim
