#include "viewer/ride.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

#include "core/strings.hpp"

namespace supreme::viewer {

namespace {

model::Mat3 toModel(const physics::Mat3& m) {
  model::Mat3 out;
  for (std::size_t i = 0; i < 9; ++i) out.m[i] = m.m[i];
  return out;
}

model::Vec3 toModel(physics::Vec3 v) { return {v.x, v.y, v.z}; }

const char* stateName(int s) {
  switch (s) {
    case physics::kRiding: return "riding";
    case physics::kJumpCharge: return "charging";
    case physics::kHop: return "hop";
    case physics::kTakeOff: return "take-off";
    case physics::kAirTrick: return "air";
    case physics::kAirborne: return "airborne";
    case physics::kLanding: return "landing";
    case physics::kStartPush: return "push";
    case physics::kFallen: return "fallen";
    default: return "?";
  }
}

}  // namespace

RideSession::RideSession(const GameFs& fs, const level::Level& level, RiderView& view)
    : level_(level), view_(view), ground_(level), controller_(generic_) {
  physics::loadGeneric(fs, generic_);
  if (const anim::Character* ch = view.character()) {
    physics::loadPlayer(fs, ch->type.playerConfigFile, player_);
    if (!ch->boardConfigFile.empty()) physics::loadBoard(fs, ch->boardConfigFile, board_);
  }
  controller_ = physics::Controller(generic_);
  physics::RiderSettings settings;
  settings.halfpipe = toLowerAscii(level.ref.type) == "halfpipe";
  rider_ = std::make_unique<physics::RiderPhysics>(generic_, player_, board_, settings);
  std::string report;
  collision_ = physics::buildCollisionWorld(fs, level, &report);
  std::printf("ride: %s\n", report.c_str());
  rider_->setCollisionWorld(&collision_);
  if (settings.halfpipe) {
    std::vector<physics::Vec3> points;
    for (std::size_t i : level.objects.ofType("Fixplane_Point")) {
      const level::Vec3 p = level.objects.objects[i].position;
      points.push_back({p.x, p.y, p.z});
    }
    rider_->setFixplanePoints(points);
  }
  view_.setDriven(true);
  restart();
}

void RideSession::putOnFeet(float x, float z, physics::Vec3 direction) {
  rider_->resetOnGround(ground_, x, z, direction, 0.0f);
  controller_.reset();
  keyboard_.reset();
  view_.setDriven(true);
  physics::Mat3 r;
  physics::Vec3 p;
  model::Mat3 mr;
  model::Vec3 mp;
  view_.boardInBody(mr, mp);
  for (std::size_t i = 0; i < 9; ++i) r.m[i] = mr.m[i];
  p = {mp.x, mp.y, mp.z};
  rider_->setBoardFrame(r, p);
}

void RideSession::restart() {
  // The first player start (else the start point), facing downhill (+z), like the standing rider.
  const level::Objects& objs = level_.objects;
  const level::Terrain& t = level_.terrain;
  level::Vec3 start{t.worldSizeX() * 0.5f, 0, 8.0f};
  if (!objs.playerStarts.empty()) start = objs.objects[objs.playerStarts.front()].position;
  else if (objs.startPoint) start = objs.objects[*objs.startPoint].position;
  ticks_ = 0;
  lastHit_.clear();
  lastHitTick_ = -1;
  putOnFeet(start.x, start.z, {0.0f, 0.0f, 1.0f});
}

void RideSession::tick(const physics::Keys& keys) {
  const physics::DeviceState device = keyboard_.update(keys);
  const float speed = length(rider_->body().velocity());
  const physics::RiderInput in = controller_.update(device, rider_->airborne(), speed, rider_->events());
  rider_->step(in, &ground_);
  ++ticks_;
  if (rider_->events().objectHit) {
    const physics::RiderPhysics::Events& e = rider_->events();
    char hit[128];
    std::snprintf(hit, sizeof hit, "hit %s (impact %.0f%s)", collision_.shape(e.hitShape).name.c_str(),
                  static_cast<double>(length(e.hitImpulse) * physics::kImpactScale), e.hitFall ? ", fall" : "");
    lastHit_ = hit;
    lastHitTick_ = ticks_;
    std::printf("ride %.2f s: %s\n", seconds(), hit);
  }
  const physics::RigidBody& body = rider_->body();
  if (controller_.fallOver()) {
    // Back on the feet where the fall ended, facing the way the board points (flattened).
    const physics::Vec3 x = body.position();
    const physics::Mat3& r = body.rotation();
    putOnFeet(x.x, x.z, {r.m[2], 0.0f, r.m[8]});
    return;
  }

  anim::MorphInput mi;
  mi.state = controller_.state();
  mi.trick = controller_.trick();
  mi.steer = device.steer;
  mi.speed = length(body.velocity());
  mi.crouch = controller_.crouched();
  mi.spin = controller_.spin();
  mi.flip = controller_.flip();
  mi.height = rider_->clearance();
  mi.airborne = rider_->airborne();
  mi.flag98 = controller_.fallen();
  mi.fallFlag370 = rider_->airborne();
  mi.fallFlag373 = rider_->events().boardContact;
  view_.driveTick(mi, toModel(body.rotation()), toModel(body.position()), toModel(body.velocity()));

  // The pose's board frame for the next tick's contact points.
  model::Mat3 mr;
  model::Vec3 mp;
  view_.boardInBody(mr, mp);
  physics::Mat3 r;
  for (std::size_t i = 0; i < 9; ++i) r.m[i] = mr.m[i];
  rider_->setBoardFrame(r, {mp.x, mp.y, mp.z});
}

std::string RideSession::status() const {
  const physics::RigidBody& body = rider_->body();
  const physics::Vec3 x = body.position();
  char buf[320];
  std::snprintf(buf, sizeof buf, "ride %.2f s | %.0f km/h | %s%s | game x %.1f y %.1f z %.1f", seconds(),
                static_cast<double>(length(body.velocity()) * 3.6f), stateName(controller_.state()),
                rider_->airborne() ? " (air)" : "", static_cast<double>(x.x), static_cast<double>(x.y),
                static_cast<double>(x.z));
  std::string s = buf;
  // The last object hit, for two seconds.
  if (lastHitTick_ >= 0 && ticks_ - lastHitTick_ < 200) {
    std::snprintf(buf, sizeof buf, " | %s %.2f s ago", lastHit_.c_str(),
                  static_cast<double>(ticks_ - lastHitTick_) * physics::kTickSeconds);
    s += buf;
  }
  return s;
}

}  // namespace supreme::viewer
