// srDD_<name>.log (srDD_Vulkan.log), next to the DLL. Opened on the first line, truncated once per process.
#pragma once

namespace srdd::log {

void line(const char* format, ...);
// From DllMain at process exit: other threads are gone, maybe holding the log lock, so lines are
// written only if the lock is free.
void setExiting();
// The DLL's own folder, with a trailing backslash (for the log and anything else next to it).
const wchar_t* moduleDir();
// Milliseconds on a monotonic clock (QueryPerformanceCounter).
double nowMs();

// Logs "slow: <what> took N ms" when the scope lasts longer than thresholdMs. For stalls that only
// show on other platforms (MoltenVK under Wine, say), where the log is all there is to go by.
class SlowScope {
 public:
  explicit SlowScope(const char* what, double thresholdMs = 20.0) : what_(what), thresholdMs_(thresholdMs), start_(nowMs()) {}
  ~SlowScope();
  SlowScope(const SlowScope&) = delete;
  SlowScope& operator=(const SlowScope&) = delete;

 private:
  const char* what_;
  double thresholdMs_;
  double start_;
};

}  // namespace srdd::log

#define VLOG(...) ::srdd::log::line(__VA_ARGS__)
namespace srdd::log {
// The first few hundred VSTEP lines are logged (start-up only), the rest are dropped: a trace of
// where the driver is when something stalls at start-up and nothing else gets logged.
bool stepAllowed();
}  // namespace srdd::log
#define VSTEP(...)                                                  \
  do {                                                              \
    if (::srdd::log::stepAllowed()) ::srdd::log::line("  step: " __VA_ARGS__); \
  } while (0)
#define SRDD_SLOW_CAT2(a, b) a##b
#define SRDD_SLOW_CAT(a, b) SRDD_SLOW_CAT2(a, b)
// VSLOW("what") or VSLOW("what", ms): times the rest of the enclosing scope.
#define VSLOW(...) ::srdd::log::SlowScope SRDD_SLOW_CAT(slowScope_, __LINE__)(__VA_ARGS__)
