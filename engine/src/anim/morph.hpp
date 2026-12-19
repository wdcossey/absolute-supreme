#pragma once
// The rider's animation state machine ("Morph_State" in Supreme_Game.dll; formats-animation.md §4).
//
// Every simulation tick the machine produces a BlendPose: at most four sequence samples blended
// bilinearly, addressed by slot index and normalised time. The physics/input side requests a state id
// (1..11) and a trick id (0..16); how the game derives those was not traced, so they are explicit
// inputs here, together with the few player values the states read.
//
// All state rules below were read from the game's code (the Morph_State vtables at 0x1016a7c4 ...
// 0x1016a92c and the per-tick driver FUN_1008d770). Field names for player values that we could not
// name are given with their offsets in the game's structures.
#include <array>
#include <memory>
#include <string_view>

#include "anim/pose.hpp"
#include "anim/rider.hpp"
#include "core/config.hpp"

namespace supreme::anim {

// ---- configs --------------------------------------------------------------------------------------

// Data/Characters/morph_cnf.txt (Morph_Config, loader FUN_1008f4d0). Defaults are the game's own, used
// when a key is missing. All speeds are steps per simulation tick.
struct MorphConfig {
  float trick_morphing_speed = 0.03f;
  float on_air_morphing_speed = 0.06f;
  float push_morphing_speed = 0.002f;
  float push_spin_morphing_speed = 0.095f;
  float down_morphing_speed = 0.035f;
  float turn_morphing_speed = 0.02f;
  float tilt_morphing_speed = 0.02f;
  float down_turn_morphing_speed = 0.02f;
  float landing_morphing_speed = 0.04f;
  float updown_morphing_speed = 0.035f;  // read by the loader, not used by any state
  float start_push_morphing_speed = 0.013f;
  float tumble_morphing_speed = 0.013f;
  float fall_sub_trans_speed = 0.04f;
  float fall_roll_morphing_speed = 0.01f;
  float fall_ground_morphing_speed = 0.02f;
  float fall_falling_morphing_speed = 0.009f;
  float landing_turn_morphing_speed = 0.04f;
  float ollie_morphing_speed = 0.018f;
  float default_trans_speed = 0.02f;
  float push_trans_speed = 0.02f;
  float trick_trans_speed = 0.0625f;
  float landing_trans_speed = 0.04f;
  float on_air_trans_speed = 0.065f;
  float down_trans_speed = 0.075f;
  float start_push_trans_speed = 0.05f;
  float tumble_trans_speed = 0.08f;
  float fall_trans_speed = 0.07f;
  float ollie_trans_speed = 0.3f;
  float landing_to_norm_direction_factor = 0.5f;
  float fall_air_blend_start_height = 1.0f;
  float fall_air_blend_end_height = 3.0f;
  float tumble_start_index_temp = 0.25f;

  struct Field {
    std::string_view key;
    float MorphConfig::*member;
  };
  static const std::array<Field, 32>& fields() noexcept;
  static MorphConfig parse(const config::Segment& root);
};

// The values the states read from Data/Characters/plrgencnf.txt (Generic_Config, offsets in that
// object). Defaults are the game's, except canting_damp_off_speed (not looked up; 0 = no scaling).
struct GenericTuning {
  float canting_damp_off_speed = 0.0f;  // +0x40: steer is scaled by min(speed / this, 1)
  float landing_h_offset = 0.8f;        // +0xbc: Landing depth = 1 - (height - offset) * scale
  float landing_h_scale = 0.3f;         // +0xc0
  float stance_simple_ms = 0.035f;      // +0xcc: Stance_Simple's morphing speed

  static GenericTuning parse(const config::Segment& root);
};

// ---- blend description (formats-animation.md §4.3) ------------------------------------------------

// One blend pair: slot A at uA and slot B at uB, mixed by w (0 = A, 1 = B). Times are normalised.
struct Pair {
  int seqA = 0, seqB = 0;
  float uA = 0.0f, uB = 0.0f;
  float w = 0.0f;
};

// Two pairs mixed by w (0 = p0, 1 = p1), plus the switch-stance mirror flag.
struct BlendPose {
  Pair p0, p1;
  float w = 0.0f;
  bool flipped = false;  // mirror the output with flipOutput(world, 2)
};

// Evaluates a pair / a blend pose into a local pose (FUN_10088a00 / FUN_10088af0): w == 0 takes the
// first operand only, w == 1 the second only, anything else interpolates.
void evaluate(const Pair& pair, const std::array<Sequence, kSlotCount>& slots, LocalPose& out);
void evaluate(const BlendPose& pose, const std::array<Sequence, kSlotCount>& slots, LocalPose& out);
// The final per-bone world transforms of a blend pose, mirrored when flipped (FUN_1008d770 tail).
WorldPose evaluateWorld(const BlendPose& pose, const RiderAnimations& rider, bool dropRootTranslation = false);

// ---- inputs ---------------------------------------------------------------------------------------

enum StateId : int {
  kNorm = 1,
  kTumble = 2,
  kDown = 3,
  kOllie = 4,
  kPush = 5,
  kTrick = 6,
  kOnAir = 7,
  kLanding = 8,
  kStanceSimple = 9,
  kStartPush = 10,  // the Simple_State instance
  kFall = 11,
};
inline constexpr int kStateCount = 12;  // ids 0..11; 0 (and anything invalid) falls back to Norm

struct MorphInput {
  // From the simulation / controls (producers not traced):
  int state = kNorm;  // requested state id (request +0x18)
  int trick = 0;      // requested trick id 0..16 (request +0x6c)

  bool switchStance = false;  // the rider's stance (player +0x39). The machine latches it into the
                              // pose's mirror flag when it leaves Stance_Simple; Push and Norm read it.
  float steer = 0.0f;  // carve control, about -1..1 (control struct +0x0c, or +0x14 when +0x10 is set)
  float speed = 0.0f;  // rider speed (player +0x394); drives Norm's ramps and the steer scale

  // Norm
  float lean = 0.0f;    // player FUN_1009be30 / FUN_1009be40 (a ratio; source of the tilt)
  bool crouch = false;  // request +0x38: Norm goes to the squat

  // Push: the larger of |spin| and |flip| picks a spin or flip take-off when above 0.05
  float spin = 0.0f;  // request +0x64 (> 0: backside spin, else frontside)
  float flip = 0.0f;  // request +0x68 (> 0: back flip, else front flip)

  int tumbleDirection = 0;  // request +0x84: 0 front, 1 back, 2 left, 3 right

  float height = 0.0f;   // height above the ground (player +0x398): Landing depth, Fall blends
  bool airborne = false;  // FUN_1009be20(player): Landing latches its depth once this is false
  bool flag98 = false;    // request +0x98: lets Landing be left early; lowers the model 0.32 (modelDrop)

  // Fall (player values; meaning only partly known)
  float fallRate = 0.0f;        // dot(player matrix column 2, player vector +0x388); vs pi/2 and pi/5
  float fallGroundSide = 0.0f;  // player +0x3d8: < 0 picks fall_ground_back
  bool fallFlag370 = false;     // player +0x370
  bool fallFlag372 = false;     // player +0x372
  bool fallFlag373 = false;     // player +0x373
  float fallValue = 0.0f;       // player +0x374, 0..1: fall_falling plays up to 1 - this
};

// What every state sees during a tick.
struct MorphContext {
  const MorphConfig& config;
  const GenericTuning& tuning;
  const std::array<float, kSlotCount>& breakPoints;
  const MorphInput& input;
  bool flipped = false;   // the machine's latched mirror flag
  int previousState = 0;  // state being left (only for enter(); Norm reads it)
};

// ---- states ---------------------------------------------------------------------------------------

class MorphState {
 public:
  virtual ~MorphState() = default;
  virtual bool canSwitch() const = 0;  // vtable slot 1: may the machine leave / restart the state now
  // Slot 2: advance the state and write the blend (p0, p1, w). `stateChanged` = a different state is
  // requested; most states then finish their move before canSwitch() allows the change.
  virtual void update(const MorphContext& ctx, bool stateChanged, BlendPose& out) = 0;
  virtual Pair exitPose() const = 0;   // slot 3: blend from this during a transition
  virtual Pair entryPose() const = 0;  // slot 4: blend to this during a transition
  virtual void enter(const MorphContext& ctx) = 0;  // slot 5: (re)start
  virtual float transitionSpeed(const MorphConfig& config) const = 0;  // slot 6: cross-fade step into it
  virtual bool flag7() const { return false; }  // slot 7: true for Norm, Down, Stance_Simple (use unknown)
};

// Creates the state object for an id (1..11), as the bone-mesh setup does (FUN_100894f0).
std::unique_ptr<MorphState> makeState(int id, const MorphConfig& config);

// ---- the machine ----------------------------------------------------------------------------------

class MorphMachine {
 public:
  MorphMachine(const MorphConfig& config, const GenericTuning& tuning, const std::array<float, kSlotCount>& breakPoints);

  // One simulation tick (FUN_1008d770). Returns the blend pose to evaluate.
  const BlendPose& tick(const MorphInput& input);

  // Restarts in `state` with the given mirror flag (the game resets to canting_down0).
  void reset(int state = kNorm, bool flipped = false);

  int currentState() const noexcept { return current_; }
  bool inTransition() const noexcept { return transitioning_; }
  int transitionFrom() const noexcept { return from_; }
  int transitionTo() const noexcept { return to_; }
  float transitionWeight() const noexcept { return t_; }
  bool flipped() const noexcept { return flipped_; }
  bool flag7() const noexcept { return flag7_; }
  const BlendPose& pose() const noexcept { return pose_; }
  // Model height offset to subtract from the rider's y: approaches 0.32 while input.flag98 is set,
  // else 0, by 0.01 per tick.
  float modelDrop() const noexcept { return drop_; }
  MorphState& state(int id) { return *states_.at(static_cast<std::size_t>(id)); }

 private:
  MorphContext context(const MorphInput& input, int previous) const;

  const MorphConfig& config_;
  const GenericTuning& tuning_;
  const std::array<float, kSlotCount>& breakPoints_;
  std::array<std::unique_ptr<MorphState>, kStateCount> states_;
  BlendPose pose_;
  int current_ = kNorm;
  int from_ = kNorm, to_ = kNorm;
  float t_ = 0.0f;
  bool transitioning_ = false;
  bool flipped_ = false;
  bool flag7_ = false;
  float drop_ = 0.0f;
};

}  // namespace supreme::anim
