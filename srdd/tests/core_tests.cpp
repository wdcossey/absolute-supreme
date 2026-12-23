// Unit tests for the core's API-independent parts: settings parsing and loading, the overlay font and
// layout. No GPU, no window. ctest runs it as srdd_core.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "backend.hpp"
#include "config.hpp"
#include "font8x8.hpp"
#include "fpu.hpp"
#include "overlay.hpp"
#include "png.hpp"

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
  check(d.antiAliasing == 8 && d.anisotropy == 16 && d.vsync == VSync::On && d.overlay == OverlayMode::Off && d.wireframe == WireMode::Off,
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
  check(d.fpu24 && apply(c, "FpuPrecision", "keep") && !c.fpu24 && apply(c, "FpuPrecision", "24") && c.fpu24 &&
            !apply(c, "FpuPrecision", "53") && c.fpu24,
        "FpuPrecision: default 24, keep, 53 refused");
  check(apply(c, "Wireframe", "1") && c.wireframe == WireMode::Wireframe && apply(c, "Wireframe", "Edges") &&
            c.wireframe == WireMode::Edges && apply(c, "Wireframe", "wireframe") && c.wireframe == WireMode::Wireframe &&
            apply(c, "Wireframe", "off") && c.wireframe == WireMode::Off && apply(c, "Wireframe", "0") && !apply(c, "Wireframe", "2"),
        "Wireframe 1 / edges / wireframe / off / 0, 2 refused");
  check(d.debugView == DebugView::Off && apply(c, "DebugView", "Mips") && c.debugView == DebugView::Mips &&
            apply(c, "DebugView", "overdraw") && c.debugView == DebugView::Overdraw && !apply(c, "DebugView", "1") &&
            apply(c, "DebugView", "0") && c.debugView == DebugView::Off,
        "DebugView: default off, mips, overdraw, 0; 1 refused");
  check(d.gamma == 1.0f && apply(c, "Gamma", "1.5 ; brighter") && c.gamma == 1.5f && !apply(c, "Gamma", "0") && !apply(c, "Gamma", "1,5") &&
            !apply(c, "Gamma", "") && !apply(c, "Gamma", "nan") && !apply(c, "Gamma", "3.5") && c.gamma == 1.5f,
        "Gamma: default 1, 1.5; 0, 1,5, empty, nan and 3.5 refused");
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
  check(loaded.antiAliasing == 4 && loaded.overlay == OverlayMode::Stats && loaded.wireframe == WireMode::Wireframe && loaded.vsync == VSync::On &&
            loaded.anisotropy == 16 && warned && messages.size() == 4,
        "Supreme.ini [Renderer]: set keys apply, a bad VSync warns and keeps the default, missing keys keep theirs");
  SetEnvironmentVariableA("SRDD_ANTIALIASING", "2");
  SetEnvironmentVariableA("SRDD_OVERLAY", "nonsense");
  RendererConfig env;
  messages.clear();
  loadConfigFrom(env, path, true, messages);
  check(env.antiAliasing == 2 && env.overlay == OverlayMode::Stats && env.wireframe == WireMode::Wireframe,
        "SRDD_ANTIALIASING overrides the ini; a bad SRDD_OVERLAY is refused and the ini's value stays");
  SetEnvironmentVariableA("SRDD_ANTIALIASING", nullptr);
  SetEnvironmentVariableA("SRDD_OVERLAY", nullptr);
  RendererConfig none;
  messages.clear();
  loadConfigFrom(none, L"Z:\\no\\such\\Supreme.ini", true, messages);
  check(messages.empty() && none.antiAliasing == 8, "no ini and no environment: the defaults, nothing logged");
  DeleteFileW(path);
}

// The x87 guard (#56): a change made inside its scope is undone and counted; precision 24 as D3D7.
void fpuTests() {
  using namespace srdd;
  unsigned int x87 = 0;
  const unsigned int original = fpu::controlWord();
  __control87_2(_PC_53 | _RC_NEAR, _MCW_PC | _MCW_RC, &x87, nullptr);
  const unsigned long before = fpu::restoredCount();
  {
    fpu::Guard guard;
    __control87_2(_RC_DOWN, _MCW_RC, &x87, nullptr);  // what the driver left behind under Wine
  }
  check((fpu::controlWord() & _MCW_RC) == _RC_NEAR && fpu::restoredCount() == before + 1 &&
            (fpu::lastChanged() & _MCW_RC) == _RC_DOWN,
        "Guard: round-down set inside is put back to nearest and counted");
  {
    fpu::Guard guard;  // nothing changes: nothing to count
  }
  check(fpu::restoredCount() == before + 1, "Guard: an unchanged control word is left alone");
  fpu::setPrecision24();
  check((fpu::controlWord() & (_MCW_PC | _MCW_RC)) == (_PC_24 | _RC_NEAR), "setPrecision24: 24-bit, rounding unchanged");
  check(strcmp(fpu::describe(fpu::controlWord()), "24-bit precision, round nearest") == 0,
        "describe: \"24-bit precision, round nearest\"");
  __control87_2(original, _MCW_PC | _MCW_RC, &x87, nullptr);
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
  std::vector<OverlayVertex> named;
  stats.renderer = "Vulkan";
  overlay.build(OverlayMode::Fps, stats, 1920, 1080, named);
  check(named.size() == fps.size() + 6 * 6, "the renderer's name is on the fps line: six more glyphs");
  check(maxX < 960 && maxY < 540 && bigX > maxX * 1.9f, "the stats panel stays in the top-left quarter at 1080p and doubles at 2160p");
}

uint32_t be32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 | static_cast<uint32_t>(p[2]) << 8 | p[3];
}

// Reads back what encodePng wrote: chunk CRCs, the header, the stored deflate blocks and Adler-32.
bool decodeStoredPng(const std::vector<uint8_t>& png, uint32_t& width, uint32_t& height, std::vector<uint8_t>& raw, int& blocks) {
  static const uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  if (png.size() < 8 || memcmp(png.data(), kSignature, 8) != 0) return false;
  std::vector<uint8_t> z;
  bool header = false, end = false;
  for (size_t p = 8; p + 12 <= png.size() && !end;) {
    const uint32_t size = be32(&png[p]);
    if (p + 12 + size > png.size()) return false;
    const uint8_t* type = &png[p + 4];
    if (srdd::crc32(type, size + 4) != be32(&png[p + 8 + size])) return false;
    if (memcmp(type, "IHDR", 4) == 0) {
      width = be32(type + 4);
      height = be32(type + 8);
      header = type[12] == 8 && type[13] == 2;
    } else if (memcmp(type, "IDAT", 4) == 0) {
      z.insert(z.end(), type + 4, type + 4 + size);
    } else if (memcmp(type, "IEND", 4) == 0) {
      end = true;
    }
    p += 12 + size;
  }
  if (!header || !end || z.size() < 6 || z[0] != 0x78 || (z[0] * 256 + z[1]) % 31 != 0) return false;
  raw.clear();
  blocks = 0;
  size_t p = 2;
  for (bool last = false; !last;) {
    if (p + 5 > z.size() || (z[p] & 6) != 0) return false;  // stored blocks only
    last = z[p] & 1;
    const uint32_t n = z[p + 1] | z[p + 2] << 8, check = z[p + 3] | z[p + 4] << 8;
    if ((n ^ 0xffff) != check || p + 5 + n > z.size()) return false;
    raw.insert(raw.end(), z.begin() + static_cast<ptrdiff_t>(p + 5), z.begin() + static_cast<ptrdiff_t>(p + 5 + n));
    p += 5 + n;
    ++blocks;
  }
  return p + 4 == z.size() && be32(&z[p]) == srdd::adler32(raw.data(), raw.size());
}

void pngTests() {
  printf("png\n");
  const uint8_t digits[] = "123456789";
  const uint8_t wiki[] = "Wikipedia";
  check(srdd::crc32(digits, 9) == 0xcbf43926u && srdd::adler32(wiki, 9) == 0x11e60398u, "CRC-32 and Adler-32 check values");
  const uint32_t small[6] = {0xff0000ffu, 0xff00ff00u, 0xffff0000u, 0x00ffffffu, 0xff000000u, 0xff804020u};
  std::vector<uint8_t> png, raw;
  srdd::encodePng(small, 3, 2, png);
  uint32_t w = 0, h = 0;
  int blocks = 0;
  const bool ok = decodeStoredPng(png, w, h, raw, blocks);
  const uint8_t expected[] = {0, 255, 0, 0, 0, 255, 0, 0, 0, 255, 0, 255, 255, 255, 0, 0, 0, 0x20, 0x40, 0x80};
  check(ok && w == 3 && h == 2 && raw.size() == sizeof(expected) && memcmp(raw.data(), expected, sizeof(expected)) == 0,
        "a 3x2 image: chunks, CRCs, header, rows with filter 0 and RGB (alpha dropped), Adler-32");
  std::vector<uint32_t> big(300 * 200);
  for (size_t i = 0; i < big.size(); ++i) big[i] = static_cast<uint32_t>(i * 2654435761u);
  srdd::encodePng(big.data(), 300, 200, png);
  const bool bigOk = decodeStoredPng(png, w, h, raw, blocks);
  bool same = bigOk && raw.size() == 200 * (1 + 300 * 3);
  for (size_t y = 0; same && y < 200; ++y) {
    for (size_t x = 0; x < 300 && same; ++x) {
      const uint32_t p = big[y * 300 + x];
      const uint8_t* q = &raw[y * 901 + 1 + x * 3];
      same = q[0] == (p & 0xff) && q[1] == (p >> 8 & 0xff) && q[2] == (p >> 16 & 0xff);
    }
  }
  check(same && blocks == 3, "a 300x200 image over several stored blocks round-trips");
}

}  // namespace

int main() {
  configTests();
  fpuTests();
  overlayTests();
  pngTests();
  printf("%d passed, %d failed\n", g_passed, g_failed);
  return g_failed ? 1 : 0;
}
