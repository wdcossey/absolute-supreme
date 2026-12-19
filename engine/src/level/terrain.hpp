#pragma once
// Terrain: the height grid and the game's exact ground surface
// (docs/research/formats-levels.md section 4).
//
// The grid F is row-major [z][x]; cell (row i, column j) sits at world (x = j*ps, z = i*ps). Heights
// are in grid units and Y-down: the world height is ps * F. The ground the game uses is not the
// bilinear grid but a uniform cubic B-spline over F (Supreme_Game.dll 0x100c8e30), see sample().
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/image.hpp"
#include "core/vfs.hpp"
#include "level/settings.hpp"
#include "level/types.hpp"

namespace supreme::level {

// A `.bin` float grid (height map or height_delta.bin): u32 width, u32 height, f32[height][width].
struct FloatGrid {
  int width = 0, height = 0;
  std::vector<float> values;  // row-major, row = z

  float at(int x, int z) const { return values[static_cast<std::size_t>(z) * width + x]; }
};

// Decodes a float grid; throws FormatError if the size does not match the header exactly.
FloatGrid decodeFloatGrid(std::span<const std::uint8_t> file);

class Terrain {
 public:
  enum class Source { Grid, Binary, Tga };

  Terrain() = default;
  // F row-major [height][width], in grid units; ps = world units per cell.
  Terrain(int width, int height, float ps, std::vector<float> F, Source source = Source::Grid);

  int width() const noexcept { return width_; }    // cells along x
  int height() const noexcept { return height_; }  // cells along z
  float pixelSize() const noexcept { return ps_; }
  Source source() const noexcept { return source_; }
  float worldSizeX() const noexcept { return static_cast<float>(width_) * ps_; }
  float worldSizeZ() const noexcept { return static_cast<float>(height_) * ps_; }
  const std::vector<float>& grid() const noexcept { return F_; }
  float gridAt(int x, int z) const { return F_[static_cast<std::size_t>(z) * width_ + x]; }
  // ps * F at a grid vertex (no smoothing); fine for previews, use sample() for ground contact.
  float vertexHeight(int x, int z) const { return gridAt(x, z) * ps_; }

  // The game's ground height (world y, down-positive) at world (x, z):
  //   u = x/ps - 2, v = z/ps - 2, uniform cubic B-spline over F with indices clamped to the grid,
  //   times ps. Defined everywhere (outside the grid the edge values continue).
  double sample(double x, double z) const;
  // Unit surface normal of sample() at (x, z), pointing up (negative y).
  Vec3 normal(double x, double z) const;

  // Number of delta-map values the loader treated as 0 because they were garbage (see loadTerrain).
  int clampedDeltaValues = 0;

 private:
  int width_ = 0, height_ = 0;
  float ps_ = 1;
  Source source_ = Source::Grid;
  std::vector<float> F_;
};

// Builds the terrain from a Resource_Config (Ground_Resource load, 0x100b9ac0):
//   binary_map_file set: F = grid * binary_map_scale;
//   otherwise TGA: grid size = height_map_file; F = bilinear(profile channel) and detail channel, each
//     mapped b*(r1-r0)/255 + r0 (the game reads byte 0 of each pixel, i.e. blue);
//   then F -= height_delta (same size required; missing delta file = no delta, with a warning).
// Width and height must be multiples of 32 (the game throws otherwise).
// Data defect: a delta value that is not finite or whose magnitude exceeds 1e6 (Alpine's shared delta
// has 1.9367712e31 in its last row) is treated as 0 and reported as a warning. The game would use it.
Terrain loadTerrain(const GameFs& fs, const ResourceConfig& rc, Warnings& warnings);

// The TGA height path on decoded images (raw heights before the delta), row-major [detail.height]
// [detail.width]. `profile` may be null. Exposed for tests.
std::vector<float> tgaHeights(const Image& detail, const Image* profile, Vec3 profileRange, Vec3 heightRange);

}  // namespace supreme::level
