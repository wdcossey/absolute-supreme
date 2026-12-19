#include "level/level.hpp"

#include <algorithm>
#include <string>

#include "core/config.hpp"
#include "level/files.hpp"

namespace supreme::level {

namespace {

constexpr const char* kDetailConfig = "Data/Detail_Config.txt";

void loadResourceConfig(const GameFs& fs, const config::Segment* groundMesh, Level& level) {
  const std::string& path = level.groundMesh.groundResourceFile;
  if (ConfigDoc doc = loadOptionalConfig(fs, path)) {
    level.resourceConfigPath = path;
    level.resourceConfigDoc = doc;
    level.resource = readResourceConfig(*doc);
    return;
  }
  // SPECIAL's old Level_Data layout: the resource keys inline in Ground_Mesh_Resource.
  if (groundMesh && groundMesh->has("height_map_pixel_size")) {
    level.resourceConfigInline = true;
    level.resource = readResourceConfig(*groundMesh);
    return;
  }
  throw LevelError(path.empty() ? level.ref.levelDataPath() : path, "ground resource file not found");
}

void loadShadow(const GameFs& fs, Level& level) {
  int w = 0, h = 0;
  expectedShadowSize(level.terrain, w, h);
  const std::string path = level.light.shadowMapPath();
  if (auto bytes = fs.readBytes(path)) {
    level.shadow = withPath(path, [&] { return decodeShadowMap(*bytes, w, h); });
    if (level.shadow.status == ShadowMap::Status::WrongSize)
      level.warnings.push_back(path + ": shadow map is " + std::to_string(level.shadow.fileWidth) + "x" +
                               std::to_string(level.shadow.fileHeight) + ", expected " + std::to_string(w) + "x" +
                               std::to_string(h) + "; ignored (no baked shadows), as in the game");
  } else {
    level.shadow = emptyShadowMap(w, h);
    level.warnings.push_back(path + ": shadow map missing (the game generates it on first run); no baked shadows");
  }
  level.shadow.path = path;
}

void loadMaterials(const GameFs& fs, Level& level) {
  const ResourceConfig& rc = level.resource;
  int maxId = -1;
  if (rc.materialBinaryMap.empty()) {
    level.warnings.push_back(level.ref.name() + ": no material_binary_map in the resource config");
  } else {
    for (int lv = 0; lv < 4; ++lv) {
      const std::string path = materialMapPath(rc.materialBinaryMap, lv);
      auto bytes = fs.readBytes(path);
      if (!bytes) {
        level.warnings.push_back(path + ": material map missing");
        continue;
      }
      MaterialMap m = withPath(path, [&] { return decodeMaterialMap(*bytes); });
      int px = 0, pz = 0;
      // material_map_scale is {x, z, _}.
      expectedMaterialPatches(level.terrain.width(), level.terrain.height(), rc.materialMapScale.x,
                              rc.materialMapScale.y, lv, px, pz);
      if (m.patchesX != px || m.patchesZ != pz)
        level.warnings.push_back(path + ": " + std::to_string(m.patchesX) + "x" + std::to_string(m.patchesZ) +
                                 " patches, expected " + std::to_string(px) + "x" + std::to_string(pz));
      for (std::size_t i = 0; i < m.m0.size(); ++i) maxId = std::max({maxId, int{m.m0[i]}, int{m.m1[i]}});
      level.materialMaps[lv] = std::move(m);
    }
  }
  if (!rc.materialsFile.empty()) {
    level.landMaterials = loadLandMaterials(fs, rc.materialsFile, level.warnings);
  } else {
    level.warnings.push_back(level.ref.name() + ": no materials_file in the resource config");
  }
  if (maxId >= static_cast<int>(level.landMaterials.materials.size()))
    level.warnings.push_back(rc.materialBinaryMap + ": material id " + std::to_string(maxId) + " but only " +
                             std::to_string(level.landMaterials.materials.size()) + " land materials");
}

PlacementOffset readPlacementOffset(const GameFs& fs) {
  PlacementOffset off;
  if (ConfigDoc detail = loadOptionalConfig(fs, kDetailConfig)) {
    off.x = readFloat(*detail, "object_location_offset_x");
    off.z = readFloat(*detail, "object_location_offset_z");
  }
  return off;
}

}  // namespace

Level loadLevel(const GameFs& fs, const LevelRef& ref) {
  Level level;
  level.ref = ref;
  const std::string ldPath = ref.levelDataPath();
  level.levelData = loadConfig(fs, ldPath);
  const config::Segment& ld = *level.levelData;

  const config::Segment* groundMesh = ld.segment("Ground_Mesh_Resource");
  if (groundMesh)
    level.groundMesh = readGroundMeshResource(*groundMesh);
  else
    level.warnings.push_back(ldPath + ": no Ground_Mesh_Resource segment, using the defaults");
  if (const config::Segment* light = ld.segment("Light_Class"))
    level.light = readLightSettings(*light);
  else
    level.warnings.push_back(ldPath + ": no Light_Class segment, using the defaults");
  if (const config::Segment* cube = ld.segment("Environment_Cube")) level.environmentCube = readEnvironmentCube(*cube);
  if (const config::Segment* map = ld.segment("Map")) level.map = readMapSettings(*map);

  loadResourceConfig(fs, groundMesh, level);
  level.terrain = loadTerrain(fs, level.resource, level.warnings);
  loadShadow(fs, level);
  loadMaterials(fs, level);

  const std::string odPath = ref.objectDataPath();
  if (ConfigDoc od = loadOptionalConfig(fs, odPath))
    level.objects = readObjects(od, level.terrain, readPlacementOffset(fs));
  else
    level.warnings.push_back(odPath + ": Object_Data missing, no objects");

  level.ai = loadAiPaths(fs, ref.aiPathsDir());
  return level;
}

}  // namespace supreme::level
