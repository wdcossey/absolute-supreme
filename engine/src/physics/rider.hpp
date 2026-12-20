#pragma once
// The rider's physics tick (Supreme_Game.dll Player_Physics.cpp, FUN_10098360; engine/docs/physics.md).
//
// Phase 1 covers the rider's body as a rigid body under the game's forces:
//   - in the air: gravity and linear air drag (exact, [C]);
//   - on the snow: gravity, Coulomb friction (weighted by m g, not the contact force), linear fluid
//     friction and the edge grip across the board, with the material and board factors [C];
//   - every tick the speed is pulled towards a reference speed while the rider moves downwards [C].
// The ground contact is a phase-1 stand-in [I]: the game pushes four board points out of the terrain and
// rebuilds the body from them; here the body origin is held rideHeight above the B-spline ground.
// Rotation, steering torques, jumps, tricks, falls and object collisions come later.
#include <memory>
#include <vector>

#include "physics/body.hpp"
#include "physics/tuning.hpp"

namespace supreme::level {
struct Level;
}

namespace supreme::physics {

inline constexpr float kTickSeconds = 0.01f;  // [C] 0x10164024, the fixed 100 Hz tick
inline constexpr float kGravity = 9.81f;      // [C] 0x10169c48, m/s^2 along +y (Y is down)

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

// The rider's control request, the part the physics reads (the game's request object). Phase 1 takes
// them as given; the input mapping (Player_Human, AI_Player_Input) comes later.
struct RiderInput {
  float steer = 0.0f;      // +0x24: turn input; turns the grip axis by board_dir_scale * steer (rad)
  float canting = 0.0f;    // +0x28: edge angle (rad); the replay's control value (frame +0x68)
  bool squat = false;      // +0x38: crouched, the fluid friction times squat_fluid_friction_factor
  bool fallen = false;     // +0x98: fallen; fall friction, no grip, no reference-speed pull
  bool trickSpin = false;  // trick state with a spin / flip amount above 0.05 (FUN_10096ca0 false)
};

struct RiderSettings {
  bool halfpipe = false;      // the game's halfpipe flag: halfpipe_reference_speed and grip keys
  float rideHeight = 0.6f;    // [I] phase-1 contact: body origin this far above the ground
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

  // One 10 ms tick. With ground == nullptr the rider never touches anything (pure flight).
  void step(const RiderInput& input, const Ground* ground);

  const RigidBody& body() const noexcept { return body_; }
  RigidBody& body() noexcept { return body_; }
  bool airborne() const noexcept { return airborne_; }
  const RiderSettings& settings() const noexcept { return settings_; }
  RiderSettings& settings() noexcept { return settings_; }

  // The reference speed and the fraction of the gap closed per tick (player +0x420, +0x424, set at a
  // reset by FUN_10097b70 from the generic config and the board).
  float referenceSpeed() const noexcept;
  float referenceFactor() const noexcept;
  // Edge-grip falloff with speed (player +0x4f0): 1 up to canting_damping_start_speed, then linear to
  // max_canting_damping at canting_damping_end_speed, clamped.
  float gripFalloff(float speed) const noexcept;

  // The forces of the last tick (N), for tests and tools.
  struct Forces {
    Vec3 friction, grip, gravity;
  };
  const Forces& lastForces() const noexcept { return forces_; }

 private:
  GenericPhysics generic_;
  PlayerPhysics player_;
  BoardPhysics board_;
  RiderSettings settings_;
  RigidBody body_;
  bool airborne_ = true;
  Forces forces_;
};

// The rotation matrix of a rotation vector (angle = its length, right-handed): HMG_HTL_2!M3x3_V3_Spin.
Mat3 spin(Vec3 rotationVector) noexcept;

}  // namespace supreme::physics
