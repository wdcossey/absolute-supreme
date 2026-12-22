#include "timer_fix.hpp"

#include <windows.h>
#include <intrin.h>

#include <atomic>
#include <cstring>

#include "log.hpp"

namespace supreme::timer {
namespace {

// srTimer::RDTSC(srQuadWord*), a static __stdcall member that sr.dll exports and the timers call through
// a pointer: push ebp / mov ebp,esp / push edx / push ecx / mov ecx,[ebp+8] / rdtsc / mov [ecx],eax /
// mov [ecx+4],edx. It keeps ecx and edx, so ours does too.
constexpr const char* kName = "?RDTSC@srTimer@@KGHPAVsrQuadWord@@@Z";
constexpr unsigned char kCode[] = {0x55, 0x8B, 0xEC, 0x52, 0x51, 0x8B, 0x4D, 0x08,
                                   0x0F, 0x31, 0x89, 0x01, 0x89, 0x51, 0x04};

std::atomic<uint64_t> g_highest{0};

void __cdecl read(uint64_t* out) { *out = neverBackwards(__rdtsc()); }

__declspec(naked) void replacement() {
  __asm {
    push ecx
    push edx
    push dword ptr [esp + 12]  // the argument: above edx, ecx and the return address
    call read
    add esp, 4
    pop edx
    pop ecx
    mov eax, 1
    ret 4
  }
}

}  // namespace

uint64_t neverBackwards(uint64_t now) {
  uint64_t highest = g_highest.load();
  while (now > highest) {
    if (g_highest.compare_exchange_weak(highest, now)) return now;
  }
  return highest;
}

void install() {
  HMODULE sr = GetModuleHandleA("sr.dll");
  auto* code = sr ? reinterpret_cast<unsigned char*>(GetProcAddress(sr, kName)) : nullptr;
  if (!code || memcmp(code, kCode, sizeof(kCode)) != 0) {
    SLOG("timer: sr.dll's clock is not the expected code; left as it is");
    return;
  }
  // jmp replacement, over the first four instructions (5 bytes)
  const auto rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&replacement) - reinterpret_cast<uintptr_t>(code + 5));
  DWORD oldProtect = 0;
  if (!VirtualProtect(code, 5, PAGE_EXECUTE_READWRITE, &oldProtect)) {
    SLOG("timer: VirtualProtect failed (%lu); sr.dll's clock left as it is", GetLastError());
    return;
  }
  code[0] = 0xE9;
  memcpy(code + 1, &rel, sizeof(rel));
  VirtualProtect(code, 5, oldProtect, &oldProtect);
  FlushInstructionCache(GetCurrentProcess(), code, 5);
}

}  // namespace supreme::timer
