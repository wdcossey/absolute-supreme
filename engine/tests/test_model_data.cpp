// Model module tests over the player's real game folder (set SUPREME_GAME_DIR). Skipped when unset.
// The expected counts are those of the stock 1.035 install (docs/research formats-models.md).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <stdexcept>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "core/bytes.hpp"
#include "core/config.hpp"
#include "core/strings.hpp"
#include "core/vfs.hpp"
#include "level/discovery.hpp"
#include "model/hx.hpp"
#include "model/material.hpp"
#include "model/mesh.hpp"
#include "model/objects.hpp"
#include "model/skin.hpp"
#include "model/texture.hpp"
#include "model/trimesh.hpp"
#include "test.hpp"

namespace fs = std::filesystem;
using namespace supreme;
using namespace supreme::model;

namespace {

std::vector<fs::path> findFiles(const fs::path& dir, std::string_view ext) {
  std::vector<fs::path> out;
  std::error_code ec;
  for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    if (it->is_regular_file() && endsWithIgnoreCase(it->path().filename().string(), ext)) out.push_back(it->path());
  std::sort(out.begin(), out.end());
  return out;
}

std::string gameRelative(const fs::path& p) { return fs::relative(p, test::gameDir()).generic_string(); }

std::optional<config::Segment> parsePath(const fs::path& p) {
  auto bytes = readFileBytes(p);
  if (!bytes) return std::nullopt;
  try {
    return config::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
  } catch (const config::ParseError&) {
    return std::nullopt;
  }
}

// A string-valued key (String or Word), as the Python reference's isinstance(v, str).
std::string stringKey(const config::Segment& s, std::string_view key) {
  const config::Value* v = s.find(key);
  if (!v || (v->kind != config::Value::Kind::String && v->kind != config::Value::Kind::Word)) return {};
  return v->text;
}

HxFile parseHx(const fs::path& p) {
  auto bytes = readFileBytes(p);
  if (!bytes) throw std::runtime_error("cannot read " + p.string());
  return HxFile::parse(*bytes);
}

}  // namespace

TEST_CASE("model data: every .hx parses and builds [data]") {
  REQUIRE_GAME_DIR();
  int files = 0, materials = 0, meshes = 0, lights = 0, sceneNodes = 0, others = 0, emptyMeshes = 0;
  std::size_t vertices = 0, triangles = 0;
  int params14 = 0, params13 = 0, missingFaceIds = 0, mirrored = 0;
  std::vector<std::string> failures;
  for (const fs::path& p : findFiles(test::gameDir(), ".hx")) {
    try {
      const HxFile hx = parseHx(p);
      ++files;
      materials += static_cast<int>(hx.materials.size());
      meshes += static_cast<int>(hx.meshes.size());
      lights += static_cast<int>(hx.lights.size());
      sceneNodes += static_cast<int>(hx.sceneNodes.size());
      others += static_cast<int>(hx.otherObjects.size());
      for (const HxMaterial& m : hx.materials) {
        params14 += m.params.size() == 14;
        params13 += m.params.size() == 13;
      }
      for (const HxMesh& m : hx.meshes) {
        vertices += m.vertices.size();
        triangles += m.faces.size();
        emptyMeshes += m.faces.empty();
        CHECK(hx.findSceneNode(m.nodeId) != nullptr);
        std::set<std::uint32_t> ids(m.faceMaterials.begin(), m.faceMaterials.end());
        for (std::uint32_t id : ids) missingFaceIds += hx.findMaterial(id) == nullptr;
        const Mesh mesh = buildMesh(hx, m);
        CHECK(mesh.triangleCount() == m.faces.size());
        mirrored += mesh.mirrored;
        for (const Vec3& n : mesh.normals) CHECK(std::fabs(length(n) - 1.0f) < 1e-3f);
      }
    } catch (const std::exception& e) {
      failures.push_back(gameRelative(p) + ": " + e.what());
    }
  }
  std::printf("    %d .hx files: %d materials, %d meshes (%d empty), %d lights, %d scene nodes, %d other objects\n",
              files, materials, meshes, emptyMeshes, lights, sceneNodes, others);
  std::printf("    %zu vertices, %zu triangles, %d face-material ids without a material, %d mirrored bakes\n",
              vertices, triangles, missingFaceIds, mirrored);
  for (const auto& f : failures) std::printf("      %s\n", f.c_str());
  CHECK(failures.empty());
  CHECK(files == 350);
  CHECK(materials == 1074);
  CHECK(meshes == 953);
  CHECK(emptyMeshes == 1);
  CHECK(lights == 52);
  CHECK(sceneNodes == 3088);
  CHECK(others == 51);
  CHECK(vertices == 64911);
  CHECK(triangles == 98267);
  CHECK(params14 == 1073);  // u32 id + 14 floats; testdata/ball.hx has 13
  CHECK(params13 == 1);
  CHECK(missingFaceIds == 7);  // the 0xFDFDFDFD ids
}

TEST_CASE("model data: a board mesh matches the reference values [data]") {
  REQUIRE_GAME_DIR();
  GameFs gfs(test::gameDir());
  auto path = gfs.resolve("Data/Boards/Board_1/rossignol_stylus162.hx");
  REQUIRE(path);
  const HxFile hx = parseHx(*path);
  REQUIRE(hx.materials.size() == 2);
  CHECK(hx.materials[0].bindingName() == "Rossignol_Stylus162.tga");
  CHECK(hx.materials[0].textures[0].slot == 1u);  // the env map comes first, the diffuse map last
  const HxMesh* m = hx.findMesh("Rossignol_Stylus162_LOD0");
  REQUIRE(m);
  CHECK(m->vertices.size() == 40);
  CHECK(m->faces.size() == 76);
  CHECK(m->faces[0] == (std::array<std::uint32_t, 3>{0, 1, 21}));
  CHECK_NEAR(m->texCoords[0][0].x, 0.999613881111145, 1e-7);
  CHECK_NEAR(m->texCoords[0][0].y, 0.7422671914100647, 1e-7);
  const Mesh mesh = buildMesh(hx, *m);  // default scale 0.01, identity base
  REQUIRE(mesh.groups.size() == 1);
  const auto& idx = mesh.groups[0].indices;
  const Vec3 expected[3] = {{0.741531f, -0.004555f, 0.053751f}, {0.722578f, 0.107584f, 0.044481f},
                            {0.720048f, 0.107584f, 0.046896f}};
  for (int k = 0; k < 3; ++k) {
    const Vec3 p = mesh.positions[idx[static_cast<std::size_t>(k)]];
    CHECK_NEAR(p.x, expected[k].x, 2e-6);
    CHECK_NEAR(p.y, expected[k].y, 2e-6);
    CHECK_NEAR(p.z, expected[k].z, 2e-6);
  }
  CHECK_NEAR(mesh.uvs[idx[0]].y, -0.7422671914100647, 1e-7);
}

TEST_CASE("model data: every .skn parses and fits its meshes [data]") {
  REQUIRE_GAME_DIR();
  GameFs gfs(test::gameDir());
  int files = 0;
  std::vector<std::string> failures;
  for (const fs::path& p : findFiles(test::gameDir(), ".skn")) {
    try {
      auto bytes = readFileBytes(p);
      REQUIRE(bytes);
      const SkinFile skn = SkinFile::parse(*bytes);
      CHECK(skn.hasTrailer);
      CHECK(!skn.skins.empty());
      ++files;
    } catch (const FormatError& e) {
      failures.push_back(gameRelative(p) + ": " + e.what());
    }
  }
  for (const auto& f : failures) std::printf("      %s\n", f.c_str());
  CHECK(files == 19);
  CHECK(failures.empty());

  // Every (mesh, skin) pair the character configs name.
  int pairs = 0, missingFiles = 0, missingNames = 0, numeric = 0, sharedPairs = 0;
  double worstError = 0, worstShared = 0;
  std::string worstPair;
  for (const fs::path& p : findFiles(test::gameDir(), ".txt")) {
    const std::string name = toLowerAscii(p.filename().string());
    if (name != "plrmshcnf.txt" && name != "menu_character_cnf.txt") continue;
    auto root = parsePath(p);
    REQUIRE(root);
    const CharacterMeshConfig cfg = CharacterMeshConfig::fromConfig(*root);
    for (const CharacterLod& lod : cfg.lods) {
      auto meshPath = gfs.resolve(lod.meshFile), skinPath = gfs.resolve(lod.skinFile);
      if (!meshPath || !skinPath) {
        ++missingFiles;  // Ghost_1 names p_bear.hx/.skn, which do not ship
        continue;
      }
      const HxFile hx = parseHx(*meshPath);
      auto skinBytes = readFileBytes(*skinPath);
      REQUIRE(skinBytes);
      const SkinFile skn = SkinFile::parse(*skinBytes);
      const HxMesh* mesh = hx.findMesh(lod.meshName);
      const Skin* skin = skn.find(lod.skinName);
      if (!mesh || !skin) {
        ++missingNames;
        continue;
      }
      ++pairs;
      const std::size_t nv = mesh->vertices.size();
      CHECK(skin->vertexCount() <= nv);
      std::vector<float> weightSum(nv, 0.0f);
      for (const SkinInfluence& in : skin->influences)
        if (in.vertex < nv) weightSum[in.vertex] += in.weight;
      for (float w : weightSum) CHECK(std::fabs(w - 1.0f) < 0.01f);  // every vertex weighted, sum 1

      // Skin in the bind pose, with the .hx scene graph (unnamed, not read by the game) as the bones.
      // The biped is the first root node with children ("Bip01"; Keith's file has two stray roots
      // before it). In its depth-first order bone b is node b for b = 0, else b + 1: the scene graph
      // has "Bip01 Footsteps" as Bip01's first child, the .skn bone list does not.
      std::size_t bip = 0;
      while (bip + 1 < hx.sceneNodes.size() && hx.sceneNodes[bip + 1].parent != static_cast<int>(bip)) ++bip;
      std::vector<Affine> bones(skn.bones.size());
      bool haveBones = true;
      for (std::size_t b = 0; b < bones.size(); ++b) {
        const std::size_t node = bip + (b == 0 ? 0 : b + 1);
        if (node >= hx.sceneNodes.size()) {
          haveBones = false;
          break;
        }
        bones[b] = hx.sceneNodes[node].world;
      }
      if (!haveBones) continue;
      const std::vector<Vec3> skinned = skinVertices(*skin, bones, nv);
      const Affine object = mesh->transform.value_or(Affine{});
      double pairWorst = 0;
      for (std::size_t v = 0; v < nv; ++v)
        pairWorst = std::max<double>(pairWorst, length(skinned[v] - object.apply(mesh->vertices[v])));
      // Vincent's generic LOD skins (gen_lods.skn) also serve other riders' LOD 2/3 meshes; their
      // offsets were made for Vincent's proportions, so they only fit those meshes approximately.
      const bool shared = gameRelative(*skinPath).substr(0, gameRelative(*skinPath).rfind('/')) !=
                          gameRelative(*meshPath).substr(0, gameRelative(*meshPath).rfind('/'));
      if (shared) {
        ++sharedPairs;
        worstShared = std::max(worstShared, pairWorst);
        continue;
      }
      ++numeric;
      if (pairWorst > worstError) {
        worstError = pairWorst;
        worstPair = gameRelative(p) + " " + lod.meshName + "/" + lod.skinName;
      }
    }
  }
  std::printf("    %d skin/mesh pairs, %d with missing files, %d with missing names\n", pairs, missingFiles,
              missingNames);
  std::printf("    bind pose: %d own skins, worst error %.6f units (%s); %d shared generic skins, worst %.3f units\n",
              numeric, worstError, worstPair.c_str(), sharedPairs, worstShared);
  CHECK(pairs == 155);
  CHECK(numeric + sharedPairs == 155);
  CHECK(missingFiles == 1);
  CHECK(missingNames == 0);
  CHECK(worstError < 1e-3);  // the skeleton is ~177 units (cm) tall
  CHECK(worstShared < 10.0);
}

TEST_CASE("model data: material binding and texture resolution match the reference [data]") {
  REQUIRE_GAME_DIR();
  GameFs gfs(test::gameDir());
  const fs::path data = gfs.resolve("Data").value_or(fs::path());
  REQUIRE(!data.empty());

  std::map<fs::path, config::Segment> parsed;
  for (const fs::path& p : findFiles(data, ".txt"))
    if (auto seg = parsePath(p)) parsed.emplace(p, std::move(*seg));

  // The (trimesh config, material list) pairs the game uses, as the Python reference collects them:
  // Object_Classes segments, boardcnf tri_file/mat_file, and tricnf.txt next to a matlist/plrmshcnf.
  std::set<std::tuple<std::string, std::string, std::string>> pairs;
  for (const auto& [path, root] : parsed) {
    const std::string src = gameRelative(path);
    auto add = [&](const std::string& tri, const std::string& mat) {
      if (!tri.empty() && !mat.empty()) pairs.emplace(tri, mat, src);
    };
    for (const config::Segment* s : root.segments())
      if (!stringKey(*s, "trimesh_file").empty()) add(stringKey(*s, "trimesh_file"), stringKey(*s, "material_file"));
    add(stringKey(root, "tri_file"), stringKey(root, "mat_file"));
    if (toLowerAscii(path.filename().string()) == "tricnf.txt") {
      const std::string dir = gameRelative(path.parent_path());
      for (const char* sibling : {"matlist.txt", "plrmshcnf.txt"}) {
        if (auto s = gfs.resolve(dir + "/" + sibling)) {
          add(src, gameRelative(*s));
          break;
        }
      }
    }
  }

  const TextureResolver textures(gfs, "Very high", "24 Bit");
  std::map<std::string, HxFile> hxCache;
  int pairCount = 0, missingConfig = 0, missingHx = 0;
  BindStats total;
  std::map<std::string, int> resolvedBy;
  int missingTextures = 0;
  std::set<std::string> missingNames;
  std::vector<std::string> emptyMeshes;
  for (const auto& [tri, mat, src] : pairs) {
    auto tp = gfs.resolve(tri), mp = gfs.resolve(mat);
    if (!tp || !mp) {
      ++missingConfig;
      continue;
    }
    auto ti = parsed.count(*tp) ? std::optional(TrimeshConfig::fromConfig(parsed.at(*tp))) : std::nullopt;
    auto mi = parsed.count(*mp) ? std::optional(MaterialList::fromConfig(parsed.at(*mp))) : std::nullopt;
    REQUIRE(ti);
    REQUIRE(mi);
    auto hxPath = gfs.resolve(ti->hxFile);
    if (ti->hxFile.empty() || !hxPath) {
      ++missingHx;
      continue;
    }
    const std::string key = hxPath->string();
    if (!hxCache.count(key)) hxCache.emplace(key, parseHx(*hxPath));
    const HxFile& hx = hxCache.at(key);
    ++pairCount;
    std::vector<std::string> names;
    for (const TrimeshLod& lod : ti->lods)
      if (lod.defined()) names.push_back(lod.meshName);
    if (!ti->spaceModel.empty()) names.push_back(ti->spaceModel);
    for (const std::string& n : names) {
      const HxMesh* m = hx.findMesh(n);
      if (!m) continue;
      Mesh mesh = buildMesh(hx, *m);
      if (mesh.groups.empty()) {
        emptyMeshes.push_back(n);  // no faces, nothing to bind
        continue;
      }
      const BindStats s = bindMaterials(mesh, *mi);
      total.byName += s.byName;
      total.fallback += s.fallback;
      total.noList += s.noList;
    }
    for (const MaterialDef& def : mi->materials) {
      for (const std::string& t : def.texturePaths()) {
        if (auto r = textures.resolve(t)) {
          ++resolvedBy[r->entry];
        } else {
          ++missingTextures;
          missingNames.insert(t);
        }
      }
    }
  }
  std::printf("    %d pairs (%d with a missing config, %d with a missing .hx): %d bound by name, %d fall back, "
              "%d without a list\n",
              pairCount, missingConfig, missingHx, total.byName, total.fallback, total.noList);
  std::printf("    textures at Very high / 24 Bit:");
  for (const auto& [entry, n] : resolvedBy) std::printf(" '%s' %d,", entry.c_str(), n);
  std::printf(" missing %d\n", missingTextures);
  for (const auto& n : missingNames) std::printf("      missing: %s\n", n.c_str());
  CHECK(pairCount == 434);
  CHECK(missingConfig == 2);
  CHECK(missingHx == 2);
  CHECK(total.byName == 1178);
  // The reference counts 166 fallbacks: these 165 plus the one empty mesh (test_object_lod0, no faces),
  // which it counts as one face material.
  CHECK(total.fallback == 165);
  CHECK((emptyMeshes == std::vector<std::string>{"test_object_lod0"}));
  CHECK(total.noList == 0);
  CHECK(resolvedBy["hires/24bit/"] == 244);
  CHECK(resolvedBy[""] == 121);
  CHECK(resolvedBy["medres/24bit/"] == 465);
  CHECK(missingTextures == 9);
  CHECK(missingNames.size() == 5);

  // Decoding goes through core: a resolved texture loads.
  auto img = textures.load("data/characters/karl/ka_face.tga");
  REQUIRE(img);
  CHECK(img->width > 0);
}

TEST_CASE("model data: every Object_Classes mesh that exists loads [data]") {
  REQUIRE_GAME_DIR();
  GameFs gfs(test::gameDir());
  ModelLoader loader = ModelLoader::forLevelObjects(gfs);
  std::set<std::pair<std::string, std::string>> seen;
  int loaded = 0, missing = 0;
  std::vector<std::string> failures;
  for (const char* weather : {"", "day", "night", "sunset", "cloudy"}) {
    const ObjectClasses classes = ObjectClasses::load(gfs, weather);
    CHECK(!classes.allSegments().empty());
    for (const config::Segment* s : classes.allSegments()) {
      for (const char* suffix : {"", "_2"}) {
        auto mc = MeshClass::fromConfig(*s, suffix);
        if (!mc || !seen.emplace(toLowerAscii(mc->trimeshFile), toLowerAscii(mc->materialFile)).second) continue;
        // Skip the parts whose files do not ship (the game never loads them either).
        auto trimesh = TrimeshConfig::load(gfs, mc->trimeshFile);
        if (!trimesh || !gfs.exists(trimesh->hxFile)) {
          ++missing;
          continue;
        }
        auto model = loader.load(mc->trimeshFile, mc->materialFile);
        if (!model) {
          failures.push_back(s->name + ": " + loader.lastError());
          continue;
        }
        ++loaded;
        CHECK(model->mesh.triangleCount() > 0);
        CHECK(!model->materials.empty());
        for (const MeshGroup& g : model->mesh.groups) CHECK(g.material >= 0);
      }
    }
  }
  std::printf("    %d object meshes loaded, %d skipped (files not shipped), %zu failed\n", loaded, missing,
              failures.size());
  for (const auto& f : failures) std::printf("      %s\n", f.c_str());
  CHECK(failures.empty());
  CHECK(loaded > 150);

  // Level objects stand upright: the Rot_X(π/2) base turns Max's +z (up) into the game's -y.
  const ObjectClasses classes = ObjectClasses::load(gfs, "day");
  auto barn = loader.loadObject(classes, "Barn");
  REQUIRE(barn.size() == 1);
  const Mesh& m = barn[0].model.mesh;
  CHECK(m.boundsMax.y - m.boundsMin.y > 1.0f);
  CHECK(m.boundsMax.y < 0.5f);  // the barn's base sits at y ~ 0, the rest above it (negative y)
  CHECK(classes.meshClasses("Train_Car").size() == 2);
  CHECK(classes.meshClasses("Valo_Tolppa_Big").size() == 3);
}

TEST_CASE("model data: every placed object type is drawn, a banner or editor-only [data]") {
  REQUIRE_GAME_DIR();
  GameFs gfs(test::gameDir());
  ModelLoader loader = ModelLoader::forLevelObjects(gfs);
  const TextureResolver textures(gfs);
  std::map<std::string, DrawKind> kinds;  // lower-case type -> kind (first weather seen)
  std::set<std::string> missing, editorOnly;
  int banners = 0, bannerTextureFailures = 0, courses = 0;
  std::map<int, int> bannerIds;
  std::set<std::string> seenCourses;
  for (const level::LevelRef& ref : level::findLevels(gfs)) {
    const ObjectClasses classes = ObjectClasses::load(gfs, toLowerAscii(ref.weather));
    auto text = gfs.readText(ref.objectDataPath());
    if (!text) continue;
    const config::Segment data = config::parse(*text);
    const bool firstVisit = seenCourses.insert(toLowerAscii(ref.courseDir())).second;
    courses += firstVisit;
    const auto table = classes.animatedMeshTextures();
    for (const config::Segment* s : data.segments()) {
      if (equalsIgnoreCase(s->name, "Fence")) continue;
      const DrawKind kind = drawKind(classes, s->name);
      kinds.emplace(toLowerAscii(s->name), kind);
      if (kind == DrawKind::Missing) missing.insert(s->name);
      if (kind == DrawKind::EditorOnly) editorOnly.insert(toLowerAscii(s->name));
      if (kind == DrawKind::Animated && firstVisit) {
        ++banners;
        const int id = s->integer("animated_mesh_texture_id", 0);
        ++bannerIds[id];
        auto it = table.find(id);
        if (it == table.end() || !textures.resolve(it->second)) ++bannerTextureFailures;
      }
    }
  }
  std::printf("    %d courses, %zu types: %zu editor-only (", courses, kinds.size(), editorOnly.size());
  for (const std::string& t : editorOnly) std::printf(" %s", t.c_str());
  std::printf(" ), %d banners, ids:", banners);
  for (const auto& [id, n] : bannerIds) std::printf(" %d x%d", id, n);
  std::printf("\n");
  for (const std::string& t : missing) std::printf("      missing: %s\n", t.c_str());
  CHECK(missing.empty());
  CHECK(bannerTextureFailures == 0);
  CHECK(banners == 76);
  CHECK(bannerIds[0] == 26);  // start
  CHECK(bannerIds[1] == 25);  // checkpoint
  CHECK(bannerIds[2] == 15);  // finish
  for (const char* t : {"start_point", "finish_point", "check_point_1", "check_point_2", "camera"})
    CHECK(editorOnly.count(t) == 1);
  CHECK(kinds["plane_audience_01"] == DrawKind::Mesh);  // an X_2D_Mesh part
  CHECK(loader.loadFlatObject(ObjectClasses::load(gfs, "day"), "Plane_Audience_01").size() == 1);

  // Every banner type's morph data loads, with every frame of its sequence in the .hx.
  const ObjectClasses classes = ObjectClasses::load(gfs, "day");
  for (const char* type : {"Banner_Wide", "Banner_Flag", "Banner_Flap", "Banner_Slow"}) {
    const auto parts = loader.loadAnimatedObject(classes, type);
    REQUIRE(parts.size() == 1);
    const AnimatedPart& part = parts[0];
    CHECK(part.mesh.triangleCount() > 0);
    const MorphSequence* seq = part.morph.sequence(part.meshClass.sequenceName);
    REQUIRE(seq);
    CHECK(seq->frames.size() >= 2);
    for (std::size_t f = 0; f < seq->frames.size(); ++f) {
      const auto frame = loader.loadAnimated(part.meshClass, static_cast<int>(f));
      REQUIRE(frame);
      CHECK(frame->mesh.vertexCount() == part.mesh.vertexCount());  // morph targets share the topology
    }
  }
}
