#pragma once
// Ground materials (docs/research/formats-levels.md section 6): the material map (which two materials
// blend where), Land_Materials.txt (material id -> material) and the per-material configs.
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/vfs.hpp"
#include "level/types.hpp"

namespace supreme::level {

// One level of `Material_Map.bin` (level 0) or its mips `.bin1` .. `.bin3`
// (reader Supreme_Game.dll 0x100c5c80, patch reader 0x100c1ca0):
//   u32 patches_x, u32 patches_z, then patches_z * patches_x patches (row-major), each u32 type +:
//     0 Material_1_Patch                      no payload       every texel: m0 = 0, w0 = 255
//     1 Constant_2_Material_Patch             u8 w0 w1 m0 m1   constant
//     2 Constant_2_Material_Inconstant_Blend  u8 mA mB t[256]  t > 0: w0 = t, m0 = mA, m1 = mB;
//                                                              t = 0: fully mB (w0 = 255, m0 = mB, m1 = mA)
//     3 Unpacked_2_Material_Patch             u8 t[256] p[256] w0 = t, m0 = p & 15, m1 = p >> 4
// A patch is 16x16 texels, texel index = row * 16 + column (row = z). Texel colour =
//   w0/255 * material[m0] + (1 - w0/255) * material[m1].
struct MaterialMap {
  static constexpr int kPatch = 16;

  int patchesX = 0, patchesZ = 0;
  int width = 0, height = 0;  // texels = patches * 16
  std::vector<std::uint8_t> w0, m0, m1;       // width * height each, row-major, row = z
  std::vector<std::uint8_t> patchTypes;       // patchesZ * patchesX
  std::array<int, 4> patchTypeCounts{};

  std::size_t index(int x, int z) const { return static_cast<std::size_t>(z) * width + x; }
};

// Decodes one material map file; throws FormatError on an unknown patch type, a truncated file or
// trailing bytes.
MaterialMap decodeMaterialMap(std::span<const std::uint8_t> file);

// Level n of the material map is named base + n for n > 0 (Material_Map.bin1 ...).
std::string materialMapPath(const std::string& base, int level);
// Expected patch counts: level 0 = trunc(grid * material_map_scale) / 16, level n = ceil(p0 / 2^n).
void expectedMaterialPatches(int gridW, int gridH, float scaleX, float scaleZ, int level, int& px, int& pz);

// A material config, Data/Levels/Material_Configs/*.txt (reader 0x100c4050; only the drawing keys).
struct MaterialConfig {
  std::string materialName;  // "Void material" is tracked specially by the game
  std::string textureFile;
  float textureU = 0.1f, textureV = 0.1f;  // texture repeats per world unit
  float uOffset = 0, vOffset = 0;          // texture_u_offset, texture_v_offset
  float uOffsetDelta = 0, vOffsetDelta = 0;  // texture_u/v_offset_delta: scroll per time unit
  ConfigDoc config;                        // the whole file (friction, sounds, ...)
};

MaterialConfig readMaterialConfig(const config::Segment& root, ConfigDoc doc = nullptr);

struct LandMaterial {
  // Config_Entry
  std::string materialFile;
  std::string blendMap;  // the editor's painting for this material (not used for drawing [I])
  int textures = 0;
  // Texture_Entry list
  struct Texture {
    float blendCoefficient = 0;
    std::string textureFile;
  };
  std::vector<Texture> textureEntries;

  bool configLoaded = false;  // false if material_file is empty or missing (then `config` has defaults)
  MaterialConfig config;
  bool isVoid = false;        // config.materialName == "Void material"
};

// Land_Materials.txt: a list of Material_Entry segments, entry order = material id (at most 16).
struct LandMaterials {
  std::string path;
  std::vector<LandMaterial> materials;
};

inline constexpr int kMaxMaterials = 16;
inline constexpr const char* kVoidMaterialName = "Void material";

// Reads Land_Materials.txt and every material config it names. Missing material configs are warnings;
// more than 16 entries is an error (the game throws "Too large material ID. Max is 16").
LandMaterials loadLandMaterials(const GameFs& fs, const std::string& path, Warnings& warnings);

}  // namespace supreme::level
