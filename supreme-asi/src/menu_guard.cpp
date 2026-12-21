// Instant play (-p / --play) skips the menus, so menu pages the normal flow would have loaded are
// missing when the game goes back to the menus: after a race, or on the second "restart race" from the
// pause menu. Main_Menu's UI_Menu::Change_Page looks the page up by name and uses the result without a
// check, so a missing page is a null pointer and the game dies in MSVCP60 (GitHub issue #48).
//
// This wraps the Menu::Change_Page / Load_Page / Discard_Page imports of Supreme.exe: every call is
// logged with its page name, and a Change_Page to a page that isn't loaded loads it first (with the
// game's own Load_Page). If it still isn't there, the change is skipped instead of crashing.
#include "menu_guard.hpp"

#include <windows.h>

#include <cstdint>
#include <cstring>

#include "iat.hpp"
#include "log.hpp"

namespace supreme::menu {
namespace {

constexpr const char* kMenuDll = "Main_Menu.dll";
constexpr const char* kChangePage =
    "?Change_Page@Menu@Main_Menu@Housemarque@@QAIXABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@@Z";
constexpr const char* kLoadPage =
    "?Load_Page@Menu@Main_Menu@Housemarque@@QAIXABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@@Z";
constexpr const char* kDiscardPage =
    "?Discard_Page@Menu@Main_Menu@Housemarque@@QAIXABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@@Z";
constexpr const char* kUiChangePage =
    "?Change_Page@UI_Menu@Main_Menu@Housemarque@@QAIXABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@@Z";

// Menu members are __fastcall ("QAI"): this in ecx, the std::string& in edx.
using PageFn = void(__fastcall*)(void* menu, const void* name);
using LookupFn = void*(__fastcall*)(void* pages, const void* name);

PageFn g_change = nullptr;
PageFn g_load = nullptr;
PageFn g_discard = nullptr;

// MSVCP60 std::string: allocator (padded to 4 bytes), then the char pointer.
const char* text(const void* name) {
  const char* p = name ? *reinterpret_cast<const char* const*>(static_cast<const uint8_t*>(name) + 4) : nullptr;
  return p ? p : "";
}

// What UI_Menu::Change_Page does first: Menu + 4 is the UI_Menu, UI_Menu + 0x10c its page list, and
// slot 0x40 of the list finds a page by name (null when it isn't loaded).
void* findPage(void* menu, const void* name) {
  auto* ui = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(menu) + 4);
  void* pages = ui ? *reinterpret_cast<void**>(ui + 0x10c) : nullptr;
  if (!pages) return nullptr;
  auto lookup = reinterpret_cast<LookupFn>((*reinterpret_cast<void***>(pages))[0x40 / 4]);
  return lookup(pages, name);
}

void __fastcall hookedChangePage(void* menu, const void* name) {
  if (findPage(menu, name)) {
    SLOG("menu: change to page \"%s\"", text(name));
    g_change(menu, name);
    return;
  }
  SLOG("menu: page \"%s\" is not loaded (instant play skips the menus), loading it first", text(name));
  g_load(menu, name);
  if (!findPage(menu, name)) {
    SLOG("menu: page \"%s\" still missing after Load_Page, not changing page", text(name));
    return;
  }
  g_change(menu, name);
}

void __fastcall hookedLoadPage(void* menu, const void* name) {
  SLOG("menu: load page \"%s\"", text(name));
  g_load(menu, name);
}

void __fastcall hookedDiscardPage(void* menu, const void* name) {
  SLOG("menu: discard page \"%s\"", text(name));
  g_discard(menu, name);
}

// findPage copies UI_Menu::Change_Page's own lookup, so check that code is the 1.035 Main_Menu.dll's:
// "mov esi, [ebx+10Ch]" at +0x1c and "call [eax+40h]" at +0x33.
bool lookupMatches(HMODULE mainMenu) {
  const auto* p = reinterpret_cast<const uint8_t*>(GetProcAddress(mainMenu, kUiChangePage));
  static const uint8_t pages[] = {0x8B, 0xB3, 0x0C, 0x01, 0x00, 0x00};
  static const uint8_t lookup[] = {0xFF, 0x50, 0x40};
  return p && memcmp(p + 0x1c, pages, sizeof pages) == 0 && memcmp(p + 0x33, lookup, sizeof lookup) == 0;
}

}  // namespace

void install() {
  HMODULE mainMenu = GetModuleHandleA(kMenuDll);
  if (!mainMenu) {
    SLOG("menu guard: Main_Menu.dll is not loaded, not installed");
    return;
  }
  if (!lookupMatches(mainMenu)) {
    SLOG("menu guard: Main_Menu.dll differs from the 1.035 one, not installed");
    return;
  }
  HMODULE exe = GetModuleHandleW(nullptr);
  g_load = reinterpret_cast<PageFn>(GetProcAddress(mainMenu, kLoadPage));
  if (!g_load) return;
  g_change = reinterpret_cast<PageFn>(patchImport(exe, kMenuDll, kChangePage, reinterpret_cast<void*>(&hookedChangePage)));
  if (!g_change) {
    SLOG("menu guard: Supreme.exe does not import Change_Page, not installed");
    return;
  }
  if (void* old = patchImport(exe, kMenuDll, kLoadPage, reinterpret_cast<void*>(&hookedLoadPage))) g_load = reinterpret_cast<PageFn>(old);
  g_discard = reinterpret_cast<PageFn>(patchImport(exe, kMenuDll, kDiscardPage, reinterpret_cast<void*>(&hookedDiscardPage)));
  if (!g_discard) SLOG("menu guard: Discard_Page import not found (only Change_Page is guarded)");
  SLOG("menu guard: Change_Page loads a missing page first instead of crashing (#48)");
}

}  // namespace supreme::menu
