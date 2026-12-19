#pragma once
// Ground textures for the viewer: resolves each land material's texture with the game's search order
// and resamples them to one size so they fit in a texture array.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/vfs.hpp"
#include "level/materials.hpp"

namespace supreme::viewer {

inline constexpr int kGroundTextureSize = 256;

struct GroundTextureSet {
  int count = 0;                        // number of land materials (<= 16)
  std::vector<std::uint8_t> layers;     // count * size * size * 4 (RGBA)
  std::array<float, 16> textureU{};     // repeats per world unit (texture_u)
  std::array<float, 16> textureV{};
  std::array<float, 16> isVoid{};       // 1 for the "Void material"
  std::vector<std::string> resolved;    // real file per material ("" when missing)
};

// Finds a texture the way the game's resource handler does (simplified: 24-bit sets first):
// <dir>/hires/24bit/<file>, the path as written, then medres, lores, vlores, and the 256 sets.
std::string resolveTexture(const GameFs& fs, const std::string& path);

GroundTextureSet loadGroundTextures(const GameFs& fs, const level::LandMaterials& materials);

}  // namespace supreme::viewer
