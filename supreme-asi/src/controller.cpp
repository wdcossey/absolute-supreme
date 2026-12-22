#include "controller.hpp"

#include <windows.h>
#include <mmsystem.h>

#include <atomic>
#include <cmath>
#include <cstring>

#include "iat.hpp"
#include "log.hpp"

#pragma comment(lib, "winmm.lib")

namespace supreme::controller {
namespace {

// --- Supreme.exe (1.035) layout, from the disassembly -------------------------------
// Structure::Joystick_Input vtable at 0x46d864; slot 1 = Update() at 0x40e9c0.
constexpr uintptr_t kVtable = 0x46d864;
constexpr uintptr_t kUpdate = 0x40e9c0;
constexpr unsigned char kUpdatePrologue[] = {0x83, 0xEC, 0x08, 0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x1C};

// Joystick_Input fields (shared with the keyboard reader, Input_Keyboard):
//   +0x04/+0x05 tuck   +0x06 Shift (sharper turns; body position in the air)   +0x07 Alt (trick)
//   +0x08 Ctrl (jump: charges while held, jumps on release)
//   +0x0c steering   +0x1c -> device table   +0x28/+0x2c stick x/y (scaled, clamped)
// Device table: +0x08 X axis, +0x0c Y axis, +0x10.. ten button slots (DirectInput order).
// Axis::Pos() is vtable +0x1c (float, -1..1, Y up = +), Button::Down() is vtable +0x14.
constexpr int kButtonSlots = 10;

using UpdateFn = void(__fastcall*)(void* self);
using DownFn = bool(__fastcall*)(void* button);
using PosFn = float(__fastcall*)(void* axis);

UpdateFn g_original = nullptr;
Options g_options;
std::atomic<DWORD> g_lastRaceTick{0};

struct DeviceTable {
  void* unknown[2];
  void* xAxis;
  void* yAxis;
  void* buttons[kButtonSlots];
};

template <typename Fn>
Fn virtualAt(void* object, size_t offset) {
  return *reinterpret_cast<Fn*>(*reinterpret_cast<char**>(object) + offset);
}

bool isDown(void* button) { return button && virtualAt<DownFn>(button, 0x14)(button); }
float position(void* axis) { return axis ? virtualAt<PosFn>(axis, 0x1c)(axis) : 0.0f; }

void* slot(const DeviceTable& table, int number) {
  return number >= 1 && number <= kButtonSlots ? table.buttons[number - 1] : nullptr;
}

// --- winmm: the D-pad (the game never reads the hat) ------------------------------
struct Pad {
  bool ok = false;
  DWORD buttons = 0;
  int dx = 0, dy = 0;  // D-pad, y up = +1
};

UINT g_joyId = UINT_MAX;

Pad readPad() {
  Pad pad;
  for (int attempt = 0; attempt < 2; ++attempt) {
    if (g_joyId == UINT_MAX) {
      for (UINT id = 0; id < 16 && g_joyId == UINT_MAX; ++id) {
        JOYINFOEX probe = {static_cast<DWORD>(sizeof(probe)), JOY_RETURNALL};
        if (joyGetPosEx(id, &probe) == JOYERR_NOERROR) g_joyId = id;
      }
      if (g_joyId == UINT_MAX) return pad;
    }
    JOYINFOEX info = {static_cast<DWORD>(sizeof(info)), JOY_RETURNALL};
    if (joyGetPosEx(g_joyId, &info) != JOYERR_NOERROR) {
      g_joyId = UINT_MAX;  // unplugged / renumbered: rescan once
      continue;
    }
    pad.ok = true;
    pad.buttons = info.dwButtons;
    if (info.dwPOV != JOY_POVCENTERED && info.dwPOV <= 36000) {
      const double radians = info.dwPOV / 100.0 * 3.14159265358979 / 180.0;
      const double s = std::sin(radians), c = std::cos(radians);
      pad.dx = s > 0.38 ? 1 : (s < -0.38 ? -1 : 0);
      pad.dy = c > 0.38 ? 1 : (c < -0.38 ? -1 : 0);
    }
    return pad;
  }
  return pad;
}

// --- the race-time reader -------------------------------------------------------------
void __fastcall updateHook(void* self) {
  g_lastRaceTick = GetTickCount();  // the menus' key emulation stays quiet while a race is running
  if (!g_options.race) {
    g_original(self);  // original two-button reader
    return;
  }
  char* fields = static_cast<char*>(self);
  auto* table = *reinterpret_cast<DeviceTable**>(fields + 0x1c);

  // The original reads slot 1 as Ctrl (jump) and slot 2 as Shift and Alt together; point those
  // slots at the configured buttons for the duration of the call.
  void* const saved0 = table->buttons[0];
  void* const saved1 = table->buttons[1];
  void* const all[kButtonSlots] = {table->buttons[0], table->buttons[1], table->buttons[2], table->buttons[3],
                                   table->buttons[4], table->buttons[5], table->buttons[6], table->buttons[7],
                                   table->buttons[8], table->buttons[9]};
  auto pick = [&](int number, void* fallback) {
    void* b = number >= 1 && number <= kButtonSlots ? all[number - 1] : nullptr;
    return b ? b : fallback;
  };
  table->buttons[0] = pick(g_options.boost, saved0);
  table->buttons[1] = pick(g_options.jump, saved1);
  g_original(self);
  table->buttons[0] = saved0;
  table->buttons[1] = saved1;

  // The original copies button 2 (Shift) into Alt (trick); optionally keep that, and add a trick-only button.
  const bool shiftDown = fields[0x06] != 0;
  const bool trickDown = isDown(slot(*table, g_options.trick));
  fields[0x07] = (trickDown || (g_options.jumpTricks && shiftDown)) ? 1 : 0;


  if (!g_options.dpad) return;
  const Pad pad = readPad();
  if (!pad.ok || (pad.dx == 0 && pad.dy == 0)) return;

  // Re-run the original stick maths with the D-pad standing in for any centred axis.
  float x = position(table->xAxis);
  float y = position(table->yAxis);
  if (pad.dx) x = static_cast<float>(pad.dx);
  if (pad.dy) y = static_cast<float>(pad.dy);
  auto clamp1 = [](float v) { return v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v); };
  *reinterpret_cast<float*>(fields + 0x28) = clamp1(x * 1.25f);
  *reinterpret_cast<float*>(fields + 0x2c) = clamp1(y * 1.25f);
  float steer;
  if (fields[0x08]) {  // jump charging (Ctrl): only the last 20% of the stick turns
    const float sign = x > 0.0f ? 1.0f : -1.0f;
    const float over = std::fabs(x) - 0.8f;
    steer = over < 0.0f ? 0.0f : over * 1.1f * sign;
  } else {
    float back = -y;
    back = back > 1.0f ? 1.0f : (back < 0.0f ? 0.0f : back);
    steer = (back + 1.0f) * 0.5f * x;
  }
  *reinterpret_cast<float*>(fields + 0x0c) = steer;
  fields[0x04] = fields[0x05] = y > 0.2f ? 1 : 0;
}

// --- menus: pad -> keys -----------------------------------------------------------------
bool gameHasFocus() {
  DWORD pid = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &pid);
  return pid == GetCurrentProcessId();
}

void sendKey(WORD vk, bool down) {
  INPUT input = {};
  input.type = INPUT_KEYBOARD;
  input.ki.wVk = vk;
  input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
  input.ki.dwFlags = KEYEVENTF_SCANCODE | (down ? 0 : KEYEVENTF_KEYUP);
  if (vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT) input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
  SendInput(1, &input, sizeof(input));
}

// Holds a key down for as long as the button is held: the race reads some keys (the camera
// F1 / F2) by polling their state each frame, so an instant tap can fall between two polls.
struct KeyHold {
  WORD vk;
  bool held = false;
  void update(bool pressed) {
    if (pressed != held) sendKey(vk, pressed);
    held = pressed;
  }
};

struct KeyRepeat {
  WORD vk;
  bool held = false;
  DWORD next = 0;
  void update(bool pressed, bool repeat, DWORD now) {
    if (pressed && !held) {
      sendKey(vk, true);
      sendKey(vk, false);
      next = now + 400;
    } else if (pressed && repeat && now >= next) {
      sendKey(vk, true);
      sendKey(vk, false);
      next = now + 120;
    }
    held = pressed;
  }
};

// --- the game's second pad reader -------------------------------------------------------
// Besides DirectInput (races), the game's Win32 input driver (HMG_Cetsup_Win32.dll,
// Win32_Driver::Poll_Controllers) reads the pad through winmm joyGetPosEx every frame and sends an
// axis event whenever an axis moves by more than 0.01 (0.5 % of its travel); it polls winmm ids 0
// and 1 both. With it seeing the pad, the menus drop most of the arrow keys sent for the pad (owner
// tested; which part of it does that is not traced: the axis events, or joyGetPosEx itself, slow
// for a missing id and called here from two threads). [Controller] GameWinmmPad = 0 (default) tells
// that reader the pad is unplugged. Races read the pad through DirectInput, and readPad() above calls winmm
// directly, so neither is affected.
MMRESULT WINAPI unpluggedJoyGetPosEx(UINT, LPJOYINFOEX) { return JOYERR_UNPLUGGED; }

void hideWinmmPadFromGame() {
  for (int attempt = 0; attempt < 200; ++attempt) {  // Supreme.exe imports it, so it is there almost at once
    if (HMODULE win32Driver = GetModuleHandleA("HMG_Cetsup_Win32.dll")) {
      const void* old = patchImport(win32Driver, "WINMM.dll", "joyGetPosEx", reinterpret_cast<void*>(&unpluggedJoyGetPosEx));
      SLOG("controller: the game's winmm pad reader (HMG_Cetsup_Win32) %s",
           old ? "sees no pad (GameWinmmPad = 0)" : "was not hooked: joyGetPosEx import not found");
      return;
    }
    Sleep(50);
  }
  SLOG("controller: HMG_Cetsup_Win32.dll not loaded; GameWinmmPad = 0 not applied");
}

DWORD WINAPI menuThread(void*) {
  if (!g_options.gameWinmmPad) hideWinmmPadFromGame();
  KeyRepeat up{VK_UP}, down{VK_DOWN}, left{VK_LEFT}, right{VK_RIGHT}, enter{VK_RETURN}, back{VK_ESCAPE},
      menu{VK_ESCAPE};
  KeyHold cameraF1{VK_F1}, cameraF2{VK_F2};
  for (;;) {
    Sleep(16);
    const DWORD now = GetTickCount();
    const bool inRace = now - g_lastRaceTick.load() < 250;
    Pad pad;
    if (gameHasFocus()) pad = readPad();
    auto button = [&](int number) { return pad.ok && number >= 1 && number <= 32 && (pad.buttons >> (number - 1)) & 1; };

    // Options -> Esc everywhere: pause in a race, back in the menus.
    menu.update(button(g_options.menu), false, now);
    static bool loggedRace = false;
    if (inRace != loggedRace) {
      SLOG("controller: race %s", inRace ? "detected" : "ended");
      loggedRace = inRace;
    }
    // Race camera keys (the game's own F1 / F2), only while racing.
    const bool f1 = button(g_options.cameraF1), f2 = button(g_options.cameraF2);
    static bool prevF1 = false, prevF2 = false;
    if ((f1 && !prevF1) || (f2 && !prevF2)) SLOG("controller: camera button %s (in race: %d)", f1 ? "F1" : "F2", inRace);
    prevF1 = f1;
    prevF2 = f2;
    cameraF1.update(inRace && f1);
    cameraF2.update(inRace && f2);
    if (!g_options.menus || inRace) {
      up.held = down.held = left.held = right.held = enter.held = back.held = true;  // no presses on return
      continue;
    }
    JOYINFOEX axes = {static_cast<DWORD>(sizeof(axes)), JOY_RETURNX | JOY_RETURNY};
    int sx = 0, sy = 0;
    if (pad.ok && joyGetPosEx(g_joyId, &axes) == JOYERR_NOERROR) {
      sx = axes.dwXpos < 16384 ? -1 : (axes.dwXpos > 49152 ? 1 : 0);
      sy = axes.dwYpos < 16384 ? 1 : (axes.dwYpos > 49152 ? -1 : 0);
    }
    up.update(pad.dy > 0 || sy > 0, true, now);
    down.update(pad.dy < 0 || sy < 0, true, now);
    left.update(pad.dx < 0 || sx < 0, true, now);
    right.update(pad.dx > 0 || sx > 0, true, now);
    enter.update(button(g_options.jump), false, now);
    back.update(button(g_options.trick), false, now);
  }
}

}  // namespace

void install(const Options& options) {
  if (!options.enabled) {
    SLOG("controller: off (original two-button pad reader)");
    return;
  }
  auto* vtable = reinterpret_cast<uintptr_t*>(kVtable);
  if (IsBadReadPtr(vtable + 1, sizeof(uintptr_t)) || vtable[1] != kUpdate ||
      memcmp(reinterpret_cast<void*>(kUpdate), kUpdatePrologue, sizeof(kUpdatePrologue)) != 0) {
    SLOG("controller: Supreme.exe is not the expected 1.035 build; pad remapping disabled");
    return;
  }
  g_options = options;
  g_original = reinterpret_cast<UpdateFn>(kUpdate);
  DWORD oldProtect = 0;
  VirtualProtect(vtable + 1, sizeof(uintptr_t), PAGE_READWRITE, &oldProtect);
  vtable[1] = reinterpret_cast<uintptr_t>(&updateHook);
  VirtualProtect(vtable + 1, sizeof(uintptr_t), oldProtect, &oldProtect);

  if (HANDLE thread = CreateThread(nullptr, 0, menuThread, nullptr, 0, nullptr)) CloseHandle(thread);
  SLOG("controller: cameras F1=%d F2=%d; menus=%d (jump=%d back=%d menu=%d), race remap=%d (trick=%d jumpTricks=%d boost=%d dpad=%d)",
       options.cameraF1, options.cameraF2, options.menus, options.jump, options.trick, options.menu, options.race, options.trick, options.jumpTricks,
       options.boost, options.dpad);
}

}  // namespace supreme::controller
