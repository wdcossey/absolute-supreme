// The overlay the driver draws over the game (Overlay = fps / graph / stats): an FPS counter, a frame
// time graph and per-frame statistics, laid out in window pixels with the 8x8 font (font8x8.hpp),
// scaled by a whole number so it stays sharp and readable at 4K.
#pragma once

#include <windows.h>

#include <cstdint>
#include <vector>

#include "backend.hpp"
#include "config.hpp"

namespace srdd {

// The font atlas the overlay's u, v refer to: 16 x 6 glyphs of 8x8 (chars 32..127), white with the
// glyph in alpha. Glyph 127 is solid, for panels and bars.
constexpr uint32_t kAtlasWidth = 128, kAtlasHeight = 48;
void overlayAtlas(std::vector<uint32_t>& rgba);

struct OverlayStats {
  const char* renderer = "";                            // "Vulkan", "D3D9": first on the top line, in every mode
  unsigned long draws = 0, triangles = 0, uploads = 0;  // in the last frame
  size_t pipelines = 0, newPipelines = 0;               // in total; made in the last frame
  uint32_t samples = 1, anisotropy = 1;
  const char* present = "";
  WireMode wireframe = WireMode::Off;
  DebugView debugView = DebugView::Off;
  uint32_t bufferWidth = 0, bufferHeight = 0;
};

class Overlay {
 public:
  Overlay();
  // A flip: records the time since the previous one.
  void frame();
  // The vertices for this frame, for a window of width x height pixels. Nothing for OverlayMode::Off.
  void build(OverlayMode mode, const OverlayStats& stats, uint32_t width, uint32_t height, std::vector<OverlayVertex>& out) const;
  double fps() const { return fps_; }
  // The whole-number scale used for a window this tall: 1 up to 959 pixels, 2 at 1080, 4 at 2160.
  static uint32_t scaleFor(uint32_t height);

 private:
  static constexpr int kSamples = 120;
  LARGE_INTEGER frequency_ = {}, last_ = {}, windowStart_ = {};
  float times_[kSamples] = {};  // frame times in ms, a ring
  int next_ = 0, count_ = 0;
  unsigned long windowFrames_ = 0;
  double fps_ = 0, frameMs_ = 0;  // averaged over half a second
};

}  // namespace srdd
