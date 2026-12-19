#pragma once
// Material lists (matlist.txt, board_mat.txt, the mat_list of plrmshcnf.txt, font .mat files) and how
// .hx materials bind to them (formats-models.md §3.3, §3.4).
//
//   material { material_name = "file.tga"; material_type = "transparent"; texture = "path/file.tga";
//              tex_format = "4444"; envmap_texture = "..."; alpha_test = 1; ... };
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/config.hpp"
#include "model/mesh.hpp"

namespace supreme {
class GameFs;
}

namespace supreme::model {

enum class MaterialType { Normal, Transparent, Additive };

// SurRender shader flag bits as Resource_Handler::Import_Material sets them.
namespace shader_flags {
constexpr std::uint32_t kTextured = 0x8000;
constexpr std::uint32_t kEnvironment = 0xA020;  // env-map pass, also the additive pass
constexpr std::uint32_t kTransparent = 0xC0A0;  // alpha blend
constexpr std::uint32_t kOverlay = 0x7;         // drawn on top, no depth
constexpr std::uint32_t kAlphaTest = 0x800008;
}  // namespace shader_flags

struct MaterialPass {
  std::string texture;   // configured path (resolve with TextureResolver)
  std::string format;    // tex_format: "565", "4444", "1555", "8888" or "not_defined"
  int width = 0, height = 0;  // non-zero: resample to this size
  bool environmentMapped = false;  // sphere env map (srEnvironmentMapper)
  std::uint32_t flags = 0;
};

struct MaterialDef {
  std::string name = "not_defined";  // material_name: the binding key (a texture file name)
  std::string typeName = "normal";   // material_type as written
  MaterialType type = MaterialType::Normal;
  std::string texture, envmapTexture, additiveTexture;
  std::string texFormat = "not_defined", envmapTexFormat = "not_defined";
  int texWidth = 0, texHeight = 0, envmapTexWidth = 0, envmapTexHeight = 0;
  bool texSizeCritical = false, envmapTexSizeCritical = false;
  bool mipmap = true;
  bool overlay = false, alphaTest = false, additiveEnvmap = false;

  // The passes Import_Material builds: normal = texture (+ env map), transparent = texture,
  // additive = additive_texture. `overlay` and `alpha_test` are applied to the first pass.
  std::vector<MaterialPass> passes;

  static MaterialDef fromConfig(const config::Segment& segment);
  // Every texture path the material uses (texture, envmap_texture, additive_texture), non-empty and
  // not "not_defined", in that order.
  std::vector<std::string> texturePaths() const;
};

struct MaterialList {
  std::vector<MaterialDef> materials;

  bool empty() const noexcept { return materials.empty(); }
  std::size_t size() const noexcept { return materials.size(); }

  // The `material` segments of a file, at top level or inside `mat_list { }` / `material_list { }`.
  // Unnamed segments `{ ... }` are skipped, like Import_Material_List does.
  static MaterialList fromConfig(const config::Segment& root);
  // Loads a material list file; nullopt if missing or unparsable (with `error` filled if given).
  // A plrmshcnf-style file whose `mat_list` is a string (menu_character_cnf.txt) is followed once.
  static std::optional<MaterialList> load(const GameFs& fs, std::string_view path, std::string* error = nullptr);

  // Index of the first material whose material_name equals `name` (ASCII case-insensitive), or -1.
  int find(std::string_view name) const noexcept;
};

struct BindStats {
  int byName = 0;    // groups whose .hx material matched a material_name
  int fallback = 0;  // groups that fell back to the first entry
  int noList = 0;    // groups left on the default material (empty list)
};

// Binds every group of `mesh`: its .hx binding name (last texture file name) is matched against
// material_name; no match → the first entry; empty list → -1 (default material).
BindStats bindMaterials(Mesh& mesh, const MaterialList& list);

}  // namespace supreme::model
