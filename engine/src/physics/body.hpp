#pragma once
// The rider's rigid body, as the game keeps it (player +0x208; integrator FUN_100158b0, see
// engine/docs/physics.md). State: position x, rotation R (model -> world, row-major), linear momentum P
// and angular momentum L; the velocity v = P / m and the angular velocity w = R I^-1 R^T L are derived
// when the body is integrated or reposed, and kept as the game keeps them (they can lag P after
// setMomentumMagnitude, which is what the next tick then reads).
//
// One integration step (semi-implicit Euler, forces through the centre of mass, no torque):
//   P += F dt;  v = P / m;  a = F / m;  w = R I^-1 R^T L;  x += v dt;  R += dt [w]x R
// Torques reach the body as changes of L (addAngularMomentum), as in the game.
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

  // FUN_10015dc0: places the body after the last integrate and derives the motion from the change
  // since the state before it: v = (x - x_before) / dt_last, a = (m v - P_before) / (m dt_last); P keeps
  // the magnitude it had and takes the new direction. The angular velocity comes from the rotation
  // change, w = vee((R - R_before) / dt_last * R^T), and L = R I R^T w.
  void setPose(Vec3 position, const Mat3& rotation);

  // FUN_100161f0: scales P to the given magnitude (kg m/s); nothing when P is about zero. v is left
  // as it was, like the game.
  void setMomentumMagnitude(float magnitude);
  // FUN_10016030 (linear part): adds an impulse (kg m/s) through the centre of mass; updates v.
  void addImpulse(Vec3 impulse);
  // FUN_10016030: an impulse J at the point r of the body frame: P += J, L += r x (R^T J), then v and w
  // updated. As in the game the torque is taken in the body frame and added to L as it is.
  void addImpulseAt(Vec3 r, Vec3 impulse);
  // FUN_10016170: adds angular momentum; updates w.
  void addAngularMomentum(Vec3 l);
  // Sets L (the game scales and blends +0xbc directly); updates w.
  void setAngularMomentum(Vec3 l);
  // Sets the angular velocity (and L = R I R^T w), for starting a body from recorded motion.
  void setAngularVelocity(Vec3 w);
  // P *= s (the landing scales +0xb0 directly). v is left as it was.
  void scaleMomentum(float s);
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
  const Vec3& acceleration() const noexcept { return a_; }  // +0x18
  const Vec3& inertia() const noexcept { return inertia_; }  // model-space diagonal
  float lastDt() const noexcept { return lastDt_; }
  // The state before the last integrate (+0x120 position, +0x12c rotation in the copy).
  const Vec3& savedPosition() const noexcept { return savedX_; }
  const Mat3& savedRotation() const noexcept { return savedR_; }

  void setPosition(Vec3 x) noexcept { x_ = x; }
  // Moves the body and the remembered previous position together (the jump push: the move does not
  // show up as velocity in the next setPose).
  void shift(Vec3 d) noexcept {
    x_ = x_ + d;
    savedX_ = savedX_ + d;
  }
  void setRotation(const Mat3& r) noexcept { r_ = r; }

 private:
  void updateAngularVelocity();

  float mass_ = 1.0f, inverseMass_ = 1.0f;
  Vec3 inertia_{1.0f, 1.0f, 1.0f}, inverseInertia_{1.0f, 1.0f, 1.0f};  // model-space diagonals
  Vec3 x_, p_, l_, v_, w_, a_;
  Mat3 r_;
  float lastDt_ = 0.01f;
  // Before the last integrate (+0xd0 ... +0x164).
  Vec3 savedX_, savedP_, savedL_, savedV_, savedW_;
  Mat3 savedR_;
};

}  // namespace supreme::physics
