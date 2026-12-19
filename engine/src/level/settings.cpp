#include "level/settings.hpp"

#include <string_view>

#include "core/config.hpp"
#include "core/strings.hpp"

namespace supreme::level {

LightSettings readLightSettings(const config::Segment& s) {
  LightSettings l;
  l.ambientIntensity = readFloat(s, "ambient_intensity", l.ambientIntensity);
  l.ambientColor = readVec3(s, "ambient_color", l.ambientColor);
  l.attenuationLimit = readFloat(s, "attenuation_limit", l.attenuationLimit);
  l.sunDirection = readVec3(s, "sun_direction", l.sunDirection);
  l.sunColor = readVec3(s, "sun_color", l.sunColor);
  l.sunIntensity = readFloat(s, "sun_intensity", l.sunIntensity);
  l.sunShadowColor = readVec3(s, "sun_shadow_color", l.sunShadowColor);
  l.shadowMapFile = s.string("shadow_map_file", l.shadowMapFile);
  l.backgroundColor = readVec3(s, "background_color", l.backgroundColor);
  l.lightConfig = s.string("light_config", l.lightConfig);
  l.fogColor = readVec3(s, "fog_color", l.fogColor);
  l.fogStart = readFloat(s, "fog_start", l.fogStart);
  l.fogEnd = readFloat(s, "fog_end", l.fogEnd);
  return l;
}

EnvironmentCube readEnvironmentCube(const config::Segment& s) {
  EnvironmentCube c;
  c.envCubeFile = s.string("env_cube_file");
  c.envCubeMat = s.string("env_cube_mat");
  c.type = s.string("type");
  c.perspScale = readFloat(s, "persp_scale", c.perspScale);
  return c;
}

GroundMeshResource readGroundMeshResource(const config::Segment& s) {
  GroundMeshResource g;
  g.groundResourceFile = s.string("ground_resource_file", g.groundResourceFile);
  static constexpr const char* kKeys[5] = {"_distance_1__", "_distance_2__", "_distance_3__", "_distance_4__",
                                           "_distance_5__"};
  for (int i = 0; i < 5; ++i) g.distances[i] = readFloat(s, kKeys[i], g.distances[i]);
  g.uTiling = readFloat(s, "u_tiling", g.uTiling);
  g.vTiling = readFloat(s, "v_tiling", g.vTiling);
  g.losXStep = readInt(s, "los_x_step", g.losXStep);
  g.losZStep = readInt(s, "los_z_step", g.losZStep);
  g.maxPolygonsPerLine = readInt(s, "max_polygons_per_line", g.maxPolygonsPerLine);
  for (const config::Entry& e : s.entries) {
    if (e.isSegment()) continue;
    const std::string key = toLowerAscii(e.key);
    if (key.find("distance") == std::string::npos) continue;
    bool read = false;
    for (const char* k : kKeys) read = read || key == k;
    if (!read) g.ignoredDistanceKeys.push_back(e.key);
  }
  return g;
}

MapSettings readMapSettings(const config::Segment& s) {
  MapSettings m;
  m.rightXLoc = readFloat(s, "right_x_loc");
  m.bottomYLoc = readFloat(s, "bottom_y_loc");
  m.size = readFloat(s, "size");
  m.itemSize = readFloat(s, "item_size");
  m.textureFormat = s.string("texture_format");
  return m;
}

ResourceConfig readResourceConfig(const config::Segment& s) {
  ResourceConfig r;
  r.materialsFile = s.string("materials_file");
  r.materialMapScale = readVec3(s, "material_map_scale", r.materialMapScale);
  r.materialBinaryMap = s.string("material_binary_map");
  r.illegalAreaFile = s.string("illegal_area_file");
  r.illegalAreaWeightThreshold = readFloat(s, "illegal_area_weight_threshold", r.illegalAreaWeightThreshold);
  r.heightMapPixelSize = readFloat(s, "height_map_pixel_size", r.heightMapPixelSize);
  r.binaryMapFile = s.string("binary_map_file");
  r.binaryMapScale = readFloat(s, "binary_map_scale", r.binaryMapScale);
  r.profileMapFile = s.string("profile_map_file");
  r.profileMapRange = readVec3(s, "profile_map_range", r.profileMapRange);
  r.heightMapFile = s.string("height_map_file");
  r.heightMapRange = readVec3(s, "height_map_range", r.heightMapRange);
  r.heightMapDeltaFile = s.string("height_map_delta_file", r.heightMapDeltaFile);
  return r;
}

}  // namespace supreme::level
