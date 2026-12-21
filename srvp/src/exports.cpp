// The three functions sr.dll looks up in every srVP_*.dll it finds next to it (srVectorProcessor::
// loadBest): the highest srGetVectorProcessorID whose srInitVectorProcessor returns a pipeline wins.
#include <windows.h>

#include <cstdlib>
#include <cstring>
#include <string>

#include "log.hpp"
#include "modern.hpp"
#include "verify.hpp"

using namespace srvp;

namespace {

// Above every original (KNI 80, PentiumII 70, ..., Generic 0), so sr.dll picks this one.
constexpr long kPriority = 100;

HMODULE g_innerModule = nullptr;
CountingVP* g_counting = nullptr;

std::string ownDirectory() {
  char path[MAX_PATH] = {};
  HMODULE self = nullptr;
  GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCSTR>(&ownDirectory), &self);
  std::string s(path, GetModuleFileNameA(self, path, MAX_PATH));
  return s.substr(0, s.find_last_of("\\/") + 1);
}

std::string env(const char* name) {
  char* value = nullptr;
  size_t len = 0;
  std::string out;
  if (_dupenv_s(&value, &len, name) == 0 && value) out = value;
  free(value);
  return out;
}

// The original pipeline for the slots not implemented here: the best one that accepts this CPU.
// SRVP_INNER=<path> picks one (the harness uses it).
SrVP* loadInner() {
  std::string choice = env("SRVP_INNER");
  const std::string dir = ownDirectory();
  const char* candidates[] = {"srVP_PentiumII.dll", "srVP_PentiumPro.dll", "srVP_Pentium.dll", "srVP_x86.dll",
                              "srVP_Generic.dll"};
  for (int k = choice.empty() ? 0 : -1; k < static_cast<int>(sizeof(candidates) / sizeof(*candidates)); ++k) {
    const std::string path = k < 0 ? choice : dir + candidates[k];
    HMODULE module = LoadLibraryA(path.c_str());
    if (!module) continue;
    using ApiFn = SRDWORD (*)();
    using InitFn = SrVP* (*)();
    auto api = reinterpret_cast<ApiFn>(GetProcAddress(module, "srGetVectorProcessorAPI"));
    auto init = reinterpret_cast<InitFn>(GetProcAddress(module, "srInitVectorProcessor"));
    SrVP* inner = (api && init && api() >= kApiVersion) ? init() : nullptr;
    if (inner) {
      g_innerModule = module;
      logf("srVP_Modern: slots not implemented here go to %s", path.c_str());
      return inner;
    }
    FreeLibrary(module);
    if (k < 0) break;
  }
  return nullptr;
}

void dumpCounts() {
  if (!g_counting) return;
  logf("srVP_Modern: calls per slot (native = SSE2 here, forwarded = the original pipeline):");
  for (int pass = 0; pass < 2; ++pass) {
    // Sorted by items (the element count summed over calls), the best guess at where the time goes.
    bool done[kSlotCount] = {};
    for (;;) {
      int best = -1;
      for (int s = 1; s < kSlotCount; ++s)
        if (!done[s] && g_counting->calls_[s] && (isNative(s) == (pass == 0)) &&
            (best < 0 || g_counting->items_[s] > g_counting->items_[best]))
          best = s;
      if (best < 0) break;
      done[best] = true;
      logf("  %-9s slot %3d: %12llu calls, %14llu items  %s", pass == 0 ? "native" : "forwarded", best,
           g_counting->calls_[best], g_counting->items_[best], kSlotNames[best]);
    }
  }
}

// SRVP_STATS=1: counts the calls and logs them when sr.dll releases the pipeline (or at exit).
class LoggingCounter final : public CountingVP {
 public:
  using CountingVP::CountingVP;
  ~LoggingCounter() override {
    dumpCounts();
    g_counting = nullptr;
  }
};

}  // namespace

extern "C" SRDWORD srGetVectorProcessorAPI() { return kApiVersion; }

extern "C" long srGetVectorProcessorID() {
  // SRVP_MODERN=0 hides this pipeline (sr.dll skips negative priorities), for A/B tests.
  return env("SRVP_MODERN") == "0" ? -1 : kPriority;
}

extern "C" SrVP* srInitVectorProcessor() {
  if (!IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE)) {
    logf("srVP_Modern: this CPU has no SSE2, declining (sr.dll falls back to the original pipelines)");
    return nullptr;
  }
  int native = 0;
  for (int s = 1; s < kSlotCount; ++s) native += isNative(s) ? 1 : 0;
  // With every slot native no original pipeline is needed (SRVP_INNER still loads one, for tests).
  SrVP* inner = nullptr;
  if (native < kSlotCount - 1 || !env("SRVP_INNER").empty()) {
    inner = loadInner();
    if (!inner && native < kSlotCount - 1) {
      logf("srVP_Modern: no original srVP_*.dll accepted this CPU for the forwarded slots, declining");
      return nullptr;
    }
  }
  logf("srVP_Modern: %d of %d slots native (SSE2), %d forwarded", native, kSlotCount - 1, kSlotCount - 1 - native);
  SrVP* vp = createModern(inner);
  // SRVP_VERIFY=1 (or a path to an original srVP_*.dll): compare every call with srVP_Generic.dll.
  if (const std::string verify = env("SRVP_VERIFY"); !verify.empty() && verify != "0") {
    const std::string path = verify == "1" ? ownDirectory() + "srVP_Generic.dll" : verify;
    HMODULE module = LoadLibraryA(path.c_str());
    using InitFn = SrVP* (*)();
    auto init = module ? reinterpret_cast<InitFn>(GetProcAddress(module, "srInitVectorProcessor")) : nullptr;
    SrVP* reference = init ? init() : nullptr;
    if (reference) {
      logf("srVP_Modern: SRVP_VERIFY, comparing with %s", path.c_str());
      if (SrVP* verifier = createVerifier(vp, reference)) return verifier;
    }
    logf("srVP_Modern: SRVP_VERIFY: could not load %s, running unchecked", path.c_str());
  }
  if (env("SRVP_STATS") == "1") {
    g_counting = new LoggingCounter(vp);
    logf("srVP_Modern: SRVP_STATS=1, counting calls per slot (logged when the game exits)");
    return g_counting;
  }
  return vp;
}

// The harness asks which slots to compare.
extern "C" int srvpIsNative(int slot) { return isNative(slot) ? 1 : 0; }

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID reserved) {
  // At process exit (reserved != null) sr.dll may never release the pipeline: log the counts here.
  if (reason == DLL_PROCESS_DETACH && reserved) {
    dumpCounts();
    if (!env("SRVP_VERIFY").empty()) verifyReport();
  }
  return TRUE;
}
