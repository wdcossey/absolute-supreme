#pragma once
// Small math types for the rider animation, in the game's conventions (to be promoted to core later).
//
// - Column vectors, 3x3 matrices stored row-major: v' = M * v, m[3 * row + col].
// - Quaternions are (w, x, y, z), as the game stores them.
// - float throughout, like the game (it computes in x87 but stores every value as a float).
#include <cmath>
#include <cstddef>

namespace supreme::anim {

struct Vec3 {
  float x = 0.0f, y = 0.0f, z = 0.0f;

  float& operator[](std::size_t i) noexcept { return i == 0 ? x : (i == 1 ? y : z); }
  float operator[](std::size_t i) const noexcept { return i == 0 ? x : (i == 1 ? y : z); }
};

constexpr Vec3 operator+(Vec3 a, Vec3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec3 operator-(Vec3 a, Vec3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec3 operator*(Vec3 a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
constexpr float dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float length(Vec3 a) noexcept { return std::sqrt(dot(a, a)); }
constexpr Vec3 cross(Vec3 a, Vec3 b) noexcept {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// a * (1 - t) + b * t, the game's V3_S_Mul_V3_S_Mul_Add(a, 1 - t, b, t).
constexpr Vec3 lerp(Vec3 a, Vec3 b, float t) noexcept { return a * (1.0f - t) + b * t; }

struct Quat {
  float w = 1.0f, x = 0.0f, y = 0.0f, z = 0.0f;
};

constexpr float dot(const Quat& a, const Quat& b) noexcept { return a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z; }

struct Mat3 {
  float m[9] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};

  float& operator()(int row, int col) noexcept { return m[3 * row + col]; }
  float operator()(int row, int col) const noexcept { return m[3 * row + col]; }
};

constexpr Mat3 operator*(const Mat3& a, const Mat3& b) noexcept {
  Mat3 r;
  for (int row = 0; row < 3; ++row)
    for (int col = 0; col < 3; ++col)
      r.m[3 * row + col] =
          a.m[3 * row] * b.m[col] + a.m[3 * row + 1] * b.m[3 + col] + a.m[3 * row + 2] * b.m[6 + col];
  return r;
}

constexpr Mat3 transpose(const Mat3& a) noexcept {
  return {{a.m[0], a.m[3], a.m[6], a.m[1], a.m[4], a.m[7], a.m[2], a.m[5], a.m[8]}};
}

constexpr Vec3 operator*(const Mat3& a, Vec3 v) noexcept {
  return {a.m[0] * v.x + a.m[1] * v.y + a.m[2] * v.z, a.m[3] * v.x + a.m[4] * v.y + a.m[5] * v.z,
          a.m[6] * v.x + a.m[7] * v.y + a.m[8] * v.z};
}

// HMG_HTL_2!M3x3_S_S_S_Rot_ZYX(m, rz, ry, rx): R = Rz(rz) * Ry(ry) * Rx(rx) (3ds Max Euler XYZ).
inline Mat3 rotZYX(float rz, float ry, float rx) noexcept {
  const float cz = std::cos(rz), sz = std::sin(rz);
  const float cy = std::cos(ry), sy = std::sin(ry);
  const float cx = std::cos(rx), sx = std::sin(rx);
  return {{cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx,  //
           sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx,  //
           -sy, cy * sx, cy * cx}};
}

// HMG_HTL_2!M3x3_S_S_Rot_ZY(m, rz, ry): R = Rz(rz) * Ry(ry).
inline Mat3 rotZY(float rz, float ry) noexcept { return rotZYX(rz, ry, 0.0f); }

// Matrix -> quaternion as HMG_BNI does it (0x10005230): the w branch when the trace is >= 0,
// otherwise the branch of the largest diagonal element (first one on ties).
inline Quat quatFromMatrix(const Mat3& m) noexcept {
  const float trace = m.m[0] + m.m[4] + m.m[8];
  Quat q;
  if (trace >= 0.0f) {
    const float s = std::sqrt(trace + 1.0f);
    const float k = 0.5f / s;
    q.w = 0.5f * s;
    q.x = (m.m[7] - m.m[5]) * k;
    q.y = (m.m[2] - m.m[6]) * k;
    q.z = (m.m[3] - m.m[1]) * k;
    return q;
  }
  int i = 0;
  if (m.m[4] > m.m[0]) i = 1;
  if (m.m[8] > m.m[4 * i]) i = 2;
  const int j = (i + 1) % 3, k = (i + 2) % 3;
  const float s = std::sqrt(m.m[4 * i] - m.m[4 * j] - m.m[4 * k] + 1.0f);
  const float h = 0.5f / s;
  float v[3];
  v[i] = 0.5f * s;
  v[j] = (m.m[3 * j + i] + m.m[3 * i + j]) * h;
  v[k] = (m.m[3 * k + i] + m.m[3 * i + k]) * h;
  q.w = (m.m[3 * k + j] - m.m[3 * j + k]) * h;
  q.x = v[0];
  q.y = v[1];
  q.z = v[2];
  return q;
}

// Quaternion -> matrix (HMG_BNI 0x100053b0, the standard formula for a unit quaternion).
inline Mat3 matrixFromQuat(const Quat& q) noexcept {
  const float w = q.w, x = q.x, y = q.y, z = q.z;
  return {{1 - 2 * y * y - 2 * z * z, 2 * x * y - 2 * w * z, 2 * x * z + 2 * w * y,  //
           2 * x * y + 2 * w * z, 1 - 2 * x * x - 2 * z * z, 2 * y * z - 2 * w * x,  //
           2 * x * z - 2 * w * y, 2 * y * z + 2 * w * x, 1 - 2 * x * x - 2 * y * y}};
}

// The game's quaternion blend (Sequence::Get_Frame_Time, Frame Interpolate, Sequence::Optimize):
// a * (1 - t) + b * (+-t), the sign picking the shorter arc, then normalised. No slerp.
inline Quat nlerp(const Quat& a, const Quat& b, float t) noexcept {
  const float tb = dot(a, b) < 0.0f ? -t : t;
  const float ta = 1.0f - t;
  Quat q{a.w * ta + b.w * tb, a.x * ta + b.x * tb, a.y * ta + b.y * tb, a.z * ta + b.z * tb};
  const float n2 = dot(q, q);
  if (n2 > 0.0f) {
    const float inv = 1.0f / std::sqrt(n2);
    q.w *= inv;
    q.x *= inv;
    q.y *= inv;
    q.z *= inv;
  }
  return q;
}

// A rigid transform: p' = rotation * p + translation. (A mirrored output frame has det(rotation) = -1.)
struct Transform {
  Mat3 rotation;
  Vec3 translation;

  Vec3 apply(Vec3 p) const noexcept { return rotation * p + translation; }
};

// Supreme_Game 0x100d2eb0: moves x toward target by at most step (step >= 0). All the morph
// states' "speeds" are steps of this per simulation tick.
inline void approach(float& x, float target, float step) noexcept {
  const float d = target - x;
  if (std::fabs(d) > step)
    x += d > 0.0f ? step : -step;
  else
    x = target;
}

}  // namespace supreme::anim
