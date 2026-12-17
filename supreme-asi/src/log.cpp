#include "log.hpp"

#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace supreme::log {
namespace {
std::wstring g_path;
bool g_enabled = false;
std::mutex g_mutex;
}  // namespace

void init(const std::wstring& path, bool enabled) {
  g_path = path;
  g_enabled = enabled;
}

bool enabled() { return g_enabled; }

void write(const char* fmt, ...) {
  char message[1024];
  va_list args;
  va_start(args, fmt);
  vsnprintf(message, sizeof(message), fmt, args);
  va_end(args);

  SYSTEMTIME t;
  GetLocalTime(&t);

  std::lock_guard lock(g_mutex);
  FILE* f = nullptr;
  if (_wfopen_s(&f, g_path.c_str(), L"a") != 0 || !f) return;
  fprintf(f, "%02d:%02d:%02d.%03d [t%05lu] %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
          GetCurrentThreadId(), message);
  fclose(f);
}

}  // namespace supreme::log
