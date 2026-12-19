#pragma once
// Image decoding (TGA, JPEG, PNG, BMP) into 8-bit RGBA, top row first as the picture is displayed.
//
// The game's TGAs are stored bottom-up; decoding honours the origin bit, so row 0 is the top of the
// picture. For height maps that is grid row z = 0 (see docs/research/formats-levels.md 4.3).
// The game's own reader uses the file's byte 0, which is blue in a 24/32-bit TGA: callers that port
// such code should read channel 2 (b) here.
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace supreme {

struct Image {
  int width = 0;
  int height = 0;
  int sourceChannels = 0;          // channels in the file: 1 grey, 2 grey+alpha, 3 RGB, 4 RGBA
  std::vector<std::uint8_t> rgba;  // width * height * 4

  const std::uint8_t* pixel(int x, int y) const { return rgba.data() + (static_cast<std::size_t>(y) * width + x) * 4; }
};

// Decodes an image file held in memory; nullopt (with `error` filled if given) on failure.
// A 0x0 image (the game ships some as placeholders) decodes as an empty Image, not a failure.
std::optional<Image> decodeImage(std::span<const std::uint8_t> file, std::string* error = nullptr);

// Writes 8-bit RGBA pixels (top row first) as a PNG file. Returns false on failure.
bool writePng(const std::string& path, int width, int height, const std::uint8_t* rgba);

}  // namespace supreme
