#include "model/objects.hpp"

#include <algorithm>
#include <numbers>

#include "core/bytes.hpp"
#include "core/strings.hpp"
#include "core/vfs.hpp"

namespace supreme::model {

namespace {

Vec3 vec3(const config::Segment& s, const std::string& key) {
  const config::Value* v = s.find(key);
  if (!v) return {};
  return {static_cast<float>(v->at(0)), static_cast<float>(v->at(1)), static_cast<float>(v->at(2))};
}

std::optional<config::Segment> parseFile(const GameFs& fs, std::string_view path) {
  auto text = fs.readText(path);
  if (!text) return std::nullopt;
  try {
    return config::parse(*text);
  } catch (const config::ParseError&) {
    return std::nullopt;
  }
}

}  // namespace

std::optional<MeshClass> MeshClass::fromConfig(const config::Segment& s, std::string_view suffix) {
  const std::string sfx(suffix);
  MeshClass c;
  c.trimeshFile = s.string("trimesh_file" + sfx);
  if (c.trimeshFile.empty()) return std::nullopt;
  c.segmentName = s.name;
  c.materialFile = s.string("material_file" + sfx);
  c.textureAnimationFileList = s.string("texture_animation_file_list" + sfx);
  c.textureAnimationFrameDelta = static_cast<float>(s.number("texture_animation_frame_delta" + sfx));
  c.transparent = s.number("transparent" + sfx) != 0;
  c.twoSided = s.number("two_sided" + sfx) != 0;
  c.enableMelt = s.number("enable_melt" + sfx, 1) != 0;
  c.normalOffset = vec3(s, "normal_offset" + sfx);
  c.angleRandom = vec3(s, "angle_random" + sfx);
  c.locationOffset = vec3(s, "location_offset" + sfx);
  c.locationOffsetRandom = vec3(s, "location_offset_random" + sfx);
  c.scaleRandom = static_cast<float>(s.number("scale_random" + sfx));
  return c;
}

ObjectClasses ObjectClasses::load(const GameFs& fs, std::string_view weather) {
  ObjectClasses classes;
  if (auto general = parseFile(fs, "Data/General/Object_Classes.txt")) classes.add(std::move(*general), false);
  if (!weather.empty())
    if (auto w = parseFile(fs, "Data/General/" + std::string(weather) + "/Object_Classes.txt"))
      classes.add(std::move(*w), true);
  return classes;
}

void ObjectClasses::add(config::Segment file, bool override) {
  files_.push_back(std::make_unique<config::Segment>(std::move(file)));
  const std::vector<const config::Segment*> added = files_.back()->segments();
  if (override) {
    std::erase_if(order_, [&](const config::Segment* old) {
      return std::any_of(added.begin(), added.end(),
                         [&](const config::Segment* s) { return equalsIgnoreCase(s->name, old->name); });
    });
  }
  order_.insert(order_.end(), added.begin(), added.end());
}

std::vector<const config::Segment*> ObjectClasses::segments(std::string_view name) const {
  std::vector<const config::Segment*> out;
  for (const config::Segment* s : order_)
    if (equalsIgnoreCase(s->name, name)) out.push_back(s);
  return out;
}

const config::Segment* ObjectClasses::segment(std::string_view name) const {
  for (const config::Segment* s : order_)
    if (equalsIgnoreCase(s->name, name)) return s;
  return nullptr;
}

std::vector<MeshClass> ObjectClasses::meshClasses(std::string_view type) const {
  std::vector<MeshClass> out;
  if (const config::Segment* cls = classOf(type)) {
    if (auto c = MeshClass::fromConfig(*cls)) out.push_back(std::move(*c));
    if (auto c = MeshClass::fromConfig(*cls, "_2")) out.push_back(std::move(*c));
  }
  for (const config::Segment* s : segments(std::string(type) + "_Mesh"))
    if (auto c = MeshClass::fromConfig(*s)) out.push_back(std::move(*c));
  return out;
}

std::vector<MeshClass> ObjectClasses::flatMeshClasses(std::string_view type) const {
  std::vector<MeshClass> out;
  for (const config::Segment* s : segments(std::string(type) + "_2D_Mesh"))
    if (auto c = MeshClass::fromConfig(*s)) out.push_back(std::move(*c));
  return out;
}

std::vector<AnimatedMeshClass> ObjectClasses::animatedMeshClasses(std::string_view type) const {
  std::vector<AnimatedMeshClass> out;
  for (const config::Segment* s : segments(std::string(type) + "_Animated_Mesh"))
    if (auto c = AnimatedMeshClass::fromConfig(*s)) out.push_back(std::move(*c));
  return out;
}

std::map<int, std::string> ObjectClasses::animatedMeshTextures() const {
  std::map<int, std::string> out;
  for (const config::Segment* s : segments("Animated_Mesh_Texture")) {
    const std::string file = s->string("filename");
    if (!file.empty()) out[s->integer("idx")] = file;
  }
  return out;
}

std::vector<const config::Segment*> ObjectClasses::allSegments() const { return order_; }

bool isEditorMesh(const MeshClass& meshClass) {
  return toLowerAscii(meshClass.trimeshFile).find("/objects/editor_") != std::string::npos;
}

DrawKind drawKind(const ObjectClasses& classes, std::string_view type) {
  std::vector<MeshClass> parts = classes.meshClasses(type);
  for (MeshClass& c : classes.flatMeshClasses(type)) parts.push_back(std::move(c));
  if (std::any_of(parts.begin(), parts.end(), [](const MeshClass& c) { return !isEditorMesh(c); })) return DrawKind::Mesh;
  if (!classes.animatedMeshClasses(type).empty()) return DrawKind::Animated;
  if (!parts.empty() || classes.classOf(type)) return DrawKind::EditorOnly;
  return DrawKind::Missing;
}

Mat3 objectBaseMatrix(const GameFs& fs) {
  constexpr double kDefaultX = std::numbers::pi * 0.5;
  double x = kDefaultX, y = 0, z = 0;
  if (auto sys = parseFile(fs, "Data/General/System_Classes.txt")) {
    if (const config::Segment* rh = sys->segment("Resource_Handler")) {
      x = rh->number("object_default_x_angle", kDefaultX);
      y = rh->number("object_default_y_angle", 0);
      z = rh->number("object_default_z_angle", 0);
    }
  }
  return rotXYZ(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
}

ModelLoader::ModelLoader(const GameFs& fs, Mat3 base) : fs_(fs), base_(base) {}

const HxFile* ModelLoader::hxFile(std::string_view path) {
  auto real = fs_.resolve(path);
  if (!real) {
    error_ = "missing .hx file: " + std::string(path);
    return nullptr;
  }
  const std::string key = real->string();
  auto it = hxCache_.find(key);
  if (it == hxCache_.end()) {
    std::unique_ptr<HxFile> file;
    if (auto bytes = readFileBytes(*real)) {
      try {
        file = std::make_unique<HxFile>(HxFile::parse(*bytes));
      } catch (const FormatError& e) {
        error_ = std::string(path) + ": " + e.what();
      }
    } else {
      error_ = "cannot read " + std::string(path);
    }
    it = hxCache_.emplace(key, std::move(file)).first;
  }
  return it->second.get();
}

std::optional<Model> ModelLoader::load(std::string_view trimeshFile, std::string_view materialFile, int lod) {
  Model model;
  auto trimesh = TrimeshConfig::load(fs_, trimeshFile, &error_);
  if (!trimesh) return std::nullopt;
  model.trimesh = std::move(*trimesh);
  if (model.trimesh.hxFile.empty()) {
    error_ = std::string(trimeshFile) + ": hx_file not defined";
    return std::nullopt;
  }
  const HxFile* hx = hxFile(model.trimesh.hxFile);
  if (!hx) return std::nullopt;

  std::string meshName;
  if (lod < 0)
    meshName = model.trimesh.spaceModel;
  else if (lod < TrimeshConfig::kMaxLods && model.trimesh.lods[static_cast<std::size_t>(lod)].defined())
    meshName = model.trimesh.lods[static_cast<std::size_t>(lod)].meshName;
  if (meshName.empty()) {
    error_ = std::string(trimeshFile) + ": no mesh for LOD " + std::to_string(lod);
    return std::nullopt;
  }
  const HxMesh* mesh = hx->findMesh(meshName);
  if (!mesh) {
    error_ = std::string(trimeshFile) + ": mesh " + meshName + " is not in " + model.trimesh.hxFile;
    return std::nullopt;
  }

  MeshOptions options;
  options.scale = model.trimesh.scale;
  options.base = base_;
  options.smoothing = lod >= 0;  // space models import with smoothing off
  model.mesh = buildMesh(*hx, *mesh, options);

  // An empty or missing list leaves the default material (formats-models.md §3.4).
  if (!materialFile.empty()) {
    std::string matError;
    if (auto list = MaterialList::load(fs_, materialFile, &matError)) model.materials = std::move(*list);
  }
  model.binding = bindMaterials(model.mesh, model.materials);
  return model;
}

std::vector<ObjectPart> ModelLoader::loadObject(const ObjectClasses& classes, std::string_view type, int lod) {
  std::vector<ObjectPart> parts;
  std::string errors;
  for (MeshClass& c : classes.meshClasses(type)) {
    if (auto model = load(c.trimeshFile, c.materialFile, lod)) {
      parts.push_back({std::move(c), std::move(*model)});
    } else {
      if (!errors.empty()) errors += "; ";
      errors += error_;
    }
  }
  error_ = std::move(errors);
  return parts;
}

std::vector<ObjectPart> ModelLoader::loadFlatObject(const ObjectClasses& classes, std::string_view type) {
  std::vector<ObjectPart> parts;
  std::string errors;
  for (MeshClass& c : classes.flatMeshClasses(type)) {
    if (auto model = load(c.trimeshFile, c.materialFile, 0)) {
      parts.push_back({std::move(c), std::move(*model)});
    } else {
      if (!errors.empty()) errors += "; ";
      errors += error_;
    }
  }
  error_ = std::move(errors);
  return parts;
}

std::optional<AnimatedPart> ModelLoader::loadAnimated(const AnimatedMeshClass& meshClass, int frame) {
  AnimatedPart part;
  part.meshClass = meshClass;
  auto morph = MorphData::load(fs_, meshClass.morphDataFile, meshClass.objectName, &error_);
  if (!morph) return std::nullopt;
  part.morph = std::move(*morph);
  std::string meshName = part.morph.defaultMeshName;
  if (frame >= 0) {
    const MorphSequence* seq = part.morph.sequence(meshClass.sequenceName);
    if (!seq || static_cast<std::size_t>(frame) >= seq->frames.size()) {
      error_ = meshClass.morphDataFile + ": no frame " + std::to_string(frame) + " in " + meshClass.sequenceName;
      return std::nullopt;
    }
    meshName = seq->frames[static_cast<std::size_t>(frame)].meshName;
  }
  const HxFile* hx = hxFile(part.morph.hxFile);
  if (!hx) return std::nullopt;
  const HxMesh* mesh = hx->findMesh(meshName);
  if (!mesh) {
    error_ = meshClass.morphDataFile + ": mesh " + meshName + " is not in " + part.morph.hxFile;
    return std::nullopt;
  }
  MeshOptions options;
  options.scale = part.morph.scale;
  options.base = base_;
  part.mesh = buildMesh(*hx, *mesh, options);
  part.binding = bindMaterials(part.mesh, part.morph.materials);
  return part;
}

std::vector<AnimatedPart> ModelLoader::loadAnimatedObject(const ObjectClasses& classes, std::string_view type) {
  std::vector<AnimatedPart> parts;
  std::string errors;
  for (const AnimatedMeshClass& c : classes.animatedMeshClasses(type)) {
    if (auto part = loadAnimated(c)) {
      parts.push_back(std::move(*part));
    } else {
      if (!errors.empty()) errors += "; ";
      errors += error_;
    }
  }
  error_ = std::move(errors);
  return parts;
}

}  // namespace supreme::model
