// Unit tests for the level loaders on small synthetic data built in memory (no game data needed).
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "core/config.hpp"
#include "level/ai_paths.hpp"
#include "level/level.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::level;
namespace fs = std::filesystem;

namespace {

struct Bytes {
  std::vector<std::uint8_t> data;
  Bytes& u8(std::uint8_t v) {
    data.push_back(v);
    return *this;
  }
  Bytes& u32(std::uint32_t v) {
    for (int i = 0; i < 4; ++i) data.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    return *this;
  }
  Bytes& f32(float v) {
    std::uint32_t bits;
    std::memcpy(&bits, &v, 4);
    return u32(bits);
  }
};

ConfigDoc parse(const char* text) { return std::make_shared<const config::Segment>(config::parse(text)); }

// F[z][x] = a*x + b*z + c on a w x h grid.
Terrain linearTerrain(int w, int h, float ps, float a, float b, float c) {
  std::vector<float> F(static_cast<std::size_t>(w) * h);
  for (int z = 0; z < h; ++z)
    for (int x = 0; x < w; ++x) F[static_cast<std::size_t>(z) * w + x] = a * x + b * z + c;
  return Terrain(w, h, ps, std::move(F));
}

// A temporary game folder, removed again at the end of the test.
struct TempGame {
  fs::path root;
  TempGame() {
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    root = fs::temp_directory_path() / ("supreme_level_test_" + std::to_string(tick));
    fs::create_directories(root);
  }
  ~TempGame() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
  void write(const std::string& rel, const std::vector<std::uint8_t>& bytes) const {
    const fs::path p = root / rel;
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()),
                                             static_cast<std::streamsize>(bytes.size()));
  }
  void write(const std::string& rel, const std::string& text) const {
    write(rel, std::vector<std::uint8_t>(text.begin(), text.end()));
  }
};

}  // namespace

// ---- terrain --------------------------------------------------------------------------------------

TEST_CASE("level: B-spline ground on a constant grid") {
  const Terrain t = linearTerrain(32, 32, 4.0f, 0, 0, 5.0f);
  for (double x : {-50.0, 0.0, 3.3, 64.0, 127.9, 500.0})
    for (double z : {-10.0, 0.0, 77.7, 200.0}) CHECK_NEAR(t.sample(x, z), 20.0, 1e-9);
  const Vec3 n = t.normal(40.0, 40.0);
  CHECK_NEAR(n.x, 0.0, 1e-7);
  CHECK_NEAR(n.y, -1.0, 1e-7);
  CHECK_NEAR(n.z, 0.0, 1e-7);
  CHECK_NEAR(t.worldSizeX(), 128.0, 0);
  CHECK_NEAR(t.worldSizeZ(), 128.0, 0);
}

TEST_CASE("level: B-spline ground reproduces a linear grid with the -2 offset") {
  // A cubic B-spline reproduces linear data. With u = x/ps - 2 the curve at x = j*ps is centred on
  // control point j-1, so y(x, z) = ps * (a*(x/ps - 1) + b*(z/ps - 1) + c) away from the edges.
  const float ps = 2.0f, a = 0.5f, b = -1.25f, c = 3.0f;
  const Terrain t = linearTerrain(32, 64, ps, a, b, c);
  for (double x : {10.0, 11.3, 20.0, 37.9})
    for (double z : {12.0, 50.5, 99.99}) CHECK_NEAR(t.sample(x, z), ps * (a * (x / ps - 1) + b * (z / ps - 1) + c), 1e-9);
  const Vec3 n = t.normal(20.5, 40.25);
  const double len = std::sqrt(a * a + 1.0 + b * b);
  CHECK_NEAR(n.x, a / len, 1e-6);
  CHECK_NEAR(n.y, -1.0 / len, 1e-6);
  CHECK_NEAR(n.z, b / len, 1e-6);
  // Edge clamping: far left every x index clamps to column 0, so only the z term remains.
  CHECK_NEAR(t.sample(-100.0, 50.0), ps * (b * (50.0 / ps - 1) + c), 1e-9);
  CHECK_NEAR(t.sample(-1e30, 50.0), ps * (b * (50.0 / ps - 1) + c), 1e-9);
  // Far right: column 31.
  CHECK_NEAR(t.sample(1e6, 50.0), ps * (a * 31 + b * (50.0 / ps - 1) + c), 1e-9);
  CHECK(std::isnan(t.sample(std::nan(""), 1.0)));
}

TEST_CASE("level: B-spline matches the reference formula at a non-linear point") {
  // F = x^2 (column index squared). At u in cell i0 with fraction t, the curve is sum w_k(t) (i0+k)^2.
  std::vector<float> F(32 * 32);
  for (int z = 0; z < 32; ++z)
    for (int x = 0; x < 32; ++x) F[z * 32 + x] = static_cast<float>(x * x);
  const Terrain t(32, 32, 1.0f, F);
  const double x = 10.25;  // u = 8.25: i0 = 8, t = 0.25
  const double s = 0.25, w[4] = {std::pow(1 - s, 3) / 6, (3 * s * s * s - 6 * s * s + 4) / 6,
                                 (-3 * s * s * s + 3 * s * s + 3 * s + 1) / 6, s * s * s / 6};
  double expect = 0;
  for (int k = 0; k < 4; ++k) expect += w[k] * (8 + k) * (8 + k);
  CHECK_NEAR(t.sample(x, 16.0), expect, 1e-9);
}

TEST_CASE("level: float grid decoding") {
  Bytes b;
  b.u32(2).u32(1).f32(1.5f).f32(-2.0f);
  const FloatGrid g = decodeFloatGrid(b.data);
  CHECK(g.width == 2);
  CHECK(g.height == 1);
  CHECK_NEAR(g.at(1, 0), -2.0, 0);
  b.f32(0);  // one value too many
  CHECK_THROWS(decodeFloatGrid(b.data));
  CHECK_THROWS(decodeFloatGrid(std::vector<std::uint8_t>{1, 0, 0}));
}

TEST_CASE("level: TGA height path (profile bilinear + detail, byte 0 = blue)") {
  Image detail;
  detail.width = 2, detail.height = 2, detail.sourceChannels = 3;
  detail.rgba = {0, 0, 0, 255, 0, 0, 255, 255, 0, 0, 51, 255, 0, 0, 102, 255};  // blue 0, 255, 51, 102
  Image profile;
  profile.width = 2, profile.height = 2, profile.sourceChannels = 3;
  profile.rgba = {9, 9, 0, 255, 9, 9, 255, 255, 9, 9, 0, 255, 9, 9, 255, 255};  // blue 0 | 255 per row
  const auto raw = tgaHeights(detail, &profile, {0, -510, 0}, {10, -41, 0});
  REQUIRE(raw.size() == 4);
  // Cell (0,0): profile at u=0 -> 0; detail 0 -> 10.
  CHECK_NEAR(raw[0], 10.0, 1e-4);
  // Cell (1,0): profile at u=0.5 -> fx=1 = w-1 -> edge: ix=0, t=1 -> 255 -> -510; detail 255 -> -41.
  CHECK_NEAR(raw[1], -510.0 - 41.0, 1e-4);
  // Cell (0,1): profile at v=0.5 -> row edge -> row 1, column 0 -> 0; detail 51 -> 10 + 51*(-51/255) = -0.2.
  CHECK_NEAR(raw[2], -0.2, 1e-4);
  // Without a profile only the detail term remains.
  const auto onlyDetail = tgaHeights(detail, nullptr, {0, -510, 0}, {10, -41, 0});
  CHECK_NEAR(onlyDetail[3], 10.0 + 102.0 * (-51.0 / 255.0), 1e-4);
}

// ---- shadow map -----------------------------------------------------------------------------------

TEST_CASE("level: shadow map lookup and size check") {
  const Terrain t = linearTerrain(32, 32, 0.25f, 0, 0, 0);  // expected shadow size 4x4
  int ew = 0, eh = 0;
  expectedShadowSize(t, ew, eh);
  CHECK(ew == 4);
  CHECK(eh == 4);
  Bytes b;
  b.u32(1).u32(4).u32(4);
  const std::uint8_t texels[16] = {0, 0, 0, 0,  //
                                   0, 100, 200, 0,  //
                                   0, 28, 44, 0,  //
                                   0, 0, 0, 255};
  for (std::uint8_t v : texels) b.u8(v);
  const ShadowMap m = decodeShadowMap(b.data, ew, eh);
  CHECK(m.status == ShadowMap::Status::Loaded);
  CHECK(m.hasBakedShadows());
  CHECK(m.version == 1);
  // u = round(x/2), v = round(z/2); block (1,1)..(2,2) = 100+200+28+44 = 372.
  CHECK_NEAR(m.light(2.0, 2.0), 1.0 - 372.0 / 1024.0, 1e-6);
  // Round half to even: x = 1 -> 0.5 -> 0; x = 3 -> 1.5 -> 2.
  CHECK_NEAR(m.light(1.0, 1.0), 1.0 - 100.0 / 1024.0, 1e-6);   // block (0,0)
  CHECK_NEAR(m.light(3.0, 3.0), 1.0 - (44.0 + 255.0) / 1024.0, 1e-6);  // block (2,2)
  // Outside (the 2x2 block must fit): 0.0, as in the game.
  CHECK_NEAR(m.light(6.0, 2.0), 0.0, 0);
  CHECK_NEAR(m.light(-2.0, 2.0), 0.0, 0);
  CHECK_NEAR(m.light(2.0, 1e30), 0.0, 0);

  // Wrong size: the game zero-fills (no baked shadows).
  const ShadowMap wrong = decodeShadowMap(b.data, 8, 4);
  CHECK(wrong.status == ShadowMap::Status::WrongSize);
  CHECK(!wrong.hasBakedShadows());
  CHECK(wrong.fileWidth == 4);
  CHECK(wrong.width == 8);
  CHECK_NEAR(wrong.light(2.0, 2.0), 1.0, 0);
  b.u8(0);
  CHECK_THROWS(decodeShadowMap(b.data, 4, 4));  // trailing byte
}

// ---- material map ---------------------------------------------------------------------------------

TEST_CASE("level: material map patch types 0-3") {
  Bytes b;
  b.u32(4).u32(1);
  b.u32(0);                                 // type 0
  b.u32(1).u8(200).u8(55).u8(3).u8(5);      // type 1: w0 200, m0 3, m1 5
  b.u32(2).u8(7).u8(9);                     // type 2: mA 7, mB 9, t[k] = k (t[0] = 0)
  for (int k = 0; k < 256; ++k) b.u8(static_cast<std::uint8_t>(k));
  b.u32(3);                                 // type 3: t[k] = 255 - k, packed = (k & 15) | ((k >> 4) << 4)
  for (int k = 0; k < 256; ++k) b.u8(static_cast<std::uint8_t>(255 - k));
  for (int k = 0; k < 256; ++k) b.u8(static_cast<std::uint8_t>(k));
  const MaterialMap m = decodeMaterialMap(b.data);
  CHECK(m.patchesX == 4);
  CHECK(m.patchesZ == 1);
  CHECK(m.width == 64);
  CHECK(m.height == 16);
  CHECK(m.patchTypeCounts[0] == 1 && m.patchTypeCounts[1] == 1 && m.patchTypeCounts[2] == 1 && m.patchTypeCounts[3] == 1);
  // type 0
  CHECK(m.w0[m.index(5, 7)] == 255 && m.m0[m.index(5, 7)] == 0);
  // type 1
  CHECK(m.w0[m.index(16 + 4, 9)] == 200 && m.m0[m.index(16 + 4, 9)] == 3 && m.m1[m.index(16 + 4, 9)] == 5);
  // type 2: texel (col 3, row 2) -> k = 35
  CHECK(m.w0[m.index(32 + 3, 2)] == 35 && m.m0[m.index(32 + 3, 2)] == 7 && m.m1[m.index(32 + 3, 2)] == 9);
  // type 2, t = 0: fully mB
  CHECK(m.w0[m.index(32, 0)] == 255 && m.m0[m.index(32, 0)] == 9);
  // type 3: texel (col 10, row 6) -> k = 106 = 0x6a: w0 149, m0 10, m1 6
  CHECK(m.w0[m.index(48 + 10, 6)] == 149 && m.m0[m.index(48 + 10, 6)] == 10 && m.m1[m.index(48 + 10, 6)] == 6);

  Bytes bad;
  bad.u32(1).u32(1).u32(4);
  CHECK_THROWS(decodeMaterialMap(bad.data));  // illegal patch type
  Bytes trailing;
  trailing.u32(1).u32(1).u32(0).u8(0);
  CHECK_THROWS(decodeMaterialMap(trailing.data));
  Bytes truncated;
  truncated.u32(1).u32(1).u32(3).u8(0);
  CHECK_THROWS(decodeMaterialMap(truncated.data));

  int px = 0, pz = 0;
  expectedMaterialPatches(224, 768, 4, 4, 0, px, pz);
  CHECK(px == 56 && pz == 192);
  expectedMaterialPatches(224, 768, 4, 4, 3, px, pz);
  CHECK(px == 7 && pz == 24);
  expectedMaterialPatches(416, 1056, 0.5f, 0.5f, 1, px, pz);  // 13x33 -> 7x17 (ceil)
  CHECK(px == 7 && pz == 17);
  CHECK(materialMapPath("a/Material_Map.bin", 0) == "a/Material_Map.bin");
  CHECK(materialMapPath("a/Material_Map.bin", 2) == "a/Material_Map.bin2");
}

TEST_CASE("level: material config keys") {
  const auto doc = parse(
      "material_name = \"Void material\"; texture_file = \"x.jpg\"; texture_u = 0.25;"
      "texture_u_offset = 0.5; texture_v_offset_delta = -0.01;");
  const MaterialConfig c = readMaterialConfig(*doc, doc);
  CHECK(c.materialName == kVoidMaterialName);
  CHECK(c.textureFile == "x.jpg");
  CHECK_NEAR(c.textureU, 0.25, 1e-7);
  CHECK_NEAR(c.textureV, 0.1, 1e-7);  // default
  CHECK_NEAR(c.uOffset, 0.5, 1e-7);
  CHECK_NEAR(c.vOffsetDelta, -0.01, 1e-7);
}

// ---- Level_Data segments ----------------------------------------------------------------------------

TEST_CASE("level: Ground_Mesh_Resource spelling trap") {
  const auto doc = parse(
      "Ground_Mesh_Resource { ground_resource_file = \"a/Resource_Config.txt\";"
      " distance_1__ = 25; _distance_2__ = 45; distance_5__ = 120; distance_5_ = 130; distance_6__ = 220;"
      " u_tiling = 4; max_polygons_per_line = 512; };");
  const GroundMeshResource g = readGroundMeshResource(*doc->segment("Ground_Mesh_Resource"));
  CHECK(g.groundResourceFile == "a/Resource_Config.txt");
  CHECK_NEAR(g.distances[0], 20, 0);  // distance_1__ is not read
  CHECK_NEAR(g.distances[1], 45, 0);  // _distance_2__ is
  CHECK_NEAR(g.distances[4], 110, 0);
  CHECK_NEAR(g.uTiling, 4, 0);
  CHECK_NEAR(g.vTiling, 8, 0);
  CHECK(g.maxPolygonsPerLine == 512);
  CHECK(g.ignoredDistanceKeys.size() == 4);
  const GroundMeshResource d = readGroundMeshResource(*parse("Ground_Mesh_Resource {};")->segment("Ground_Mesh_Resource"));
  CHECK(d.groundResourceFile == GroundMeshResource::kDefaultResourceFile);
}

TEST_CASE("level: Light_Class settings") {
  const auto doc = parse(
      "Light_Class { ambient_intensity = 1.5; ambient_color = {0.05,0.1,0.3}; sun_direction = {-0.5,-0.55,0};"
      " sun_intensity = 3; shadow_map_file = \"data/x/shadow.qua\"; fog_end = 900; };");
  const LightSettings l = readLightSettings(*doc->segment("Light_Class"));
  CHECK_NEAR(l.ambientIntensity, 1.5, 1e-7);
  CHECK_NEAR(l.ambientColor.z, 0.3, 1e-7);
  CHECK_NEAR(l.sunDirection.y, -0.55, 1e-7);
  CHECK(l.shadowMapPath() == "data/x/shadow.qua.bin");
  CHECK_NEAR(l.fogStart, 700, 0);
  CHECK_NEAR(l.fogEnd, 900, 0);
  const LightSettings d = readLightSettings(*parse("Light_Class {};")->segment("Light_Class"));
  CHECK(d.shadowMapPath() == "Shadow_Map.qua.bin");
}

TEST_CASE("level: Resource_Config defaults") {
  const ResourceConfig r = readResourceConfig(*parse("height_map_pixel_size = 4; binary_map_file = \"m.bin\";"));
  CHECK_NEAR(r.heightMapPixelSize, 4, 0);
  CHECK(r.binaryMapFile == "m.bin");
  CHECK_NEAR(r.materialMapScale.x, 2, 0);
  CHECK_NEAR(r.profileMapRange.y, -500, 0);
  CHECK_NEAR(r.heightMapRange.y, -50, 0);
  CHECK(r.heightMapDeltaFile == "height_delta.bin");
}

// ---- objects ----------------------------------------------------------------------------------------

TEST_CASE("level: Object_Data placement and special types") {
  const Terrain t = linearTerrain(32, 32, 4.0f, 0.5f, 0.25f, -10.0f);
  const auto doc = parse(R"(
Tree_Fir_2 { uniform_scale = 1.5; loc = {40,-999,60}; level_inclusion_mask = -1; offset = {0,-2,1};
             quat = {0.5,{0.5,-0.5,0.5}}; melt_height = 0.9; };
Fence { name = "f"; height = 0.1; trimesh_idx_list = "41"; transparent = 1;
        control_points = { {1,0,2}, {3,0,4}, {5,0,6} }; };
Camera { loc = {20,0,20}; camera_type = 1; camera_speed = {1,1,0}; timeout = 20; };
Check_Point_2 { loc = {10,0,10}; };
Player_Start_Location { loc = {30,0,8}; };
Check_Point_1 { loc = {12,0,10}; };
Start_Point { loc = {1,0,1}; };
Finish_Point { loc = {2,0,2}; };
)");
  const Objects o = readObjects(doc, t);
  REQUIRE(o.objects.size() == 7);
  REQUIRE(o.fences.size() == 1);
  const PlacedObject& tree = o.objects[0];
  CHECK(tree.type == "Tree_Fir_2");
  CHECK_NEAR(tree.uniformScale, 1.5, 0);
  CHECK(tree.levelInclusionMask == -1);
  CHECK_NEAR(tree.meltHeight, 0.9, 1e-7);
  CHECK_NEAR(tree.quat.w, 0.5, 0);
  CHECK_NEAR(tree.quat.y, -0.5, 0);
  // loc.y (-999) is ignored: y = ground(40, 60) + offset.y.
  CHECK_NEAR(tree.position.x, 40, 1e-6);
  CHECK_NEAR(tree.position.y, t.sample(40, 60) - 2.0, 1e-4);
  CHECK_NEAR(tree.position.z, 61, 1e-6);
  CHECK_NEAR(tree.loc.y, -999, 0);

  const Fence& f = o.fences[0];
  CHECK(f.name == "f");
  CHECK(f.trimeshIdxList == "41");
  CHECK(f.transparent);
  CHECK_NEAR(f.height, 0.1, 1e-7);
  CHECK_NEAR(f.width, 1, 0);
  REQUIRE(f.controlPoints.size() == 3);
  CHECK_NEAR(f.controlPoints[2].z, 6, 0);

  REQUIRE(o.cameras.size() == 1);
  CHECK(o.objects[o.cameras[0].object].type == "Camera");
  CHECK(o.cameras[0].cameraType == 1);
  CHECK_NEAR(o.cameras[0].timeout, 20, 0);
  CHECK(o.playerStarts.size() == 1);
  REQUIRE(o.startPoint && o.finishPoint);
  CHECK(o.objects[*o.finishPoint].type == "Finish_Point");
  REQUIRE(o.checkPoints.size() == 2);
  CHECK(o.checkPoints[0].first == 1);
  CHECK(o.objects[o.checkPoints[0].second].type == "Check_Point_1");
  CHECK(o.ofType("check_point_2").size() == 1);
  CHECK(o.first("Camera") == &o.objects[o.cameras[0].object]);
  CHECK(o.first("Nope") == nullptr);

  // Detail_Config's object_location_offset shifts loc before snapping.
  const Objects shifted = readObjects(doc, t, {4, -8});
  CHECK_NEAR(shifted.objects[0].position.x, 44, 1e-6);
  CHECK_NEAR(shifted.objects[0].position.y, t.sample(44, 52) - 2.0, 1e-4);
}

TEST_CASE("level: quaternion to matrix") {
  const Quat q{std::cos(0.5f), 0, std::sin(0.5f), 0};  // 1 rad about y
  const auto m = q.matrix();
  CHECK_NEAR(m[0], std::cos(1.0), 1e-6);
  CHECK_NEAR(m[2], std::sin(1.0), 1e-6);
  CHECK_NEAR(m[4], 1.0, 1e-6);
  CHECK_NEAR(m[6], -std::sin(1.0), 1e-6);
  const auto id = Quat{0, 0, 0, 0}.matrix();
  CHECK_NEAR(id[0], 1, 0);
  CHECK_NEAR(id[1], 0, 0);
}

// ---- AI paths ---------------------------------------------------------------------------------------

TEST_CASE("level: AI path records and Summary.lst") {
  Bytes b;
  b.u32(1).f32(10).f32(20).f32(0).u32(2).f32(11).f32(25).f32(0.8f);
  const AiPath p = decodeAiPath(b.data);
  REQUIRE(p.waypoints.size() == 2);
  CHECK(p.waypoints[1].kind == 2);
  CHECK_NEAR(p.waypoints[1].z, 25, 0);
  CHECK_NEAR(p.waypoints[1].param, 0.8, 1e-7);
  b.u8(0);
  CHECK_THROWS(decodeAiPath(b.data));
  const auto rows = parseAiSummary("0\t127.019\t35\r\n1\t600\t0\r\n\r\nbad line\n2 131.5 4");
  REQUIRE(rows.size() == 3);
  CHECK(rows[0].runs == 35);
  CHECK_NEAR(rows[0].time, 127.019, 1e-9);
  CHECK_NEAR(rows[1].time, 600, 0);
  CHECK(rows[2].index == 2);
}

// ---- the whole chain on a synthetic game folder ------------------------------------------------------

TEST_CASE("level: loadLevel on a synthetic game folder") {
  TempGame game;
  const std::string course = "Data/Levels/Test/Tracks/Easy";
  game.write(course + "/day/Level_Data.txt",
             "Ground_Mesh_Resource { ground_resource_file = \"data/levels/test/tracks/easy/resource_config.txt\";"
             " distance_5__ = 120; };\n"
             "Light_Class { shadow_map_file = \"data/levels/test/tracks/easy/day/shadow.qua\"; };\n"
             "Environment_Cube { env_cube_file = \"cube.txt\"; };\n");
  game.write(course + "/night/Level_Data.txt",
             "Ground_Mesh_Resource { ground_resource_file = \"" + course + "/Resource_Config.txt\"; };\n"
             "Light_Class { shadow_map_file = \"" + course + "/night/shadow.qua\"; };\n");
  game.write(course + "/Resource_Config.txt",
             "materials_file = \"" + course + "/Land_Materials.txt\";\n"
             "material_binary_map = \"" + course + "/Material_Map.bin\";\n"
             "material_map_scale = {0.5,0.5,0};\nheight_map_pixel_size = 2;\n"
             "binary_map_file = \"" + course + "/terrain.bin\";\nbinary_map_scale = 0.5;\n"
             "height_map_delta_file = \"" + course + "/height_delta.bin\";\n");
  Bytes grid, delta;
  grid.u32(32).u32(32);
  delta.u32(32).u32(32);
  for (int i = 0; i < 32 * 32; ++i) {
    grid.f32(8.0f);
    delta.f32(i == 32 * 32 - 1 ? 1.9367712e31f : 1.0f);  // a garbage value like Alpine's
  }
  game.write(course + "/terrain.bin", grid.data);
  game.write(course + "/height_delta.bin", delta.data);
  // Shadow: day has the right size (32x32), night a wrong one.
  Bytes shadow;
  shadow.u32(1).u32(32).u32(32);
  for (int i = 0; i < 32 * 32; ++i) shadow.u8(0);
  game.write(course + "/day/shadow.qua.bin", shadow.data);
  Bytes small;
  small.u32(1).u32(2).u32(2).u8(0).u8(0).u8(0).u8(0);
  game.write(course + "/night/shadow.qua.bin", small.data);
  // Material map: grid 32 * 0.5 / 16 = 1 patch; only level 0 present.
  Bytes mm;
  mm.u32(1).u32(1).u32(1).u8(255).u8(0).u8(1).u8(0);
  game.write(course + "/Material_Map.bin", mm.data);
  game.write(course + "/Land_Materials.txt",
             "Material_Entry { Config_Entry { material_file = \"Data/Levels/Material_Configs/Snow.txt\"; textures = 1; };"
             " Texture_Entry { blend_coefficient = 1; texture_file = \"snow.jpg\"; }; };\n"
             "Material_Entry { Config_Entry { material_file = \"Data/Levels/Material_Configs/Void.txt\"; }; };\n");
  game.write("Data/Levels/Material_Configs/Snow.txt", "material_name = \"Snow00 material\"; texture_u = 0.2;");
  game.write("Data/Levels/Material_Configs/Void.txt", "material_name = \"Void material\";");
  game.write(course + "/Object_Data.txt", "Tree { loc = {20,0,30}; offset = {0,-1,0}; };\n");
  Bytes ai;
  ai.u32(1).f32(1).f32(2).f32(0);
  game.write(course + "/AI_Paths/AI_Path_0.dat", ai.data);
  game.write(course + "/AI_Paths/AI_Path_1.dat", ai.data);
  game.write(course + "/AI_Paths/AI_Path_3.dat", ai.data);  // not reached: 2 is missing

  const GameFs gfs(game.root);
  const auto refs = findLevels(gfs);
  REQUIRE(refs.size() == 2);
  CHECK(refs[0].name() == "Test/Tracks/Easy/day");
  CHECK(refs[0].courseDir() == course);

  const Level day = loadLevel(gfs, refs[0]);
  CHECK(day.terrain.source() == Terrain::Source::Binary);
  CHECK(day.terrain.clampedDeltaValues == 1);
  CHECK_NEAR(day.terrain.gridAt(3, 3), 8.0f * 0.5f - 1.0f, 0);
  CHECK_NEAR(day.terrain.gridAt(31, 31), 4.0f, 0);  // garbage delta treated as 0
  CHECK_NEAR(day.ground(30, 30), 6.0, 1e-9);        // ps 2 * F 3
  CHECK_NEAR(day.groundMesh.distances[4], 110, 0);
  CHECK(day.environmentCube && day.environmentCube->envCubeFile == "cube.txt");
  CHECK(!day.map);
  CHECK(day.shadow.status == ShadowMap::Status::Loaded);
  CHECK(day.shadow.path == "data/levels/test/tracks/easy/day/shadow.qua.bin");
  REQUIRE(day.materialMaps[0]);
  CHECK(!day.materialMaps[1]);
  CHECK(day.materialMaps[0]->m0[0] == 1);
  REQUIRE(day.landMaterials.materials.size() == 2);
  CHECK(day.landMaterials.materials[0].configLoaded);
  CHECK_NEAR(day.landMaterials.materials[0].config.textureU, 0.2, 1e-7);
  CHECK(day.landMaterials.materials[0].textureEntries.size() == 1);
  CHECK(!day.landMaterials.materials[0].isVoid);
  CHECK(day.landMaterials.materials[1].isVoid);
  REQUIRE(day.objects.objects.size() == 1);
  CHECK_NEAR(day.objects.objects[0].position.y, 5.0, 1e-5);
  CHECK(day.ai.paths.size() == 2);
  CHECK(!day.ai.summary);
  // Warnings: garbage delta, material maps 1-3 missing.
  CHECK(day.warnings.size() == 4);

  const Level night = loadLevel(gfs, refs[1]);
  CHECK(night.shadow.status == ShadowMap::Status::WrongSize);
  CHECK(night.shadow.width == 32);
  CHECK_NEAR(night.shadow.light(10, 10), 1.0, 0);
  bool reported = false;
  for (const auto& w : night.warnings) reported = reported || w.find("expected 32x32") != std::string::npos;
  CHECK(reported);

  // Errors carry the file path.
  game.write(course + "/sunset/Level_Data.txt",
             "Ground_Mesh_Resource { ground_resource_file = \"" + course + "/Nope.txt\"; };");
  const GameFs fresh(game.root);  // GameFs caches directory listings
  bool threw = false;
  try {
    loadLevel(fresh, LevelRef{"Test", "Tracks", "Easy", "sunset"});
  } catch (const LevelError& e) {
    threw = true;
    CHECK(e.path == course + "/Nope.txt");
  }
  CHECK(threw);
  CHECK_THROWS(loadLevel(fresh, LevelRef{"Test", "Tracks", "Easy", "cloudy"}));
}
