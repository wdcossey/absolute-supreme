#pragma once
// The rider's rigid body, as the game keeps it (player +0x208; integrator FUN_100158b0, see
// engine/docs/physics.md). State: position x, rotation R (model -> world, row-major), linear momentum P
// and angular momentum L; the velocity v = P / m and the angular velocity w = R I^-1 R^T L are derived
// when the body is integrated or reposed, and kept as the game keeps them (they can lag P after
// setMomentumMagnitude, which is what the next tick then reads).
//
// One integration step (semi-implicit Euler, forces through the centre of mass, no torque):
//   P += F dt;  v = P / m;  w = R I^-1 R^T L;  x += v dt;  R += dt [w]x R
#include <span>

#include "anim/math.hpp"

namespace supreme::physics {

using anim::Mat3;
using anim::Vec3;

// Below this squared length the game treats a vector as zero (0x10163fa0 = FLT_EPSILON).
inline constexpr float kTinySquared = 1.1920929e-7f;

class RigidBody {
 public:
  // Resets the body: inertia is a diagonal in model space (kg m^2), the velocity sets P = m v.
  void reset(float mass, Vec3 inertiaDiagonal, Vec3 position, const Mat3& rotation, Vec3 velocity);

  // FUN_100158b0: sums the forces, advances P, v, w, x and R by dt. Remembers the state before the
  // step for setPose / undo.
  void integrate(std::span<const Vec3> forces, float dt);
  // FUN_10015810: puts back the state from before the last integrate.
  void undo();

  // FUN_10015dc0 (linear part): places the body at x after the last integrate and derives the
  // velocity from the move since the state before it, v = (x - x_before) / dt_last; P keeps the
  // magnitude it had and takes the new direction. The rotation is set as given (its angular velocity
  // is not derived here: phase 1 does not simulate rotation).
  void setPose(Vec3 position, const Mat3& rotation);

  // FUN_100161f0: scales P to the given magnitude (kg m/s); nothing when P is about zero. v is left
  // as it was, like the game.
  void setMomentumMagnitude(float magnitude);
  // FUN_10016030 (linear part): adds an impulse (kg m/s) through the centre of mass; updates v.
  void addImpulse(Vec3 impulse);
  // FUN_10016170: adds angular momentum; updates w.
  void addAngularMomentum(Vec3 l);
  // FUN_100162a0: limits the length of L (the game passes 2 * mass).
  void clampAngularMomentum(float limit);
  // M3x3_Gram_Schmidt on the rotation (done once per tick in the game's snapshot).
  void orthonormalize();

  float mass() const noexcept { return mass_; }
  float inverseMass() const noexcept { return inverseMass_; }
  const Vec3& position() const noexcept { return x_; }
  const Mat3& rotation() const noexcept { return r_; }
  const Vec3& momentum() const noexcept { return p_; }
  const Vec3& angularMomentum() const noexcept { return l_; }
  const Vec3& velocity() const noexcept { return v_; }
  const Vec3& angularVelocity() const noexcept { return w_; }
  float lastDt() const noexcept { return lastDt_; }

  void setPosition(Vec3 x) noexcept { x_ = x; }
  void setRotation(const Mat3& r) noexcept { r_ = r; }

 private:
  void updateAngularVelocity();

  float mass_ = 1.0f, inverseMass_ = 1.0f;
  Vec3 inertia_{1.0f, 1.0f, 1.0f}, inverseInertia_{1.0f, 1.0f, 1.0f};  // model-space diagonals
  Vec3 x_, p_, l_, v_, w_;
  Mat3 r_;
  float lastDt_ = 0.01f;
  // Before the last integrate (+0xd0 ... +0x164).
  Vec3 savedX_, savedP_, savedL_, savedV_, savedW_;
  Mat3 savedR_;
};

}  // namespace supreme::physics
