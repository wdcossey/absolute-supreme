// Complete riders (anim/character.hpp): mesh + skin + skeleton + board. The [data] tests need
// SUPREME_GAME_DIR; the first test runs everywhere.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "anim/character.hpp"
#include "anim/morph.hpp"
#include "anim/pose.hpp"
#include "anim/rider.hpp"
#include "core/strings.hpp"
#include "core/vfs.hpp"
#include "model/hx.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::anim;

namespace {

BoundSkin singlePoint(model::Vec3 offset) {
  BoundSkin s;
  s.skin.name = "p";
  s.skin.influences.push_back({0, offset, 1.0f, 0});
  s.boneToSkeleton = {0};
  return s;
}

}  // namespace

TEST_CASE("rider: board frame from the foot points") {
  Character ch;
  ch.player.uniformScale = 0.01f;
  ch.player.boardOffset = {0.0f, -0.025f, 0.0f};
  ch.player.boardScale = {0.9f, 1.0f, 0.9f};
  // The game's riding pose has the feet about 90 cm below the pelvis, the left foot forward (+z) and
  // the triangle point towards the toes (+x).
  ch.lfoot = singlePoint({5.0f, 90.0f, 21.0f});
  ch.rfoot = singlePoint({5.0f, 90.0f, -21.0f});
  ch.boardTriangle = singlePoint({18.0f, 90.0f, 23.0f});
  WorldPose pose(1);  // one identity bone

  const model::Affine t = ch.boardTransform(pose, false);
  // Columns: x = across (scaled 0.9 * 0.01), y = down (1 * 0.01), z = nose (0.9 * 0.01).
  CHECK_NEAR(t.r(0, 0), 0.009, 1e-6);
  CHECK_NEAR(t.r(1, 1), 0.01, 1e-6);
  CHECK_NEAR(t.r(2, 2), 0.009, 1e-6);
  CHECK_NEAR(t.r(1, 0), 0.0, 1e-6);
  CHECK_NEAR(t.r(0, 2), 0.0, 1e-6);
  // Position: the feet's midpoint (0.05, 0.9, 0) plus board_offset in the board frame (y down).
  CHECK_NEAR(t.t.x, 0.05, 1e-6);
  CHECK_NEAR(t.t.y, 0.9 - 0.025, 1e-6);
  CHECK_NEAR(t.t.z, 0.0, 1e-6);
  CHECK(t.r.determinant() > 0.0f);

  // A mirrored pose (Flip_Output_Z) swaps the feet in z; the negated nose keeps the frame proper.
  ch.lfoot = singlePoint({5.0f, 90.0f, -21.0f});
  ch.rfoot = singlePoint({5.0f, 90.0f, 21.0f});
  ch.boardTriangle = singlePoint({18.0f, 90.0f, -23.0f});
  const model::Affine m = ch.boardTransform(pose, true);
  CHECK_NEAR(m.r(2, 2), 0.009, 1e-6);
  CHECK(m.r.determinant() > 0.0f);
}

TEST_CASE("rider: every rider loads its mesh, skin, skeleton and board [data]") {
  REQUIRE_GAME_DIR();
  const GameFs gfs(test::gameDir());
  CharacterLoader loader(gfs);
  REQUIRE(!loader.players().empty());
  CHECK(!loader.defaultBoard().empty());
  int loaded = 0, missing = 0;
  for (std::size_t i = 0; i < loader.players().size(); ++i) {
    const std::string name = loader.playerName(i);
    Character ch;
    try {
      ch = loader.load(i);
    } catch (const LoadError& e) {
      // Ghost_1's plrmshcnf names p_bear.hx / p_bear.skn, which are not shipped.
      std::printf("    %s: %s\n", name.c_str(), e.what());
      CHECK(std::string(e.what()).find("missing file") != std::string::npos);
      ++missing;
      continue;
    }
    ++loaded;
    CHECK(ch.animations && ch.animations->skeleton.size() >= 34);
    CHECK(ch.mesh.vertexCount() > 100);
    CHECK(ch.skin.skin.vertexCount() == ch.sourceVertexCount);
    CHECK(!ch.board.mesh.positions.empty());
    // Every mesh group binds to a plrmshcnf material by name.
    for (const model::MeshGroup& g : ch.mesh.groups) CHECK(g.material >= 0);

    // Neutral riding pose (load() leaves the mesh in it): upright (Y down), crouched to 1.1-1.5 units
    // (Mike, uniform_scale 0.0082, is the smallest); the feet 0.5-0.7 below the pelvis.
    const float height = ch.mesh.boundsMax.y - ch.mesh.boundsMin.y;
    CHECK(height > 1.0f && height < 1.8f);
    CHECK(ch.mesh.boundsMin.y < -0.5f);  // head above the pelvis
    BlendPose riding;
    riding.p0 = riding.p1 = {slot::kCantingDown0, slot::kCantingDown1, 0.5f, 0.5f, 0.5f};
    const WorldPose world = evaluateWorld(riding, *ch.animations, true);
    const model::Vec3 lf = ch.point(ch.lfoot, world), rf = ch.point(ch.rfoot, world);
    CHECK(lf.y > 0.45f && rf.y > 0.45f);
    CHECK(lf.z > rf.z + 0.3f);  // regular stance: left foot towards the nose (+z)

    // The board lies under the feet: deck normal down the model's y, nose along +z, and its deck
    // within a few centimetres of the feet's height.
    const model::Affine b = ch.boardTransform(world, false);
    const model::Vec3 down{b.r(0, 1), b.r(1, 1), b.r(2, 1)}, nose{b.r(0, 2), b.r(1, 2), b.r(2, 2)};
    CHECK(down.y / model::length(down) > 0.95f);
    CHECK(nose.z / model::length(nose) > 0.95f);
    float boardTop = 1e9f, boardBottom = -1e9f;
    for (const model::Vec3& p : ch.board.mesh.positions) {
      const model::Vec3 q = b.apply(p);
      boardTop = std::min(boardTop, q.y);
      boardBottom = std::max(boardBottom, q.y);
    }
    CHECK(boardBottom > ch.mesh.boundsMax.y - 0.1f);
    CHECK(boardTop < ch.mesh.boundsMax.y + 0.1f);
    CHECK(std::fabs(boardBottom - ch.mesh.boundsMax.y) < 0.12f);
  }
  std::printf("    %d riders loaded, %d with missing files\n", loaded, missing);
  CHECK(loaded >= 37);
  CHECK(missing <= 1);
}

TEST_CASE("rider: skinning the def_skl pose reproduces the mesh [data]") {
  REQUIRE_GAME_DIR();
  const GameFs gfs(test::gameDir());
  CharacterLoader loader(gfs);
  std::set<std::string> seen;
  int meshes = 0, offPose = 0;
  double worst = 0, worstOff = 0;
  std::string offName;
  for (std::size_t i = 0; i < loader.players().size(); ++i) {
    Character ch;
    try {
      ch = loader.load(i);
    } catch (const LoadError&) {
      continue;  // reported by the test above
    }
    const model::CharacterLod& lod = ch.meshConfig.lods.front();
    if (!seen.insert(toLowerAscii(lod.meshFile + "|" + lod.meshName + "|" + ch.type.boneConfigFile)).second) continue;
    ++meshes;
    // The skins were made in the def_skl pose as the file has it (no root rotation, root translation
    // kept), i.e. in the exporter's space, where the .hx vertices are after their 0x06 transform.
    const Sequence bind = loadSequence(gfs, ch.animations->config.defSkl).bind(ch.animations->skeleton);
    LocalPose local;
    sampleTime(bind, 0.0f, local);
    const WorldPose world = worldPose(ch.animations->skeleton, local, false);
    const std::vector<model::Vec3> skinned = skinPositions(ch.skin, world, ch.sourceVertexCount, 1.0f);

    auto bytes = gfs.readBytes(lod.meshFile);
    REQUIRE(bytes);
    const model::HxFile hx = model::HxFile::parse(*bytes);
    const model::HxMesh* mesh = hx.findMesh(lod.meshName);
    REQUIRE(mesh);
    const model::Affine object = mesh->transform.value_or(model::Affine{});
    double error = 0;
    for (std::size_t v = 0; v < mesh->vertices.size(); ++v)
      error = std::max<double>(error, model::length(skinned[v] - object.apply(mesh->vertices[v])));
    if (error < 0.05) {
      worst = std::max(worst, error);
    } else {
      // vincent_LOD.hx (Vincent, Guide, V_bulk_*) was exported in a pose that differs from
      // bone_player_2/turn_base.skl by 1-5 units, mostly in height. Its .skn still matches its own .hx
      // scene graph (model tests); the game only uses the .skn, so this does not show in game.
      ++offPose;
      worstOff = std::max(worstOff, error);
      offName = lod.meshFile;
    }
  }
  std::printf("    %d meshes: worst bind-pose error %.4f file units; %d exported off the def_skl pose (%s, %.2f)\n",
              meshes, worst, offPose, offName.c_str(), worstOff);
  CHECK(meshes >= 6);
  CHECK(worst < 0.05);
  CHECK(offPose <= 1);
  CHECK(worstOff < 6.0);
}

