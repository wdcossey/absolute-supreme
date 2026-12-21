// Generated with interface.hpp. ForwardingVP passes every call to another pipeline (one of the
// original srVP_*.dll, while srVP_Modern does not implement every slot itself); CountingVP counts the
// calls per slot and passes them on (SRVP_STATS=1).
#pragma once

#include "srvp/interface.hpp"

namespace srvp {

class ForwardingVP : public SrVP {
 public:
  explicit ForwardingVP(SrVP* inner) : inner_(inner) {}
  ~ForwardingVP() override { delete inner_; }  // the inner pipeline's own deleting destructor
  ForwardingVP(const ForwardingVP&) = delete;
  ForwardingVP& operator=(const ForwardingVP&) = delete;
  SrVP* inner() const { return inner_; }

  const char* getName_1() override { return inner_->getName_1(); }
  int memcmp_2(const void* src0, const void* src1, const SRDWORD bytes) override { return inner_->memcmp_2(src0, src1, bytes); }
  void memcopy_3(void* dest, const SRBYTE src, const SRDWORD bytes) override { inner_->memcopy_3(dest, src, bytes); }
  void memcopy_4(void* dest, const void* src, const SRDWORD bytes) override { inner_->memcopy_4(dest, src, bytes); }
  void prefetch_5(const void* dest, const SRDWORD bytes, SRDWORD unused) override { inner_->prefetch_5(dest, bytes, unused); }
  void copyInterleaved_6(void* dest, const void* src, SRDWORD dstPitch, SRDWORD srcPitch, SRDWORD width, SRDWORD n) override { inner_->copyInterleaved_6(dest, src, dstPitch, srcPitch, width, n); }
  void swap_7(void* d0, void* d1, const SRDWORD bytes) override { inner_->swap_7(d0, d1, bytes); }
  void copy_8(srVector4* dest, const srVector3* s0, const float* s1, const SRDWORD n) override { inner_->copy_8(dest, s0, s1, n); }
  void copy_9(srVector4* dest, const srVector3* s0, const float c, const SRDWORD n) override { inner_->copy_9(dest, s0, c, n); }
  void copy_10(srVector4* dest, const srVector4& constant, const SRDWORD n) override { inner_->copy_10(dest, constant, n); }
  void copy_11(srVector3* dest, const srVector4* vs, const SRDWORD n) override { inner_->copy_11(dest, vs, n); }
  void copy_12(srVector3* dest, const srVector3& cv, const SRDWORD n) override { inner_->copy_12(dest, cv, n); }
  void copy_13(srVector2* dest, const srVector2& cv, const SRDWORD n) override { inner_->copy_13(dest, cv, n); }
  void copy_14(SRDWORD* dest, const SRDWORD c, const SRDWORD n) override { inner_->copy_14(dest, c, n); }
  void reverse_15(SRDWORD* dest, const SRDWORD* s, const SRDWORD n) override { inner_->reverse_15(dest, s, n); }
  void and_16(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) override { inner_->and_16(dest, s0, s1, n); }
  void and_17(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) override { inner_->and_17(dest, s, c, n); }
  void or_18(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) override { inner_->or_18(dest, s0, s1, n); }
  void or_19(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) override { inner_->or_19(dest, s, c, n); }
  void xor_20(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) override { inner_->xor_20(dest, s0, s1, n); }
  void xor_21(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) override { inner_->xor_21(dest, s, c, n); }
  void asr_22(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) override { inner_->asr_22(dest, s0, sh, n); }
  void asrAnd_23(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD mask, const SRDWORD n) override { inner_->asrAnd_23(dest, s0, sh, mask, n); }
  void lsr_24(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) override { inner_->lsr_24(dest, s0, sh, n); }
  void lsl_25(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) override { inner_->lsl_25(dest, s0, sh, n); }
  void lslAnd_26(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD mask, const SRDWORD n) override { inner_->lslAnd_26(dest, s0, sh, mask, n); }
  int isEqual_27(const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) override { return inner_->isEqual_27(s0, s1, n); }
  int isEqual_28(const SRDWORD* s0, const SRDWORD c, const SRDWORD n) override { return inner_->isEqual_28(s0, c, n); }
  float max_29(const float* src, const SRDWORD n) override { return inner_->max_29(src, n); }
  SRDWORD min_30(const SRDWORD* s0, const SRDWORD n) override { return inner_->min_30(s0, n); }
  float min_31(const float* src, const SRDWORD n) override { return inner_->min_31(src, n); }
  SRDWORD max_32(const SRDWORD* s0, const SRDWORD n) override { return inner_->max_32(s0, n); }
  void copyIndexed_33(srVector4* dest, const srARGB* src, const SRDWORD* indices, SRDWORD n) override { inner_->copyIndexed_33(dest, src, indices, n); }
  void copyIndexed_34(srVector4* dest, const srVector4* src, const SRDWORD* indices, SRDWORD n) override { inner_->copyIndexed_34(dest, src, indices, n); }
  void copyIndexed_35(srVector4* dest, const srVector3* src, const SRDWORD* indices, SRDWORD n) override { inner_->copyIndexed_35(dest, src, indices, n); }
  void copyIndexed_36(srVector4* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) override { inner_->copyIndexed_36(dest, src, indices, n); }
  void copyIndexed_37(srVector3* dest, const srVector4* src, const SRDWORD* indices, SRDWORD n) override { inner_->copyIndexed_37(dest, src, indices, n); }
  void copyIndexed_38(srVector3* dest, const srVector3* src, const SRDWORD* indices, SRDWORD n) override { inner_->copyIndexed_38(dest, src, indices, n); }
  void copyIndexed_39(srVector3* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) override { inner_->copyIndexed_39(dest, src, indices, n); }
  void copyIndexed_40(srVector2* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) override { inner_->copyIndexed_40(dest, src, indices, n); }
  void copyIndexed_41(SRDWORD* dst, const SRDWORD* src, const SRDWORD* ixTable, SRDWORD n) override { inner_->copyIndexed_41(dst, src, ixTable, n); }
  void addS_42(SRBYTE* d, const SRBYTE* s0, const SRBYTE* s1, const SRDWORD n) override { inner_->addS_42(d, s0, s1, n); }
  void addS_43(SRBYTE* d, const SRBYTE* s, const SRBYTE c, const SRDWORD n) override { inner_->addS_43(d, s, c, n); }
  void subS_44(SRBYTE* d, const SRBYTE* s0, const SRBYTE* s1, const SRDWORD n) override { inner_->subS_44(d, s0, s1, n); }
  void subS_45(SRBYTE* d, const SRBYTE c, const SRBYTE* s, const SRDWORD n) override { inner_->subS_45(d, c, s, n); }
  void subS_46(SRBYTE* d, const SRBYTE* s, const SRBYTE c, const SRDWORD n) override { inner_->subS_46(d, s, c, n); }
  void toFloat_47(float* d, const SRBYTE* s, const SRDWORD n) override { inner_->toFloat_47(d, s, n); }
  void add_48(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) override { inner_->add_48(dest, vs, fs, n); }
  void add_49(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) override { inner_->add_49(dest, cv, fs, n); }
  void add_50(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override { inner_->add_50(dest, cv, vs, n); }
  void add_51(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) override { inner_->add_51(dest, vs, fs, n); }
  void add_52(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) override { inner_->add_52(dest, cv, fs, n); }
  void add_53(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override { inner_->add_53(dest, cv, vs, n); }
  void add_54(float* d, const float* fs0, const float* fs1, const SRDWORD n) override { inner_->add_54(d, fs0, fs1, n); }
  void add_55(float* d, const float cf, const float* source, const SRDWORD n) override { inner_->add_55(d, cf, source, n); }
  void sub_56(srVector4* dest, const float* fs, const srVector4* vs, const SRDWORD n) override { inner_->sub_56(dest, fs, vs, n); }
  void sub_57(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) override { inner_->sub_57(dest, vs, fs, n); }
  void sub_58(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) override { inner_->sub_58(dest, cv, fs, n); }
  void sub_59(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override { inner_->sub_59(dest, cv, vs, n); }
  void sub_60(srVector3* dest, const float* fs, const srVector3* vs, const SRDWORD n) override { inner_->sub_60(dest, fs, vs, n); }
  void sub_61(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) override { inner_->sub_61(dest, vs, fs, n); }
  void sub_62(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) override { inner_->sub_62(dest, cv, fs, n); }
  void sub_63(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override { inner_->sub_63(dest, cv, vs, n); }
  void sub_64(float* d, const float* fs0, const float* fs1, const SRDWORD n) override { inner_->sub_64(d, fs0, fs1, n); }
  void sub_65(float* d, const float cf, const float* source, const SRDWORD n) override { inner_->sub_65(d, cf, source, n); }
  void mul_66(srMatrix4* dst, const srMatrix4* ms0, const srMatrix4* ms1, const SRDWORD n) override { inner_->mul_66(dst, ms0, ms1, n); }
  void mul_67(srMatrix4& dst, const srMatrix4& ms0, const srMatrix4& ms1) override { inner_->mul_67(dst, ms0, ms1); }
  void mul_68(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) override { inner_->mul_68(dest, vs, fs, n); }
  void mul_69(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) override { inner_->mul_69(dest, cv, fs, n); }
  void mul_70(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override { inner_->mul_70(dest, cv, vs, n); }
  void mul_71(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) override { inner_->mul_71(dest, vs, fs, n); }
  void mul_72(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) override { inner_->mul_72(dest, cv, fs, n); }
  void mul_73(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override { inner_->mul_73(dest, cv, vs, n); }
  void mul_74(float* d, const float c, const float* fs0, const float* fs1, const SRDWORD n) override { inner_->mul_74(d, c, fs0, fs1, n); }
  void mul_75(float* d, const float* fs0, const float* fs1, const SRDWORD n) override { inner_->mul_75(d, fs0, fs1, n); }
  void mul_76(float* d, const float cf, const float* multiplier, const SRDWORD n) override { inner_->mul_76(d, cf, multiplier, n); }
  void div_77(srVector4* dest, const float* fs, const srVector4* vs, const SRDWORD n) override { inner_->div_77(dest, fs, vs, n); }
  void div_78(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) override { inner_->div_78(dest, vs, fs, n); }
  void div_79(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) override { inner_->div_79(dest, cv, fs, n); }
  void div_80(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override { inner_->div_80(dest, cv, vs, n); }
  void div_81(srVector3* dest, const float* fs, const srVector3* vs, const SRDWORD n) override { inner_->div_81(dest, fs, vs, n); }
  void div_82(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) override { inner_->div_82(dest, vs, fs, n); }
  void div_83(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) override { inner_->div_83(dest, cv, fs, n); }
  void div_84(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override { inner_->div_84(dest, cv, vs, n); }
  void div_85(srVector2* dest, const srVector2* vs, const float* fs, const SRDWORD n) override { inner_->div_85(dest, vs, fs, n); }
  void div_86(float* d, const float* fs0, const float* fs1, const SRDWORD n) override { inner_->div_86(d, fs0, fs1, n); }
  void div_87(float* d, const float cf, const float* divisor, const SRDWORD n) override { inner_->div_87(d, cf, divisor, n); }
  void clamp_88(float* dest, const float* source, const float min, const float max, const SRDWORD n) override { inner_->clamp_88(dest, source, min, max, n); }
  void clampMin_89(float* dest, const float* source, const float min, const SRDWORD n) override { inner_->clampMin_89(dest, source, min, n); }
  void clampMax_90(float* dest, const float* source, const float max, const SRDWORD n) override { inner_->clampMax_90(dest, source, max, n); }
  void clampUnit_91(float* dest, const float* source, const SRDWORD n) override { inner_->clampUnit_91(dest, source, n); }
  void sqrt_92(float* dest, const float* source, SRDWORD n) override { inner_->sqrt_92(dest, source, n); }
  void isqrt_93(float* dest, const float* source, SRDWORD n) override { inner_->isqrt_93(dest, source, n); }
  void lerp_94(float* dest, const float* target, const float* source, const float constant, SRDWORD n) override { inner_->lerp_94(dest, target, source, constant, n); }
  int isNeg_95(const float* dest, const SRDWORD n) override { return inner_->isNeg_95(dest, n); }
  int isPos_96(const float* dest, const SRDWORD n) override { return inner_->isPos_96(dest, n); }
  int isZero_97(const float* dest, const SRDWORD n) override { return inner_->isZero_97(dest, n); }
  void minMax_98(const srVector4* s0, srVector4& min, srVector4& max, const SRDWORD n) override { inner_->minMax_98(s0, min, max, n); }
  void minMax_99(const srVector3* s0, srVector3& min, srVector3& max, const SRDWORD n) override { inner_->minMax_99(s0, min, max, n); }
  void minMax_100(const float* src, float& min, float& max, const SRDWORD n) override { inner_->minMax_100(src, min, max, n); }
  float sum_101(const float* src, const SRDWORD n) override { return inner_->sum_101(src, n); }
  void axpy_102(srVector4* d, const srVector4* srca, const srVector4& cm, const float* srcm0, const float* srcm1, const SRDWORD n) override { inner_->axpy_102(d, srca, cm, srcm0, srcm1, n); }
  void axpy_103(srVector4* d, const srVector4& ca, const srVector4& cm, const float* srcm0, const float* srcm1, const SRDWORD n) override { inner_->axpy_103(d, ca, cm, srcm0, srcm1, n); }
  void axpy_104(srVector4* d, const srVector4* srca, const srVector4* c, const float* srcm, const SRDWORD n) override { inner_->axpy_104(d, srca, c, srcm, n); }
  void axpy_105(srVector4* d, const srVector4* srca, const srVector4& c, const float* srcm, const SRDWORD n) override { inner_->axpy_105(d, srca, c, srcm, n); }
  void axpy_106(srVector4* d, const srVector4& srca, const srVector4* c, const float* srcm, const SRDWORD n) override { inner_->axpy_106(d, srca, c, srcm, n); }
  void axpy_107(srVector4* d, const srVector4& srca, const srVector4& c, const float* srcm, const SRDWORD n) override { inner_->axpy_107(d, srca, c, srcm, n); }
  void axpy_108(float* dest, const float* srca, const float scale, const float* srcs, const float* srcm, const SRDWORD n) override { inner_->axpy_108(dest, srca, scale, srcs, srcm, n); }
  void axpy_109(float* dest, const float ca, const float scale, const float* srcs, const float* srcm, const SRDWORD n) override { inner_->axpy_109(dest, ca, scale, srcs, srcm, n); }
  void axpy_110(float* dest, const float* srca, const float* srcs, const float* srcm, const SRDWORD n) override { inner_->axpy_110(dest, srca, srcs, srcm, n); }
  void axpy_111(float* dest, const float* srca, const float constant, const float* srcm, const SRDWORD n) override { inner_->axpy_111(dest, srca, constant, srcm, n); }
  void axpy_112(float* dest, const float ca, const float* srcs, const float* srcm, const SRDWORD n) override { inner_->axpy_112(dest, ca, srcs, srcm, n); }
  void axpy_113(float* dest, const float ca, const float constant, const float* srcm, const SRDWORD n) override { inner_->axpy_113(dest, ca, constant, srcm, n); }
  void mulIndexed_114(srVector4* dest, const srVector4& constant, const srVector4* indexedSource, const SRDWORD* indices, SRDWORD n) override { inner_->mulIndexed_114(dest, constant, indexedSource, indices, n); }
  void mulIndexed_115(srVector4* dest, const srVector4* linearSource, const srVector4* indexedSource, const SRDWORD* indices, SRDWORD n) override { inner_->mulIndexed_115(dest, linearSource, indexedSource, indices, n); }
  void mulIndexed_116(srVector3* dest, const srVector3& constant, const srVector3* indexedSource, const SRDWORD* indices, SRDWORD n) override { inner_->mulIndexed_116(dest, constant, indexedSource, indices, n); }
  void mulIndexed_117(srVector3* dest, const srVector3* linearSource, const srVector3* indexedSource, const SRDWORD* indices, SRDWORD n) override { inner_->mulIndexed_117(dest, linearSource, indexedSource, indices, n); }
  void mulIndexed_118(float* dest, const float constant, const float* indexed, const SRDWORD* indices, const SRDWORD n) override { inner_->mulIndexed_118(dest, constant, indexed, indices, n); }
  void mulIndexed_119(float* dest, const float* linear, const float* indexed, const SRDWORD* indices, const SRDWORD n) override { inner_->mulIndexed_119(dest, linear, indexed, indices, n); }
  void toInt_120(SRLONG* dest, const float* fs, const SRDWORD n) override { inner_->toInt_120(dest, fs, n); }
  void invPoly_121(float* dest, const float* source, const srVector3& poly, const SRDWORD count) override { inner_->invPoly_121(dest, source, poly, count); }
  void abs_122(float* dest, const float* source, const SRDWORD n) override { inner_->abs_122(dest, source, n); }
  void neg_123(float* dest, const float* source, const SRDWORD n) override { inner_->neg_123(dest, source, n); }
  void cubic_124(float* dest, const float* source, const SRDWORD count) override { inner_->cubic_124(dest, source, count); }
  void dot_125(float* dest, const srVector4& cv, const srVector3* vs, const SRDWORD n) override { inner_->dot_125(dest, cv, vs, n); }
  void dot_126(float* dest, const srVector4* vs0, const srVector4* vs1, const SRDWORD n) override { inner_->dot_126(dest, vs0, vs1, n); }
  void dot_127(float* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override { inner_->dot_127(dest, cv, vs, n); }
  void dot_128(float* dest, const srVector3* vs0, const srVector3* vs1, const SRDWORD n) override { inner_->dot_128(dest, vs0, vs1, n); }
  void dot_129(float* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override { inner_->dot_129(dest, cv, vs, n); }
  void cross_130(srVector3* dest, const srVector3* vs0, const srVector3* vs1, const SRDWORD n) override { inner_->cross_130(dest, vs0, vs1, n); }
  void length_131(float* dest, const srVector4* vs, SRDWORD n) override { inner_->length_131(dest, vs, n); }
  void length_132(float* dest, const srVector3* vs, SRDWORD n) override { inner_->length_132(dest, vs, n); }
  void normalize_133(srVector4* dest, const srVector4* vs, const float length, const SRDWORD n) override { inner_->normalize_133(dest, vs, length, n); }
  void normalize_134(srVector3* dest, const srVector3* vs, const float length, const SRDWORD n) override { inner_->normalize_134(dest, vs, length, n); }
  void transform_135(srVector4* dst, const srVector3* src, const srMatrix4& m, const SRDWORD n) override { inner_->transform_135(dst, src, m, n); }
  void transform_136(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) override { inner_->transform_136(dst, src, m, n); }
  void transform_137(srVector3* dest, const srVector3* vs, const srMatrix4& matrix, const SRDWORD n) override { inner_->transform_137(dest, vs, matrix, n); }
  void dir_138(srVector3* dst, float* dst2, const srVector4* src, const SRDWORD n) override { inner_->dir_138(dst, dst2, src, n); }
  void dir_139(srVector3* dst, float* dst2, const srVector3* src, const SRDWORD n) override { inner_->dir_139(dst, dst2, src, n); }
  void copyW_140(float* d, const srVector4* s, const SRDWORD n) override { inner_->copyW_140(d, s, n); }
  void copyW_141(srVector4* d, const float* s, const SRDWORD n) override { inner_->copyW_141(d, s, n); }
  void copyW_142(srVector4* d, const float c, const SRDWORD n) override { inner_->copyW_142(d, c, n); }
  void transformOrtho_143(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) override { inner_->transformOrtho_143(dst, src, m, n); }
  void transformPerspective_144(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) override { inner_->transformPerspective_144(dst, src, m, n); }
  void mulAdd_145(srVector4* d, const srVector4& ca, const srVector4* srcm0, const srVector4* srcm1, const SRDWORD n) override { inner_->mulAdd_145(d, ca, srcm0, srcm1, n); }
  void mulAdd_146(srVector4* d, const srVector4* srca, const srVector4& cm, const srVector4* srcm, const SRDWORD n) override { inner_->mulAdd_146(d, srca, cm, srcm, n); }
  void mulAdd_147(srVector4* d, const srVector4& ca, const srVector4& cm, const srVector4* srcm, const SRDWORD n) override { inner_->mulAdd_147(d, ca, cm, srcm, n); }
  void divByW_148(srVector4* dst, const srVector4* src, const SRDWORD n) override { inner_->divByW_148(dst, src, n); }
  int srTestBoundingBox_149(const srMatrix4& m, const srVector3& min, const srVector3& max) override { return inner_->srTestBoundingBox_149(m, min, max); }
  void srSpecularPow_150(float* dest, const float* source, const float exponent, const SRDWORD count) override { inner_->srSpecularPow_150(dest, source, exponent, count); }
  void srCopyIndexedRemap_151(srVector3i* dst, const srVector3i* src, const SRDWORD* ixTable, const SRDWORD* remap, const SRDWORD count) override { inner_->srCopyIndexedRemap_151(dst, src, ixTable, remap, count); }
  void srSetIndexed_152(SRBYTE* dst, const srVector3i* src, const SRDWORD* ixTable, const SRDWORD count) override { inner_->srSetIndexed_152(dst, src, ixTable, count); }
  SRDWORD srCollectPos_153(SRDWORD* dst, const float* src, const SRDWORD count) override { return inner_->srCollectPos_153(dst, src, count); }
  SRDWORD srCollectNeg_154(SRDWORD* dst, const float* src, const SRDWORD count) override { return inner_->srCollectNeg_154(dst, src, count); }
  SRDWORD srCollectNonZero_155(SRDWORD* dst, const SRBYTE* src, const SRDWORD count) override { return inner_->srCollectNonZero_155(dst, src, count); }
  void srRemapInverse_156(SRDWORD* dst, const SRDWORD* map, const SRDWORD n) override { inner_->srRemapInverse_156(dst, map, n); }
  void srFloatToLinear_157(SRDWORD* d, const float* s, const SRDWORD n) override { inner_->srFloatToLinear_157(d, s, n); }
  void srLinearToFloat_158(float* d, const SRDWORD* s, const SRDWORD n) override { inner_->srLinearToFloat_158(d, s, n); }
  void srDirect3DConvertColor_159(SRDWORD* dst, const srVector4* src, const SRDWORD n) override { inner_->srDirect3DConvertColor_159(dst, src, n); }
  void transformIndexed_160(srVector3* dst, const srVector3* src, const SRDWORD* ixTable, const srMatrix4& m, const SRDWORD n) override { inner_->transformIndexed_160(dst, src, ixTable, m, n); }
  void transformIndexed_161(srVector4* dst, const srVector3* src, const SRDWORD* ixTable, const srMatrix4& m, const SRDWORD n) override { inner_->transformIndexed_161(dst, src, ixTable, m, n); }
  void dotIndexed_162(float* dest, const srVector4& cv, const srVector4* vs, const SRDWORD* ixTable, const SRDWORD n) override { inner_->dotIndexed_162(dest, cv, vs, ixTable, n); }
  SRDWORD srCullNoClip_163(SRDWORD* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override { return inner_->srCullNoClip_163(dest, cv, vs, n); }
  void reserved164_164(SRDWORD a, SRDWORD b) override { inner_->reserved164_164(a, b); }
  void reserved165_165() override { inner_->reserved165_165(); }
  void srGetClipFlags_166(SRBYTE* d, const srVector4* s, const SRDWORD n) override { inner_->srGetClipFlags_166(d, s, n); }
 protected:
  SrVP* inner_;
};

class CountingVP : public SrVP {
 public:
  explicit CountingVP(SrVP* inner) : inner_(inner) {}
  ~CountingVP() override { delete inner_; }
  CountingVP(const CountingVP&) = delete;
  CountingVP& operator=(const CountingVP&) = delete;
  // calls_[slot]: how often; items_[slot]: the sum of the last SRDWORD argument (usually the element count).
  unsigned long long calls_[kSlotCount] = {};
  unsigned long long items_[kSlotCount] = {};

  const char* getName_1() override { ++calls_[1]; return inner_->getName_1(); }
  int memcmp_2(const void* src0, const void* src1, const SRDWORD bytes) override { ++calls_[2]; items_[2] += bytes; return inner_->memcmp_2(src0, src1, bytes); }
  void memcopy_3(void* dest, const SRBYTE src, const SRDWORD bytes) override { ++calls_[3]; items_[3] += bytes; inner_->memcopy_3(dest, src, bytes); }
  void memcopy_4(void* dest, const void* src, const SRDWORD bytes) override { ++calls_[4]; items_[4] += bytes; inner_->memcopy_4(dest, src, bytes); }
  void prefetch_5(const void* dest, const SRDWORD bytes, SRDWORD unused) override { ++calls_[5]; items_[5] += unused; inner_->prefetch_5(dest, bytes, unused); }
  void copyInterleaved_6(void* dest, const void* src, SRDWORD dstPitch, SRDWORD srcPitch, SRDWORD width, SRDWORD n) override { ++calls_[6]; items_[6] += n; inner_->copyInterleaved_6(dest, src, dstPitch, srcPitch, width, n); }
  void swap_7(void* d0, void* d1, const SRDWORD bytes) override { ++calls_[7]; items_[7] += bytes; inner_->swap_7(d0, d1, bytes); }
  void copy_8(srVector4* dest, const srVector3* s0, const float* s1, const SRDWORD n) override { ++calls_[8]; items_[8] += n; inner_->copy_8(dest, s0, s1, n); }
  void copy_9(srVector4* dest, const srVector3* s0, const float c, const SRDWORD n) override { ++calls_[9]; items_[9] += n; inner_->copy_9(dest, s0, c, n); }
  void copy_10(srVector4* dest, const srVector4& constant, const SRDWORD n) override { ++calls_[10]; items_[10] += n; inner_->copy_10(dest, constant, n); }
  void copy_11(srVector3* dest, const srVector4* vs, const SRDWORD n) override { ++calls_[11]; items_[11] += n; inner_->copy_11(dest, vs, n); }
  void copy_12(srVector3* dest, const srVector3& cv, const SRDWORD n) override { ++calls_[12]; items_[12] += n; inner_->copy_12(dest, cv, n); }
  void copy_13(srVector2* dest, const srVector2& cv, const SRDWORD n) override { ++calls_[13]; items_[13] += n; inner_->copy_13(dest, cv, n); }
  void copy_14(SRDWORD* dest, const SRDWORD c, const SRDWORD n) override { ++calls_[14]; items_[14] += n; inner_->copy_14(dest, c, n); }
  void reverse_15(SRDWORD* dest, const SRDWORD* s, const SRDWORD n) override { ++calls_[15]; items_[15] += n; inner_->reverse_15(dest, s, n); }
  void and_16(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) override { ++calls_[16]; items_[16] += n; inner_->and_16(dest, s0, s1, n); }
  void and_17(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) override { ++calls_[17]; items_[17] += n; inner_->and_17(dest, s, c, n); }
  void or_18(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) override { ++calls_[18]; items_[18] += n; inner_->or_18(dest, s0, s1, n); }
  void or_19(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) override { ++calls_[19]; items_[19] += n; inner_->or_19(dest, s, c, n); }
  void xor_20(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) override { ++calls_[20]; items_[20] += n; inner_->xor_20(dest, s0, s1, n); }
  void xor_21(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) override { ++calls_[21]; items_[21] += n; inner_->xor_21(dest, s, c, n); }
  void asr_22(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) override { ++calls_[22]; items_[22] += n; inner_->asr_22(dest, s0, sh, n); }
  void asrAnd_23(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD mask, const SRDWORD n) override { ++calls_[23]; items_[23] += n; inner_->asrAnd_23(dest, s0, sh, mask, n); }
  void lsr_24(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) override { ++calls_[24]; items_[24] += n; inner_->lsr_24(dest, s0, sh, n); }
  void lsl_25(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) override { ++calls_[25]; items_[25] += n; inner_->lsl_25(dest, s0, sh, n); }
  void lslAnd_26(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD mask, const SRDWORD n) override { ++calls_[26]; items_[26] += n; inner_->lslAnd_26(dest, s0, sh, mask, n); }
  int isEqual_27(const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) override { ++calls_[27]; items_[27] += n; return inner_->isEqual_27(s0, s1, n); }
  int isEqual_28(const SRDWORD* s0, const SRDWORD c, const SRDWORD n) override { ++calls_[28]; items_[28] += n; return inner_->isEqual_28(s0, c, n); }
  float max_29(const float* src, const SRDWORD n) override { ++calls_[29]; items_[29] += n; return inner_->max_29(src, n); }
  SRDWORD min_30(const SRDWORD* s0, const SRDWORD n) override { ++calls_[30]; items_[30] += n; return inner_->min_30(s0, n); }
  float min_31(const float* src, const SRDWORD n) override { ++calls_[31]; items_[31] += n; return inner_->min_31(src, n); }
  SRDWORD max_32(const SRDWORD* s0, const SRDWORD n) override { ++calls_[32]; items_[32] += n; return inner_->max_32(s0, n); }
  void copyIndexed_33(srVector4* dest, const srARGB* src, const SRDWORD* indices, SRDWORD n) override { ++calls_[33]; items_[33] += n; inner_->copyIndexed_33(dest, src, indices, n); }
  void copyIndexed_34(srVector4* dest, const srVector4* src, const SRDWORD* indices, SRDWORD n) override { ++calls_[34]; items_[34] += n; inner_->copyIndexed_34(dest, src, indices, n); }
  void copyIndexed_35(srVector4* dest, const srVector3* src, const SRDWORD* indices, SRDWORD n) override { ++calls_[35]; items_[35] += n; inner_->copyIndexed_35(dest, src, indices, n); }
  void copyIndexed_36(srVector4* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) override { ++calls_[36]; items_[36] += n; inner_->copyIndexed_36(dest, src, indices, n); }
  void copyIndexed_37(srVector3* dest, const srVector4* src, const SRDWORD* indices, SRDWORD n) override { ++calls_[37]; items_[37] += n; inner_->copyIndexed_37(dest, src, indices, n); }
  void copyIndexed_38(srVector3* dest, const srVector3* src, const SRDWORD* indices, SRDWORD n) override { ++calls_[38]; items_[38] += n; inner_->copyIndexed_38(dest, src, indices, n); }
  void copyIndexed_39(srVector3* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) override { ++calls_[39]; items_[39] += n; inner_->copyIndexed_39(dest, src, indices, n); }
  void copyIndexed_40(srVector2* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) override { ++calls_[40]; items_[40] += n; inner_->copyIndexed_40(dest, src, indices, n); }
  void copyIndexed_41(SRDWORD* dst, const SRDWORD* src, const SRDWORD* ixTable, SRDWORD n) override { ++calls_[41]; items_[41] += n; inner_->copyIndexed_41(dst, src, ixTable, n); }
  void addS_42(SRBYTE* d, const SRBYTE* s0, const SRBYTE* s1, const SRDWORD n) override { ++calls_[42]; items_[42] += n; inner_->addS_42(d, s0, s1, n); }
  void addS_43(SRBYTE* d, const SRBYTE* s, const SRBYTE c, const SRDWORD n) override { ++calls_[43]; items_[43] += n; inner_->addS_43(d, s, c, n); }
  void subS_44(SRBYTE* d, const SRBYTE* s0, const SRBYTE* s1, const SRDWORD n) override { ++calls_[44]; items_[44] += n; inner_->subS_44(d, s0, s1, n); }
  void subS_45(SRBYTE* d, const SRBYTE c, const SRBYTE* s, const SRDWORD n) override { ++calls_[45]; items_[45] += n; inner_->subS_45(d, c, s, n); }
  void subS_46(SRBYTE* d, const SRBYTE* s, const SRBYTE c, const SRDWORD n) override { ++calls_[46]; items_[46] += n; inner_->subS_46(d, s, c, n); }
  void toFloat_47(float* d, const SRBYTE* s, const SRDWORD n) override { ++calls_[47]; items_[47] += n; inner_->toFloat_47(d, s, n); }
  void add_48(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) override { ++calls_[48]; items_[48] += n; inner_->add_48(dest, vs, fs, n); }
  void add_49(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) override { ++calls_[49]; items_[49] += n; inner_->add_49(dest, cv, fs, n); }
  void add_50(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override { ++calls_[50]; items_[50] += n; inner_->add_50(dest, cv, vs, n); }
  void add_51(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) override { ++calls_[51]; items_[51] += n; inner_->add_51(dest, vs, fs, n); }
  void add_52(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) override { ++calls_[52]; items_[52] += n; inner_->add_52(dest, cv, fs, n); }
  void add_53(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override { ++calls_[53]; items_[53] += n; inner_->add_53(dest, cv, vs, n); }
  void add_54(float* d, const float* fs0, const float* fs1, const SRDWORD n) override { ++calls_[54]; items_[54] += n; inner_->add_54(d, fs0, fs1, n); }
  void add_55(float* d, const float cf, const float* source, const SRDWORD n) override { ++calls_[55]; items_[55] += n; inner_->add_55(d, cf, source, n); }
  void sub_56(srVector4* dest, const float* fs, const srVector4* vs, const SRDWORD n) override { ++calls_[56]; items_[56] += n; inner_->sub_56(dest, fs, vs, n); }
  void sub_57(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) override { ++calls_[57]; items_[57] += n; inner_->sub_57(dest, vs, fs, n); }
  void sub_58(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) override { ++calls_[58]; items_[58] += n; inner_->sub_58(dest, cv, fs, n); }
  void sub_59(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override { ++calls_[59]; items_[59] += n; inner_->sub_59(dest, cv, vs, n); }
  void sub_60(srVector3* dest, const float* fs, const srVector3* vs, const SRDWORD n) override { ++calls_[60]; items_[60] += n; inner_->sub_60(dest, fs, vs, n); }
  void sub_61(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) override { ++calls_[61]; items_[61] += n; inner_->sub_61(dest, vs, fs, n); }
  void sub_62(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) override { ++calls_[62]; items_[62] += n; inner_->sub_62(dest, cv, fs, n); }
  void sub_63(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override { ++calls_[63]; items_[63] += n; inner_->sub_63(dest, cv, vs, n); }
  void sub_64(float* d, const float* fs0, const float* fs1, const SRDWORD n) override { ++calls_[64]; items_[64] += n; inner_->sub_64(d, fs0, fs1, n); }
  void sub_65(float* d, const float cf, const float* source, const SRDWORD n) override { ++calls_[65]; items_[65] += n; inner_->sub_65(d, cf, source, n); }
  void mul_66(srMatrix4* dst, const srMatrix4* ms0, const srMatrix4* ms1, const SRDWORD n) override { ++calls_[66]; items_[66] += n; inner_->mul_66(dst, ms0, ms1, n); }
  void mul_67(srMatrix4& dst, const srMatrix4& ms0, const srMatrix4& ms1) override { ++calls_[67]; inner_->mul_67(dst, ms0, ms1); }
  void mul_68(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) override { ++calls_[68]; items_[68] += n; inner_->mul_68(dest, vs, fs, n); }
  void mul_69(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) override { ++calls_[69]; items_[69] += n; inner_->mul_69(dest, cv, fs, n); }
  void mul_70(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override { ++calls_[70]; items_[70] += n; inner_->mul_70(dest, cv, vs, n); }
  void mul_71(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) override { ++calls_[71]; items_[71] += n; inner_->mul_71(dest, vs, fs, n); }
  void mul_72(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) override { ++calls_[72]; items_[72] += n; inner_->mul_72(dest, cv, fs, n); }
  void mul_73(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override { ++calls_[73]; items_[73] += n; inner_->mul_73(dest, cv, vs, n); }
  void mul_74(float* d, const float c, const float* fs0, const float* fs1, const SRDWORD n) override { ++calls_[74]; items_[74] += n; inner_->mul_74(d, c, fs0, fs1, n); }
  void mul_75(float* d, const float* fs0, const float* fs1, const SRDWORD n) override { ++calls_[75]; items_[75] += n; inner_->mul_75(d, fs0, fs1, n); }
  void mul_76(float* d, const float cf, const float* multiplier, const SRDWORD n) override { ++calls_[76]; items_[76] += n; inner_->mul_76(d, cf, multiplier, n); }
  void div_77(srVector4* dest, const float* fs, const srVector4* vs, const SRDWORD n) override { ++calls_[77]; items_[77] += n; inner_->div_77(dest, fs, vs, n); }
  void div_78(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) override { ++calls_[78]; items_[78] += n; inner_->div_78(dest, vs, fs, n); }
  void div_79(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) override { ++calls_[79]; items_[79] += n; inner_->div_79(dest, cv, fs, n); }
  void div_80(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override { ++calls_[80]; items_[80] += n; inner_->div_80(dest, cv, vs, n); }
  void div_81(srVector3* dest, const float* fs, const srVector3* vs, const SRDWORD n) override { ++calls_[81]; items_[81] += n; inner_->div_81(dest, fs, vs, n); }
  void div_82(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) override { ++calls_[82]; items_[82] += n; inner_->div_82(dest, vs, fs, n); }
  void div_83(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) override { ++calls_[83]; items_[83] += n; inner_->div_83(dest, cv, fs, n); }
  void div_84(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override { ++calls_[84]; items_[84] += n; inner_->div_84(dest, cv, vs, n); }
  void div_85(srVector2* dest, const srVector2* vs, const float* fs, const SRDWORD n) override { ++calls_[85]; items_[85] += n; inner_->div_85(dest, vs, fs, n); }
  void div_86(float* d, const float* fs0, const float* fs1, const SRDWORD n) override { ++calls_[86]; items_[86] += n; inner_->div_86(d, fs0, fs1, n); }
  void div_87(float* d, const float cf, const float* divisor, const SRDWORD n) override { ++calls_[87]; items_[87] += n; inner_->div_87(d, cf, divisor, n); }
  void clamp_88(float* dest, const float* source, const float min, const float max, const SRDWORD n) override { ++calls_[88]; items_[88] += n; inner_->clamp_88(dest, source, min, max, n); }
  void clampMin_89(float* dest, const float* source, const float min, const SRDWORD n) override { ++calls_[89]; items_[89] += n; inner_->clampMin_89(dest, source, min, n); }
  void clampMax_90(float* dest, const float* source, const float max, const SRDWORD n) override { ++calls_[90]; items_[90] += n; inner_->clampMax_90(dest, source, max, n); }
  void clampUnit_91(float* dest, const float* source, const SRDWORD n) override { ++calls_[91]; items_[91] += n; inner_->clampUnit_91(dest, source, n); }
  void sqrt_92(float* dest, const float* source, SRDWORD n) override { ++calls_[92]; items_[92] += n; inner_->sqrt_92(dest, source, n); }
  void isqrt_93(float* dest, const float* source, SRDWORD n) override { ++calls_[93]; items_[93] += n; inner_->isqrt_93(dest, source, n); }
  void lerp_94(float* dest, const float* target, const float* source, const float constant, SRDWORD n) override { ++calls_[94]; items_[94] += n; inner_->lerp_94(dest, target, source, constant, n); }
  int isNeg_95(const float* dest, const SRDWORD n) override { ++calls_[95]; items_[95] += n; return inner_->isNeg_95(dest, n); }
  int isPos_96(const float* dest, const SRDWORD n) override { ++calls_[96]; items_[96] += n; return inner_->isPos_96(dest, n); }
  int isZero_97(const float* dest, const SRDWORD n) override { ++calls_[97]; items_[97] += n; return inner_->isZero_97(dest, n); }
  void minMax_98(const srVector4* s0, srVector4& min, srVector4& max, const SRDWORD n) override { ++calls_[98]; items_[98] += n; inner_->minMax_98(s0, min, max, n); }
  void minMax_99(const srVector3* s0, srVector3& min, srVector3& max, const SRDWORD n) override { ++calls_[99]; items_[99] += n; inner_->minMax_99(s0, min, max, n); }
  void minMax_100(const float* src, float& min, float& max, const SRDWORD n) override { ++calls_[100]; items_[100] += n; inner_->minMax_100(src, min, max, n); }
  float sum_101(const float* src, const SRDWORD n) override { ++calls_[101]; items_[101] += n; return inner_->sum_101(src, n); }
  void axpy_102(srVector4* d, const srVector4* srca, const srVector4& cm, const float* srcm0, const float* srcm1, const SRDWORD n) override { ++calls_[102]; items_[102] += n; inner_->axpy_102(d, srca, cm, srcm0, srcm1, n); }
  void axpy_103(srVector4* d, const srVector4& ca, const srVector4& cm, const float* srcm0, const float* srcm1, const SRDWORD n) override { ++calls_[103]; items_[103] += n; inner_->axpy_103(d, ca, cm, srcm0, srcm1, n); }
  void axpy_104(srVector4* d, const srVector4* srca, const srVector4* c, const float* srcm, const SRDWORD n) override { ++calls_[104]; items_[104] += n; inner_->axpy_104(d, srca, c, srcm, n); }
  void axpy_105(srVector4* d, const srVector4* srca, const srVector4& c, const float* srcm, const SRDWORD n) override { ++calls_[105]; items_[105] += n; inner_->axpy_105(d, srca, c, srcm, n); }
  void axpy_106(srVector4* d, const srVector4& srca, const srVector4* c, const float* srcm, const SRDWORD n) override { ++calls_[106]; items_[106] += n; inner_->axpy_106(d, srca, c, srcm, n); }
  void axpy_107(srVector4* d, const srVector4& srca, const srVector4& c, const float* srcm, const SRDWORD n) override { ++calls_[107]; items_[107] += n; inner_->axpy_107(d, srca, c, srcm, n); }
  void axpy_108(float* dest, const float* srca, const float scale, const float* srcs, const float* srcm, const SRDWORD n) override { ++calls_[108]; items_[108] += n; inner_->axpy_108(dest, srca, scale, srcs, srcm, n); }
  void axpy_109(float* dest, const float ca, const float scale, const float* srcs, const float* srcm, const SRDWORD n) override { ++calls_[109]; items_[109] += n; inner_->axpy_109(dest, ca, scale, srcs, srcm, n); }
  void axpy_110(float* dest, const float* srca, const float* srcs, const float* srcm, const SRDWORD n) override { ++calls_[110]; items_[110] += n; inner_->axpy_110(dest, srca, srcs, srcm, n); }
  void axpy_111(float* dest, const float* srca, const float constant, const float* srcm, const SRDWORD n) override { ++calls_[111]; items_[111] += n; inner_->axpy_111(dest, srca, constant, srcm, n); }
  void axpy_112(float* dest, const float ca, const float* srcs, const float* srcm, const SRDWORD n) override { ++calls_[112]; items_[112] += n; inner_->axpy_112(dest, ca, srcs, srcm, n); }
  void axpy_113(float* dest, const float ca, const float constant, const float* srcm, const SRDWORD n) override { ++calls_[113]; items_[113] += n; inner_->axpy_113(dest, ca, constant, srcm, n); }
  void mulIndexed_114(srVector4* dest, const srVector4& constant, const srVector4* indexedSource, const SRDWORD* indices, SRDWORD n) override { ++calls_[114]; items_[114] += n; inner_->mulIndexed_114(dest, constant, indexedSource, indices, n); }
  void mulIndexed_115(srVector4* dest, const srVector4* linearSource, const srVector4* indexedSource, const SRDWORD* indices, SRDWORD n) override { ++calls_[115]; items_[115] += n; inner_->mulIndexed_115(dest, linearSource, indexedSource, indices, n); }
  void mulIndexed_116(srVector3* dest, const srVector3& constant, const srVector3* indexedSource, const SRDWORD* indices, SRDWORD n) override { ++calls_[116]; items_[116] += n; inner_->mulIndexed_116(dest, constant, indexedSource, indices, n); }
  void mulIndexed_117(srVector3* dest, const srVector3* linearSource, const srVector3* indexedSource, const SRDWORD* indices, SRDWORD n) override { ++calls_[117]; items_[117] += n; inner_->mulIndexed_117(dest, linearSource, indexedSource, indices, n); }
  void mulIndexed_118(float* dest, const float constant, const float* indexed, const SRDWORD* indices, const SRDWORD n) override { ++calls_[118]; items_[118] += n; inner_->mulIndexed_118(dest, constant, indexed, indices, n); }
  void mulIndexed_119(float* dest, const float* linear, const float* indexed, const SRDWORD* indices, const SRDWORD n) override { ++calls_[119]; items_[119] += n; inner_->mulIndexed_119(dest, linear, indexed, indices, n); }
  void toInt_120(SRLONG* dest, const float* fs, const SRDWORD n) override { ++calls_[120]; items_[120] += n; inner_->toInt_120(dest, fs, n); }
  void invPoly_121(float* dest, const float* source, const srVector3& poly, const SRDWORD count) override { ++calls_[121]; items_[121] += count; inner_->invPoly_121(dest, source, poly, count); }
  void abs_122(float* dest, const float* source, const SRDWORD n) override { ++calls_[122]; items_[122] += n; inner_->abs_122(dest, source, n); }
  void neg_123(float* dest, const float* source, const SRDWORD n) override { ++calls_[123]; items_[123] += n; inner_->neg_123(dest, source, n); }
  void cubic_124(float* dest, const float* source, const SRDWORD count) override { ++calls_[124]; items_[124] += count; inner_->cubic_124(dest, source, count); }
  void dot_125(float* dest, const srVector4& cv, const srVector3* vs, const SRDWORD n) override { ++calls_[125]; items_[125] += n; inner_->dot_125(dest, cv, vs, n); }
  void dot_126(float* dest, const srVector4* vs0, const srVector4* vs1, const SRDWORD n) override { ++calls_[126]; items_[126] += n; inner_->dot_126(dest, vs0, vs1, n); }
  void dot_127(float* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override { ++calls_[127]; items_[127] += n; inner_->dot_127(dest, cv, vs, n); }
  void dot_128(float* dest, const srVector3* vs0, const srVector3* vs1, const SRDWORD n) override { ++calls_[128]; items_[128] += n; inner_->dot_128(dest, vs0, vs1, n); }
  void dot_129(float* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) override { ++calls_[129]; items_[129] += n; inner_->dot_129(dest, cv, vs, n); }
  void cross_130(srVector3* dest, const srVector3* vs0, const srVector3* vs1, const SRDWORD n) override { ++calls_[130]; items_[130] += n; inner_->cross_130(dest, vs0, vs1, n); }
  void length_131(float* dest, const srVector4* vs, SRDWORD n) override { ++calls_[131]; items_[131] += n; inner_->length_131(dest, vs, n); }
  void length_132(float* dest, const srVector3* vs, SRDWORD n) override { ++calls_[132]; items_[132] += n; inner_->length_132(dest, vs, n); }
  void normalize_133(srVector4* dest, const srVector4* vs, const float length, const SRDWORD n) override { ++calls_[133]; items_[133] += n; inner_->normalize_133(dest, vs, length, n); }
  void normalize_134(srVector3* dest, const srVector3* vs, const float length, const SRDWORD n) override { ++calls_[134]; items_[134] += n; inner_->normalize_134(dest, vs, length, n); }
  void transform_135(srVector4* dst, const srVector3* src, const srMatrix4& m, const SRDWORD n) override { ++calls_[135]; items_[135] += n; inner_->transform_135(dst, src, m, n); }
  void transform_136(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) override { ++calls_[136]; items_[136] += n; inner_->transform_136(dst, src, m, n); }
  void transform_137(srVector3* dest, const srVector3* vs, const srMatrix4& matrix, const SRDWORD n) override { ++calls_[137]; items_[137] += n; inner_->transform_137(dest, vs, matrix, n); }
  void dir_138(srVector3* dst, float* dst2, const srVector4* src, const SRDWORD n) override { ++calls_[138]; items_[138] += n; inner_->dir_138(dst, dst2, src, n); }
  void dir_139(srVector3* dst, float* dst2, const srVector3* src, const SRDWORD n) override { ++calls_[139]; items_[139] += n; inner_->dir_139(dst, dst2, src, n); }
  void copyW_140(float* d, const srVector4* s, const SRDWORD n) override { ++calls_[140]; items_[140] += n; inner_->copyW_140(d, s, n); }
  void copyW_141(srVector4* d, const float* s, const SRDWORD n) override { ++calls_[141]; items_[141] += n; inner_->copyW_141(d, s, n); }
  void copyW_142(srVector4* d, const float c, const SRDWORD n) override { ++calls_[142]; items_[142] += n; inner_->copyW_142(d, c, n); }
  void transformOrtho_143(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) override { ++calls_[143]; items_[143] += n; inner_->transformOrtho_143(dst, src, m, n); }
  void transformPerspective_144(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) override { ++calls_[144]; items_[144] += n; inner_->transformPerspective_144(dst, src, m, n); }
  void mulAdd_145(srVector4* d, const srVector4& ca, const srVector4* srcm0, const srVector4* srcm1, const SRDWORD n) override { ++calls_[145]; items_[145] += n; inner_->mulAdd_145(d, ca, srcm0, srcm1, n); }
  void mulAdd_146(srVector4* d, const srVector4* srca, const srVector4& cm, const srVector4* srcm, const SRDWORD n) override { ++calls_[146]; items_[146] += n; inner_->mulAdd_146(d, srca, cm, srcm, n); }
  void mulAdd_147(srVector4* d, const srVector4& ca, const srVector4& cm, const srVector4* srcm, const SRDWORD n) override { ++calls_[147]; items_[147] += n; inner_->mulAdd_147(d, ca, cm, srcm, n); }
  void divByW_148(srVector4* dst, const srVector4* src, const SRDWORD n) override { ++calls_[148]; items_[148] += n; inner_->divByW_148(dst, src, n); }
  int srTestBoundingBox_149(const srMatrix4& m, const srVector3& min, const srVector3& max) override { ++calls_[149]; return inner_->srTestBoundingBox_149(m, min, max); }
  void srSpecularPow_150(float* dest, const float* source, const float exponent, const SRDWORD count) override { ++calls_[150]; items_[150] += count; inner_->srSpecularPow_150(dest, source, exponent, count); }
  void srCopyIndexedRemap_151(srVector3i* dst, const srVector3i* src, const SRDWORD* ixTable, const SRDWORD* remap, const SRDWORD count) override { ++calls_[151]; items_[151] += count; inner_->srCopyIndexedRemap_151(dst, src, ixTable, remap, count); }
  void srSetIndexed_152(SRBYTE* dst, const srVector3i* src, const SRDWORD* ixTable, const SRDWORD count) override { ++calls_[152]; items_[152] += count; inner_->srSetIndexed_152(dst, src, ixTable, count); }
  SRDWORD srCollectPos_153(SRDWORD* dst, const float* src, const SRDWORD count) override { ++calls_[153]; items_[153] += count; return inner_->srCollectPos_153(dst, src, count); }
  SRDWORD srCollectNeg_154(SRDWORD* dst, const float* src, const SRDWORD count) override { ++calls_[154]; items_[154] += count; return inner_->srCollectNeg_154(dst, src, count); }
  SRDWORD srCollectNonZero_155(SRDWORD* dst, const SRBYTE* src, const SRDWORD count) override { ++calls_[155]; items_[155] += count; return inner_->srCollectNonZero_155(dst, src, count); }
  void srRemapInverse_156(SRDWORD* dst, const SRDWORD* map, const SRDWORD n) override { ++calls_[156]; items_[156] += n; inner_->srRemapInverse_156(dst, map, n); }
  void srFloatToLinear_157(SRDWORD* d, const float* s, const SRDWORD n) override { ++calls_[157]; items_[157] += n; inner_->srFloatToLinear_157(d, s, n); }
  void srLinearToFloat_158(float* d, const SRDWORD* s, const SRDWORD n) override { ++calls_[158]; items_[158] += n; inner_->srLinearToFloat_158(d, s, n); }
  void srDirect3DConvertColor_159(SRDWORD* dst, const srVector4* src, const SRDWORD n) override { ++calls_[159]; items_[159] += n; inner_->srDirect3DConvertColor_159(dst, src, n); }
  void transformIndexed_160(srVector3* dst, const srVector3* src, const SRDWORD* ixTable, const srMatrix4& m, const SRDWORD n) override { ++calls_[160]; items_[160] += n; inner_->transformIndexed_160(dst, src, ixTable, m, n); }
  void transformIndexed_161(srVector4* dst, const srVector3* src, const SRDWORD* ixTable, const srMatrix4& m, const SRDWORD n) override { ++calls_[161]; items_[161] += n; inner_->transformIndexed_161(dst, src, ixTable, m, n); }
  void dotIndexed_162(float* dest, const srVector4& cv, const srVector4* vs, const SRDWORD* ixTable, const SRDWORD n) override { ++calls_[162]; items_[162] += n; inner_->dotIndexed_162(dest, cv, vs, ixTable, n); }
  SRDWORD srCullNoClip_163(SRDWORD* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) override { ++calls_[163]; items_[163] += n; return inner_->srCullNoClip_163(dest, cv, vs, n); }
  void reserved164_164(SRDWORD a, SRDWORD b) override { ++calls_[164]; items_[164] += b; inner_->reserved164_164(a, b); }
  void reserved165_165() override { ++calls_[165]; inner_->reserved165_165(); }
  void srGetClipFlags_166(SRBYTE* d, const srVector4* s, const SRDWORD n) override { ++calls_[166]; items_[166] += n; inner_->srGetClipFlags_166(d, s, n); }
 private:
  SrVP* inner_;
};

}  // namespace srvp
