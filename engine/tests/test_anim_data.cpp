// Rider animation tests over the real game folder (set SUPREME_GAME_DIR). Skipped when it is not set.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "anim/morph.hpp"
#include "anim/pose.hpp"
#include "anim/rider.hpp"
#include "anim/skeleton.hpp"
#include "core/strings.hpp"
#include "core/vfs.hpp"
#include "test.hpp"

namespace fs = std::filesystem;
using namespace supreme;
using namespace supreme::anim;

namespace {

std::vector<fs::path> sklFiles(const fs::path& dir) {
  std::vector<fs::path> out;
  std::error_code ec;
  for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    if (it->is_regular_file() && endsWithIgnoreCase(it->path().filename().string(), ".skl")) out.push_back(it->path());
  return out;
}

// The bone configs the riders use (player_types.txt), in first-use order.
std::vector<std::string> riderBoneConfigs(const GameFs& gfs) {
  std::vector<std::string> out;
  for (const PlayerType& p : parsePlayerTypes(loadConfig(gfs, "data/characters/player_types.txt"))) {
    bool seen = false;
    for (const std::string& s : out) seen = seen || equalsIgnoreCase(s, p.boneConfigFile);
    if (!seen) out.push_back(p.boneConfigFile);
  }
  return out;
}

// Reference values from the verified Python reader (research tools/skl.py): world rotation (row-major)
// and translation of a bone at a time, without Optimize; `rotated` applies the game's root Rotate.
struct Reference {
  const char* hierarchy;
  const char* sequence;
  float time;
  bool rotated;
  const char* bone;
  float v[12];
};

const Reference kReferences[] = {
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.0000f, false, "Bip01", {0.000001f, 1.000000f, -0.000000f, -1.000000f, 0.000001f, 0.000000f, 0.000000f, 0.000000f, 1.000000f, 0.044643f, 0.834019f, 59.412498f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.0000f, false, "Bip01 L Hand", {0.057055f, -0.930956f, 0.360646f, -0.763971f, 0.191841f, 0.616073f, -0.642723f, -0.310673f, -0.700278f, 29.391356f, -11.082501f, 62.917707f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.0000f, false, "Bip01 R Toe0", {-0.136461f, 0.035918f, -0.989994f, -0.990342f, 0.019781f, 0.137226f, 0.024512f, 0.999159f, 0.032872f, -23.309602f, -12.941977f, 16.280120f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.0000f, false, "Bip01 Head", {0.217860f, 0.881359f, 0.419218f, -0.461530f, -0.285438f, 0.839950f, 0.859957f, -0.376473f, 0.344588f, 1.974031f, -18.045581f, 99.890343f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.2000f, false, "Bip01", {0.000001f, 1.000000f, -0.000000f, -1.000000f, 0.000001f, 0.000000f, 0.000000f, 0.000000f, 1.000000f, 0.044643f, 0.834019f, 59.279030f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.2000f, false, "Bip01 L Hand", {0.884976f, 0.259522f, -0.386607f, 0.287775f, 0.347892f, 0.892276f, 0.366063f, -0.900899f, 0.233192f, 57.930766f, 19.354440f, 109.937645f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.2000f, false, "Bip01 R Toe0", {-0.179568f, 0.050340f, -0.982457f, -0.982277f, 0.045382f, 0.181860f, 0.053741f, 0.997701f, 0.041299f, -22.476927f, -14.197876f, 20.045403f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.2000f, false, "Bip01 Head", {0.217860f, 0.881359f, 0.419218f, -0.461530f, -0.285438f, 0.839950f, 0.859957f, -0.376473f, 0.344588f, 4.110995f, -20.434925f, 82.553084f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.3300f, false, "Bip01", {0.000001f, 1.000000f, -0.000000f, -1.000000f, 0.000001f, 0.000000f, 0.000000f, 0.000000f, 1.000000f, 0.044643f, 0.834019f, 59.192276f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.3300f, false, "Bip01 L Hand", {0.549346f, 0.234625f, -0.801979f, 0.585493f, 0.576682f, 0.569768f, 0.596169f, -0.782553f, 0.179426f, 40.120769f, 28.250855f, 121.206203f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.3300f, false, "Bip01 R Toe0", {-0.248261f, 0.080312f, -0.965358f, -0.964700f, 0.069891f, 0.253906f, 0.087862f, 0.994316f, 0.060126f, -21.770870f, -17.807186f, 10.167966f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.3300f, false, "Bip01 Head", {0.217853f, 0.881354f, 0.419233f, -0.461535f, -0.285453f, 0.839942f, 0.859957f, -0.376474f, 0.344589f, 4.297040f, -20.536002f, 80.156144f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.7200f, false, "Bip01", {0.000001f, 1.000000f, -0.000000f, -1.000000f, 0.000001f, 0.000000f, 0.000000f, 0.000000f, 1.000000f, 0.044643f, 0.834019f, 59.145561f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.7200f, false, "Bip01 L Hand", {0.601650f, -0.729485f, 0.325375f, -0.139943f, 0.304783f, 0.942085f, -0.786405f, -0.612339f, 0.081287f, 47.924474f, 14.543291f, 70.931655f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.7200f, false, "Bip01 R Toe0", {-0.241259f, 0.089801f, -0.966297f, -0.970154f, 0.002733f, 0.242476f, 0.024415f, 0.995956f, 0.086462f, -21.060557f, -13.672403f, 7.921454f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.7200f, false, "Bip01 Head", {0.217860f, 0.881359f, 0.419218f, -0.461530f, -0.285438f, 0.839950f, 0.859957f, -0.376473f, 0.344588f, 1.888896f, -19.053638f, 94.030139f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/fs_shifty.skl", 0.3000f, false, "Bip01 R Hand", {-0.746527f, -0.138006f, 0.650885f, -0.654025f, 0.331970f, -0.679741f, -0.122266f, -0.933140f, -0.338084f, -49.465023f, -37.651683f, 116.982534f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/fs_shifty.skl", 0.3000f, false, "Bip01 L Foot", {0.141923f, 0.972811f, -0.183021f, -0.348775f, -0.123893f, -0.928981f, -0.926398f, 0.195677f, 0.321709f, 23.075866f, 45.733509f, 5.958427f}},
  {"Data/Characters/Bone_Player_1/turn_base.skl", "Data/Characters/Bone_Player_1/mute1.skl", 0.4100f, false, "Bip01 L Hand", {0.308102f, -0.042350f, 0.950410f, -0.346624f, 0.925343f, 0.153600f, -0.885960f, -0.376759f, 0.270420f, 13.327695f, -12.183908f, 8.885101f}},
  {"Data/Characters/Bone_Player_1/turn_base.skl", "Data/Characters/Bone_Player_1/mute1.skl", 0.4100f, false, "Bip01 R Foot", {0.333075f, 0.171735f, -0.927129f, -0.002627f, -0.983101f, -0.183047f, -0.942897f, 0.063404f, -0.326995f, -11.910292f, 4.468211f, 4.673866f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.3300f, true, "Bip01", {1.000000f, -0.000001f, -0.000000f, -0.000000f, 0.000000f, -1.000000f, 0.000001f, 1.000000f, 0.000000f, 0.044643f, 0.834019f, 59.192276f}},
  {"Data/Characters/Bone_Player_2/turn_base.skl", "Data/Characters/Bone_Player_2/indy.skl", 0.3300f, true, "Bip01 L Hand", {-0.585493f, -0.576682f, -0.569768f, -0.596169f, 0.782553f, -0.179426f, 0.549346f, 0.234625f, -0.801979f, -27.372193f, -61.179908f, 99.268402f}},
};

}  // namespace

TEST_CASE("anim: every .skl under Data parses [data]") {
  REQUIRE_GAME_DIR();
  GameFs gfs(test::gameDir());
  const auto data = gfs.resolve("Data");
  REQUIRE(data);
  int ok = 0, trailing = 0;
  std::size_t keys = 0;
  std::set<std::size_t> boneCounts;
  std::vector<std::string> failures;
  for (const fs::path& p : sklFiles(*data)) {
    auto bytes = readFileBytes(p);
    REQUIRE(bytes);
    try {
      std::size_t used = 0;
      const Sequence s = Sequence::parse(*bytes, &used);
      if (used != bytes->size()) ++trailing;
      boneCounts.insert(s.bones.size());
      for (const BoneTrack& b : s.bones) {
        keys += b.keys.size();
        for (std::size_t k = 1; k < b.keys.size(); ++k)
          if (!(b.keys[k].time > b.keys[k - 1].time)) failures.push_back(p.filename().string() + ": key times not increasing");
      }
      ++ok;
    } catch (const std::exception& e) {
      failures.push_back(fs::relative(p, *data).generic_string() + ": " + e.what());
    }
  }
  std::printf("    %d parsed (%zu keys), %d with trailing bytes, %zu failures\n", ok, keys, trailing, failures.size());
  for (const auto& f : failures) std::printf("      %s\n", f.c_str());
  CHECK(ok == 182);
  CHECK(trailing == 0);
  CHECK(failures.empty());
  CHECK(boneCounts == (std::set<std::size_t>{34, 38, 76}));
}

TEST_CASE("anim: every referenced sequence binds to its skeleton [data]") {
  REQUIRE_GAME_DIR();
  GameFs gfs(test::gameDir());
  const std::vector<std::string> configs = riderBoneConfigs(gfs);
  CHECK(configs.size() == 2);
  int riders = 0;
  for (const PlayerType& p : parsePlayerTypes(loadConfig(gfs, "data/characters/player_types.txt"))) {
    (void)p;
    ++riders;
  }
  CHECK(riders == 38);

  // The riders' two configs: all 44 slots load and bind by name.
  for (const std::string& path : configs) {
    const RiderAnimations rider = RiderAnimations::load(gfs, path);
    std::printf("    %s (%s): %zu bones, root %s, %d slots\n", path.c_str(), rider.config.configName.c_str(),
                rider.skeleton.size(), rider.skeleton.name(static_cast<std::size_t>(rider.skeleton.root())).c_str(),
                kSlotCount);
    CHECK(rider.config.sequences.size() == static_cast<std::size_t>(kSlotCount));
    CHECK(rider.config.skinPoints.size() == 17);
    for (const Sequence& s : rider.slots) CHECK(s.bones.size() == rider.skeleton.size());
    int leaves = 0;
    for (std::size_t b = 0; b < rider.skeleton.size(); ++b) leaves += rider.skeleton.isLeaf(b) ? 1 : 0;
    CHECK(leaves == 7);
  }

  // The unused version_2.0 config (older slot names, 38-bone skeleton): its sequences bind too.
  {
    const BoneConfig old = BoneConfig::parse(loadConfig(gfs, "data/characters/plrbnecnf.txt"));
    const Skeleton skel = Skeleton::fromSequence(loadSequence(gfs, old.defSkl));
    CHECK(skel.size() == 38);
    for (const SequenceDef& d : old.sequences) CHECK(loadSequence(gfs, d.filename).bind(skel).bones.size() == 38);
    std::printf("    data/characters/plrbnecnf.txt (%s): %zu sequences bound\n", old.configName.c_str(),
                old.sequences.size());
  }

  // The character-select poses (menu_character_cnf.txt bone_file) bind to the rider's skeleton.
  int menus = 0;
  for (const PlayerType& p : parsePlayerTypes(loadConfig(gfs, "data/characters/player_types.txt"))) {
    const std::string dir = p.meshConfigFile.substr(0, p.meshConfigFile.find_last_of('/'));
    const std::string menu = GameFs::join(dir, "menu_character_cnf.txt");
    if (!gfs.exists(menu)) continue;
    const std::string bone = loadConfig(gfs, menu).string("bone_file");
    const Skeleton skel =
        Skeleton::fromSequence(loadSequence(gfs, BoneConfig::parse(loadConfig(gfs, p.boneConfigFile)).defSkl));
    const Sequence s = loadSequence(gfs, bone).bind(skel);
    CHECK(s.bones.size() == skel.size());
    ++menus;
  }
  std::printf("    %d menu poses bound\n", menus);
  CHECK(menus == 7);
}

TEST_CASE("anim: world poses match the Python reference [data]") {
  REQUIRE_GAME_DIR();
  GameFs gfs(test::gameDir());
  double worstR = 0.0, worstT = 0.0;
  for (const Reference& ref : kReferences) {
    const Skeleton skel = Skeleton::fromSequence(loadSequence(gfs, ref.hierarchy));
    Sequence seq = loadSequence(gfs, ref.sequence).bind(skel);
    if (ref.rotated) seq.rotateBone(static_cast<std::size_t>(skel.root()), gameRootRotation());
    LocalPose local;
    sampleTime(seq, ref.time, local);
    const WorldPose world = worldPose(skel, local);
    const int bone = skel.find(ref.bone);
    REQUIRE(bone >= 0);
    const Transform& w = world[static_cast<std::size_t>(bone)];
    for (int i = 0; i < 9; ++i) {
      CHECK_NEAR(w.rotation.m[i], ref.v[i], 1e-4);
      worstR = std::fmax(worstR, std::fabs(w.rotation.m[i] - ref.v[i]));
    }
    for (std::size_t i = 0; i < 3; ++i) {
      CHECK_NEAR(w.translation[i], ref.v[9 + i], 1e-4);
      worstT = std::fmax(worstT, std::fabs(w.translation[i] - ref.v[9 + i]));
    }
  }
  std::printf("    %zu bone samples, worst difference: rotation %.2g, translation %.2g\n",
              std::size(kReferences), worstR, worstT);
}

TEST_CASE("anim: Optimize on the shipped sequences stays close to the raw keys [data]") {
  REQUIRE_GAME_DIR();
  GameFs gfs(test::gameDir());
  const RiderAnimations raw = RiderAnimations::load(gfs, "data/characters/plrbnecnf_2.txt", {false, true});
  std::size_t before = 0, removed = 0;
  double worst = 0.0, worstLocal = 0.0;
  std::string worstWhere;
  for (std::size_t slotIndex = 0; slotIndex < raw.slots.size(); ++slotIndex) {
    const Sequence& s = raw.slots[slotIndex];
    Sequence opt = s;
    for (const BoneTrack& b : s.bones) before += b.keys.size();
    removed += opt.optimize();
    // Compare at every original key time: world positions, and each bone's own (local) offset.
    LocalPose a, b;
    for (const Key& k : s.bones[0].keys) {
      sampleTime(s, k.time, a);
      sampleTime(opt, k.time, b);
      const WorldPose wa = worldPose(raw.skeleton, a), wb = worldPose(raw.skeleton, b);
      for (std::size_t i = 0; i < wa.size(); ++i) {
        const double d = length(wa[i].translation - wb[i].translation);
        worstLocal = std::fmax(worstLocal, static_cast<double>(length(a[i].offset - b[i].offset)));
        if (d > worst) {
          worst = d;
          worstWhere = std::string(slotHandle(static_cast<int>(slotIndex))) + " / " + raw.skeleton.name(i);
        }
      }
    }
  }
  // The game's Optimize only checks each dropped key against its two neighbours at the time it is
  // dropped, so the error of earlier dropped keys can grow; down a bone chain it adds up.
  std::printf("    %zu of %zu keys removed (%.0f%%); worst local offset change %.3f, worst world position change "
              "%.2f units (%s)\n",
              removed, before, 100.0 * static_cast<double>(removed) / static_cast<double>(before), worstLocal, worst,
              worstWhere.c_str());
  CHECK(removed > 0);
  CHECK(worstLocal < 0.5);
  CHECK(worst < 15.0);
}

TEST_CASE("anim: the trick table and configs load [data]") {
  REQUIRE_GAME_DIR();
  GameFs gfs(test::gameDir());
  const RiderAnimations rider = RiderAnimations::load(gfs, "data/characters/plrbnecnf_2.txt");
  const std::vector<TrickInfo> tricks = trickTable(rider);
  REQUIRE(tricks.size() == 16);
  const TrickInfo& indy = tricks[7];
  CHECK(indy.id == 8);
  CHECK(indy.slot == 35);
  CHECK(indy.name == "Indy");
  CHECK(endsWithIgnoreCase(indy.file, "bone_player_2/indy.skl"));
  CHECK_NEAR(indy.length, 0.72, 1e-5);
  CHECK_NEAR(indy.breakPoint, 0.56, 1e-6);
  CHECK_NEAR(tricks[15].breakPoint, 0.4, 1e-6);  // Candle
  CHECK_NEAR(tricks[14].length, 1.2, 1e-5);      // Stiffy
  for (const TrickInfo& t : tricks) {
    CHECK(t.breakPoint > 0.0f);
    CHECK(t.breakPoint < 1.0f);
    CHECK(!t.name.empty());
  }
  CHECK_NEAR(rider.breakPoints[slot::kNullTrick], 0.0, 1e-9);
  const RiderAnimations rider1 = RiderAnimations::load(gfs, "data/characters/plrbnecnf_1.txt");
  CHECK_NEAR(trickTable(rider1)[10].breakPoint, 0.56, 1e-6);  // Nosebone differs between the configs

  const auto morphText = gfs.readText("data/characters/morph_cnf.txt");
  REQUIRE(morphText);
  const config::Segment morph = config::parse(*morphText);
  for (const MorphConfig::Field& f : MorphConfig::fields()) CHECK(morph.has(f.key));
  const MorphConfig mc = MorphConfig::parse(morph);
  CHECK_NEAR(mc.trick_morphing_speed, 0.015, 1e-7);
  CHECK_NEAR(mc.ollie_trans_speed, 0.45, 1e-7);
  CHECK_NEAR(mc.tumble_start_index_temp, 0.25, 1e-7);
  const GenericTuning gt = GenericTuning::parse(loadConfig(gfs, "data/characters/plrgencnf.txt"));
  CHECK_NEAR(gt.canting_damp_off_speed, 10.0, 1e-6);
  CHECK_NEAR(gt.landing_h_offset, 1.0, 1e-6);
  CHECK_NEAR(gt.landing_h_scale, 0.4, 1e-6);
  CHECK_NEAR(gt.stance_simple_ms, 0.035, 1e-7);
}

TEST_CASE("anim: the morph machine drives a real rider through every state [data]") {
  REQUIRE_GAME_DIR();
  GameFs gfs(test::gameDir());
  const RiderAnimations rider = RiderAnimations::load(gfs, "data/characters/plrbnecnf_2.txt");
  const MorphConfig mc = MorphConfig::parse(loadConfig(gfs, "data/characters/morph_cnf.txt"));
  const GenericTuning gt = GenericTuning::parse(loadConfig(gfs, "data/characters/plrgencnf.txt"));
  MorphMachine machine(mc, gt, rider.breakPoints);
  const int script[] = {kNorm, kDown, kNorm, kPush, kOnAir, kTrick, kOnAir, kLanding, kNorm, kOllie, kTumble,
                        kStartPush, kStanceSimple, kNorm, kFall, kNorm};
  MorphInput in;
  in.speed = 15.0f;
  in.steer = 0.4f;
  in.trick = 8;
  in.height = 2.0f;
  in.fallRate = 1.0f;
  std::set<int> visited;
  int ticks = 0;
  bool finite = true;
  bool stance = false;  // the simulation's stance; the machine latches it when the stance change ends
  for (int requested : script) {
    in.state = requested;
    if (requested == kStanceSimple) stance = !stance;
    in.switchStance = stance;
    for (int i = 0; i < 150; ++i, ++ticks) {
      const BlendPose& pose = machine.tick(in);
      visited.insert(machine.currentState());
      const WorldPose world = evaluateWorld(pose, rider);
      for (const Transform& t : world)
        for (std::size_t c = 0; c < 3; ++c) finite = finite && std::isfinite(t.translation[c]);
    }
  }
  std::printf("    %d ticks, %zu states visited, final state %d\n", ticks, visited.size(), machine.currentState());
  CHECK(finite);
  CHECK(visited.size() == 11);
  CHECK(machine.flipped());
}
