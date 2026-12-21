#pragma once

#include "srvp/interface.hpp"

namespace srvp::test {

enum class Ret { Void, Int, Float, Ptr };
// OutPtr/InPtr: arrays (n elements, or the pool size when "pool"); Index: an index table into a pool
// array; Count: the element count (or byte count); Dword/Float/Byte: a constant passed by value.
enum class Kind { OutPtr, InPtr, InRef, OutRef, Index, Count, Dword, Float, Byte };
enum class Elem { Byte, Dword, Float, V2, V3, V4, M4, V3I, ARGB };

struct Param {
  Kind kind;
  Elem elem;
  bool pool;
  const char* name;
};

struct Slot {
  Ret ret;
  int count;
  Param p[6];
};

extern const Slot kSlots[kSlotCount];

}  // namespace srvp::test
