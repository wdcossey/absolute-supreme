#include "model/material.hpp"

#include "core/strings.hpp"
#include "core/vfs.hpp"

namespace supreme::model {

namespace {

bool flag(const config::Segment& s, std::string_view key, bool fallback) {
  const config::Value* v = s.find(key);
  return v && v->isNumber() ? v->real != 0 : fallback;
}

bool usable(const std::string& path) { return !path.empty() && !equalsIgnoreCase(path, "not_defined"); }

void collect(const config::Segment& seg, std::vector<MaterialDef>& out) {
  for (const config::Entry& e : seg.entries) {
    if (!e.isSegment()) continue;
    const std::string& name = e.segment->name;
    if (equalsIgnoreCase(name, "material"))
      out.push_back(MaterialDef::fromConfig(*e.segment));
    else if (equalsIgnoreCase(name, "mat_list") || equalsIgnoreCase(name, "material_list"))
      collect(*e.segment, out);
  }
}

std::optional<config::Segment> parseFile(const GameFs& fs, std::string_view path, std::string* error) {
  auto text = fs.readText(path);
  if (!text) {
    if (error) *error = "missing file: " + std::string(path);
    return std::nullopt;
  }
  try {
    return config::parse(*text);
  } catch (const config::ParseError& e) {
    if (error) *error = std::string(path) + ": " + e.what();
    return std::nullopt;
  }
}

}  // namespace

MaterialDef MaterialDef::fromConfig(const config::Segment& s) {
  MaterialDef m;
  m.name = s.string("material_name", "not_defined");
  m.typeName = s.string("material_type", "normal");
  if (equalsIgnoreCase(m.typeName, "transparent"))
    m.type = MaterialType::Transparent;
  else if (equalsIgnoreCase(m.typeName, "additive"))
    m.type = MaterialType::Additive;
  else
    m.type = MaterialType::Normal;  // "normal"; anything else is treated the same [I]
  m.texture = s.string("texture");
  m.envmapTexture = s.string("envmap_texture");
  m.additiveTexture = s.string("additive_texture");
  m.texFormat = s.string("tex_format", "not_defined");
  m.envmapTexFormat = s.string("envmap_tex_format", "not_defined");
  m.texWidth = s.integer("tex_width", 0);
  m.texHeight = s.integer("tex_height", 0);
  m.envmapTexWidth = s.integer("envmap_tex_width", 0);
  m.envmapTexHeight = s.integer("envmap_tex_height", 0);
  m.texSizeCritical = flag(s, "tex_size_critical", false);
  m.envmapTexSizeCritical = flag(s, "envmap_tex_size_critical", false);
  m.mipmap = flag(s, "material_mipmap", true);
  m.overlay = flag(s, "overlay", false);
  m.alphaTest = flag(s, "alpha_test", false);
  m.additiveEnvmap = flag(s, "additive_envmap", false);

  using namespace shader_flags;
  const MaterialPass base{m.texture, m.texFormat, m.texWidth, m.texHeight, false, 0};
  switch (m.type) {
    case MaterialType::Normal: {
      MaterialPass p = base;
      p.flags = kTextured;
      m.passes.push_back(p);
      if (usable(m.envmapTexture))
        m.passes.push_back({m.envmapTexture, m.envmapTexFormat, m.envmapTexWidth, m.envmapTexHeight, true, kEnvironment});
      break;
    }
    case MaterialType::Transparent: {
      MaterialPass p = base;
      p.flags = kTransparent;
      m.passes.push_back(p);
      break;
    }
    case MaterialType::Additive: {
      MaterialPass p = base;
      p.texture = m.additiveTexture;
      p.environmentMapped = m.additiveEnvmap;
      p.flags = kEnvironment;
      m.passes.push_back(p);
      break;
    }
  }
  if (m.overlay) m.passes.front().flags |= kOverlay;
  if (m.alphaTest) m.passes.front().flags |= kAlphaTest;
  return m;
}

std::vector<std::string> MaterialDef::texturePaths() const {
  std::vector<std::string> out;
  for (const std::string* p : {&texture, &envmapTexture, &additiveTexture})
    if (usable(*p)) out.push_back(*p);
  return out;
}

MaterialList MaterialList::fromConfig(const config::Segment& root) {
  MaterialList list;
  collect(root, list.materials);
  return list;
}

std::optional<MaterialList> MaterialList::load(const GameFs& fs, std::string_view path, std::string* error) {
  auto root = parseFile(fs, path, error);
  if (!root) return std::nullopt;
  MaterialList list = fromConfig(*root);
  if (list.empty()) {
    // menu_character_cnf.txt: mat_list = "data/characters/<name>/plrmshcnf.txt";
    const config::Value* ref = root->find("mat_list");
    if (ref && !ref->isList() && !ref->str().empty()) {
      auto other = parseFile(fs, ref->str(), error);
      if (!other) return std::nullopt;
      list = fromConfig(*other);
    }
  }
  return list;
}

int MaterialList::find(std::string_view name) const noexcept {
  for (std::size_t i = 0; i < materials.size(); ++i)
    if (equalsIgnoreCase(materials[i].name, name)) return static_cast<int>(i);
  return -1;
}

BindStats bindMaterials(Mesh& mesh, const MaterialList& list) {
  BindStats stats;
  for (MeshGroup& g : mesh.groups) {
    if (list.empty()) {
      g.material = -1;
      ++stats.noList;
      continue;
    }
    g.material = list.find(g.hxBindingName);
    if (g.material >= 0) {
      ++stats.byName;
    } else {
      g.material = 0;
      ++stats.fallback;
    }
  }
  return stats;
}

}  // namespace supreme::model
