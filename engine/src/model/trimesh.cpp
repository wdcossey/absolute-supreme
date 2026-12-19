#include "model/trimesh.hpp"

#include "core/strings.hpp"
#include "core/vfs.hpp"

namespace supreme::model {

namespace {

Vec3 vec3(const config::Segment& s, std::string_view key, Vec3 fallback) {
  const config::Value* v = s.find(key);
  if (!v) return fallback;
  if (v->isNumber()) {  // a scalar counts as uniform [I: no shipped trimesh config does this]
    const float f = static_cast<float>(v->real);
    return {f, f, f};
  }
  if (!v->isList()) return fallback;
  return {static_cast<float>(v->at(0, fallback.x)), static_cast<float>(v->at(1, fallback.y)),
          static_cast<float>(v->at(2, fallback.z))};
}

std::string key(std::string_view a, int i, std::string_view b = {}) {
  return std::string(a) + std::to_string(i) + std::string(b);
}

}  // namespace

bool TrimeshLod::defined() const noexcept { return !meshName.empty() && !equalsIgnoreCase(meshName, "not_defined"); }

int TrimeshConfig::lodCount() const noexcept {
  int n = 0;
  while (n < kMaxLods && lods[static_cast<std::size_t>(n)].defined()) ++n;
  return n;
}

TrimeshConfig TrimeshConfig::fromConfig(const config::Segment& s) {
  TrimeshConfig c;
  c.hxFile = s.string("hx_file");
  for (int i = 0; i < kMaxLods; ++i) {
    TrimeshLod& lod = c.lods[static_cast<std::size_t>(i)];
    lod.meshName = s.string(key("hx_mesh_name_lod", i), "not_defined");
    lod.sizeInPixels = static_cast<float>(s.number(key("lod_", i, "_size_in_pixels")));
    lod.ambientCoeff = static_cast<float>(s.number(key("lod_", i, "_ambient_coeff")));
    lod.sunCoeff = static_cast<float>(s.number(key("lod_", i, "_sun_coeff")));
    lod.faceToSun = s.number(key("lod_", i, "_face_to_sun")) != 0;
    lod.baseColor = vec3(s, key("lod_", i, "_base_color"), {});
  }
  c.spaceModel = s.string("hx_mesh_name_space_model");
  c.scale = vec3(s, "scale", c.scale);
  c.minimumVisibleSize = static_cast<float>(s.number("minimum_visible_size_in_pixels"));
  c.alignToCamera = s.number("align_to_camera") != 0;
  return c;
}

std::optional<TrimeshConfig> TrimeshConfig::load(const GameFs& fs, std::string_view path, std::string* error) {
  auto text = fs.readText(path);
  if (!text) {
    if (error) *error = "missing file: " + std::string(path);
    return std::nullopt;
  }
  try {
    return fromConfig(config::parse(*text));
  } catch (const config::ParseError& e) {
    if (error) *error = std::string(path) + ": " + e.what();
    return std::nullopt;
  }
}

CharacterMeshConfig CharacterMeshConfig::fromConfig(const config::Segment& root) {
  CharacterMeshConfig c;
  const config::Segment* skin = root.segment("skin");
  const config::Segment& s = skin ? *skin : root;
  const std::string meshFile = s.string("mesh_file"), skinFile = s.string("skin_file");
  for (int i = 0; i < kMaxLods; ++i) {
    CharacterLod lod;
    lod.index = i;
    lod.meshFile = s.string(key("mesh_file_lod", i), meshFile);
    lod.skinFile = s.string(key("skin_file_lod", i), skinFile);
    lod.meshName = s.string(key("skin_mesh_name_lod", i), i == 0 ? s.string("skin_mesh_name") : std::string());
    lod.skinName = s.string(key("skin_name_lod", i), i == 0 ? s.string("skin_name") : std::string());
    lod.visiblePixelRadius = static_cast<float>(s.number(key("visible_pixel_radius_lod", i)));
    if (!lod.meshFile.empty() && !lod.skinFile.empty() && !lod.meshName.empty() && !lod.skinName.empty())
      c.lods.push_back(std::move(lod));
  }
  c.boneFile = root.string("bone_file");
  if (const config::Value* m = root.find("mat_list"); m && !m->isList()) c.matListFile = m->str();
  return c;
}

}  // namespace supreme::model
