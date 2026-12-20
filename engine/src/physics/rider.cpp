#include "physics/rider.hpp"

#include <cmath>

#include "level/level.hpp"
#include "level/materials.hpp"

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

// FUN_100d2f00 + FUN_1009bc40: a line through (x0, y0) and (x1, y1), clamped to [min(y), max(y)].
float clampedRamp(float x, float x0, float y0, float x1, float y1) noexcept {
  const float slope = (y1 - y0) / (x1 - x0);
  const float v = x * slope + (y0 - slope * x0);
  const float lo = y0 < y1 ? y0 : y1, hi = y0 < y1 ? y1 : y0;
  return v > hi ? hi : (v < lo ? lo : v);
}

// [I] a box of 0.5 x 1.8 x 0.3 m: the game builds the inertia as diag(...) * mass / 12 (0x1016aca4) from
// a vector we have not traced. Rotation is not simulated in phase 1, so it does not matter yet.
Vec3 inertiaFor(float mass) noexcept {
  const float k = mass / 12.0f;
  return {k * (1.8f * 1.8f + 0.3f * 0.3f), k * (0.5f * 0.5f + 0.3f * 0.3f), k * (0.5f * 0.5f + 1.8f * 1.8f)};
}

}  // namespace

// ---- the tick ---------------------------------------------------------------------------------

RiderPhysics::RiderPhysics(const GenericPhysics& generic, const PlayerPhysics& player, const BoardPhysics& board,
                           RiderSettings settings)
    : generic_(generic), player_(player), board_(board), settings_(settings) {
  reset({}, Mat3{}, {}, true);
}

void RiderPhysics::reset(Vec3 position, const Mat3& rotation, Vec3 velocity, bool airborne) {
  body_.reset(player_.mass, inertiaFor(player_.mass), position, rotation, velocity);
  airborne_ = airborne;
  forces_ = {};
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

void RiderPhysics::step(const RiderInput& in, const Ground* ground) {
  const float m = player_.mass;
  const float dt = settings_.dt;
  const bool riding = !in.fallen && !in.trickSpin;  // FUN_10096ca0

  // 1. Speed compensation (FUN_100161f0 at the top of the tick): while moving downwards (v.y > 0, Y
  //    down), |P| = m * (f * vref + (1 - f) * |v|), i.e. the speed closes the fraction f of its gap to
  //    vref. v is the velocity of the last integrate / repose, as in the game.
  const Vec3 v = body_.velocity();
  const float speed = length(v);
  if (riding && v.y > 0.0f) {
    const float f = referenceFactor();
    body_.setMomentumMagnitude(m * referenceSpeed() * f + speed * m * (1.0f - f));
  }

  // 2. Forces, all through the centre of mass.
  Vec3 friction, grip;
  if (airborne_) {
    // Linear air drag (air_fluid_friction_coeff, or _fall while fallen).
    const float k = in.fallen ? generic_.air_fluid_friction_coeff_fall : generic_.air_fluid_friction_coeff;
    friction = v * -k;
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
    Vec3 back = v * -1.0f;
    const float b2 = dot(back, back);
    back = b2 > kTinySquared ? back * (1.0f / std::sqrt(b2)) : Vec3{};
    friction = v * -fluid + back * coulomb;

    if (riding) {
      // Edge grip: damps the velocity along the board's across axis (the model x axis turned about the
      // model y axis by the steering angle), harder on an edge, weaker at speed.
      const Mat3& r = body_.rotation();
      const Vec3 across = spin(column(r, 1) * (generic_.board_dir_scale * in.steer)) * column(r, 0);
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
  }
  const Vec3 gravity{0.0f, m * settings_.gravity, 0.0f};
  forces_ = {friction, grip, gravity};

  const Vec3 list[3] = {friction, grip, gravity};
  body_.integrate(list, dt);
  body_.clampAngularMomentum(m + m);

  // 3. Ground contact (phase-1 stand-in): the contact point is rideHeight below the body origin. When it
  //    is under the surface, push it out along the surface normal (as FUN_1009c3e0 does with the board
  //    points), move the body 80 % of the way there (the game blends 0.2 * position + 0.8 * target) and
  //    let the move set the new velocity direction, keeping |P| (FUN_10015dc0).
  if (ground) {
    const Vec3 x = body_.position();
    const float depth = x.y + settings_.rideHeight - ground->height(x.x, x.z);  // > 0: below (Y down)
    if (depth >= 0.0f) {
      const Vec3 n = ground->normal(x.x, x.z);
      const Vec3 target = x + n * (depth * -n.y);  // the perpendicular depth on a plane
      body_.setPose(x * 0.2f + target * 0.8f, body_.rotation());
      airborne_ = false;
    } else {
      airborne_ = true;
    }
  }
  body_.orthonormalize();
}

}  // namespace supreme::physics
