#pragma once
// The rider's physics tick (Supreme_Game.dll Player_Physics.cpp, FUN_10098360; engine/docs/physics.md).
//
// The rider is one rigid body under the game's forces and torques:
//   - in the air: gravity and linear air drag; turning and flipping torques from the input (only while
//     the air-control button is held), angular damping, and a slow righting torque towards the
//     predicted landing surface;
//   - on the snow: gravity, Coulomb friction (weighted by m g, not the contact force), linear fluid
//     friction and the edge grip across the board, with the material and board factors; a turning
//     torque about the rider's down axis from the steering;
//   - every tick the speed is pulled towards a reference speed while the rider moves downwards.
// Ground contact works like the game's: three points under the board (nose, middle, tail, from a table
// in the board frame) and one at the head are pushed out of the terrain, and the body is rebuilt from
// the corrected points (its nose follows the board, its down axis drifts towards the vertical).
// Objects (setCollisionWorld): the board outline is swept against the level's space models and the
// first hit gets an impulse at its time of impact; board points inside an object rest on it like on the
// snow; a body left inside is pushed out (physics/collision.hpp).
// Not modelled yet: the halfpipe rotation helper, the rock-fall stumble, the edge-catch corrections for
// a lone nose / tail contact.
#include <array>
#include <memory>
#include <span>
#include <vector>

#include "physics/body.hpp"
#include "physics/tuning.hpp"

namespace supreme::level {
struct Level;
}

namespace supreme::physics {

class CollisionWorld;

inline constexpr float kTickSeconds = 0.01f;  // [C] 0x10164024, the fixed 100 Hz tick
inline constexpr float kGravity = 9.81f;      // [C] 0x10169c48, m/s^2 along +y (Y is down)

// The box the game takes the rider's inertia from (FUN_10097b70): I = diag(kInertiaBox) * m / 12, i.e.
// a 0.65 x 1.7 x 0.85 m box (width, height, length) [C].
inline constexpr Vec3 kInertiaBox{3.6125f, 1.145f, 3.3125f};

// Contact points [C]: three under the board (table 0x101c2548, board frame: x across, y down, z to the
// nose) and the head (body frame, set at a reset).
inline constexpr std::array<Vec3, 3> kBoardPoints{{{0.0f, 0.1f, 0.0f}, {0.0f, 0.1f, 0.42f}, {0.0f, 0.1f, -0.42f}}};
inline constexpr Vec3 kHeadPoint{0.0f, -0.6f, 0.0f};

// The points swept against objects [C]: the board outline (table 0x101c2500, board frame), then a point
// 0.1 m above the origin and the head (body frame, set at a reset by FUN_10097b70).
inline constexpr std::array<Vec3, 6> kOutlinePoints{{{0.14f, -0.13f, 0.55f},
                                                     {-0.14f, -0.13f, 0.55f},
                                                     {0.14f, -0.13f, -0.55f},
                                                     {-0.14f, -0.13f, -0.55f},
                                                     {0.2f, -0.13f, 0.0f},
                                                     {-0.2f, -0.13f, 0.0f}}};
inline constexpr Vec3 kAboveOrigin{0.0f, -0.1f, 0.0f};

// Impacts (landing, object hit; per kg, m/s) times this are compared with fall_impulse_limit and
// tumble_impulse_limit (FUN_10096f60, 0x1016aa78) [C].
inline constexpr float kImpactScale = 60.0f;

// What the rider stands on: the ground height (world y, Y down), its unit normal pointing up (negative
// y) and the material physics at (x, z).
class Ground {
 public:
  virtual ~Ground() = default;
  virtual float height(float x, float z) const = 0;
  virtual Vec3 normal(float x, float z) const;  // default: central differences of height()
  virtual MaterialPhysics material(float x, float z) const = 0;
};

// A tilted plane y = y0 + slopeX * x + slopeZ * z with one material (for tests).
class PlaneGround final : public Ground {
 public:
  PlaneGround(float y0, float slopeX, float slopeZ, MaterialPhysics material = {})
      : y0_(y0), sx_(slopeX), sz_(slopeZ), material_(material) {}
  float height(float x, float z) const override { return y0_ + sx_ * x + sz_ * z; }
  Vec3 normal(float, float) const override;
  MaterialPhysics material(float, float) const override { return material_; }

 private:
  float y0_, sx_, sz_;
  MaterialPhysics material_;
};

// A loaded level: the terrain's B-spline height (level::Terrain::sample) and the material map's two
// materials at the point, mixed by their weights (FUN_1009bd30: level 0 of the map).
class LevelGround final : public Ground {
 public:
  explicit LevelGround(const level::Level& level);
  float height(float x, float z) const override;
  Vec3 normal(float x, float z) const override;
  MaterialPhysics material(float x, float z) const override;

 private:
  const level::Level& level_;
  std::vector<MaterialPhysics> materials_;  // by material id; defaults where a config is missing
};

// The rider's control request, the part the physics reads (the game's request object, filled each tick
// by the controller: physics/control.hpp).
struct RiderInput {
  float steer = 0.0f;       // +0x24: turn input, -1..1 (times squat_control_factor while crouched)
  float canting = 0.0f;     // +0x28: edge angle (rad) for the grip; the controller sets steer / 2.
                            // The replays record it (frame +0x68).
  float updown = 0.0f;      // +0x2c: forward / back input, -1..1 (flip torque in the air)
  bool squat = false;       // +0x38: crouched, the fluid friction times squat_fluid_friction_factor
  bool fallen = false;      // +0x98: fallen; fall friction, no grip, no torques, no reference pull
  bool trickSpin = false;   // trick state with a spin / flip amount above 0.05 (FUN_10096ca0 false)
  float airControl = 0.0f;  // FUN_10097180: 0 unless the air-control button is held, else 1 (in a trick
                            // a ramp of the trick's spin and flip)
  bool jumpPush = false;    // +0x7c: the jump push is running (lifts the body jump_move_up in total)
  float jump = 0.0f;        // +0x80: > 0 on the tick of the take-off: jump strength 0..1
  float spin = 0.0f;        // +0x64: spin amount at take-off, -1..1
  float flip = 0.0f;        // +0x68: flip amount at take-off, -1..1
  float push = 0.0f;        // start push (FUN_1009dda0): an impulse of m * push (m/s) along the nose
};

struct RiderSettings {
  bool halfpipe = false;      // the game's halfpipe flag: halfpipe_reference_speed and grip keys
  // Depth of the board points below the body origin when no board frame is given (setBoardFrame): the
  // board frame sits at (0, rideHeight - 0.1, 0) in the body.
  float rideHeight = 0.6f;
  float gripFactor = 1.0f;    // +0x428: edge grip multiplier, 1 for people, 1.5 for AI riders
  float gravity = kGravity;
  float dt = kTickSeconds;
};

class RiderPhysics {
 public:
  RiderPhysics(const GenericPhysics& generic, const PlayerPhysics& player, const BoardPhysics& board = {},
               RiderSettings settings = {});

  // Puts the body at a state (position = the rider origin, i.e. the pelvis; rotation model -> world).
  void reset(Vec3 position, const Mat3& rotation, Vec3 velocity, bool airborne);
  // The game's own start (FUN_10097b70): origin start_height above the ground at (x, z), the down axis
  // vertical, the nose along the horizontal part of direction, speed along it.
  void resetOnGround(const Ground& ground, float x, float z, Vec3 direction, float speed);

  // The board frame in the body (rotation with unit columns, position in metres), from the current pose:
  // the contact points' depth follows it (FUN_10098360 reads the board matrix of the pose each tick).
  void setBoardFrame(const Mat3& rotation, Vec3 position);

  // The halfpipe's Fixplane_Point objects (positions, file order): each pair spans a vertical plane
  // through a lip; in the air near one (settings().halfpipe) a spring pulls the rider onto it and the
  // righting turns it towards the plane. 0, 2 or 4 points are used (an odd one is dropped).
  void setFixplanePoints(const std::vector<Vec3>& points);
  // Signed distance of p from fixplane i (0, 1) across the plane, or FLT_MAX past its ends / no plane.
  float fixplaneDistance(std::size_t i, Vec3 p) const noexcept;

  // The level's object collision shapes (not owned; nullptr = no objects).
  void setCollisionWorld(const CollisionWorld* world) noexcept { collision_ = world; }
  const CollisionWorld* collisionWorld() const noexcept { return collision_; }

  // One 10 ms tick. With ground == nullptr the rider never touches anything (pure flight).
  void step(const RiderInput& input, const Ground* ground);

  const RigidBody& body() const noexcept { return body_; }
  RigidBody& body() noexcept { return body_; }
  bool airborne() const noexcept { return airborne_; }
  const RiderSettings& settings() const noexcept { return settings_; }
  RiderSettings& settings() noexcept { return settings_; }
  const GenericPhysics& generic() const noexcept { return generic_; }
  const PlayerPhysics& player() const noexcept { return player_; }

  // The reference speed and the fraction of the gap closed per tick (player +0x420, +0x424, set at a
  // reset by FUN_10097b70 from the generic config and the board).
  float referenceSpeed() const noexcept;
  float referenceFactor() const noexcept;
  // Edge-grip and turning falloff with speed (player +0x4f0): 1 up to canting_damping_start_speed, then
  // linear to max_canting_damping at canting_damping_end_speed, clamped.
  float gripFalloff(float speed) const noexcept;

  // The contact points in the body frame (game order: middle, nose, tail, head).
  const std::array<Vec3, 4>& contactPoints() const noexcept { return points_; }
  // Height of the origin above the ground (player +0x398), updated each tick.
  float clearance() const noexcept { return clearance_; }
  // The down axis the air righting turns the rider towards (request +0x88): world down, or the
  // predicted landing surface's (FUN_10096d80).
  const Vec3& airTarget() const noexcept { return airTarget_; }

  // What happened in the last tick, for the controller.
  struct Events {
    bool headHit = false;     // the head point touched the snow: the game makes the rider fall
    bool landed = false;      // airborne before, on the snow now
    Vec3 landingImpulse;      // the landing's momentum loss per mass in the body frame (m/s),
                              // what FUN_10096f60 compares with fall_impulse_limit / 60
    bool boardContact = false;  // a board point was corrected (player +0x373)
    // Objects:
    bool objectHit = false;     // step 8: the outline hit an object (one hit per tick at most)
    std::size_t hitShape = 0;   // which shape (CollisionWorld index)
    std::size_t hitPoint = 0;   // which of the eight swept points
    Vec3 hitImpulse;            // R^T J / m (m/s, body frame), checked against the fall limits like a landing
    bool hitFall = false;       // the hit made the rider fall (|hitImpulse| * kImpactScale > fall_impulse_limit)
    bool objectContact = false; // a board point rests on an object (player +0x371)
    bool pushedOut = false;     // step 12 moved the body out of an object
  };
  const Events& events() const noexcept { return events_; }

  // The forces of the last tick (N), for tests and tools.
  struct Forces {
    Vec3 friction, grip, gravity;
  };
  const Forces& lastForces() const noexcept { return forces_; }

 private:
  void updateLandingTarget(const Ground* ground);
  void contact(const RiderInput& in, const Ground& ground, bool riding);
  // Step 8: the sweep and the impulse of the first hit, resolved at its time of impact; may set
  // req.fallen (a hard hit).
  void collideObjects(std::span<const Vec3> forces, RiderInput& req);
  // FUN_1009cc30: depth and normal of each board point inside an object (objectDepth_, objectNormal_).
  void restingContact();
  // FUN_1009c670: is one of the eight points inside an object; with direction, the push-out direction.
  bool insideObjects(Vec3* direction, const Ground* ground);
  // Step 12: steps of 0.2 m along the direction while inside, halving back five times.
  void pushOut(const Ground* ground);

  GenericPhysics generic_;
  PlayerPhysics player_;
  BoardPhysics board_;
  RiderSettings settings_;
  RigidBody body_;
  bool airborne_ = true;
  Forces forces_;
  Events events_;

  std::array<Vec3, 4> points_{};       // contact points, body frame (smoothed 0.25 / 0.75)
  std::array<Vec3, 3> boardTarget_{};  // the board points from the last board frame
  bool firstTick_ = true;              // the first tick after a reset takes the points as they are
  Vec3 turnAccum_, flipAccum_;         // +0x438, +0x444: torque already applied (angular momentum)
  Vec3 filteredAccel_;                 // +0x42c: 0.98 / 0.02 filtered acceleration
  Vec3 airTarget_{0.0f, 1.0f, 0.0f};   // request +0x88
  float clearance_ = 0.0f, lastClearance_ = 0.0f;  // +0x398, +0x39c

  struct Fixplane {
    Vec3 a, b;          // the two points, y = 0
    Vec3 normal;        // horizontal, (b - a) x up
    float offset = 0;   // normal . a
    float inverseLength = 0;
  };
  std::vector<Fixplane> fixplanes_;    // physics +0x460, +0x49c
  bool fixplaneHit_ = false;           // +0x45c: a plane acted in the last airborne tick
  Vec3 fixplaneNormal_;                // +0x450

  // Objects.
  const CollisionWorld* collision_ = nullptr;
  Mat3 boardRotation_;                 // the board frame in the body (setBoardFrame), full
  Vec3 boardPosition_;
  std::array<Vec3, 8> outline_{};      // the swept points in the body frame, this tick (+0xc0 buffers)
  std::array<Vec3, 8> outlinePrev_{};  // and last tick
  bool outlineFresh_ = true;           // first tick after a reset: last tick's = this tick's
  std::array<float, 3> objectDepth_{}; // +0xa4: depth of each board point in an object (FLT_MAX: none)
  std::array<Vec3, 3> objectNormal_{}; // +0x74
  std::vector<std::size_t> candidates_;
};

// The rotation matrix of a rotation vector (angle = its length, right-handed): HMG_HTL_2!M3x3_V3_Spin.
Mat3 spin(Vec3 rotationVector) noexcept;

// The rotation that turns direction a onto direction b (FUN_1009c0a0's spin; identity when they are
// within 5e-6 of each other or opposite).
Mat3 rotationBetween(Vec3 a, Vec3 b) noexcept;

}  // namespace supreme::physics
