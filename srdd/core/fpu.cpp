#include "fpu.hpp"

#include <float.h>

#include <atomic>
#include <cstdio>

namespace srdd::fpu {
namespace {

constexpr unsigned int kMask = _MCW_EM | _MCW_RC | _MCW_PC;  // x87 only (_MCW_DN is SSE)
std::atomic<unsigned long> g_restored{0};
std::atomic<unsigned int> g_lastChanged{0};

}  // namespace

unsigned int controlWord() {
  unsigned int x87 = 0;
  __control87_2(0, 0, &x87, nullptr);  // x87 only; the SSE control register is left alone
  return x87;
}

void setPrecision24() {
  unsigned int x87 = 0;
  __control87_2(_PC_24, _MCW_PC, &x87, nullptr);
}

Guard::Guard() : saved_(controlWord()) {}

Guard::~Guard() {
  const unsigned int now = controlWord();
  if ((now & kMask) == (saved_ & kMask)) return;
  unsigned int x87 = 0;
  __control87_2(saved_, kMask, &x87, nullptr);
  g_lastChanged = now;
  ++g_restored;
}

unsigned long restoredCount() { return g_restored; }
unsigned int lastChanged() { return g_lastChanged; }

const char* describe(unsigned int cw) {
  static thread_local char text[96];
  const char* precision = (cw & _MCW_PC) == _PC_24 ? "24-bit" : (cw & _MCW_PC) == _PC_53 ? "53-bit" : "64-bit";
  const char* rounding = (cw & _MCW_RC) == _RC_NEAR ? "nearest" : (cw & _MCW_RC) == _RC_DOWN ? "down"
                         : (cw & _MCW_RC) == _RC_UP ? "up" : "truncate";
  snprintf(text, sizeof(text), "%s precision, round %s", precision, rounding);
  return text;
}

}  // namespace srdd::fpu
