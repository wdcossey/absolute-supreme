#pragma once
// One call that loads a whole level variant (docs/research/formats-levels.md section 2):
//
//   Level_Data.txt -> Ground_Mesh_Resource.ground_resource_file -> Resource_Config.txt
//        -> terrain (.bin or TGA, minus height_delta.bin), material maps, Land_Materials + configs
//   Light_Class.shadow_map_file + ".bin" -> baked shadow map
//   <course>/Object_Data.txt (placed on the terrain), <course>/AI_Paths
//
// Errors that stop the game (missing Level_Data or terrain, malformed files, wrong-size delta) throw
// LevelError naming the file. Things the game tolerates (wrong-size or missing shadow map, missing
// material maps or optional files) are collected in Level::warnings.
#include <array>
#include <optional>
#include <string>

#include "core/vfs.hpp"
#include "level/ai_paths.hpp"
#include "level/discovery.hpp"
#include "level/materials.hpp"
#include "level/objects.hpp"
#include "level/settings.hpp"
#include "level/shadow.hpp"
#include "level/terrain.hpp"
#include "level/types.hpp"

namespace supreme::level {

struct Level {
  LevelRef ref;
  ConfigDoc levelData;  // the parsed Level_Data.txt

  GroundMeshResource groundMesh;
  LightSettings light;
  std::optional<EnvironmentCube> environmentCube;
  std::optional<MapSettings> map;

  // The resource config, normally the file Ground_Mesh_Resource names. SPECIAL's old layout may carry
  // the keys inline in Ground_Mesh_Resource instead (resourceConfigInline, then the path is empty).
  std::string resourceConfigPath;
  bool resourceConfigInline = false;
  ConfigDoc resourceConfigDoc;
  ResourceConfig resource;

  Terrain terrain;
  ShadowMap shadow;
  // Level 0 and the three mips; nullopt where the file is missing (SPECIAL has none).
  std::array<std::optional<MaterialMap>, 4> materialMaps;
  LandMaterials landMaterials;
  Objects objects;
  AiPaths ai;

  Warnings warnings;

  // Ground height (world y, down-positive) at world (x, z).
  double ground(double x, double z) const { return terrain.sample(x, z); }
};

// Loads everything. Throws LevelError on fatal problems.
Level loadLevel(const GameFs& fs, const LevelRef& ref);

}  // namespace supreme::level
