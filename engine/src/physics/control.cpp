#include "physics/control.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace supreme::physics {

namespace {

float approach(float value, float target, float rate) noexcept {
  if (value < target) return std::min(value + rate, target);
  return std::max(value - rate, target);
}

constexpr float kSteerRamp = 0.03f;       // keyboard steering change per tick [C]
constexpr float kLeanThreshold = 0.2f;    // y above this: crouch / start push request [C]
constexpr float kSpinDeadZone = 0.2f;     // |x| at or below: no spin is charged [C]
constexpr float kMinChargeTime = 0.08f;   // 0x1016ac1c: a shorter press is a hop [C]
constexpr float kHopPower = 0.7f;         // the hop's jump power [C]
constexpr float kTakeOffTimeout = 0.5f;   // take-off / hop back to riding if still on the snow [C]
constexpr float kStartPushTime = 0.5f;    // the start push impulse comes after this long [C]
constexpr float kLandingTime = 0.25f;     // landing back to riding [I]
constexpr float kTrickThreshold = 0.05f;  // FUN_10096ca0 [C]
constexpr float kFallTimerStart = 0.0001f;  // 0x10163a44 [C]

}  // namespace

DeviceState KeyboardDevice::update(const Keys& k) {
  DeviceState d;
  d.x = (k.right ? 1.0f : 0.0f) - (k.left ? 1.0f : 0.0f);
  d.y = (k.forward ? 1.0f : 0.0f) - (k.backward ? 1.0f : 0.0f);
  // Half steering unless sharpen is held; while the jump is held only a sharpened turn, at 0.3.
  float target = d.x * (k.sharpen ? 1.0f : 0.5f);
  if (k.jump) target = k.sharpen ? d.x * 0.3f : 0.0f;
  steer_ = approach(steer_, target, kSteerRamp);
  d.steer = steer_;
  d.lean = d.crouch = d.y > kLeanThreshold;
  d.airControl = k.sharpen;
  d.trick = k.trick;
  d.jump = k.jump;
  return d;
}

DeviceState joystickDevice(float axisX, float axisY, bool button1, bool button2) {
  DeviceState d;
  d.x = std::clamp(axisX * 1.25f, -1.0f, 1.0f);
  d.y = std::clamp(axisY * 1.25f, -1.0f, 1.0f);
  // With button 1 (jump charge) held only the outer fifth of the stick steers.
  if (button1) {
    const float a = std::fabs(axisX);
    d.steer = (axisX < 0.0f ? -1.0f : 1.0f) * std::max(0.0f, a - 0.8f) * 1.1f;
  } else {
    d.steer = (std::clamp(-axisY, 0.0f, 1.0f) + 1.0f) * 0.5f * axisX;  // pulling back steers harder
  }
  d.lean = d.crouch = axisY > kLeanThreshold;
  d.airControl = d.trick = button2;
  d.jump = button1;
  return d;
}

void Controller::reset() {
  state_ = kRiding;
  stateTime_ = 0.0f;
  steer_ = spin_ = flip_ = charge_ = power_ = pushTime_ = 0.0f;
  trick_ = 0;
  squat_ = fallOver_ = pushed_ = jumpHeld_ = false;
  fallTimer_ = 0.0f;
}

void Controller::enter(int state) {
  state_ = state;
  stateTime_ = 0.0f;
  fallTimer_ = 0.0f;
}

RiderInput Controller::update(const DeviceState& d, bool airborne, float speed, const RiderPhysics::Events& events) {
  RiderInput out;
  const float dt = kTickSeconds;
  stateTime_ += dt;
  const bool jumpReleased = !d.jump && jumpHeld_;
  jumpHeld_ = d.jump;

  // Falls: the head in the snow, or a landing too hard (FUN_10096f60).
  if (state_ != kFallen) {
    const float impact = length(events.landingImpulse) * kImpactScale;
    if (events.headHit || events.hitFall || (events.landed && impact > generic_.fall_impulse_limit)) {
      enter(kFallen);
      power_ = 0.0f;
      pushTime_ = 0.0f;
    }
  }

  switch (state_) {
    case kRiding:
      if (airborne) {
        enter(kAirborne);
      } else if (d.jump) {  // held on the snow: charging (also when pressed before landing)
        enter(kJumpCharge);
        charge_ = 0.0f;
        spin_ = flip_ = 0.0f;
      } else if (d.crouch && speed < generic_.start_push_speed_limit) {
        enter(kStartPush);
        pushed_ = false;
      }
      break;
    case kJumpCharge:
      if (airborne) {
        enter(kAirborne);
        break;
      }
      charge_ += dt;
      // Spin and flip charge towards the stick at the device's rate (flip: forward is a front flip).
      spin_ = approach(spin_, std::fabs(d.x) > kSpinDeadZone ? d.x : 0.0f, d.chargeRate);
      flip_ = approach(flip_, std::fabs(d.y) > kSpinDeadZone ? -d.y : 0.0f, d.chargeRate);
      if (jumpReleased || !d.jump) {
        if (charge_ >= kMinChargeTime) {
          const float t = std::min(charge_ / generic_.jump_max_load_time, 1.0f);
          power_ = generic_.jump_init_magnitude_factor + (1.0f - generic_.jump_init_magnitude_factor) * t;
          enter(kTakeOff);
        } else {
          power_ = kHopPower;
          spin_ = flip_ = 0.0f;
          enter(kHop);
        }
        pushTime_ = 0.0f;
      }
      break;
    case kTakeOff:
    case kHop:
      if (airborne && power_ == 0.0f) enter(kAirTrick);
      else if (stateTime_ > kTakeOffTimeout && power_ == 0.0f) enter(kRiding);
      break;
    case kAirTrick:
    case kAirborne:
      if (!airborne) {
        enter(kLanding);
        trick_ = 0;
      } else if (d.trick && trick_ == 0) {
        // Which grab: not decoded; the stick picks one of five [I].
        trick_ = d.x < -0.5f ? 2 : d.x > 0.5f ? 3 : d.y > 0.5f ? 4 : d.y < -0.5f ? 5 : 1;
      } else if (!d.trick) {
        trick_ = 0;
      }
      break;
    case kLanding:
      spin_ = flip_ = 0.0f;
      if (airborne) enter(kAirborne);
      else if (stateTime_ >= kLandingTime) enter(kRiding);
      break;
    case kStartPush:
      if (!pushed_ && stateTime_ >= kStartPushTime) {
        out.push = generic_.start_push_impulse_speed;
        pushed_ = true;
      }
      if (pushed_) enter(kRiding);
      break;
    case kFallen:
      spin_ = flip_ = 0.0f;
      trick_ = 0;
      // The fall timer (+0x44, FUN_10095f40) starts the first tick the rider is slower than
      // fall_end_speed (a nudge of 0.0001 off zero) and then runs on every tick whatever the speed; past
      // fall_wait_time the player is reset (FUN_10085170, see recovery.hpp).
      if (fallTimer_ != 0.0f) fallTimer_ += dt;
      if (speed < generic_.fall_end_speed) fallTimer_ += kFallTimerStart;
      if (fallTimer_ > generic_.fall_wait_time) fallOver_ = true;
      break;
    default:
      enter(kRiding);
      break;
  }

  // The jump: once the power is set, the push runs for jump_move_time_len, then the impulse.
  if (power_ > 0.0f) {
    out.jumpPush = true;
    pushTime_ += dt;
    if (pushTime_ > generic_.jump_move_time_len) {
      out.jump = power_;
      out.spin = spin_;
      out.flip = flip_;
      power_ = 0.0f;
    }
  }

  // The request (FUN_10095f40): crouch only when riding fast enough; steering scaled while crouched;
  // the recorded canting is half the steering.
  squat_ = state_ == kRiding && d.lean && speed > generic_.squat_speed_limit;
  steer_ = d.steer * (squat_ ? generic_.squat_control_factor : 1.0f);
  out.steer = steer_;
  out.canting = steer_ * 0.5f;
  out.updown = d.y;
  out.squat = squat_;
  out.fallen = state_ == kFallen;
  out.trickSpin = state_ == kAirTrick && (std::fabs(spin_) > kTrickThreshold || std::fabs(flip_) > kTrickThreshold);
  out.airControl = d.airControl && !out.fallen ? 1.0f : 0.0f;
  return out;
}

std::optional<InputScript> InputScript::parse(std::string_view text, std::string& error) {
  InputScript script;
  std::size_t pos = 0;
  while (pos < text.size()) {
    std::size_t end = text.find(',', pos);
    if (end == std::string_view::npos) end = text.size();
    std::string item(text.substr(pos, end - pos));
    pos = end + 1;
    item.erase(std::remove_if(item.begin(), item.end(), [](char c) { return c == ' ' || c == '\t'; }), item.end());
    if (item.empty()) continue;
    const std::size_t at = item.find('@');
    if (at == std::string::npos) {
      error = "missing @time in \"" + item + "\"";
      return std::nullopt;
    }
    std::string name = item.substr(0, at), when = item.substr(at + 1);
    float value = 1.0f;
    bool hasValue = false;
    if (const std::size_t eq = name.find('='); eq != std::string::npos) {
      char* stop = nullptr;
      value = std::strtof(name.c_str() + eq + 1, &stop);
      if (stop == name.c_str() + eq + 1 || *stop != '\0') {
        error = "bad value in \"" + item + "\"";
        return std::nullopt;
      }
      name.resize(eq);
      hasValue = true;
    }
    double duration = -1.0;
    if (const std::size_t plus = when.find('+'); plus != std::string::npos) {
      duration = std::atof(when.c_str() + plus + 1);
      when.resize(plus);
    }
    char* stop = nullptr;
    const double start = std::strtod(when.c_str(), &stop);
    if (stop == when.c_str() || *stop != '\0' || start < 0.0) {
      error = "bad time in \"" + item + "\"";
      return std::nullopt;
    }
    for (char& c : name) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    Control control;
    if (name == "steer") control = kSteer;
    else if (name == "jump") control = kJump;
    else if (name == "trick") control = kTrick;
    else if (name == "sharpen" || name == "boost") control = kSharpen;
    else if (name == "forward" || name == "crouch") control = kForward;
    else if (name == "back" || name == "backward") control = kBack;
    else {
      error = "unknown control \"" + name + "\"";
      return std::nullopt;
    }
    if (!hasValue && duration < 0.0) duration = 0.25;  // a press
    script.events_.push_back({control, value, start, duration});
  }
  return script;
}

Keys InputScript::at(double t) const {
  std::array<float, kControlCount> value{};
  std::array<double, kControlCount> latest;
  latest.fill(-1.0);
  for (const Event& e : events_) {
    if (e.start > t || e.start < latest[e.control]) continue;
    latest[e.control] = e.start;
    value[e.control] = (e.duration < 0.0 || t < e.start + e.duration) ? e.value : 0.0f;
  }
  Keys k;
  k.left = value[kSteer] < -0.5f;
  k.right = value[kSteer] > 0.5f;
  k.jump = value[kJump] > 0.5f;
  k.trick = value[kTrick] > 0.5f;
  k.sharpen = value[kSharpen] > 0.5f;
  k.forward = value[kForward] > 0.5f;
  k.backward = value[kBack] > 0.5f;
  return k;
}

}  // namespace supreme::physics
