// The player controls: keyboard / joystick devices and the controller state machine (no game data).
#include <cmath>
#include <string>

#include "physics/control.hpp"
#include "test.hpp"

using namespace supreme::physics;

TEST_CASE("control: the keyboard ramps the steering by 0.03 a tick") {
  KeyboardDevice kb;
  Keys k;
  k.right = true;
  DeviceState d;
  for (int i = 0; i < 10; ++i) d = kb.update(k);
  CHECK_NEAR(d.steer, 0.3, 1e-5);
  for (int i = 0; i < 20; ++i) d = kb.update(k);
  CHECK_NEAR(d.steer, 0.5, 1e-6);  // half steering without sharpen
  k.sharpen = true;
  for (int i = 0; i < 20; ++i) d = kb.update(k);
  CHECK_NEAR(d.steer, 1.0, 1e-6);
  CHECK(d.airControl);
  // While the jump is held: 0.3 of a sharpened turn, nothing without sharpen.
  k.jump = true;
  for (int i = 0; i < 40; ++i) d = kb.update(k);
  CHECK_NEAR(d.steer, 0.3, 1e-6);
  k.sharpen = false;
  for (int i = 0; i < 40; ++i) d = kb.update(k);
  CHECK_NEAR(d.steer, 0.0, 1e-6);
  CHECK(d.jump);
  k = {};
  k.forward = true;
  d = kb.update(k);
  CHECK(d.lean && d.crouch);
  CHECK_NEAR(d.y, 1.0, 1e-6);
}

TEST_CASE("control: the joystick mapping") {
  DeviceState d = joystickDevice(0.6f, 0.0f, false, false);
  CHECK_NEAR(d.x, 0.75, 1e-6);
  CHECK_NEAR(d.steer, 0.3, 1e-6);  // (0 + 1) / 2 * x
  d = joystickDevice(0.6f, -1.0f, false, false);
  CHECK_NEAR(d.steer, 0.6, 1e-6);  // pulled back: full
  d = joystickDevice(0.9f, 0.0f, true, false);
  CHECK_NEAR(d.steer, 0.11, 1e-5);  // charging a jump: only past 0.8
  CHECK(d.jump && !d.airControl);
  d = joystickDevice(0.0f, 0.5f, false, true);
  CHECK(d.lean && d.airControl && d.trick);
}

namespace {

struct Run {
  GenericPhysics g;
  Controller c{g};
  RiderPhysics::Events none;
  RiderInput tick(const DeviceState& d, bool airborne = false, float speed = 15.0f) { return c.update(d, airborne, speed, none); }
};

}  // namespace

TEST_CASE("control: a tap hops, a held jump charges power, spin and flip") {
  Run r;
  DeviceState d;
  d.jump = true;
  r.tick(d);
  CHECK(r.c.state() == kJumpCharge);
  d.jump = false;
  RiderInput in = r.tick(d);
  CHECK(r.c.state() == kHop);
  CHECK(in.jumpPush);
  // The push runs for jump_move_time_len (0.04 s), then the impulse comes with the hop's power 0.7.
  int pushTicks = 1;
  float jump = 0.0f;
  for (int i = 0; i < 10 && jump == 0.0f; ++i) {
    in = r.tick(d);
    pushTicks += in.jumpPush ? 1 : 0;
    jump = in.jump;
  }
  CHECK_NEAR(jump, 0.7, 1e-6);
  CHECK(pushTicks >= 4 && pushTicks <= 5);
  // Airborne after the take-off: the air state.
  r.tick(d, true);
  CHECK(r.c.state() == kAirTrick);

  Run h;
  d = {};
  d.jump = true;
  d.x = -1.0f;
  for (int i = 0; i < 50; ++i) h.tick(d);  // 0.5 s
  CHECK_NEAR(h.c.spin(), -0.49, 0.011);    // 0.01 a tick towards the stick
  d.jump = false;
  float power = 0.0f, spin = 0.0f;
  for (int i = 0; i < 10 && power == 0.0f; ++i) {
    in = h.tick(d);
    power = in.jump;
    spin = in.spin;
  }
  CHECK(h.c.state() == kTakeOff);
  // power = lerp(jump_init_magnitude_factor, 1, t / jump_max_load_time), t = 0.5 s
  const GenericPhysics g;
  CHECK_NEAR(power, g.jump_init_magnitude_factor + (1.0f - g.jump_init_magnitude_factor) * 0.5f / g.jump_max_load_time, 0.01);
  CHECK(spin < -0.4f);
}

TEST_CASE("control: steering, crouch and the recorded canting") {
  Run r;
  DeviceState d;
  d.steer = 0.5f;
  RiderInput in = r.tick(d);
  CHECK_NEAR(in.steer, 0.5, 1e-6);
  CHECK_NEAR(in.canting, 0.25, 1e-6);  // what the replays record
  d.lean = true;
  in = r.tick(d, false, 20.0f);
  CHECK(in.squat);
  CHECK_NEAR(in.steer, 0.5 * 0.4, 1e-6);  // squat_control_factor
  in = r.tick(d, false, 10.0f);           // below squat_speed_limit: no crouch
  CHECK(!in.squat);
}

TEST_CASE("control: falls and the start push") {
  Run r;
  DeviceState d;
  RiderPhysics::Events hit;
  hit.headHit = true;
  RiderInput in = r.c.update(d, false, 10.0f, hit);
  CHECK(r.c.fallen());
  CHECK(in.fallen);
  for (int i = 0; i < 300 && !r.c.fallOver(); ++i) r.tick(d, false, 0.1f);
  CHECK(r.c.fallOver());
  CHECK(r.c.stateTime() >= r.g.fall_wait_time - 0.02f);

  // The fall timer starts only once the rider is slower than fall_end_speed, then runs on.
  Run slide;
  slide.c.update(d, false, 20.0f, hit);
  for (int i = 0; i < 400; ++i) slide.tick(d, false, slide.g.fall_end_speed + 5.0f);
  CHECK(slide.c.fallen() && !slide.c.fallOver());
  slide.tick(d, false, 0.0f);  // slow once
  int ticks = 0;
  while (!slide.c.fallOver() && ticks < 1000) {
    slide.tick(d, false, slide.g.fall_end_speed + 5.0f);
    ++ticks;
  }
  CHECK(slide.c.fallOver());
  CHECK(std::abs(ticks - static_cast<int>(slide.g.fall_wait_time / kTickSeconds)) <= 1);

  Run hard;
  RiderPhysics::Events landing;
  landing.landed = true;
  landing.landingImpulse = {0.0f, -12.0f, 0.0f};  // 12 * 60 = 720 > fall_impulse_limit 700
  hard.c.update(d, false, 10.0f, landing);
  CHECK(hard.c.fallen());

  Run push;
  d.crouch = true;
  push.tick(d, false, 1.0f);
  CHECK(push.c.state() == kStartPush);
  float impulse = 0.0f;
  for (int i = 0; i < 60 && impulse == 0.0f; ++i) impulse = push.tick(d, false, 1.0f).push;
  CHECK_NEAR(impulse, push.g.start_push_impulse_speed, 1e-6);
  CHECK(push.c.state() == kRiding);
}

TEST_CASE("control: input scripts") {
  std::string error;
  const auto s = InputScript::parse("steer=-1@2.0, jump@5.0, sharpen=1@1+0.5, forward@0.1+1", error);
  REQUIRE(s.has_value());
  CHECK(!s->at(1.9).left);
  CHECK(s->at(2.0).left && s->at(100.0).left);
  CHECK(!s->at(4.99).jump && s->at(5.0).jump && s->at(5.2).jump && !s->at(5.3).jump);
  CHECK(s->at(1.2).sharpen && !s->at(1.6).sharpen);
  CHECK(s->at(0.5).forward && !s->at(1.2).forward);
  const auto t = InputScript::parse("steer=1@1,steer=0@2", error);
  REQUIRE(t.has_value());
  CHECK(t->at(1.5).right && !t->at(2.5).right);
  CHECK(!InputScript::parse("jump", error).has_value());
  CHECK(!InputScript::parse("fly@1", error).has_value());
  CHECK(!InputScript::parse("steer=x@1", error).has_value());
}
