#include "anim/character.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <utility>

#include "core/bytes.hpp"
#include "core/strings.hpp"
#include "model/hx.hpp"

namespace supreme::anim {

namespace {

model::Vec3 vec3(const config::Value* v, model::Vec3 fallback) {
  if (!v || !v->isList() || v->list.size() < 3) return fallback;
  return {static_cast<float>(v->at(0)), static_cast<float>(v->at(1)), static_cast<float>(v->at(2))};
}

model::Vec3 normalized(model::Vec3 v) {
  const float l = model::length(v);
  return l > 0.0f ? v * (1.0f / l) : v;
}

// The folder of a game-relative path ("data/characters/karl/plrmshcnf.txt" -> "karl").
std::string folderName(std::string_view path) {
  const std::size_t slash = path.find_last_of("/\\");
  if (slash == std::string_view::npos) return {};
  const std::string_view dir = path.substr(0, slash);
  const std::size_t prev = dir.find_last_of("/\\");
  return std::string(prev == std::string_view::npos ? dir : dir.substr(prev + 1));
}

model::SkinFile loadSkinFile(const GameFs& fs, std::string_view path) {
  auto bytes = fs.readBytes(path);
  if (!bytes) throw LoadError("missing file " + std::string(path));
  try {
    return model::SkinFile::parse(*bytes);
  } catch (const FormatError& e) {
    throw FormatError(std::string(path) + ": " + e.what());
  }
}

}  // namespace

PlayerConfig PlayerConfig::parse(const config::Segment& root) {
  PlayerConfig c;
  c.name = root.string("player_name");
  c.uniformScale = static_cast<float>(root.number("uniform_scale", c.uniformScale));
  c.boardOffset = vec3(root.find("board_offset"), c.boardOffset);
  c.boardScale = vec3(root.find("board_scale"), c.boardScale);
  return c;
}

BoardConfig BoardConfig::parse(const config::Segment& root) {
  BoardConfig c;
  c.triFile = root.string("tri_file");
  c.matFile = root.string("mat_file");
  c.rotateX = static_cast<float>(root.number("rotate_x"));
  c.rotateY = static_cast<float>(root.number("rotate_y"));
  c.rotateZ = static_cast<float>(root.number("rotate_z"));
  c.yOffset = static_cast<float>(root.number("y_offset"));
  return c;
}

BoundSkin bindSkin(const model::SkinFile& file, const model::Skin& skin, const Skeleton& skeleton) {
  BoundSkin b;
  b.skin = skin;
  b.boneToSkeleton.reserve(file.bones.size());
  for (const std::string& name : file.bones) b.boneToSkeleton.push_back(skeleton.find(name));
  for (const model::SkinInfluence& in : skin.influences)
    if (in.bone >= b.boneToSkeleton.size() || b.boneToSkeleton[in.bone] < 0)
      throw LoadError("skin " + skin.name + ": bone " +
                      (in.bone < file.bones.size() ? file.bones[in.bone] : std::to_string(in.bone)) +
                      " is not in the skeleton");
  return b;
}

model::Affine toAffine(const Transform& t) noexcept {
  model::Affine a;
  for (std::size_t i = 0; i < 9; ++i) a.r.m[i] = t.rotation.m[i];
  a.t = {t.translation.x, t.translation.y, t.translation.z};
  return a;
}

std::vector<model::Vec3> skinPositions(const BoundSkin& skin, const WorldPose& pose, std::size_t vertexCount,
                                       float scale) {
  std::vector<model::Affine> bones(skin.boneToSkeleton.size());
  for (std::size_t b = 0; b < bones.size(); ++b) {
    const int s = skin.boneToSkeleton[b];
    if (s < 0) continue;  // unused by the skin (bindSkin checked)
    if (static_cast<std::size_t>(s) >= pose.size()) throw std::out_of_range("skinPositions: pose too small");
    bones[b] = toAffine(pose[static_cast<std::size_t>(s)]);
    bones[b].t = bones[b].t * scale;
  }
  return model::skinVertices(skin.skin, bones, vertexCount, scale);
}

void Character::applyPose(const WorldPose& pose) {
  const std::vector<model::Vec3> positions = skinPositions(skin, pose, sourceVertexCount, player.uniformScale);
  model::setSourcePositions(mesh, positions);
}

model::Vec3 Character::point(const BoundSkin& p, const WorldPose& pose) const {
  const std::vector<model::Vec3> v = skinPositions(p, pose, 1, player.uniformScale);
  return v.empty() ? model::Vec3{} : v.front();
}

model::Affine Character::boardTransform(const WorldPose& pose, bool flipped) const {
  const model::Vec3 p0 = point(lfoot, pose), p1 = point(rfoot, pose), p2 = point(boardTriangle, pose);
  model::Vec3 a = normalized(p0 - p1);
  if (flipped) a = a * -1.0f;
  const model::Vec3 c = normalized(model::cross(p1 - p2, a));
  const model::Vec3 x = model::cross(c, a);
  model::Affine t;
  t.r = model::Mat3{{x.x, c.x, a.x, x.y, c.y, a.y, x.z, c.z, a.z}};
  t.t = t.r * player.boardOffset + (p0 + p1) * 0.5f;
  // Scale in the board frame: R * diag(s).
  const model::Vec3 s = player.boardScale * player.uniformScale;
  for (int row = 0; row < 3; ++row) {
    t.r(row, 0) *= s.x;
    t.r(row, 1) *= s.y;
    t.r(row, 2) *= s.z;
  }
  return t;
}

float Character::boardWidth() const {
  const model::Mesh& m = board.mesh;
  if (m.positions.empty()) return 0.0f;
  float lo = m.positions.front().x, hi = lo;
  for (const model::Vec3& p : m.positions) {
    lo = std::min(lo, p.x);
    hi = std::max(hi, p.x);
  }
  return (hi - lo) * player.boardScale.x * player.uniformScale;
}

// ---- CharacterLoader ------------------------------------------------------------------------------

CharacterLoader::CharacterLoader(const GameFs& fs) : fs_(fs) {
  players_ = parsePlayerTypes(loadConfig(fs, "data/characters/player_types.txt"));
  if (auto text = fs.readText("data/boards/board_types.txt")) {
    try {
      const config::Segment types = config::parse(*text);
      for (const config::Segment* b : types.segments("board")) {
        defaultBoard_ = b->string("board_config_file");
        if (!defaultBoard_.empty()) break;
      }
    } catch (const config::ParseError&) {
    }
  }
}

std::string CharacterLoader::playerName(std::size_t index) const {
  const PlayerType& p = players_.at(index);
  if (auto text = fs_.readText(p.playerConfigFile)) {
    try {
      std::string name = config::parse(*text).string("player_name");
      if (!name.empty()) return name;
    } catch (const config::ParseError&) {
    }
  }
  return folderName(p.meshConfigFile);
}

int CharacterLoader::find(std::string_view name) const {
  for (std::size_t i = 0; i < players_.size(); ++i)
    if (equalsIgnoreCase(playerName(i), name) || equalsIgnoreCase(folderName(players_[i].meshConfigFile), name))
      return static_cast<int>(i);
  return -1;
}

Character CharacterLoader::load(std::size_t index, int lod, std::string_view boardConfigFile) {
  Character ch;
  ch.type = players_.at(index);
  ch.player = PlayerConfig::parse(loadConfig(fs_, ch.type.playerConfigFile));
  if (ch.player.name.empty()) ch.player.name = folderName(ch.type.meshConfigFile);

  // Animation set (cached per bone config).
  const std::string animKey = toLowerAscii(ch.type.boneConfigFile);
  auto cached = animations_.find(animKey);
  if (cached == animations_.end())
    cached = animations_
                 .emplace(animKey, std::make_shared<const RiderAnimations>(RiderAnimations::load(fs_, ch.type.boneConfigFile)))
                 .first;
  ch.animations = cached->second;
  const Skeleton& skeleton = ch.animations->skeleton;

  // Mesh + skin of the requested LOD.
  const config::Segment meshRoot = loadConfig(fs_, ch.type.meshConfigFile);
  ch.meshConfig = model::CharacterMeshConfig::fromConfig(meshRoot);
  const model::CharacterLod* lodCfg = nullptr;
  for (const model::CharacterLod& l : ch.meshConfig.lods)
    if (l.index == lod) lodCfg = &l;
  if (!lodCfg) throw LoadError(ch.type.meshConfigFile + ": no LOD " + std::to_string(lod));
  ch.lod = lod;

  auto hxBytes = fs_.readBytes(lodCfg->meshFile);
  if (!hxBytes) throw LoadError("missing file " + lodCfg->meshFile);
  model::HxFile hx;
  try {
    hx = model::HxFile::parse(*hxBytes);
  } catch (const FormatError& e) {
    throw FormatError(lodCfg->meshFile + ": " + e.what());
  }
  const model::HxMesh* hxMesh = hx.findMesh(lodCfg->meshName);
  if (!hxMesh) throw LoadError(lodCfg->meshFile + ": no mesh " + lodCfg->meshName);
  model::MeshOptions options;
  options.bakeTransform = false;  // the skin supplies the positions
  ch.mesh = model::buildMesh(hx, *hxMesh, options);
  ch.sourceVertexCount = hxMesh->vertices.size();

  const model::SkinFile skinFile = loadSkinFile(fs_, lodCfg->skinFile);
  const model::Skin* skin = skinFile.find(lodCfg->skinName);
  if (!skin) throw LoadError(lodCfg->skinFile + ": no skin " + lodCfg->skinName);
  if (skin->vertexCount() > ch.sourceVertexCount)
    throw LoadError(lodCfg->skinFile + ": skin " + lodCfg->skinName + " has more vertices than " + lodCfg->meshName);
  ch.skin = bindSkin(skinFile, *skin, skeleton);

  ch.materials = model::MaterialList::fromConfig(meshRoot);
  model::bindMaterials(ch.mesh, ch.materials);

  // Helper points for the board.
  const std::string& infoPath = ch.animations->config.infoSkin;
  const model::SkinFile info = loadSkinFile(fs_, infoPath);
  auto pointSkin = [&](std::string_view name) {
    const model::Skin* s = info.find(name);
    if (!s || s->influences.empty()) throw LoadError(infoPath + ": no skin point " + std::string(name));
    return bindSkin(info, *s, skeleton);
  };
  ch.lfoot = pointSkin("point_lfoot");
  ch.rfoot = pointSkin("point_rfoot");
  ch.boardTriangle = pointSkin("point_board_triangle");

  // Board.
  ch.boardConfigFile = boardConfigFile.empty() ? defaultBoard_ : std::string(boardConfigFile);
  if (ch.boardConfigFile.empty()) throw LoadError("no board config (data/boards/board_types.txt)");
  ch.boardConfig = BoardConfig::parse(loadConfig(fs_, ch.boardConfigFile));
  if (ch.boardConfig.triFile.empty()) throw LoadError(ch.boardConfigFile + ": no tri_file");
  const model::Mat3 boardBase =
      model::rotXYZ(ch.boardConfig.rotateX, ch.boardConfig.rotateY, ch.boardConfig.rotateZ) * model::objectBaseMatrix(fs_);
  model::ModelLoader boardLoader(fs_, boardBase);
  std::optional<model::Model> board = boardLoader.load(ch.boardConfig.triFile, ch.boardConfig.matFile);
  if (!board) throw LoadError(ch.boardConfigFile + ": " + boardLoader.lastError());
  ch.board = std::move(*board);

  // Start in the neutral riding pose (Norm's entry pose).
  BlendPose riding;
  riding.p0 = riding.p1 = {slot::kCantingDown0, slot::kCantingDown1, 0.5f, 0.5f, 0.5f};
  ch.applyPose(evaluateWorld(riding, *ch.animations, true));
  return ch;
}

}  // namespace supreme::anim
