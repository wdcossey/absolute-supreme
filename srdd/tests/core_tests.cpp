// Unit tests for the core's API-independent parts: settings parsing and loading, the overlay font and
// layout. No GPU, no window. ctest runs it as srdd_core.
#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

#include "backend.hpp"
#include "config.hpp"
#include "font8x8.hpp"
#include "overlay.hpp"

namespace srdd {
const BackendInfo kBackendInfo = {"CoreTests", "none", 0, "0"};  // the log's name (srDD_CoreTests.log)
}

namespace {

int g_passed = 0, g_failed = 0;

void check(bool ok, const char* what) {
  printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
  ++(ok ? g_passed : g_failed);
}

bool apply(srdd::RendererConfig& c, const char* key, const char* value) {
  std::string error;
  return srdd::applyConfigValue(c, key, value, error);
}

void configTests() {
  using namespace srdd;
  printf("settings\n");
  RendererConfig d;
  check(d.antiAliasing == 8 && d.anisotropy == 16 && d.vsync == VSync::On && d.overlay == OverlayMode::Off && !d.wireframe,
        "defaults: AntiAliasing 8, AnisotropicFiltering 16, VSync on, Overlay off, Wireframe 0");
  RendererConfig c;
  check(apply(c, "AntiAliasing", "4") && c.antiAliasing == 4, "AntiAliasing 4");
  check(apply(c, "  antialiasing ", " 2 ; two samples") && c.antiAliasing == 2, "keys are case-insensitive, spaces and ; comments ignored");
  check(apply(c, "AntiAliasing", "off") && c.antiAliasing == 0 && apply(c, "AntiAliasing", "1") && c.antiAliasing == 0,
        "AntiAliasing off and 1 mean no MSAA");
  check(!apply(c, "AntiAliasing", "3") && !apply(c, "AntiAliasing", "8x") && !apply(c, "AntiAliasing", "") &&
            !apply(c, "AntiAliasing", "-2") && !apply(c, "AntiAliasing", "99999999999") && c.antiAliasing == 0,
        "AntiAliasing 3, 8x, empty, -2 and a huge number are refused and change nothing");
  check(apply(c, "AnisotropicFiltering", "16") && c.anisotropy == 16 && apply(c, "AnisotropicFiltering", "1") && c.anisotropy == 0,
        "AnisotropicFiltering 16, and 1 means off");
  check(!apply(c, "AnisotropicFiltering", "17") && !apply(c, "AnisotropicFiltering", "high") && c.anisotropy == 0,
        "AnisotropicFiltering 17 and high are refused");
  check(apply(c, "VSync", "MAILBOX") && c.vsync == VSync::Mailbox && apply(c, "VSync", "0") && c.vsync == VSync::Off &&
            apply(c, "VSync", "game") && c.vsync == VSync::Game && apply(c, "VSync", "on") && c.vsync == VSync::On,
        "VSync mailbox / 0 / game / on");
  check(!apply(c, "VSync", "adaptive") && c.vsync == VSync::On, "VSync adaptive is refused");
  check(apply(c, "Overlay", "stats") && c.overlay == OverlayMode::Stats && apply(c, "Overlay", "1") && c.overlay == OverlayMode::Fps &&
            apply(c, "Overlay", "graph") && c.overlay == OverlayMode::Graph,
        "Overlay stats / 1 (fps) / graph");
  check(!apply(c, "Overlay", "all") && c.overlay == OverlayMode::Graph, "Overlay all is refused");
  check(d.hotkeys && apply(c, "Hotkeys", "off") && !c.hotkeys && !apply(c, "Hotkeys", "F9"), "Hotkeys: default 1, off, F9 refused");
  check(d.foreground && apply(c, "Foreground", "0") && !c.foreground && !apply(c, "Foreground", "maybe"), "Foreground: default 1, 0, maybe refused");
  check(apply(c, "Wireframe", "1") && c.wireframe && apply(c, "Wireframe", "off") && !c.wireframe && !apply(c, "Wireframe", "2"),
        "Wireframe 1 / off, 2 refused");
  std::string error;
  check(!applyConfigValue(c, "Brightness", "5", error) && error.find("Brightness") != std::string::npos,
        "an unknown key is refused and named");

  // Loading: an ini file, then the environment on top.
  wchar_t dir[MAX_PATH] = {}, path[MAX_PATH] = {};
  GetTempPathW(MAX_PATH, dir);
  swprintf_s(path, L"%ssrdd_core_tests_%lu.ini", dir, GetCurrentProcessId());
  const char ini[] =
      "[Display]\r\nRenderer = Vulkan\r\n"
      "[Renderer]\r\nAntiAliasing = 4 ; comment\r\nVSync = bogus\r\nOverlay = stats\r\nWireframe = 1\r\n";
  HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  DWORD written = 0;
  WriteFile(f, ini, sizeof(ini) - 1, &written, nullptr);
  CloseHandle(f);
  RendererConfig loaded;
  std::vector<std::string> messages;
  loadConfigFrom(loaded, path, false, messages);
  bool warned = false;
  for (const std::string& m : messages) warned |= m.find("WARNING: VSync") == 0;
  check(loaded.antiAliasing == 4 && loaded.overlay == OverlayMode::Stats && loaded.wireframe && loaded.vsync == VSync::On &&
            loaded.anisotropy == 16 && warned && messages.size() == 4,
        "Supreme.ini [Renderer]: set keys apply, a bad VSync warns and keeps the default, missing keys keep theirs");
  SetEnvironmentVariableA("SRDD_ANTIALIASING", "2");
  SetEnvironmentVariableA("SRDD_OVERLAY", "nonsense");
  RendererConfig env;
  messages.clear();
  loadConfigFrom(env, path, true, messages);
  check(env.antiAliasing == 2 && env.overlay == OverlayMode::Stats && env.wireframe,
        "SRDD_ANTIALIASING overrides the ini; a bad SRDD_OVERLAY is refused and the ini's value stays");
  SetEnvironmentVariableA("SRDD_ANTIALIASING", nullptr);
  SetEnvironmentVariableA("SRDD_OVERLAY", nullptr);
  RendererConfig none;
  messages.clear();
  loadConfigFrom(none, L"Z:\\no\\such\\Supreme.ini", true, messages);
  check(messages.empty() && none.antiAliasing == 8, "no ini and no environment: the defaults, nothing logged");
  DeleteFileW(path);
}

void overlayTests() {
  using namespace srdd;
  printf("overlay\n");
  std::vector<uint32_t> atlas;
  overlayAtlas(atlas);
  // 'A' row 0 is 0x0c: pixels 2 and 3 set (LSB = leftmost).
  const uint32_t g = 'A' - kFontFirst, x0 = (g % 16) * 8, y0 = (g / 16) * 8;
  check(atlas.size() == kAtlasWidth * kAtlasHeight && atlas[y0 * kAtlasWidth + x0 + 2] == 0xffffffffu &&
            atlas[y0 * kAtlasWidth + x0 + 1] == 0x00ffffffu,
        "font atlas: 'A' in its cell, glyph in alpha");
  const uint32_t s = kFontSolid - kFontFirst;
  bool solid = true;
  for (uint32_t y = 0; y < 8; ++y) {
    for (uint32_t x = 0; x < 8; ++x) solid &= atlas[((s / 16) * 8 + y) * kAtlasWidth + (s % 16) * 8 + x] == 0xffffffffu;
  }
  check(solid, "font atlas: glyph 127 is solid");
  check(Overlay::scaleFor(480) == 1 && Overlay::scaleFor(1080) == 2 && Overlay::scaleFor(2160) == 4, "scale 1 at 480p, 2 at 1080p, 4 at 2160p");
  Overlay overlay;
  overlay.frame();
  Sleep(5);
  overlay.frame();
  OverlayStats stats;
  stats.present = "fifo";
  std::vector<OverlayVertex> off, fps, all, big;
  overlay.build(OverlayMode::Off, stats, 1920, 1080, off);
  overlay.build(OverlayMode::Fps, stats, 1920, 1080, fps);
  overlay.build(OverlayMode::Stats, stats, 1920, 1080, all);
  overlay.build(OverlayMode::Stats, stats, 3840, 2160, big);
  float maxX = 0, maxY = 0, bigX = 0;
  for (const OverlayVertex& v : all) maxX = std::max(maxX, v.x), maxY = std::max(maxY, v.y);
  for (const OverlayVertex& v : big) bigX = std::max(bigX, v.x);
  check(off.empty() && !fps.empty() && all.size() > fps.size() && fps.size() % 3 == 0, "off draws nothing; stats draws more than fps");
  check(maxX < 960 && maxY < 540 && bigX > maxX * 1.9f, "the stats panel stays in the top-left quarter at 1080p and doubles at 2160p");
}

}  // namespace

int main() {
  configTests();
  overlayTests();
  printf("%d passed, %d failed\n", g_passed, g_failed);
  return g_failed ? 1 : 0;
}
