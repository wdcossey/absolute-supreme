#pragma once
// Small vector/matrix types for the model loaders. Matrices are row-major and act on column vectors
// (p' = M * p), the convention of the game's .hx transforms (translation in elements 3, 7 and 11 of
// the 4x4) and of the HMG Template_Library 3x3 helpers.
#include <array>
#include <cmath>

namespace supreme::model {

struct Vec2 {
  float x = 0, y = 0;
};

struct Vec3 {
  float x = 0, y = 0, z = 0;

  constexpr Vec3 operator+(const Vec3& o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
  constexpr Vec3 operator-(const Vec3& o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
  constexpr Vec3 operator*(float s) const noexcept { return {x * s, y * s, z * s}; }
  constexpr Vec3& operator+=(const Vec3& o) noexcept {
    x += o.x, y += o.y, z += o.z;
    return *this;
  }
  constexpr bool operator==(const Vec3&) const noexcept = default;
};

constexpr Vec3 mul(const Vec3& a, const Vec3& b) noexcept { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
constexpr float dot(const Vec3& a, const Vec3& b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross(const Vec3& a, const Vec3& b) noexcept {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(const Vec3& v) noexcept { return std::sqrt(dot(v, v)); }

// Row-major 3x3.
struct Mat3 {
  std::array<float, 9> m{1, 0, 0, 0, 1, 0, 0, 0, 1};

  static constexpr Mat3 identity() noexcept { return {}; }
  constexpr float operator()(int row, int col) const noexcept { return m[static_cast<std::size_t>(row * 3 + col)]; }
  constexpr float& operator()(int row, int col) noexcept { return m[static_cast<std::size_t>(row * 3 + col)]; }

  constexpr Vec3 operator*(const Vec3& v) const noexcept {
    return {m[0] * v.x + m[1] * v.y + m[2] * v.z, m[3] * v.x + m[4] * v.y + m[5] * v.z,
            m[6] * v.x + m[7] * v.y + m[8] * v.z};
  }
  constexpr Mat3 operator*(const Mat3& o) const noexcept {
    Mat3 r;
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
        r(i, j) = (*this)(i, 0) * o(0, j) + (*this)(i, 1) * o(1, j) + (*this)(i, 2) * o(2, j);
    return r;
  }
  constexpr float determinant() const noexcept {
    return m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) +
           m[2] * (m[3] * m[7] - m[4] * m[6]);
  }
};

// The HMG rotation helpers (Template_Library::M3x3_S_Rot_X and M3x3_S_S_S_Rot_XYZ). Rot_X(a) is
// [[1,0,0],[0,cos,-sin],[0,sin,cos]]; Rot_XYZ(x,y,z) = Rot_X(x) * Rot_Y(y) * Rot_Z(z) (it equals Rot_X
// for y = z = 0, which is the only case the data uses).
inline Mat3 rotX(float a) noexcept {
  const float c = std::cos(a), s = std::sin(a);
  return Mat3{{1, 0, 0, 0, c, -s, 0, s, c}};
}
inline Mat3 rotY(float a) noexcept {
  const float c = std::cos(a), s = std::sin(a);
  return Mat3{{c, 0, s, 0, 1, 0, -s, 0, c}};
}
inline Mat3 rotZ(float a) noexcept {
  const float c = std::cos(a), s = std::sin(a);
  return Mat3{{c, -s, 0, s, c, 0, 0, 0, 1}};
}
inline Mat3 rotXYZ(float x, float y, float z) noexcept { return rotX(x) * rotY(y) * rotZ(z); }

// An affine transform p' = r * p + t. Used for the .hx transforms (chunk 0x06 and scene nodes) and for
// bone world transforms in skinning.
struct Affine {
  Mat3 r;
  Vec3 t;

  constexpr Vec3 apply(const Vec3& p) const noexcept { return r * p + t; }
  // this ∘ o: first o, then this.
  constexpr Affine operator*(const Affine& o) const noexcept { return {r * o.r, r * o.t + t}; }

  // From 16 floats of a row-major 4x4 (translation in elements 3, 7, 11; the last row is ignored).
  static constexpr Affine fromRowMajor4x4(const std::array<float, 16>& m) noexcept {
    return {Mat3{{m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]}}, {m[3], m[7], m[11]}};
  }
};

}  // namespace supreme::model
