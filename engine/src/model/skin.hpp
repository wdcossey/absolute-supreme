#pragma once
// .skn: skin weights (formats-models.md §2, formats-animation.md §2).
//
//   "SKIN\0"  u32 skinCount  u32 boneCount
//   boneCount × { u32 index, C string name }     (Character Studio Biped names)
//   "SIGN\0"
//   skinCount × { C string name, u32 n, n × {u32 bone, f32 x, y, z, f32 weight, u32 vertex}, "SIGN\0" }
//   "SIGN\0"                                      (trailer, not read by the game)
//
// Each influence holds the vertex position in its bone's frame (the Physique offset-vector model), so
// skinning needs no bind matrices:  v = Σ w · (R_bone · (scale · p) + t_bone).
// Vertex indices are .hx vertex indices of the skinned mesh (Mesh::sourceVertex); build that mesh
// with MeshOptions::bakeTransform = false, then feed skinned positions to setSourcePositions.
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "model/math.hpp"

namespace supreme::model {

struct SkinInfluence {
  std::uint32_t bone = 0;  // index into SkinFile::bones
  Vec3 offset;             // position in the bone's frame
  float weight = 0;
  std::uint32_t vertex = 0;
};

struct Skin {
  std::string name;  // matches an .hx mesh name via plrmshcnf.txt skin_name_lodN
  std::vector<SkinInfluence> influences;

  // One more than the highest vertex index (0 for an empty skin).
  std::uint32_t vertexCount() const noexcept;
};

class SkinFile {
 public:
  // Throws FormatError on a damaged file.
  static SkinFile parse(std::span<const std::uint8_t> bytes);

  std::vector<std::string> bones;
  std::vector<Skin> skins;
  bool hasTrailer = false;  // the closing "SIGN\0" every shipped file has

  // Exact (case-sensitive) lookup, like Skin_File::Get_Skin; falls back to case-insensitive.
  const Skin* find(std::string_view name) const noexcept;
};

// Skins `skin` with one world transform per bone (indexed like SkinFile::bones). Returns
// `vertexCount` positions (at least skin.vertexCount()); vertices without influences stay at 0.
// Throws std::out_of_range if a bone index has no transform.
std::vector<Vec3> skinVertices(const Skin& skin, std::span<const Affine> boneWorld, std::size_t vertexCount = 0,
                               float scale = 1.0f);

}  // namespace supreme::model
