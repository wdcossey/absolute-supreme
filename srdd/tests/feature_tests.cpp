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
  check(std::fabs(z - 0.5f) < 0.002f, "MSAA: depth reads still work (sample 0, %s): %.4f", query("depthReadback").c_str(), z);

  // Bad values are refused and change nothing.
  const bool refused = !setOption("AntiAliasing", "3") && !setOption("AntiAliasing", "lots") && !setOption("NoSuchKey", "1");
  check(refused && query("samples") == onSamples, "AntiAliasing 3 / lots and an unknown key are refused");
}

}  // namespace

void featureTests(Device* device, const OpenInfo& open, HWND hwnd) {
  printf("features (#41)\n");
  if (!g_setOption || !g_query) {
    note("SKIP: the driver has no srDDSetOption / srDDQuery");
    return;
  }
  msaaTests(device, open, hwnd);
}

}  // namespace harness
