// Unit tests for the model module on small synthetic files (no game data needed).
#include <cstring>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <random>
#include <string>
#include <vector>

#include "core/bytes.hpp"
#include "core/vfs.hpp"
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

// ---- byte helpers ------------------------------------------------------------------------------
struct Buf {
  std::vector<std::uint8_t> b;
  Buf& u32(std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    return *this;
  }
  Buf& f32(float f) {
    std::uint32_t v;
    std::memcpy(&v, &f, 4);
    return u32(v);
  }
  Buf& str(std::string_view s) {
    b.insert(b.end(), s.begin(), s.end());
    b.push_back(0);
    return *this;
  }
};

// ---- a tiny .hx writer -------------------------------------------------------------------------
struct Node {
  HxChunk type;
  bool hasData = false;
  std::vector<std::uint8_t> data;
  std::vector<Node> children;
};

Node container(HxChunk t, std::vector<Node> children) { return {t, false, {}, std::move(children)}; }
Node chunk(HxChunk t, const Buf& data) { return {t, true, data.b, {}}; }
Node text(HxChunk t, std::string_view s) { return chunk(t, Buf().str(s)); }

std::size_t countNodes(const std::vector<Node>& list) {
  std::size_t n = 0;
  for (const Node& x : list) n += 1 + countNodes(x.children);
  return n;
}

std::vector<std::uint8_t> buildHx(const std::vector<Node>& roots) {
  const std::size_t nodeCount = countNodes(roots);
  std::vector<std::uint8_t> records;  // the node table
  std::vector<const std::vector<std::uint8_t>*> blocks;
  auto offsetOf = [](std::size_t index) { return static_cast<std::uint32_t>(0x1AC + 28 * index); };
  std::size_t next = 0;
  auto emit = [&](auto& self, const std::vector<Node>& list) -> void {
    for (std::size_t i = 0; i < list.size(); ++i) {
      const Node& n = list[i];
      const std::size_t me = next++;
      const std::size_t subtree = countNodes(n.children);
      Buf r;
      r.u32(static_cast<std::uint32_t>(n.type));
      if (n.hasData) {
        r.u32(static_cast<std::uint32_t>(blocks.size()));
        blocks.push_back(&n.data);
      } else {
        r.u32(0xFFFFFFFFu);
      }
      r.u32(0);
      r.u32(i + 1 < list.size() ? offsetOf(me + 1 + subtree) : 0);
      r.u32(n.children.empty() ? 0 : offsetOf(me + 1));
      r.u32(0).u32(0);
      records.insert(records.end(), r.b.begin(), r.b.end());
      self(self, n.children);
    }
  };
  emit(emit, roots);

  std::vector<std::uint8_t> out(0x1AC, 0);
  std::memcpy(out.data(), "SurRender database file\x1a", 24);
  const std::uint8_t sig[] = {0xDE, 0xAD, 0xBA, 0xBE, 0xC0, 0x01, 0xBE, 0xEF};
  std::memcpy(out.data() + 0x40, sig, 8);
  auto put = [&](std::size_t at, std::uint32_t v) { std::memcpy(out.data() + at, &v, 4); };
  const std::uint32_t tableOffset = offsetOf(nodeCount);
  put(0x48, 0x100);
  put(0x5C, 0x1AC);
  put(0x60, static_cast<std::uint32_t>(nodeCount));
  put(0x64, tableOffset);
  put(0x68, static_cast<std::uint32_t>(blocks.size()));
  std::memcpy(out.data() + 0x6C, "default appname", 16);
  std::memcpy(out.data() + 0x8C, "SRMAX export", 13);
  out.insert(out.end(), records.begin(), records.end());
  std::uint32_t dataOffset = tableOffset + static_cast<std::uint32_t>(blocks.size() * 8);
  Buf table;
  for (const auto* b : blocks) {
    table.u32(dataOffset).u32(static_cast<std::uint32_t>(b->size()));
    dataOffset += static_cast<std::uint32_t>(b->size());
  }
  out.insert(out.end(), table.b.begin(), table.b.end());
  for (const auto* b : blocks) out.insert(out.end(), b->begin(), b->end());
  return out;
}

Buf matrix(const Affine& a) {
  Buf m;
  for (int row = 0; row < 3; ++row) m.f32(a.r(row, 0)).f32(a.r(row, 1)).f32(a.r(row, 2)).f32(row == 0 ? a.t.x : row == 1 ? a.t.y : a.t.z);
  m.f32(0).f32(0).f32(0).f32(1);
  return m;
}

Node material(std::uint32_t id, std::vector<std::string> textures) {
  Buf params;
  params.u32(id);
  for (int i = 0; i < 14; ++i) params.f32(0.5f);
  std::vector<Node> children = {text(HxChunk::ClassTag, "mtl"), chunk(HxChunk::MaterialParams, params)};
  for (const std::string& t : textures)
    children.push_back(container(HxChunk::Texture, {text(HxChunk::ClassTag, "tex"),
                                                    chunk(HxChunk::TextureParams, Buf().u32(0).u32(0xCCCCCCCC)),
                                                    text(HxChunk::TexturePath, t)}));
  return container(HxChunk::Material, std::move(children));
}

// A test file: two materials, a scene graph of two nodes and a 4-vertex, 2-triangle quad object
// "Quad_lod0" lying in the z = 0 plane, translated by (100, 200, 300).
struct QuadSpec {
  std::vector<std::uint32_t> faceMaterials{7, 0xFDFDFDFDu};
  std::vector<std::uint32_t> smoothing{1, 1};
  bool withUv = true;
  std::vector<std::uint32_t> faces{0, 1, 2, 0, 2, 3};
};

std::vector<std::uint8_t> quadFile(const QuadSpec& q = {}) {
  Buf verts;
  verts.f32(0).f32(0).f32(0).f32(10).f32(0).f32(0).f32(10).f32(10).f32(0).f32(0).f32(10).f32(0);
  Buf faces;
  for (std::uint32_t i : q.faces) faces.u32(i);
  Buf uvs;
  for (int f = 0; f < 2; ++f)
    for (int k = 0; k < 3; ++k) uvs.f32(0.25f * static_cast<float>(k)).f32(0.5f + 0.125f * static_cast<float>(f));
  Buf mtl, smooth;
  for (std::uint32_t m : q.faceMaterials) mtl.u32(m);
  for (std::uint32_t s : q.smoothing) smooth.u32(s);
  Affine xf;
  xf.t = {100, 200, 300};
  std::vector<Node> mesh = {text(HxChunk::ClassTag, "mesh"), chunk(HxChunk::Vertices, verts), chunk(HxChunk::Faces, faces)};
  if (q.withUv) mesh.push_back(chunk(HxChunk::TexCoords, uvs));
  mesh.push_back(chunk(HxChunk::Transform, matrix(xf)));
  mesh.push_back(chunk(HxChunk::FaceMaterial, mtl));
  mesh.push_back(chunk(HxChunk::FaceSmoothing, smooth));

  Affine local1, local2;
  local1.t = {1, 2, 3};
  local2.t = {10, 0, 0};
  local2.r = rotZ(std::numbers::pi_v<float> / 2);
  std::vector<Node> roots = {
      material(7, {"C:\\maps\\envi.tga", "E:\\work\\maps\\Wood.TGA"}),
      material(9, {}),
      container(HxChunk::SceneGraph,
                {container(HxChunk::Object,
                           {chunk(HxChunk::Transform, matrix(local1)), chunk(HxChunk::NodeId, Buf().u32(0)),
                            container(HxChunk::Object,
                                      {chunk(HxChunk::Transform, matrix(local2)), chunk(HxChunk::NodeId, Buf().u32(1))})})}),
      container(HxChunk::Object, {text(HxChunk::Name, "Quad_lod0"), chunk(HxChunk::NodeId, Buf().u32(1)),
                                  text(HxChunk::ClassTag, "object"), container(HxChunk::Mesh, std::move(mesh))}),
  };
  return buildHx(roots);
}

struct TempDir {
  fs::path root;
  TempDir() {
    std::random_device rd;
    root = fs::temp_directory_path() / ("supreme_model_test_" + std::to_string(rd()));
    fs::create_directories(root);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
  void write(const std::string& rel, std::string_view content) const {
    const fs::path p = root / rel;
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary).write(content.data(), static_cast<std::streamsize>(content.size()));
  }
  void write(const std::string& rel, const std::vector<std::uint8_t>& content) const {
    write(rel, std::string_view(reinterpret_cast<const char*>(content.data()), content.size()));
  }
};

bool near(const Vec3& a, const Vec3& b, float eps = 1e-5f) { return length(a - b) <= eps; }

}  // namespace

// ---- .hx ---------------------------------------------------------------------------------------

TEST_CASE("model: hx header, node tree and block table") {
  const auto bytes = quadFile();
  const HxFile hx = HxFile::parse(bytes);
  CHECK(hx.version == 0x100u);
  CHECK(hx.nodeCount == 33u);
  CHECK(hx.blockCount == 24u);
  CHECK(hx.appName == "default appname");
  CHECK(hx.description == "SRMAX export");
  REQUIRE(hx.materials.size() == 2);
  CHECK(hx.materials[0].id == 7u);
  CHECK(hx.materials[0].params.size() == 14);
  REQUIRE(hx.materials[0].textures.size() == 2);
  CHECK(hx.materials[0].textures[1].path == "E:\\work\\maps\\Wood.TGA");
  CHECK(hx.materials[0].bindingName() == "Wood.TGA");  // the LAST texture's file name
  CHECK(hx.materials[1].bindingName() == "not_defined");
  REQUIRE(hx.sceneNodes.size() == 2);
  CHECK(hx.sceneNodes[1].parent == 0);
  // world = parent.world * local: (1,2,3) + Rz(90°)... applied to the origin is just the sum.
  CHECK(near(hx.sceneNodes[1].world.t, {11, 2, 3}));
  CHECK(near(hx.sceneNodes[1].world.apply({1, 0, 0}), {11, 3, 3}));
  REQUIRE(hx.meshes.size() == 1);
  const HxMesh* m = hx.findMesh("QUAD_LOD0");
  REQUIRE(m != nullptr);
  CHECK(m->nodeId == 1);
  CHECK(m->vertices.size() == 4);
  CHECK(m->faces.size() == 2);
  CHECK(m->faces[1][2] == 3u);
  CHECK(m->hasTexCoords());
  CHECK_NEAR(m->texCoords[1][2].x, 0.5, 1e-6);
  CHECK_NEAR(m->texCoords[1][2].y, 0.625, 1e-6);
  CHECK(m->faceMaterials[1] == 0xFDFDFDFDu);
  REQUIRE(m->transform.has_value());
  CHECK(near(m->transform->t, {100, 200, 300}));
  CHECK(hx.findMesh("nope") == nullptr);
  CHECK(hx.findMaterial(9) == &hx.materials[1]);
}

TEST_CASE("model: hx rejects damaged files") {
  auto good = quadFile();
  CHECK_THROWS(HxFile::parse(std::span(good).first(100)));
  auto badMagic = good;
  badMagic[0] = 'X';
  CHECK_THROWS(HxFile::parse(badMagic));
  auto badSig = good;
  badSig[0x41] = 0;
  CHECK_THROWS(HxFile::parse(badSig));
  auto badCount = good;
  badCount[0x60] += 1;  // node count no longer matches the table offset
  CHECK_THROWS(HxFile::parse(badCount));
  auto truncated = good;
  truncated.resize(truncated.size() - 4);  // the last block now runs past the end
  CHECK_THROWS(HxFile::parse(truncated));
  QuadSpec badFace;
  badFace.faces = {0, 1, 2, 0, 2, 9};
  CHECK_THROWS(HxFile::parse(quadFile(badFace)));
  QuadSpec shortMtl;
  shortMtl.faceMaterials = {7};
  CHECK_THROWS(HxFile::parse(quadFile(shortMtl)));
}

// ---- mesh building -----------------------------------------------------------------------------

TEST_CASE("model: mesh bakes the transform, flips V and groups by material") {
  const HxFile hx = HxFile::parse(quadFile());
  const Mesh mesh = buildMesh(hx, hx.meshes[0]);
  CHECK(mesh.triangleCount() == 2);
  CHECK(!mesh.mirrored);
  // (10, 10, 0) + (100, 200, 300), times the default scale 0.01.
  bool found = false;
  for (std::size_t i = 0; i < mesh.vertexCount(); ++i)
    if (mesh.sourceVertex[i] == 2) found = near(mesh.positions[i], {1.1f, 2.1f, 3.0f});
  CHECK(found);
  CHECK(near(mesh.boundsMin, {1.0f, 2.0f, 3.0f}));
  CHECK(near(mesh.boundsMax, {1.1f, 2.1f, 3.0f}));
  // UVs: V negated.
  REQUIRE(mesh.groups.size() == 2);
  const std::uint32_t lastCorner = mesh.groups[1].indices[2];
  CHECK_NEAR(mesh.uvs[lastCorner].x, 0.5, 1e-6);
  CHECK_NEAR(mesh.uvs[lastCorner].y, -0.625, 1e-6);
  CHECK(mesh.groups[0].hxMaterialId == 7u);
  CHECK(mesh.groups[0].hxBindingName == "Wood.TGA");
  CHECK(mesh.groups[1].hxMaterialId == 0xFDFDFDFDu);  // debug-heap fill: matches no .hx material
  CHECK(mesh.groups[1].hxBindingName == "not_defined");
  // Same smoothing group, coplanar: shared corners weld (UVs differ between the faces here, so only
  // corners with equal UVs merge); normals are the plane normal, +z for this winding.
  for (const Vec3& n : mesh.normals) CHECK(near(n, {0, 0, 1}));

  MeshOptions o;
  o.base = rotX(std::numbers::pi_v<float> / 2);  // the level-object handler: (x, y, z) -> (x, -z, y)
  o.scale = {1, 1, 1};
  const Mesh turned = buildMesh(hx, hx.meshes[0], o);
  for (std::size_t i = 0; i < turned.vertexCount(); ++i)
    if (turned.sourceVertex[i] == 2) CHECK(near(turned.positions[i], {110, -300, 210}, 1e-3f));
  for (const Vec3& n : turned.normals) CHECK(near(n, {0, -1, 0}));  // Max's up is the game's up (-y)

  MeshOptions raw;
  raw.bakeTransform = false;
  const Mesh unbaked = buildMesh(hx, hx.meshes[0], raw);
  for (std::size_t i = 0; i < unbaked.vertexCount(); ++i)
    if (unbaked.sourceVertex[i] == 2) CHECK(near(unbaked.positions[i], {10, 10, 0}));

  MeshOptions mirror;
  mirror.scale = {-0.01f, 0.01f, 0.01f};
  const Mesh mirrored = buildMesh(hx, hx.meshes[0], mirror);
  CHECK(mirrored.mirrored);
  for (const Vec3& n : mirrored.normals) CHECK(near(n, {0, 0, 1}));  // winding reversed, normals still out
}

TEST_CASE("model: normals follow smoothing groups") {
  // Fold the quad along the diagonal 0-2: move vertex 3 up so the faces meet at an angle.
  QuadSpec spec;
  spec.withUv = false;
  spec.faceMaterials = {7, 7};
  const auto flatBytes = quadFile(spec);
  HxFile hx = HxFile::parse(flatBytes);
  hx.meshes[0].vertices[3].z = 10;  // face 2 (0,2,3) now tilts
  MeshOptions o;
  o.scale = {1, 1, 1};

  const Mesh smooth = buildMesh(hx, hx.meshes[0], o);
  CHECK(smooth.vertexCount() == 4);  // no UVs, one smoothing group: one vertex per position
  // Face 1 (0,0,0)-(10,0,0)-(10,10,0): cross = (0,0,100). Face 2 (0,0,0)-(10,10,0)-(0,10,10):
  // cross = (100,-100,100). Shared vertices get the area-weighted sum.
  const Vec3 n0 = {0, 0, 1};
  const Vec3 n1 = Vec3{1, -1, 1} * (1.0f / std::sqrt(3.0f));
  const Vec3 avg = Vec3{100, -100, 200} * (1.0f / length(Vec3{100, -100, 200}));
  for (std::size_t i = 0; i < smooth.vertexCount(); ++i) {
    const std::uint32_t s = smooth.sourceVertex[i];
    if (s == 1) CHECK(near(smooth.normals[i], n0));
    if (s == 3) CHECK(near(smooth.normals[i], n1));
    if (s == 0 || s == 2) CHECK(near(smooth.normals[i], avg, 1e-4f));
  }

  hx.meshes[0].faceSmoothing = {1, 2};  // different groups: hard edge
  const Mesh hard = buildMesh(hx, hx.meshes[0], o);
  CHECK(hard.vertexCount() == 6);
  hx.meshes[0].faceSmoothing = {0, 0};  // no group: flat
  const Mesh flat = buildMesh(hx, hx.meshes[0], o);
  CHECK(flat.vertexCount() == 6);
  for (const Mesh* m : {&hard, &flat}) {
    for (const MeshGroup& g : m->groups) {
      for (std::size_t t = 0; t < g.indices.size(); t += 3) {
        const Vec3 expected = t == 0 ? n0 : n1;
        for (int k = 0; k < 3; ++k) CHECK(near(m->normals[g.indices[t + static_cast<std::size_t>(k)]], expected));
      }
    }
  }
  o.smoothing = false;  // space models: smoothing off
  CHECK(buildMesh(hx, hx.meshes[0], o).vertexCount() == 6);
}

// ---- materials ---------------------------------------------------------------------------------

TEST_CASE("model: material list parsing and passes") {
  const auto root = config::parse(R"(
    material { material_name = "wood.tga"; texture = "data/x/wood.tga"; tex_format = "565";
               envmap_texture = "data/x/env.tga"; envmap_tex_format = "4444"; alpha_test = 1; };
    { material_name = "skipped.tga"; texture = "data/x/skipped.tga"; };
    mat_list {
      material { material_name = "Glass.TGA"; material_type = "transparent"; texture = "g.tga";
                 overlay = 1; material_mipmap = 0; tex_width = 64; tex_height = 32; };
      material { material_name = "fire.tga"; material_type = "additive"; additive_texture = "fire.tga";
                 additive_envmap = 1; };
      material { texture = "not_named.tga"; };
    };
  )");
  const MaterialList list = MaterialList::fromConfig(root);
  REQUIRE(list.size() == 4);  // the unnamed segment is skipped
  const MaterialDef& wood = list.materials[0];
  CHECK(wood.type == MaterialType::Normal);
  REQUIRE(wood.passes.size() == 2);
  CHECK(wood.passes[0].texture == "data/x/wood.tga");
  CHECK(wood.passes[0].format == "565");
  CHECK(wood.passes[0].flags == (shader_flags::kTextured | shader_flags::kAlphaTest));
  CHECK(wood.passes[1].environmentMapped);
  CHECK(wood.passes[1].flags == shader_flags::kEnvironment);
  CHECK(wood.passes[1].format == "4444");
  CHECK(wood.mipmap);
  const MaterialDef& glass = list.materials[1];
  CHECK(glass.type == MaterialType::Transparent);
  REQUIRE(glass.passes.size() == 1);
  CHECK(glass.passes[0].flags == (shader_flags::kTransparent | shader_flags::kOverlay));
  CHECK(glass.passes[0].width == 64);
  CHECK(!glass.mipmap);
  const MaterialDef& fire = list.materials[2];
  CHECK(fire.passes[0].texture == "fire.tga");
  CHECK(fire.passes[0].environmentMapped);
  CHECK(list.materials[3].name == "not_defined");
  CHECK((wood.texturePaths() == std::vector<std::string>{"data/x/wood.tga", "data/x/env.tga"}));
  CHECK(list.find("GLASS.tga") == 1);
  CHECK(list.find("skipped.tga") == -1);
}

TEST_CASE("model: material binding by last texture name, else the first entry") {
  const HxFile hx = HxFile::parse(quadFile());
  Mesh mesh = buildMesh(hx, hx.meshes[0]);
  const MaterialList list = MaterialList::fromConfig(config::parse(R"(
    material { material_name = "first.tga"; texture = "a/first.tga"; };
    material { material_name = "envi.tga"; texture = "a/envi.tga"; };
    material { material_name = "wood.tga"; texture = "a/wood.tga"; };
  )"));
  const BindStats stats = bindMaterials(mesh, list);
  CHECK(stats.byName == 1);
  CHECK(stats.fallback == 1);
  CHECK(mesh.groups[0].material == 2);  // "Wood.TGA" (last texture) matches case-insensitively, not "envi"
  CHECK(mesh.groups[1].material == 0);  // 0xFDFDFDFD: no .hx material, first entry
  const BindStats none = bindMaterials(mesh, MaterialList{});
  CHECK(none.noList == 2);
  CHECK(mesh.groups[0].material == -1);
}

// ---- configs -----------------------------------------------------------------------------------

TEST_CASE("model: trimesh and character configs") {
  const TrimeshConfig t = TrimeshConfig::fromConfig(config::parse(R"(
    hx_file = "data/objects/x/x.hx";
    hx_mesh_name_lod0 = "x_lod0"; hx_mesh_name_lod1 = "x_lod1";
    hx_mesh_name_space_model = "x_space";
    lod_0_size_in_pixels = 40; lod_1_size_in_pixels = 0; lod_1_face_to_sun = 1; lod_0_base_color = {1, 0.5, 0};
    scale = {0.01, 0.02, 0.03}; minimum_visible_size_in_pixels = 2; align_to_camera = 1;
  )"));
  CHECK(t.hxFile == "data/objects/x/x.hx");
  CHECK(t.lodCount() == 2);
  CHECK(t.lods[1].meshName == "x_lod1");
  CHECK(!t.lods[2].defined());
  CHECK(t.spaceModel == "x_space");
  CHECK_NEAR(t.lods[0].sizeInPixels, 40, 1e-6);
  CHECK(t.lods[1].faceToSun);
  CHECK_NEAR(t.lods[0].baseColor.y, 0.5, 1e-6);
  CHECK_NEAR(t.scale.z, 0.03, 1e-6);
  CHECK(t.alignToCamera);
  const TrimeshConfig d = TrimeshConfig::fromConfig(config::parse("hx_file = \"a.hx\";"));
  CHECK_NEAR(d.scale.x, 0.01, 1e-7);
  CHECK(d.lodCount() == 0);

  const CharacterMeshConfig c = CharacterMeshConfig::fromConfig(config::parse(R"(
    skin {
      mesh_file = "k.hx"; skin_file = "k.skn";
      skin_mesh_name_lod0 = "k_lod0"; skin_name_lod0 = "k_lod0"; visible_pixel_radius_lod0 = 100;
      skin_mesh_name_lod2 = "k_lod2"; skin_name_lod2 = "gen_lod2"; skin_file_lod2 = "gen.skn";
    };
    mat_list { material { material_name = "a.tga"; }; };
  )"));
  REQUIRE(c.lods.size() == 2);
  CHECK(c.lods[0].meshFile == "k.hx");
  CHECK_NEAR(c.lods[0].visiblePixelRadius, 100, 1e-6);
  CHECK(c.lods[1].index == 2);
  CHECK(c.lods[1].skinFile == "gen.skn");
  CHECK(c.lods[1].meshFile == "k.hx");
  CHECK(c.matListFile.empty());
  const CharacterMeshConfig menu = CharacterMeshConfig::fromConfig(config::parse(R"(
    bone_file = "b.skl"; mat_list = "data/characters/v/plrmshcnf.txt";
    mesh_file = "v.hx"; skin_file = "v.skn"; skin_mesh_name_lod0 = "v0"; skin_name_lod0 = "v0";
  )"));
  CHECK(menu.lods.size() == 1);
  CHECK(menu.boneFile == "b.skl");
  CHECK(menu.matListFile == "data/characters/v/plrmshcnf.txt");
}

// ---- skins -------------------------------------------------------------------------------------

TEST_CASE("model: skn parsing and skinning") {
  Buf b;
  b.str("SKIN").u32(1).u32(2);
  b.u32(0).str("Bip01").u32(1).str("Bip01 Pelvis").str("SIGN");
  b.str("thing").u32(3);
  b.u32(0).f32(1).f32(0).f32(0).f32(1.0f).u32(0);   // vertex 0: bone 0 only
  b.u32(0).f32(0).f32(1).f32(0).f32(0.5f).u32(1);   // vertex 1: half bone 0 ...
  b.u32(1).f32(0).f32(1).f32(0).f32(0.5f).u32(1);   // ... half bone 1
  b.str("SIGN").str("SIGN");
  const SkinFile file = SkinFile::parse(b.b);
  CHECK(file.bones.size() == 2);
  CHECK(file.bones[1] == "Bip01 Pelvis");
  CHECK(file.hasTrailer);
  const Skin* skin = file.find("THING");
  REQUIRE(skin != nullptr);
  CHECK(skin->vertexCount() == 2);
  CHECK(skin->influences[2].bone == 1u);

  Affine bone0, bone1;
  bone0.t = {10, 0, 0};
  bone1.r = rotZ(std::numbers::pi_v<float> / 2);  // (0,1,0) -> (-1,0,0)
  bone1.t = {0, 0, 5};
  const Affine bones[] = {bone0, bone1};
  const auto v = skinVertices(*skin, bones, 3);
  REQUIRE(v.size() == 3);
  CHECK(near(v[0], {11, 0, 0}));
  CHECK(near(v[1], Vec3{10, 1, 0} * 0.5f + Vec3{-1, 0, 5} * 0.5f));
  CHECK(near(v[2], {0, 0, 0}));
  const auto scaled = skinVertices(*skin, bones, 0, 2.0f);
  CHECK(near(scaled[0], {12, 0, 0}));
  CHECK_THROWS(skinVertices(*skin, std::span(bones, 1)));

  auto bad = b.b;
  bad[0] = 'X';
  CHECK_THROWS(SkinFile::parse(bad));
  CHECK_THROWS(SkinFile::parse(std::span(b.b).first(b.b.size() - 12)));  // truncated
  Buf badBone;
  badBone.str("SKIN").u32(1).u32(1).u32(0).str("Bip01").str("SIGN");
  badBone.str("s").u32(1).u32(5).f32(0).f32(0).f32(0).f32(1).u32(0).str("SIGN");
  CHECK_THROWS(SkinFile::parse(badBone.b));  // bone 5 of 1
}

// ---- textures ----------------------------------------------------------------------------------

TEST_CASE("model: texture search entries per detail setting") {
  const auto veryHigh = TextureResolver::searchEntries("Very high", "24 Bit");
  const std::vector<std::string> expected = {"hires/24bit/", "", "medres/24bit/", "lores/24bit/", "hires/24bit/",
                                             "vlores/24bit/", "medres/256/", "lores/256/", "hires/256/", "vlores/256/"};
  CHECK(veryHigh == expected);
  const auto low = TextureResolver::searchEntries("Low", "24 Bit");
  CHECK(low.size() == 11);
  CHECK(low[0] == "vlores/24bit/");
  CHECK(low[2] == "lores/24bit/");
  const auto normal256 = TextureResolver::searchEntries("Normal", "256");
  CHECK(normal256[0] == "lores/256/");
  CHECK(normal256[1].empty());
  CHECK(normal256[2] == "lores/24bit/");
  CHECK(normal256[3] == "medres/256/");
  CHECK(normal256.size() == 12);
  CHECK(TextureResolver::searchEntries("weird", "24 Bit")[0] == "medres/24bit/");
}

TEST_CASE("model: texture resolver order and .jpg in 256 folders") {
  TempDir t;
  t.write("Data/Obj/medres/24bit/a.tga", "m");
  t.write("Data/Obj/a.tga", "f");
  t.write("Data/Obj/medres/24bit/b.tga", "m");
  t.write("Data/Obj/HIRES/24BIT/C.TGA", "h");
  t.write("Data/Obj/c.tga", "f");
  t.write("Data/Obj/medres/256/d.TGA", "p");
  GameFs gfs(t.root);
  const TextureResolver r(gfs, "Very high", "24 Bit");
  auto a = r.resolve("data\\obj\\a.tga");
  REQUIRE(a);
  CHECK(a->entry.empty());  // the folder itself comes before the medres fallback
  auto b = r.resolve("data/obj/b.tga");
  REQUIRE(b);
  CHECK(b->entry == "medres/24bit/");
  auto c = r.resolve("data/obj/c.tga");
  REQUIRE(c);
  CHECK(c->entry == "hires/24bit/");
  CHECK(c->file.filename() == "C.TGA");
  auto d = r.resolve("data/obj/d.jpg");  // only the 256 set has it, as .TGA
  REQUIRE(d);
  CHECK(d->entry == "medres/256/");
  CHECK(!r.resolve("data/obj/missing.tga"));
  const TextureResolver r256(gfs, "High", "256");
  auto a256 = r256.resolve("data/obj/a.tga");
  REQUIRE(a256);
  CHECK(a256->entry.empty());
  CHECK(!r.load("data/obj/missing.tga"));
}

// ---- object classes and the loader ---------------------------------------------------------------

TEST_CASE("model: object classes, weather override and mesh parts") {
  ObjectClasses classes;
  classes.add(config::parse(R"(
    Tree_Class { collision_sound_file = "s.au"; trimesh_file = "t/tricnf.txt"; material_file = "t/matlist.txt";
                 two_sided = 1; angle_random = {6.28, 0.5, 0.5}; scale_random = 10;
                 trimesh_file_2 = "t/tricnf_2.txt"; material_file_2 = "t/matlist_2.txt"; transparent_2 = 1; };
    Lamp_Class { collision_sound_file = "s.au"; };
    Lamp_Mesh { trimesh_file = "lamp/day.txt"; material_file = "lamp/m.txt"; };
    Pole_Mesh { trimesh_file = "pole/a.txt"; };
  )"), false);
  classes.add(config::parse(R"(
    Lamp_Mesh { trimesh_file = "lamp/night.txt"; material_file = "lamp/m.txt"; enable_melt = 0; };
    Lamp_Mesh { trimesh_file = "lamp/night_2.txt"; material_file = "lamp/m2.txt"; };
  )"), true);
  CHECK(classes.classOf("tree") != nullptr);
  const auto tree = classes.meshClasses("Tree");
  REQUIRE(tree.size() == 2);
  CHECK(tree[0].trimeshFile == "t/tricnf.txt");
  CHECK(tree[0].twoSided);
  CHECK(!tree[0].transparent);
  CHECK(tree[0].enableMelt);
  CHECK_NEAR(tree[0].angleRandom.x, 6.28, 1e-5);
  CHECK_NEAR(tree[0].scaleRandom, 10, 1e-6);
  CHECK(tree[1].trimeshFile == "t/tricnf_2.txt");
  CHECK(tree[1].transparent);
  const auto lamp = classes.meshClasses("lamp");
  REQUIRE(lamp.size() == 2);  // the weather file replaced the general Lamp_Mesh
  CHECK(lamp[0].trimeshFile == "lamp/night.txt");
  CHECK(!lamp[0].enableMelt);
  CHECK(lamp[1].segmentName == "Lamp_Mesh");
  CHECK(classes.meshClasses("Pole").size() == 1);
  CHECK(classes.meshClasses("Nothing").empty());
}

TEST_CASE("model: loader builds a bound model from configs") {
  TempDir t;
  t.write("Data/Objects/Quad/quad.hx", quadFile());
  t.write("Data/Objects/Quad/tricnf.txt",
          "hx_file = \"data/objects/quad/QUAD.HX\";\nhx_mesh_name_lod0 = \"quad_lod0\";\n"
          "hx_mesh_name_space_model = \"Quad_lod0\";\nscale = {1, 1, 1};\n");
  t.write("Data/Objects/Quad/matlist.txt", "material { material_name = \"Wood.tga\"; texture = \"w.tga\"; };\n");
  t.write("Data/General/System_Classes.txt", "Resource_Handler { object_default_x_angle = 1.5708; };\n");
  t.write("Data/General/Object_Classes.txt",
          "Quad_Class { trimesh_file = \"data/objects/quad/tricnf.txt\"; material_file = \"data/objects/quad/matlist.txt\"; };\n"
          "Broken_Class { trimesh_file = \"data/objects/none/tricnf.txt\"; material_file = \"x\"; };\n");
  GameFs gfs(t.root);

  ModelLoader plain(gfs);
  auto model = plain.load("data/objects/quad/tricnf.txt", "data/objects/quad/matlist.txt");
  REQUIRE(model);
  CHECK(model->mesh.triangleCount() == 2);
  CHECK(model->binding.byName == 1);
  CHECK(model->binding.fallback == 1);
  CHECK(near(model->mesh.boundsMax, {110, 210, 300}));
  auto space = plain.load("data/objects/quad/tricnf.txt", "", -1);
  REQUIRE(space);
  CHECK(space->binding.noList == 2);
  CHECK(!plain.load("data/objects/quad/tricnf.txt", "", 1));  // no LOD 1
  CHECK(!plain.lastError().empty());
  CHECK(plain.hxFile("data/objects/quad/quad.hx") == plain.hxFile("DATA/OBJECTS/QUAD/QUAD.HX"));

  const Mat3 base = objectBaseMatrix(gfs);
  CHECK(near(base * Vec3{0, 0, 1}, {0, -1, 0}, 1e-4f));
  ModelLoader level = ModelLoader::forLevelObjects(gfs);
  const ObjectClasses classes = ObjectClasses::load(gfs, "night");  // no weather file: general only
  auto parts = level.loadObject(classes, "Quad");
  REQUIRE(parts.size() == 1);
  CHECK(near(parts[0].model.mesh.boundsMin, {100, -300, 200}, 1e-2f));
  CHECK(level.loadObject(classes, "Broken").empty());
  CHECK(!level.lastError().empty());

  TempDir empty;
  GameFs none(empty.root);
  CHECK(near(objectBaseMatrix(none) * Vec3{0, 0, 1}, {0, -1, 0}, 1e-6f));  // the game's default, π/2
}

TEST_CASE("model: morph data files and animated mesh classes") {
  const config::Segment root = config::parse(R"(
settings
{
  banner_wide
  {
    material_list { material { material_name = "testi.tga"; texture = "x/start.tga"; }; };
    mesh { hx_name = "data/banner.hx"; default_mesh_name = "hexa02"; scale = {0.01,0.02,0.03}; };
  };
};
sequence
{
  settings { name = "looping"; hx_name = "data/banner.hx"; };
  frame { banner_wide { mesh_name = "hexa02"; }; general { weight = 1.0; }; };
  frame { banner_wide { mesh_name = "hexa03"; }; general { weight = 3.0; }; };
};
)");
  const auto data = MorphData::fromConfig(root, "Banner_Wide");
  REQUIRE(data);
  CHECK(data->hxFile == "data/banner.hx");
  CHECK(data->defaultMeshName == "hexa02");
  CHECK_NEAR(data->scale.y, 0.02, 1e-6);
  REQUIRE(data->materials.size() == 1);
  CHECK(data->materials.materials[0].texture == "x/start.tga");
  const MorphSequence* seq = data->sequence("LOOPING");
  REQUIRE(seq);
  REQUIRE(seq->frames.size() == 2);
  CHECK(seq->frames[1].meshName == "hexa03");
  CHECK_NEAR(seq->frames[1].weight, 3.0, 1e-6);
  CHECK(!MorphData::fromConfig(root, "banner_flag"));

  ObjectClasses oc;
  oc.add(config::parse(R"(
Banner_Wide_Class { collision_sound_file = "a.au"; animated_texture_id = 2; };
Banner_Wide_Animated_Mesh { morph_data_file = "m.txt"; object_name = "banner_wide"; sequence_name = "looping"; };
Start_Point_Class { };
Camera_Class { editor_trimesh_file = "data/general/objects/editor_camera/tricnf.txt"; };
Marker_Class { trimesh_file = "data/general/objects/Editor_Cross/tricnf.txt"; };
Rock_Class { trimesh_file = "data/levels/alpine/objects/rock_1/tricnf.txt"; };
Crowd_Class { };
Crowd_2D_Mesh { trimesh_file = "data/levels/village/objects/plane_audience_01/tricnf.txt"; transparent = 1; };
Animated_Mesh_Texture { filename = "w_Start.jpg"; idx = 0; };
Animated_Mesh_Texture { filename = "w_Finish.jpg"; idx = 2; };
)"), false);
  const auto animated = oc.animatedMeshClasses("banner_wide");
  REQUIRE(animated.size() == 1);
  CHECK(animated[0].objectName == "banner_wide");
  CHECK_NEAR(animated[0].scale, 0.01, 1e-7);  // the game's defaults (0x100d4ca0)
  CHECK_NEAR(animated[0].speed, 0.01, 1e-7);
  CHECK(animated[0].texIdx == 0);
  const auto textures = oc.animatedMeshTextures();
  CHECK(textures.size() == 2);
  CHECK(textures.at(2) == "w_Finish.jpg");
  CHECK(drawKind(oc, "Banner_Wide") == DrawKind::Animated);
  CHECK(drawKind(oc, "Start_Point") == DrawKind::EditorOnly);
  CHECK(drawKind(oc, "Camera") == DrawKind::EditorOnly);
  CHECK(drawKind(oc, "Marker") == DrawKind::EditorOnly);
  CHECK(drawKind(oc, "Rock") == DrawKind::Mesh);
  CHECK(drawKind(oc, "Crowd") == DrawKind::Mesh);
  CHECK(oc.flatMeshClasses("crowd").size() == 1);
  CHECK(oc.meshClasses("crowd").empty());
  CHECK(drawKind(oc, "Unknown_Thing") == DrawKind::Missing);
}
