#pragma once
// Small vector/matrix types for rendering. Matrices are column-major (OpenGL convention):
// m[c][r], and vectors are columns, so `proj * view * model * v`.
#include <cmath>

namespace supreme::render {

struct Vec3 {
  float x = 0, y = 0, z = 0;
  constexpr Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
  constexpr Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
  constexpr Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
  constexpr Vec3 operator-() const { return {-x, -y, -z}; }
  Vec3& operator+=(Vec3 o) { return *this = *this + o; }
};

constexpr float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(Vec3 v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalize(Vec3 v) {
  const float l = length(v);
  return l > 0 ? v * (1.0f / l) : Vec3{};
}

// Game world (Y down, x across the slope, z downhill) to the renderer's right-handed Y-up frame.
// Rotating 180 degrees about x keeps handedness: the rider faces +z with +x on the right and -y up,
// which maps to facing -Z with +X right and +Y up. See engine/README.md.
constexpr Vec3 fromGame(float x, float y, float z) { return {x, -y, -z}; }

struct Mat4 {
  float m[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};  // identity

  const float* data() const { return &m[0][0]; }

  Mat4 operator*(const Mat4& o) const {
    Mat4 r;
    for (int c = 0; c < 4; ++c)
      for (int row = 0; row < 4; ++row) {
        float s = 0;
        for (int k = 0; k < 4; ++k) s += m[k][row] * o.m[c][k];
        r.m[c][row] = s;
      }
    return r;
  }
  Vec3 transformPoint(Vec3 v) const {
    const float w = m[0][3] * v.x + m[1][3] * v.y + m[2][3] * v.z + m[3][3];
    const Vec3 p{m[0][0] * v.x + m[1][0] * v.y + m[2][0] * v.z + m[3][0],
                 m[0][1] * v.x + m[1][1] * v.y + m[2][1] * v.z + m[3][1],
                 m[0][2] * v.x + m[1][2] * v.y + m[2][2] * v.z + m[3][2]};
    return w != 0 && w != 1 ? p * (1.0f / w) : p;
  }

  static Mat4 translation(Vec3 t) {
    Mat4 r;
    r.m[3][0] = t.x;
    r.m[3][1] = t.y;
    r.m[3][2] = t.z;
    return r;
  }
  static Mat4 scale(float s) {
    Mat4 r;
    r.m[0][0] = r.m[1][1] = r.m[2][2] = s;
    return r;
  }
  // Right-handed perspective with depth in [-1, 1] (OpenGL); fovY in radians.
  static Mat4 perspective(float fovY, float aspect, float zNear, float zFar) {
    Mat4 r;
    const float f = 1.0f / std::tan(fovY * 0.5f);
    r.m[0][0] = f / aspect;
    r.m[1][1] = f;
    r.m[2][2] = (zFar + zNear) / (zNear - zFar);
    r.m[2][3] = -1.0f;
    r.m[3][2] = 2.0f * zFar * zNear / (zNear - zFar);
    r.m[3][3] = 0.0f;
    return r;
  }
  // Right-handed view matrix looking from eye towards target.
  static Mat4 lookAt(Vec3 eye, Vec3 target, Vec3 up) {
    const Vec3 f = normalize(target - eye);
    const Vec3 s = normalize(cross(f, up));
    const Vec3 u = cross(s, f);
    Mat4 r;
    r.m[0][0] = s.x;
    r.m[1][0] = s.y;
    r.m[2][0] = s.z;
    r.m[0][1] = u.x;
    r.m[1][1] = u.y;
    r.m[2][1] = u.z;
    r.m[0][2] = -f.x;
    r.m[1][2] = -f.y;
    r.m[2][2] = -f.z;
    r.m[3][0] = -dot(s, eye);
    r.m[3][1] = -dot(u, eye);
    r.m[3][2] = dot(f, eye);
    return r;
  }
};

// Free-flying camera: yaw around +Y, pitch up/down, in the renderer's Y-up frame.
struct FlyCamera {
  Vec3 position;
  float yaw = 0.0f;    // radians; 0 looks along -Z
  float pitch = 0.0f;  // radians; positive looks up
  float fovY = 1.0f;   // ~57 degrees

  Vec3 forward() const {
    return {-std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
  }
  Vec3 right() const { return {std::cos(yaw), 0.0f, -std::sin(yaw)}; }
  Mat4 view() const { return Mat4::lookAt(position, position + forward(), {0, 1, 0}); }
  void look(float dYaw, float dPitch) {
    yaw += dYaw;
    pitch += dPitch;
    const float limit = 1.55f;
    pitch = pitch > limit ? limit : (pitch < -limit ? -limit : pitch);
  }
  // Point the camera at a target.
  void lookTowards(Vec3 target) {
    const Vec3 d = normalize(target - position);
    pitch = std::asin(d.y);
    yaw = std::atan2(-d.x, -d.z);
  }
};

}  // namespace supreme::render
