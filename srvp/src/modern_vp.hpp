// The class behind srVP_Modern (see modern.cpp), split by topic: modern_memory.cpp (bytes, words,
// indices), modern_arith.cpp (float and vector arithmetic) and modern.cpp (dots, transforms, culling).
// Every slot is native; ForwardingVP stays the base so a slot can be handed back to the original
// pipeline by deleting its override (isNative() notices).
#pragma once

#include <emmintrin.h>

#include "forwarding.hpp"

namespace srvp {

// One srVector4 in a register (any alignment).
inline __m128 load4(const srVector4& v) { return _mm_loadu_ps(&v.x); }
inline void store4(srVector4& v, __m128 r) { _mm_storeu_ps(&v.x, r); }

// One srVector3 in lanes 0..2, lane 3 = 0; reads and writes exactly 12 bytes.
inline __m128 load3(const srVector3& v) {
  return _mm_movelh_ps(_mm_loadl_pi(_mm_setzero_ps(), reinterpret_cast<const __m64*>(&v.x)), _mm_load_ss(&v.z));
}
inline void store3(srVector3& v, __m128 r) {
  _mm_storel_pi(reinterpret_cast<__m64*>(&v.x), r);
  _mm_store_ss(&v.z, _mm_movehl_ps(r, r));
}
// As load3 with lane 3 = 1, for divisors (no 0/0 in the unused lane).
inline __m128 load3Divisor(const srVector3& v) { return _mm_or_ps(load3(v), _mm_setr_ps(0, 0, 0, 1)); }

// Four consecutive srVector3 (12 floats, any alignment) as x, y and z lanes.
inline void loadSoA3(const float* p, __m128& x, __m128& y, __m128& z) {
  const __m128 a = _mm_loadu_ps(p);      // x0 y0 z0 x1
  const __m128 b = _mm_loadu_ps(p + 4);  // y1 z1 x2 y2
  const __m128 c = _mm_loadu_ps(p + 8);  // z2 x3 y3 z3
  x = _mm_shuffle_ps(a, _mm_shuffle_ps(b, c, _MM_SHUFFLE(1, 1, 2, 2)), _MM_SHUFFLE(2, 0, 3, 0));
  y = _mm_shuffle_ps(_mm_shuffle_ps(a, b, _MM_SHUFFLE(0, 0, 1, 1)), _mm_shuffle_ps(b, c, _MM_SHUFFLE(2, 2, 3, 3)),
                     _MM_SHUFFLE(2, 0, 2, 0));
  z = _mm_shuffle_ps(_mm_shuffle_ps(a, b, _MM_SHUFFLE(1, 1, 2, 2)), c, _MM_SHUFFLE(3, 0, 2, 0));
}

// Column j of a row-major matrix: (m[0][j], m[1][j], m[2][j], m[3][j]).
inline __m128 column(const srMatrix4& m, int j) { return _mm_setr_ps(m.m[0][j], m.m[1][j], m.m[2][j], m.m[3][j]); }

// M * (x, y, z, 1) for one point, all four rows.
inline __m128 transformPoint(const float* v, __m128 c0, __m128 c1, __m128 c2, __m128 c3) {
  const __m128 r = _mm_add_ps(_mm_mul_ps(_mm_set1_ps(v[0]), c0), _mm_mul_ps(_mm_set1_ps(v[1]), c1));
  return _mm_add_ps(r, _mm_add_ps(_mm_mul_ps(_mm_set1_ps(v[2]), c2), c3));
}

// Sum of the four lanes, in every lane.
inline __m128 horizontalSum(__m128 v) {
  const __m128 s = _mm_add_ps(v, _mm_shuffle_ps(v, v, _MM_SHUFFLE(2, 3, 0, 1)));
  return _mm_add_ps(s, _mm_shuffle_ps(s, s, _MM_SHUFFLE(1, 0, 3, 2)));
}

class ModernVP final : public ForwardingVP {
 public:
  using ForwardingVP::ForwardingVP;

  const char* getName_1() override { return "srVP_Modern (SSE2)"; }
  int memcmp_2(const void* src0, const void* src1, const SRDWORD bytes) override;
  void memcopy_3(void* dest, const SRBYTE src, const SRDWORD bytes) override;
  void memcopy_4(void* dest, const void* src, const SRDWORD bytes) override;
  void prefetch_5(const void* dest, const SRDWORD bytes, SRDWORD unused) override;
  void copyInterleaved_6(void* dest, const void* src, SRDWORD dstPitch, SRDWORD srcPitch, SRDWORD width, SRDWORD n) override;
  void swap_7(void* d0, void* d1, const SRDWORD bytes) override;
  void copy_8(srVector4* dest, const srVector3* s0, const float* s1, const SRDWORD n) override;
  void copy_9(srVector4* dest, const srVector3* s0, const float c, const SRDWORD n) override;
  void copy_10(srVector4* dest, const srVector4& constant, const SRDWORD n) override;
  void copy_11(srVector3* dest, const srVector4* vs, const SRDWORD n) override;
  void copy_12(srVector3* dest, const srVector3& cv, const SRDWORD n) override;
  void copy_13(srVector2* dest, const srVector2& cv, const SRDWORD n) override;
  void copy_14(SRDWORD* dest, const SRDWORD c, const SRDWORD n) override;
  void reverse_15(SRDWORD* dest, const SRDWORD* s, const SRDWORD n) override;
  void and_16(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) override;
  void and_17(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) override;
  void or_18(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) override;
  void or_19(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) override;
  void xor_20(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) override;
  void xor_21(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) override;
  void asr_22(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) override;
  void asrAnd_23(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD mask, const SRDWORD n) override;
  void lsr_24(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) override;
  void lsl_25(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) override;
  void lslAnd_26(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD mask, const SRDWORD n) override;
  int isEqual_27(const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) override;
  int isEqual_28(const SRDWORD* s0, const SRDWORD c, const SRDWORD n) override;
  float max_29(const float* src, const SRDWORD n) override;
  SRDWORD min_30(const SRDWORD* s0, const SRDWORD n) override;
  float min_31(const float* src, const SRDWORD n) override;
  SRDWORD max_32(const SRDWORD* s0, const SRDWORD n) override;
  void copyIndexed_33(srVector4* dest, const srARGB* src, const SRDWORD* indices, SRDWORD n) override;
  void copyIndexed_34(srVector4* dest, const srVector4* src, const SRDWORD* indices, SRDWORD n) override;
  void copyIndexed_35(srVector4* dest, const srVector3* src, const SRDWORD* indices, SRDWORD n) override;
  void copyIndexed_36(srVector4* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) override;
  void copyIndexed_37(srVector3* dest, const srVector4* src, const SRDWORD* indices, SRDWORD n) override;
  void copyIndexed_38(srVector3* dest, const srVector3* src, const SRDWORD* indices, SRDWORD n) override;
  void copyIndexed_39(srVector3* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) override;
  void copyIndexed_40(srVector2* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) override;
  void copyIndexed_41(SRDWORD* dst, const SRDWORD* src, const SRDWORD* ixTable, SRDWORD n) override;
  void addS_42(SRBYTE* d, const SRBYTE* s0, const SRBYTE* s1, const SRDWORD n) override;
  void addS_43(SRBYTE* d, const SRBYTE* s, const SRBYTE c, const SRDWORD n) override;
  void subS_44(SRBYTE* d, const SRBYTE* s0, const SRBYTE* s1, const SRDWORD n) override;
  void subS_45(SRBYTE* d, const SRBYTE c, const SRBYTE* s, const SRDWORD n) override;
  void subS_46(SRBYTE* d, const SRBYTE* s, const SRBYTE c, const SRDWORD n) override;
  void toFloat_47(float* d, const SRBYTE* s, const SRDWORD n) override;
  void add_48(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) override;
  void add_49(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) override;
  void add_50(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override;
  void add_51(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) override;
  void add_52(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) override;
  void add_53(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override;
  void add_54(float* d, const float* fs0, const float* fs1, const SRDWORD n) override;
  void add_55(float* d, const float cf, const float* source, const SRDWORD n) override;
  void sub_56(srVector4* dest, const float* fs, const srVector4* vs, const SRDWORD n) override;
  void sub_57(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) override;
  void sub_58(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) override;
  void sub_59(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override;
  void sub_60(srVector3* dest, const float* fs, const srVector3* vs, const SRDWORD n) override;
  void sub_61(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) override;
  void sub_62(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) override;
  void sub_63(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override;
  void sub_64(float* d, const float* fs0, const float* fs1, const SRDWORD n) override;
  void sub_65(float* d, const float cf, const float* source, const SRDWORD n) override;
  void mul_66(srMatrix4* dst, const srMatrix4* ms0, const srMatrix4* ms1, const SRDWORD n) override;
  void mul_67(srMatrix4& dst, const srMatrix4& ms0, const srMatrix4& ms1) override;
  void mul_68(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) override;
  void mul_69(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) override;
  void mul_70(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override;
  void mul_71(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) override;
  void mul_72(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) override;
  void mul_73(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override;
  void mul_74(float* d, const float c, const float* fs0, const float* fs1, const SRDWORD n) override;
  void mul_75(float* d, const float* fs0, const float* fs1, const SRDWORD n) override;
  void mul_76(float* d, const float cf, const float* multiplier, const SRDWORD n) override;
  void div_77(srVector4* dest, const float* fs, const srVector4* vs, const SRDWORD n) override;
  void div_78(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) override;
  void div_79(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) override;
  void div_80(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override;
  void div_81(srVector3* dest, const float* fs, const srVector3* vs, const SRDWORD n) override;
  void div_82(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) override;
  void div_83(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) override;
  void div_84(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override;
  void div_85(srVector2* dest, const srVector2* vs, const float* fs, const SRDWORD n) override;
  void div_86(float* d, const float* fs0, const float* fs1, const SRDWORD n) override;
  void div_87(float* d, const float cf, const float* divisor, const SRDWORD n) override;
  void clamp_88(float* dest, const float* source, const float min, const float max, const SRDWORD n) override;
  void clampMin_89(float* dest, const float* source, const float min, const SRDWORD n) override;
  void clampMax_90(float* dest, const float* source, const float max, const SRDWORD n) override;
  void clampUnit_91(float* dest, const float* source, const SRDWORD n) override;
  void sqrt_92(float* dest, const float* source, SRDWORD n) override;
  void isqrt_93(float* dest, const float* source, SRDWORD n) override;
  void lerp_94(float* dest, const float* target, const float* source, const float constant, SRDWORD n) override;
  int isNeg_95(const float* dest, const SRDWORD n) override;
  int isPos_96(const float* dest, const SRDWORD n) override;
  int isZero_97(const float* dest, const SRDWORD n) override;
  void minMax_98(const srVector4* s0, srVector4& min, srVector4& max, const SRDWORD n) override;
  void minMax_99(const srVector3* s0, srVector3& min, srVector3& max, const SRDWORD n) override;
  void minMax_100(const float* src, float& min, float& max, const SRDWORD n) override;
  float sum_101(const float* src, const SRDWORD n) override;
  void axpy_102(srVector4* d, const srVector4* srca, const srVector4& cm, const float* srcm0, const float* srcm1, const SRDWORD n) override;
  void axpy_103(srVector4* d, const srVector4& ca, const srVector4& cm, const float* srcm0, const float* srcm1, const SRDWORD n) override;
  void axpy_104(srVector4* d, const srVector4* srca, const srVector4* c, const float* srcm, const SRDWORD n) override;
  void axpy_105(srVector4* d, const srVector4* srca, const srVector4& c, const float* srcm, const SRDWORD n) override;
  void axpy_106(srVector4* d, const srVector4& srca, const srVector4* c, const float* srcm, const SRDWORD n) override;
  void axpy_107(srVector4* d, const srVector4& srca, const srVector4& c, const float* srcm, const SRDWORD n) override;
  void axpy_108(float* dest, const float* srca, const float scale, const float* srcs, const float* srcm, const SRDWORD n) override;
  void axpy_109(float* dest, const float ca, const float scale, const float* srcs, const float* srcm, const SRDWORD n) override;
  void axpy_110(float* dest, const float* srca, const float* srcs, const float* srcm, const SRDWORD n) override;
  void axpy_111(float* dest, const float* srca, const float constant, const float* srcm, const SRDWORD n) override;
  void axpy_112(float* dest, const float ca, const float* srcs, const float* srcm, const SRDWORD n) override;
  void axpy_113(float* dest, const float ca, const float constant, const float* srcm, const SRDWORD n) override;
  void mulIndexed_114(srVector4* dest, const srVector4& constant, const srVector4* indexedSource, const SRDWORD* indices, SRDWORD n) override;
  void mulIndexed_115(srVector4* dest, const srVector4* linearSource, const srVector4* indexedSource, const SRDWORD* indices, SRDWORD n) override;
  void mulIndexed_116(srVector3* dest, const srVector3& constant, const srVector3* indexedSource, const SRDWORD* indices, SRDWORD n) override;
  void mulIndexed_117(srVector3* dest, const srVector3* linearSource, const srVector3* indexedSource, const SRDWORD* indices, SRDWORD n) override;
  void mulIndexed_118(float* dest, const float constant, const float* indexed, const SRDWORD* indices, const SRDWORD n) override;
  void mulIndexed_119(float* dest, const float* linear, const float* indexed, const SRDWORD* indices, const SRDWORD n) override;
  void toInt_120(SRLONG* dest, const float* fs, const SRDWORD n) override;
  void invPoly_121(float* dest, const float* source, const srVector3& poly, const SRDWORD count) override;
  void abs_122(float* dest, const float* source, const SRDWORD n) override;
  void neg_123(float* dest, const float* source, const SRDWORD n) override;
  void cubic_124(float* dest, const float* source, const SRDWORD count) override;
  void dot_125(float* dest, const srVector4& cv, const srVector3* vs, const SRDWORD n) override;
  void dot_126(float* dest, const srVector4* vs0, const srVector4* vs1, const SRDWORD n) override;
  void dot_127(float* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override;
  void dot_128(float* dest, const srVector3* vs0, const srVector3* vs1, const SRDWORD n) override;
  void dot_129(float* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override;
  void cross_130(srVector3* dest, const srVector3* vs0, const srVector3* vs1, const SRDWORD n) override;
  void length_131(float* dest, const srVector4* vs, SRDWORD n) override;
  void length_132(float* dest, const srVector3* vs, SRDWORD n) override;
  void normalize_133(srVector4* dest, const srVector4* vs, const float length, const SRDWORD n) override;
  void normalize_134(srVector3* dest, const srVector3* vs, const float length, const SRDWORD n) override;
  void transform_135(srVector4* dst, const srVector3* src, const srMatrix4& m, const SRDWORD n) override;
  void transform_136(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) override;
  void transform_137(srVector3* dest, const srVector3* vs, const srMatrix4& matrix, const SRDWORD n) override;
  void dir_138(srVector3* dst, float* dst2, const srVector4* src, const SRDWORD n) override;
  void dir_139(srVector3* dst, float* dst2, const srVector3* src, const SRDWORD n) override;
  void copyW_140(float* d, const srVector4* s, const SRDWORD n) override;
  void copyW_141(srVector4* d, const float* s, const SRDWORD n) override;
  void copyW_142(srVector4* d, const float c, const SRDWORD n) override;
  void transformOrtho_143(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) override;
  void transformPerspective_144(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) override;
  void mulAdd_145(srVector4* d, const srVector4& ca, const srVector4* srcm0, const srVector4* srcm1, const SRDWORD n) override;
  void mulAdd_146(srVector4* d, const srVector4* srca, const srVector4& cm, const srVector4* srcm, const SRDWORD n) override;
  void mulAdd_147(srVector4* d, const srVector4& ca, const srVector4& cm, const srVector4* srcm, const SRDWORD n) override;
  void divByW_148(srVector4* dst, const srVector4* src, const SRDWORD n) override;
  int srTestBoundingBox_149(const srMatrix4& m, const srVector3& min, const srVector3& max) override;
  void srSpecularPow_150(float* dest, const float* source, const float exponent, const SRDWORD count) override;
  void srCopyIndexedRemap_151(srVector3i* dst, const srVector3i* src, const SRDWORD* ixTable, const SRDWORD* remap, const SRDWORD count) override;
  void srSetIndexed_152(SRBYTE* dst, const srVector3i* src, const SRDWORD* ixTable, const SRDWORD count) override;
  SRDWORD srCollectPos_153(SRDWORD* dst, const float* src, const SRDWORD count) override;
  SRDWORD srCollectNeg_154(SRDWORD* dst, const float* src, const SRDWORD count) override;
  SRDWORD srCollectNonZero_155(SRDWORD* dst, const SRBYTE* src, const SRDWORD count) override;
  void srRemapInverse_156(SRDWORD* dst, const SRDWORD* map, const SRDWORD n) override;
  void srFloatToLinear_157(SRDWORD* d, const float* s, const SRDWORD n) override;
  void srLinearToFloat_158(float* d, const SRDWORD* s, const SRDWORD n) override;
  void srDirect3DConvertColor_159(SRDWORD* dst, const srVector4* src, const SRDWORD n) override;
  void transformIndexed_160(srVector3* dst, const srVector3* src, const SRDWORD* ixTable, const srMatrix4& m, const SRDWORD n) override;
  void transformIndexed_161(srVector4* dst, const srVector3* src, const SRDWORD* ixTable, const srMatrix4& m, const SRDWORD n) override;
  void dotIndexed_162(float* dest, const srVector4& cv, const srVector4* vs, const SRDWORD* ixTable, const SRDWORD n) override;
  SRDWORD srCullNoClip_163(SRDWORD* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override;
  void reserved164_164(SRDWORD a, SRDWORD b) override;
  void reserved165_165() override;
  void srGetClipFlags_166(SRBYTE* d, const srVector4* s, const SRDWORD n) override;
};

}  // namespace srvp
