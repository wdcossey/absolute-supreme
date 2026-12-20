// Level loader tests over the stock game data (set SUPREME_GAME_DIR). Reference values come from our
// Python reference implementation of docs/research/formats-levels.md run over a stock 1.035 install.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/strings.hpp"
#include "level/level.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::level;

namespace {

LevelRef findRef(const GameFs& fs, const std::string& name) {
  for (const LevelRef& r : findLevels(fs))
    if (equalsIgnoreCase(r.name(), name)) return r;
  return {};
}

double median(std::vector<double> v) {
  if (v.empty()) return std::nan("");
  std::sort(v.begin(), v.end());
  const std::size_t n = v.size();
  return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

// ground(loc.x, loc.z) - loc.y for every placed object (loc.y is the editor's stale height).
std::vector<double> groundResiduals(const Level& level) {
  std::vector<double> out;
  for (const PlacedObject& o : level.objects.objects)
    out.push_back(static_cast<double>(o.position.y) - o.offset.y - o.loc.y);
  return out;
}

}  // namespace

TEST_CASE("level: every stock level variant loads [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  const auto refs = findLevels(fs);
  int loaded = 0, shadowOk = 0, shadowWrong = 0, shadowMissing = 0, mmOk = 0, mmMissing = 0, aiCourses = 0;
  std::set<std::string> resourceConfigs, courses, objectCourses, otherWarnings;
  std::vector<std::string> failures;
  for (const LevelRef& ref : refs) {
    try {
      const Level level = loadLevel(fs, ref);
      ++loaded;
      switch (level.shadow.status) {
        case ShadowMap::Status::Loaded: ++shadowOk; break;
        case ShadowMap::Status::WrongSize: ++shadowWrong; break;
        case ShadowMap::Status::Missing: ++shadowMissing; break;
      }
      if (resourceConfigs.insert(toLowerAscii(level.resourceConfigPath)).second)
        for (const auto& m : level.materialMaps) ++(m ? mmOk : mmMissing);
      if (courses.insert(toLowerAscii(ref.courseDir())).second) {
        if (!level.ai.paths.empty()) ++aiCourses;
        if (level.objects.document) objectCourses.insert(toLowerAscii(ref.courseDir()));
      }
      for (const std::string& w : level.warnings) {
        if (w.find("expected") != std::string::npos && w.find("patches") != std::string::npos)
          failures.push_back(ref.name() + ": " + w);  // every material map has the expected size
        else if (w.find("shadow map") == std::string::npos && w.find("material map missing") == std::string::npos &&
                 w.find("material_binary_map") == std::string::npos)
          otherWarnings.insert(w);  // the rest is printed once (Alpine's delta defect, ...)
      }
    } catch (const std::exception& e) {
      failures.push_back(ref.name() + ": " + e.what());
    }
  }
  std::printf("    %zu variants, %d loaded; %zu courses, %zu resource configs\n", refs.size(), loaded, courses.size(),
              resourceConfigs.size());
  std::printf("    shadow maps: %d ok, %d wrong size, %d missing\n", shadowOk, shadowWrong, shadowMissing);
  std::printf("    material maps: %d ok, %d missing; AI: %d courses with paths\n", mmOk, mmMissing, aiCourses);
  for (const auto& w : otherWarnings) std::printf("    warning: %s\n", w.c_str());
  for (const auto& f : failures) std::printf("      %s\n", f.c_str());
  CHECK(refs.size() == 68);
  CHECK(loaded == 68);
  CHECK(failures.empty());
  CHECK(courses.size() == 17);
  CHECK(resourceConfigs.size() == 17);
  CHECK(objectCourses.size() == 17);
  // A full CD install also has Alpine Hard day/night/cloudy and Medium sunset/cloudy shadow maps that
  // trimmed installs lack: 58 ok / 6 missing there, 53 / 11 on a trimmed install.
  CHECK(shadowOk + shadowWrong + shadowMissing == 68);
  CHECK(shadowWrong == 4);
  CHECK(shadowOk == 53 || shadowOk == 58);
  CHECK(mmOk == 64);
  CHECK(mmMissing == 4);
  CHECK(aiCourses == 9);
}

TEST_CASE("level: Village Easy details [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  const LevelRef ref = findRef(fs, "Village/Tracks/Easy/night");
  REQUIRE(!ref.env.empty());
  const Level level = loadLevel(fs, ref);

  CHECK(level.terrain.width() == 224);
  CHECK(level.terrain.height() == 768);
  CHECK_NEAR(level.terrain.pixelSize(), 4, 0);
  CHECK(level.terrain.source() == Terrain::Source::Binary);
  // Spelling trap: the file asks for distance_5__ = 120, the game reads _distance_5__ and gets 110.
  CHECK_NEAR(level.groundMesh.distances[4], 110, 0);
  CHECK(!level.groundMesh.ignoredDistanceKeys.empty());
  CHECK(level.light.shadowMapPath() == "data/levels/village/tracks/easy/night/shadow.qua.bin");
  CHECK(level.shadow.status == ShadowMap::Status::Loaded);
  CHECK(level.shadow.width == 448 && level.shadow.height == 1536);
  CHECK_NEAR(level.shadow.light(338.083, 1111.11), 0.501953125, 1e-7);
  CHECK_NEAR(level.shadow.light(100, 200), 1.0, 0);

  REQUIRE(level.materialMaps[0]);
  const MaterialMap& mm = *level.materialMaps[0];
  CHECK(mm.patchesX == 56 && mm.patchesZ == 192);
  CHECK(mm.patchTypeCounts[0] == 5852);
  CHECK(mm.patchTypeCounts[1] == 892);
  CHECK(mm.patchTypeCounts[2] == 3639);
  CHECK(mm.patchTypeCounts[3] == 369);
  CHECK(level.landMaterials.materials.size() == 6);

  CHECK(level.objects.objects.size() + level.objects.fences.size() == 1150);
  CHECK(level.objects.playerStarts.size() == 8);
  CHECK(level.objects.startPoint.has_value());
  CHECK(level.objects.finishPoint.has_value());

  CHECK(level.ai.paths.size() == 33);
  std::map<std::uint32_t, int> kinds;
  for (const AiPath& p : level.ai.paths)
    for (const AiWaypoint& w : p.waypoints) ++kinds[w.kind];
  CHECK(kinds[1] == 8467);
  CHECK(kinds[2] == 206);
  CHECK(kinds[3] == 67);
  REQUIRE(level.ai.summary);
  CHECK(level.ai.summary->size() == 33);
}

TEST_CASE("level: objects sit on the B-spline ground [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  // Village Easy: the objects whose loc.y is current match the B-spline exactly; the signed median of
  // ground - loc.y is ~0 (-0.0003) and 283 of 1090 objects are within 0.01 (Python reference).
  {
    const Level level = loadLevel(fs, findRef(fs, "Village/Tracks/Easy/night"));
    const auto r = groundResiduals(level);
    int close = 0;
    for (double d : r) close += std::fabs(d) < 0.01;
    std::printf("    Village Easy: %zu objects, median residual %.5f, %d within 0.01\n", r.size(), median(r), close);
    CHECK(r.size() == 1090);
    CHECK(std::fabs(median(r)) < 0.01);
    CHECK(close == 283);
  }
  // Village Medium: most loc.y values are current, so even the median absolute residual is tiny.
  {
    const Level level = loadLevel(fs, findRef(fs, "Village/Tracks/Medium/day"));
    auto r = groundResiduals(level);
    for (double& d : r) d = std::fabs(d);
    std::printf("    Village Medium: median |residual| %.5f\n", median(r));
    CHECK(median(r) < 0.01);
  }
}

TEST_CASE("level: Terrain::sample matches the Python reference [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  struct Point {
    double x, z, y;
  };
  struct Case {
    const char* level;
    std::vector<Point> points;
  };
  const Case cases[] = {
      {"Village/Tracks/Easy/night",
       {{100, 200, 739.20923}, {448.3, 1536.7, 120.7087}, {338.083, 1111.11, -91.50911}, {0, 0, 739.20923},
        {895, 3071, 395.09113}, {-5, -5, 739.20923}, {500.25, 2000.75, 367.90639}}},
      {"Forest/TRACKS/Easy/day", {{100, 200, -1417.5599}, {512.5, 1200.25, -879.90296}, {1000, 2400, -310.55556},
                                  {3.3, 7.7, -1487.41904}}},
      {"PRACTICE/Tracks/Easy/day", {{100, 200, -277.20254}, {320.1, 700.9, -55.64293}}},
      {"Alpine/Tracks/Easy/day", {{640, 1400, -179.4411}, {300.5, 600.5, -559.79679}}},
      {"SPECIAL/TRACKS/Easy/day", {{512, 1000, -506.70851}}},
  };
  for (const Case& c : cases) {
    const Level level = loadLevel(fs, findRef(fs, c.level));
    for (const Point& p : c.points) CHECK_NEAR(level.terrain.sample(p.x, p.z), p.y, 1e-3);
  }
  // Raw grid values (F = height * scale - delta, or the TGA path).
  const Level forest = loadLevel(fs, findRef(fs, "Forest/TRACKS/Easy/day"));
  CHECK(forest.terrain.source() == Terrain::Source::Tga);
  CHECK_NEAR(forest.terrain.gridAt(0, 0), -372.058837890625, 1e-4);
  CHECK_NEAR(forest.terrain.gridAt(20, 10), -368.45587158203125, 1e-4);
  CHECK_NEAR(forest.terrain.gridAt(50, 100), -327.058837890625, 1e-4);
  const Level special = loadLevel(fs, findRef(fs, "SPECIAL/TRACKS/Easy/day"));
  CHECK_NEAR(special.terrain.gridAt(20, 10), -205.92105102539062, 1e-4);
  CHECK(!special.materialMaps[0]);
  CHECK(special.landMaterials.materials.size() == 4);
}

TEST_CASE("level: Alpine delta defect and shadow [data]") {
  REQUIRE_GAME_DIR();
  const GameFs fs(test::gameDir());
  const Level level = loadLevel(fs, findRef(fs, "Alpine/Tracks/Easy/day"));
  CHECK(level.terrain.clampedDeltaValues == 1);
  float lo = 1e30f, hi = -1e30f;
  for (float v : level.terrain.grid()) lo = std::min(lo, v), hi = std::max(hi, v);
  std::printf("    Alpine F range %.1f .. %.1f\n", lo, hi);
  CHECK(lo > -1e4f);
  CHECK(hi < 1e4f);
  CHECK_NEAR(level.shadow.light(338.083, 1111.11), 0.00390625, 1e-7);
  bool hasVoid = false;
  for (const LandMaterial& m : level.landMaterials.materials) hasVoid = hasVoid || m.isVoid;
  std::printf("    Alpine Easy: %zu land materials, void present: %s\n", level.landMaterials.materials.size(),
              hasVoid ? "yes" : "no");
}
