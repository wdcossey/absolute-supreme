// Compares srVP_Modern.dll with an original pipeline, slot by slot: both get the same random input
// (several element counts, several seeds), every buffer and the return value must match (floats within
// a small tolerance: the originals compute in x87, srVP_Modern in SSE).
//
//   srvp_harness --dll srVP_Modern.dll --ref <game>\srVP_Generic.dll [--all] [--slots 125,135] [--tol t] [-v]
//
// --pow-report measures srSpecularPow against the reference over its realistic range instead.
// --all also compares the forwarded slots (useful against a reference other than the forwarding target,
// e.g. to see how far the originals differ from each other). Exit 0 = all equal, 1 = differences,
// 77 = the reference DLL is missing (skipped).
#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "slot_table.hpp"
#include "srvp/interface.hpp"

using namespace srvp;
using namespace srvp::test;

namespace {

int g_alias = 0;  // --alias k (see buildCase)
constexpr SRDWORD kPool = 96;  // size of the arrays index tables point into
constexpr size_t kGuard = 64;  // bytes after every buffer that must stay untouched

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
int floatsPer(Elem e) {
  switch (e) {
    case Elem::Float: return 1;
    case Elem::V2: return 2;
    case Elem::V3: return 3;
    case Elem::V4: return 4;
    case Elem::M4: return 16;
    default: return 0;
  }
}

struct CallResult {
  uint32_t eax = 0;
  float st0 = 0;
};

// Calls vtable slot "slot" of "obj" (__thiscall, callee pops) with 32-bit arguments.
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
// Called through a volatile pointer: MSVC otherwise sees that callSlotAsm itself uses no XMM registers and
// keeps the caller's floats in them across the call, but the "call fn" inside the asm runs SSE2 code that
// clobbers them (seen as corrupted locals in --pow-report).
CallResult (*volatile const callSlot)(void*, int, const uint32_t*, int, bool) = callSlotAsm;

enum class Range { Signed, Positive, Unit };

// How each slot's floats are drawn, where the default [-2, 2] would only test garbage-in.
Range rangeFor(int slot) {
  if (slot == 150) return Range::Unit;  // srSpecularPow: bases are N.H in 0..1 (the fit the original uses ends at 1)
  const std::string name = kSlotNames[slot];
  for (const char* p : {"div", "sqrt", "isqrt", "normalize", "length", "dir", "invPoly", "srSpecularPow"})
    if (name.rfind(p, 0) == 0) return Range::Positive;
  for (const char* u : {"srDirect3DConvertColor", "srFloatToLinear", "toInt"})
    if (name.rfind(u, 0) == 0) return Range::Unit;
  return Range::Signed;
}

struct Buffer {
  std::vector<uint8_t> a, b;  // the reference's and ours
  size_t bytes = 0;
  Elem elem = Elem::Byte;
};

struct Case {
  std::vector<Buffer> buffers;
  std::vector<uint32_t> argsA, argsB;
};

class Rng {
 public:
  explicit Rng(uint32_t seed) : gen_(seed) {}
  uint32_t u32() { return gen_(); }
  uint32_t below(uint32_t n) { return n ? gen_() % n : 0; }
  float f(Range r) {
    std::uniform_real_distribution<float> d(r == Range::Signed ? -2.0f : r == Range::Positive ? 0.25f : 0.0f,
                                            r == Range::Signed ? 2.0f : r == Range::Positive ? 4.0f : 1.0f);
    return d(gen_);
  }

 private:
  std::mt19937 gen_;
};

void fill(Buffer& buf, Rng& rng, Range range, uint32_t indexRange) {
  const size_t es = elemSize(buf.elem);
  const size_t count = buf.bytes / es;
  for (size_t i = 0; i < count; ++i) {
    uint8_t* p = buf.a.data() + i * es;
    if (int nf = floatsPer(buf.elem)) {
      for (int k = 0; k < nf; ++k) {
        float v = rng.f(range);
        memcpy(p + 4 * k, &v, 4);
      }
    } else if (buf.elem == Elem::V3I) {
      for (int k = 0; k < 3; ++k) {
        uint32_t v = rng.below(indexRange);
        memcpy(p + 4 * k, &v, 4);
      }
    } else if (buf.elem == Elem::Dword) {
      uint32_t v = rng.u32();
      memcpy(p, &v, 4);
    } else {
      for (size_t k = 0; k < es; ++k) p[k] = static_cast<uint8_t>(rng.u32());
    }
  }
  for (size_t g = 0; g < kGuard; ++g) buf.a[buf.bytes + g] = static_cast<uint8_t>(0xA5 ^ g);
  buf.b = buf.a;
}

size_t addBuffer(Case& c, Elem elem, size_t bytes) {
  Buffer buf;
  buf.elem = elem;
  buf.bytes = bytes;
  buf.a.resize(bytes + kGuard);
  c.buffers.push_back(std::move(buf));
  return c.buffers.size() - 1;
}

// Builds the arguments of "slot" for element count n. Buffers are filled afterwards by the caller
// (fill + the per-slot fix-ups), so pointers are bound late: args hold buffer indices until then.
struct Plan {
  struct Arg {
    bool isBuffer;
    size_t buffer;
    uint32_t value;
  };
  std::vector<Arg> args;
};

bool buildCase(int slot, SRDWORD n, Rng& rng, Case& c) {
  const Slot& s = kSlots[slot];
  const Range range = rangeFor(slot);
  Plan plan;
  std::vector<std::pair<size_t, uint32_t>> fillList;  // buffer, index range
  for (int k = 0; k < s.count; ++k) {
    const Param& p = s.p[k];
    switch (p.kind) {
      case Kind::OutPtr:
      case Kind::InPtr: {
        const SRDWORD count = p.pool ? kPool : n;
        size_t b = addBuffer(c, p.elem, size_t(count) * elemSize(p.elem));
        fillList.push_back({b, kPool});
        plan.args.push_back({true, b, 0});
        break;
      }
      case Kind::InRef:
      case Kind::OutRef: {
        size_t b = addBuffer(c, p.elem, elemSize(p.elem));
        fillList.push_back({b, kPool});
        plan.args.push_back({true, b, 0});
        break;
      }
      case Kind::Index: {
        size_t b = addBuffer(c, Elem::Dword, size_t(n) * 4);
        plan.args.push_back({true, b, 0});
        break;
      }
      case Kind::Count: plan.args.push_back({false, 0, n}); break;
      case Kind::Dword: {
        uint32_t v = rng.u32();
        if (!strcmp(p.name, "sh")) v = rng.below(32);
        plan.args.push_back({false, 0, v});
        break;
      }
      case Kind::Float: {
        float f = rng.f(range == Range::Unit ? Range::Signed : range);
        if (slot == 150) f = 1.0f + static_cast<float>(rng.below(64));  // specular exponents: the table covers 1..
        uint32_t v;
        memcpy(&v, &f, 4);
        plan.args.push_back({false, 0, v});
        break;
      }
      case Kind::Byte: plan.args.push_back({false, 0, rng.u32() & 0xff}); break;
    }
  }
  for (auto& [b, r] : fillList) fill(c.buffers[b], rng, range, r);
  // Index tables: random indices into the pool.
  for (int k = 0; k < s.count; ++k)
    if (s.p[k].kind == Kind::Index) {
      Buffer& buf = c.buffers[plan.args[k].buffer];
      for (SRDWORD i = 0; i < n; ++i) {
        uint32_t v = rng.below(kPool);
        memcpy(buf.a.data() + 4 * i, &v, 4);
      }
      for (size_t g = 0; g < kGuard; ++g) buf.a[buf.bytes + g] = static_cast<uint8_t>(0xA5 ^ g);
      buf.b = buf.a;
    }

  // --alias k: the output array is also the k-th input array of the same element size (in-place calls,
  // e.g. normalize(v, v, ...)), as sr.dll and the game do.
  if (g_alias) {
    int out = -1, seen = 0;
    for (int k = 0; k < s.count && out < 0; ++k)
      if (s.p[k].kind == Kind::OutPtr && !s.p[k].pool) out = k;
    if (out < 0) return false;
    int in = -1;
    for (int k = 0; k < s.count; ++k)
      if (k != out && s.p[k].kind == Kind::InPtr && !s.p[k].pool && elemSize(s.p[k].elem) == elemSize(s.p[out].elem) &&
          ++seen == g_alias) in = k;
    if (in < 0) return false;
    plan.args[in].buffer = plan.args[out].buffer;
  }

  auto bufOf = [&](int k) -> Buffer& { return c.buffers[plan.args[k].buffer]; };
  auto sync = [&](Buffer& b) { b.b = b.a; };
  const bool coin = rng.below(2) == 0;
  // Per-slot fix-ups so both outcomes of the tests get exercised and indices stay in range.
  switch (slot) {
    case 2:   // memcmp: equal half of the time
    case 27:  // isEqual (two arrays)
      if (coin) { memcpy(bufOf(1).a.data(), bufOf(0).a.data(), bufOf(0).bytes); sync(bufOf(1)); }
      break;
    case 28:  // isEqual (array, constant)
      if (coin) { for (SRDWORD i = 0; i < n; ++i) memcpy(bufOf(0).a.data() + 4 * i, &plan.args[1].value, 4); sync(bufOf(0)); }
      break;
    case 95: case 96: case 97: {  // isNeg / isPos / isZero: all elements qualify half of the time
      if (coin) {
        float* f = reinterpret_cast<float*>(bufOf(0).a.data());
        for (SRDWORD i = 0; i < n; ++i) f[i] = slot == 97 ? 0.0f : slot == 95 ? -std::fabs(f[i]) - 0.1f : std::fabs(f[i]) + 0.1f;
        sync(bufOf(0));
      }
      break;
    }
    case 156: {  // remapInverse: dst[map[i]] = i, map is a permutation
      std::vector<uint32_t> perm(n);
      for (SRDWORD i = 0; i < n; ++i) perm[i] = i;
      for (SRDWORD i = n; i > 1; --i) std::swap(perm[i - 1], perm[rng.below(i)]);
      if (n) memcpy(bufOf(1).a.data(), perm.data(), 4 * n);
      sync(bufOf(1));
      break;
    }
    case 6: {  // copyInterleaved: n rows of "width" bytes, each pointer advancing by its pitch
      const uint32_t width = rng.below(17), dstPitch = width + rng.below(9), srcPitch = width + rng.below(9);
      plan.args[2].value = dstPitch;
      plan.args[3].value = srcPitch;
      plan.args[4].value = width;
      c.buffers.clear();
      size_t d = addBuffer(c, Elem::Byte, size_t(dstPitch) * n + width);
      size_t sidx = addBuffer(c, Elem::Byte, size_t(srcPitch) * n + width);
      fill(c.buffers[d], rng, range, 0);
      fill(c.buffers[sidx], rng, range, 0);
      plan.args[0] = {true, d, 0};
      plan.args[1] = {true, sidx, 0};
      break;
    }
    case 120: {  // toInt: values well beyond 0..1, both signs, to see truncation toward zero
      float* f = reinterpret_cast<float*>(bufOf(1).a.data());
      for (SRDWORD i = 0; i < n; ++i) f[i] = (f[i] - 0.5f) * 600.0f;
      sync(bufOf(1));
      break;
    }
    case 157: {  // floatToLinear: negative floats take the other branch
      float* f = reinterpret_cast<float*>(bufOf(1).a.data());
      for (SRDWORD i = 0; i < n; ++i) if (rng.below(2)) f[i] = -f[i];
      sync(bufOf(1));
      break;
    }
    case 155: {  // collectNonZero: random bytes are almost never 0
      for (SRDWORD i = 0; i < n; ++i) if (rng.below(2)) bufOf(1).a[i] = 0;
      sync(bufOf(1));
      break;
    }
    case 88: {  // clamp: min <= max, the contract. With min > max the originals disagree (Generic tests min
                // first and returns min, PentiumII tests max first); srVP_Modern follows Generic.
      float lo, hi;
      memcpy(&lo, &plan.args[2].value, 4);
      memcpy(&hi, &plan.args[3].value, 4);
      if (lo > hi) std::swap(plan.args[2].value, plan.args[3].value);
      break;
    }
    case 149: {  // testBoundingBox: a real box (min <= max); half of the time a near-identity matrix and a
                 // small box somewhere in -3..3, so that inside, straddling and culled (either side) all occur
      float* m = reinterpret_cast<float*>(bufOf(0).a.data());
      float* lo = reinterpret_cast<float*>(bufOf(1).a.data());
      float* hi = reinterpret_cast<float*>(bufOf(2).a.data());
      if (coin) {
        for (int k = 0; k < 16; ++k) m[k] = (k % 5 == 0 ? 1.0f : 0.0f) + 0.05f * m[k];
        for (int k = 0; k < 3; ++k) {
          const float centre = 1.5f * lo[k], half = 0.05f + 0.25f * std::fabs(hi[k]);
          lo[k] = centre - half;
          hi[k] = centre + half;
        }
      }
      for (int k = 0; k < 3; ++k) if (lo[k] > hi[k]) std::swap(lo[k], hi[k]);
      sync(bufOf(0));
      sync(bufOf(1));
      sync(bufOf(2));
      break;
    }
    default: break;
  }
  for (auto& a : plan.args) {
    c.argsA.push_back(a.isBuffer ? static_cast<uint32_t>(reinterpret_cast<uintptr_t>(c.buffers[a.buffer].a.data())) : a.value);
    c.argsB.push_back(a.isBuffer ? static_cast<uint32_t>(reinterpret_cast<uintptr_t>(c.buffers[a.buffer].b.data())) : a.value);
  }
  return true;
}

// The reductions and minMax load element 0 before they test n, so for n = 0 the originals return (or copy
// into min/max) whatever lies past the end of the array; srVP_Modern does nothing. Nothing to compare.
bool readsFirstElement(int slot) { return (slot >= 29 && slot <= 32) || (slot >= 98 && slot <= 100); }

// srSpecularPow (150): the original evaluates a cubic fitted to the power curve and cuts to 0 below a
// threshold; srVP_Modern uses the real power. --pow-report (exponents 1..64 in quarter steps, bases 0..1 in
// 1/4096 steps) measured a worst absolute difference of 0.0064, at the cutoff (where the original returns
// 0 for a power of about 1.2..1.6/255), mean 3e-4. Values are 0..1, so this is an absolute tolerance.
constexpr float kSpecularTol = 0.008f;
float toleranceFor(int slot, float tol) { return slot == 150 ? std::fmax(tol, kSpecularTol) : tol; }

bool closeEnough(float x, float y, float tol) {
  if (std::isnan(x) || std::isnan(y)) return std::isnan(x) && std::isnan(y);
  if (std::isinf(x) || std::isinf(y)) return x == y;
  return std::fabs(x - y) <= tol * std::fmax(1.0f, std::fmax(std::fabs(x), std::fabs(y)));
}

// Returns the first difference as text, or "" when the reference's and our buffers agree.
// An original that writes past the end (PentiumII and x86 do for n = 0: their loops run once before
// testing the count) is not copied; "overran" reports it.
std::string compare(const Case& c, int slot, const CallResult& ra, const CallResult& rb, float tol, bool& overran) {
  const Slot& s = kSlots[slot];
  char msg[256];
  if (s.ret == Ret::Int && ra.eax != rb.eax) {
    snprintf(msg, sizeof msg, "returned %u, reference %u", rb.eax, ra.eax);
    return msg;
  }
  if (s.ret == Ret::Float && !closeEnough(ra.st0, rb.st0, tol)) {
    snprintf(msg, sizeof msg, "returned %.9g, reference %.9g", rb.st0, ra.st0);
    return msg;
  }
  for (size_t bi = 0; bi < c.buffers.size(); ++bi) {
    const Buffer& b = c.buffers[bi];
    bool oursIntact = true, refIntact = true;
    for (size_t g = 0; g < kGuard; ++g) {
      oursIntact &= b.b[b.bytes + g] == static_cast<uint8_t>(0xA5 ^ g);
      refIntact &= b.a[b.bytes + g] == static_cast<uint8_t>(0xA5 ^ g);
    }
    if (!oursIntact) {
      snprintf(msg, sizeof msg, "buffer %zu: wrote past the end", bi);
      return msg;
    }
    if (!refIntact) overran = true;
    // The collect slots return how many indices they wrote; what lies after them is scratch (Generic leaves
    // it alone, PentiumII stores every candidate and advances only on a hit). Compare the indices only.
    const bool collected = bi == 0 && (slot >= 153 && slot <= 155 || slot == 163);
    const size_t bytes = collected ? std::min(b.bytes, size_t(ra.eax) * 4) : b.bytes;
    if (floatsPer(b.elem)) {
      const float* fa = reinterpret_cast<const float*>(b.a.data());
      const float* fb = reinterpret_cast<const float*>(b.b.data());
      for (size_t i = 0; i < b.bytes / 4; ++i)
        if (!closeEnough(fa[i], fb[i], tol) && memcmp(&fa[i], &fb[i], 4) != 0) {
          snprintf(msg, sizeof msg, "buffer %zu float %zu: %.9g, reference %.9g", bi, i, fb[i], fa[i]);
          return msg;
        }
    } else if (memcmp(b.a.data(), b.b.data(), bytes) != 0) {
      size_t i = 0;
      while (b.a[i] == b.b[i]) ++i;
      snprintf(msg, sizeof msg, "buffer %zu byte %zu: 0x%02x, reference 0x%02x", bi, i, b.b[i], b.a[i]);
      return msg;
    }
  }
  return "";
}

using InitFn = SrVP* (*)();
using IsNativeFn = int (*)(int);

SrVP* create(HMODULE m) {
  auto init = reinterpret_cast<InitFn>(GetProcAddress(m, "srInitVectorProcessor"));
  return init ? init() : nullptr;
}

}  // namespace

int main(int argc, char** argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);  // a crashing original must not swallow the lines before it
  std::string dll, ref, inner;
  bool all = false, verbose = false, powReport = false;
  float tol = 2e-5f;
  SRDWORD minN = 0;  // --min-n 1: PentiumII and x86 mishandle n = 0 (overrun or crash), for original-vs-original runs
  std::set<int> only;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--dll" && i + 1 < argc) dll = argv[++i];
    else if (a == "--ref" && i + 1 < argc) ref = argv[++i];
    else if (a == "--all") all = true;
    else if (a == "--min-n" && i + 1 < argc) minN = static_cast<SRDWORD>(atoi(argv[++i]));
    else if (a == "--alias" && i + 1 < argc) g_alias = atoi(argv[++i]);
    else if (a == "--inner" && i + 1 < argc) inner = argv[++i];
    else if (a == "-v") verbose = true;
    else if (a == "--pow-report") powReport = true;
    else if (a == "--tol" && i + 1 < argc) tol = static_cast<float>(atof(argv[++i]));
    else if (a == "--slots" && i + 1 < argc) {
      char* context = nullptr;
      for (char* t = strtok_s(argv[++i], ",", &context); t; t = strtok_s(nullptr, ",", &context)) only.insert(atoi(t));
    }
  }
  if (dll.empty() || ref.empty()) {
    fprintf(stderr, "usage: srvp_harness --dll srVP_Modern.dll --ref srVP_Generic.dll [--all] [--slots a,b] [--tol t] [--min-n n] [-v] [--pow-report]\n");
    return 2;
  }
  if (GetFileAttributesA(ref.c_str()) == INVALID_FILE_ATTRIBUTES) {
    printf("SKIP: no reference pipeline at %s (configure with -DSRVP_REFERENCE_DIR=<game folder>)\n", ref.c_str());
    return 77;
  }
  // srVP_Modern forwards the slots it does not implement to the reference, so those compare equal.
  // --inner picks another original instead, to compare the originals with each other (with --all).
  SetEnvironmentVariableA("SRVP_INNER", inner.empty() ? ref.c_str() : inner.c_str());
  SetEnvironmentVariableA("SRVP_STATS", nullptr);
  HMODULE refModule = LoadLibraryA(ref.c_str());
  HMODULE ours = LoadLibraryA(dll.c_str());
  if (!refModule || !ours) {
    fprintf(stderr, "cannot load %s\n", !refModule ? ref.c_str() : dll.c_str());
    return 1;
  }
  SrVP* a = create(refModule);
  SrVP* b = create(ours);
  auto isNative = reinterpret_cast<IsNativeFn>(GetProcAddress(ours, "srvpIsNative"));
  if (!a || !b || !isNative) {
    fprintf(stderr, "a pipeline declined this CPU or lacks exports (ref %p, ours %p)\n", static_cast<void*>(a),
            static_cast<void*>(b));
    return 1;
  }
  printf("reference: %s (%s)\nours:      %s\n", ref.c_str(), a->getName_1(), b->getName_1());

  if (powReport) {
    // srSpecularPow over its realistic range: exponents 1..64 in steps of 1/4, bases 0..1 in steps of 1/4096.
    constexpr SRDWORD kBases = 4097;
    std::vector<float> src(kBases), da(kBases), db(kBases);
    for (SRDWORD k = 0; k < kBases; ++k) src[k] = static_cast<float>(k) / (kBases - 1);
    struct Worst {
      double diff = 0, exponent = 0, base = 0, ref = 0, ours = 0;
    } worst, worstInteger, worstFit;  // worstFit: where the reference is above its cutoff (not 0)
    double sum = 0;
    for (int q = 4; q <= 256; ++q) {
      const float e = q / 4.0f;
      uint32_t eBits;
      memcpy(&eBits, &e, 4);
      const auto ptr = [](std::vector<float>& v) {
        return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(v.data()));
      };
      const uint32_t argsA[] = {ptr(da), ptr(src), eBits, kBases}, argsB[] = {ptr(db), ptr(src), eBits, kBases};
      callSlot(a, 150, argsA, 4, false);
      callSlot(b, 150, argsB, 4, false);
      for (SRDWORD k = 0; k < kBases; ++k) {
        const double d = std::fabs(static_cast<double>(da[k]) - db[k]);
        sum += d;
        const Worst here{d, e, src[k], da[k], db[k]};
        if (d > worst.diff) worst = here;
        if (q % 4 == 0 && d > worstInteger.diff) worstInteger = here;
        if (da[k] != 0.0f && d > worstFit.diff) worstFit = here;      }
    }
    for (const Worst* w : {&worst, &worstInteger, &worstFit})
      printf("srSpecularPow: worst |difference|%s %.6f at exponent %g, base %.6f (reference %.6f, ours %.6f)\n",
             w == &worst ? "" : w == &worstInteger ? " (integer exponents)" : " (reference not cut to 0)", w->diff,
             w->exponent, w->base, w->ref, w->ours);
    printf("srSpecularPow: mean |difference| %.2e\n", sum / (253.0 * kBases));
    delete b;
    delete a;
    return 0;
  }

  const SRDWORD counts[] = {0, 1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17, 33, 64, 95};
  int tested = 0, failed = 0;
  for (int slot = 1; slot < kSlotCount; ++slot) {
    if (!only.empty() && !only.count(slot)) continue;
    if (only.empty() && !all && !isNative(slot)) continue;
    if (slot == 1 || slot == 5 || slot == 164 || slot == 165) continue;  // name, prefetch, no-ops
    std::string first;
    int cases = 0, zeroReturns = 0;
    bool overran = false;
    const float slotTol = toleranceFor(slot, tol);
    for (SRDWORD n : counts)
      if (n >= minN && !(n == 0 && readsFirstElement(slot)))
      for (uint32_t seed = 0; seed < 8 && first.empty(); ++seed) {
        Rng rng(slot * 7919u + n * 131u + seed);
        Case c;
        if (!buildCase(slot, n, rng, c)) break;  // --alias: no such input
        const bool fr = kSlots[slot].ret == Ret::Float;
        CallResult ra = callSlot(a, slot, c.argsA.data(), static_cast<int>(c.argsA.size()), fr);
        CallResult rb = callSlot(b, slot, c.argsB.data(), static_cast<int>(c.argsB.size()), fr);
        ++cases;
        if (kSlots[slot].ret == Ret::Int && ra.eax == 0) ++zeroReturns;
        std::string d = compare(c, slot, ra, rb, slotTol, overran);
        if (!d.empty()) {
          char where[64];
          snprintf(where, sizeof where, " (n=%u, seed %u)", n, seed);
          first = d + where;
        }
      }
    ++tested;
    const char* kind = isNative(slot) ? "native" : "forwarded";
    if (!first.empty()) {
      ++failed;
      printf("FAIL slot %3d %-9s %s: %s\n", slot, kind, kSlotNames[slot], first.c_str());
    } else if (verbose) {
      char returns[48] = "";
      if (kSlots[slot].ret == Ret::Int) snprintf(returns, sizeof returns, ", %d returned 0", zeroReturns);
      printf("ok   slot %3d %-9s %s (%d cases%s)%s\n", slot, kind, kSlotNames[slot], cases, returns,
             overran ? " [the reference writes past the end of its output]" : "");
    }
  }
  printf("%d slot(s) compared, %d differ\n", tested, failed);
  delete b;
  delete a;
  return failed ? 1 : 0;
}
