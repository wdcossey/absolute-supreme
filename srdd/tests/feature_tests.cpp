// Feature tests (#41): the renderer settings, checked by reading pixels back like the render tests.
// Each setting is changed through srDDSetOption (as Supreme.ini or a hotkey would) and put back.
#include <cstdlib>
#include <string>
#include <vector>

#include "harness.hpp"
#include "painter.hpp"

namespace harness {
namespace {

// sr.dll's way to apply a frame buffer setting: closeWindow, openWindow.
bool reopen(Device* device, const OpenInfo& open) {
  device->closeWindow();
  OpenResult result = {};
  return device->openWindow(&open, &result) == kOk;
}

// Pixels on rows y0..y1 (step) whose red channel is neither black nor full: partly covered edge pixels.
int partialPixels(Painter& p, K y0, K y1, K step, int* rowsWithPartial) {
  std::vector<K> row(p.width());
  int partial = 0, rows = 0;
  for (K y = y0; y <= y1; y += step) {
    const BufferCommand read = {0, 2, row.data(), 0, y, p.width()};
    if (p.device()->bufferOp(&read) != kOk) return -1;
    int here = 0;
    for (K px : row) {
      const int r = static_cast<int>(px & 0xff);
      if (r > 8 && r < 247) ++here;
    }
    partial += here;
    rows += here > 0;
  }
  if (rowsWithPartial) *rowsWithPartial = rows;
  return partial;
}

// A white triangle with a long diagonal edge on black.
void diagonal(Painter& p) {
  const float white[4] = {1, 1, 1, 1};
  p.begin(0, 0, 0);
  Mesh m;
  m.add(-0.9f, -0.9f, 0, white);
  m.add(0.9f, 0.7f, 0, white);
  m.add(0.9f, -0.9f, 0, white);
  p.draw(m, {0, 1, 2});
}

void msaaTests(Device* device, const OpenInfo& open, HWND hwnd) {
  Painter p(device, open, hwnd);
  // Off: every pixel is either inside or outside.
  const bool offSet = setOption("AntiAliasing", "0") && reopen(device, open);
  const std::string offSamples = query("samples");
  diagonal(p);
  int rowsOff = 0;
  const int off = partialPixels(p, 60, 420, 12, &rowsOff);
  p.end();
  check(offSet && offSamples == "1" && off == 0, "AntiAliasing 0: %s sample(s), no partly covered pixels on a diagonal edge (%d)",
        offSamples.c_str(), off);

  // 8x (the default): the edge pixels get in-between values, on every row the edge crosses.
  const bool onSet = setOption("AntiAliasing", "8") && reopen(device, open);
  const std::string onSamples = query("samples");
  diagonal(p);
  int rowsOn = 0;
  const int on = partialPixels(p, 60, 420, 12, &rowsOn);
  const K inside = p.pixel(560, 380), outside = p.pixel(80, 100);
  const float z = p.depth(560, 380);
  p.end();
  check(onSet && atoi(onSamples.c_str()) >= 2 && on > 0 && rowsOn >= 25,
        "AntiAliasing 8: %s samples (sample count mask %s), %d partly covered edge pixels on %d of 31 rows", onSamples.c_str(),
        query("sampleCounts").c_str(), on, rowsOn);
  check(matches(inside, {255, 255, 255}) && matches(outside, {0, 0, 0}),
        "MSAA: bufferOp reads the resolved image (inside %s, outside %s)", hex(inside), hex(outside));
  if (query("depthReadback") == "none") {
    note("SKIP: this back end cannot read multisampled depth (the game only reads colour); it reports %.4f", z);
  } else {
    check(std::fabs(z - 0.5f) < 0.002f, "MSAA: depth reads still work (sample 0, %s): %.4f", query("depthReadback").c_str(), z);
  }

  // Bad values are refused and change nothing.
  const bool refused = !setOption("AntiAliasing", "3") && !setOption("AntiAliasing", "lots") && !setOption("NoSuchKey", "1");
  check(refused && query("samples") == onSamples, "AntiAliasing 3 / lots and an unknown key are refused");
}

// A floor receding to the horizon with vertical stripes (they vary along u only): far away v changes fast
// and u slowly, so an isotropic filter picks a coarse mip level where the stripes are grey; anisotropic
// filtering keeps them. Returns the contrast (max - min red) along row y.
int stripeContrast(Painter& p, Texture& t, K y) {
  p.begin(0, 0, 0);
  p.device()->bindTexture(0, &t);
  p.shader((shaderWord(kDepthAlways, false, true, 1, 0) & ~(3u << 10)) | 1u << 15);  // env 0: texture colour
  // Positions in clip space (identity projection): the far edge has w = 40, so the floor is perspective.
  std::vector<float> position = {-1, -1, 0, 1, -40, 40 * 0.8f, 0, 40, 40, 40 * 0.8f, 0, 40, 1, -1, 0, 1};
  std::vector<float> colour(16, 1.0f);
  std::vector<float> uv = {0, 0, 0, 64, 4, 64, 4, 0};
  VertexArrayInfo info = {};
  info.mask = 1 | 2 | 16;
  info.vertexCount = 4;
  info.clip = 0x3f;
  info.components[0] = 4, info.type[0] = 1, info.stride[0] = 16, info.data[0] = position.data();
  info.components[1] = 4, info.type[1] = 1, info.stride[1] = 16, info.data[1] = colour.data();
  info.components[4] = 2, info.type[4] = 1, info.stride[4] = 8, info.data[4] = uv.data();
  const unsigned long indices[6] = {0, 1, 2, 0, 2, 3};
  p.device()->setVertexArrayInfo(&info);
  p.device()->drawElements(5, 6, 2, indices);
  std::vector<K> row(p.width());
  const BufferCommand read = {0, 2, row.data(), 0, y, p.width()};
  int lo = 255, hi = 0;
  if (p.device()->bufferOp(&read) == kOk) {
    for (K x = p.width() / 4; x < p.width() * 3 / 4; ++x) {
      const int r = static_cast<int>(row[x] & 0xff);
      lo = std::min(lo, r);
      hi = std::max(hi, r);
    }
  }
  p.device()->bindTexture(0, nullptr);
  p.end();
  return hi - lo;
}

void anisotropyTests(Device* device, const OpenInfo& open, HWND hwnd) {
  Painter p(device, open, hwnd);
  // 64x64 with 2-texel black/white stripes along u, and its mip chain (box filtered, as sr.dll builds it).
  std::vector<std::vector<K>> levels;
  for (K size = 64; size >= 1; size /= 2) {
    std::vector<K> level(size * size);
    for (K y = 0; y < size; ++y) {
      for (K x = 0; x < size; ++x) {
        K v;
        if (size == 64) {
          v = (x / 2) % 2 ? 255 : 0;
        } else {
          const std::vector<K>& up = levels.back();
          const K w = size * 2;
          v = ((up[(2 * y) * w + 2 * x] & 0xff) + (up[(2 * y) * w + 2 * x + 1] & 0xff) + (up[(2 * y + 1) * w + 2 * x] & 0xff) +
               (up[(2 * y + 1) * w + 2 * x + 1] & 0xff) + 2) / 4;
        }
        level[y * size + x] = v | v << 8 | v << 16 | 0xffu << 24;
      }
    }
    levels.push_back(level);
  }
  PixelFormatList formats = {};
  device->getTextureFormats(&formats);
  Texture t = {};
  t.format = formats.formats[0];
  t.width = t.height = 64;
  t.lastLevel = static_cast<K>(levels.size() - 1);
  for (size_t i = 0; i < levels.size(); ++i) {
    t.levels[i] = levels[i].data();
    t.bytes += static_cast<K>(levels[i].size() * 4);
  }
  const TexParms trilinear = {1u << 4 | 1u << 6 | 2u << 8, 0.0f};  // linear mag and min, linear mipmaps, repeat
  device->setTextureParameters(0, &trilinear);

  const K y = 120;  // far away: v changes many texels per pixel row
  setOption("AnisotropicFiltering", "0");
  const int off = stripeContrast(p, t, y);
  const std::string offSampler = query("lastSampler");
  setOption("AnisotropicFiltering", "16");
  const int on = stripeContrast(p, t, y);
  const std::string onSampler = query("lastSampler");
  const std::string deviceMax = query("maxAnisotropy");
  check(onSampler.find("anisotropyEnable 1") != std::string::npos && offSampler.find("anisotropyEnable 0") != std::string::npos,
        "AnisotropicFiltering 16: sampler created with %s (device max %s); 0: %s", onSampler.c_str(), deviceMax.c_str(),
        offSampler.c_str());
  check(on > off + 64, "AnisotropicFiltering: far stripes keep their contrast (16x: %d, off: %d of 255)", on, off);

  // Nearest filtering is left alone (the game's own filter modes are honoured).
  const TexParms nearest = {0, -1234567.0f};
  device->setTextureParameters(0, &nearest);
  stripeContrast(p, t, y);
  check(query("lastSampler").find("anisotropyEnable 0") != std::string::npos, "AnisotropicFiltering: a nearest-filtered texture gets none (%s)",
        query("lastSampler").c_str());
  device->deleteTexture(&t);
  const bool refused = !setOption("AnisotropicFiltering", "17") && !setOption("AnisotropicFiltering", "-1");
  check(refused, "AnisotropicFiltering 17 / -1 are refused");
}

// VSync: the present mode follows the setting from the next flip (with fallbacks), and on (FIFO) is the
// default. The harness window is small and windowed, so IMMEDIATE and MAILBOX are usually offered.
void vsyncTests(Device* device, const OpenInfo& open, HWND hwnd) {
  Painter p(device, open, hwnd);
  auto modeAfter = [&](const char* value) {
    const bool set = setOption("VSync", value);
    p.begin(0, 0, 0);
    p.end();
    device->flipFrame(nullptr, nullptr, 0);
    return set ? query("present") : std::string("refused");
  };
  const std::string on = modeAfter("on");
  check(on == "fifo", "VSync on: %s", on.c_str());
  const std::string mailbox = modeAfter("mailbox");
  check(mailbox == "mailbox" || mailbox == "fifo", "VSync mailbox: %s (fifo if the GPU has no mailbox)", mailbox.c_str());
  const std::string off = modeAfter("off");
  check(off == "immediate" || off == "mailbox" || off == "fifo", "VSync off: %s (immediate, else mailbox, else fifo)", off.c_str());
  // "game": the game's swap interval (Supreme asks for 0, so no vsync).
  Update update = {};
  update.changed = 2;
  update.swapInterval = 1;
  device->update(&update);
  const std::string gameOne = modeAfter("game");
  update.swapInterval = 0;
  device->update(&update);
  const std::string gameZero = modeAfter("game");
  check(gameOne == "fifo" && gameZero == off, "VSync game: interval 1 -> %s, interval 0 -> %s", gameOne.c_str(), gameZero.c_str());
  const bool refused = !setOption("VSync", "sometimes");
  const std::string back = modeAfter("on");
  check(refused && back == "fifo", "VSync sometimes is refused; back on: %s", back.c_str());
}

// The image presented by one flip of a frame cleared to grey, via srDDCaptureFrame (arm, flip, take).
bool presentedGrey(Device* device, Painter& p, std::vector<uint32_t>& rgba, int& width, int& height) {
  int w = 0, h = 0;
  g_capture(nullptr, 0, &w, &h);  // arms (or drops a stale capture, then arms on the next call)
  g_capture(nullptr, 0, &w, &h);
  p.begin(0.5f, 0.5f, 0.5f);
  p.end();
  device->flipFrame(nullptr, nullptr, 0);
  if (g_capture(nullptr, 0, &width, &height) != 2 || width <= 0 || height <= 0) return false;  // size first
  rgba.assign(static_cast<size_t>(width) * height, 0);
  // The first call handed the capture over and failed for size; capture again with room.
  g_capture(nullptr, 0, &w, &h);
  p.begin(0.5f, 0.5f, 0.5f);
  p.end();
  device->flipFrame(nullptr, nullptr, 0);
  return g_capture(rgba.data(), static_cast<int>(rgba.size()), &width, &height) == 0;
}

// Pixels in the top-left w x h corner that are not the game's grey.
int cornerChanges(const std::vector<uint32_t>& rgba, int width, int w, int h, int* bright) {
  int changed = 0, white = 0;
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const uint32_t px = rgba[static_cast<size_t>(y) * width + x];
      if (!matches(px, {128, 128, 128}, 6)) ++changed;
      if ((px & 0xff) > 150 && (px >> 8 & 0xff) > 150 && (px >> 16 & 0xff) > 150) ++white;
    }
  }
  if (bright) *bright = white;
  return changed;
}

void overlayTests(Device* device, const OpenInfo& open, HWND hwnd) {
  if (!g_capture) {
    note("SKIP: no srDDCaptureFrame");
    return;
  }
  Painter p(device, open, hwnd);
  std::vector<uint32_t> rgba;
  int width = 0, height = 0;
  setOption("Overlay", "off");
  const bool offOk = presentedGrey(device, p, rgba, width, height);
  int offBright = 0;
  const int off = offOk ? cornerChanges(rgba, width, 200, 60, &offBright) : -1;
  const int farOff = offOk ? cornerChanges(rgba, width, width, height, nullptr) : -1;
  check(offOk && off == 0 && farOff == 0, "Overlay off: the presented %dx%d image is the game's grey everywhere (%d other pixels)",
        width, height, farOff);

  setOption("Overlay", "fps");
  const bool fpsOk = presentedGrey(device, p, rgba, width, height);
  int fpsBright = 0;
  const int fps = fpsOk ? cornerChanges(rgba, width, 200, 60, &fpsBright) : -1;
  // Away from the corner the frame is untouched.
  int rest = 0;
  for (int y = height / 2; y < height; ++y) {
    for (int x = width / 2; x < width; ++x) rest += !matches(rgba[static_cast<size_t>(y) * width + x], {128, 128, 128}, 6);
  }
  check(fpsOk && fps > 500 && fpsBright > 40 && rest == 0,
        "Overlay fps: %d pixels changed in the top-left corner (%d white text pixels), none elsewhere (%d)", fps, fpsBright, rest);

  setOption("Overlay", "stats");
  const bool statsOk = presentedGrey(device, p, rgba, width, height);
  int statsBright = 0;
  const int stats = statsOk ? cornerChanges(rgba, width, width / 2, height / 2, &statsBright) : -1;
  char dump[MAX_PATH] = {};
  if (statsOk && GetEnvironmentVariableA("SRDD_OVERLAY_DUMP", dump, MAX_PATH)) {  // raw RGBA, for a look at the layout
    FILE* f = nullptr;
    if (fopen_s(&f, dump, "wb") == 0 && f) {
      fwrite(&width, 4, 1, f);
      fwrite(&height, 4, 1, f);
      fwrite(rgba.data(), 4, rgba.size(), f);
      fclose(f);
    }
  }
  check(statsOk && stats > fps && statsBright > fpsBright * 2, "Overlay stats: a bigger panel (%d pixels, %d text pixels)", stats,
        statsBright);
  const bool refused = !setOption("Overlay", "everything");
  setOption("Overlay", "off");
  check(refused, "Overlay everything is refused");
}

// Wireframe: off fills the quad; edges keeps the fill and draws the triangle edges over it (the quad's
// inner diagonal shows up darker than the fill); wireframe draws the edges only.
void wireframeTests(Device* device, const OpenInfo& open, HWND hwnd) {
  Painter p(device, open, hwnd);
  const float green[4] = {0, 1, 0, 1};
  struct Seen {
    K centre, outside;
    K topEdgeGreen;    // the brightest green on rows 119-121 at x 240 (the quad's top edge)
    int darkInside;    // pixels inside the quad (5 px in from its sides) whose green is under 200
  };
  auto drawQuad = [&](const char* mode) {
    setOption("Wireframe", mode);
    Seen s = {};
    p.begin(0, 0, 0);
    p.quad(-0.5f, -0.5f, 0.5f, 0.5f, 0.5f, green);  // pixels 160..480 x 120..360 in a 640x480 buffer
    s.centre = p.pixel(240, 160);  // inside, off both diagonals
    s.outside = p.pixel(100, 100);
    s.topEdgeGreen = std::max({p.pixel(240, 119) & 0xff00, p.pixel(240, 120) & 0xff00, p.pixel(240, 121) & 0xff00}) >> 8;
    for (K y = 125; y < 356; y += 2) {
      for (K x = 165; x < 476; x += 2) s.darkInside += ((p.pixel(x, y) >> 8) & 0xff) < 200;
    }
    p.end();
    return s;
  };
  const Seen off = drawQuad("off");
  check(matches(off.centre, {0, 255, 0}) && off.darkInside == 0, "Wireframe off: the quad is filled (inside %s, %d dark pixels)",
        hex(off.centre), off.darkInside);
  if (query("fillModeNonSolid") == "0") {
    setOption("Wireframe", "off");
    note("SKIP: the GPU has no non-solid fill modes, so Wireframe does nothing");
    return;
  }
  const Seen edges = drawQuad("edges");
  check(matches(edges.centre, {0, 255, 0}) && matches(edges.outside, {0, 0, 0}) && edges.darkInside > 20,
        "Wireframe edges: the fill stays (inside %s) and the inner diagonal is drawn over it (%d darker pixels)", hex(edges.centre),
        edges.darkInside);
  // Hidden edges stay hidden: a nearer red quad drawn first covers the green one, so none of the green
  // quad's edges may show through it (the red quad's own edges only darken red).
  {
    const float red[4] = {1, 0, 0, 1};
    p.begin(0, 0, 0);
    p.quad(-0.9f, -0.9f, 0.9f, 0.9f, 0.25f, red);
    p.quad(-0.5f, -0.5f, 0.5f, 0.5f, 0.5f, green);
    int greenThrough = 0;
    for (K y = 125; y < 356; y += 2) {
      for (K x = 165; x < 476; x += 2) greenThrough += ((p.pixel(x, y) >> 8) & 0xff) > 8;
    }
    p.end();
    check(greenThrough == 0, "Wireframe edges: the edges of a hidden quad stay hidden (%d green pixels show through)", greenThrough);
  }
  const Seen wire = drawQuad("1");
  check(matches(wire.centre, {0, 0, 0}) && matches(wire.outside, {0, 0, 0}) && wire.topEdgeGreen > 64,
        "Wireframe 1 (wireframe): edges only (inside %s, outside %s, top edge green %lu)", hex(wire.centre), hex(wire.outside),
        wire.topEdgeGreen);
  setOption("Wireframe", "0");
  check(query("Wireframe") == "off" && !setOption("Wireframe", "2") && !setOption("Wireframe", "outline"),
        "Wireframe 0 is off again; 2 and outline are refused");
}

// Gamma: the presented image is corrected (0.502 ^ 1/2 = 0.708), the frame buffer the game reads is not.
void gammaTests(Device* device, const OpenInfo& open, HWND hwnd) {
  if (!g_capture) return;
  Painter p(device, open, hwnd);
  // A red quarter in the top left on grey, presented; the image comes back through srDDCaptureFrame.
  auto present = [&](std::vector<uint32_t>& rgba, int& width, int& height, K& readBack) {
    for (int attempt = 0; attempt < 6; ++attempt) {
      const float half[4] = {0.5f, 0, 0, 1};
      if (rgba.empty()) rgba.assign(static_cast<size_t>(8192) * 4096, 0);
      const bool got = g_capture(rgba.data(), static_cast<int>(rgba.size()), &width, &height) == 0;
      if (got && attempt >= 2) return true;
      p.begin(0.5f, 0.5f, 0.5f);
      p.quad(-1, 0, 0, 1, 0.5f, half);
      readBack = p.pixel(open.width - 10, open.height - 10);
      p.end();
    }
    return false;
  };
  struct Seen {
    bool ok = false;
    K inside = 0, right = 0, below = 0, corner = 0, readBack = 0;
  };
  auto look = [&](const char* gamma) {
    Seen s;
    std::vector<uint32_t> rgba;
    int w = 0, h = 0;
    s.ok = setOption("Gamma", gamma) && present(rgba, w, h, s.readBack);
    auto at = [&](int x, int y) { return static_cast<K>(rgba[static_cast<size_t>(y) * w + x]); };
    if (s.ok) s.inside = at(w / 4, h / 4), s.right = at(w * 3 / 4, h / 4), s.below = at(w / 4, h * 3 / 4), s.corner = at(w - 1, h - 1);
    return s;
  };
  const Seen off = look("1.0"), on = look("2.0"), dark = look("0.5"), back = look("1");
  auto grey = [](const Seen& s, int v) {
    return matches(s.right, {v, v, v}) && matches(s.below, {v, v, v}) && matches(s.corner, {v, v, v});
  };
  check(off.ok && matches(off.inside, {128, 0, 0}) && grey(off, 128), "Gamma 1.0: presented as drawn (%s, %s)", hex(off.inside), hex(off.right));
  check(on.ok && matches(on.inside, {181, 0, 0}) && grey(on, 181) && matches(on.readBack, {128, 128, 128}),
        "Gamma 2.0: presented brighter, right way up and to the edges (%s, %s), the frame buffer unchanged (%s)", hex(on.inside),
        hex(on.corner), hex(on.readBack));
  check(dark.ok && matches(dark.inside, {64, 0, 0}) && grey(dark, 64), "Gamma 0.5: darker (%s, %s)", hex(dark.inside), hex(dark.right));
  check(back.ok && grey(back, 128), "Gamma back to 1: as drawn again (%s)", hex(back.right));
  // A new frame buffer (the gamma pass keeps a reference to it).
  setOption("Gamma", "2.0");
  const bool reopened = reopen(device, open);
  const Seen again = look("2.0");
  check(reopened && again.ok && grey(again, 181), "Gamma 2.0 after the window was reopened (%s)", hex(again.right));
  const bool refused = !setOption("Gamma", "0") && !setOption("Gamma", "bright") && !setOption("Gamma", "9");
  setOption("Gamma", "1.0");
  check(refused, "Gamma 0, bright and 9 are refused");
}

// DebugView = overdraw: each draw adds one step where it passes the depth test, from black every frame.
void overdrawTests(Device* device, const OpenInfo& open, HWND hwnd) {
  Painter p(device, open, hwnd);
  setOption("DebugView", "overdraw");
  p.begin(0.5f, 0.5f, 0.5f);
  p.quad(-0.8f, -0.8f, 0.4f, 0.8f, 0.5f, kRed);
  p.quad(-0.4f, -0.8f, 0.8f, 0.8f, 0.25f, kGreen);  // nearer: overlaps in the middle
  p.quad(-0.8f, -0.8f, 0.8f, 0.8f, 0.9f, kBlue);    // behind both
  const K once = p.pixel(120, 240), twice = p.pixel(320, 240), outside = p.pixel(10, 10);
  p.end();
  check(matches(once, {28, 14, 5}, 1) && matches(twice, {56, 28, 10}, 1) && matches(outside, {0, 0, 0}, 0),
        "DebugView overdraw: drawn once %s, twice %s, not at all %s; hidden pixels do not count", hex(once), hex(twice), hex(outside));
  // As a race frame: only depth is cleared by the game.
  device->beginFrame();
  p.reset();
  p.clear(0, 0, 0, 2);
  p.quad(-0.8f, -0.8f, 0.8f, 0.8f, 0.5f, kRed);
  const K next = p.pixel(320, 240);
  p.end();
  check(matches(next, {28, 14, 5}, 1), "DebugView overdraw: the next frame starts from black without a colour clear (%s)", hex(next));
  setOption("DebugView", "off");
}

// DebugView = mips: the tint shows the level the GPU samples; holes in a cut-out texture stay holes.
void mipViewTests(Device* device, const OpenInfo& open, HWND hwnd) {
  Painter p(device, open, hwnd);
  // 64x64 black, 7 levels; the right half has alpha 0.
  std::vector<std::vector<K>> levels;
  PixelFormatList formats = {};
  device->getTextureFormats(&formats);
  Texture t = {};
  t.format = formats.formats[0];
  t.width = t.height = 64;
  t.lastLevel = 6;
  for (K i = 0; i < 7; ++i) {
    const K size = 64 >> i;
    levels.emplace_back(size * size, 0xff000000u);
    for (K y = 0; y < size; ++y) {
      for (K x = size / 2; x < size && size > 1; ++x) levels.back()[y * size + x] = 0;
    }
    t.bytes += size * size * 4;
  }
  for (K i = 0; i < 7; ++i) t.levels[i] = levels[i].data();
  const TexParms trilinear = {1u << 4 | 1u << 6 | 2u << 8, 0.0f};
  device->setTextureParameters(0, &trilinear);
  setOption("AnisotropicFiltering", "0");
  // The 320x240 pixel middle quad, with the texture at texels per pixel = scale.
  auto draw = [&](const char* view, float scale, bool cutOut, K& hole) {
    setOption("DebugView", view);
    p.begin(0, 0, 1);
    device->bindTexture(0, &t);
    p.shader((shaderWord(kDepthLessEqual, true, true, 1, 0, cutOut) & ~(3u << 10)) | 1u << 15);  // env 0: texture
    const float white[4] = {1, 1, 1, 1};
    const float u = 320 / 64.0f * scale, v = 240 / 64.0f * scale;
    Mesh m;
    m.add(-0.5f, -0.5f, 0.5f, white, 0, v);
    m.add(-0.5f, 0.5f, 0.5f, white, 0, 0);
    m.add(0.5f, 0.5f, 0.5f, white, u, 0);
    m.add(0.5f, -0.5f, 0.5f, white, u, v);
    p.draw(m, {0, 1, 2, 0, 2, 3});
    const K solid = p.pixel(160 + 16, 240);
    hole = p.pixel(160 + 48, 240);  // the texture's transparent half at scale 1
    device->bindTexture(0, nullptr);
    p.end();
    return solid;
  };
  K hole = 0, unused = 0;
  const K plain = draw("off", 1, true, unused), full = draw("mips", 1, true, hole), quarter = draw("mips", 4, false, unused);
  check(matches(plain, {0, 0, 0}) && matches(full, {153, 0, 0}, 4), "DebugView mips: level 0 is tinted red (%s, without the view %s)", hex(full),
        hex(plain));
  check(matches(quarter, {0, 153, 0}, 6), "DebugView mips: at a quarter of the size, level 2 is green (%s)", hex(quarter));
  check(matches(hole, {0, 0, 255}), "DebugView mips: a hole in a cut-out texture is not tinted (%s)", hex(hole));
  setOption("DebugView", "off");
  setOption("AnisotropicFiltering", "16");
  device->deleteTexture(&t);
  check(!setOption("DebugView", "textures"), "DebugView textures is refused");
}

// Hotkeys: the actions (the keys themselves need the focus, which the harness does not take).
void hotkeyTests() {
  setOption("Overlay", "off");
  std::string overlays;
  for (int i = 0; i < 4; ++i) {
    setOption("Hotkey", "F9");
    overlays += (i ? " " : "") + query("Overlay");
  }
  check(overlays == "fps graph stats off", "F9 cycles the overlay: %s", overlays.c_str());
  setOption("VSync", "on");
  std::string vsyncs;
  for (int i = 0; i < 3; ++i) {
    setOption("Hotkey", "F8");
    vsyncs += (i ? " " : "") + query("VSync");
  }
  check(vsyncs == "mailbox off on", "F8 cycles vsync: %s", vsyncs.c_str());
  setOption("Wireframe", "off");
  std::string wires;
  for (int i = 0; i < 3; ++i) {
    setOption("Hotkey", "F11");
    wires += (i ? " " : "") + query("Wireframe");
  }
  check(wires == "edges wireframe off", "F11 cycles wireframe: %s", wires.c_str());
  std::string views;
  for (int i = 0; i < 3; ++i) {
    setOption("Hotkey", "Shift+F11");
    views += (i ? " " : "") + query("DebugView");
  }
  check(views == "mips overdraw off", "Shift+F11 cycles the debug views: %s", views.c_str());
  check(!setOption("Hotkey", "F10"), "F10 is not a hotkey (Windows' menu key)");
}

// F12: the next flip saves the frame (the resolved frame buffer) as a PNG in screenshots\ next to the exe.
void screenshotTests(Device* device, const OpenInfo& open, HWND hwnd) {
  Painter p(device, open, hwnd);
  const std::string before = query("lastScreenshot");
  setOption("Hotkey", "F12");
  p.begin(1.0f, 0.5f, 0.25f);
  p.end();
  device->flipFrame(nullptr, nullptr, 0);
  const std::string path = query("lastScreenshot");
  std::vector<unsigned char> head(33);
  size_t size = 0;
  FILE* f = nullptr;
  if (!path.empty() && path != before && fopen_s(&f, path.c_str(), "rb") == 0 && f) {
    size = fread(head.data(), 1, head.size(), f);
    fseek(f, 0, SEEK_END);
    size = static_cast<size_t>(ftell(f));
    fclose(f);
  }
  const bool png = size > 33 && head[0] == 0x89 && head[1] == 'P' && head[2] == 'N' && head[3] == 'G' &&
                   (head[16] << 24 | head[17] << 16 | head[18] << 8 | head[19]) == static_cast<int>(open.width) &&
                   (head[20] << 24 | head[21] << 16 | head[22] << 8 | head[23]) == static_cast<int>(open.height);
  check(png && size > static_cast<size_t>(open.width) * open.height * 3, "F12 saved a %lux%lu PNG (%zu bytes)", open.width,
        open.height, size);
  char keep[8] = {};
  if (!path.empty() && !GetEnvironmentVariableA("SRDD_KEEP_SCREENSHOT", keep, sizeof(keep))) {
    DeleteFileA(path.c_str());
    RemoveDirectoryA(path.substr(0, path.find_last_of('\\')).c_str());  // only if empty
  }
}

}  // namespace

void featureTests(Device* device, const OpenInfo& open, HWND hwnd) {
  printf("features (#41)\n");
  if (!g_setOption || !g_query) {
    note("SKIP: the driver has no srDDSetOption / srDDQuery");
    return;
  }
  msaaTests(device, open, hwnd);
  anisotropyTests(device, open, hwnd);
  vsyncTests(device, open, hwnd);
  overlayTests(device, open, hwnd);
  wireframeTests(device, open, hwnd);
  gammaTests(device, open, hwnd);
  overdrawTests(device, open, hwnd);
  mipViewTests(device, open, hwnd);
  hotkeyTests();
  screenshotTests(device, open, hwnd);
}

}  // namespace harness
