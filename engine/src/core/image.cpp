#include "core/image.hpp"

#include <climits>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#pragma warning(disable : 4244 4245 4456 4457 4701 4702)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wpedantic"
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_ONLY_TGA
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace supreme {

namespace {

// A TGA header with width or height 0: stb rejects these, the game ships some as dummies.
bool isEmptyTga(std::span<const std::uint8_t> file) {
  if (file.size() < 18) return false;
  const std::uint8_t type = file[2];
  const bool tgaType = type == 1 || type == 2 || type == 3 || type == 9 || type == 10 || type == 11;
  const int width = file[12] | (file[13] << 8);
  const int height = file[14] | (file[15] << 8);
  return tgaType && (width == 0 || height == 0);
}

}  // namespace

std::optional<Image> decodeImage(std::span<const std::uint8_t> file, std::string* error) {
  if (isEmptyTga(file)) return Image{};
  if (file.size() > static_cast<std::size_t>(INT_MAX)) {
    if (error) *error = "file too large";
    return std::nullopt;
  }
  int w = 0, h = 0, channels = 0;
  stbi_uc* pixels = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &w, &h, &channels, 4);
  if (!pixels) {
    if (error) *error = stbi_failure_reason() ? stbi_failure_reason() : "decode failed";
    return std::nullopt;
  }
  Image img;
  img.width = w;
  img.height = h;
  img.sourceChannels = channels;
  img.rgba.assign(pixels, pixels + static_cast<std::size_t>(w) * h * 4);
  stbi_image_free(pixels);
  return img;
}

bool writePng(const std::string& path, int width, int height, const std::uint8_t* rgba) {
  return stbi_write_png(path.c_str(), width, height, 4, rgba, width * 4) != 0;
}

}  // namespace supreme
