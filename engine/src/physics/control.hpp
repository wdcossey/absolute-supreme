#pragma once
// The player's controls: the keyboard and joystick devices of Supreme.exe and the player controller of
// Supreme_Game.dll that turns them into the physics request (engine/docs/physics.md, "Input").
//
//   Keys / stick  ->  DeviceState (Input_Keyboard::Update 0x40e1f0, Joystick_Input::Update 0x40e9c0)
//                 ->  Controller (FUN_10095f40 and its state machine)  ->  RiderInput + a morph state id
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "physics/rider.hpp"
#include "physics/tuning.hpp"

namespace supreme::physics {

// The game's seven configurable keys, in the order of its key table (labels from the menu strings).
// Default bindings (Supreme.exe 0x448560, Cetsup key codes 0x24 0x27 0x2a 0x3a 0x3b 0x38 0x39): Shift,
// Ctrl, Alt and the arrow keys, as in the manual.
struct Keys {
  bool sharpen = false;   // key 0 "Sharpen / Boost" [Shift]: full steering, air control
  bool jump = false;      // key 1 "Jump" [Ctrl]: hold to charge, release to jump
  bool trick = false;     // key 2 "Trick" [Alt]
  bool left = false;      // key 3 [Left]
  bool right = false;     // key 4 [Right]
  bool forward = false;   // key 5 "Crouch / Jump forward" [Up]
  bool backward = false;  // key 6 "Slow down / Backflip" [Down]
};

// What a device object holds after its Update, the fields the controller reads [C].
struct DeviceState {
  float x = 0.0f, y = 0.0f;  // +0x28 / +0x2c: -1..1 (y: +1 forward)
  float steer = 0.0f;        // +0x0c: the steering the controller uses
  bool lean = false;         // +0x04: y > 0.2 (crouch request)
  bool crouch = false;       // +0x05: y > 0.2 (start push request)
  bool airControl = false;   // +0x06
  bool trick = false;        // +0x07
  bool jump = false;         // +0x08: jump charge
  float chargeRate = 0.01f;  // +0x18: how fast spin / flip charge per tick
};

// Input_Keyboard: the keys as a digital stick, the steering ramped by 0.03 a tick towards its target.
class KeyboardDevice {
 public:
  DeviceState update(const Keys& keys);
  void reset() { steer_ = 0.0f; }

 private:
  float steer_ = 0.0f;
};

// Joystick_Input: axes -1..1 (y: +1 forward, Cetsup's sign) and its two buttons; stateless.
DeviceState joystickDevice(float axisX, float axisY, bool button1, bool button2);

// The controller's states (request +0x18); the same ids as the animation states (anim/morph.hpp).
enum ControlState : int {
  kRiding = 1,
  kJumpCharge = 3,  // morph Down
  kHop = 4,         // a short tap: a small jump (morph Ollie)
  kTakeOff = 5,     // morph Push
  kAirTrick = 6,    // after a jump (morph Trick)
  kAirborne = 7,    // left the snow without jumping (morph OnAir) [I]
  kLanding = 8,
  kStartPush = 10,
  kFallen = 11,
};

class Controller {
 public:
  explicit Controller(const GenericPhysics& generic) : generic_(generic) {}
  void reset();

  // One tick, before the physics step: the device, and the rider as the last physics tick left it
  // (airborne, speed, its events). Returns the physics request for this tick.
  RiderInput update(const DeviceState& device, bool airborne, float speed, const RiderPhysics::Events& events);

  int state() const noexcept { return state_; }
  float stateTime() const noexcept { return stateTime_; }
  float steer() const noexcept { return steer_; }   // request +0x24
  float spin() const noexcept { return spin_; }     // request +0x64
  float flip() const noexcept { return flip_; }     // request +0x68
  int trick() const noexcept { return trick_; }     // request +0x6c, 0 = none
  bool crouched() const noexcept { return squat_; }
  bool fallen() const noexcept { return state_ == kFallen; }
  // A fall has run its course (fall_wait_time after the rider first went slower than fall_end_speed):
  // the caller puts the rider back on its feet (resetOnGround) at the recovery point
  // (physics/recovery.hpp) and calls reset().
  bool fallOver() const noexcept { return fallOver_; }

 private:
  void enter(int state);

  GenericPhysics generic_;
  int state_ = kRiding;
  float stateTime_ = 0.0f;
  float steer_ = 0.0f;
  float spin_ = 0.0f, flip_ = 0.0f;
  float charge_ = 0.0f;     // +0x08 timer: seconds the jump has been charged
  float power_ = 0.0f;      // +0x04: jump power waiting for the push to finish
  float pushTime_ = 0.0f;   // +0x78: seconds of jump push
  int trick_ = 0;
  bool squat_ = false;
  bool fallOver_ = false;
  float fallTimer_ = 0.0f;  // +0x44
  bool pushed_ = false;     // the start push impulse was given
  bool jumpHeld_ = false;   // the jump button was down last tick
};

// Scripted keys for headless runs (the viewer's --ride-input): comma-separated events
//   name[=value]@time[+duration]
// name: steer (-1 left, 0 none, 1 right), jump, trick, sharpen (or boost), forward (or crouch), back.
// "name=value@t" holds the value from t on (until the next event of that name); "+duration" holds it
// only that long; "name@t" is a 0.25 s press. Times in seconds of simulation.
class InputScript {
 public:
  // nullopt (and the reason in error) for a malformed script.
  static std::optional<InputScript> parse(std::string_view text, std::string& error);
  Keys at(double seconds) const;
  bool empty() const noexcept { return events_.empty(); }

 private:
  enum Control { kSteer, kJump, kTrick, kSharpen, kForward, kBack, kControlCount };
  struct Event {
    Control control;
    float value;
    double start, duration;  // duration < 0: until the next event
  };
  std::vector<Event> events_;  // in script order
};

}  // namespace supreme::physics
