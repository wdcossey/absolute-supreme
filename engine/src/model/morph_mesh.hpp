#pragma once
// Animated (morphing) object meshes: the banners (Banner_Wide, Banner_Flag, Banner_Flap, Banner_Slow).
//
// Object_Classes.txt gives such a type an `X_Animated_Mesh` part instead of a trimesh:
//
//   Banner_Wide_Class { collision_sound_file = ...; animated_texture_id = 2; };
//   Banner_Wide_Animated_Mesh { morph_data_file = "Data/Levels/Forest/Objects/Banner_Wide/Morph.txt";
//                               object_name = "banner_wide"; sequence_name = "looping";
//                               scale = 0.01; speed = 0.02; tex_idx = 0; };
//
// (keys and defaults read at Supreme_Game.dll 0x100d4ca0: scale 0.01, speed 0.01, tex_idx 0). The morph
// data file names an .hx file, a default mesh and a material list per object, and sequences of frames,
// each frame one mesh of the same .hx (HMG_3DE.dll Morph_Data, 0x10017950):
//
//   settings { banner_wide { material_list { material { ... }; };
//                            mesh { hx_name = "...hx"; default_mesh_name = "hexa02"; scale = {0.01,0.01,0.01}; }; }; };
//   sequence { settings { name = "looping"; hx_name = "...hx"; };
//              frame { banner_wide { mesh_name = "hexa02"; }; general { weight = 1.0; }; }; ... };
//
// The texture does not come from that material list: every placed banner picks one from the
// `Animated_Mesh_Texture { filename = ...; idx = N; }` table in Object_Classes.txt by its own
// `animated_mesh_texture_id` (Object_Data.txt, default 0; read by the MD_<type> initialisers such as
// 0x10024ad0 and applied in 0x1000a480). Ids 0, 1 and 2 are the start, checkpoint and finish banners.
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/config.hpp"
#include "model/material.hpp"
#include "model/math.hpp"

namespace supreme {
class GameFs;
}

namespace supreme::model {

struct AnimatedMeshClass {
  std::string segmentName;  // "Banner_Wide_Animated_Mesh"
  std::string morphDataFile, objectName, sequenceName;
  float scale = 0.01f, speed = 0.01f;
  int texIdx = 0;

  // nullopt without a morph_data_file.
  static std::optional<AnimatedMeshClass> fromConfig(const config::Segment& segment);
};

struct MorphFrame {
  std::string meshName;
  float weight = 1;
};

struct MorphSequence {
  std::string name, hxFile;
  std::vector<MorphFrame> frames;
};

struct MorphData {
  std::string objectName, hxFile, defaultMeshName;
  Vec3 scale{0.01f, 0.01f, 0.01f};
  MaterialList materials;
  std::vector<MorphSequence> sequences;

  const MorphSequence* sequence(std::string_view name) const noexcept;  // case-insensitive

  // Reads the parts of a parsed morph data file that belong to `objectName`; nullopt if the file has
  // no settings for it or names no .hx file.
  static std::optional<MorphData> fromConfig(const config::Segment& root, std::string_view objectName);
  static std::optional<MorphData> load(const GameFs& fs, std::string_view path, std::string_view objectName,
                                       std::string* error = nullptr);
};

}  // namespace supreme::model
