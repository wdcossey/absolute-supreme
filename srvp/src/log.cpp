#include "log.hpp"

#include "supreme_version.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>

namespace srvp {
namespace {

FILE* g_file = nullptr;
bool g_tried = false;

FILE* open() {
  if (g_tried) return g_file;
  g_tried = true;
  char path[MAX_PATH] = {};
  HMODULE self = nullptr;
  GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCSTR>(&open), &self);
  DWORD len = GetModuleFileNameA(self, path, MAX_PATH);
  while (len > 0 && path[len - 1] != '\\' && path[len - 1] != '/') --len;
  snprintf(path + len, MAX_PATH - len, "srVP_Modern.log");
  if (fopen_s(&g_file, path, "w") != 0) g_file = nullptr;
  if (g_file) fprintf(g_file, "==== srVP_Modern.dll %s\n", SUPREME_BUILD_VERSION);
  return g_file;
}

}  // namespace

void logf(const char* fmt, ...) {
  FILE* f = open();
  if (!f) return;
  va_list args;
  va_start(args, fmt);
  vfprintf(f, fmt, args);
  va_end(args);
  fputc('\n', f);
  fflush(f);
}

}  // namespace srvp
