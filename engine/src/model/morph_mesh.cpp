#include "model/morph_mesh.hpp"

#include "core/strings.hpp"
#include "core/vfs.hpp"

namespace supreme::model {

std::optional<AnimatedMeshClass> AnimatedMeshClass::fromConfig(const config::Segment& s) {
  AnimatedMeshClass c;
  c.morphDataFile = s.string("morph_data_file");
  if (c.morphDataFile.empty()) return std::nullopt;
  c.segmentName = s.name;
  c.objectName = s.string("object_name");
  c.sequenceName = s.string("sequence_name");
  c.scale = static_cast<float>(s.number("scale", c.scale));
  c.speed = static_cast<float>(s.number("speed", c.speed));
  c.texIdx = s.integer("tex_idx", c.texIdx);
  return c;
}

const MorphSequence* MorphData::sequence(std::string_view name) const noexcept {
  for (const MorphSequence& s : sequences)
    if (equalsIgnoreCase(s.name, name)) return &s;
  return nullptr;
}

std::optional<MorphData> MorphData::fromConfig(const config::Segment& root, std::string_view objectName) {
  const config::Segment* object = nullptr;
  for (const config::Segment* settings : root.segments("settings"))
    if ((object = settings->segment(objectName))) break;
  if (!object) return std::nullopt;
  MorphData d;
  d.objectName = std::string(objectName);
  if (const config::Segment* mesh = object->segment("mesh")) {
    d.hxFile = mesh->string("hx_name");
    d.defaultMeshName = mesh->string("default_mesh_name");
    if (const config::Value* sc = mesh->find("scale")) {
      if (sc->isList())
        d.scale = {static_cast<float>(sc->at(0, 0.01)), static_cast<float>(sc->at(1, 0.01)),
                   static_cast<float>(sc->at(2, 0.01))};
      else if (sc->isNumber())
        d.scale = {static_cast<float>(sc->real), static_cast<float>(sc->real), static_cast<float>(sc->real)};
    }
  }
  if (d.hxFile.empty()) return std::nullopt;
  if (const config::Segment* list = object->segment("material_list")) d.materials = MaterialList::fromConfig(*list);

  for (const config::Segment* seq : root.segments("sequence")) {
    MorphSequence s;
    if (const config::Segment* settings = seq->segment("settings")) {
      s.name = settings->string("name");
      s.hxFile = settings->string("hx_name");
    }
    for (const config::Segment* frame : seq->segments("frame")) {
      MorphFrame f;
      if (const config::Segment* part = frame->segment(objectName)) f.meshName = part->string("mesh_name");
      if (const config::Segment* general = frame->segment("general"))
        f.weight = static_cast<float>(general->number("weight", 1.0));
      if (!f.meshName.empty()) s.frames.push_back(std::move(f));
    }
    d.sequences.push_back(std::move(s));
  }
  return d;
}

std::optional<MorphData> MorphData::load(const GameFs& fs, std::string_view path, std::string_view objectName,
                                         std::string* error) {
  auto text = fs.readText(path);
  if (!text) {
    if (error) *error = "missing morph data file: " + std::string(path);
    return std::nullopt;
  }
  try {
    auto data = fromConfig(config::parse(*text), objectName);
    if (!data && error) *error = std::string(path) + ": no settings for " + std::string(objectName);
    return data;
  } catch (const config::ParseError& e) {
    if (error) *error = std::string(path) + ": " + e.what();
    return std::nullopt;
  }
}

}  // namespace supreme::model
