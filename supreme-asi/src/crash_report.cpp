// Records how the game goes down: the text of any message box the game's modules show (the
// Housemarque kernel reports its errors that way), and the first few serious exceptions with the
// module + offset they happened at (an address to look up in Ghidra). Logging only; nothing is handled.
#include "crash_report.hpp"

#include <windows.h>

#include <cstdio>
#include <cstring>

#include "iat.hpp"
#include "log.hpp"

namespace supreme::crash {
namespace {

using MessageBoxAFn = int(WINAPI*)(HWND, LPCSTR, LPCSTR, UINT);
MessageBoxAFn g_messageBoxA = nullptr;
volatile LONG g_exceptionsLogged = 0;
constexpr LONG kMaxExceptions = 12;

int WINAPI hookedMessageBoxA(HWND owner, LPCSTR text, LPCSTR caption, UINT type) {
  SLOG("message box: [%s] %s", caption ? caption : "", text ? text : "");
  return g_messageBoxA(owner, text, caption, type);
}

void describeAddress(const void* address, char* out, size_t size) {
  HMODULE module = nullptr;
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         static_cast<LPCSTR>(address), &module) &&
      module) {
    char path[MAX_PATH] = {};
    GetModuleFileNameA(module, path, MAX_PATH);
    const char* slash = strrchr(path, '\\');
    snprintf(out, size, "%s+0x%lx", slash ? slash + 1 : path,
             static_cast<unsigned long>(reinterpret_cast<uintptr_t>(address) - reinterpret_cast<uintptr_t>(module)));
  } else {
    snprintf(out, size, "%p", address);
  }
}

// A stack value is probably a return address when it points into executable image memory just after a
// call instruction (E8 rel32, or FF /2 with a register or memory operand).
bool looksLikeReturnAddress(uintptr_t value) {
  if (value < 0x10000) return false;
  MEMORY_BASIC_INFORMATION mbi{};
  if (!VirtualQuery(reinterpret_cast<const void*>(value), &mbi, sizeof(mbi)) || mbi.Type != MEM_IMAGE) return false;
  if (!(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return false;
  const auto* p = reinterpret_cast<const unsigned char*>(value);
  __try {
    if (p[-5] == 0xE8) return true;
    for (int len : {2, 3, 6, 7})
      if (p[-len] == 0xFF && ((p[-len + 1] >> 3) & 7) == 2) return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  return false;
}

// Logs the registers and the likely return addresses on the stack (a poor man's backtrace: also catches
// stale frames, but after a corrupted return the frames just below esp are the interesting ones).
void logStack(const CONTEXT* c) {
  SLOG("  registers: eax %08lx ebx %08lx ecx %08lx edx %08lx esi %08lx edi %08lx ebp %08lx esp %08lx eip %08lx", c->Eax,
       c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp, c->Eip);
  const uintptr_t esp = c->Esp;
  int found = 0;
  for (uintptr_t a = esp - 0x80; a < esp + 0x2000 && found < 16; a += 4) {
    uintptr_t value = 0;
    __try {
      value = *reinterpret_cast<const uintptr_t*>(a);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
      if (a >= esp) break;
      continue;
    }
    if (!looksLikeReturnAddress(value)) continue;
    char name[MAX_PATH + 32];
    describeAddress(reinterpret_cast<const void*>(value), name, sizeof(name));
    SLOG("  stack %s0x%03lx: %s", a < esp ? "-" : "+", static_cast<unsigned long>(a < esp ? esp - a : a - esp), name);
    ++found;
  }
}

bool serious(DWORD code) {
  switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_STACK_OVERFLOW:
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
    case EXCEPTION_IN_PAGE_ERROR:
    case 0xE06D7363:  // a C++ throw (MSVC); the engine's error path may use one
      return true;
    default:
      return false;
  }
}

LONG CALLBACK vectoredHandler(EXCEPTION_POINTERS* info) {
  const EXCEPTION_RECORD* r = info->ExceptionRecord;
  if (!serious(r->ExceptionCode)) return EXCEPTION_CONTINUE_SEARCH;
  const LONG n = InterlockedIncrement(&g_exceptionsLogged);
  if (n > kMaxExceptions) return EXCEPTION_CONTINUE_SEARCH;
  char where[MAX_PATH + 32];
  describeAddress(r->ExceptionAddress, where, sizeof(where));
  char caller[MAX_PATH + 32] = "?";
  // The return address on the stack is often more telling than a fault inside a runtime routine.
  __try {
    describeAddress(*reinterpret_cast<void**>(info->ContextRecord->Esp), caller, sizeof(caller));
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
    SLOG("exception: access violation %s %p at %s (thread %lu, [esp] %s)%s",
         r->ExceptionInformation[0] == 1 ? "writing" : r->ExceptionInformation[0] == 8 ? "executing" : "reading",
         reinterpret_cast<void*>(r->ExceptionInformation[1]), where, GetCurrentThreadId(), caller,
         n == kMaxExceptions ? " [further ones are not logged]" : "");
    if (n <= 4) logStack(info->ContextRecord);
  } else {
    SLOG("exception: code 0x%08lx at %s (thread %lu, [esp] %s)%s", r->ExceptionCode, where, GetCurrentThreadId(), caller,
         n == kMaxExceptions ? " [further ones are not logged]" : "");
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

void install() {
  AddVectoredExceptionHandler(1, &vectoredHandler);
  const char* modules[] = {nullptr, "HMG_Kernel.dll", "HMG_3DE.dll", "HMG_Legacy.dll", "Supreme_Game.dll", "Main_Menu.dll",
                           "sr.dll", "HMG_Cetsup.dll", "HMG_Sound.dll"};
  int patched = 0;
  for (const char* name : modules) {
    HMODULE module = name ? GetModuleHandleA(name) : GetModuleHandleA(nullptr);
    if (!module) continue;
    void* previous = patchImport(module, "USER32.dll", "MessageBoxA", reinterpret_cast<void*>(&hookedMessageBoxA));
    if (previous && !g_messageBoxA) g_messageBoxA = reinterpret_cast<MessageBoxAFn>(previous);
    if (previous) ++patched;
  }
  if (!g_messageBoxA) g_messageBoxA = &MessageBoxA;
  SLOG("crash report: exceptions and message boxes are logged (%d module(s) hooked for MessageBoxA)", patched);
}

}  // namespace supreme::crash
