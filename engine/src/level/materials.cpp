#include "level/materials.hpp"

#include <cmath>
#include <string>

#include "core/bytes.hpp"
#include "core/config.hpp"
#include "level/files.hpp"

namespace supreme::level {

MaterialMap decodeMaterialMap(std::span<const std::uint8_t> file) {
  constexpr int P = MaterialMap::kPatch;
  ByteReader r(file);
  MaterialMap m;
  const std::uint32_t px = r.u32(), pz = r.u32();
  // Every patch takes at least its 4-byte type, which bounds absurd headers before allocating.
  if (static_cast<std::uint64_t>(px) * pz * 4 > r.remaining())
    throw FormatError("material map header " + std::to_string(px) + "x" + std::to_string(pz) +
                      " patches does not fit the file");
  m.patchesX = static_cast<int>(px);
  m.patchesZ = static_cast<int>(pz);
  m.width = m.patchesX * P;
  m.height = m.patchesZ * P;
  const std::size_t texels = static_cast<std::size_t>(m.width) * m.height;
  m.w0.resize(texels);
  m.m0.resize(texels);
  m.m1.resize(texels);
  m.patchTypes.resize(static_cast<std::size_t>(px) * pz);

  for (int pr = 0; pr < m.patchesZ; ++pr) {
    for (int pc = 0; pc < m.patchesX; ++pc) {
      const std::size_t patchOffset = r.offset();
      const std::uint32_t type = r.u32();
      auto set = [&](int k, std::uint8_t w, std::uint8_t a, std::uint8_t b) {
        const std::size_t i = m.index(pc * P + k % P, pr * P + k / P);
        m.w0[i] = w;
        m.m0[i] = a;
        m.m1[i] = b;
      };
      switch (type) {
        case 0:
          for (int k = 0; k < P * P; ++k) set(k, 255, 0, 0);
          break;
        case 1: {
          const std::uint8_t w = r.u8();
          (void)r.u8();  // w1 (255 - w0 in practice); the colour only uses w0
          const std::uint8_t a = r.u8(), b = r.u8();
          for (int k = 0; k < P * P; ++k) set(k, w, a, b);
          break;
        }
        case 2: {
          const std::uint8_t a = r.u8(), b = r.u8();
          const auto t = r.bytes(P * P);
          for (int k = 0; k < P * P; ++k) {
            if (t[k] == 0)
              set(k, 255, b, a);
            else
              set(k, t[k], a, b);
          }
          break;
        }
        case 3: {
          const auto t = r.bytes(P * P);
          const auto packed = r.bytes(P * P);
          for (int k = 0; k < P * P; ++k)
            set(k, t[k], static_cast<std::uint8_t>(packed[k] & 15), static_cast<std::uint8_t>(packed[k] >> 4));
          break;
        }
        default:
          throw FormatError("illegal patch type " + std::to_string(type) + " at offset " + std::to_string(patchOffset));
      }
      m.patchTypes[static_cast<std::size_t>(pr) * px + pc] = static_cast<std::uint8_t>(type);
      ++m.patchTypeCounts[type];
    }
  }
  if (!r.atEnd()) throw FormatError(std::to_string(r.remaining()) + " trailing bytes after the last patch");
  return m;
}

MaterialSample sampleMaterial(const MaterialMap& map, float worldSizeX, float worldSizeZ, float x, float z) {
  MaterialSample s;
  if (map.width <= 0 || map.height <= 0 || !(worldSizeX > 0.0f) || !(worldSizeZ > 0.0f)) return s;
  auto texel = [](float inv, float p, int n) {
    const float f = std::nearbyint(inv * p * static_cast<float>(n));
    if (!(f >= 0.0f)) return 0;  // also NaN
    if (f >= static_cast<float>(n)) return n - 1;
    return static_cast<int>(f);
  };
  const int col = texel(1.0f / worldSizeX, x, map.width);
  const int row = texel(1.0f / worldSizeZ, z, map.height);
  const std::size_t i = map.index(col, row);
  s.m0 = map.m0[i];
  s.m1 = map.m1[i];
  s.w0 = static_cast<float>(map.w0[i]) * (1.0f / 255.0f);
  s.w1 = static_cast<float>(255 - map.w0[i]) * (1.0f / 255.0f);
  return s;
}

std::string materialMapPath(const std::string& base, int level) {
  return level > 0 ? base + std::to_string(level) : base;
}

void expectedMaterialPatches(int gridW, int gridH, float scaleX, float scaleZ, int level, int& px, int& pz) {
  const int p0x = static_cast<int>(static_cast<float>(gridW) * scaleX) / MaterialMap::kPatch;
  const int p0z = static_cast<int>(static_cast<float>(gridH) * scaleZ) / MaterialMap::kPatch;
  const int div = 1 << level;
  px = (p0x + div - 1) / div;
  pz = (p0z + div - 1) / div;
}

MaterialConfig readMaterialConfig(const config::Segment& s, ConfigDoc doc) {
  MaterialConfig c;
  c.materialName = s.string("material_name");
  c.textureFile = s.string("texture_file");
  c.textureU = readFloat(s, "texture_u", c.textureU);
  c.textureV = readFloat(s, "texture_v", c.textureV);
  c.uOffset = readFloat(s, "texture_u_offset", c.uOffset);
  c.vOffset = readFloat(s, "texture_v_offset", c.vOffset);
  c.uOffsetDelta = readFloat(s, "texture_u_offset_delta", c.uOffsetDelta);
  c.vOffsetDelta = readFloat(s, "texture_v_offset_delta", c.vOffsetDelta);
  c.snowDepthPlayer = readFloat(s, "snow_depth_player", c.snowDepthPlayer);
  c.config = std::move(doc);
  return c;
}

LandMaterials loadLandMaterials(const GameFs& fs, const std::string& path, Warnings& warnings) {
  LandMaterials out;
  out.path = path;
  const ConfigDoc doc = loadConfig(fs, path);
  for (const config::Segment* entry : doc->segments("Material_Entry")) {
    LandMaterial mat;
    if (const config::Segment* ce = entry->segment("Config_Entry")) {
      mat.materialFile = ce->string("material_file");
      mat.blendMap = ce->string("blend_map");
      mat.textures = readInt(*ce, "textures");
    }
    for (const config::Segment* te : entry->segments("Texture_Entry"))
      mat.textureEntries.push_back({readFloat(*te, "blend_coefficient"), te->string("texture_file")});
    if (!mat.materialFile.empty()) {
      if (ConfigDoc mc = loadOptionalConfig(fs, mat.materialFile)) {
        mat.config = readMaterialConfig(*mc, mc);
        mat.configLoaded = true;
        mat.isVoid = mat.config.materialName == kVoidMaterialName;
      } else {
        warnings.push_back(mat.materialFile + ": material config missing (from " + path + ")");
      }
    }
    out.materials.push_back(std::move(mat));
  }
  if (out.materials.size() > static_cast<std::size_t>(kMaxMaterials))
    throw LevelError(path, std::to_string(out.materials.size()) + " materials; the game allows at most 16");
  return out;
}

}  // namespace supreme::level
