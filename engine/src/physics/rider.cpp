#include "physics/rider.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <optional>

#include "level/level.hpp"
#include "level/materials.hpp"
#include "physics/collision.hpp"

namespace supreme::physics {

// ---- grounds ----------------------------------------------------------------------------------

namespace {

// Unit normal, pointing up, of a surface with height gradient (dh/dx, dh/dz) (Y down).
Vec3 normalFromGradient(float gx, float gz) noexcept {
  const Vec3 n{gx, -1.0f, gz};
  return n * (1.0f / length(n));
}

}  // namespace

Vec3 Ground::normal(float x, float z) const {
  constexpr float h = 0.05f;
  return normalFromGradient((height(x + h, z) - height(x - h, z)) / (2.0f * h),
                            (height(x, z + h) - height(x, z - h)) / (2.0f * h));
}

Vec3 PlaneGround::normal(float, float) const { return normalFromGradient(sx_, sz_); }

LevelGround::LevelGround(const level::Level& level) : level_(level) {
  for (const level::LandMaterial& m : level.landMaterials.materials)
    materials_.push_back(m.configLoaded && m.config.config ? MaterialPhysics::parse(*m.config.config) : MaterialPhysics{});
}

float LevelGround::height(float x, float z) const { return static_cast<float>(level_.terrain.sample(x, z)); }

Vec3 LevelGround::normal(float x, float z) const {
  const level::Vec3 n = level_.terrain.normal(x, z);
  return {n.x, n.y, n.z};
}

MaterialPhysics LevelGround::material(float x, float z) const {
  const auto& map = level_.materialMaps[0];
  if (!map || materials_.empty()) return materials_.empty() ? MaterialPhysics{} : materials_[0];
  const level::MaterialSample s =
      level::sampleMaterial(*map, level_.terrain.worldSizeX(), level_.terrain.worldSizeZ(), x, z);
  auto get = [&](int id) { return id >= 0 && static_cast<std::size_t>(id) < materials_.size() ? materials_[id] : MaterialPhysics{}; };
  return MaterialPhysics::mix(get(s.m0), s.w0, get(s.m1), s.w1);
}

// ---- helpers ----------------------------------------------------------------------------------

Mat3 spin(Vec3 v) noexcept {
  const float angle = length(v);
  if (!(angle > 0.0f)) return Mat3{};
  const Vec3 a = v * (1.0f / angle);
  const float c = std::cos(angle), s = std::sin(angle), t = 1.0f - c;
  return {{t * a.x * a.x + c, t * a.x * a.y - s * a.z, t * a.x * a.z + s * a.y,  //
           t * a.x * a.y + s * a.z, t * a.y * a.y + c, t * a.y * a.z - s * a.x,  //
           t * a.x * a.z - s * a.y, t * a.y * a.z + s * a.x, t * a.z * a.z + c}};
}

namespace {

Vec3 column(const Mat3& m, int c) noexcept { return {m.m[c], m.m[3 + c], m.m[6 + c]}; }

Mat3 fromColumns(Vec3 a, Vec3 b, Vec3 c) noexcept { return {{a.x, b.x, c.x, a.y, b.y, c.y, a.z, b.z, c.z}}; }

// Normalised, or zero when about zero (the game's guarded Inv_Sqrt uses).
Vec3 unit(Vec3 v) noexcept {
  const float l2 = dot(v, v);
  return l2 > kTinySquared ? v * (1.0f / std::sqrt(l2)) : Vec3{};
}

// FUN_100d2f00 + FUN_1009bc40: a line through (x0, y0) and (x1, y1), clamped to [min(y), max(y)].
float clampedRamp(float x, float x0, float y0, float x1, float y1) noexcept {
  const float slope = (y1 - y0) / (x1 - x0);
  const float v = x * slope + (y0 - slope * x0);
  const float lo = y0 < y1 ? y0 : y1, hi = y0 < y1 ? y1 : y0;
  return v > hi ? hi : (v < lo ? lo : v);
}

// Hard-coded constants of FUN_10098360 and its helpers [C].
constexpr float kPointSmoothing = 0.25f;  // new board points: 0.25 new + 0.75 old
constexpr float kGroundSpinDamping = 0.95f, kAirSpinDamping = 0.9954f;  // L and the torque accumulators
constexpr float kSkin = 0.1f;             // 0x101664e8: inside it only an inward-moving point is corrected
constexpr float kSkinStiffness = 10.0f;   // 0x101641d8
constexpr float kMaxDepth = 0.2f;         // 0x10164090
constexpr float kNormalAgreement = 0.95f; // 0x1016ac48: re-projection stops when the normal settles
constexpr float kPositionBlend = 0.8f;    // 0x1016acc8: new position = 0.2 old + 0.8 target
constexpr float kForwardBlend = 0.8f;     // nose direction: 0.2 old + 0.8 turned with the board
constexpr float kDownBlend = 0.005f;      // down axis towards its target per tick (riding)
constexpr float kLeanIntoTurn = 0.65f;    // 0x1016ace4: steering leans the target towards the slope
constexpr float kAirRightingTorque = 0.05f, kAirRightingKeep = 0.99f;          // halfpipe: 0.15, 0.975
constexpr float kHalfpipeRightingTorque = 0.15f, kHalfpipeRightingKeep = 0.975f;
constexpr float kAccelFilter = 0.02f;     // +0x42c = 0.98 old + 0.02 new
constexpr float kLandingLossFloor = 0.1f; // the landing keeps at least 0.1^3 of the momentum
// Objects [C] (FUN_10098360, FUN_1009cc30, FUN_1009c670):
constexpr float kSweepRadiusScale = 0.5f, kSweepRadiusBase = 1.3f;  // 0x10163f88, 0x1016acc0: query radius
constexpr float kRestingQueryRadius = 1.3f;   // steps 9 and 12 ask for objects within 1.3 m of the origin
constexpr float kNearObjectMargin = 1.55f;    // 0x1016acd8: and keep those within radius + 1.55
constexpr float kRayLengthBase = 3.1f;        // 0x1016ace0: inside-test rays are 2 radius + 3.1 long
constexpr float kHitLever = 0.2f;             // 0x10164090: the impulse acts at 0.2 times the contact point
constexpr float kHitRestitution = -1.1f;      // 0x1016acbc: J = -1.1 m (v . n - 0.5) n
constexpr float kHitBounce = 0.5f;            // 0x10163a68: m/s added to the normal speed
constexpr float kHitEarly = 0.003f;           // 0x1016acb8: the hit is resolved 3 ms before its time
constexpr float kHitLate = 0.002f;            // 0x1016acb4: and the tick's rest runs 2 ms longer
constexpr float kNoDepth = 1.7014117e38f;     // 0x1016acd4: object depths at or above this are none
constexpr float kPushStep = 0.2f;             // 0x10164090: the first push-out step (m)
constexpr int kPushHalvings = 5;
constexpr int kMaxPushSteps = 500;            // [I] a safety cap; the game loops until it is out
const Vec3 kDownRay{0.01f, 1.0f, 0.02f};      // FUN_1009c670: the inside test's ray, world down, skewed

}  // namespace

Mat3 rotationBetween(Vec3 a, Vec3 b) noexcept {
  const Vec3 ua = unit(a), ub = unit(b);
  if (length(ub - ua) < 5e-6f) return Mat3{};  // 0x1016acd0
  const Vec3 axis = cross(ua, ub);
  const float s = length(axis);
  if (!(s > 0.0f)) return Mat3{};
  // asin: the game turns by the angle of the cross product, so never more than 90 degrees.
  return spin(axis * (std::asin(std::min(s, 1.0f)) / s));
}

// ---- the tick ---------------------------------------------------------------------------------

RiderPhysics::RiderPhysics(const GenericPhysics& generic, const PlayerPhysics& player, const BoardPhysics& board,
                           RiderSettings settings)
    : generic_(generic), player_(player), board_(board), settings_(settings) {
  reset({}, Mat3{}, {}, true);
}

void RiderPhysics::reset(Vec3 position, const Mat3& rotation, Vec3 velocity, bool airborne) {
  const float m = player_.mass;
  body_.reset(m, {kInertiaBox.x * m / 12.0f, kInertiaBox.y * m / 12.0f, kInertiaBox.z * m / 12.0f}, position,
              rotation, velocity);
  airborne_ = airborne;
  forces_ = {};
  events_ = {};
  turnAccum_ = flipAccum_ = filteredAccel_ = {};
  airTarget_ = {0.0f, 1.0f, 0.0f};
  clearance_ = lastClearance_ = 0.0f;
  fixplaneHit_ = false;
  setBoardFrame(Mat3{}, {0.0f, settings_.rideHeight - kBoardPoints[0].y, 0.0f});
  for (std::size_t i = 0; i < 3; ++i) points_[i] = boardTarget_[i];
  points_[3] = kHeadPoint;
  firstTick_ = true;
  outlineFresh_ = true;
  objectDepth_.fill(kNoDepth);
}

void RiderPhysics::resetOnGround(const Ground& ground, float x, float z, Vec3 direction, float speed) {
  const Vec3 down{0.0f, 1.0f, 0.0f};
  Vec3 forward = unit(direction - down * dot(direction, down));
  if (dot(forward, forward) == 0.0f) forward = {0.0f, 0.0f, 1.0f};
  const Vec3 right = cross(down, forward);
  reset({x, ground.height(x, z) - generic_.start_height, z}, fromColumns(right, down, forward), forward * speed, true);
  clearance_ = lastClearance_ = generic_.start_height;
}

void RiderPhysics::setBoardFrame(const Mat3& rotation, Vec3 position) {
  // FUN_10098360: the table points through the board matrix into the body; only their depth (y) is
  // taken, x and z stay the table's.
  for (std::size_t i = 0; i < 3; ++i) {
    const Vec3 p = rotation * kBoardPoints[i] + position;
    boardTarget_[i] = {kBoardPoints[i].x, p.y, kBoardPoints[i].z};
  }
  boardRotation_ = rotation;
  boardPosition_ = position;
}

void RiderPhysics::setFixplanePoints(const std::vector<Vec3>& points) {
  // FUN_10097320 / FUN_1009db80: pairs of points, y dropped; the normal is (b - a) x (0, 10, 0),
  // normalised.
  fixplanes_.clear();
  fixplaneHit_ = false;
  const std::size_t n = std::min<std::size_t>(points.size() & ~std::size_t{1}, 4);
  for (std::size_t i = 0; i + 1 < n; i += 2) {
    Fixplane f;
    f.a = {points[i].x, 0.0f, points[i].z};
    f.b = {points[i + 1].x, 0.0f, points[i + 1].z};
    const float len = length(f.b - f.a);
    if (!(len > 0.0f)) continue;
    f.normal = unit(cross(f.b - f.a, Vec3{0.0f, 10.0f, 0.0f}));
    f.offset = dot(f.normal, f.a);
    f.inverseLength = 1.0f / len;
    fixplanes_.push_back(f);
  }
}

float RiderPhysics::fixplaneDistance(std::size_t i, Vec3 p) const noexcept {
  // FUN_1009dcb0: distance across the plane; past the segment's ends (the foot point farther than
  // 1.01 lengths from the two points together) it does not count.
  if (i >= fixplanes_.size()) return FLT_MAX;
  const Fixplane& f = fixplanes_[i];
  const float d = dot(f.normal, p) - f.offset;
  const Vec3 q{p.x - d * f.normal.x, 0.0f, p.z - d * f.normal.z};
  if ((length(q - f.a) + length(f.b - q)) * f.inverseLength > 1.01f) return FLT_MAX;
  return d;
}

float RiderPhysics::referenceSpeed() const noexcept {
  return (settings_.halfpipe ? generic_.halfpipe_reference_speed : generic_.reference_speed) *
         board_.speed_compesation_scale;
}

float RiderPhysics::referenceFactor() const noexcept {
  return settings_.halfpipe ? generic_.halfpipe_reference_speed_factor : generic_.reference_speed_factor;
}

float RiderPhysics::gripFalloff(float speed) const noexcept {
  return clampedRamp(speed, generic_.canting_damping_start_speed, 1.0f, generic_.canting_damping_end_speed,
                     generic_.max_canting_damping);
}

void RiderPhysics::updateLandingTarget(const Ground* ground) {
  // FUN_10096ef0 / FUN_10096d80, run by the controller before the physics: on the snow the target is
  // straight down; high enough in the air, the point landing_reacting_time ahead (and a bit lower) is
  // checked, and when it is under the ground the target becomes that ground's down normal.
  if (!airborne_) {
    airTarget_ = {0.0f, 1.0f, 0.0f};
    return;
  }
  if (!ground || clearance_ < generic_.landing_start_height) return;
  const float t = generic_.landing_reacting_time;
  const Vec3 p = body_.position() + body_.velocity() * t +
                 Vec3{0.0f, t * t * settings_.gravity + generic_.landing_prediction_offset, 0.0f};
  if (ground->height(p.x, p.z) < p.y) airTarget_ = ground->normal(p.x, p.z) * -1.0f;
}

void RiderPhysics::step(const RiderInput& in, const Ground* ground) {
  const float m = player_.mass;
  const float dt = settings_.dt;
  bool riding = !in.fallen && !in.trickSpin;  // FUN_10096ca0
  events_ = {};
  updateLandingTarget(ground);

  // 1. The board points follow the pose, smoothed (the first tick after a reset takes them as they are).
  for (std::size_t i = 0; i < 3; ++i)
    points_[i] = firstTick_ ? boardTarget_[i] : boardTarget_[i] * kPointSmoothing + points_[i] * (1.0f - kPointSmoothing);
  firstTick_ = false;

  // 2. Speed compensation (FUN_100161f0 at the top of the tick): while moving downwards (v.y > 0, Y
  //    down), |P| = m * (f * vref + (1 - f) * |v|), i.e. the speed closes the fraction f of its gap to
  //    vref. v is the velocity of the last integrate / repose, as in the game.
  const Vec3 v = body_.velocity();
  const float speed = length(v);
  if (riding && v.y > 0.0f) {
    const float f = referenceFactor();
    body_.setMomentumMagnitude(m * referenceSpeed() * f + speed * m * (1.0f - f));
  }

  // 2b. Halfpipe (FUN_1009d970, in the air): near a fixplane, a spring and damper impulse along its
  //     normal pulls the rider onto it (hjf_p_factor per metre, hjf_d_factor per m/s, times m).
  //     The game also runs a rotation helper here (FUN_10080bb0, not decoded).
  if (settings_.halfpipe && airborne_ && !fixplanes_.empty()) {
    fixplaneHit_ = false;
    for (std::size_t i = 0; i < fixplanes_.size(); ++i) {
      const float d = fixplaneDistance(i, body_.position());
      if (d < -generic_.hjf_plane_neg_width || d > generic_.hjf_plane_pos_width) continue;
      const Vec3& n = fixplanes_[i].normal;
      const float j = (generic_.hjf_p_factor * d + dot(n, body_.velocity()) * generic_.hjf_d_factor) * m;
      body_.addImpulse(n * j);
      fixplaneHit_ = true;
      fixplaneNormal_ = n;
      break;
    }
  }

  // 3. Forces through the centre of mass, and the steering torques.
  const Mat3 r0 = body_.rotation();
  Vec3 friction, grip;
  float turn = 0.0f, flip = 0.0f, damping;
  if (airborne_) {
    // Linear air drag (air_fluid_friction_coeff, or _fall while fallen).
    const float k = in.fallen ? generic_.air_fluid_friction_coeff_fall : generic_.air_fluid_friction_coeff;
    friction = v * -k;
    // Turning and flipping need the air-control factor (0 unless its button is held).
    turn = generic_.board_dir_scale_air * in.steer * in.airControl;
    flip = generic_.updown_dir_scale * in.updown * in.airControl;
    damping = kAirSpinDamping;
  } else {
    const Vec3 at = body_.position();
    const MaterialPhysics mat = ground ? ground->material(at.x, at.z) : MaterialPhysics{};
    float coulomb, fluid;
    if (!in.fallen) {
      coulomb = board_.norm_friction_scale * generic_.normal_friction_coeff * mat.friction_factor;
      fluid = player_.fluid_friction_coeff * mat.fluid_friction_factor;
    } else {
      coulomb = generic_.fall_friction_factor_norm * board_.norm_friction_scale * generic_.normal_friction_coeff;
      fluid = generic_.fall_friction_factor_fluid * player_.fluid_friction_coeff;
    }
    if (in.squat) fluid *= generic_.squat_fluid_friction_factor;
    coulomb *= m * settings_.gravity;  // weighted by m g, not by the contact force
    friction = v * -fluid + unit(v * -1.0f) * coulomb;

    if (riding) {
      // Edge grip: damps the velocity along the board's across axis (the model x axis turned about the
      // model y axis by the steering angle), harder on an edge, weaker at speed.
      const Vec3 across = spin(column(r0, 1) * (generic_.board_dir_scale * in.steer)) * column(r0, 0);
      const float edge = std::fabs(in.canting);
      const float coeff = settings_.halfpipe
                              ? generic_.halfpipe_board_canting_friction_coeff * std::sin(edge) +
                                    generic_.halfpipe_board_friction_coeff
                              : (generic_.board_canting_friction_coeff * std::sin(edge) + generic_.board_friction_coeff) *
                                    settings_.gripFactor;
      const float scale = gripFalloff(speed) * m * generic_.board_friction_scale;
      const float dir = board_.dir_friction_scale * mat.direction_friction_factor;
      grip = across * -(coeff * scale * dot(across, v) * dir);
    }
    // Carving turns the rider about its down axis, less at speed (the grip's falloff).
    turn = in.steer * gripFalloff(speed) * generic_.board_dir_scale;
    damping = kGroundSpinDamping;
  }
  // The torques are angular momentum targets: what was added before (decayed with the damping) is
  // topped up to m * turning_factor * the input, about the down axis (turning) and the left axis
  // (flipping); then L itself is damped.
  const float limit = m + m;
  turnAccum_ = turnAccum_ * damping;
  const Vec3 turnDelta = column(r0, 1) * (m * generic_.turning_factor * turn) - turnAccum_;
  body_.addAngularMomentum(turnDelta);
  body_.clampAngularMomentum(limit);
  turnAccum_ = turnAccum_ + turnDelta;
  flipAccum_ = flipAccum_ * damping;
  const Vec3 flipDelta = column(r0, 0) * -(m * generic_.turning_factor * flip) - flipAccum_;
  body_.addAngularMomentum(flipDelta);
  body_.clampAngularMomentum(limit);
  flipAccum_ = flipAccum_ + flipDelta;
  body_.setAngularMomentum(body_.angularMomentum() * damping);

  const Vec3 gravity{0.0f, m * settings_.gravity, 0.0f};
  forces_ = {friction, grip, gravity};
  const Vec3 list[3] = {friction, grip, gravity};
  body_.integrate(list, dt);
  body_.clampAngularMomentum(limit);

  // 3b. Objects: the outline swept from last tick to this one; the first hit is resolved at its time.
  RiderInput req = in;  // a hard hit makes the rider fall within this tick
  objectDepth_.fill(kNoDepth);
  if (collision_ && !collision_->empty()) {
    collideObjects(list, req);
    riding = !req.fallen && !req.trickSpin;
  }

  // 4. Ground contact (the snow, and objects under the board points) and the pose rebuilt from the
  //    points.
  if (ground) {
    if (collision_ && !collision_->empty()) restingContact();
    contact(req, *ground, riding);
    if (events_.headHit) riding = false;
  }

  // 4b. A body left inside an object is pushed out (FUN_1009c670), before the jump.
  if (collision_ && !collision_->empty()) pushOut(ground);

  // 5. Jumps: the push lifts the body along its up axis without making that a velocity; the take-off
  //    is an impulse along it (stronger when the body is not being pressed into the snow) plus the spin
  //    and flip angular impulses.
  const Mat3 r1 = body_.rotation();
  const Vec3 down = column(r1, 1);
  if (in.jumpPush)
    body_.shift(down * -(generic_.jump_move_up / (generic_.jump_move_time_len * 100.0f)));
  if (in.jump > 0.0f) {
    // Player +0x4e0: a ramp from 1 at 0 to 0.2 at 8 m/s^2, clamped, of the filtered acceleration along
    // the down axis (negative: pressed upwards).
    const float factor = std::clamp(1.0f + 0.1f * dot(down, filteredAccel_), 0.2f, 1.0f);
    float s = in.jump * factor;
    if (s > 1.0f) s = 1.0f;
    if (s < generic_.jump_init_magnitude_factor) s = generic_.jump_init_magnitude_factor;
    body_.addImpulse(down * -(player_.max_jump_impulse * s));
    body_.addAngularMomentum(down * (m * in.spin * generic_.spin_scale));
    body_.addAngularMomentum(column(r1, 0) * (m * in.flip * generic_.flip_scale));
    body_.clampAngularMomentum(limit);
  }
  if (in.push != 0.0f) body_.addImpulse(column(r1, 2) * (m * in.push));

  // 6. The snapshot the next tick (and the animation) reads.
  body_.orthonormalize();
  filteredAccel_ = filteredAccel_ * (1.0f - kAccelFilter) + body_.acceleration() * kAccelFilter;
  if (ground) {
    lastClearance_ = clearance_;
    const Vec3 x = body_.position();
    clearance_ = ground->height(x.x, x.z) - x.y;
  }
}

void RiderPhysics::contact(const RiderInput& in, const Ground& ground, bool riding) {
  const float m = player_.mass;
  const float dt = settings_.dt;
  const Mat3 r = body_.rotation();
  const Vec3 x = body_.position();
  const Vec3 v = body_.velocity();
  const bool wasAirborne = airborne_;
  bool grounded = false;

  // FUN_1009c3e0 + FUN_1009c250 for each point (game order: nose, middle, tail, head; the order does not
  // matter on terrain alone). A point under the surface grounds the rider; it is pushed out along the
  // terrain normal, re-projected until the normal settles. Deeper than the 0.1 m skin it goes back to
  // the skin; inside it, only a point moving inwards is corrected, by depth * 10 * its inward speed * dt.
  std::array<Vec3, 4> p;
  std::array<bool, 4> touched{};
  for (std::size_t i = 0; i < 4; ++i) {
    p[i] = r * points_[i] + x;
    const float d = p[i].y - ground.height(p[i].x, p[i].z);
    const bool snow = d >= 0.0f;
    Vec3 n;
    float a = 0.0f;
    if (snow) {
      n = ground.normal(p[i].x, p[i].z);
      a = -n.y * d;
      for (int it = 0; it < 5; ++it) {
        const Vec3 q = n * a + p[i];
        const Vec3 n2 = ground.normal(q.x, q.z);
        const float agree = dot(n, n2);
        n = n2;
        a = -n.y * d;
        if (agree >= kNormalAgreement) break;
      }
    }
    // A board point inside an object (FUN_1009c5a0, from restingContact): the object's surface acts like
    // the snow's, and when both touch the deeper one wins (FUN_1009c250).
    const bool object = i < 3 && objectDepth_[i] < kNoDepth;
    if (object) {
      events_.objectContact = true;
      if (!snow || a <= objectDepth_[i]) {
        n = unit(objectNormal_[i]);
        a = objectDepth_[i];
      }
    }
    if (!snow && !object) continue;
    grounded = true;
    const float depth = std::clamp(a, 0.0f, kMaxDepth);
    float amount;
    if (depth <= kSkin) {
      const float vn = dot(n, v);
      if (vn > 0.0f) continue;
      amount = -vn * depth * kSkinStiffness * dt;
    } else {
      amount = depth - kSkin;
    }
    p[i] = n * amount + p[i];
    touched[i] = true;
  }
  events_.headHit = touched[3];
  if (events_.headHit) riding = false;  // FUN_100970b0: the head in the snow is a fall
  events_.boardContact = touched[0] || touched[1] || touched[2];
  const bool fallen = in.fallen || events_.headHit;
  if (fallen) {
    // A fallen rider's touching points are held back against the motion.
    const float k = std::min(length(v) * 0.00175f, 0.0025f);
    for (std::size_t i = 0; i < 4; ++i)
      if (touched[i]) p[i] = p[i] - v * k;
  }

  if (!grounded) {
    airborne_ = true;
    if (riding) {
      // Righting in the air: L is blended towards a small torque that turns the down axis onto the air
      // target (world down, or the landing surface's).
      const float torque = settings_.halfpipe ? kHalfpipeRightingTorque : kAirRightingTorque;
      const float keep = settings_.halfpipe ? kHalfpipeRightingKeep : kAirRightingKeep;
      // On a halfpipe the last fixplane's normal (turned down) replaces the target.
      const Vec3 target = settings_.halfpipe && fixplaneHit_ ? fixplaneNormal_ * -1.0f : airTarget_;
      const Vec3 axis = unit(cross(column(r, 1), target)) * (torque * m);
      body_.setAngularMomentum(axis * (1.0f - keep) + body_.angularMomentum() * keep);
      body_.clampAngularMomentum(m + m);
    }
    return;
  }

  // The pose from the corrected points.
  const Vec3 groundNormal = ground.normal(x.x, x.z);
  const Vec3 forwardBefore = column(r, 2);
  // The nose turns with the board: the rotation from the board axis before the correction to after.
  const Vec3 axisBefore = r * (points_[1] - points_[2]);
  const Vec3 axisAfter = (p[1] - p[2]) * 3.0f;
  const Vec3 forward = unit(forwardBefore * (1.0f - kForwardBlend) +
                            rotationBetween(axisBefore, axisAfter) * forwardBefore * kForwardBlend);
  Vec3 down = column(r, 1);
  if (events_.headHit || !riding) down = p[0] - p[3];
  if (riding) {
    // FUN_1009d760: the down axis drifts towards the vertical; steering into the slope's fall line
    // leans it towards the slope's normal instead.
    float lean = in.steer;
    const Vec3 into = groundNormal * -1.0f;
    if (dot(cross(into, Vec3{0.0f, 1.0f, 0.0f}), v) > 0.0f) lean = -lean;
    if (lean < 0.0f) lean = 0.0f;
    const Vec3 target = unit(into * (lean * kLeanIntoTurn) + Vec3{0.0f, 1.0f - lean * kLeanIntoTurn, 0.0f});
    down = unit(down * (1.0f - kDownBlend) + target * kDownBlend);
  }
  const Vec3 right = unit(cross(down, forward));
  down = cross(forward, right);
  const Mat3 rotation = fromColumns(right, down, forward);

  Vec3 target;
  if (riding) {
    // The middle board point lands on the average of the three corrected board points.
    target = (p[0] + p[1] + p[2]) * (1.0f / 3.0f) - rotation * points_[0];
  } else {
    // Fallen: the head and the middle point; one that did not touch is put back at its distance.
    const float dist = length(points_[3] - points_[0]);
    Vec3 head = p[3], middle = p[0];
    if (!touched[3]) {
      if (touched[0]) head = middle - down * dist;
    } else if (!touched[0]) {
      middle = head + down * dist;
    }
    target = (head + middle) * 0.5f - rotation * ((points_[3] + points_[0]) * 0.5f);
  }
  const Vec3 position = x * (1.0f - kPositionBlend) + target * kPositionBlend;

  if (wasAirborne) {
    // Landing: the momentum keeps the part along the ground (cubed); the loss, weighted by how far the
    // board points away from the direction of travel, is the impact the controller checks for a fall.
    events_.landed = true;
    const Vec3 tangential = cross(cross(groundNormal, v), groundNormal);
    float vt = length(tangential), vv = length(v);
    if (vt == 0.0f) vt = 0.01f;
    if (vv == 0.0f) vv = 0.01f;
    float f = vt / vv;
    if (f > 1.0f) f = 1.0f;
    else if (f < kLandingLossFloor) f = kLandingLossFloor;
    const Vec3 p0 = body_.momentum();
    body_.scaleMomentum(f);
    const Vec3 p1 = body_.momentum();
    body_.scaleMomentum(f * f);
    Vec3 impulse{(p1.x - p0.x) * 0.7f, p1.y - p0.y, (p1.z - p0.z) * 0.7f};
    const Vec3 forwardOnGround = unit(cross(cross(groundNormal, forwardBefore), groundNormal));
    const float c = dot(forwardOnGround, unit(v));
    impulse = impulse * (1.0f / (c * c * 0.4f + 0.6f));
    events_.landingImpulse = anim::transpose(r) * impulse * (1.0f / m);
  }
  body_.setPose(position, rotation);
  body_.clampAngularMomentum(m + m);
  airborne_ = false;
}

// ---- objects ----------------------------------------------------------------------------------

void RiderPhysics::collideObjects(std::span<const Vec3> forces, RiderInput& req) {
  const float m = player_.mass;
  const float dt = settings_.dt;
  const float limit = m + m;
  const Vec3 xs = body_.savedPosition(), x1 = body_.position();
  const Mat3 rs = body_.savedRotation(), r1 = body_.rotation();

  // FUN_1009cb10: the outline in the frame of the integrated body. The game's board matrix is the pose's,
  // in the world, built before the step from the body as it was then; so the outline's world position
  // is where the pose put the board, and the sweep runs from last tick's to this tick's.
  if (!outlineFresh_) outlinePrev_ = outline_;
  const Mat3 rt = anim::transpose(r1);
  for (std::size_t i = 0; i < kOutlinePoints.size(); ++i)
    outline_[i] = rt * (rs * (boardRotation_ * kOutlinePoints[i] + boardPosition_) + xs - x1);
  outline_[6] = kAboveOrigin;
  outline_[7] = kHeadPoint;
  if (outlineFresh_) {
    outlinePrev_ = outline_;
    outlineFresh_ = false;
  }
  std::array<Vec3, 8> from, to;
  for (std::size_t i = 0; i < 8; ++i) {
    from[i] = rs * outlinePrev_[i] + xs;
    to[i] = r1 * outline_[i] + x1;
  }

  // FUN_1009bef0 around the middle of the move; the first hit against the motion (n . v <= 0) wins.
  collision_->query((x1 + xs) * 0.5f, length(x1 - xs) * kSweepRadiusScale + kSweepRadiusBase, candidates_);
  const Vec3 v = body_.velocity();
  std::optional<SweepHit> hit;
  std::size_t hitShape = 0;
  float bestT = 1.0f;
  for (std::size_t index : candidates_) {
    const std::optional<SweepHit> h = sweep(collision_->shape(index), from, to);
    if (h && h->t < bestT && dot(h->normal, v) <= 0.0f) {
      bestT = h->t;
      hit = h;
      hitShape = index;
    }
  }
  if (!hit) return;

  // The impulse: along the unit normal, 1.1 times the normal speed plus 0.5 m/s (a little bounce), at
  // 0.2 times the contact point (the swept point at the time of impact, body frame).
  const Vec3 n = unit(hit->normal);
  Vec3 lever = lerp(outlinePrev_[hit->point], outline_[hit->point], hit->t) * kHitLever;
  const Vec3 impulse = n * ((dot(v, n) - kHitBounce) * m * kHitRestitution);
  events_.objectHit = true;
  events_.hitShape = hitShape;
  events_.hitPoint = hit->point;
  events_.hitImpulse = rt * impulse * (1.0f / m);
  // FUN_10096f60 at once: a hard hit is a fall (request +0x98) for the rest of this tick too.
  if (!req.fallen && length(events_.hitImpulse) * kImpactScale > generic_.fall_impulse_limit) {
    req.fallen = true;
    events_.hitFall = true;
  }
  // While riding the impulse turns the body only about its down axis' plane (no lever along y).
  if (!req.fallen && !req.trickSpin) lever.y = 0.0f;

  // Back to the start of the tick, forward to 3 ms before the hit, the impulse, then the rest of the tick
  // and 2 ms more, with the same forces.
  float first = hit->t * dt - kHitEarly;
  body_.undo();
  if (first > 0.0f) {
    body_.integrate(forces, first);
    body_.clampAngularMomentum(limit);
  } else {
    first = 0.0f;
  }
  float before = length(body_.velocity());
  if (before == 0.0f) before = 0.01f;
  body_.addImpulseAt(lever, impulse);
  body_.clampAngularMomentum(limit);
  float after = length(body_.velocity());
  if (after == 0.0f) after = 0.01f;
  // The momentum is scaled by the speed kept (so a hit costs that fraction twice: v is the impulse's,
  // P is scaled again).
  body_.scaleMomentum(std::clamp(after / before, 0.0f, 1.0f));
  body_.integrate(forces, dt - first + kHitLate);
  body_.clampAngularMomentum(limit);
}

void RiderPhysics::restingContact() {
  // FUN_1009cc30: for the three board points, a ray from the point towards the body origin, 2 radius +
  // 3.1 m long: inside an object (odd crossings), the nearest crossing is the depth (in the object's
  // unscaled units) and its triangle the surface.
  objectDepth_.fill(kNoDepth);
  const Vec3 x = body_.position();
  const Mat3 r = body_.rotation();
  collision_->query(x, kRestingQueryRadius, candidates_);
  for (std::size_t index : candidates_) {
    const CollisionShape& s = collision_->shape(index);
    const Vec3 d = s.center - x;
    const float reach = s.radius + kNearObjectMargin;
    if (dot(d, d) > reach * reach) continue;
    const float len = 2.0f * s.radius + kRayLengthBase;
    for (std::size_t i = 0; i < 3; ++i) {
      const RayHit h = castRay(s, r * points_[i] + x, r * (unit(points_[i] * -1.0f) * len));
      if (!h.inside()) continue;
      const float depth = h.distance / s.scale;
      if (depth < objectDepth_[i]) {
        objectDepth_[i] = depth;
        objectNormal_[i] = h.normal;
      }
    }
  }
}

bool RiderPhysics::insideObjects(Vec3* direction, const Ground* ground) {
  // FUN_1009c670: the eight outline points (this tick's, with the body as it is now), each with a ray
  // straight down (slightly skewed), 2 radius + 3.1 m long; the push direction is the normal of the
  // triangle nearest to their centroid, summed over the objects they are inside.
  const Vec3 x = body_.position();
  const Mat3 r = body_.rotation();
  std::array<Vec3, 8> pts;
  Vec3 centroid;
  for (std::size_t i = 0; i < 8; ++i) {
    pts[i] = r * outline_[i] + x;
    centroid = centroid + pts[i] * 0.125f;
  }
  collision_->query(x, kRestingQueryRadius, candidates_);
  bool inside = false;
  Vec3 sum;
  for (std::size_t index : candidates_) {
    const CollisionShape& s = collision_->shape(index);
    const Vec3 d = s.center - x;
    const float reach = s.radius + kNearObjectMargin;
    if (dot(d, d) > reach * reach) continue;
    const Vec3 ray = kDownRay * (2.0f * s.radius + kRayLengthBase);
    bool in = false;
    for (const Vec3& p : pts)
      if (castRay(s, p, ray).inside()) {
        in = true;
        break;
      }
    if (!in) continue;
    inside = true;
    if (!direction) break;
    if (const std::optional<Vec3> nn = nearestNormal(s, centroid, ground)) sum = sum + *nn;
  }
  if (direction && inside) *direction = dot(sum, sum) > kTinySquared ? unit(sum) : Vec3{1.0f, 0.0f, 0.0f};
  return inside;
}

void RiderPhysics::pushOut(const Ground* ground) {
  // Steps of 0.2 m while still inside; a step that gets out is taken back and halved, five times, so the
  // body ends just inside the surface (in resting contact). The previous position moves along: the push
  // does not show up as velocity.
  Vec3 dir;
  if (outlineFresh_ || !insideObjects(&dir, ground)) return;
  Vec3 step = dir * kPushStep;
  int halvings = 0;
  for (int moves = 0; halvings < kPushHalvings && moves < kMaxPushSteps; ++moves) {
    body_.shift(step);
    if (!insideObjects(nullptr, ground)) {
      body_.shift(step * -1.0f);
      step = step * 0.5f;
      ++halvings;
    }
  }
  events_.pushedOut = true;
}

}  // namespace supreme::physics
