#pragma once
// The settings segments of Level_Data.txt and the course's Resource_Config.txt
// (docs/research/formats-levels.md sections 3 and 4.1). Readers take a parsed config segment and
// apply the game's defaults for absent keys; unknown keys are ignored, as in the game.
#include <array>
#include <string>
#include <vector>

#include "level/types.hpp"

namespace supreme::level {

// Light_Class (reader at Supreme_Game.dll 0x100dd570).
struct LightSettings {
  float ambientIntensity = 0;
  Vec3 ambientColor;  // RGB 0..1, multiplied by ambientIntensity when applied
  float attenuationLimit = 0;
  Vec3 sunDirection;  // points towards the sun (y < 0 = up), not normalised
  Vec3 sunColor;
  float sunIntensity = 0;
  Vec3 sunShadowColor;
  std::string shadowMapFile = "Shadow_Map.qua";  // as written
  Vec3 backgroundColor;
  std::string lightConfig = "Not_defined";
  Vec3 fogColor;
  float fogStart = 700;
  float fogEnd = 1400;

  // The file the game opens: shadow_map_file + ".bin".
  std::string shadowMapPath() const { return shadowMapFile + ".bin"; }
};

// Environment_Cube: the sky box (only the references; the cube files are read elsewhere).
struct EnvironmentCube {
  std::string envCubeFile;  // cube.txt
  std::string envCubeMat;   // <weather>/cube_matlist.txt
  std::string type;
  float perspScale = 0;
};

// Ground_Mesh_Resource (reader 0x100b40a0).
struct GroundMeshResource {
  static constexpr const char* kDefaultResourceFile = "Data/Levels/Trackside_Hotels/Resource_Config.txt";

  std::string groundResourceFile = kDefaultResourceFile;
  // LOD ring distances. The game reads them from keys spelled `_distance_N__` (leading underscore);
  // most files write `distance_N__` or `distance_N_`, which the game ignores, so those levels run
  // on these defaults. We reproduce that.
  std::array<float, 5> distances{20, 40, 60, 90, 110};
  float uTiling = 8, vTiling = 8;
  int losXStep = 2, losZStep = 2;
  int maxPolygonsPerLine = 1024;
  // Keys in this segment that look like ring distances but that the game does not read.
  std::vector<std::string> ignoredDistanceKeys;
};

// Map: the minimap's placement on screen (fractions of the screen [I]).
struct MapSettings {
  float rightXLoc = 0, bottomYLoc = 0, size = 0, itemSize = 0;
  std::string textureFormat;
};

// Resource_Config.txt (reader 0x100bbdd0). SPECIAL's old Level_Data layout carries the same keys
// inline in Ground_Mesh_Resource.
struct ResourceConfig {
  std::string materialsFile;          // Land_Materials.txt
  Vec3 materialMapScale{2, 2, 0};     // {x, z, _}: material texels per height cell along x and z
  std::string materialBinaryMap;      // Material_Map.bin; mips append "1", "2", "3"
  std::string illegalAreaFile;
  float illegalAreaWeightThreshold = 0;
  float heightMapPixelSize = 1;       // ps: world units per height cell
  std::string binaryMapFile;          // float grid; takes priority when set
  float binaryMapScale = 1;
  std::string profileMapFile;         // coarse height TGA (bilinear over the grid)
  Vec3 profileMapRange{0, -500, 0};   // {r0, r1, _}
  std::string heightMapFile;          // detail height TGA; defines the grid size
  Vec3 heightMapRange{0, -50, 0};
  std::string heightMapDeltaFile = "height_delta.bin";
};

LightSettings readLightSettings(const config::Segment& lightClass);
EnvironmentCube readEnvironmentCube(const config::Segment& cube);
GroundMeshResource readGroundMeshResource(const config::Segment& groundMesh);
MapSettings readMapSettings(const config::Segment& map);
ResourceConfig readResourceConfig(const config::Segment& root);

}  // namespace supreme::level
