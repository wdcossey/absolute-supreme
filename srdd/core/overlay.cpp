#include "overlay.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "font8x8.hpp"

namespace srdd {

void overlayAtlas(std::vector<uint32_t>& rgba) {
  rgba.assign(kAtlasWidth * kAtlasHeight, 0x00ffffffu);
  for (uint32_t g = 0; g < kFontGlyphs; ++g) {
    const uint32_t x0 = (g % 16) * 8, y0 = (g / 16) * 8;
    for (uint32_t y = 0; y < 8; ++y) {
      for (uint32_t x = 0; x < 8; ++x) {
        if ((kFont8x8[g][y] >> x) & 1) rgba[(y0 + y) * kAtlasWidth + x0 + x] = 0xffffffffu;
      }
    }
  }
}

Overlay::Overlay() {
  QueryPerformanceFrequency(&frequency_);
}

uint32_t Overlay::scaleFor(uint32_t height) {
  return std::max<uint32_t>(1, height / 480);
}

void Overlay::frame() {
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  if (last_.QuadPart) {
    const double ms = static_cast<double>(now.QuadPart - last_.QuadPart) * 1000.0 / static_cast<double>(frequency_.QuadPart);
    times_[next_] = static_cast<float>(ms);
    next_ = (next_ + 1) % kSamples;
    count_ = std::min(count_ + 1, kSamples);
    ++windowFrames_;
  } else {
    windowStart_ = now;
  }
  last_ = now;
  const double window = static_cast<double>(now.QuadPart - windowStart_.QuadPart) / static_cast<double>(frequency_.QuadPart);
  if (window >= 0.5 && windowFrames_) {
    fps_ = windowFrames_ / window;
    frameMs_ = window * 1000.0 / windowFrames_;
    windowFrames_ = 0;
    windowStart_ = now;
  }
}

namespace {

constexpr uint32_t kWhite = 0xffffffffu, kGrey = 0xffb0b0b0u, kPanel = 0xb0000000u, kGuide = 0x80ffffffu;
constexpr uint32_t kGreen = 0xff40d040u, kYellow = 0xff40c0e0u, kRed = 0xff5050f0u;  // R in the low byte

struct Builder {
  std::vector<OverlayVertex>& out;
  float scale;

  void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t rgba) {
    const OverlayVertex a = {x0, y0, u0, v0, rgba}, b = {x1, y0, u1, v0, rgba}, c = {x1, y1, u1, v1, rgba},
                        d = {x0, y1, u0, v1, rgba};
    out.insert(out.end(), {a, b, c, a, c, d});
  }
  void rect(float x0, float y0, float x1, float y1, uint32_t rgba) {
    // The middle of the solid glyph: every texel there is opaque.
    const uint32_t g = kFontSolid - kFontFirst;
    const float u = ((g % 16) * 8 + 4.0f) / kAtlasWidth, v = ((g / 16) * 8 + 4.0f) / kAtlasHeight;
    quad(x0, y0, x1, y1, u, v, u, v, rgba);
  }
  void text(float x, float y, const char* s, uint32_t rgba) {
    for (; *s; ++s, x += 8 * scale) {
      const auto c = static_cast<unsigned char>(*s);
      if (c <= kFontFirst || c > kFontLast) continue;
      const uint32_t g = c - kFontFirst;
      const float u = (g % 16) * 8.0f / kAtlasWidth, v = (g / 16) * 8.0f / kAtlasHeight;
      quad(x, y, x + 8 * scale, y + 8 * scale, u, v, u + 8.0f / kAtlasWidth, v + 8.0f / kAtlasHeight, rgba);
    }
  }
};

}  // namespace

void Overlay::build(OverlayMode mode, const OverlayStats& s, uint32_t width, uint32_t height,
                    std::vector<OverlayVertex>& out) const {
  out.clear();
  if (mode == OverlayMode::Off || !width || !height) return;
  const float k = static_cast<float>(scaleFor(height));
  Builder b{out, k};
  char lines[5][96] = {};
  int n = 0;
  double fps = fps_, frameMs = frameMs_;
  if (fps <= 0 && count_ > 0) {  // the first half second: the frames so far
    double total = 0;
    for (int i = 0; i < count_; ++i) total += times_[(next_ - 1 - i + kSamples) % kSamples];
    frameMs = total / count_;
    fps = frameMs > 0 ? 1000.0 / frameMs : 0;
  }
  snprintf(lines[n++], sizeof(lines[0]), "%s%s%3.0f fps  %5.2f ms", s.renderer, *s.renderer ? "  " : "", fps, frameMs);
  if (mode == OverlayMode::Stats) {
    snprintf(lines[n++], sizeof(lines[0]), "draws %lu  triangles %lu", s.draws, s.triangles);
    snprintf(lines[n++], sizeof(lines[0]), "uploads %lu  pipelines %zu (+%zu)", s.uploads, s.pipelines, s.newPipelines);
    snprintf(lines[n++], sizeof(lines[0]), "MSAA %ux  AF %ux  vsync %s%s%s", s.samples, s.anisotropy, s.present,
             s.wireframe == WireMode::Off ? "" : s.wireframe == WireMode::Edges ? "  edges" : "  wireframe",
             s.debugView == DebugView::Off ? "" : s.debugView == DebugView::Mips ? "  mips" : "  overdraw");
    snprintf(lines[n++], sizeof(lines[0]), "buffer %ux%u  window %ux%u", s.bufferWidth, s.bufferHeight, width, height);
  }
  const bool graph = mode != OverlayMode::Fps;
  const float pad = 4 * k, line = 10 * k, graphHeight = 40 * k, graphWidth = kSamples * k;
  size_t longest = 0;
  for (int i = 0; i < n; ++i) longest = std::max(longest, strlen(lines[i]));
  const float x0 = 6 * k, y0 = 6 * k;
  float panelWidth = longest * 8 * k;
  if (graph) panelWidth = std::max(panelWidth, graphWidth);
  const float panelHeight = n * line - 2 * k + (graph ? pad + graphHeight : 0);
  b.rect(x0, y0, x0 + panelWidth + 2 * pad, y0 + panelHeight + 2 * pad, kPanel);
  float y = y0 + pad;
  for (int i = 0; i < n; ++i, y += line) b.text(x0 + pad, y, lines[i], i == 0 ? kWhite : kGrey);
  if (graph) {
    // Frame times, oldest on the left; 50 ms is the top, with guides at 16.7 ms (60 Hz) and 33.3 ms.
    const float gx = x0 + pad, gy = y - 2 * k + pad, bottom = gy + graphHeight;
    for (int i = 0; i < count_; ++i) {
      const float ms = times_[(next_ - count_ + i + kSamples) % kSamples];
      const float h = std::min(ms / 50.0f, 1.0f) * graphHeight;
      const uint32_t colour = ms <= 17.5f ? kGreen : ms <= 34.0f ? kYellow : kRed;
      const float x = gx + (kSamples - count_ + i) * k;
      b.rect(x, bottom - std::max(h, k), x + k, bottom, colour);
    }
    for (float ms : {16.7f, 33.3f}) {
      const float gyLine = bottom - ms / 50.0f * graphHeight;
      b.rect(gx, gyLine, gx + graphWidth, gyLine + std::max(1.0f, k / 2), kGuide);
    }
  }
}

}  // namespace srdd
