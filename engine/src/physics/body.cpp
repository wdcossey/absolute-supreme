#include "physics/body.hpp"

#include <cmath>

namespace supreme::physics {
namespace {

Vec3 hadamard(Vec3 a, Vec3 b) noexcept { return {a.x * b.x, a.y * b.y, a.z * b.z}; }

// The cross-product matrix of w: star(w) * v = w x v.
Mat3 star(Vec3 w) noexcept { return {{0.0f, -w.z, w.y, w.z, 0.0f, -w.x, -w.y, w.x, 0.0f}}; }

Vec3 inverseOrZero(Vec3 d) noexcept {
  return {d.x != 0.0f ? 1.0f / d.x : 0.0f, d.y != 0.0f ? 1.0f / d.y : 0.0f, d.z != 0.0f ? 1.0f / d.z : 0.0f};
}

}  // namespace

void RigidBody::reset(float mass, Vec3 inertiaDiagonal, Vec3 position, const Mat3& rotation, Vec3 velocity) {
  mass_ = mass;
  inverseMass_ = mass != 0.0f ? 1.0f / mass : 0.0f;
  inertia_ = inertiaDiagonal;
  inverseInertia_ = inverseOrZero(inertiaDiagonal);
  x_ = position;
  r_ = rotation;
  p_ = velocity * mass;
  v_ = velocity;
  l_ = w_ = {};
  savedX_ = x_;
  savedR_ = r_;
  savedP_ = p_;
  savedL_ = l_;
  savedV_ = v_;
  savedW_ = w_;
}

void RigidBody::updateAngularVelocity() {
  // w = R I^-1 R^T L
  const Vec3 local = anim::transpose(r_) * l_;
  w_ = r_ * hadamard(inverseInertia_, local);
}

void RigidBody::integrate(std::span<const Vec3> forces, float dt) {
  savedX_ = x_;
  savedR_ = r_;
  savedP_ = p_;
  savedL_ = l_;
  savedV_ = v_;
  savedW_ = w_;
  Vec3 f;
  for (const Vec3& force : forces) f = f + force;
  p_ = f * dt + p_;
  v_ = p_ * inverseMass_;
  updateAngularVelocity();
  x_ = v_ * dt + x_;
  const Mat3 dr = star(w_) * r_;
  for (int i = 0; i < 9; ++i) r_.m[i] = r_.m[i] + dr.m[i] * dt;
  lastDt_ = dt;
}

void RigidBody::undo() {
  x_ = savedX_;
  r_ = savedR_;
  p_ = savedP_;
  l_ = savedL_;
  v_ = savedV_;
  w_ = savedW_;
}

void RigidBody::setPose(Vec3 position, const Mat3& rotation) {
  const float before = length(p_);
  const float inverseDt = 1.0f / lastDt_;
  x_ = position;
  r_ = rotation;
  v_ = (x_ - savedX_) * inverseDt;
  p_ = v_ * mass_;
  if (dot(p_, p_) > kTinySquared) p_ = p_ * (before / length(p_));
}

void RigidBody::setMomentumMagnitude(float magnitude) {
  const float p2 = dot(p_, p_);
  if (p2 > kTinySquared) p_ = p_ * (magnitude / std::sqrt(p2));
}

void RigidBody::addImpulse(Vec3 impulse) {
  p_ = p_ + impulse;
  v_ = p_ * inverseMass_;
}

void RigidBody::addAngularMomentum(Vec3 l) {
  l_ = l_ + l;
  updateAngularVelocity();
}

void RigidBody::clampAngularMomentum(float limit) {
  const float l2 = dot(l_, l_);
  if (limit * limit <= l2) l_ = l_ * (limit / std::sqrt(l2));
}

void RigidBody::orthonormalize() {
  // Rows in order: row 0 normalised, row 1 made orthogonal to it, row 2 to both.
  Vec3 a{r_.m[0], r_.m[1], r_.m[2]}, b{r_.m[3], r_.m[4], r_.m[5]}, c{r_.m[6], r_.m[7], r_.m[8]};
  a = a * (1.0f / length(a));
  b = b - a * dot(a, b);
  b = b * (1.0f / length(b));
  c = c - a * dot(a, c) - b * dot(b, c);
  c = c * (1.0f / length(c));
  r_ = {{a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z}};
}

}  // namespace supreme::physics
