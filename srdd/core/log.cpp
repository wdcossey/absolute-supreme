#include "log.hpp"

#include "backend.hpp"
#include "supreme_version.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace srdd::log {
namespace {

SRWLOCK g_lock = SRWLOCK_INIT;
bool g_exiting = false;
HANDLE g_file = INVALID_HANDLE_VALUE;
bool g_tried = false;
LARGE_INTEGER g_start = {}, g_frequency = {};
wchar_t g_dir[MAX_PATH] = {};
// A hard cap, whatever logs: past it lines are dropped (one notice says so). The per-call warnings are
// rate-limited anyway (Diagnostics::warn); this only guards against a bug in that.
constexpr long long kMaxBytes = 32ll << 20;
long long g_written = 0;
bool g_full = false;

void open() {
  g_tried = true;
  QueryPerformanceFrequency(&g_frequency);
  QueryPerformanceCounter(&g_start);
  wchar_t path[MAX_PATH + 64];
  swprintf_s(path, L"%ssrDD_%hs.log", moduleDir(), kBackendInfo.name);
  g_file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (g_file == INVALID_HANDLE_VALUE) return;
  char first[160];
  const int length = snprintf(first, sizeof(first), "==== srDD_%s.dll %s\n", kBackendInfo.name, SUPREME_BUILD_VERSION);
  DWORD written = 0;
  if (length > 0 && length < static_cast<int>(sizeof(first))) WriteFile(g_file, first, static_cast<DWORD>(length), &written, nullptr);
  g_written += written;
}

}  // namespace

const wchar_t* moduleDir() {
  if (!g_dir[0]) {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&moduleDir), &self);
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(self, path, MAX_PATH);
    DWORD cut = 0;
    for (DWORD i = 0; i < length; ++i) {
      if (path[i] == L'\\' || path[i] == L'/') cut = i + 1;
    }
    path[cut] = 0;
    wcscpy_s(g_dir, path);
  }
  return g_dir;
}

double nowMs() {
  static const double frequency = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return static_cast<double>(f.QuadPart);
  }();
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  return static_cast<double>(now.QuadPart) * 1000.0 / frequency;
}

SlowScope::~SlowScope() {
  const double took = nowMs() - start_;
  if (took >= thresholdMs_) line("slow: %s took %.1f ms", what_, took);
}

bool stepAllowed() {
  static volatile LONG left = 400;
  return InterlockedDecrement(&left) >= 0;
}

void setExiting() {
  g_exiting = true;
}

void line(const char* format, ...) {
  char text[1024];
  va_list args;
  va_start(args, format);
  int length = vsnprintf(text, sizeof(text) - 2, format, args);
  va_end(args);
  if (length < 0) return;
  if (length > static_cast<int>(sizeof(text)) - 3) length = static_cast<int>(sizeof(text)) - 3;

  if (g_exiting) {
    if (!TryAcquireSRWLockExclusive(&g_lock)) return;
  } else {
    AcquireSRWLockExclusive(&g_lock);
  }
  if (!g_tried) open();
  if (g_file != INVALID_HANDLE_VALUE && !g_full) {
    if (g_written + length + 32 > kMaxBytes) {
      g_full = true;
      static const char kNotice[] = "[log limit of 32 MB reached: further lines are dropped]\n";
      length = static_cast<int>(sizeof(kNotice) - 1);
      memcpy(text, kNotice, sizeof(kNotice));
      DWORD w = 0;
      WriteFile(g_file, text, static_cast<DWORD>(length), &w, nullptr);
      ReleaseSRWLockExclusive(&g_lock);
      return;
    }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    const double seconds = static_cast<double>(now.QuadPart - g_start.QuadPart) / static_cast<double>(g_frequency.QuadPart);
    char stamp[32];
    const int stampLength = snprintf(stamp, sizeof(stamp), "[%9.3f] ", seconds);
    text[length++] = '\n';
    DWORD written = 0;
    WriteFile(g_file, stamp, static_cast<DWORD>(stampLength), &written, nullptr);
    WriteFile(g_file, text, static_cast<DWORD>(length), &written, nullptr);
    g_written += stampLength + length;
  }
  ReleaseSRWLockExclusive(&g_lock);
}

}  // namespace srdd::log
