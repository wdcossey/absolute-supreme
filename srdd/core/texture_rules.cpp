#include "texture_rules.hpp"

#include <cstdio>

namespace srdd {

unsigned long long rgba8ChainBytes(K width, K height, K firstLevel, K lastLevel) {
  unsigned long long bytes = 0;
  for (K level = firstLevel; level <= lastLevel; ++level) {
    bytes += 4ull * srLevelSize(width, level, firstLevel) * srLevelSize(height, level, firstLevel);
  }
  return bytes;
}

std::string describeFormat(const PixelFormat& f) {
  char text[96];
  const K bytes = f.bytesPerPixelMinus1 + 1;
  if (f.type == 3) {
    snprintf(text, sizeof(text), "palettised, %u-bit index, %lu byte(s)", f.redBits, bytes);
  } else if (f.type == 2) {
    snprintf(text, sizeof(text), "luminance L%u@%u A%u@%u, %lu byte(s)", f.redBits, f.redShift, f.alphaBits, f.alphaShift, bytes);
  } else {
    snprintf(text, sizeof(text), "type %lu, R%u@%u G%u@%u B%u@%u A%u@%u, %lu byte(s)", f.type, f.redBits, f.redShift, f.greenBits,
             f.greenShift, f.blueBits, f.blueShift, f.alphaBits, f.alphaShift, bytes);
  }
  return text;
}

}  // namespace srdd
