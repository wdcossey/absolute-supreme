// Generated with include/srvp/interface.hpp: the parameters of every slot, for the harness.
#include "slot_table.hpp"

namespace srvp::test {

// clang-format off
const Slot kSlots[kSlotCount] = {
  {Ret::Void, 0, {}},  // 0: destructor (not tested)
  {Ret::Ptr, 0, {}},  // 1
  {Ret::Int, 3, {{Kind::InPtr, Elem::Byte, false, "src0"}, {Kind::InPtr, Elem::Byte, false, "src1"}, {Kind::Count, Elem::Dword, false, "bytes"}}},  // 2
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Byte, false, "dest"}, {Kind::Byte, Elem::Byte, false, "src"}, {Kind::Count, Elem::Dword, false, "bytes"}}},  // 3
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Byte, false, "dest"}, {Kind::InPtr, Elem::Byte, false, "src"}, {Kind::Count, Elem::Dword, false, "bytes"}}},  // 4
  {Ret::Void, 3, {{Kind::InPtr, Elem::Byte, false, "dest"}, {Kind::Dword, Elem::Dword, false, "bytes"}, {Kind::Dword, Elem::Dword, false, "unused"}}},  // 5
  {Ret::Void, 6, {{Kind::OutPtr, Elem::Byte, false, "dest"}, {Kind::InPtr, Elem::Byte, false, "src"}, {Kind::Dword, Elem::Dword, false, "dstPitch"}, {Kind::Dword, Elem::Dword, false, "srcPitch"}, {Kind::Dword, Elem::Dword, false, "width"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 6
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Byte, false, "d0"}, {Kind::OutPtr, Elem::Byte, false, "d1"}, {Kind::Count, Elem::Dword, false, "bytes"}}},  // 7
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::V3, false, "s0"}, {Kind::InPtr, Elem::Float, false, "s1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 8
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::V3, false, "s0"}, {Kind::Float, Elem::Float, false, "c"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 9
  {Ret::Void, 3, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InRef, Elem::V4, false, "constant"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 10
  {Ret::Void, 3, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 11
  {Ret::Void, 3, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InRef, Elem::V3, false, "cv"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 12
  {Ret::Void, 3, {{Kind::OutPtr, Elem::V2, false, "dest"}, {Kind::InRef, Elem::V2, false, "cv"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 13
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::Dword, Elem::Dword, false, "c"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 14
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InPtr, Elem::Dword, false, "s"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 15
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InPtr, Elem::Dword, false, "s0"}, {Kind::InPtr, Elem::Dword, false, "s1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 16
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InPtr, Elem::Dword, false, "s"}, {Kind::Dword, Elem::Dword, false, "c"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 17
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InPtr, Elem::Dword, false, "s0"}, {Kind::InPtr, Elem::Dword, false, "s1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 18
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InPtr, Elem::Dword, false, "s"}, {Kind::Dword, Elem::Dword, false, "c"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 19
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InPtr, Elem::Dword, false, "s0"}, {Kind::InPtr, Elem::Dword, false, "s1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 20
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InPtr, Elem::Dword, false, "s"}, {Kind::Dword, Elem::Dword, false, "c"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 21
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InPtr, Elem::Dword, false, "s0"}, {Kind::Dword, Elem::Dword, false, "sh"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 22
  {Ret::Void, 5, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InPtr, Elem::Dword, false, "s0"}, {Kind::Dword, Elem::Dword, false, "sh"}, {Kind::Dword, Elem::Dword, false, "mask"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 23
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InPtr, Elem::Dword, false, "s0"}, {Kind::Dword, Elem::Dword, false, "sh"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 24
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InPtr, Elem::Dword, false, "s0"}, {Kind::Dword, Elem::Dword, false, "sh"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 25
  {Ret::Void, 5, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InPtr, Elem::Dword, false, "s0"}, {Kind::Dword, Elem::Dword, false, "sh"}, {Kind::Dword, Elem::Dword, false, "mask"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 26
  {Ret::Int, 3, {{Kind::InPtr, Elem::Dword, false, "s0"}, {Kind::InPtr, Elem::Dword, false, "s1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 27
  {Ret::Int, 3, {{Kind::InPtr, Elem::Dword, false, "s0"}, {Kind::Dword, Elem::Dword, false, "c"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 28
  {Ret::Float, 2, {{Kind::InPtr, Elem::Float, false, "src"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 29
  {Ret::Int, 2, {{Kind::InPtr, Elem::Dword, false, "s0"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 30
  {Ret::Float, 2, {{Kind::InPtr, Elem::Float, false, "src"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 31
  {Ret::Int, 2, {{Kind::InPtr, Elem::Dword, false, "s0"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 32
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::ARGB, true, "src"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 33
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::V4, true, "src"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 34
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::V3, true, "src"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 35
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::V2, true, "src"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 36
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::V4, true, "src"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 37
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::V3, true, "src"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 38
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::V2, true, "src"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 39
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V2, false, "dest"}, {Kind::InPtr, Elem::V2, true, "src"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 40
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Dword, false, "dst"}, {Kind::InPtr, Elem::Dword, true, "src"}, {Kind::Index, Elem::Dword, false, "ixTable"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 41
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Byte, false, "d"}, {Kind::InPtr, Elem::Byte, false, "s0"}, {Kind::InPtr, Elem::Byte, false, "s1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 42
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Byte, false, "d"}, {Kind::InPtr, Elem::Byte, false, "s"}, {Kind::Byte, Elem::Byte, false, "c"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 43
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Byte, false, "d"}, {Kind::InPtr, Elem::Byte, false, "s0"}, {Kind::InPtr, Elem::Byte, false, "s1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 44
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Byte, false, "d"}, {Kind::Byte, Elem::Byte, false, "c"}, {Kind::InPtr, Elem::Byte, false, "s"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 45
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Byte, false, "d"}, {Kind::InPtr, Elem::Byte, false, "s"}, {Kind::Byte, Elem::Byte, false, "c"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 46
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Float, false, "d"}, {Kind::InPtr, Elem::Byte, false, "s"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 47
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 48
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InRef, Elem::V4, false, "cv"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 49
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InRef, Elem::V4, false, "cv"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 50
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 51
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InRef, Elem::V3, false, "cv"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 52
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InRef, Elem::V3, false, "cv"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 53
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "d"}, {Kind::InPtr, Elem::Float, false, "fs0"}, {Kind::InPtr, Elem::Float, false, "fs1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 54
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "d"}, {Kind::Float, Elem::Float, false, "cf"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 55
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 56
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 57
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InRef, Elem::V4, false, "cv"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 58
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InRef, Elem::V4, false, "cv"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 59
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 60
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 61
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InRef, Elem::V3, false, "cv"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 62
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InRef, Elem::V3, false, "cv"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 63
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "d"}, {Kind::InPtr, Elem::Float, false, "fs0"}, {Kind::InPtr, Elem::Float, false, "fs1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 64
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "d"}, {Kind::Float, Elem::Float, false, "cf"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 65
  {Ret::Void, 4, {{Kind::OutPtr, Elem::M4, false, "dst"}, {Kind::InPtr, Elem::M4, false, "ms0"}, {Kind::InPtr, Elem::M4, false, "ms1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 66
  {Ret::Void, 3, {{Kind::OutRef, Elem::M4, false, "dst"}, {Kind::InRef, Elem::M4, false, "ms0"}, {Kind::InRef, Elem::M4, false, "ms1"}}},  // 67
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 68
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InRef, Elem::V4, false, "cv"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 69
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InRef, Elem::V4, false, "cv"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 70
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 71
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InRef, Elem::V3, false, "cv"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 72
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InRef, Elem::V3, false, "cv"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 73
  {Ret::Void, 5, {{Kind::OutPtr, Elem::Float, false, "d"}, {Kind::Float, Elem::Float, false, "c"}, {Kind::InPtr, Elem::Float, false, "fs0"}, {Kind::InPtr, Elem::Float, false, "fs1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 74
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "d"}, {Kind::InPtr, Elem::Float, false, "fs0"}, {Kind::InPtr, Elem::Float, false, "fs1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 75
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "d"}, {Kind::Float, Elem::Float, false, "cf"}, {Kind::InPtr, Elem::Float, false, "multiplier"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 76
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 77
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 78
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InRef, Elem::V4, false, "cv"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 79
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InRef, Elem::V4, false, "cv"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 80
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 81
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 82
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InRef, Elem::V3, false, "cv"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 83
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InRef, Elem::V3, false, "cv"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 84
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V2, false, "dest"}, {Kind::InPtr, Elem::V2, false, "vs"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 85
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "d"}, {Kind::InPtr, Elem::Float, false, "fs0"}, {Kind::InPtr, Elem::Float, false, "fs1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 86
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "d"}, {Kind::Float, Elem::Float, false, "cf"}, {Kind::InPtr, Elem::Float, false, "divisor"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 87
  {Ret::Void, 5, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::Float, Elem::Float, false, "min"}, {Kind::Float, Elem::Float, false, "max"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 88
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::Float, Elem::Float, false, "min"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 89
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::Float, Elem::Float, false, "max"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 90
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 91
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 92
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 93
  {Ret::Void, 5, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "target"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::Float, Elem::Float, false, "constant"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 94
  {Ret::Int, 2, {{Kind::InPtr, Elem::Float, false, "dest"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 95
  {Ret::Int, 2, {{Kind::InPtr, Elem::Float, false, "dest"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 96
  {Ret::Int, 2, {{Kind::InPtr, Elem::Float, false, "dest"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 97
  {Ret::Void, 4, {{Kind::InPtr, Elem::V4, false, "s0"}, {Kind::OutRef, Elem::V4, false, "min"}, {Kind::OutRef, Elem::V4, false, "max"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 98
  {Ret::Void, 4, {{Kind::InPtr, Elem::V3, false, "s0"}, {Kind::OutRef, Elem::V3, false, "min"}, {Kind::OutRef, Elem::V3, false, "max"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 99
  {Ret::Void, 4, {{Kind::InPtr, Elem::Float, false, "src"}, {Kind::OutRef, Elem::Float, false, "min"}, {Kind::OutRef, Elem::Float, false, "max"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 100
  {Ret::Float, 2, {{Kind::InPtr, Elem::Float, false, "src"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 101
  {Ret::Void, 6, {{Kind::OutPtr, Elem::V4, false, "d"}, {Kind::InPtr, Elem::V4, false, "srca"}, {Kind::InRef, Elem::V4, false, "cm"}, {Kind::InPtr, Elem::Float, false, "srcm0"}, {Kind::InPtr, Elem::Float, false, "srcm1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 102
  {Ret::Void, 6, {{Kind::OutPtr, Elem::V4, false, "d"}, {Kind::InRef, Elem::V4, false, "ca"}, {Kind::InRef, Elem::V4, false, "cm"}, {Kind::InPtr, Elem::Float, false, "srcm0"}, {Kind::InPtr, Elem::Float, false, "srcm1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 103
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V4, false, "d"}, {Kind::InPtr, Elem::V4, false, "srca"}, {Kind::InPtr, Elem::V4, false, "c"}, {Kind::InPtr, Elem::Float, false, "srcm"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 104
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V4, false, "d"}, {Kind::InPtr, Elem::V4, false, "srca"}, {Kind::InRef, Elem::V4, false, "c"}, {Kind::InPtr, Elem::Float, false, "srcm"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 105
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V4, false, "d"}, {Kind::InRef, Elem::V4, false, "srca"}, {Kind::InPtr, Elem::V4, false, "c"}, {Kind::InPtr, Elem::Float, false, "srcm"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 106
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V4, false, "d"}, {Kind::InRef, Elem::V4, false, "srca"}, {Kind::InRef, Elem::V4, false, "c"}, {Kind::InPtr, Elem::Float, false, "srcm"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 107
  {Ret::Void, 6, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "srca"}, {Kind::Float, Elem::Float, false, "scale"}, {Kind::InPtr, Elem::Float, false, "srcs"}, {Kind::InPtr, Elem::Float, false, "srcm"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 108
  {Ret::Void, 6, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::Float, Elem::Float, false, "ca"}, {Kind::Float, Elem::Float, false, "scale"}, {Kind::InPtr, Elem::Float, false, "srcs"}, {Kind::InPtr, Elem::Float, false, "srcm"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 109
  {Ret::Void, 5, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "srca"}, {Kind::InPtr, Elem::Float, false, "srcs"}, {Kind::InPtr, Elem::Float, false, "srcm"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 110
  {Ret::Void, 5, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "srca"}, {Kind::Float, Elem::Float, false, "constant"}, {Kind::InPtr, Elem::Float, false, "srcm"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 111
  {Ret::Void, 5, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::Float, Elem::Float, false, "ca"}, {Kind::InPtr, Elem::Float, false, "srcs"}, {Kind::InPtr, Elem::Float, false, "srcm"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 112
  {Ret::Void, 5, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::Float, Elem::Float, false, "ca"}, {Kind::Float, Elem::Float, false, "constant"}, {Kind::InPtr, Elem::Float, false, "srcm"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 113
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::V4, false, "constant"}, {Kind::InPtr, Elem::V4, true, "indexedSource"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 114 (an array in every original, despite the name)
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::V4, false, "linearSource"}, {Kind::InPtr, Elem::V4, true, "indexedSource"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 115 (Generic reads only element 0 of linearSource)
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InRef, Elem::V3, false, "constant"}, {Kind::InPtr, Elem::V3, true, "indexedSource"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 116
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::V3, false, "linearSource"}, {Kind::InPtr, Elem::V3, true, "indexedSource"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 117
  {Ret::Void, 5, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::Float, Elem::Float, false, "constant"}, {Kind::InPtr, Elem::Float, true, "indexed"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 118
  {Ret::Void, 5, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "linear"}, {Kind::InPtr, Elem::Float, true, "indexed"}, {Kind::Index, Elem::Dword, false, "indices"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 119
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InPtr, Elem::Float, false, "fs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 120
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::InRef, Elem::V3, false, "poly"}, {Kind::Count, Elem::Dword, false, "count"}}},  // 121
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 122
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 123
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::Count, Elem::Dword, false, "count"}}},  // 124
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InRef, Elem::V4, false, "cv"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 125
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::V4, false, "vs0"}, {Kind::InPtr, Elem::V4, false, "vs1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 126
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InRef, Elem::V4, false, "cv"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 127
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::V3, false, "vs0"}, {Kind::InPtr, Elem::V3, false, "vs1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 128
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InRef, Elem::V3, false, "cv"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 129
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::V3, false, "vs0"}, {Kind::InPtr, Elem::V3, false, "vs1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 130
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 131
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 132
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dest"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::Float, Elem::Float, false, "length"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 133
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::Float, Elem::Float, false, "length"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 134
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dst"}, {Kind::InPtr, Elem::V3, false, "src"}, {Kind::InRef, Elem::M4, false, "m"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 135
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dst"}, {Kind::InPtr, Elem::V4, false, "src"}, {Kind::InRef, Elem::M4, false, "m"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 136
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dest"}, {Kind::InPtr, Elem::V3, false, "vs"}, {Kind::InRef, Elem::M4, false, "matrix"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 137
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dst"}, {Kind::OutPtr, Elem::Float, false, "dst2"}, {Kind::InPtr, Elem::V4, false, "src"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 138
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V3, false, "dst"}, {Kind::OutPtr, Elem::Float, false, "dst2"}, {Kind::InPtr, Elem::V3, false, "src"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 139
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Float, false, "d"}, {Kind::InPtr, Elem::V4, false, "s"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 140
  {Ret::Void, 3, {{Kind::OutPtr, Elem::V4, false, "d"}, {Kind::InPtr, Elem::Float, false, "s"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 141
  {Ret::Void, 3, {{Kind::OutPtr, Elem::V4, false, "d"}, {Kind::Float, Elem::Float, false, "c"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 142
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dst"}, {Kind::InPtr, Elem::V4, false, "src"}, {Kind::InRef, Elem::M4, false, "m"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 143
  {Ret::Void, 4, {{Kind::OutPtr, Elem::V4, false, "dst"}, {Kind::InPtr, Elem::V4, false, "src"}, {Kind::InRef, Elem::M4, false, "m"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 144
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V4, false, "d"}, {Kind::InRef, Elem::V4, false, "ca"}, {Kind::InPtr, Elem::V4, false, "srcm0"}, {Kind::InPtr, Elem::V4, false, "srcm1"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 145
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V4, false, "d"}, {Kind::InPtr, Elem::V4, false, "srca"}, {Kind::InRef, Elem::V4, false, "cm"}, {Kind::InPtr, Elem::V4, false, "srcm"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 146
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V4, false, "d"}, {Kind::InRef, Elem::V4, false, "ca"}, {Kind::InRef, Elem::V4, false, "cm"}, {Kind::InPtr, Elem::V4, false, "srcm"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 147
  {Ret::Void, 3, {{Kind::OutPtr, Elem::V4, false, "dst"}, {Kind::InPtr, Elem::V4, false, "src"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 148
  {Ret::Int, 3, {{Kind::InRef, Elem::M4, false, "m"}, {Kind::InRef, Elem::V3, false, "min"}, {Kind::InRef, Elem::V3, false, "max"}}},  // 149
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InPtr, Elem::Float, false, "source"}, {Kind::Float, Elem::Float, false, "exponent"}, {Kind::Count, Elem::Dword, false, "count"}}},  // 150
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V3I, false, "dst"}, {Kind::InPtr, Elem::V3I, true, "src"}, {Kind::Index, Elem::Dword, false, "ixTable"}, {Kind::InPtr, Elem::Dword, true, "remap"}, {Kind::Count, Elem::Dword, false, "count"}}},  // 151
  {Ret::Void, 4, {{Kind::OutPtr, Elem::Byte, true, "dst"}, {Kind::InPtr, Elem::V3I, true, "src"}, {Kind::Index, Elem::Dword, false, "ixTable"}, {Kind::Count, Elem::Dword, false, "count"}}},  // 152
  {Ret::Int, 3, {{Kind::OutPtr, Elem::Dword, false, "dst"}, {Kind::InPtr, Elem::Float, false, "src"}, {Kind::Count, Elem::Dword, false, "count"}}},  // 153
  {Ret::Int, 3, {{Kind::OutPtr, Elem::Dword, false, "dst"}, {Kind::InPtr, Elem::Float, false, "src"}, {Kind::Count, Elem::Dword, false, "count"}}},  // 154
  {Ret::Int, 3, {{Kind::OutPtr, Elem::Dword, false, "dst"}, {Kind::InPtr, Elem::Byte, false, "src"}, {Kind::Count, Elem::Dword, false, "count"}}},  // 155
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Dword, false, "dst"}, {Kind::InPtr, Elem::Dword, false, "map"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 156
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Dword, false, "d"}, {Kind::InPtr, Elem::Float, false, "s"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 157
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Float, false, "d"}, {Kind::InPtr, Elem::Dword, false, "s"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 158
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Dword, false, "dst"}, {Kind::InPtr, Elem::V4, false, "src"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 159
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V3, false, "dst"}, {Kind::InPtr, Elem::V3, true, "src"}, {Kind::Index, Elem::Dword, false, "ixTable"}, {Kind::InRef, Elem::M4, false, "m"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 160
  {Ret::Void, 5, {{Kind::OutPtr, Elem::V4, false, "dst"}, {Kind::InPtr, Elem::V3, true, "src"}, {Kind::Index, Elem::Dword, false, "ixTable"}, {Kind::InRef, Elem::M4, false, "m"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 161
  {Ret::Void, 5, {{Kind::OutPtr, Elem::Float, false, "dest"}, {Kind::InRef, Elem::V4, false, "cv"}, {Kind::InPtr, Elem::V4, true, "vs"}, {Kind::Index, Elem::Dword, false, "ixTable"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 162
  {Ret::Int, 4, {{Kind::OutPtr, Elem::Dword, false, "dest"}, {Kind::InRef, Elem::V4, false, "cv"}, {Kind::InPtr, Elem::V4, false, "vs"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 163 (returns the count; void in the debug wrapper)
  {Ret::Void, 2, {{Kind::Dword, Elem::Dword, false, "a"}, {Kind::Dword, Elem::Dword, false, "b"}}},  // 164
  {Ret::Void, 0, {}},  // 165
  {Ret::Void, 3, {{Kind::OutPtr, Elem::Byte, false, "d"}, {Kind::InPtr, Elem::V4, false, "s"}, {Kind::Count, Elem::Dword, false, "n"}}},  // 166
};
// clang-format on

}  // namespace srvp::test
