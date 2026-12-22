// srVP_Modern, part 2: float and vector arithmetic (slots 48-124, 150, 159). The originals compute in
// x87 and round once per stored result; single-precision SSE agrees within an ulp or two, which the
// harness tolerates. Where an integer comes out of a float (toInt, the colour conversion) or a sum runs
// long, the arithmetic is done in double so the result is the one the x87 code produces.
#include <cmath>
#include <cstring>

#include "modern_vp.hpp"

namespace srvp {
namespace {

// d[i] = f(a[i], b[i], c[i]) for float arrays, four at a time; the 1..3 left over go through the same
// vector code on a padded copy (padding 1.0f, harmless for every operation used here).
template <class F>
void floats3(float* d, const float* a, const float* b, const float* c, SRDWORD n, F f) {
  SRDWORD i = 0;
  for (; i + 4 <= n; i += 4) {
    const __m128 y = b ? _mm_loadu_ps(b + i) : __m128{}, z = c ? _mm_loadu_ps(c + i) : __m128{};
    _mm_storeu_ps(d + i, f(_mm_loadu_ps(a + i), y, z));
  }
  if (i == n) return;
  float ta[4] = {1, 1, 1, 1}, tb[4] = {1, 1, 1, 1}, tc[4] = {1, 1, 1, 1}, td[4];
  for (SRDWORD k = 0; i + k < n; ++k) {
    ta[k] = a[i + k];
    if (b) tb[k] = b[i + k];
    if (c) tc[k] = c[i + k];
  }
  _mm_storeu_ps(td, f(_mm_loadu_ps(ta), _mm_loadu_ps(tb), _mm_loadu_ps(tc)));
  for (SRDWORD k = 0; i + k < n; ++k) d[i + k] = td[k];
}
template <class F>
void floats1(float* d, const float* a, SRDWORD n, F f) {
  floats3(d, a, nullptr, nullptr, n, [&](__m128 x, __m128, __m128) { return f(x); });
}
template <class F>
void floats2(float* d, const float* a, const float* b, SRDWORD n, F f) {
  floats3(d, a, b, nullptr, n, [&](__m128 x, __m128 y, __m128) { return f(x, y); });
}

inline __m128 select(__m128 mask, __m128 ifTrue, __m128 ifFalse) {
  return _mm_or_ps(_mm_and_ps(mask, ifTrue), _mm_andnot_ps(mask, ifFalse));
}
inline __m128 signBit() { return _mm_set1_ps(-0.0f); }

}  // namespace

// ---- srVector4 / srVector3 with a float per element, a constant vector or a vector array ----------

void ModernVP::add_48(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_add_ps(load4(vs[i]), _mm_set1_ps(fs[i])));
}
void ModernVP::add_49(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) {
  const __m128 c = load4(cv);
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_add_ps(c, _mm_set1_ps(fs[i])));
}
void ModernVP::add_50(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) {
  const __m128 c = load4(cv);
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_add_ps(c, load4(vs[i])));
}
void ModernVP::add_51(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_add_ps(load3(vs[i]), _mm_set1_ps(fs[i])));
}
void ModernVP::add_52(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) {
  const __m128 c = load3(cv);
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_add_ps(c, _mm_set1_ps(fs[i])));
}
void ModernVP::add_53(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) {
  const __m128 c = load3(cv);
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_add_ps(c, load3(vs[i])));
}

void ModernVP::sub_56(srVector4* dest, const float* fs, const srVector4* vs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_sub_ps(_mm_set1_ps(fs[i]), load4(vs[i])));
}
void ModernVP::sub_57(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_sub_ps(load4(vs[i]), _mm_set1_ps(fs[i])));
}
void ModernVP::sub_58(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) {
  const __m128 c = load4(cv);
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_sub_ps(c, _mm_set1_ps(fs[i])));
}
void ModernVP::sub_59(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) {
  const __m128 c = load4(cv);
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_sub_ps(c, load4(vs[i])));
}
void ModernVP::sub_60(srVector3* dest, const float* fs, const srVector3* vs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_sub_ps(_mm_set1_ps(fs[i]), load3(vs[i])));
}
void ModernVP::sub_61(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_sub_ps(load3(vs[i]), _mm_set1_ps(fs[i])));
}
void ModernVP::sub_62(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) {
  const __m128 c = load3(cv);
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_sub_ps(c, _mm_set1_ps(fs[i])));
}
void ModernVP::sub_63(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) {
  const __m128 c = load3(cv);
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_sub_ps(c, load3(vs[i])));
}

void ModernVP::mul_68(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_mul_ps(load4(vs[i]), _mm_set1_ps(fs[i])));
}
void ModernVP::mul_69(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) {
  const __m128 c = load4(cv);
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_mul_ps(c, _mm_set1_ps(fs[i])));
}
void ModernVP::mul_70(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) {
  const __m128 c = load4(cv);
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_mul_ps(c, load4(vs[i])));
}
void ModernVP::mul_71(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_mul_ps(load3(vs[i]), _mm_set1_ps(fs[i])));
}
void ModernVP::mul_72(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) {
  const __m128 c = load3(cv);
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_mul_ps(c, _mm_set1_ps(fs[i])));
}
void ModernVP::mul_73(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) {
  const __m128 c = load3(cv);
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_mul_ps(c, load3(vs[i])));
}

// Real divisions, as in the originals (no reciprocal-multiply shortcut: it would round differently).
void ModernVP::div_77(srVector4* dest, const float* fs, const srVector4* vs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_div_ps(_mm_set1_ps(fs[i]), load4(vs[i])));
}
void ModernVP::div_78(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_div_ps(load4(vs[i]), _mm_set1_ps(fs[i])));
}
void ModernVP::div_79(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) {
  const __m128 c = load4(cv);
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_div_ps(c, _mm_set1_ps(fs[i])));
}
void ModernVP::div_80(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) {
  const __m128 c = load4(cv);
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_div_ps(c, load4(vs[i])));
}
void ModernVP::div_81(srVector3* dest, const float* fs, const srVector3* vs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_div_ps(_mm_set1_ps(fs[i]), load3Divisor(vs[i])));
}
void ModernVP::div_82(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_div_ps(load3(vs[i]), _mm_set1_ps(fs[i])));
}
void ModernVP::div_83(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) {
  const __m128 c = load3(cv);
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_div_ps(c, _mm_set1_ps(fs[i])));
}
void ModernVP::div_84(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) {
  const __m128 c = load3(cv);
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_div_ps(c, load3Divisor(vs[i])));
}
void ModernVP::div_85(srVector2* dest, const srVector2* vs, const float* fs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector2 v = vs[i];
    const float f = fs[i];
    dest[i] = {v.x / f, v.y / f};
  }
}

// ---- float arrays ----------------------------------------------------------------------------------

void ModernVP::add_54(float* d, const float* fs0, const float* fs1, const SRDWORD n) {
  floats2(d, fs0, fs1, n, [](__m128 a, __m128 b) { return _mm_add_ps(a, b); });
}
void ModernVP::add_55(float* d, const float cf, const float* source, const SRDWORD n) {
  const __m128 c = _mm_set1_ps(cf);
  floats1(d, source, n, [c](__m128 a) { return _mm_add_ps(c, a); });
}
void ModernVP::sub_64(float* d, const float* fs0, const float* fs1, const SRDWORD n) {
  floats2(d, fs0, fs1, n, [](__m128 a, __m128 b) { return _mm_sub_ps(a, b); });
}
void ModernVP::sub_65(float* d, const float cf, const float* source, const SRDWORD n) {
  const __m128 c = _mm_set1_ps(cf);
  floats1(d, source, n, [c](__m128 a) { return _mm_sub_ps(c, a); });
}
void ModernVP::mul_74(float* d, const float c, const float* fs0, const float* fs1, const SRDWORD n) {
  const __m128 k = _mm_set1_ps(c);
  floats2(d, fs0, fs1, n, [k](__m128 a, __m128 b) { return _mm_mul_ps(_mm_mul_ps(a, b), k); });
}
void ModernVP::mul_75(float* d, const float* fs0, const float* fs1, const SRDWORD n) {
  floats2(d, fs0, fs1, n, [](__m128 a, __m128 b) { return _mm_mul_ps(a, b); });
}
void ModernVP::mul_76(float* d, const float cf, const float* multiplier, const SRDWORD n) {
  const __m128 c = _mm_set1_ps(cf);
  floats1(d, multiplier, n, [c](__m128 a) { return _mm_mul_ps(c, a); });
}
void ModernVP::div_86(float* d, const float* fs0, const float* fs1, const SRDWORD n) {
  floats2(d, fs0, fs1, n, [](__m128 a, __m128 b) { return _mm_div_ps(a, b); });
}
void ModernVP::div_87(float* d, const float cf, const float* divisor, const SRDWORD n) {
  const __m128 c = _mm_set1_ps(cf);
  floats1(d, divisor, n, [c](__m128 a) { return _mm_div_ps(c, a); });
}

// The clamps keep the originals' NaN behaviour (their x87 tests count "unordered" as "less"): a NaN
// source becomes min in clamp/clampUnit, stays NaN in clampMax, becomes min in clampMin.
void ModernVP::clamp_88(float* dest, const float* source, const float min, const float max, const SRDWORD n) {
  const __m128 lo = _mm_set1_ps(min), hi = _mm_set1_ps(max);
  floats1(dest, source, n, [lo, hi](__m128 v) {
    return select(_mm_cmpnge_ps(v, lo), lo, select(_mm_cmpgt_ps(v, hi), hi, v));
  });
}
void ModernVP::clampMin_89(float* dest, const float* source, const float min, const SRDWORD n) {
  const __m128 lo = _mm_set1_ps(min);
  floats1(dest, source, n, [lo](__m128 v) { return select(_mm_cmpgt_ps(v, lo), v, lo); });
}
void ModernVP::clampMax_90(float* dest, const float* source, const float max, const SRDWORD n) {
  const __m128 hi = _mm_set1_ps(max);
  floats1(dest, source, n, [hi](__m128 v) { return select(_mm_cmpnge_ps(v, hi), v, hi); });
}
void ModernVP::clampUnit_91(float* dest, const float* source, const SRDWORD n) {
  const __m128 lo = _mm_setzero_ps(), hi = _mm_set1_ps(1.0f);
  floats1(dest, source, n, [lo, hi](__m128 v) {
    return select(_mm_cmpnge_ps(v, lo), lo, select(_mm_cmpgt_ps(v, hi), hi, v));
  });
}

void ModernVP::sqrt_92(float* dest, const float* source, SRDWORD n) {
  floats1(dest, source, n, [](__m128 v) { return _mm_sqrt_ps(v); });
}

// 1 / sqrt in double, as the original (fsqrt, then 1.0 / it, one rounding to float at the end).
void ModernVP::isqrt_93(float* dest, const float* source, SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = static_cast<float>(1.0 / std::sqrt(static_cast<double>(source[i])));
}

// constant * target + (1 - constant) * source.
void ModernVP::lerp_94(float* dest, const float* target, const float* source, const float constant, SRDWORD n) {
  const __m128 c = _mm_set1_ps(constant), oneMinus = _mm_set1_ps(1.0f - constant);
  floats2(dest, target, source, n,
          [c, oneMinus](__m128 t, __m128 s) { return _mm_add_ps(_mm_mul_ps(oneMinus, s), _mm_mul_ps(c, t)); });
}

// All <= 0 (NaN counts as negative).
int ModernVP::isNeg_95(const float* dest, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i)
    if (dest[i] > 0.0f) return 0;
  return 1;
}
// All >= 0 (NaN does not count as positive).
int ModernVP::isPos_96(const float* dest, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i)
    if (!(dest[i] >= 0.0f)) return 0;
  return 1;
}
// All == 0 (NaN counts as zero: the original tests only the x87 "equal" flag, which unordered sets too).
int ModernVP::isZero_97(const float* dest, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i)
    if (dest[i] < 0.0f || dest[i] > 0.0f) return 0;
  return 1;
}

// Per component: below the minimum moves the minimum, otherwise above the maximum moves the maximum.
// The originals copy element 0 into min and max before testing n (from past the end for n = 0); here
// n = 0 leaves both untouched.
void ModernVP::minMax_98(const srVector4* s0, srVector4& min, srVector4& max, const SRDWORD n) {
  if (!n) return;
  float* lo = &min.x;
  float* hi = &max.x;
  min = s0[0];
  max = s0[0];
  for (SRDWORD i = 1; i < n; ++i) {
    const float* v = &s0[i].x;
    for (int k = 0; k < 4; ++k) {
      if (!(v[k] >= lo[k])) lo[k] = v[k];
      else if (v[k] > hi[k]) hi[k] = v[k];
    }
  }
}
void ModernVP::minMax_99(const srVector3* s0, srVector3& min, srVector3& max, const SRDWORD n) {
  if (!n) return;
  float* lo = &min.x;
  float* hi = &max.x;
  min = s0[0];
  max = s0[0];
  for (SRDWORD i = 1; i < n; ++i) {
    const float* v = &s0[i].x;
    for (int k = 0; k < 3; ++k) {
      if (!(v[k] >= lo[k])) lo[k] = v[k];
      else if (v[k] > hi[k]) hi[k] = v[k];
    }
  }
}
void ModernVP::minMax_100(const float* src, float& min, float& max, const SRDWORD n) {
  if (!n) return;
  min = src[0];
  max = src[0];
  for (SRDWORD i = 1; i < n; ++i) {
    if (!(src[i] >= min)) min = src[i];
    else if (src[i] > max) max = src[i];
  }
}

// The original sums on the x87 stack (53-bit), so a float accumulator would drift from it.
float ModernVP::sum_101(const float* src, const SRDWORD n) {
  double s = 0.0;
  for (SRDWORD i = 0; i < n; ++i) s += src[i];
  return static_cast<float>(s);
}

// ---- multiply-adds -----------------------------------------------------------------------------------

void ModernVP::axpy_102(srVector4* d, const srVector4* srca, const srVector4& cm, const float* srcm0,
                        const float* srcm1, const SRDWORD n) {
  const __m128 m = load4(cm);
  for (SRDWORD i = 0; i < n; ++i) {
    const __m128 p = _mm_mul_ps(_mm_mul_ps(m, _mm_set1_ps(srcm0[i])), _mm_set1_ps(srcm1[i]));
    store4(d[i], _mm_add_ps(p, load4(srca[i])));
  }
}
void ModernVP::axpy_103(srVector4* d, const srVector4& ca, const srVector4& cm, const float* srcm0,
                        const float* srcm1, const SRDWORD n) {
  const __m128 a = load4(ca), m = load4(cm);
  for (SRDWORD i = 0; i < n; ++i) {
    const __m128 p = _mm_mul_ps(_mm_mul_ps(m, _mm_set1_ps(srcm0[i])), _mm_set1_ps(srcm1[i]));
    store4(d[i], _mm_add_ps(p, a));
  }
}
void ModernVP::axpy_104(srVector4* d, const srVector4* srca, const srVector4* c, const float* srcm, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i)
    store4(d[i], _mm_add_ps(_mm_mul_ps(load4(c[i]), _mm_set1_ps(srcm[i])), load4(srca[i])));
}
void ModernVP::axpy_105(srVector4* d, const srVector4* srca, const srVector4& c, const float* srcm, const SRDWORD n) {
  const __m128 cv = load4(c);
  for (SRDWORD i = 0; i < n; ++i)
    store4(d[i], _mm_add_ps(load4(srca[i]), _mm_mul_ps(cv, _mm_set1_ps(srcm[i]))));
}
void ModernVP::axpy_106(srVector4* d, const srVector4& srca, const srVector4* c, const float* srcm, const SRDWORD n) {
  const __m128 a = load4(srca);
  for (SRDWORD i = 0; i < n; ++i) store4(d[i], _mm_add_ps(_mm_mul_ps(load4(c[i]), _mm_set1_ps(srcm[i])), a));
}
void ModernVP::axpy_107(srVector4* d, const srVector4& srca, const srVector4& c, const float* srcm, const SRDWORD n) {
  const __m128 a = load4(srca), cv = load4(c);
  for (SRDWORD i = 0; i < n; ++i) store4(d[i], _mm_add_ps(_mm_mul_ps(cv, _mm_set1_ps(srcm[i])), a));
}
// srcs * srcm * scale + srca
void ModernVP::axpy_108(float* dest, const float* srca, const float scale, const float* srcs, const float* srcm,
                        const SRDWORD n) {
  const __m128 k = _mm_set1_ps(scale);
  floats3(dest, srca, srcs, srcm, n,
          [k](__m128 a, __m128 s, __m128 m) { return _mm_add_ps(_mm_mul_ps(_mm_mul_ps(s, m), k), a); });
}
void ModernVP::axpy_109(float* dest, const float ca, const float scale, const float* srcs, const float* srcm,
                        const SRDWORD n) {
  const __m128 a = _mm_set1_ps(ca), k = _mm_set1_ps(scale);
  floats2(dest, srcs, srcm, n,
          [a, k](__m128 s, __m128 m) { return _mm_add_ps(_mm_mul_ps(_mm_mul_ps(k, s), m), a); });
}
void ModernVP::axpy_110(float* dest, const float* srca, const float* srcs, const float* srcm, const SRDWORD n) {
  floats3(dest, srca, srcs, srcm, n, [](__m128 a, __m128 s, __m128 m) { return _mm_add_ps(_mm_mul_ps(s, m), a); });
}
void ModernVP::axpy_111(float* dest, const float* srca, const float constant, const float* srcm, const SRDWORD n) {
  const __m128 k = _mm_set1_ps(constant);
  floats2(dest, srca, srcm, n, [k](__m128 a, __m128 m) { return _mm_add_ps(_mm_mul_ps(k, m), a); });
}
void ModernVP::axpy_112(float* dest, const float ca, const float* srcs, const float* srcm, const SRDWORD n) {
  const __m128 a = _mm_set1_ps(ca);
  floats2(dest, srcs, srcm, n, [a](__m128 s, __m128 m) { return _mm_add_ps(_mm_mul_ps(s, m), a); });
}
void ModernVP::axpy_113(float* dest, const float ca, const float constant, const float* srcm, const SRDWORD n) {
  const __m128 a = _mm_set1_ps(ca), k = _mm_set1_ps(constant);
  floats1(dest, srcm, n, [a, k](__m128 m) { return _mm_add_ps(_mm_mul_ps(k, m), a); });
}

// ---- products through an index table -------------------------------------------------------------------

// "constant" is an array in every original, despite its name and reference type: it advances per element.
void ModernVP::mulIndexed_114(srVector4* dest, const srVector4& constant, const srVector4* indexedSource,
                              const SRDWORD* indices, SRDWORD n) {
  const srVector4* linear = &constant;
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_mul_ps(load4(linear[i]), load4(indexedSource[indices[i]])));
}
// And here "linearSource" is a single vector: Generic never advances it (the debug wrapper's names for 114
// and 115 are the wrong way round).
void ModernVP::mulIndexed_115(srVector4* dest, const srVector4* linearSource, const srVector4* indexedSource,
                              const SRDWORD* indices, SRDWORD n) {
  const __m128 c = n ? load4(*linearSource) : __m128{};
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], _mm_mul_ps(c, load4(indexedSource[indices[i]])));
}
void ModernVP::mulIndexed_116(srVector3* dest, const srVector3& constant, const srVector3* indexedSource,
                              const SRDWORD* indices, SRDWORD n) {
  const __m128 c = load3(constant);
  for (SRDWORD i = 0; i < n; ++i) store3(dest[i], _mm_mul_ps(c, load3(indexedSource[indices[i]])));
}
void ModernVP::mulIndexed_117(srVector3* dest, const srVector3* linearSource, const srVector3* indexedSource,
                              const SRDWORD* indices, SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i)
    store3(dest[i], _mm_mul_ps(load3(linearSource[i]), load3(indexedSource[indices[i]])));
}
void ModernVP::mulIndexed_118(float* dest, const float constant, const float* indexed, const SRDWORD* indices,
                              const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = constant * indexed[indices[i]];
}
void ModernVP::mulIndexed_119(float* dest, const float* linear, const float* indexed, const SRDWORD* indices,
                              const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = indexed[indices[i]] * linear[i];
}

// ---- conversions and small functions ---------------------------------------------------------------------

// Truncation toward zero, like the CRT's _ftol the original calls.
void ModernVP::toInt_120(SRLONG* dest, const float* fs, const SRDWORD n) {
  SRDWORD i = 0;
  for (; i + 4 <= n; i += 4)
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dest + i), _mm_cvttps_epi32(_mm_loadu_ps(fs + i)));
  for (; i < n; ++i) dest[i] = static_cast<SRLONG>(fs[i]);
}

// 1 / (poly.x + poly.y * s + poly.z * s^2), Horner in double like the x87 original.
void ModernVP::invPoly_121(float* dest, const float* source, const srVector3& poly, const SRDWORD count) {
  const double a = poly.x, b = poly.y, c = poly.z;
  for (SRDWORD i = 0; i < count; ++i) {
    const double s = source[i];
    dest[i] = static_cast<float>(1.0 / ((c * s + b) * s + a));
  }
}

void ModernVP::abs_122(float* dest, const float* source, const SRDWORD n) {
  floats1(dest, source, n, [](__m128 v) { return _mm_andnot_ps(signBit(), v); });
}
void ModernVP::neg_123(float* dest, const float* source, const SRDWORD n) {
  floats1(dest, source, n, [](__m128 v) { return _mm_xor_ps(signBit(), v); });
}

// Smoothstep: (3 - 2s) * s * s.
void ModernVP::cubic_124(float* dest, const float* source, const SRDWORD count) {
  const __m128 three = _mm_set1_ps(3.0f);
  floats1(dest, source, count,
          [three](__m128 s) { return _mm_mul_ps(_mm_mul_ps(_mm_sub_ps(three, _mm_add_ps(s, s)), s), s); });
}

// Matrix products, row-major: dst = ms0 * ms1. Computed column by column with the column of ms1 read
// first, as the original does, so dst may be ms1 (but not ms0, as in the original).
void ModernVP::mul_67(srMatrix4& dst, const srMatrix4& ms0, const srMatrix4& ms1) {
  for (int j = 0; j < 4; ++j) {
    const float c0 = ms1.m[0][j], c1 = ms1.m[1][j], c2 = ms1.m[2][j], c3 = ms1.m[3][j];
    for (int i = 0; i < 4; ++i) {
      const float* r = ms0.m[i];
      dst.m[i][j] = r[0] * c0 + r[1] * c1 + r[3] * c3 + r[2] * c2;
    }
  }
}
void ModernVP::mul_66(srMatrix4* dst, const srMatrix4* ms0, const srMatrix4* ms1, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) ModernVP::mul_67(dst[i], ms0[i], ms1[i]);
}

// srSpecularPow: source^exponent for specular highlights. The original evaluates a cubic fitted to
// y^e' (e' in [1, 2), y = source^(2^k), exponent = e' * 2^k) from a coefficient table built in its
// constructor, and returns 0 at or below a per-exponent cutoff. Here: the real power, with the same
// clamp of the exponent to 127 and 0 for sources <= 0 (and NaN). The fit is off by up to a few 1e-3
// near the cutoff, so the harness gives this slot its own tolerance (see vp_harness.cpp).
void ModernVP::srSpecularPow_150(float* dest, const float* source, const float exponent, const SRDWORD count) {
  const float e = exponent > 127.0f ? 127.0f : exponent;
  for (SRDWORD i = 0; i < count; ++i) {
    const float s = source[i];
    dest[i] = s > 0.0f ? std::pow(s, e) : 0.0f;
  }
}

// (r, g, b, a) in 0..1 to a D3D ARGB dword: each channel * 255 truncated, as _ftol does. The product
// of two floats is exact in double, so this is the original's result bit for bit; channels are not
// clamped (out-of-range input spills into the neighbours, as in the original).
void ModernVP::srDirect3DConvertColor_159(SRDWORD* dst, const srVector4* src, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector4 c = src[i];
    const auto channel = [](float v) {
      return static_cast<SRDWORD>(static_cast<SRLONG>(static_cast<double>(v) * 255.0));
    };
    SRDWORD argb = channel(c.w);
    argb = (argb << 8) | channel(c.x);
    argb = (argb << 8) | channel(c.y);
    argb = (argb << 8) | channel(c.z);
    dst[i] = argb;
  }
}

}  // namespace srvp
