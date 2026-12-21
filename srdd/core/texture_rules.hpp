// Texture level and size rules as sr.dll applies them (spec 3.5). API-neutral.
#pragma once

#include <cstdint>
#include <string>

#include "srdd.hpp"

namespace srdd {

constexpr K kMaxTextureSize = 2048;  // srDD::Texture has 12 level pointers: 2048 down to 1
constexpr K kMaxTextureLevels = 12;

// Level sizes as sr.dll computes them (width >> n, height >> n, no clamping to 1: a level can be 0 bytes).
inline K srLevelSize(K size, K level, K first) {
  const K shift = level - first;
  return shift < 32 ? size >> shift : 0;
}

// GPU mip sizes (clamped to 1).
inline uint32_t gpuLevelSize(K size, K level, K first) {
  const K s = srLevelSize(size, level, first);
  return static_cast<uint32_t>(s ? s : 1);
}

// Bytes sr.dll's allocTextureData gives a chain of RGBA8 levels firstLevel..lastLevel.
unsigned long long rgba8ChainBytes(K width, K height, K firstLevel, K lastLevel);

// A source pixel format (Texture +0x04) for the log.
std::string describeFormat(const PixelFormat& f);

}  // namespace srdd
