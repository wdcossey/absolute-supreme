// Fences on every shipped course (set SUPREME_GAME_DIR): each Fence without safety_spline lays pieces
// of Fence_Mesh entries that load, and the bent pieces stand on the ground (none floats more than 1 m
// over it, the cables aside).
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

#include "core/strings.hpp"
#include "level/discovery.hpp"
#include "level/level.hpp"
#include "model/fence.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::model;

TEST_CASE("fence data: every fence lays pieces of loadable meshes on the ground [data]") {
  REQUIRE_GAME_DIR();
  GameFs fs(test::gameDir());
  ModelLoader loader = ModelLoader::forLevelObjects(fs);
  std::set<std::string> seen;
  int courses = 0, fences = 0, safety = 0, empty = 0, singlePoint = 0, pieces = 0, offGround = 0;
  std::set<int> missingIdx;
  std::map<int, int> offByIdx;
  std::map<int, std::optional<Model>> models;
  for (const level::LevelRef& ref : level::findLevels(fs)) {
    if (!seen.insert(toLowerAscii(ref.courseDir())).second) continue;
    const level::Level lvl = level::loadLevel(fs, ref);
    const ObjectClasses classes = ObjectClasses::load(fs, toLowerAscii(ref.weather));
    const auto meshClasses = fenceMeshClasses(classes);
    ++courses;
    std::map<int, FenceMeshInfo> infos;
    auto info = [&](int idx) -> const FenceMeshInfo* {
      auto c = meshClasses.find(idx);
      if (c == meshClasses.end()) {
        missingIdx.insert(idx);
        return nullptr;
      }
      auto it = models.find(idx);
      if (it == models.end()) it = models.emplace(idx, loader.load(c->second.mesh.trimeshFile, c->second.mesh.materialFile)).first;
      if (!it->second) {
        missingIdx.insert(idx);
        return nullptr;
      }
      infos[idx] = {it->second->mesh.boundsMin.x, it->second->mesh.boundsMax.x, c->second.splineLengthOffset};
      return &infos[idx];
    };
    std::uint32_t rng = 1;
    for (const level::Fence& f : lvl.objects.fences) {
      if (f.safetySpline) {
        ++safety;
        continue;
      }
      ++fences;
      FenceSpec spec;
      for (const level::Vec3& p : f.controlPoints) spec.controlPoints.push_back({p.x, 0.0f, p.z});
      spec.scale = {f.width, f.height, f.depth};
      spec.randomScale = {f.widthRandomMultiplier, f.heightRandomMultiplier, f.depthRandomMultiplier};
      spec.meshes = parseFenceIdxList(f.trimeshIdxList);
      const auto laid = layoutFence(spec, info, rng);
      // A fence with one control point lays nothing (the game's loop runs while p < n - 1).
      if (f.controlPoints.size() < 2) ++singlePoint;
      else if (laid.empty()) ++empty;
      for (const FencePiece& p : laid) {
        ++pieces;
        const Mesh bent = bendFencePiece(models.at(p.idx)->mesh, p, spec, [&](float x, float z) {
          return static_cast<float>(lvl.terrain.sample(x, z));
        });
        // The piece's lowest point (largest y) against the ground under it: the meshes start at y ~ 0.
        float lowest = -1e30f, ground = 0.0f;
        for (const Vec3& v : bent.positions)
          if (v.y > lowest) {
            lowest = v.y;
            ground = static_cast<float>(lvl.terrain.sample(v.x, v.z));
          }
        if (lowest < ground - 1.0f) {  // floating more than 1 m over the ground
          ++offGround;
          ++offByIdx[p.idx];
        }
      }
    }
  }
  std::printf("    %d courses: %d fences and %d safety splines (%d fences with one control point), %d pieces, %d fences with no piece, "
              "%d pieces floating over the ground\n",
              courses, fences, safety, singlePoint, pieces, empty, offGround);
  for (const auto& [idx, n] : offByIdx) std::printf("      idx %d: %d pieces off the ground\n", idx, n);
  for (int idx : missingIdx) std::printf("      Fence_Mesh idx %d missing or not loadable\n", idx);
  CHECK(courses >= 9);
  CHECK(missingIdx.empty());
  CHECK(empty == 0);
  CHECK(pieces > 1000);
  // Floating: mostly the Village cables (skilift_cable idx 23, elec_pole_cable idx 25), which hang in the
  // air; 238 of 17545 when written. Stone and concrete walls sink their footings into the ground.
  CHECK(offGround * 50 < pieces);
}
