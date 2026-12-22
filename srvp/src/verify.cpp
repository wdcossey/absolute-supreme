// SRVP_VERIFY: a diagnostic pipeline for the game. Every call goes to srVP_Modern and, on copies of the
// output buffers, to an original pipeline (srVP_Generic.dll by default); the outputs are compared and any
// difference, or a write past the end of an output, is logged with the slot and its arguments. The
// harness tests random inputs; this tests the calls the game really makes (sizes, aliasing, values).
//
// The object handed to sr.dll has a generated vtable: slot s is "mov eax, s; jmp verifyCommon", and
// verifyCommon passes (this, slot, &args) to verifyDispatch, which knows each slot's arguments from the
// harness's slot table, then pops them (__thiscall, callee pops) and returns eax or st0.
#include "verify.hpp"

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "log.hpp"
#include "slot_table.hpp"

using namespace srvp;
using namespace srvp::test;

namespace {

constexpr size_t kZone = 64;        // bytes after each output checked for writes past the end
constexpr int kLogPerSlot = 3;      // mismatches logged per slot (all are counted)
constexpr int kOverrunLog = 20;     // overruns logged in total

SrVP* g_ours = nullptr;
SrVP* g_ref = nullptr;
void* g_object = nullptr;
float g_floatRet = 0;  // the float result of the current call, loaded into st0 by verifyCommon

unsigned long long g_calls[kSlotCount];
unsigned long long g_checked[kSlotCount];
unsigned long long g_mismatch[kSlotCount];
unsigned long long g_overrun[kSlotCount];
int g_overrunsLogged = 0;

struct CallResult {
  uint32_t eax = 0;
  float st0 = 0;
};

CallResult callSlotAsm(void* obj, int slot, const uint32_t* args, int nargs, bool floatReturn) {
  void* fn = (*reinterpret_cast<void***>(obj))[slot];
  uint32_t eaxValue = 0;
  float st0Value = 0;
  int isFloat = floatReturn ? 1 : 0;
  __asm {
    mov esi, args
    mov ecx, nargs
  push_loop:
    test ecx, ecx
    jz pushed
    dec ecx
    push dword ptr [esi + ecx * 4]
    jmp push_loop
  pushed:
    mov ecx, obj
    call fn
    mov eaxValue, eax
    cmp isFloat, 0
    je no_float
    fstp st0Value
  no_float:
  }
  return {eaxValue, st0Value};
}
// Through a volatile pointer, so the compiler does not keep floats in XMM registers across the SSE2 code
// called from inside the asm (see the harness).
CallResult (*volatile const callSlot)(void*, int, const uint32_t*, int, bool) = callSlotAsm;

size_t elemSize(Elem e) {
  switch (e) {
    case Elem::Byte: return 1;
    case Elem::Dword: case Elem::Float: case Elem::ARGB: return 4;
    case Elem::V2: return 8;
    case Elem::V3: case Elem::V3I: return 12;
    case Elem::V4: return 16;
    case Elem::M4: return 64;
  }
  return 4;
}
bool isFloatElem(Elem e) {
  return e == Elem::Float || e == Elem::V2 || e == Elem::V3 || e == Elem::V4 || e == Elem::M4;
}

// Copies memory that may be unreadable (a zone past the end of the caller's buffer); false if it is not.
// Checked with VirtualQuery rather than __try: a fault would still reach Supreme.asi's crash logger (a
// vectored handler) and read like a crash.
bool readable(const void* p, size_t bytes) {
  auto a = reinterpret_cast<uintptr_t>(p);
  const uintptr_t end = a + bytes;
  while (a < end) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(reinterpret_cast<const void*>(a), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
        (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
      return false;
    a = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
  }
  return true;
}
bool safeCopy(void* dst, const void* src, size_t bytes) {
  if (!readable(src, bytes)) return false;
  memcpy(dst, src, bytes);
  return true;
}

struct Output {
  int param;
  uint8_t* p;
  size_t bytes;
  Elem elem;
  std::vector<uint8_t> before;  // bytes + kZone, as found
  std::vector<uint8_t> scratch; // the reference writes here (starts as "before")
  bool zoneReadable;
};

void argText(char* out, size_t size, int slot, const uint32_t* args) {
  const Slot& s = kSlots[slot];
  size_t used = 0;
  for (int k = 0; k < s.count && used + 24 < size; ++k) {
    if (s.p[k].kind == Kind::Float) {
      float f;
      memcpy(&f, &args[k], 4);
      used += snprintf(out + used, size - used, "%s%s=%g", k ? ", " : "", s.p[k].name, f);
    } else {
      used += snprintf(out + used, size - used, "%s%s=%08X", k ? ", " : "", s.p[k].name, args[k]);
    }
  }
}

// Where the caller's arrays overlap: "dest == source" style aliasing is the usual suspect.
void aliasText(char* out, size_t size, int slot, const uint32_t* args, SRDWORD n) {
  const Slot& s = kSlots[slot];
  size_t used = 0;
  out[0] = 0;
  for (int a = 0; a < s.count; ++a) {
    if (s.p[a].kind != Kind::OutPtr && s.p[a].kind != Kind::OutRef) continue;
    const size_t aBytes = (s.p[a].kind == Kind::OutRef ? 1 : n) * elemSize(s.p[a].elem);
    for (int b = 0; b < s.count; ++b) {
      if (b == a) continue;
      const Kind kb = s.p[b].kind;
      if (kb != Kind::InPtr && kb != Kind::InRef && kb != Kind::Index && kb != Kind::OutPtr && kb != Kind::OutRef) continue;
      const size_t bBytes = (kb == Kind::InRef || kb == Kind::OutRef || s.p[b].pool ? 1 : n) * elemSize(s.p[b].elem);
      const uintptr_t a0 = args[a], b0 = args[b];
      if (a0 < b0 + bBytes && b0 < a0 + aBytes && used + 40 < size)
        used += snprintf(out + used, size - used, " [%s overlaps %s at %+d]", s.p[a].name, s.p[b].name,
                         static_cast<int>(b0 - a0));
    }
  }
}

bool close(float x, float y, float tol) {
  if (std::isnan(x) || std::isnan(y)) return std::isnan(x) && std::isnan(y);
  if (std::isinf(x) || std::isinf(y)) return x == y;
  return std::fabs(x - y) <= tol * std::fmax(1.0f, std::fmax(std::fabs(x), std::fabs(y)));
}

bool skipCheck(int slot, SRDWORD n) {
  if (slot <= 1 || slot == 5 || slot == 6 || slot >= 164) return true;  // dtor, name, prefetch, interleaved, no-ops
  if (n == 0 && ((slot >= 29 && slot <= 32) || (slot >= 98 && slot <= 100))) return true;  // originals read [0]
  const Slot& s = kSlots[slot];
  for (int k = 0; k < s.count; ++k)
    if ((s.p[k].kind == Kind::OutPtr) && s.p[k].pool) return true;  // output size unknown (srSetIndexed)
  return false;
}

uint64_t pack(uint32_t eax, int argBytes, bool isFloat) {
  return (static_cast<uint64_t>(argBytes | (isFloat ? 0x10000 : 0)) << 32) | eax;
}

}  // namespace

extern "C" uint64_t __cdecl verifyDispatch(void* self, int slot, const uint32_t* args) {
  (void)self;
  if (slot == 0) {  // scalar deleting destructor (flags): release both pipelines
    uint32_t flags = args[0] | 1;
    callSlot(g_ours, 0, &flags, 1, false);
    callSlot(g_ref, 0, &flags, 1, false);
    g_ours = g_ref = nullptr;
    verifyReport();
    return pack(reinterpret_cast<uintptr_t>(self), 4, false);
  }
  const Slot& s = kSlots[slot];
  const int nargs = slot == 1 ? 0 : slot == 164 ? 2 : slot == 165 ? 0 : s.count;
  const bool isFloat = s.ret == Ret::Float;
  ++g_calls[slot];

  SRDWORD n = 0;
  for (int k = 0; k < s.count; ++k)
    if (s.p[k].kind == Kind::Count) n = args[k];
  if (skipCheck(slot, n) || !g_ref) {
    CallResult r = callSlot(g_ours, slot, args, nargs, isFloat);
    g_floatRet = r.st0;
    return pack(r.eax, nargs * 4, isFloat);
  }

  // Snapshot the outputs (and the zone after them), run the reference into copies, then ours for real.
  std::vector<Output> outs;
  std::vector<uint32_t> refArgs(args, args + nargs);
  for (int k = 0; k < s.count; ++k) {
    if (s.p[k].kind != Kind::OutPtr && s.p[k].kind != Kind::OutRef) continue;
    Output o;
    o.param = k;
    o.p = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(args[k]));
    o.bytes = (s.p[k].kind == Kind::OutRef ? 1 : n) * elemSize(s.p[k].elem);
    if (slot == 156) {  // srRemapInverse scatters: dst[map[i]] = i, so dst reaches max(map) + 1
      const auto* map = reinterpret_cast<const SRDWORD*>(static_cast<uintptr_t>(args[1]));
      SRDWORD top = 0;
      for (SRDWORD i = 0; i < n; ++i) top = map[i] + 1 > top ? map[i] + 1 : top;
      o.bytes = size_t(top) * 4;
    }
    o.elem = s.p[k].elem;
    o.before.assign(o.bytes + kZone, 0);
    memcpy(o.before.data(), o.p, o.bytes);
    o.zoneReadable = safeCopy(o.before.data() + o.bytes, o.p + o.bytes, kZone);
    o.scratch = o.before;
    refArgs[k] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(o.scratch.data()));
    outs.push_back(std::move(o));
  }
  const CallResult rr = callSlot(g_ref, slot, refArgs.data(), nargs, isFloat);
  const CallResult ro = callSlot(g_ours, slot, args, nargs, isFloat);
  ++g_checked[slot];

  char what[160] = {};
  // Return values.
  if (s.ret == Ret::Int && rr.eax != ro.eax) snprintf(what, sizeof what, "returned %u, original %u", ro.eax, rr.eax);
  if (isFloat && !close(rr.st0, ro.st0, 1e-3f)) snprintf(what, sizeof what, "returned %g, original %g", ro.st0, rr.st0);
  const bool collected = (slot >= 153 && slot <= 155) || slot == 163;
  for (const Output& o : outs) {
    // Writes past the end: zone bytes that changed and are not inside another output of this call.
    if (o.zoneReadable) {
      for (size_t z = 0; z < kZone; ++z) {
        const uint8_t* at = o.p + o.bytes + z;
        bool otherOutput = false;
        for (const Output& q : outs)
          if (&q != &o && at >= q.p && at < q.p + q.bytes) otherOutput = true;
        if (!otherOutput && *at != o.before[o.bytes + z]) {
          ++g_overrun[slot];
          if (g_overrunsLogged++ < kOverrunLog) {
            char a[200], al[200];
            argText(a, sizeof a, slot, args);
            aliasText(al, sizeof al, slot, args, n);
            logf("srVP verify: OVERRUN slot %d %s: wrote %s+%zu (output is %zu bytes) (%s)%s", slot, kSlotNames[slot],
                 kSlots[slot].p[o.param].name, o.bytes + z, o.bytes, a, al);
          }
          break;
        }
      }
    }
    if (what[0]) continue;
    const size_t bytes = collected && o.param == 0 ? std::min(o.bytes, size_t(rr.eax) * 4) : o.bytes;
    if (isFloatElem(o.elem)) {
      const float tol = slot == 150 ? 0.01f : 1e-3f;
      for (size_t i = 0; i + 4 <= bytes; i += 4) {
        float x, y;
        memcpy(&x, o.scratch.data() + i, 4);
        memcpy(&y, o.p + i, 4);
        if (!close(x, y, tol) && memcmp(&x, &y, 4)) {
          snprintf(what, sizeof what, "%s float %zu: %.7g, original %.7g", kSlots[slot].p[o.param].name, i / 4, y, x);
          break;
        }
      }
    } else if (memcmp(o.scratch.data(), o.p, bytes)) {
      size_t i = 0;
      while (i < bytes && o.scratch[i] == o.p[i]) ++i;
      snprintf(what, sizeof what, "%s byte %zu: %02X, original %02X", kSlots[slot].p[o.param].name, i, o.p[i],
               o.scratch[i]);
    }
  }
  if (what[0] && g_mismatch[slot]++ < kLogPerSlot) {
    char a[200], al[200];
    argText(a, sizeof a, slot, args);
    aliasText(al, sizeof al, slot, args, n);
    logf("srVP verify: slot %d %s differs: %s (%s)%s", slot, kSlotNames[slot], what, a, al);
  }
  g_floatRet = ro.st0;
  return pack(ro.eax, nargs * 4, isFloat);
}

extern "C" __declspec(naked) void verifyCommon() {
  __asm {
    lea edx, [esp + 4]
    push edx
    push eax
    push ecx
    call verifyDispatch
    add esp, 12
    mov ecx, edx
    and ecx, 0FFFFh
    test edx, 10000h
    jz no_float
    fld dword ptr [g_floatRet]
  no_float:
    pop edx
    add esp, ecx
    jmp edx
  }
}

namespace srvp {

SrVP* createVerifier(SrVP* ours, SrVP* reference) {
  g_ours = ours;
  g_ref = reference;
  // 167 thunks of 10 bytes: B8 imm32 (mov eax, slot), E9 rel32 (jmp verifyCommon).
  auto* code = static_cast<uint8_t*>(VirtualAlloc(nullptr, kSlotCount * 10, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  auto** vtable = static_cast<void**>(VirtualAlloc(nullptr, kSlotCount * sizeof(void*), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  if (!code || !vtable) return nullptr;
  for (int s = 0; s < kSlotCount; ++s) {
    uint8_t* t = code + s * 10;
    t[0] = 0xB8;
    memcpy(t + 1, &s, 4);
    t[5] = 0xE9;
    const int32_t rel = static_cast<int32_t>(reinterpret_cast<intptr_t>(&verifyCommon) - reinterpret_cast<intptr_t>(t + 10));
    memcpy(t + 6, &rel, 4);
    vtable[s] = t;
  }
  DWORD old = 0;
  VirtualProtect(code, kSlotCount * 10, PAGE_EXECUTE_READ, &old);
  FlushInstructionCache(GetCurrentProcess(), code, kSlotCount * 10);
  // As big as an original srVP object, in case anything reads past the vtable pointer.
  auto* object = static_cast<void**>(calloc(1, 0x440));
  object[0] = vtable;
  g_object = object;
  logf("srVP verify: every call is compared with the original (%d slots)", kSlotCount - 1);
  return static_cast<SrVP*>(static_cast<void*>(object));
}

void verifyReport() {
  bool any = false;
  for (int s = 1; s < kSlotCount; ++s) {
    if (!g_mismatch[s] && !g_overrun[s]) continue;
    any = true;
    logf("srVP verify: slot %3d %-24.24s %10llu calls, %10llu checked, %8llu differ, %6llu overran", s, kSlotNames[s],
         g_calls[s], g_checked[s], g_mismatch[s], g_overrun[s]);
  }
  unsigned long long total = 0;
  for (int s = 1; s < kSlotCount; ++s) total += g_checked[s];
  logf("srVP verify: %llu calls checked, %s", total, any ? "differences above" : "no differences");
}

}  // namespace srvp
