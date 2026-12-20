#include "anim/leg_ik.hpp"

#include <cmath>
#include <cstddef>
#include <optional>
#include <string>

namespace supreme::anim {

namespace {

constexpr float kPi = 3.14159265f;  // 0x10169b20

float clampCos(float c) noexcept {
  if (c > 1.0f) return 1.0f;
  if (c < -1.0f) return -1.0f;
  return c;
}

float readKey(const config::Segment& root, const char* key, float fallback) {
  return static_cast<float>(root.number(key, fallback));
}

}  // namespace

// ---- configs --------------------------------------------------------------------------------------

LegIkConfig LegIkConfig::parse(const config::Segment& root) {
  LegIkConfig c;
  c.minDist = readKey(root, "min_dist", c.minDist);
  c.maxDistDelta = readKey(root, "max_dist_delta", c.maxDistDelta);
  auto name = [&](const char* key, std::string& value) {
    const std::string s = root.string(key);
    if (!s.empty()) value = s;
  };
  name("hir_name", c.rightHip);
  name("kir_name", c.rightKnee);
  name("fir_name", c.rightAnkle);
  name("hil_name", c.leftHip);
  name("kil_name", c.leftKnee);
  name("fil_name", c.leftAnkle);
  return c;
}

std::optional<LegIkBones> LegIkBones::find(const Skeleton& skeleton, const LegIkConfig& config) {
  const int ids[6] = {skeleton.find(config.rightHip), skeleton.find(config.rightKnee), skeleton.find(config.rightAnkle),
                      skeleton.find(config.leftHip),  skeleton.find(config.leftKnee),  skeleton.find(config.leftAnkle)};
  for (int id : ids)
    if (id < 0) return std::nullopt;
  auto u = [&](int i) { return static_cast<std::size_t>(ids[i]); };
  return LegIkBones{{u(0), u(1), u(2)}, {u(3), u(4), u(5)}};
}

FootTuning FootTuning::parse(const config::Segment& root) {
  FootTuning t;
  t.foot_offset = readKey(root, "foot_offset", t.foot_offset);
  t.tremor_max_amplitude = readKey(root, "tremor_max_amplitude", t.tremor_max_amplitude);
  t.tremor_min_amplitude = readKey(root, "tremor_min_amplitude", t.tremor_min_amplitude);
  t.tremor_relative_freq = readKey(root, "tremor_relative_freq", t.tremor_relative_freq);
  t.tremor_damp_start_speed = readKey(root, "tremor_damp_start_speed", t.tremor_damp_start_speed);
  t.tremor_damp_end_speed = readKey(root, "tremor_damp_end_speed", t.tremor_damp_end_speed);
  t.tremor_damp_start_acc = readKey(root, "tremor_damp_start_acc", t.tremor_damp_start_acc);
  t.tremor_damp_end_acc = readKey(root, "tremor_damp_end_acc", t.tremor_damp_end_acc);
  t.tremor_damp_rel_min_acc = readKey(root, "tremor_damp_rel_min_acc", t.tremor_damp_rel_min_acc);
  return t;
}

// ---- the solver -----------------------------------------------------------------------------------

LegRotations solveLeg(Vec3 hip, Vec3 knee, Vec3 ankle, float amount, const LegIkConfig& config) {
  LegRotations out;
  // Plane normal (V3_V3_Sub_V3_V3_Sub_Cross(K, H, A, H)), normalised with Inv_Sqrt.
  Vec3 n = cross(knee - hip, ankle - hip);
  const float n2 = n.x * n.x + n.y * n.y + n.z * n.z;
  if (!(n2 > 0.0f) || !std::isfinite(n2)) return out;
  n = n * (1.0f / std::sqrt(n2));

  const float l1 = length(hip - knee);   // thigh
  const float l2 = length(knee - ankle);  // shin
  const float d = length(hip - ankle);
  float t = d - amount;
  const float upper = (l2 + l1) - config.maxDistDelta;
  if (t > upper) t = upper;
  if (config.minDist > t) t = config.minDist;
  out.targetDistance = t;

  const float l1s = l1 * l1, l2s = l2 * l2;
  const float twoL2L1 = (l2 * l1) + (l2 * l1);
  float ds = d * d;
  const float a0 = std::acos(clampCos((l1s + ds - l2s) / ((d * l1) + (d * l1))));
  const float k0 = std::acos(clampCos(((l2s + l1s) - ds) / twoL2L1));
  const float c0 = (kPi - a0) - k0;
  ds = t * t;
  const float a1 = std::acos(clampCos((ds + l1s - l2s) / ((t * l1) + (t * l1))));
  const float k1 = std::acos(clampCos(((l2s + l1s) - ds) / twoL2L1));

  const float thigh = a1 - a0;
  const float shin = (k1 - k0) + thigh;
  const float foot = (((kPi - a1) - k1) - c0) + shin;  // the ankle angle change: cancels to ~0
  const Vec3 axis = n * -1.0f;                         // V3_Neg
  out.thigh = axis * thigh;
  out.shin = axis * shin;
  out.foot = axis * foot;
  out.solved = true;
  return out;
}

Mat3 spin(Vec3 v) {
  const float a2 = v.x * v.x + v.y * v.y + v.z * v.z;
  if (a2 == 0.0f) return Mat3{};
  const float angle = std::sqrt(a2);
  const Vec3 k = v * (1.0f / angle);
  const float c = std::cos(angle), s = std::sin(angle), t = 1.0f - c;
  return {{t * k.x * k.x + c, t * k.x * k.y - s * k.z, t * k.x * k.z + s * k.y,  //
           t * k.x * k.y + s * k.z, t * k.y * k.y + c, t * k.y * k.z - s * k.x,  //
           t * k.x * k.z - s * k.y, t * k.y * k.z + s * k.x, t * k.z * k.z + c}};
}

Vec3 rotationBetween(Vec3 u, Vec3 v) {
  Vec3 c = cross(u, v);
  float s = std::sqrt(c.x * c.x + c.y * c.y + c.z * c.z);
  if (s < 1e-4f && s > -1e-4f) return {};
  c = c * (1.0f / s);
  if (s > 1.0f) s = 1.0f;
  return c * std::asin(s);
}

void rotateBase(const Skeleton& skeleton, LocalPose& local, WorldPose& world, std::size_t bone, const Mat3& r,
                const Mat3& base, bool dropRootTranslation) {
  const Mat3 newWorld = r * base;
  const int parent = skeleton.parent(bone);
  // The root has no parent: its local rotation is its world rotation.
  const Mat3 rel = parent < 0 ? newWorld : transpose(world[static_cast<std::size_t>(parent)].rotation) * newWorld;
  local[bone].rotation = quatFromMatrix(rel);
  world = worldPose(skeleton, local, dropRootTranslation);
}

namespace {

// Solves one leg and applies Rotate_Base to its three bones. `pre` is the world pose before any IK
// (the stale Base the game's Frame holds for the shin and the foot); the thigh's Base is fresh, which
// for the first leg is the same pose and for the second leg too (the legs do not share bones).
void applyLeg(const Skeleton& skeleton, const LegBones& leg, const LegIkConfig& config, LocalPose& local,
              WorldPose& world, const WorldPose& pre, float amount, bool drop) {
  const LegRotations rot =
      solveLeg(pre[leg.hip].translation, pre[leg.knee].translation, pre[leg.ankle].translation, amount, config);
  if (!rot.solved) return;
  rotateBase(skeleton, local, world, leg.hip, spin(rot.thigh), pre[leg.hip].rotation, drop);
  rotateBase(skeleton, local, world, leg.knee, spin(rot.shin), pre[leg.knee].rotation, drop);
  rotateBase(skeleton, local, world, leg.ankle, spin(rot.foot), pre[leg.ankle].rotation, drop);
}

Vec3 normalizedOrZero(Vec3 v) {
  const float l2 = dot(v, v);
  return l2 > 0.0f ? v * (1.0f / std::sqrt(l2)) : Vec3{};
}

}  // namespace

WorldPose applyLegIk(const Skeleton& skeleton, const LegIkBones& bones, const LegIkConfig& config, LocalPose& local,
                     float legLeft, float legRight, bool dropRootTranslation) {
  WorldPose world = worldPose(skeleton, local, dropRootTranslation);
  const WorldPose pre = world;
  const Vec3 before = pre[bones.left.ankle].translation - pre[bones.right.ankle].translation;

  applyLeg(skeleton, bones.right, config, local, world, pre, legRight, dropRootTranslation);
  applyLeg(skeleton, bones.left, config, local, world, pre, legLeft, dropRootTranslation);

  // Ankle correction: turn both feet with the left-minus-right ankle line (left foot first).
  const Vec3 after = world[bones.left.ankle].translation - world[bones.right.ankle].translation;
  const Vec3 turn = rotationBetween(normalizedOrZero(before), normalizedOrZero(after));
  if (turn.x != 0.0f || turn.y != 0.0f || turn.z != 0.0f) {
    const Mat3 r = spin(turn);
    rotateBase(skeleton, local, world, bones.left.ankle, r, world[bones.left.ankle].rotation, dropRootTranslation);
    rotateBase(skeleton, local, world, bones.right.ankle, r, world[bones.right.ankle].rotation, dropRootTranslation);
  }
  return world;
}

// ---- the foot adapter -----------------------------------------------------------------------------

float footPush(float pointY, float groundY, float contact) {
  const float d = pointY - groundY;
  const bool inSnow = d >= 0.0f;
  const bool inContact = contact <= kContactLimit;
  if (inSnow) {
    if (inContact && !(d > contact)) return contact;
    return d;
  }
  return inContact ? contact : 0.0f;
}

float boardEdgeFactor(Vec3 lfoot, Vec3 rfoot, Vec3 triangle) {
  const Vec3 n = cross(lfoot - triangle, rfoot - triangle);  // the board plane's normal
  const Vec3 c = cross(lfoot - rfoot, n);                    // across the board, in its plane
  const float c2 = c.x * c.x + c.y * c.y + c.z * c.z;
  if (!(c2 > 0.0f)) return 0.0f;
  return std::fabs((1.0f / std::sqrt(c2)) * c.y);
}

void FootAdapter::reset() {
  ticks_ = 0;
  right_ = left_ = 0.0f;
  phase_ = amplitude_ = 0.0f;
  seed_ = 1;
}

int FootAdapter::rand15() {
  seed_ = seed_ * 214013u + 2531011u;
  return static_cast<int>((seed_ >> 16) & 0x7fffu);
}

FootOutput FootAdapter::tick(const FootInput& in, const GroundHeight& ground) {
  // ---- FUN_1008e5d0: foot targets, every second tick ----
  if ((++ticks_ & 1u) != 0) {
    float targetRight = 0.05f, targetLeft = 0.05f, step = 0.035f;
    if (in.adapt) {
      // Ground test points: the foot bones placed in the world, foot_offset further down.
      Vec3 left = in.rotation * in.leftFoot + in.position;
      Vec3 right = in.rotation * in.rightFoot + in.position;
      left.y = tuning_.foot_offset + left.y;
      right.y = tuning_.foot_offset + right.y;

      // An edged board stands on its edge: half its width times the edge factor lifts both feet.
      const float edge = in.edgeFactor * in.boardWidth * 0.5f;

      // Soft snow lets both feet sink; the faster the rider moves along the board, the less. The
      // leading foot (the left one riding normal and nose-first; the pose puts it at +z) gets the full
      // speed relief and the trailing foot half of it, so the tail sinks deeper than the nose.
      // 0x1016a9bc = -0.05, 0x10165fec = 0.05, 0x1016a98c = 0.6.
      const float soft = in.softness;
      const float along = dot(in.forward, in.velocity);
      float full = along <= 0.0f ? along * -0.05f : along * 0.05f;
      if (0.6f < full) full = 0.6f;
      const float half = full * 0.5f;
      // Which foot leads: the left one going nose-first in the normal stance; riding backwards or in
      // the switch stance (mirrored pose) swaps it, both together cancel out.
      const bool leftLeads = (along > 0.0f) != in.switchStance;
      const float sinkLeft = ((leftLeads ? full : half) - 1.0f) * soft;
      const float sinkRight = ((leftLeads ? half : full) - 1.0f) * soft;

      const float pushLeft = footPush(left.y, ground(left.x, left.z), in.contactLeft);
      targetLeft = (edge + pushLeft) + sinkLeft;
      const float pushRight = footPush(right.y, ground(right.x, right.z), in.contactRight);
      targetRight = (pushRight + sinkRight) + edge;
      step = 0.07f;
    }
    approach(right_, targetRight, step);
    approach(left_, targetLeft, step);
  }

  // The legs keep only their difference; the average (at most 0.1 downwards) moves the body.
  FootOutput out;
  float m = (left_ + right_) * 0.5f;
  if (m < -0.1f) m = -0.1f;
  out.legRight = right_ - m;
  out.legLeft = left_ - m;
  out.bodyOffset = m;

  // ---- FUN_1008e9d0: board tremor, both legs alike ----
  if (in.tremor) {
    const FootTuning& t = tuning_;
    if (1.0f < phase_) {
      float minRatio = t.tremor_min_amplitude / t.tremor_max_amplitude;
      if (minRatio > 1.0f)
        minRatio = 1.0f;
      else if (minRatio < 0.0f)
        minRatio = 0.0f;
      phase_ = 0.0f;
      // 0x1016a9c0 = 1/1023: a random amplitude between min and max.
      amplitude_ = ((1.0f - minRatio) * static_cast<float>(rand15() & 0x3ff) * (1.0f / 1023.0f) + minRatio) *
                   t.tremor_max_amplitude;
    }
    // Triangle wave over the phase: 0 -> 1 -> -1 -> 0.
    float wave = phase_ * 4.0f;
    if (wave > 3.0f)
      wave = wave - 4.0f;
    else if (1.0f < wave)
      wave = 2.0f - wave;
    // Two linear ramps clamped to their end values (FUN_100d2f00 builds them in the setup).
    auto ramp = [](float x, float x0, float y0, float x1, float y1) {
      const float slope = (y1 - y0) / (x1 - x0);
      const float v = x * slope + (y0 - slope * x0);
      const float lo = y0 < y1 ? y0 : y1, hi = y0 < y1 ? y1 : y0;
      return v > hi ? hi : (v < lo ? lo : v);
    };
    const float bySpeed = ramp(in.speed, t.tremor_damp_start_speed, 0.0f, t.tremor_damp_end_speed, 1.0f);
    const float byAcc =
        ramp(in.acceleration, t.tremor_damp_start_acc, t.tremor_damp_rel_min_acc, t.tremor_damp_end_acc, 1.0f);
    const float bump = byAcc * amplitude_ * bySpeed * wave;
    phase_ = t.tremor_relative_freq * in.speed + phase_;
    out.legLeft = bump + out.legLeft;
    out.legRight = bump + out.legRight;
  }
  return out;
}

}  // namespace supreme::anim
