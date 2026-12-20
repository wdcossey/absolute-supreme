// Leg IK on the shipped riders and configs. Needs SUPREME_GAME_DIR.
#include <cmath>
#include <cstdio>
#include <exception>
#include <optional>
#include <set>
#include <string>

#include "anim/character.hpp"
#include "anim/leg_ik.hpp"
#include "anim/morph.hpp"
#include "anim/pose.hpp"
#include "anim/rider.hpp"
#include "core/config.hpp"
#include "core/vfs.hpp"
#include "level/materials.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::anim;

namespace {

bool finite(const WorldPose& w) {
  for (const Transform& t : w) {
    for (float v : t.rotation.m)
      if (!std::isfinite(v)) return false;
    if (!std::isfinite(t.translation.x) || !std::isfinite(t.translation.y) || !std::isfinite(t.translation.z))
      return false;
  }
  return true;
}

float boneLength(const WorldPose& w, std::size_t a, std::size_t b) { return length(w[a].translation - w[b].translation); }

}  // namespace

TEST_CASE("leg ik: every rider's skeleton has the six leg bones and solves its riding poses [data]") {
  REQUIRE_GAME_DIR();
  const GameFs gfs(test::gameDir());
  CharacterLoader loader(gfs);
  REQUIRE(!loader.players().empty());
  std::set<const RiderAnimations*> seen;
  int riders = 0;
  for (std::size_t i = 0; i < loader.players().size(); ++i) {
    Character ch;
    try {
      ch = loader.load(i);
    } catch (const std::exception& e) {
      std::printf("  skip %s: %s\n", loader.playerName(i).c_str(), e.what());
      continue;
    }
    ++riders;
    CHECK(ch.boardWidth() > 0.1f);
    CHECK(ch.boardWidth() < 0.6f);
    if (!seen.insert(ch.animations.get()).second) continue;  // one check per animation set
    const RiderAnimations& anims = *ch.animations;
    const std::optional<LegIkBones> bones = LegIkBones::find(anims.skeleton);
    REQUIRE(bones.has_value());

    // The riding sweep (canting_down0/1 at several lean positions), both legs, several amounts in
    // game units divided by uniform_scale like the renderer does.
    for (float u : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
      for (float amountGame : {-0.2f, -0.05f, 0.03f, 0.1f, 0.25f}) {
        BlendPose riding;
        riding.p0 = riding.p1 = {slot::kCantingDown0, slot::kCantingDown1, u, u, 0.5f};
        LocalPose local;
        evaluate(riding, anims.slots, local);
        const WorldPose pre = worldPose(anims.skeleton, local, true);
        // The riding legs are a little straighter than L1 + L2 - max_dist_delta (D about 72..75 cm
        // against a cap of about 70.6), so even amount 0 bends the knees a few cm more, as in the game
        // (which runs the IK every frame). Never more than that, and never stretching.
        for (const LegBones& leg : {bones->right, bones->left}) {
          const LegRotations r0 =
              solveLeg(pre[leg.hip].translation, pre[leg.knee].translation, pre[leg.ankle].translation, 0.0f);
          const float d = boneLength(pre, leg.hip, leg.ankle);
          CHECK(r0.targetDistance <= d + 1e-3f);
          CHECK(r0.targetDistance > d - 8.0f);
        }
        const float amount = amountGame / ch.player.uniformScale;
        const WorldPose post = applyLegIk(anims.skeleton, *bones, {}, local, amount, amount * 0.5f, true);
        CHECK(finite(post));
        for (const LegBones& leg : {bones->right, bones->left}) {
          CHECK_NEAR(boneLength(post, leg.hip, leg.knee), boneLength(pre, leg.hip, leg.knee), 1e-2);
          CHECK_NEAR(boneLength(post, leg.knee, leg.ankle), boneLength(pre, leg.knee, leg.ankle), 1e-2);
          // The hip-ankle distance is the clamped target (within float and clamp tolerance).
          const LegRotations r = solveLeg(pre[leg.hip].translation, pre[leg.knee].translation,
                                          pre[leg.ankle].translation, leg.hip == bones->right.hip ? amount * 0.5f : amount);
          REQUIRE(r.solved);
          CHECK_NEAR(boneLength(post, leg.hip, leg.ankle), r.targetDistance, 2e-2);
        }
      }
    }
  }
  CHECK(riders > 0);
}

TEST_CASE("leg ik: shipped tuning and snow depths [data]") {
  REQUIRE_GAME_DIR();
  const GameFs gfs(test::gameDir());
  const config::Segment gen = loadConfig(gfs, "data/characters/plrgencnf.txt");
  const FootTuning t = FootTuning::parse(gen);
  CHECK_NEAR(t.foot_offset, 0.175, 1e-6);
  CHECK_NEAR(t.tremor_max_amplitude, 0.04, 1e-6);
  CHECK_NEAR(t.tremor_min_amplitude, 0.015, 1e-6);
  CHECK_NEAR(t.tremor_relative_freq, 0.007, 1e-6);
  CHECK_NEAR(t.tremor_damp_rel_min_acc, 1.0, 1e-6);

  // Powder is the only soft material.
  int soft = 0;
  for (const char* name : {"Asphalt00", "Grass00", "Ice00", "Powder00", "River00", "Rock00", "Snow00", "Snow01"}) {
    const std::string path = std::string("data/levels/material_configs/") + name + "_Material.txt";
    const config::Segment root = loadConfig(gfs, path);
    const level::MaterialConfig mc = level::readMaterialConfig(root);
    if (mc.snowDepthPlayer > 0.0f) {
      ++soft;
      CHECK(std::string(name) == "Powder00");
      CHECK_NEAR(mc.snowDepthPlayer, 0.6, 1e-6);
    }
  }
  CHECK(soft == 1);
}
