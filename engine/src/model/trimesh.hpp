#pragma once
// Mesh configs (formats-models.md §3.2, §3.6):
//
//   TrimeshConfig        tricnf.txt, board_tri.txt, *_trimesh.txt, cube.txt:
//                        hx_file, hx_mesh_name_lod0..7, hx_mesh_name_space_model, scale, lod_<i>_* ...
//   CharacterMeshConfig  plrmshcnf.txt (keys inside `skin { }`) and menu_character_cnf.txt (top level):
//                        mesh_file, skin_file, skin_mesh_name_lodN, skin_name_lodN, per-LOD overrides.
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/config.hpp"
#include "model/math.hpp"

namespace supreme {
class GameFs;
}

namespace supreme::model {

struct TrimeshLod {
  std::string meshName = "not_defined";  // hx_mesh_name_lod<i>
  float sizeInPixels = 0;                // lod_<i>_size_in_pixels
  float ambientCoeff = 0, sunCoeff = 0;  // lod_<i>_ambient_coeff, lod_<i>_sun_coeff
  bool faceToSun = false;                // lod_<i>_face_to_sun
  Vec3 baseColor;                        // lod_<i>_base_color

  bool defined() const noexcept;  // meshName set and not "not_defined"
};

struct TrimeshConfig {
  static constexpr int kMaxLods = 8;

  std::string hxFile;  // required; empty = the "hx_file not defined" import error
  std::array<TrimeshLod, kMaxLods> lods;
  std::string spaceModel;  // hx_mesh_name_space_model (collision mesh), empty if none
  Vec3 scale{0.01f, 0.01f, 0.01f};
  float minimumVisibleSize = 0;  // minimum_visible_size_in_pixels
  bool alignToCamera = false;

  // Number of leading defined LODs.
  int lodCount() const noexcept;

  static TrimeshConfig fromConfig(const config::Segment& root);
  static std::optional<TrimeshConfig> load(const GameFs& fs, std::string_view path, std::string* error = nullptr);
};

struct CharacterLod {
  int index = 0;                   // the N of the _lodN keys
  std::string meshFile, skinFile;  // mesh_file_lodN / skin_file_lodN, else mesh_file / skin_file
  std::string meshName, skinName;  // skin_mesh_name_lodN / skin_name_lodN (LOD 0 also accepts the plain keys)
  float visiblePixelRadius = 0;    // visible_pixel_radius_lodN
};

struct CharacterMeshConfig {
  static constexpr int kMaxLods = 4;

  std::vector<CharacterLod> lods;  // only LODs with all four names present, in order
  std::string boneFile;            // bone_file (menu configs)
  std::string matListFile;         // mat_list as a file reference (menu configs), else empty

  static CharacterMeshConfig fromConfig(const config::Segment& root);
};

}  // namespace supreme::model
