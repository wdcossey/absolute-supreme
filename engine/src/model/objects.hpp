#pragma once
// Level object classes and model loading (formats-models.md §3.8, formats-levels.md §7.2).
//
// Data/General/Object_Classes.txt plus Data/General/<weather>/Object_Classes.txt describe every object
// type X of Object_Data.txt in segments named after it:
//
//   X_Class { collision_sound_file; trimesh_file; material_file; transparent; two_sided; ...
//             trimesh_file_2; material_file_2; transparent_2; ... };     (a second mesh part, optional)
//   X_Mesh { trimesh_file; material_file; ... };                         (zero or more, same keys)
//   X_Light, X_2D_Mesh, X_Editor_Mesh, X_Animated_Mesh ...                (other parts; see segments())
//   Fence_Mesh { ...; idx = N; }                                         (fence parts, by idx)
//
// A segment name that appears in the weather file replaces every segment of that name from the
// general file [I: the weather files only carry the light poles, which differ by time of day].
//
// Level objects are imported through the Resource_Handler Supreme_Game builds from System_Classes.txt
// (`Resource_Handler { object_default_x_angle = 1.5708; ... }`, read at Supreme_Game 0x100dc4c3, the
// handler built at 0x100dcbd5 with M3x3_S_S_S_Rot_XYZ). Its base matrix Rot_X(π/2) turns the
// exporter's Z-up meshes into the game's Y-down world: (x, y, z) → (x, -z, y). objectBaseMatrix() reads
// it; ModelLoader uses it by default.
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/config.hpp"
#include "model/hx.hpp"
#include "model/material.hpp"
#include "model/mesh.hpp"
#include "model/trimesh.hpp"

namespace supreme {
class GameFs;
}

namespace supreme::model {

// One mesh part of an object type (Supreme_Game FUN_100d3ba0's keys).
struct MeshClass {
  std::string segmentName;  // where it came from ("Tree_Fir_1_Class", "Lamp_Mesh", ...)
  std::string trimeshFile, materialFile;
  std::string textureAnimationFileList;  // comma-separated TGA frames ("" = none)
  float textureAnimationFrameDelta = 0;
  bool transparent = false, twoSided = false, enableMelt = true;
  Vec3 normalOffset, angleRandom, locationOffset, locationOffsetRandom;
  float scaleRandom = 0;

  // Reads the keys with an optional suffix ("" or "_2"); nullopt without a trimesh_file<suffix>.
  static std::optional<MeshClass> fromConfig(const config::Segment& segment, std::string_view suffix = {});
};

class ObjectClasses {
 public:
  // Loads Data/General/Object_Classes.txt and, if `weather` is not empty ("day", "night", "sunset",
  // "cloudy"), Data/General/<weather>/Object_Classes.txt. Missing or unparsable files are skipped.
  static ObjectClasses load(const GameFs& fs, std::string_view weather = {});
  // Adds a parsed file; with `override`, its segment names replace those already present.
  void add(config::Segment file, bool override);

  // All segments with this name (case-insensitive), in file order.
  std::vector<const config::Segment*> segments(std::string_view name) const;
  const config::Segment* segment(std::string_view name) const;
  // X → X_Class.
  const config::Segment* classOf(std::string_view type) const { return segment(std::string(type) + "_Class"); }

  // The mesh parts of object type X: X_Class (and its _2 part), then every X_Mesh segment.
  std::vector<MeshClass> meshClasses(std::string_view type) const;
  // Every segment of every loaded file (after overrides), for surveys.
  std::vector<const config::Segment*> allSegments() const;

 private:
  std::vector<std::unique_ptr<config::Segment>> files_;
  std::vector<const config::Segment*> order_;  // live segments in load order
};

// The base matrix of the level-object Resource_Handler, from Data/General/System_Classes.txt
// (object_default_x/y/z_angle; defaults π/2, 0, 0 like the game).
Mat3 objectBaseMatrix(const GameFs& fs);

// A model ready to draw: one LOD of a trimesh config with its material list bound.
struct Model {
  TrimeshConfig trimesh;
  MaterialList materials;
  Mesh mesh;
  BindStats binding;
};

struct ObjectPart {
  MeshClass meshClass;
  Model model;
};

// Loads trimesh configs, .hx files (cached) and material lists through a GameFs.
class ModelLoader {
 public:
  explicit ModelLoader(const GameFs& fs, Mat3 base = Mat3::identity());
  // A loader for level objects: base = objectBaseMatrix(fs).
  static ModelLoader forLevelObjects(const GameFs& fs) { return ModelLoader(fs, objectBaseMatrix(fs)); }

  const Mat3& base() const noexcept { return base_; }

  // A parsed .hx file, cached by path; nullptr if missing or damaged (see lastError()).
  const HxFile* hxFile(std::string_view path);

  // Loads LOD `lod` (or the space model with lod = -1) of a trimesh config and binds the material
  // list (an empty or missing material list leaves the default material). nullopt on failure.
  std::optional<Model> load(std::string_view trimeshFile, std::string_view materialFile, int lod = 0);

  // Every mesh part of object type X that loads (LOD 0). Parts whose files are missing are skipped
  // and reported in lastError().
  std::vector<ObjectPart> loadObject(const ObjectClasses& classes, std::string_view type, int lod = 0);

  const std::string& lastError() const noexcept { return error_; }

 private:
  const GameFs& fs_;
  Mat3 base_;
  std::map<std::string, std::unique_ptr<HxFile>> hxCache_;  // key: lower-case path; null = failed
  std::string error_;
};

}  // namespace supreme::model
