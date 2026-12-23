#pragma once
// The playable rider (--ride): the game's physics (physics/rider.hpp) at a fixed 100 Hz, fed by the
// keyboard device and the player controller (physics/control.hpp), drawing through RiderView with the
// controller's state as the animation request. The board frame of each tick's pose goes back to the
// physics, as in the game. The level's object space models are the collision world.
#include <memory>
#include <string>

#include "core/vfs.hpp"
#include "level/level.hpp"
#include "physics/collision.hpp"
#include "physics/control.hpp"
#include "physics/recovery.hpp"
#include "physics/rider.hpp"
#include "physics/tuning.hpp"
#include "viewer/rider_view.hpp"

namespace supreme::viewer {

class RideSession {
 public:
  // Reads the tuning (plrgencnf, the rider's plrcnf, the board) and puts the rider at the course start.
  RideSession(const GameFs& fs, const level::Level& level, RiderView& view);

  void restart();                        // back to the course start, standing still
  void tick(const physics::Keys& keys);  // one 10 ms tick
  double seconds() const { return static_cast<double>(ticks_) * physics::kTickSeconds; }
  std::string status() const;
  const physics::RiderPhysics& physics() const { return *rider_; }
  const physics::Controller& controller() const { return controller_; }

 private:
  void putOnFeet(float x, float z, physics::Vec3 direction);

  const level::Level& level_;
  RiderView& view_;
  physics::GenericPhysics generic_;
  physics::PlayerPhysics player_;
  physics::BoardPhysics board_;
  physics::LevelGround ground_;
  physics::CollisionWorld collision_;
  physics::SafetySplines safety_;      // where a fall puts the rider back (recovery.hpp)
  physics::RecoveryTracker recovery_;
  std::string lastHit_;        // the last object hit, for the status line
  long long lastHitTick_ = -1;
  std::unique_ptr<physics::RiderPhysics> rider_;
  physics::KeyboardDevice keyboard_;
  physics::Controller controller_;
  long long ticks_ = 0;
  // The current flight, for the "in the air" line: ticks up, whether a jump started it, where.
  long long lastJumpTick_ = -1;
  int airTicks_ = 0;
  bool airFromJump_ = false;
  float airTop_ = 0.0f;
  physics::Vec3 airFrom_;
};

}  // namespace supreme::viewer
