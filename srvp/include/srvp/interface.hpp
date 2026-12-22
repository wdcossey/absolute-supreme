// The vertex pipeline interface of sr.dll ("srVP"), as a C++ class with the same vtable as the
// original srVP_*.dll pipelines (MSVC x86: __thiscall, callee pops its arguments).
//
// Generated from the method names sr.dll's own debug wrapper (srDebugVP) logs, one per vtable slot;
// the argument sizes were checked against the "ret N" of every slot in sr.dll, srVP_Generic.dll and
// srVP_PentiumII.dll. Overloads in the original are given unique names here (name_slot): MSVC groups
// overloaded virtual functions in the vtable, so unique names are what keeps declaration order equal
// to slot order.
#pragma once

#include <cstdint>

namespace srvp {

using SRDWORD = std::uint32_t;
using SRBYTE = std::uint8_t;
using SRLONG = std::int32_t;

struct srVector2 { float x, y; };
struct srVector3 { float x, y, z; };
struct srVector4 { float x, y, z, w; };
struct srVector3i { SRDWORD v[3]; };       // three vertex indices (a triangle)
struct srARGB { SRBYTE b, g, r, a; };       // a D3D-style colour as it sits in memory
struct srMatrix4 { float m[4][4]; };        // row-major: x' = m[0][0]*x + m[0][1]*y + m[0][2]*z + m[0][3]

static_assert(sizeof(srVector3) == 12 && sizeof(srVector4) == 16 && sizeof(srMatrix4) == 64);
static_assert(sizeof(srVector3i) == 12 && sizeof(srARGB) == 4);

// srGetVectorProcessorAPI() of the original pipelines; sr.dll wants more than 0x118.
constexpr SRDWORD kApiVersion = 0x119;
constexpr int kSlotCount = 167;

class SrVP {
 public:
  virtual ~SrVP() = default;  // slot 0 (scalar deleting destructor; sr.dll calls it with 1 on release)
  virtual const char* getName_1() = 0;  // 1: name shown in sr.dll's log
  virtual int memcmp_2(const void* src0, const void* src1, const SRDWORD bytes) = 0;  // 2: memcmp (const void* src0, const void* src1, const SRDWORD bytes)
  virtual void memcopy_3(void* dest, const SRBYTE src, const SRDWORD bytes) = 0;  // 3: memcopy (void* dest, const SRBYTE src, const SRDWORD bytes)
  virtual void memcopy_4(void* dest, const void* src, const SRDWORD bytes) = 0;  // 4: memcopy (void* dest, const void* src, const SRDWORD bytes)
  virtual void prefetch_5(const void* dest, const SRDWORD bytes, SRDWORD unused) = 0;  // 5: prefetch (const void* dest, const SRDWORD bytes)
  virtual void copyInterleaved_6(void* dest, const void* src, SRDWORD dstPitch, SRDWORD srcPitch, SRDWORD width, SRDWORD n) = 0;  // 6: copyInterleaved(void* dest, const void* src, SRDWORD dstPitch, SRDWORD srcPitch, SRDWORD width, SRDWORD n)
  virtual void swap_7(void* d0, void* d1, const SRDWORD bytes) = 0;  // 7: swap (void* d0, void* d1, const SRDWORD bytes)
  virtual void copy_8(srVector4* dest, const srVector3* s0, const float* s1, const SRDWORD n) = 0;  // 8: copy (srVector4* dest, const srVector3* s0, const float* s1, const SRDWORD n)
  virtual void copy_9(srVector4* dest, const srVector3* s0, const float c, const SRDWORD n) = 0;  // 9: copy (srVector4* dest, const srVector3* s0, const float c, const SRDWORD n);
  virtual void copy_10(srVector4* dest, const srVector4& constant, const SRDWORD n) = 0;  // 10: copy (srVector4* dest, const srVector4& constant, const SRDWORD n);
  virtual void copy_11(srVector3* dest, const srVector4* vs, const SRDWORD n) = 0;  // 11: copy (srVector3* dest, const srVector4* vs, const SRDWORD n)
  virtual void copy_12(srVector3* dest, const srVector3& cv, const SRDWORD n) = 0;  // 12: copy (srVector3* dest, const srVector3& cv, const SRDWORD n)
  virtual void copy_13(srVector2* dest, const srVector2& cv, const SRDWORD n) = 0;  // 13: copy (srVector2* dest, const srVector2& cv, const SRDWORD n)
  virtual void copy_14(SRDWORD* dest, const SRDWORD c, const SRDWORD n) = 0;  // 14: copy (SRDWORD* dest, const SRDWORD c, const SRDWORD n)
  virtual void reverse_15(SRDWORD* dest, const SRDWORD* s, const SRDWORD n) = 0;  // 15: reverse (SRDWORD* dest, const SRDWORD* s, const SRDWORD n)
  virtual void and_16(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) = 0;  // 16: and (SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n)
  virtual void and_17(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) = 0;  // 17: and (SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n)
  virtual void or_18(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) = 0;  // 18: or (SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n)
  virtual void or_19(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) = 0;  // 19: or (SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n)
  virtual void xor_20(SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) = 0;  // 20: xor (SRDWORD* dest, const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n)
  virtual void xor_21(SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n) = 0;  // 21: xor (SRDWORD* dest, const SRDWORD* s, const SRDWORD c, const SRDWORD n)
  virtual void asr_22(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) = 0;  // 22: asr (SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n)
  virtual void asrAnd_23(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD mask, const SRDWORD n) = 0;  // 23: asrAnd (SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD mask, const SRDWORD n)
  virtual void lsr_24(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) = 0;  // 24: lsr (SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n)
  virtual void lsl_25(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n) = 0;  // 25: lsl (SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD n)
  virtual void lslAnd_26(SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD mask, const SRDWORD n) = 0;  // 26: lslAnd (SRDWORD* dest, const SRDWORD* s0, const SRDWORD sh, const SRDWORD mask, const SRDWORD n)
  virtual int isEqual_27(const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n) = 0;  // 27: isEqual (const SRDWORD* s0, const SRDWORD* s1, const SRDWORD n)
  virtual int isEqual_28(const SRDWORD* s0, const SRDWORD c, const SRDWORD n) = 0;  // 28: isEqual (const SRDWORD* s0, const SRDWORD c, const SRDWORD n)
  virtual float max_29(const float* src, const SRDWORD n) = 0;  // 29: max (const float* src, const SRDWORD n);
  virtual SRDWORD min_30(const SRDWORD* s0, const SRDWORD n) = 0;  // 30: min (const SRDWORD* s0, const SRDWORD n)
  virtual float min_31(const float* src, const SRDWORD n) = 0;  // 31: min (const float* src, const SRDWORD n);
  virtual SRDWORD max_32(const SRDWORD* s0, const SRDWORD n) = 0;  // 32: max (const SRDWORD* s0, const SRDWORD n)
  virtual void copyIndexed_33(srVector4* dest, const srARGB* src, const SRDWORD* indices, SRDWORD n) = 0;  // 33: copyIndexed (srVector4* dest, const srARGB* src, const SRDWORD* indices, SRDWORD n)
  virtual void copyIndexed_34(srVector4* dest, const srVector4* src, const SRDWORD* indices, SRDWORD n) = 0;  // 34: copyIndexed (srVector4* dest, const srVector4* src, const SRDWORD* indices, SRDWORD n)
  virtual void copyIndexed_35(srVector4* dest, const srVector3* src, const SRDWORD* indices, SRDWORD n) = 0;  // 35: copyIndexed (srVector4* dest, const srVector3* src, const SRDWORD* indices, SRDWORD n)
  virtual void copyIndexed_36(srVector4* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) = 0;  // 36: copyIndexed (srVector4* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n)
  virtual void copyIndexed_37(srVector3* dest, const srVector4* src, const SRDWORD* indices, SRDWORD n) = 0;  // 37: copyIndexed (srVector3* dest, const srVector4* src, const SRDWORD* indices, SRDWORD n)
  virtual void copyIndexed_38(srVector3* dest, const srVector3* src, const SRDWORD* indices, SRDWORD n) = 0;  // 38: copyIndexed (srVector3* dest, const srVector3* src, const SRDWORD* indices, SRDWORD n)
  virtual void copyIndexed_39(srVector3* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) = 0;  // 39: copyIndexed (srVector3* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n)
  virtual void copyIndexed_40(srVector2* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n) = 0;  // 40: copyIndexed (srVector2* dest, const srVector2* src, const SRDWORD* indices, SRDWORD n)
  virtual void copyIndexed_41(SRDWORD* dst, const SRDWORD* src, const SRDWORD* ixTable, SRDWORD n) = 0;  // 41: copyIndexed (SRDWORD* dst, const SRDWORD* src, const SRDWORD* ixTable, SRDWORD n)
  virtual void addS_42(SRBYTE* d, const SRBYTE* s0, const SRBYTE* s1, const SRDWORD n) = 0;  // 42: addS (SRBYTE* d, const SRBYTE* s0, const SRBYTE* s1, const SRDWORD n)
  virtual void addS_43(SRBYTE* d, const SRBYTE* s, const SRBYTE c, const SRDWORD n) = 0;  // 43: addS (SRBYTE* d, const SRBYTE* s, const SRBYTE c, const SRDWORD n)
  virtual void subS_44(SRBYTE* d, const SRBYTE* s0, const SRBYTE* s1, const SRDWORD n) = 0;  // 44: subS (SRBYTE* d, const SRBYTE* s0, const SRBYTE* s1, const SRDWORD n)
  virtual void subS_45(SRBYTE* d, const SRBYTE c, const SRBYTE* s, const SRDWORD n) = 0;  // 45: subS (SRBYTE* d, const SRBYTE c, const SRBYTE* s, const SRDWORD n)
  virtual void subS_46(SRBYTE* d, const SRBYTE* s, const SRBYTE c, const SRDWORD n) = 0;  // 46: subS (SRBYTE* d, const SRBYTE* s, const SRBYTE c, const SRDWORD n)
  virtual void toFloat_47(float* d, const SRBYTE* s, const SRDWORD n) = 0;  // 47: toFloat (float* d, const SRBYTE* s, const SRDWORD n)
  virtual void add_48(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) = 0;  // 48: add (srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n)
  virtual void add_49(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) = 0;  // 49: add (srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n)
  virtual void add_50(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) = 0;  // 50: add (srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n)
  virtual void add_51(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) = 0;  // 51: add (srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n)
  virtual void add_52(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) = 0;  // 52: add (srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n)
  virtual void add_53(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) = 0;  // 53: add (srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n)
  virtual void add_54(float* d, const float* fs0, const float* fs1, const SRDWORD n) = 0;  // 54: add (float* d, const float *fs0, const float *fs1, const SRDWORD n)
  virtual void add_55(float* d, const float cf, const float* source, const SRDWORD n) = 0;  // 55: add (float* d, const float cf, const float* source, const SRDWORD n)
  virtual void sub_56(srVector4* dest, const float* fs, const srVector4* vs, const SRDWORD n) = 0;  // 56: sub (srVector4* dest, const float* fs, const srVector4* vs, const SRDWORD n)
  virtual void sub_57(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) = 0;  // 57: sub (srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n)
  virtual void sub_58(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) = 0;  // 58: sub (srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n)
  virtual void sub_59(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) = 0;  // 59: sub (srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n)
  virtual void sub_60(srVector3* dest, const float* fs, const srVector3* vs, const SRDWORD n) = 0;  // 60: sub (srVector3* dest, const float* fs, const srVector3* vs, const SRDWORD n)
  virtual void sub_61(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) = 0;  // 61: sub (srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n)
  virtual void sub_62(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) = 0;  // 62: sub (srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n)
  virtual void sub_63(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) = 0;  // 63: sub (srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n)
  virtual void sub_64(float* d, const float* fs0, const float* fs1, const SRDWORD n) = 0;  // 64: sub (float* d, const float *fs0, const float *fs1, const SRDWORD n)
  virtual void sub_65(float* d, const float cf, const float* source, const SRDWORD n) = 0;  // 65: sub (float* d, const float cf, const float* source, const SRDWORD n)
  virtual void mul_66(srMatrix4* dst, const srMatrix4* ms0, const srMatrix4* ms1, const SRDWORD n) = 0;  // 66: mul (srMatrix4* dst, const srMatrix4* ms0, const srMatrix4* ms1, const SRDWORD n)
  virtual void mul_67(srMatrix4& dst, const srMatrix4& ms0, const srMatrix4& ms1) = 0;  // 67: mul (srMatrix4& dst, const srMatrix4& ms0, const srMatrix4& ms1)
  virtual void mul_68(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) = 0;  // 68: mul (srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n)
  virtual void mul_69(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) = 0;  // 69: mul (srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n)
  virtual void mul_70(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) = 0;  // 70: mul (srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n)
  virtual void mul_71(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) = 0;  // 71: mul (srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n)
  virtual void mul_72(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) = 0;  // 72: mul (srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n)
  virtual void mul_73(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) = 0;  // 73: mul (srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n)
  virtual void mul_74(float* d, const float c, const float* fs0, const float* fs1, const SRDWORD n) = 0;  // 74: mul (float* d, const float c, const float *fs0, const float *fs1, const SRDWORD n)
  virtual void mul_75(float* d, const float* fs0, const float* fs1, const SRDWORD n) = 0;  // 75: mul (float* d, const float *fs0, const float *fs1, const SRDWORD n)
  virtual void mul_76(float* d, const float cf, const float* multiplier, const SRDWORD n) = 0;  // 76: mul (float* d, const float cf, const float* multiplier,const SRDWORD n)
  virtual void div_77(srVector4* dest, const float* fs, const srVector4* vs, const SRDWORD n) = 0;  // 77: div (srVector4* dest, const float* fs, const srVector4* vs, const SRDWORD n)
  virtual void div_78(srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n) = 0;  // 78: div (srVector4* dest, const srVector4* vs, const float* fs, const SRDWORD n)
  virtual void div_79(srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n) = 0;  // 79: div (srVector4* dest, const srVector4& cv, const float* fs, const SRDWORD n)
  virtual void div_80(srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) = 0;  // 80: div (srVector4* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n)
  virtual void div_81(srVector3* dest, const float* fs, const srVector3* vs, const SRDWORD n) = 0;  // 81: div (srVector3* dest, const float* fs, const srVector3* vs, const SRDWORD n)
  virtual void div_82(srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n) = 0;  // 82: div (srVector3* dest, const srVector3* vs, const float* fs, const SRDWORD n)
  virtual void div_83(srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n) = 0;  // 83: div (srVector3* dest, const srVector3& cv, const float* fs, const SRDWORD n)
  virtual void div_84(srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) = 0;  // 84: div (srVector3* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n)
  virtual void div_85(srVector2* dest, const srVector2* vs, const float* fs, const SRDWORD n) = 0;  // 85: div (srVector2* dest, const srVector2* vs, const float* fs, const SRDWORD n)
  virtual void div_86(float* d, const float* fs0, const float* fs1, const SRDWORD n) = 0;  // 86: div (float* d, const float *fs0, const float *fs1, const SRDWORD n)
  virtual void div_87(float* d, const float cf, const float* divisor, const SRDWORD n) = 0;  // 87: div (float* d, const float cf, const float* divisor, const SRDWORD n)
  virtual void clamp_88(float* dest, const float* source, const float min, const float max, const SRDWORD n) = 0;  // 88: clamp (float* dest, const float* source, const float min, const float max, const SRDWORD n);
  virtual void clampMin_89(float* dest, const float* source, const float min, const SRDWORD n) = 0;  // 89: clampMin (float* dest, const float* source, const float min, const SRDWORD n);
  virtual void clampMax_90(float* dest, const float* source, const float max, const SRDWORD n) = 0;  // 90: clampMax (float* dest, const float* source, const float max, const SRDWORD n);
  virtual void clampUnit_91(float* dest, const float* source, const SRDWORD n) = 0;  // 91: clampUnit (float* dest, const float* source, const SRDWORD n);
  virtual void sqrt_92(float* dest, const float* source, SRDWORD n) = 0;  // 92: sqrt (float* dest, const float* source, SRDWORD n);
  virtual void isqrt_93(float* dest, const float* source, SRDWORD n) = 0;  // 93: isqrt (float* dest, const float* source, SRDWORD n);
  virtual void lerp_94(float* dest, const float* target, const float* source, const float constant, SRDWORD n) = 0;  // 94: lerp (float* dest, const float* target, const float* source, const float constant, SRDWORD n);
  virtual int isNeg_95(const float* dest, const SRDWORD n) = 0;  // 95: isNeg (const float* dest, const SRDWORD n);
  virtual int isPos_96(const float* dest, const SRDWORD n) = 0;  // 96: isPos (const float* dest, const SRDWORD n);
  virtual int isZero_97(const float* dest, const SRDWORD n) = 0;  // 97: isZero (const float* dest, const SRDWORD n);
  virtual void minMax_98(const srVector4* s0, srVector4& min, srVector4& max, const SRDWORD n) = 0;  // 98: minMax (const srVector4* s0, srVector4& min, srVector4& max, const SRDWORD n)
  virtual void minMax_99(const srVector3* s0, srVector3& min, srVector3& max, const SRDWORD n) = 0;  // 99: minMax (const srVector3* s0, srVector3& min, srVector3& max, const SRDWORD n)
  virtual void minMax_100(const float* src, float& min, float& max, const SRDWORD n) = 0;  // 100: minMax (const float* src, float& min, float& max, const SRDWORD n)
  virtual float sum_101(const float* src, const SRDWORD n) = 0;  // 101: sum (const float* src, const SRDWORD n);
  virtual void axpy_102(srVector4* d, const srVector4* srca, const srVector4& cm, const float* srcm0, const float* srcm1, const SRDWORD n) = 0;  // 102: axpy (srVector4* d, const srVector4* srca, const srVector4& cm, const float* srcm0, const float* srcm1, const SRDWORD n)
  virtual void axpy_103(srVector4* d, const srVector4& ca, const srVector4& cm, const float* srcm0, const float* srcm1, const SRDWORD n) = 0;  // 103: axpy (srVector4* d, const srVector4& ca, const srVector4& cm, const float* srcm0, const float* srcm1, const SRDWORD n)
  virtual void axpy_104(srVector4* d, const srVector4* srca, const srVector4* c, const float* srcm, const SRDWORD n) = 0;  // 104: axpy (srVector4* d, const srVector4* srca, const srVector4* c, const float* srcm, const SRDWORD n)
  virtual void axpy_105(srVector4* d, const srVector4* srca, const srVector4& c, const float* srcm, const SRDWORD n) = 0;  // 105: axpy (srVector4* d, const srVector4* srca, const srVector4& c, const float* srcm, const SRDWORD n)
  virtual void axpy_106(srVector4* d, const srVector4& srca, const srVector4* c, const float* srcm, const SRDWORD n) = 0;  // 106: axpy (srVector4* d, const srVector4& srca, const srVector4* c, const float* srcm, const SRDWORD n)
  virtual void axpy_107(srVector4* d, const srVector4& srca, const srVector4& c, const float* srcm, const SRDWORD n) = 0;  // 107: axpy (srVector4* d, const srVector4& srca, const srVector4& c, const float* srcm, const SRDWORD n)
  virtual void axpy_108(float* dest, const float* srca, const float scale, const float* srcs, const float* srcm, const SRDWORD n) = 0;  // 108: axpy (float* dest, const float* srca, const float scale, const float* srcs, const float* srcm, const SRDWORD n)
  virtual void axpy_109(float* dest, const float ca, const float scale, const float* srcs, const float* srcm, const SRDWORD n) = 0;  // 109: axpy (float* dest, const float ca, const float scale, const float* srcs, const float* srcm, const SRDWORD n)
  virtual void axpy_110(float* dest, const float* srca, const float* srcs, const float* srcm, const SRDWORD n) = 0;  // 110: axpy (float* dest, const float* srca, const float* srcs, const float* srcm, const SRDWORD n);
  virtual void axpy_111(float* dest, const float* srca, const float constant, const float* srcm, const SRDWORD n) = 0;  // 111: axpy (float* dest, const float* srca, const float constant, const float* srcm, const SRDWORD n);
  virtual void axpy_112(float* dest, const float ca, const float* srcs, const float* srcm, const SRDWORD n) = 0;  // 112: axpy (float* dest, const float ca, const float* srcs, const float* srcm, const SRDWORD n);
  virtual void axpy_113(float* dest, const float ca, const float constant, const float* srcm, const SRDWORD n) = 0;  // 113: axpy (float* dest, const float ca, const float constant, const float* srcm, const SRDWORD n);
  virtual void mulIndexed_114(srVector4* dest, const srVector4& constant, const srVector4* indexedSource, const SRDWORD* indices, SRDWORD n) = 0;  // 114: mulIndexed (srVector4* dest, const srVector4& constant, const srVector4* indexedSource, const SRDWORD* indices, SRDWORD n)
  virtual void mulIndexed_115(srVector4* dest, const srVector4* linearSource, const srVector4* indexedSource, const SRDWORD* indices, SRDWORD n) = 0;  // 115: mulIndexed (srVector4* dest, const srVector4* linearSource, const srVector4* indexedSource, const SRDWORD* indices, SRDWORD n)
  virtual void mulIndexed_116(srVector3* dest, const srVector3& constant, const srVector3* indexedSource, const SRDWORD* indices, SRDWORD n) = 0;  // 116: mulIndexed (srVector3* dest, const srVector3& constant, const srVector3* indexedSource, const SRDWORD* indices, SRDWORD n)
  virtual void mulIndexed_117(srVector3* dest, const srVector3* linearSource, const srVector3* indexedSource, const SRDWORD* indices, SRDWORD n) = 0;  // 117: mulIndexed (srVector3* dest, const srVector3* linearSource, const srVector3* indexedSource, const SRDWORD* indices, SRDWORD n)
  virtual void mulIndexed_118(float* dest, const float constant, const float* indexed, const SRDWORD* indices, const SRDWORD n) = 0;  // 118: mulIndexed (float* dest, const float constant, const float* indexed, const SRDWORD* indices, const SRDWORD n);
  virtual void mulIndexed_119(float* dest, const float* linear, const float* indexed, const SRDWORD* indices, const SRDWORD n) = 0;  // 119: mulIndexed (float* dest, const float* linear, const float* indexed, const SRDWORD* indices, const SRDWORD n);
  virtual void toInt_120(SRLONG* dest, const float* fs, const SRDWORD n) = 0;  // 120: toInt (SRLONG* dest, const float* fs, const SRDWORD n);
  virtual void invPoly_121(float* dest, const float* source, const srVector3& poly, const SRDWORD count) = 0;  // 121: invPoly (float* dest, const float* source, const srVector3& poly, const SRDWORD count)
  virtual void abs_122(float* dest, const float* source, const SRDWORD n) = 0;  // 122: abs (float* dest, const float* source, const SRDWORD n)
  virtual void neg_123(float* dest, const float* source, const SRDWORD n) = 0;  // 123: neg (float* dest, const float* source, const SRDWORD n)
  virtual void cubic_124(float* dest, const float* source, const SRDWORD count) = 0;  // 124: cubic (float* dest, const float* source, const SRDWORD count);
  virtual void dot_125(float* dest, const srVector4& cv, const srVector3* vs, const SRDWORD n) = 0;  // 125: dot (float* dest, const srVector4& cv, const srVector3* vs, const SRDWORD n)
  virtual void dot_126(float* dest, const srVector4* vs0, const srVector4* vs1, const SRDWORD n) = 0;  // 126: dot (float* dest, const srVector4* vs0, const srVector4* vs1, const SRDWORD n)
  virtual void dot_127(float* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) = 0;  // 127: dot (float* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n)
  virtual void dot_128(float* dest, const srVector3* vs0, const srVector3* vs1, const SRDWORD n) = 0;  // 128: dot (float* dest, const srVector3* vs0, const srVector3* vs1, const SRDWORD n)
  virtual void dot_129(float* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n) = 0;  // 129: dot (float* dest, const srVector3& cv, const srVector3* vs, const SRDWORD n)
  virtual void cross_130(srVector3* dest, const srVector3* vs0, const srVector3* vs1, const SRDWORD n) = 0;  // 130: cross (srVector3* dest, const srVector3* vs0, const srVector3* vs1, const SRDWORD n)
  virtual void length_131(float* dest, const srVector4* vs, SRDWORD n) = 0;  // 131: length (float* dest, const srVector4* vs, SRDWORD n)
  virtual void length_132(float* dest, const srVector3* vs, SRDWORD n) = 0;  // 132: length (float* dest, const srVector3* vs, SRDWORD n)
  virtual void normalize_133(srVector4* dest, const srVector4* vs, const float length, const SRDWORD n) = 0;  // 133: normalize (srVector4* dest, const srVector4* vs, const float length, const SRDWORD n)
  virtual void normalize_134(srVector3* dest, const srVector3* vs, const float length, const SRDWORD n) = 0;  // 134: normalize (srVector3* dest, const srVector3* vs, const float length, const SRDWORD n)
  virtual void transform_135(srVector4* dst, const srVector3* src, const srMatrix4& m, const SRDWORD n) = 0;  // 135: transform (srVector4* dst, const srVector3* src, const srMatrix4& m, const SRDWORD n)
  virtual void transform_136(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) = 0;  // 136: transform (srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n)
  virtual void transform_137(srVector3* dest, const srVector3* vs, const srMatrix4& matrix, const SRDWORD n) = 0;  // 137: transform (srVector3* dest, const srVector3* vs, const srMatrix4& matrix, const SRDWORD n)
  virtual void dir_138(srVector3* dst, float* dst2, const srVector4* src, const SRDWORD n) = 0;  // 138: dir (srVector3* dst, float* dst2, const srVector4* src, const SRDWORD n)
  virtual void dir_139(srVector3* dst, float* dst2, const srVector3* src, const SRDWORD n) = 0;  // 139: dir (srVector3* dst, float* dst2, const srVector3* src, const SRDWORD n)
  virtual void copyW_140(float* d, const srVector4* s, const SRDWORD n) = 0;  // 140: copyW (float*d, const srVector4* s, const SRDWORD n);
  virtual void copyW_141(srVector4* d, const float* s, const SRDWORD n) = 0;  // 141: copyW (srVector4* d, const float* s, const SRDWORD n);
  virtual void copyW_142(srVector4* d, const float c, const SRDWORD n) = 0;  // 142: copyW (srVector4* d, const float c, const SRDWORD n);
  virtual void transformOrtho_143(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) = 0;  // 143: transformOrtho (srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n)
  virtual void transformPerspective_144(srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n) = 0;  // 144: transformPerspective (srVector4* dst, const srVector4* src, const srMatrix4& m, const SRDWORD n)
  virtual void mulAdd_145(srVector4* d, const srVector4& ca, const srVector4* srcm0, const srVector4* srcm1, const SRDWORD n) = 0;  // 145: mulAdd (srVector4* d, const srVector4& ca, const srVector4* srcm0, const srVector4* srcm1, const SRDWORD n)
  virtual void mulAdd_146(srVector4* d, const srVector4* srca, const srVector4& cm, const srVector4* srcm, const SRDWORD n) = 0;  // 146: mulAdd (srVector4* d, const srVector4* srca, const srVector4& cm, const srVector4* srcm, const SRDWORD n);
  virtual void mulAdd_147(srVector4* d, const srVector4& ca, const srVector4& cm, const srVector4* srcm, const SRDWORD n) = 0;  // 147: mulAdd (srVector4* d, const srVector4& ca, const srVector4& cm, const srVector4* srcm, const SRDWORD n);
  virtual void divByW_148(srVector4* dst, const srVector4* src, const SRDWORD n) = 0;  // 148: divByW (srVector4* dst, const srVector4* src, const SRDWORD n)
  virtual int srTestBoundingBox_149(const srMatrix4& m, const srVector3& min, const srVector3& max) = 0;  // 149: srTestBoundingBox(const srMatrix4& m, const srVector3& min, const srVector3& max)
  virtual void srSpecularPow_150(float* dest, const float* source, const float exponent, const SRDWORD count) = 0;  // 150: srSpecularPow (float* dest, const float* source, const float exponent, const SRDWORD count)
  virtual void srCopyIndexedRemap_151(srVector3i* dst, const srVector3i* src, const SRDWORD* ixTable, const SRDWORD* remap, const SRDWORD count) = 0;  // 151: srCopyIndexedRemap (srVector3i* dst, const srVector3i* src, const SRDWORD* ixTable, const SRDWORD* remap, const SRDWORD count)
  virtual void srSetIndexed_152(SRBYTE* dst, const srVector3i* src, const SRDWORD* ixTable, const SRDWORD count) = 0;  // 152: srSetIndexed (SRBYTE *dst, const srVector3i* src, const SRDWORD *ixTable, const SRDWORD count)
  virtual SRDWORD srCollectPos_153(SRDWORD* dst, const float* src, const SRDWORD count) = 0;  // 153: srCollectPos (SRDWORD* dst, const float *src, const SRDWORD count)
  virtual SRDWORD srCollectNeg_154(SRDWORD* dst, const float* src, const SRDWORD count) = 0;  // 154: srCollectNeg (SRDWORD* dst, const float *src, const SRDWORD count)
  virtual SRDWORD srCollectNonZero_155(SRDWORD* dst, const SRBYTE* src, const SRDWORD count) = 0;  // 155: srCollectNonZero (SRDWORD* dst, const SRBYTE* src, const SRDWORD count)
  virtual void srRemapInverse_156(SRDWORD* dst, const SRDWORD* map, const SRDWORD n) = 0;  // 156: srRemapInverse (SRDWORD* dst, const SRDWORD* map, const SRDWORD n)
  virtual void srFloatToLinear_157(SRDWORD* d, const float* s, const SRDWORD n) = 0;  // 157: srFloatToLinear (SRDWORD* d, const float* s, const SRDWORD n)
  virtual void srLinearToFloat_158(float* d, const SRDWORD* s, const SRDWORD n) = 0;  // 158: srLinearToFloat (float* d, const SRDWORD* s, const SRDWORD n)
  virtual void srDirect3DConvertColor_159(SRDWORD* dst, const srVector4* src, const SRDWORD n) = 0;  // 159: srDirect3DConvertColor (SRDWORD* dst, const srVector4* src, const SRDWORD n)
  virtual void transformIndexed_160(srVector3* dst, const srVector3* src, const SRDWORD* ixTable, const srMatrix4& m, const SRDWORD n) = 0;  // 160: transformIndexed (srVector3* dst, const srVector3* src, const SRDWORD* ixTable, const srMatrix4& m, const SRDWORD n)
  virtual void transformIndexed_161(srVector4* dst, const srVector3* src, const SRDWORD* ixTable, const srMatrix4& m, const SRDWORD n) = 0;  // 161: transformIndexed (srVector4* dst, const srVector3* src, const SRDWORD* ixTable, const srMatrix4& m, const SRDWORD n)
  virtual void dotIndexed_162(float* dest, const srVector4& cv, const srVector4* vs, const SRDWORD* ixTable, const SRDWORD n) = 0;  // 162: dotIndexed (float* dest, const srVector4& cv, const srVector4* vs, const SRDWORD* ixTable, const SRDWORD n)
  virtual SRDWORD srCullNoClip_163(SRDWORD* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n) = 0;  // 163: srCullNoClip (SRDWORD* dest, const srVector4& cv, const srVector4* vs, const SRDWORD n)
  // 163 returns the number of indices written: the debug wrapper logs it as void, but every original returns it in eax and sr.dll uses it.
  virtual void reserved164_164(SRDWORD a, SRDWORD b) = 0;  // 164: unused by sr.dll (a no-op in every original pipeline)
  virtual void reserved165_165() = 0;  // 165: unused by sr.dll (a no-op in every original pipeline)
  virtual void srGetClipFlags_166(SRBYTE* d, const srVector4* s, const SRDWORD n) = 0;  // 166: srGetClipFlags (SRBYTE* d, const srVector4* s, const SRDWORD n)
};

// Slot names, for logs and the harness (index = vtable slot).
extern const char* const kSlotNames[kSlotCount];

}  // namespace srvp
