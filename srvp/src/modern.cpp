// srVP_Modern: the vertex pipeline for sr.dll in SSE2. The originals (srVP_PentiumII.dll etc.) are x87
// code from 1999; under Rosetta (Apple silicon) x87 is emulated slowly, and the transform and plane
// slots alone were half of the game thread's time. Every slot is implemented here (this file: dots,
// transforms, culling; modern_memory.cpp and modern_arith.cpp: the rest), each checked against
// srVP_Generic.dll by the harness (tests/vp_harness.cpp). ForwardingVP remains the base class, so a slot
// whose override is removed goes back to the best original pipeline.
//
// Built with /arch:SSE2, so plain loops here already use scalar SSE instead of x87; the hot slots are
// vectorised by hand.
#include "modern.hpp"

#include <cmath>
#include <cstring>

#include "modern_vp.hpp"

namespace srvp {
namespace {

inline float dot4(const srVector4& a, const srVector4& b) {
  return _mm_cvtss_f32(horizontalSum(_mm_mul_ps(load4(a), load4(b))));
}

}  // namespace

// Signed distance of points to a plane (x, y, z, d): the hottest slot of all.
void ModernVP::dot_125(float* dest, const srVector4& cv, const srVector3* vs, const SRDWORD n) {
  const __m128 px = _mm_set1_ps(cv.x), py = _mm_set1_ps(cv.y), pz = _mm_set1_ps(cv.z), pw = _mm_set1_ps(cv.w);
  SRDWORD i = 0;
  for (; i + 4 <= n; i += 4) {
    __m128 x, y, z;
    loadSoA3(&vs[i].x, x, y, z);
    const __m128 r = _mm_add_ps(_mm_add_ps(_mm_mul_ps(x, px), _mm_mul_ps(y, py)), _mm_add_ps(_mm_mul_ps(z, pz), pw));
    _mm_storeu_ps(dest + i, r);
  }
  for (; i < n; ++i) dest[i] = cv.x * vs[i].x + cv.y * vs[i].y + cv.z * vs[i].z + cv.w;
}

void ModernVP::dot_126(float* dest, const srVector4* vs0, const srVector4* vs1, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = dot4(vs0[i], vs1[i]);
}

void ModernVP::dot_127(float* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) {
  const srVector4 c = cv;
  for (SRDWORD i = 0; i < n; ++i) dest[i] = dot4(c, vs[i]);
}

void ModernVP::dot_128(float* dest, const srVector3* vs0, const srVector3* vs1, const SRDWORD n) {
  SRDWORD i = 0;
  for (; i + 4 <= n; i += 4) {
    __m128 ax, ay, az, bx, by, bz;
    loadSoA3(&vs0[i].x, ax, ay, az);
    loadSoA3(&vs1[i].x, bx, by, bz);
    _mm_storeu_ps(dest + i, _mm_add_ps(_mm_add_ps(_mm_mul_ps(ax, bx), _mm_mul_ps(ay, by)), _mm_mul_ps(az, bz)));
  }
  for (; i < n; ++i) dest[i] = vs0[i].x * vs1[i].x + vs0[i].y * vs1[i].y + vs0[i].z * vs1[i].z;
}

void ModernVP::dot_129(float* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) {
  const __m128 px = _mm_set1_ps(cv.x), py = _mm_set1_ps(cv.y), pz = _mm_set1_ps(cv.z);
  SRDWORD i = 0;
  for (; i + 4 <= n; i += 4) {
    __m128 x, y, z;
    loadSoA3(&vs[i].x, x, y, z);
    _mm_storeu_ps(dest + i, _mm_add_ps(_mm_add_ps(_mm_mul_ps(x, px), _mm_mul_ps(y, py)), _mm_mul_ps(z, pz)));
  }
  for (; i < n; ++i) dest[i] = cv.x * vs[i].x + cv.y * vs[i].y + cv.z * vs[i].z;
}

// vs0 x vs1, component by component with every load after the previous store, as in the original: with
// dest = vs0 or vs1 it gives the same (mixed) result the game got from the original.
void ModernVP::cross_130(srVector3* dest, const srVector3* vs0, const srVector3* vs1, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    float* d = &dest[i].x;
    const float* a = &vs0[i].x;
    const float* b = &vs1[i].x;
    d[0] = a[1] * b[2] - a[2] * b[1];
    d[1] = a[2] * b[0] - a[0] * b[2];
    d[2] = a[0] * b[1] - a[1] * b[0];
  }
}

// Length of all four components (w included).
void ModernVP::length_131(float* dest, const srVector4* vs, SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const __m128 v = load4(vs[i]);
    dest[i] = _mm_cvtss_f32(_mm_sqrt_ss(horizontalSum(_mm_mul_ps(v, v))));
  }
}

void ModernVP::length_132(float* dest, const srVector3* vs, SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector3 v = vs[i];
    dest[i] = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
  }
}

// Scales to the given length, w included in the length and the scaling.
void ModernVP::normalize_133(srVector4* dest, const srVector4* vs, const float length, const SRDWORD n) {
  const __m128 len = _mm_set_ss(length);
  for (SRDWORD i = 0; i < n; ++i) {
    const __m128 v = load4(vs[i]);
    const __m128 s = _mm_div_ss(len, _mm_sqrt_ss(horizontalSum(_mm_mul_ps(v, v))));
    store4(dest[i], _mm_mul_ps(_mm_shuffle_ps(s, s, 0), v));
  }
}

void ModernVP::normalize_134(srVector3* dest, const srVector3* vs, const float length, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector3 v = vs[i];
    const float s = length / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    dest[i] = {s * v.x, s * v.y, s * v.z};
  }
}

void ModernVP::transform_135(srVector4* dst, const srVector3* src, const srMatrix4& m, const SRDWORD n) {
  const __m128 c0 = column(m, 0), c1 = column(m, 1), c2 = column(m, 2), c3 = column(m, 3);
  for (SRDWORD i = 0; i < n; ++i) _mm_storeu_ps(&dst[i].x, transformPoint(&src[i].x, c0, c1, c2, c3));
}

void ModernVP::transform_136(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) {
  const __m128 c0 = column(m, 0), c1 = column(m, 1), c2 = column(m, 2), c3 = column(m, 3);
  for (SRDWORD i = 0; i < n; ++i) {
    const float* v = &src[i].x;
    const __m128 r = _mm_add_ps(_mm_mul_ps(_mm_set1_ps(v[0]), c0), _mm_mul_ps(_mm_set1_ps(v[1]), c1));
    _mm_storeu_ps(&dst[i].x,
                  _mm_add_ps(r, _mm_add_ps(_mm_mul_ps(_mm_set1_ps(v[2]), c2), _mm_mul_ps(_mm_set1_ps(v[3]), c3))));
  }
}

void ModernVP::transform_137(srVector3* dest, const srVector3* vs, const srMatrix4& matrix, const SRDWORD n) {
  const __m128 c0 = column(matrix, 0), c1 = column(matrix, 1), c2 = column(matrix, 2), c3 = column(matrix, 3);
  for (SRDWORD i = 0; i < n; ++i)
    store3(dest[i], transformPoint(&vs[i].x, c0, c1, c2, c3));  // reads the point before writing (dest may be vs)
}

// Unit direction (x, y, z only) into dst and the length into dst2; divides, as the original does.
void ModernVP::dir_138(srVector3* dst, float* dst2, const srVector4* src, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector4 v = src[i];
    const float len = std::sqrt(v.z * v.z + v.y * v.y + v.x * v.x);
    dst2[i] = len;
    dst[i] = {v.x / len, v.y / len, v.z / len};
  }
}

void ModernVP::dir_139(srVector3* dst, float* dst2, const srVector3* src, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector3 v = src[i];
    const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    dst2[i] = len;
    dst[i] = {v.x / len, v.y / len, v.z / len};
  }
}

void ModernVP::copyW_140(float* d, const srVector4* s, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) d[i] = s[i].w;
}
void ModernVP::copyW_141(srVector4* d, const float* s, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) d[i].w = s[i];
}
void ModernVP::copyW_142(srVector4* d, const float c, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) d[i].w = c;
}

// Only the entries an orthographic projection uses: m[0][0], m[0][3], m[1][1], m[1][3], m[2][2], m[2][3],
// m[3][3].
void ModernVP::transformOrtho_143(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) {
  const float* k = &m.m[0][0];
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector4 v = src[i];
    dst[i] = {v.w * k[3] + v.x * k[0], v.y * k[5] + v.w * k[7], v.w * k[11] + v.z * k[10], v.w * k[15]};
  }
}

// Only the entries a perspective projection uses: m[0][0], m[0][2], m[1][1], m[1][2], m[2][2], m[2][3],
// m[3][2] (w' = z * m[3][2]).
void ModernVP::transformPerspective_144(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) {
  const float* k = &m.m[0][0];
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector4 v = src[i];
    dst[i] = {v.z * k[2] + v.x * k[0], v.y * k[5] + v.z * k[6], v.z * k[10] + v.w * k[11], v.z * k[14]};
  }
}

void ModernVP::mulAdd_145(srVector4* d, const srVector4& ca, const srVector4* srcm0, const srVector4* srcm1,
                          const SRDWORD n) {
  const __m128 a = load4(ca);
  for (SRDWORD i = 0; i < n; ++i) store4(d[i], _mm_add_ps(_mm_mul_ps(load4(srcm1[i]), load4(srcm0[i])), a));
}
void ModernVP::mulAdd_146(srVector4* d, const srVector4* srca, const srVector4& cm, const srVector4* srcm,
                          const SRDWORD n) {
  const __m128 m = load4(cm);
  for (SRDWORD i = 0; i < n; ++i) store4(d[i], _mm_add_ps(_mm_mul_ps(m, load4(srcm[i])), load4(srca[i])));
}
void ModernVP::mulAdd_147(srVector4* d, const srVector4& ca, const srVector4& cm, const srVector4* srcm,
                          const SRDWORD n) {
  const __m128 a = load4(ca), m = load4(cm);
  for (SRDWORD i = 0; i < n; ++i) store4(d[i], _mm_add_ps(_mm_mul_ps(load4(srcm[i]), m), a));
}

// (x/w, y/w, z/w, 1).
void ModernVP::divByW_148(srVector4* dst, const srVector4* src, const SRDWORD n) {
  const __m128 one = _mm_set1_ps(1.0f);
  for (SRDWORD i = 0; i < n; ++i) {
    const __m128 v = load4(src[i]);
    const __m128 r = _mm_div_ps(v, _mm_shuffle_ps(v, v, _MM_SHUFFLE(3, 3, 3, 3)));
    const __m128 zOne = _mm_shuffle_ps(r, one, _MM_SHUFFLE(0, 0, 2, 2));  // (z, z, 1, 1)
    store4(dst[i], _mm_shuffle_ps(r, zOne, _MM_SHUFFLE(2, 0, 1, 0)));
  }
}

// Frustum test of an axis-aligned box in clip space: 1 = possibly visible, 0 = all eight corners outside
// one clip plane. Integer result, so the arithmetic follows the original step by step: values the x87 code
// keeps on its stack are doubles here, values it stores to memory are rounded to float at the same points.
int ModernVP::srTestBoundingBox_149(const srMatrix4& m, const srVector3& min, const srVector3& max) {
  const float* k = &m.m[0][0];
  const auto f = [](double v) { return static_cast<double>(static_cast<float>(v)); };
  const auto mul = [](float a, float b) { return static_cast<double>(a) * b; };  // exact in double

  // Quick accept: the min corner itself inside |x|, |y|, |z| <= w.
  const double a = mul(min.z, k[14]);
  const double t1 = f(mul(k[13], min.y));
  const double b = mul(k[12], min.x);
  const double w = ((b + k[15]) + t1) + a;
  const double x = std::fabs(((mul(k[2], min.z) + mul(k[1], min.y)) + mul(k[0], min.x)) + k[3]);
  const auto yz = [&](const float* e) {  // rows 1 and 2 add in another order than row 0
    return std::fabs(((mul(e[0], min.x) + mul(e[2], min.z)) + mul(e[1], min.y)) + e[3]);
  };
  if (w >= x && w >= yz(k + 4) && w >= yz(k + 8)) return 1;  // NaN: not accepted

  // w of the eight corners (bit 0 = max.z, bit 1 = max.y, bit 2 = max.x).
  const double wMinX = b + k[15];
  const double s8 = f(a);
  const double p = f(mul(k[12], max.x) + k[15]);
  const double q = f(mul(k[13], max.y));
  const double rz = f(mul(max.z, k[14]));
  const double rq = f(rz + q);
  const double cw[8] = {f((s8 + t1) + wMinX), f((rz + t1) + wMinX), f((q + s8) + wMinX), f((rz + q) + wMinX),
                        f((p + s8) + t1),     f((rz + p) + t1),     f((q + p) + s8),     f(rq + p)};

  for (int r = 2; r >= 0; --r) {  // z, then y, then x
    const float* e = k + 4 * r;
    const double aMin = f(mul(min.x, e[0]) + e[3]), bMin = f(mul(e[1], min.y)), cMin = f(mul(e[2], min.z));
    const double aMax = f(mul(e[0], max.x) + e[3]), bMax = f(mul(e[1], max.y)), cMax = f(mul(max.z, e[2]));
    const double cb = cMax + bMax;  // kept on the stack for corner 3, stored as float for corner 7
    const double v[8] = {(cMin + bMin) + aMin, (cMax + bMin) + aMin, (bMax + cMin) + aMin, cb + aMin,
                         (aMax + cMin) + bMin, (cMax + aMax) + bMin, (bMax + aMax) + cMin, f(cb) + aMax};
    bool outside = true;
    if (!(v[0] > -cw[0])) {  // corner 0 on the negative side (or NaN): are all eight below -w?
      for (int c = 1; c < 8 && outside; ++c) outside = v[c] <= -cw[c];
    } else {  // otherwise: are all eight at or above w?
      for (int c = 0; c < 8 && outside; ++c) outside = v[c] >= cw[c];
    }
    if (outside) return 0;
  }
  return 1;
}

void ModernVP::transformIndexed_160(srVector3* dst, const srVector3* src, const SRDWORD* ixTable, const srMatrix4& m,
                                    const SRDWORD n) {
  const __m128 c0 = column(m, 0), c1 = column(m, 1), c2 = column(m, 2), c3 = column(m, 3);
  for (SRDWORD i = 0; i < n; ++i) store3(dst[i], transformPoint(&src[ixTable[i]].x, c0, c1, c2, c3));
}

void ModernVP::transformIndexed_161(srVector4* dst, const srVector3* src, const SRDWORD* ixTable, const srMatrix4& m,
                                    const SRDWORD n) {
  const __m128 c0 = column(m, 0), c1 = column(m, 1), c2 = column(m, 2), c3 = column(m, 3);
  for (SRDWORD i = 0; i < n; ++i) store4(dst[i], transformPoint(&src[ixTable[i]].x, c0, c1, c2, c3));
}

void ModernVP::dotIndexed_162(float* dest, const srVector4& cv, const srVector4* vs, const SRDWORD* ixTable,
                              const SRDWORD n) {
  const srVector4 c = cv;
  for (SRDWORD i = 0; i < n; ++i) dest[i] = dot4(c, vs[ixTable[i]]);
}

// Indices of the vertices with plane . v < 0 (4D dot), returning their number. The original runs slot
// 127 into a buffer and tests the stored floats; the dot is redone here in double in that slot's order,
// so the sign (an index in or out) is the original's even for points on the plane.
SRDWORD ModernVP::srCullNoClip_163(SRDWORD* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) {
  const double cx = cv.x, cy = cv.y, cz = cv.z, cw = cv.w;
  SRDWORD k = 0;
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector4& v = vs[i];
    const double d = ((v.y * cy + v.x * cx) + v.w * cw) + cz * v.z;
    if (!(static_cast<float>(d) >= 0.0f)) dest[k++] = i;
  }
  return k;
}

void ModernVP::reserved164_164(SRDWORD, SRDWORD) {}
void ModernVP::reserved165_165() {}

// Outcodes against the clip volume -w <= x, y, z <= w: 1/2 = x below/above, 4/8 = y, 16/32 = z.
// The original's test for "y above" alone counts NaN as outside; the others do not.
void ModernVP::srGetClipFlags_166(SRBYTE* d, const srVector4* s, const SRDWORD n) {
  static const SRBYTE spread[8] = {0, 1, 4, 5, 16, 17, 20, 21};  // bits x, y, z -> 1, 4, 16
  for (SRDWORD i = 0; i < n; ++i) {
    const __m128 v = load4(s[i]);
    const __m128 w = _mm_shuffle_ps(v, v, _MM_SHUFFLE(3, 3, 3, 3));
    const int below = _mm_movemask_ps(_mm_cmplt_ps(v, _mm_xor_ps(w, _mm_set1_ps(-0.0f)))) & 7;
    const int above = (_mm_movemask_ps(_mm_cmplt_ps(w, v)) & 5) | (_mm_movemask_ps(_mm_cmpnge_ps(w, v)) & 2);
    d[i] = static_cast<SRBYTE>(spread[below] | (spread[above] << 1));
  }
}

SrVP* createModern(SrVP* inner) { return new ModernVP(inner); }

// A slot is native when ModernVP overrides it, i.e. its vtable entry differs from ForwardingVP's.
bool isNative(int slot) {
  if (slot <= 0 || slot >= kSlotCount) return slot == 0;
  ForwardingVP forwarding(nullptr);
  ModernVP modern(nullptr);
  void* const* fv = *reinterpret_cast<void* const* const*>(&forwarding);
  void* const* mv = *reinterpret_cast<void* const* const*>(&modern);
  return fv[slot] != mv[slot];
}

}  // namespace srvp
