// srVP_Modern, part 1: bytes, words and index tables (slots 2-47 and 151-158). Integer work, so the
// results are bit-exact by construction; the saturating byte slots use SSE2's saturating adds.
#include <bit>
#include <cstring>

#include "modern_vp.hpp"

namespace srvp {
namespace {

// d[i] = op(a[i], b[i]) on bytes, 16 at a time.
template <class Vec, class Scalar>
void bytes2(SRBYTE* d, const SRBYTE* a, const SRBYTE* b, SRDWORD n, Vec vec, Scalar scalar) {
  SRDWORD i = 0;
  for (; i + 16 <= n; i += 16) {
    const __m128i x = _mm_loadu_si128(reinterpret_cast<const __m128i*>(a + i));
    const __m128i y = _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + i));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(d + i), vec(x, y));
  }
  for (; i < n; ++i) d[i] = scalar(a[i], b[i]);
}

SRBYTE addSat(unsigned a, unsigned b) { return static_cast<SRBYTE>(a + b > 255 ? 255 : a + b); }
SRBYTE subSat(unsigned a, unsigned b) { return static_cast<SRBYTE>(a > b ? a - b : 0); }

}  // namespace

// 1 when equal, 0 when not: not the C library's memcmp.
int ModernVP::memcmp_2(const void* src0, const void* src1, const SRDWORD bytes) {
  return bytes == 0 || std::memcmp(src0, src1, bytes) == 0 ? 1 : 0;
}

void ModernVP::memcopy_3(void* dest, const SRBYTE src, const SRDWORD bytes) {
  if (bytes) std::memset(dest, src, bytes);
}

void ModernVP::memcopy_4(void* dest, const void* src, const SRDWORD bytes) {
  if (bytes) std::memmove(dest, src, bytes);
}

void ModernVP::prefetch_5(const void*, const SRDWORD, SRDWORD) {}

void ModernVP::copyInterleaved_6(void* dest, const void* src, SRDWORD dstPitch, SRDWORD srcPitch, SRDWORD width,
                                 SRDWORD n) {
  auto* d = static_cast<SRBYTE*>(dest);
  auto* s = static_cast<const SRBYTE*>(src);
  for (SRDWORD row = 0; row < n; ++row, d += dstPitch, s += srcPitch)
    if (width) std::memmove(d, s, width);
}

void ModernVP::swap_7(void* d0, void* d1, const SRDWORD bytes) {
  auto* a = static_cast<SRBYTE*>(d0);
  auto* b = static_cast<SRBYTE*>(d1);
  for (SRDWORD i = 0; i < bytes; ++i) {
    const SRBYTE t = a[i];
    a[i] = b[i];
    b[i] = t;
  }
}

void ModernVP::copy_8(srVector4* dest, const srVector3* s0, const float* s1, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = {s0[i].x, s0[i].y, s0[i].z, s1[i]};
}

void ModernVP::copy_9(srVector4* dest, const srVector3* s0, const float c, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = {s0[i].x, s0[i].y, s0[i].z, c};
}

void ModernVP::copy_10(srVector4* dest, const srVector4& constant, const SRDWORD n) {
  const __m128 c = load4(constant);
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], c);
}

void ModernVP::copy_11(srVector3* dest, const srVector4* vs, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = {vs[i].x, vs[i].y, vs[i].z};
}

void ModernVP::copy_12(srVector3* dest, const srVector3& cv, const SRDWORD n) {
  const srVector3 c = cv;
  for (SRDWORD i = 0; i < n; ++i) dest[i] = c;
}

void ModernVP::copy_13(srVector2* dest, const srVector2& cv, const SRDWORD n) {
  const srVector2 c = cv;
  for (SRDWORD i = 0; i < n; ++i) dest[i] = c;
}

void ModernVP::copy_14(SRDWORD* dest, const SRDWORD c, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = c;
}

// Swaps pairs from both ends, so dest may be s.
void ModernVP::reverse_15(SRDWORD* dest, const SRDWORD* s, const SRDWORD n) {
  const SRDWORD half = n >> 1;
  for (SRDWORD i = 0; i < half; ++i) {
    const SRDWORD front = s[i];
    dest[i] = s[n - 1 - i];
    dest[n - 1 - i] = front;
  }
  if (n & 1) dest[half] = s[half];
}

void ModernVP::and_16(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = s0[i] & s1[i];
}
void ModernVP::and_17(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = s[i] & c;
}
void ModernVP::or_18(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = s0[i] | s1[i];
}
void ModernVP::or_19(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = s[i] | c;
}
void ModernVP::xor_20(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = s0[i] ^ s1[i];
}
void ModernVP::xor_21(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = s[i] ^ c;
}

// Shift counts are taken mod 32, as the x86 shift instructions the originals use do.
void ModernVP::asr_22(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = static_cast<SRDWORD>(static_cast<SRLONG>(s0[i]) >> (sh & 31));
}
void ModernVP::asrAnd_23(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD mask, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = static_cast<SRDWORD>(static_cast<SRLONG>(s0[i]) >> (sh & 31)) & mask;
}
void ModernVP::lsr_24(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = s0[i] >> (sh & 31);
}
void ModernVP::lsl_25(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = s0[i] << (sh & 31);
}
void ModernVP::lslAnd_26(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD mask, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dest[i] = (s0[i] << (sh & 31)) & mask;
}

int ModernVP::isEqual_27(const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i)
    if (s0[i] != s1[i]) return 0;
  return 1;
}
int ModernVP::isEqual_28(const SRDWORD* s0, const SRDWORD c, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i)
    if (s0[i] != c) return 0;
  return 1;
}

// The four reductions: the originals load element 0 before testing n (garbage for n = 0); here n = 0
// returns 0 without reading. Comparisons follow the originals' x87 tests, NaN included.
float ModernVP::max_29(const float* src, const SRDWORD n) {
  if (!n) return 0.0f;
  float m = src[0];
  for (SRDWORD i = 1; i < n; ++i)
    if (!(m >= src[i])) m = src[i];
  return m;
}

// Slots 30 and 32 are swapped in the debug wrapper's names: 30 is the maximum, 32 the minimum (unsigned).
SRDWORD ModernVP::min_30(const SRDWORD* s0, const SRDWORD n) {
  if (!n) return 0;
  SRDWORD m = s0[0];
  for (SRDWORD i = 1; i < n; ++i)
    if (s0[i] > m) m = s0[i];
  return m;
}

float ModernVP::min_31(const float* src, const SRDWORD n) {
  if (!n) return 0.0f;
  float m = src[0];
  for (SRDWORD i = 1; i < n; ++i)
    if (m > src[i]) m = src[i];
  return m;
}

SRDWORD ModernVP::max_32(const SRDWORD* s0, const SRDWORD n) {
  if (!n) return 0;
  SRDWORD m = s0[0];
  for (SRDWORD i = 1; i < n; ++i)
    if (s0[i] < m) m = s0[i];
  return m;
}

namespace {
constexpr float kInv255 = 1.0f / 255.0f;  // the originals' constant (0x3B808081)
}

// srARGB to (r, g, b, a) / 255.
void ModernVP::copyIndexed_33(srVector4* dest, const srARGB* src, const SRDWORD* indices, SRDWORD n) {
  const __m128 scale = _mm_set1_ps(kInv255);
  for (SRDWORD i = 0; i < n; ++i) {
    const srARGB c = src[indices[i]];
    const __m128i v = _mm_setr_epi32(c.r, c.g, c.b, c.a);
    store4(dest[i], _mm_mul_ps(_mm_cvtepi32_ps(v), scale));
  }
}

void ModernVP::copyIndexed_34(srVector4* dest, const srVector4* src, const SRDWORD* indices, SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) store4(dest[i], load4(src[indices[i]]));
}

void ModernVP::copyIndexed_35(srVector4* dest, const srVector3* src, const SRDWORD* indices, SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector3& s = src[indices[i]];
    dest[i] = {s.x, s.y, s.z, 1.0f};
  }
}

void ModernVP::copyIndexed_36(srVector4* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector2& s = src[indices[i]];
    dest[i] = {s.x, s.y, 0.0f, 1.0f};
  }
}

void ModernVP::copyIndexed_37(srVector3* dest, const srVector4* src, const SRDWORD* indices, SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector4& s = src[indices[i]];
    dest[i] = {s.x, s.y, s.z};
  }
}

void ModernVP::copyIndexed_38(srVector3* dest, const srVector3* src, const SRDWORD* indices, SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector3 s = src[indices[i]];
    dest[i] = s;
  }
}

void ModernVP::copyIndexed_39(srVector3* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector2& s = src[indices[i]];
    dest[i] = {s.x, s.y, 0.0f};
  }
}

void ModernVP::copyIndexed_40(srVector2* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const srVector2 s = src[indices[i]];
    dest[i] = s;
  }
}

void ModernVP::copyIndexed_41(SRDWORD* dst, const SRDWORD* src, const SRDWORD* ixTable, SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dst[i] = src[ixTable[i]];
}

void ModernVP::addS_42(SRBYTE* d, const SRBYTE* s0, const SRBYTE* s1, const SRDWORD n) {
  bytes2(d, s0, s1, n, [](__m128i a, __m128i b) { return _mm_adds_epu8(a, b); }, addSat);
}

void ModernVP::addS_43(SRBYTE* d, const SRBYTE* s, const SRBYTE c, const SRDWORD n) {
  const __m128i cv = _mm_set1_epi8(static_cast<char>(c));
  SRDWORD i = 0;
  for (; i + 16 <= n; i += 16)
    _mm_storeu_si128(reinterpret_cast<__m128i*>(d + i),
                     _mm_adds_epu8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(s + i)), cv));
  for (; i < n; ++i) d[i] = addSat(s[i], c);
}

void ModernVP::subS_44(SRBYTE* d, const SRBYTE* s0, const SRBYTE* s1, const SRDWORD n) {
  bytes2(d, s0, s1, n, [](__m128i a, __m128i b) { return _mm_subs_epu8(a, b); }, subSat);
}

void ModernVP::subS_45(SRBYTE* d, const SRBYTE c, const SRBYTE* s, const SRDWORD n) {
  const __m128i cv = _mm_set1_epi8(static_cast<char>(c));
  SRDWORD i = 0;
  for (; i + 16 <= n; i += 16)
    _mm_storeu_si128(reinterpret_cast<__m128i*>(d + i),
                     _mm_subs_epu8(cv, _mm_loadu_si128(reinterpret_cast<const __m128i*>(s + i))));
  for (; i < n; ++i) d[i] = subSat(c, s[i]);
}

void ModernVP::subS_46(SRBYTE* d, const SRBYTE* s, const SRBYTE c, const SRDWORD n) {
  const __m128i cv = _mm_set1_epi8(static_cast<char>(c));
  SRDWORD i = 0;
  for (; i + 16 <= n; i += 16)
    _mm_storeu_si128(reinterpret_cast<__m128i*>(d + i),
                     _mm_subs_epu8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(s + i)), cv));
  for (; i < n; ++i) d[i] = subSat(s[i], c);
}

void ModernVP::toFloat_47(float* d, const SRBYTE* s, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) d[i] = static_cast<float>(s[i]) * kInv255;
}

// Triangles through an index table, each vertex index remapped.
void ModernVP::srCopyIndexedRemap_151(srVector3i* dst, const srVector3i* src, const SRDWORD* ixTable,
                                      const SRDWORD* remap, const SRDWORD count) {
  for (SRDWORD i = 0; i < count; ++i) {
    const srVector3i& t = src[ixTable[i]];
    dst[i] = {{remap[t.v[0]], remap[t.v[1]], remap[t.v[2]]}};
  }
}

// Marks the vertices used by the listed triangles.
void ModernVP::srSetIndexed_152(SRBYTE* dst, const srVector3i* src, const SRDWORD* ixTable, const SRDWORD count) {
  for (SRDWORD i = 0; i < count; ++i) {
    const srVector3i& t = src[ixTable[i]];
    dst[t.v[0]] = 1;
    dst[t.v[1]] = 1;
    dst[t.v[2]] = 1;
  }
}

// Indices of the elements >= 0 (NaN is not collected).
SRDWORD ModernVP::srCollectPos_153(SRDWORD* dst, const float* src, const SRDWORD count) {
  SRDWORD k = 0;
  for (SRDWORD i = 0; i < count; ++i)
    if (src[i] >= 0.0f) dst[k++] = i;
  return k;
}

// Indices of the elements < 0 (NaN is collected: the x87 test treats unordered as less).
SRDWORD ModernVP::srCollectNeg_154(SRDWORD* dst, const float* src, const SRDWORD count) {
  SRDWORD k = 0;
  for (SRDWORD i = 0; i < count; ++i)
    if (!(src[i] >= 0.0f)) dst[k++] = i;
  return k;
}

SRDWORD ModernVP::srCollectNonZero_155(SRDWORD* dst, const SRBYTE* src, const SRDWORD count) {
  SRDWORD k = 0;
  for (SRDWORD i = 0; i < count; ++i)
    if (src[i]) dst[k++] = i;
  return k;
}

void ModernVP::srRemapInverse_156(SRDWORD* dst, const SRDWORD* map, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) dst[map[i]] = i;
}

// Float bits to an unsigned key that sorts like the floats (negatives flipped), and back.
void ModernVP::srFloatToLinear_157(SRDWORD* d, const float* s, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const SRDWORD u = std::bit_cast<SRDWORD>(s[i]);
    d[i] = u ^ (static_cast<SRDWORD>(static_cast<SRLONG>(u) >> 31) | 0x80000000u);
  }
}

void ModernVP::srLinearToFloat_158(float* d, const SRDWORD* s, const SRDWORD n) {
  for (SRDWORD i = 0; i < n; ++i) {
    const SRDWORD u = s[i];
    const SRDWORD r = u ^ (static_cast<SRDWORD>(static_cast<SRLONG>(~u) >> 31) | 0x80000000u);
    std::memcpy(&d[i], &r, 4);  // as bits: any NaN pattern must arrive unchanged
  }
}

}  // namespace srvp
