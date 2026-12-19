#include "anim/morph.hpp"

#include <cmath>
#include <numbers>

namespace supreme::anim {

// ---- configs --------------------------------------------------------------------------------------

const std::array<MorphConfig::Field, 32>& MorphConfig::fields() noexcept {
  static const std::array<Field, 32> table = {{
      {"trick_morphing_speed", &MorphConfig::trick_morphing_speed},
      {"on_air_morphing_speed", &MorphConfig::on_air_morphing_speed},
      {"push_morphing_speed", &MorphConfig::push_morphing_speed},
      {"push_spin_morphing_speed", &MorphConfig::push_spin_morphing_speed},
      {"down_morphing_speed", &MorphConfig::down_morphing_speed},
      {"turn_morphing_speed", &MorphConfig::turn_morphing_speed},
      {"tilt_morphing_speed", &MorphConfig::tilt_morphing_speed},
      {"down_turn_morphing_speed", &MorphConfig::down_turn_morphing_speed},
      {"landing_morphing_speed", &MorphConfig::landing_morphing_speed},
      {"updown_morphing_speed", &MorphConfig::updown_morphing_speed},
      {"start_push_morphing_speed", &MorphConfig::start_push_morphing_speed},
      {"tumble_morphing_speed", &MorphConfig::tumble_morphing_speed},
      {"fall_sub_trans_speed", &MorphConfig::fall_sub_trans_speed},
      {"fall_roll_morphing_speed", &MorphConfig::fall_roll_morphing_speed},
      {"fall_ground_morphing_speed", &MorphConfig::fall_ground_morphing_speed},
      {"fall_falling_morphing_speed", &MorphConfig::fall_falling_morphing_speed},
      {"landing_turn_morphing_speed", &MorphConfig::landing_turn_morphing_speed},
      {"ollie_morphing_speed", &MorphConfig::ollie_morphing_speed},
      {"default_trans_speed", &MorphConfig::default_trans_speed},
      {"push_trans_speed", &MorphConfig::push_trans_speed},
      {"trick_trans_speed", &MorphConfig::trick_trans_speed},
      {"landing_trans_speed", &MorphConfig::landing_trans_speed},
      {"on_air_trans_speed", &MorphConfig::on_air_trans_speed},
      {"down_trans_speed", &MorphConfig::down_trans_speed},
      {"start_push_trans_speed", &MorphConfig::start_push_trans_speed},
      {"tumble_trans_speed", &MorphConfig::tumble_trans_speed},
      {"fall_trans_speed", &MorphConfig::fall_trans_speed},
      {"ollie_trans_speed", &MorphConfig::ollie_trans_speed},
      {"landing_to_norm_direction_factor", &MorphConfig::landing_to_norm_direction_factor},
      {"fall_air_blend_start_height", &MorphConfig::fall_air_blend_start_height},
      {"fall_air_blend_end_height", &MorphConfig::fall_air_blend_end_height},
      {"tumble_start_index_temp", &MorphConfig::tumble_start_index_temp},
  }};
  return table;
}

MorphConfig MorphConfig::parse(const config::Segment& root) {
  MorphConfig c;
  for (const Field& f : fields()) c.*f.member = static_cast<float>(root.number(f.key, c.*f.member));
  return c;
}

GenericTuning GenericTuning::parse(const config::Segment& root) {
  GenericTuning g;
  g.canting_damp_off_speed = static_cast<float>(root.number("canting_damp_off_speed", g.canting_damp_off_speed));
  g.landing_h_offset = static_cast<float>(root.number("landing_h_offset", g.landing_h_offset));
  g.landing_h_scale = static_cast<float>(root.number("landing_h_scale", g.landing_h_scale));
  g.stance_simple_ms = static_cast<float>(root.number("stance_simple_ms", g.stance_simple_ms));
  return g;
}

// ---- evaluation -----------------------------------------------------------------------------------

void evaluate(const Pair& pair, const std::array<Sequence, kSlotCount>& slots, LocalPose& out) {
  const Sequence& a = slots.at(static_cast<std::size_t>(pair.seqA));
  const Sequence& b = slots.at(static_cast<std::size_t>(pair.seqB));
  if (pair.w == 0.0f) {
    sample(a, pair.uA, out);
  } else if (pair.w == 1.0f) {
    sample(b, pair.uB, out);
  } else {
    LocalPose pa, pb;
    sample(a, pair.uA, pa);
    sample(b, pair.uB, pb);
    interpolate(pa, pb, pair.w, out);
  }
}

void evaluate(const BlendPose& pose, const std::array<Sequence, kSlotCount>& slots, LocalPose& out) {
  if (pose.w == 0.0f) {
    evaluate(pose.p0, slots, out);
  } else if (pose.w == 1.0f) {
    evaluate(pose.p1, slots, out);
  } else {
    LocalPose a, b;
    evaluate(pose.p0, slots, a);
    evaluate(pose.p1, slots, b);
    interpolate(a, b, pose.w, out);
  }
}

WorldPose evaluateWorld(const BlendPose& pose, const RiderAnimations& rider, bool dropRootTranslation) {
  LocalPose local;
  evaluate(pose, rider.slots, local);
  WorldPose world = worldPose(rider.skeleton, local, dropRootTranslation);
  if (pose.flipped) flipOutput(world, 2);
  return world;
}

// ---- states ---------------------------------------------------------------------------------------

namespace {

constexpr float kEnd = 0.996f;    // "reached the end" (0x1016a970)
constexpr float kStart = 0.004f;  // "back at the start" (0x1016a99c)

Pair single(int slot, float u) { return {slot, slot, u, u, 0.0f}; }

void writeSingle(BlendPose& out, const Pair& p) {
  out.p0 = p;
  out.w = 0.0f;
}

// min(speed / canting_damp_off_speed, 1): the steer scale Norm and Down use.
float steerScale(const MorphContext& ctx) {
  const float ref = ctx.tuning.canting_damp_off_speed;
  return ref <= ctx.input.speed || ref <= 0.0f ? 1.0f : ctx.input.speed / ref;
}

// A clamped linear map through (x0, y0) and (x1, y1) (Supreme_Game 0x100d2f00).
struct Ramp {
  float scale = 0.0f, min = 0.0f, max = 0.0f, offset = 0.0f;
  Ramp() = default;
  Ramp(float x0, float y0, float x1, float y1)
      : scale((y1 - y0) / (x1 - x0)), min(y0 < y1 ? y0 : y1), max(y0 < y1 ? y1 : y0), offset(y0 - scale * x0) {}
  float operator()(float x) const {
    float v = x * scale + offset;
    if (v > max) v = max;
    if (v < min) v = min;
    return v;
  }
};

// Simple_State (0x1016a7e8): plays one sequence once; may switch when a change was requested and the
// sequence has (almost) ended. Also the base of Tumble.
class SimpleState : public MorphState {
 public:
  SimpleState(int slot, float MorphConfig::*speed, float MorphConfig::*trans) : slot_(slot), speed_(speed), trans_(trans) {}
  bool canSwitch() const override { return changeRequested_ && u_ > kEnd; }
  void update(const MorphContext& ctx, bool stateChanged, BlendPose& out) override {
    if (stateChanged) changeRequested_ = true;
    approach(u_, 1.0f, ctx.config.*speed_);
    writeSingle(out, single(slot_, u_));
  }
  Pair exitPose() const override { return single(slot_, u_); }
  Pair entryPose() const override { return single(slot_, u_); }
  void enter(const MorphContext&) override {
    u_ = 0.0f;
    changeRequested_ = false;
  }
  float transitionSpeed(const MorphConfig& c) const override { return c.*trans_; }

 protected:
  int slot_;
  float MorphConfig::*speed_;
  float MorphConfig::*trans_;
  float u_ = 0.0f;
  bool changeRequested_ = false;
};

// Tumble (0x1016a7c4): a Simple_State whose sequence is picked by the tumble direction on entry and
// which starts at tumble_start_index_temp.
class TumbleState : public SimpleState {
 public:
  TumbleState() : SimpleState(slot::kTumbleFront, &MorphConfig::tumble_morphing_speed, &MorphConfig::tumble_trans_speed) {}
  void enter(const MorphContext& ctx) override {
    int d = ctx.input.tumbleDirection;
    if (d < 0 || d > 3) d = 0;
    slot_ = slot::kTumbleFront + d;
    u_ = ctx.config.tumble_start_index_temp;
    changeRequested_ = false;
  }
};

// On_Air (0x1016a89c): fly01 played once (and held); may switch as soon as a change is requested.
class OnAirState : public MorphState {
 public:
  bool canSwitch() const override { return changeRequested_; }
  void update(const MorphContext& ctx, bool stateChanged, BlendPose& out) override {
    if (stateChanged) changeRequested_ = true;
    approach(u_, 1.0f, ctx.config.on_air_morphing_speed);
    writeSingle(out, single(slot::kOnAir, u_));
  }
  Pair exitPose() const override { return single(slot::kOnAir, u_); }
  Pair entryPose() const override { return single(slot::kOnAir, u_); }
  void enter(const MorphContext&) override {
    u_ = 0.0f;
    changeRequested_ = false;
  }
  float transitionSpeed(const MorphConfig& c) const override { return c.on_air_trans_speed; }

 private:
  float u_ = 0.0f;
  bool changeRequested_ = false;
};

// Ollie (0x1016a80c): may switch once past 60 % of the sequence.
class OllieState : public MorphState {
 public:
  bool canSwitch() const override { return u_ > 0.6f && changeRequested_; }
  void update(const MorphContext& ctx, bool stateChanged, BlendPose& out) override {
    if (stateChanged) changeRequested_ = true;
    approach(u_, 1.0f, ctx.config.ollie_morphing_speed);
    writeSingle(out, single(slot::kOllie, u_));
  }
  Pair exitPose() const override { return single(slot::kOllie, u_); }
  Pair entryPose() const override { return single(slot::kOllie, u_); }
  void enter(const MorphContext&) override {
    u_ = 0.0f;
    changeRequested_ = false;
  }
  float transitionSpeed(const MorphConfig& c) const override { return c.ollie_trans_speed; }

 private:
  float u_ = 0.0f;
  bool changeRequested_ = false;
};

// Stance_Simple (0x1016a878): the stance change, played once at the generic config's speed. Leaving it
// ends the cross-fade at once and latches the new mirror flag (see MorphMachine::tick).
class StanceSimpleState : public MorphState {
 public:
  bool canSwitch() const override { return changeRequested_ && u_ > kEnd; }
  void update(const MorphContext& ctx, bool stateChanged, BlendPose& out) override {
    if (stateChanged) changeRequested_ = true;
    approach(u_, 1.0f, ctx.tuning.stance_simple_ms);
    writeSingle(out, single(slot::kStanceSimple, u_));
  }
  Pair exitPose() const override { return single(slot::kStanceSimple, u_); }
  Pair entryPose() const override { return single(slot::kStanceSimple, u_); }
  void enter(const MorphContext&) override {
    u_ = 0.0f;
    changeRequested_ = false;
  }
  float transitionSpeed(const MorphConfig& c) const override { return c.default_trans_speed * 1.45f; }
  bool flag7() const override { return true; }

 private:
  float u_ = 0.0f;
  bool changeRequested_ = false;
};

// Push (0x1016a8e4): the take-off. The sequence (push, a flip or a spin push) is chosen on entry.
class PushState : public MorphState {
 public:
  bool canSwitch() const override { return changeRequested_ && u_ > kEnd; }
  void update(const MorphContext&, bool stateChanged, BlendPose& out) override {
    if (stateChanged) changeRequested_ = true;
    approach(u_, 1.0f, speed_);
    writeSingle(out, single(slot_, u_));
  }
  Pair exitPose() const override { return single(slot_, u_); }
  Pair entryPose() const override { return single(slot_, u_); }
  void enter(const MorphContext& ctx) override {
    const float spin = ctx.input.spin, flip = ctx.input.flip;
    speed_ = ctx.config.push_morphing_speed;
    if (std::fabs(flip) < 0.05f && std::fabs(spin) < 0.05f) {
      slot_ = slot::kPush;
    } else if (std::fabs(flip) > std::fabs(spin)) {
      slot_ = flip > 0.0f ? slot::kBackFlipPush : slot::kFrontFlipPush;
    } else {
      const float s = ctx.input.switchStance ? -spin : spin;
      slot_ = s > 0.0f ? slot::kBacksideSpinPush : slot::kFrontsideSpinPush;
      speed_ = ctx.config.push_spin_morphing_speed;
    }
    u_ = 0.0f;
    changeRequested_ = false;
  }
  float transitionSpeed(const MorphConfig& c) const override { return c.push_trans_speed; }

 private:
  float u_ = 0.0f;
  bool changeRequested_ = false;
  int slot_ = slot::kPush;
  float speed_ = 0.0f;
};

// Down (0x1016a908): the low-stance lean sweep (turn_low) driven by the steer; may switch once
// re-centred after a change request.
class DownState : public MorphState {
 public:
  bool canSwitch() const override { return changeRequested_ && u_ < 0.504f && u_ > 0.496f; }
  void update(const MorphContext& ctx, bool stateChanged, BlendPose& out) override {
    if (stateChanged) changeRequested_ = true;
    float v = ctx.input.steer * steerScale(ctx);
    if (!ctx.flipped) v = -v;
    const float target = changeRequested_ ? 0.5f : (v + 1.0f) * 0.5f;
    approach(u_, target, ctx.config.down_turn_morphing_speed);
    writeSingle(out, single(slot::kCantingDown1, u_));
  }
  Pair exitPose() const override { return single(slot::kCantingDown1, u_); }
  Pair entryPose() const override { return single(slot::kCantingDown1, u_); }
  void enter(const MorphContext&) override {
    u_ = 0.5f;
    changeRequested_ = false;
  }
  float transitionSpeed(const MorphConfig& c) const override { return c.down_trans_speed; }
  bool flag7() const override { return true; }

 private:
  float u_ = 0.5f;
  bool changeRequested_ = false;
};

// Landing (0x1016a854): plays the landing to a depth set by the height at touch-down, blending
// landing_left / landing / landing_right by the steer.
class LandingState : public MorphState {
 public:
  bool canSwitch() const override {
    return (changeRequested_ && latched_ && target_ - kStart < u_) || (quickExit_ && latched_);
  }
  void update(const MorphContext& ctx, bool stateChanged, BlendPose& out) override {
    if (stateChanged) {
      if (!quickExit_ && ctx.input.flag98) quickExit_ = true;
      changeRequested_ = true;
    }
    if (!latched_) {
      target_ = 1.0f - (ctx.input.height - ctx.tuning.landing_h_offset) * ctx.tuning.landing_h_scale;
      if (target_ > 1.0f) target_ = 1.0f;
      if (target_ < 0.0f) target_ = 0.0f;
    }
    if (!ctx.input.airborne) latched_ = true;
    const float s = ctx.flipped ? -ctx.input.steer : ctx.input.steer;
    approach(u_, target_, ctx.config.landing_morphing_speed);
    approach(v_, s, ctx.config.landing_turn_morphing_speed);
    writeSingle(out, pair());
  }
  Pair exitPose() const override { return pair(); }
  Pair entryPose() const override { return pair(); }
  void enter(const MorphContext&) override {
    quickExit_ = latched_ = changeRequested_ = false;
    u_ = v_ = target_ = 0.0f;
  }
  float transitionSpeed(const MorphConfig& c) const override { return c.landing_trans_speed; }

 private:
  Pair pair() const {
    if (v_ < 0.0f) return {slot::kLandingLeft, slot::kLanding, u_, u_, v_ + 1.0f};
    return {slot::kLanding, slot::kLandingRight, u_, u_, v_};
  }
  bool latched_ = false;
  float u_ = 0.0f, v_ = 0.0f;
  bool changeRequested_ = false, quickExit_ = false;
  float target_ = 0.0f;
};

// Trick (0x1016a8c0): grabs. Phase 0 plays the trick up to its break point and holds it there while the
// same trick stays requested (null_trick loops instead); when the request changes, phase 1 plays on
// to the end (if the hold was reached) or rewinds to the start; phase 2 cross-fades from the old
// trick's last frame to the new trick's first frame, then phase 0 again.
class TrickState : public MorphState {
 public:
  bool canSwitch() const override { return changeRequested_; }
  void update(const MorphContext& ctx, bool stateChanged, BlendPose& out) override {
    if (stateChanged) changeRequested_ = true;
    const int requested = validTrick(ctx.input.trick);
    switch (phase_) {
      case 2:
        approach(u_, 1.0f, 2.0f * ctx.config.trick_trans_speed);
        writeSingle(out, pair());
        if (u_ > kEnd) {
          phase_ = 0;
          breakPoint_ = -1.0f;
          u_ = 0.0f;
        }
        break;
      case 1:
        approach(u_, releaseTarget_, ctx.config.trick_morphing_speed);
        writeSingle(out, pair());
        if (u_ > kEnd || u_ < kStart) {
          old_ = trick_;
          trick_ = requested;
          phase_ = 2;
          u_ = 0.0f;
        }
        break;
      default: {
        float target;
        if (trick_ != 0) {
          if (breakPoint_ < 0.0f) breakPoint_ = ctx.breakPoints[static_cast<std::size_t>(trickSlot(trick_))];
          target = breakPoint_;
        } else {
          if (u_ > kEnd) u_ = 0.0f;
          target = 1.0f;
        }
        approach(u_, target, ctx.config.trick_morphing_speed);
        writeSingle(out, pair());
        if (trick_ != requested) {
          phase_ = 1;
          releaseTarget_ = target - kStart < u_ ? 1.0f : 0.0f;
        }
        break;
      }
    }
  }
  Pair exitPose() const override { return pair(); }
  Pair entryPose() const override { return pair(); }
  void enter(const MorphContext& ctx) override {
    breakPoint_ = -1.0f;
    trick_ = validTrick(ctx.input.trick);
    u_ = 0.0f;
    changeRequested_ = false;
    phase_ = 0;
  }
  float transitionSpeed(const MorphConfig& c) const override { return c.trick_trans_speed; }

  int phase() const noexcept { return phase_; }

 private:
  static int validTrick(int id) noexcept { return id >= 0 && id <= kTrickCount ? id : 0; }
  Pair pair() const {
    if (phase_ == 2) return {trickSlot(old_), trickSlot(trick_), 1.0f, 0.0f, u_};
    return single(trickSlot(trick_), u_);
  }
  float u_ = 0.0f;
  bool changeRequested_ = false;
  int trick_ = 0, old_ = 0;
  int phase_ = 0;
  float releaseTarget_ = 0.0f;
  float breakPoint_ = -1.0f;
};

// Norm (0x1016a92c): riding. The turn_* files are lean sweeps (time 0 / 0.5 / 1 = full lean / neutral /
// other side); the steer picks the time, an up/down value blends the high and low stance, and a tilt
// value 0..2 blends in the _tilt sweeps (0..1) and then the squat (1..2).
class NormState : public MorphState {
 public:
  NormState() : updownLow_(8.3f, 0.0f, 27.8f, 0.6f), leanGain_(6.0f, 1.0f, 30.0f, 0.25f), tiltAtSpeed_(10.0f, 0.0f, 16.0f, 1.0f) {}

  bool canSwitch() const override { return settled_; }
  void update(const MorphContext& ctx, bool stateChanged, BlendPose& out) override {
    if (stateChanged) changeRequested_ = true;
    const float speed = ctx.input.speed;
    float steer = ctx.input.steer * steerScale(ctx);
    if (ctx.flipped) steer = -steer;

    leanFiltered_ = leanFiltered_ * 0.99f + ctx.input.lean * 1.3f * leanGain_(speed) * 0.00999999f;
    if (leanFiltered_ > 1.0f) leanFiltered_ = 1.0f;
    if (leanFiltered_ < 0.0f) leanFiltered_ = 0.0f;
    const float lean = leanFiltered_ <= 0.3f ? 0.0f : leanFiltered_;
    const float low = updownLow_(speed);
    const float updownTarget = low * (1.0f - lean) + lean;

    approach(turn_, changeRequested_ ? 0.0f : steer, ctx.config.turn_morphing_speed);

    float tiltTarget;
    if (changeRequested_)
      tiltTarget = tilt_ > 1.5f ? 2.0f : (tilt_ > 0.5f ? 1.0f : 0.0f);
    else if (ctx.input.crouch)
      tiltTarget = 2.0f;
    else
      tiltTarget = tiltAtSpeed_(speed);
    approach(tilt_, tiltTarget, changeRequested_ ? ctx.config.tilt_morphing_speed * 1.5f : ctx.config.tilt_morphing_speed);
    approach(updown_, changeRequested_ ? 0.5f : updownTarget,
             changeRequested_ ? ctx.config.down_morphing_speed * 3.0f : ctx.config.down_morphing_speed);

    const float u = time();
    if (tilt_ < 1.0f) {
      out.p0 = {slot::kCantingDown0, slot::kCantingDown1, u, u, updown_};
      out.p1 = {slot::kCantingDown0Tilt, slot::kCantingDown1Tilt, u, u, updown_};
      out.w = tilt_ < kStart ? 0.0f : (tilt_ > kEnd ? 1.0f : tilt_);
    } else {
      const float x = tilt_ - 1.0f;
      const bool full = x > kEnd;
      const float pw = full ? 0.0f : updown_;
      out.p0 = {slot::kCantingDown0Tilt, slot::kCantingDown1Tilt, u, u, pw};
      out.p1 = {slot::kCantingSquat, slot::kCantingSquat, u, u, pw};
      out.w = full ? 1.0f : x;
    }

    if (changeRequested_ &&
        (tilt_ < kStart || (tilt_ < 1.004f && tilt_ > kEnd) || tilt_ > 1.996f))
      settled_ = true;
  }
  Pair exitPose() const override {
    const float u = time();
    if (tilt_ < 1.0f) return {slot::kCantingDown0, slot::kCantingDown1, u, u, updown_};
    if (tilt_ > 1.0f) return {slot::kCantingSquat, slot::kCantingSquat, u, u, tilt_ - 1.0f > kEnd ? 0.0f : updown_};
    return {slot::kCantingDown0Tilt, slot::kCantingDown1Tilt, u, u, updown_};
  }
  Pair entryPose() const override { return {slot::kCantingDown0, slot::kCantingDown1, time(), time(), 0.5f}; }
  void enter(const MorphContext& ctx) override {
    turn_ = 0.0f;
    if (ctx.previousState == kLanding && ctx.input.state == kNorm) {
      turn_ = ctx.input.steer * ctx.config.landing_to_norm_direction_factor;
      if (ctx.input.switchStance) turn_ = -turn_;
    }
    changeRequested_ = false;
    updown_ = 0.5f;
    tilt_ = 0.0f;
    leanFiltered_ = 0.0f;
    settled_ = false;
  }
  float transitionSpeed(const MorphConfig& c) const override { return c.default_trans_speed; }
  bool flag7() const override { return true; }

 private:
  float time() const { return 0.5f - 0.5f * turn_; }

  Ramp updownLow_, leanGain_, tiltAtSpeed_;
  bool settled_ = false, changeRequested_ = false;
  float turn_ = 0.0f, updown_ = 0.5f, tilt_ = 0.0f, leanFiltered_ = 0.0f;
};

// Fall (0x1016a830): three sub-states with their own cross-fade: roll (fall_roll / fall_roll_air by
// height, looping), on the ground (face / back), falling (face / back).
class FallState : public MorphState {
 public:
  explicit FallState(const MorphConfig& c) : air_(c.fall_air_blend_start_height, 0.0f, c.fall_air_blend_end_height, 1.0f) {}

  bool canSwitch() const override { return changeRequested_ && !subTransition_; }
  void update(const MorphContext& ctx, bool stateChanged, BlendPose& out) override {
    constexpr float kHalfPi = std::numbers::pi_v<float> / 2.0f;
    constexpr float kFifthPi = std::numbers::pi_v<float> / 5.0f;
    const MorphInput& in = ctx.input;
    const MorphConfig& c = ctx.config;
    if (stateChanged) changeRequested_ = true;

    if (subTransition_) {
      float step = c.fall_sub_trans_speed;
      if (next_ == kFalling || current_ == kFalling) step *= 0.6f;
      subWeight_ += step;
      if (subWeight_ > 1.0f) {
        subTransition_ = false;
        current_ = next_;
      }
    } else {
      int n = current_;
      const float f = in.fallRate;
      const auto toGround = [&] {
        n = kGround;
        groundWeight_ = in.fallGroundSide < 0.0f ? 1.0f : 0.0f;
      };
      switch (current_) {
        case kRoll:
          if (f < kHalfPi && in.fallFlag373) {
            n = kFalling;
            fallingWeight_ = fallingTarget_ = f > 0.0f ? 0.0f : 1.0f;
          } else if (in.fallFlag372 && f < kFifthPi) {
            toGround();
          }
          break;
        case kGround:
          if (in.height > 1.0f || (!in.fallFlag370 && !in.fallFlag373 && in.fallValue > 0.4f)) n = kRoll;
          break;
        default:  // kFalling
          if (in.height > 1.0f || (!in.fallFlag370 && !in.fallFlag373 && in.fallValue > 0.4f))
            n = kRoll;
          else if (in.fallFlag372 && f < kFifthPi)
            toGround();
          break;
      }
      next_ = n;
      if (n != current_) {
        subTransition_ = true;
        subWeight_ = 0.0f;
      }
    }

    uRoll_ += c.fall_roll_morphing_speed;
    if (uRoll_ > 1.0f) uRoll_ = 0.0f;
    approach(airBlend_, air_(in.height), 0.1f);

    if (subTransition_) {
      out.p0 = pairOf(current_);
      out.p1 = pairOf(next_);
      out.w = subWeight_;
      uFalling_ = uGround_ = 0.0f;
      return;
    }
    if (current_ == kGround) {
      approach(uGround_, 1.0f, c.fall_ground_morphing_speed);
      approach(groundWeight_, in.fallGroundSide < 0.0f ? 1.0f : 0.0f, c.fall_sub_trans_speed);
    } else if (current_ == kFalling) {
      const float t = 1.0f - in.fallValue;
      if (t > uFalling_) approach(uFalling_, t, c.fall_falling_morphing_speed);
      if (std::fabs(in.fallRate) > kFifthPi) fallingTarget_ = in.fallRate > 0.0f ? 0.0f : 1.0f;
      approach(fallingWeight_, fallingTarget_, c.fall_sub_trans_speed);
    }
    writeSingle(out, pairOf(current_));
  }
  Pair exitPose() const override { return pairOf(current_); }
  Pair entryPose() const override { return pairOf(current_); }
  void enter(const MorphContext& ctx) override {
    fallingTarget_ = fallingWeight_ = groundWeight_ = 0.0f;
    uRoll_ = uGround_ = uFalling_ = 0.0f;
    airBlend_ = air_(ctx.input.height);
    changeRequested_ = false;
    current_ = kFalling;
    fallingWeight_ = fallingTarget_ = ctx.input.fallRate > 0.0f ? 0.0f : 1.0f;
    subTransition_ = false;
    subWeight_ = 0.0f;
    next_ = kFalling;
  }
  float transitionSpeed(const MorphConfig& c) const override { return c.fall_trans_speed; }

 private:
  enum Sub : int { kRoll = 0, kGround = 1, kFalling = 2 };
  Pair pairOf(int sub) const {
    switch (sub) {
      case kRoll: return {slot::kFallRoll, slot::kFallRollAir, uRoll_, uRoll_, airBlend_};
      case kGround: return {slot::kFallGroundFace, slot::kFallGroundBack, uGround_, uGround_, groundWeight_};
      default: return {slot::kFallFallingFace, slot::kFallFallingBack, uFalling_, uFalling_, fallingWeight_};
    }
  }

  Ramp air_;
  int next_ = kFalling, current_ = kFalling;
  bool subTransition_ = false;
  float subWeight_ = 0.0f;
  float uRoll_ = 0.0f, uGround_ = 0.0f, uFalling_ = 0.0f;
  float airBlend_ = 0.0f;
  bool changeRequested_ = false;
  float fallingWeight_ = 0.0f, groundWeight_ = 0.0f, fallingTarget_ = 0.0f;
};

}  // namespace

std::unique_ptr<MorphState> makeState(int id, const MorphConfig& config) {
  switch (id) {
    case kNorm: return std::make_unique<NormState>();
    case kTumble: return std::make_unique<TumbleState>();
    case kDown: return std::make_unique<DownState>();
    case kOllie: return std::make_unique<OllieState>();
    case kPush: return std::make_unique<PushState>();
    case kTrick: return std::make_unique<TrickState>();
    case kOnAir: return std::make_unique<OnAirState>();
    case kLanding: return std::make_unique<LandingState>();
    case kStanceSimple: return std::make_unique<StanceSimpleState>();
    case kStartPush:
      return std::make_unique<SimpleState>(slot::kStartPush, &MorphConfig::start_push_morphing_speed,
                                           &MorphConfig::start_push_trans_speed);
    case kFall: return std::make_unique<FallState>(config);
    default: return nullptr;
  }
}

// ---- machine --------------------------------------------------------------------------------------

MorphMachine::MorphMachine(const MorphConfig& config, const GenericTuning& tuning,
                           const std::array<float, kSlotCount>& breakPoints)
    : config_(config), tuning_(tuning), breakPoints_(breakPoints) {
  for (int id = 1; id < kStateCount; ++id) states_[static_cast<std::size_t>(id)] = makeState(id, config);
  reset();
}

MorphContext MorphMachine::context(const MorphInput& input, int previous) const {
  return MorphContext{config_, tuning_, breakPoints_, input, flipped_, previous};
}

void MorphMachine::reset(int state, bool flipped) {
  if (state <= 0 || state >= kStateCount) state = kNorm;
  const MorphInput input{};
  current_ = from_ = to_ = state;
  transitioning_ = false;
  t_ = 0.0f;
  flipped_ = flipped;
  drop_ = 0.0f;
  MorphState& s = *states_[static_cast<std::size_t>(state)];
  s.enter(context(input, 0));
  pose_ = BlendPose{};
  pose_.p0 = s.entryPose();
  pose_.flipped = flipped_;
  flag7_ = s.flag7();
}

const BlendPose& MorphMachine::tick(const MorphInput& input) {
  if (transitioning_ && from_ == kStanceSimple) {
    current_ = to_;
    flipped_ = input.switchStance;
    transitioning_ = false;
  }
  if (!transitioning_) {
    int requested = input.state;
    if (requested <= 0 || requested >= kStateCount) requested = kNorm;
    const bool changed = requested != current_;
    MorphState& cur = *states_[static_cast<std::size_t>(current_)];
    const MorphContext ctx = context(input, current_);
    cur.update(ctx, changed, pose_);
    pose_.flipped = flipped_;
    flag7_ = cur.flag7();
    if (cur.canSwitch()) {
      if (requested == current_) {
        cur.enter(ctx);
      } else {
        from_ = current_;
        to_ = requested;
        t_ = 0.0f;
        states_[static_cast<std::size_t>(requested)]->enter(ctx);
        transitioning_ = true;
      }
    }
  } else {
    MorphState& to = *states_[static_cast<std::size_t>(to_)];
    pose_.p0 = states_[static_cast<std::size_t>(from_)]->exitPose();
    pose_.p1 = to.entryPose();
    pose_.w = t_;
    pose_.flipped = flipped_;
    t_ += to.transitionSpeed(config_);
    if (t_ > 1.0f) {
      current_ = to_;
      transitioning_ = false;
    }
    flag7_ = to.flag7();
  }
  approach(drop_, input.flag98 ? 0.32f : 0.0f, 0.01f);
  return pose_;
}

}  // namespace supreme::anim
