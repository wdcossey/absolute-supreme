#include "viewer/rider_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <set>
#include <utility>

#include "anim/leg_ik.hpp"
#include "anim/math.hpp"
#include "anim/pose.hpp"
#include "anim/rider.hpp"
#include "core/image.hpp"
#include "level/materials.hpp"
#include "core/strings.hpp"

namespace supreme::viewer {

using namespace supreme::gl;
using render::Mat4;

namespace {

constexpr double kTick = 0.01;        // the game simulates at 100 Hz (architecture notes)
constexpr float kCarvePeriod = 6.0f;  // seconds per full carve left-right-left
constexpr float kCarveAmount = 0.7f;
constexpr float kRideSpeed = 12.0f;   // units/s: Norm's speed ramps (tilt, up/down) read it
constexpr float kRelease = 0.45f;     // seconds from letting go of a grab to riding again
constexpr float kHopHeight = 1.2f;    // peak of the hop a trick is shown with (units)

const char* kVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
uniform mat4 uViewProj;
uniform mat4 uModel;     // model space -> game -> renderer frame
out vec3 vNormal;
out vec2 vUv;
void main() {
  vNormal = mat3(uModel) * aNormal;
  vUv = aUv;
  gl_Position = uViewProj * (uModel * vec4(aPos, 1.0));
}
)";

const char* kFs = R"(#version 330 core
in vec3 vNormal;
in vec2 vUv;
out vec4 fragColor;
uniform sampler2D uTexture;
uniform int uAlphaTest;
uniform vec3 uAmbient;
uniform vec3 uSun;
uniform vec3 uSunDir;
uniform float uExposure;
void main() {
  vec4 c = texture(uTexture, vUv);
  if (uAlphaTest != 0 && c.a < 0.5) discard;
  vec3 n = normalize(vNormal);
  if (!gl_FrontFacing) n = -n;
  float ndl = max(dot(n, uSunDir), 0.0);
  fragColor = vec4(c.rgb * (uAmbient + uSun * ndl) * uExposure, 1.0);
}
)";

// A game-space affine transform as a renderer model matrix (game -> renderer is diag(1, -1, -1)).
Mat4 toRender(const model::Affine& a) {
  Mat4 m;
  for (int row = 0; row < 3; ++row) {
    const float sign = row == 0 ? 1.0f : -1.0f;
    for (int col = 0; col < 3; ++col) m.m[col][row] = sign * a.r(row, col);
  }
  m.m[3][0] = a.t.x;
  m.m[3][1] = -a.t.y;
  m.m[3][2] = -a.t.z;
  return m;
}

model::Vec3 normalized(model::Vec3 v) {
  const float l = model::length(v);
  return l > 0.0f ? v * (1.0f / l) : v;
}

anim::Vec3 toAnim(model::Vec3 v) { return {v.x, v.y, v.z}; }
anim::Mat3 toAnim(const model::Mat3& m) {
  anim::Mat3 r;
  for (int i = 0; i < 9; ++i) r.m[i] = m.m[static_cast<std::size_t>(i)];
  return r;
}

// Snow softness under a point: the material map's two materials weighted by their snow_depth_player.
float softnessAt(const level::Level& level, float x, float z) {
  const auto& map = level.materialMaps[0];
  if (!map) return 0.0f;
  const level::Terrain& t = level.terrain;
  const float worldX = static_cast<float>(t.width()) * t.pixelSize();
  const float worldZ = static_cast<float>(t.height()) * t.pixelSize();
  const level::MaterialSample s = level::sampleMaterial(*map, worldX, worldZ, x, z);
  auto depth = [&](int id) {
    const auto& mats = level.landMaterials.materials;
    return id >= 0 && static_cast<std::size_t>(id) < mats.size() ? mats[static_cast<std::size_t>(id)].config.snowDepthPlayer
                                                                 : 0.0f;
  };
  return s.w0 * depth(s.m0) + s.w1 * depth(s.m1);
}

}  // namespace

void RiderView::GpuMesh::destroy() {
  if (vao) DeleteVertexArrays(1, &vao);
  const GLuint buffers[] = {vbo, ibo};
  if (vbo || ibo) DeleteBuffers(2, buffers);
  vao = vbo = ibo = 0;
  groups.clear();
}

RiderView::RiderView(const GameFs& fs, const level::Level& level)
    : level_(level), loader_(fs), resolver_(std::make_unique<model::TextureResolver>(fs)), program_(kVs, kFs) {
  if (auto text = fs.readText("data/characters/morph_cnf.txt")) {
    try {
      morphConfig_ = anim::MorphConfig::parse(config::parse(*text));
    } catch (const config::ParseError&) {
    }
  }
  if (auto text = fs.readText("data/characters/plrgencnf.txt")) {
    try {
      const config::Segment root = config::parse(*text);
      tuning_ = anim::GenericTuning::parse(root);
      feet_.setTuning(anim::FootTuning::parse(root));
    } catch (const config::ParseError&) {
    }
  }
  const std::uint8_t whitePixel[4] = {255, 255, 255, 255};
  GenTextures(1, &white_);
  BindTexture(TEXTURE_2D, white_);
  PixelStorei(UNPACK_ALIGNMENT, 1);
  TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(RGBA8), 1, 1, 0, RGBA, UNSIGNED_BYTE, whitePixel);
  TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(NEAREST));
  TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(NEAREST));

  // Stand on the first player start (where a race begins; else the start point), facing downhill
  // (+z) on the slope. The objects view does not draw the starts' editor marker meshes.
  const level::Objects& objs = level.objects;
  const level::Terrain& t = level.terrain;
  level::Vec3 start{t.worldSizeX() * 0.5f, 0, 8.0f};
  if (!objs.playerStarts.empty()) start = objs.objects[objs.playerStarts.front()].position;
  else if (objs.startPoint) start = objs.objects[*objs.startPoint].position;
  ground_ = {start.x, static_cast<float>(t.sample(start.x, start.z)), start.z};
  const level::Vec3 up = t.normal(start.x, start.z);  // negative y
  const model::Vec3 down = normalized({-up.x, -up.y, -up.z});
  model::Vec3 forward{0, 0, 1};
  forward = normalized(forward - down * model::dot(forward, down));
  const model::Vec3 right = model::cross(down, forward);
  frame_ = model::Mat3{{right.x, down.x, forward.x, right.y, down.y, forward.y, right.z, down.z, forward.z}};
}

RiderView::~RiderView() {
  riderGpu_.destroy();
  boardGpu_.destroy();
  std::set<GLuint> textures;
  for (const auto& [k, id] : textureCache_) textures.insert(id);
  textures.insert(white_);
  for (GLuint id : textures) DeleteTextures(1, &id);
}

int RiderView::riderCount() const { return static_cast<int>(loader_.players().size()); }

GLuint RiderView::texture(const std::string& configuredPath) {
  if (configuredPath.empty() || equalsIgnoreCase(configuredPath, "not_defined")) return white_;
  const std::string key = toLowerAscii(configuredPath);
  if (auto it = textureCache_.find(key); it != textureCache_.end()) return it->second;
  GLuint id = white_;
  if (auto img = resolver_->load(configuredPath); img && img->width > 0) {
    GenTextures(1, &id);
    BindTexture(TEXTURE_2D, id);
    PixelStorei(UNPACK_ALIGNMENT, 1);
    TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(RGBA8), img->width, img->height, 0, RGBA, UNSIGNED_BYTE, img->rgba.data());
    TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(LINEAR_MIPMAP_LINEAR));
    TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(LINEAR));
    TexParameteri(TEXTURE_2D, TEXTURE_WRAP_S, static_cast<GLint>(REPEAT));
    TexParameteri(TEXTURE_2D, TEXTURE_WRAP_T, static_cast<GLint>(REPEAT));
    TexParameterf(TEXTURE_2D, TEXTURE_MAX_ANISOTROPY, 16.0f);
    GenerateMipmap(TEXTURE_2D);
    (void)GetError();
  }
  textureCache_.emplace(key, id);
  return id;
}

void RiderView::upload(GpuMesh& gpu, const model::Mesh& mesh, const model::MaterialList& materials, bool dynamic) {
  gpu.destroy();
  std::vector<std::uint32_t> indices;
  for (const model::MeshGroup& g : mesh.groups) {
    if (g.indices.empty()) continue;
    Group group;
    group.first = static_cast<GLsizei>(indices.size());
    group.count = static_cast<GLsizei>(g.indices.size());
    indices.insert(indices.end(), g.indices.begin(), g.indices.end());
    group.texture = white_;
    if (g.material >= 0 && static_cast<std::size_t>(g.material) < materials.size()) {
      const model::MaterialDef& mat = materials.materials[static_cast<std::size_t>(g.material)];
      group.texture = texture(mat.type == model::MaterialType::Additive ? mat.additiveTexture : mat.texture);
      group.transparent = mat.type != model::MaterialType::Normal;
      group.alphaTest = mat.alphaTest || !group.transparent;
    }
    gpu.groups.push_back(group);
  }
  GenVertexArrays(1, &gpu.vao);
  GenBuffers(1, &gpu.vbo);
  GenBuffers(1, &gpu.ibo);
  BindVertexArray(gpu.vao);
  BindBuffer(ARRAY_BUFFER, gpu.vbo);
  BufferData(ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.positions.size() * 8 * sizeof(float)), nullptr,
             dynamic ? DYNAMIC_DRAW : STATIC_DRAW);
  VertexAttribPointer(0, 3, FLOAT, FALSE_, 8 * sizeof(float), reinterpret_cast<const void*>(0));
  EnableVertexAttribArray(0);
  VertexAttribPointer(1, 3, FLOAT, FALSE_, 8 * sizeof(float), reinterpret_cast<const void*>(3 * sizeof(float)));
  EnableVertexAttribArray(1);
  VertexAttribPointer(2, 2, FLOAT, FALSE_, 8 * sizeof(float), reinterpret_cast<const void*>(6 * sizeof(float)));
  EnableVertexAttribArray(2);
  BindBuffer(ELEMENT_ARRAY_BUFFER, gpu.ibo);
  BufferData(ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(std::uint32_t)), indices.data(), STATIC_DRAW);
  BindVertexArray(0);
  updateVertices(gpu, mesh);
}

void RiderView::updateVertices(GpuMesh& gpu, const model::Mesh& mesh) const {
  std::vector<float> v;
  v.reserve(mesh.positions.size() * 8);
  for (std::size_t i = 0; i < mesh.positions.size(); ++i) {
    const model::Vec3 p = mesh.positions[i];
    const model::Vec3 n = i < mesh.normals.size() ? mesh.normals[i] : model::Vec3{0, -1, 0};
    const model::Vec2 uv = i < mesh.uvs.size() ? mesh.uvs[i] : model::Vec2{};
    v.insert(v.end(), {p.x, p.y, p.z, n.x, n.y, n.z, uv.x, uv.y});
  }
  BindBuffer(ARRAY_BUFFER, gpu.vbo);
  BufferSubData(ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(v.size() * sizeof(float)), v.data());
  BindBuffer(ARRAY_BUFFER, 0);
}

bool RiderView::select(int index) {
  const int n = riderCount();
  if (n == 0) return false;
  index = ((index % n) + n) % n;
  try {
    auto ch = std::make_unique<anim::Character>(loader_.load(static_cast<std::size_t>(index)));
    character_ = std::move(ch);
  } catch (const std::exception& e) {
    status_ = loader_.playerName(static_cast<std::size_t>(index)) + ": " + e.what();
    std::fprintf(stderr, "rider %s\n", status_.c_str());
    return false;
  }
  current_ = index;
  machine_ = std::make_unique<anim::MorphMachine>(morphConfig_, tuning_, character_->animations->breakPoints);
  machine_->reset(anim::kNorm, false);
  input_ = {};
  input_.speed = kRideSpeed;
  time_ = pending_ = 0;
  trick_ = 0;
  hop_ = 0;
  ikBones_ = anim::LegIkBones::find(character_->animations->skeleton, ikConfig_);
  feet_.reset();
  footOut_ = {};
  // Middle of the board's running surface in the board frame (y down: the largest y).
  const model::Mesh& boardMesh = character_->board.mesh;
  boardBottom_ = {(boardMesh.boundsMin.x + boardMesh.boundsMax.x) * 0.5f, boardMesh.boundsMax.y,
                  (boardMesh.boundsMin.z + boardMesh.boundsMax.z) * 0.5f};
  upload(riderGpu_, character_->mesh, character_->materials, true);
  upload(boardGpu_, character_->board.mesh, character_->board.materials, false);
  evaluate();
  updateStatus();
  std::printf("rider %s, standing at game %.2f %.2f %.2f\n", status_.c_str(), static_cast<double>(ground_.x),
              static_cast<double>(ground_.y), static_cast<double>(ground_.z));
  return true;
}

bool RiderView::select(std::string_view name) {
  const int index = loader_.find(name);
  if (index < 0) {
    status_ = "no rider named " + std::string(name);
    std::fprintf(stderr, "%s\n", status_.c_str());
    return false;
  }
  return select(index);
}

void RiderView::nextRider() {
  for (int step = 1; step <= riderCount(); ++step)
    if (select(current_ + step)) return;
}

void RiderView::playTrick(int id) {
  if (!character_ || id < 1 || id > anim::kTrickCount) return;
  trick_ = lastTrick_ = id;
  trickTime_ = 0;
  // Hold until the grab reaches its break point (trick_morphing_speed per tick), then a little more.
  const float breakPoint = character_->animations->breakPoints[static_cast<std::size_t>(anim::trickSlot(id))];
  const float holdTicks = (breakPoint > 0 ? breakPoint : 1.0f) / std::max(morphConfig_.trick_morphing_speed, 1e-3f);
  trickHold_ = holdTicks * static_cast<float>(kTick) + 0.3f;
  updateStatus();
}

void RiderView::nextTrick() { playTrick(lastTrick_ % anim::kTrickCount + 1); }

void RiderView::tick() {
  const float t = static_cast<float>(time_);
  input_.steer = kCarveAmount * std::sin(t * 2.0f * 3.14159265f / kCarvePeriod);
  input_.speed = kRideSpeed;
  if (trick_ != 0) {
    const float total = trickHold_ + kRelease;
    if (trickTime_ < trickHold_) {
      input_.state = anim::kTrick;
      input_.trick = trick_;
    } else if (trickTime_ < total) {
      input_.state = anim::kTrick;  // let go: the grab plays on to its end
      input_.trick = 0;
    } else {
      input_.state = anim::kNorm;
      input_.trick = 0;
      trick_ = 0;
      updateStatus();
    }
    input_.airborne = trick_ != 0;
    const float u = std::clamp(trickTime_ / total, 0.0f, 1.0f);
    hop_ = trick_ != 0 ? 4.0f * kHopHeight * u * (1.0f - u) : 0.0f;
    trickTime_ += static_cast<float>(kTick);
  } else {
    input_.state = anim::kNorm;
    input_.trick = 0;
    input_.airborne = false;
    hop_ = 0;
  }
  machine_->tick(input_);
  tickFeet();
  time_ += kTick;
}

model::Vec3 RiderView::riderPosition() const {
  if (driven_) return drivenPosition_;
  const model::Vec3 down{frame_(0, 1), frame_(1, 1), frame_(2, 1)};
  return ground_ - down * (rideHeight_ + hop_);
}

// The foot adapter's half of the tick (Supreme_Game FUN_1008d770 after the pose is evaluated): the
// tick's own pose (mirrored, like the game's Frame at that point), the feet over the real terrain and
// the snow softness under the rider.
void RiderView::tickFeet() {
  const anim::Character& ch = *character_;
  if (!ikBones_) return;
  const anim::BlendPose& pose = machine_->pose();
  const anim::WorldPose world = anim::evaluateWorld(pose, *ch.animations, true);
  const float scale = ch.player.uniformScale;

  anim::FootInput in;
  in.adapt = machine_->flag7() && !input_.airborne;
  in.tremor = !input_.airborne && !input_.flag98;
  in.switchStance = machine_->flipped();
  in.leftFoot = world[ikBones_->left.ankle].translation * scale;
  in.rightFoot = world[ikBones_->right.ankle].translation * scale;
  in.rotation = toAnim(frame_);
  const model::Vec3 position = riderPosition();
  in.position = toAnim(position);
  in.edgeFactor = anim::boardEdgeFactor(toAnim(ch.point(ch.lfoot, world)), toAnim(ch.point(ch.rfoot, world)),
                                        toAnim(ch.point(ch.boardTriangle, world)));
  in.boardWidth = ch.boardWidth();
  in.softness = softnessAt(level_, position.x, position.z);
  // The viewer's rider does not move: give the adapter the speed the animation is driven with,
  // straight along the board (driven: the body's velocity).
  in.forward = {frame_(0, 2), frame_(1, 2), frame_(2, 2)};
  in.velocity = driven_ ? toAnim(drivenVelocity_) : in.forward * input_.speed;
  in.speed = driven_ ? model::length(drivenVelocity_) : input_.speed;
  in.acceleration = 0.0f;
  const level::Terrain& terrain = level_.terrain;
  footOut_ = feet_.tick(in, [&terrain](float x, float z) { return static_cast<float>(terrain.sample(x, z)); });
}

void RiderView::setLegIk(bool on) {
  ik_ = on;
  if (character_) evaluate();
  updateStatus();
}

void RiderView::advance(float seconds) {
  if (!character_ || driven_) return;
  if (replay_) {
    if (!replayPaused_) seekReplay(replaySeconds() + static_cast<double>(seconds) * replaySpeed_);
    return;
  }
  pending_ += seconds;
  int ticks = 0;
  while (pending_ >= kTick && ticks < 50) {  // at most half a second per frame
    tick();
    pending_ -= kTick;
    ++ticks;
  }
  if (ticks == 50) pending_ = 0;
  if (ticks > 0) evaluate();
}

void RiderView::evaluate() {
  if (replay_) {
    evaluateReplay();
    return;
  }
  anim::Character& ch = *character_;
  const anim::BlendPose& pose = machine_->pose();
  const anim::RiderAnimations& anims = *ch.animations;
  anim::LocalPose local;
  anim::evaluate(pose, anims.slots, local);
  anim::WorldPose world = anim::worldPose(anims.skeleton, local, true);
  if (pose.flipped) anim::flipOutput(world, 2);
  board_ = ch.boardTransform(world, pose.flipped);
  const bool ik = ik_ && ikBones_;
  // The ride height comes from the animation's own pose (in a trick it stays where it was). Without
  // the IK the board's lowest point carries the rider. With it, the middle of the running surface
  // does: the IK lifts the feet of an edged board by half its width times the edge (FUN_1008e5d0),
  // which brings the lower edge down onto the snow.
  if (trick_ == 0) {
    if (ik) {
      rideHeight_ = board_.apply(boardBottom_).y;
    } else {
      float lowest = -1e9f;
      for (const model::Vec3& p : ch.board.mesh.positions) lowest = std::max(lowest, board_.apply(p).y);
      rideHeight_ = lowest;
    }
  }
  // Leg IK before the mirror, like the renderer FUN_1008dcd0 (amounts in file units).
  if (ik) {
    const float scale = ch.player.uniformScale;
    world = anim::applyLegIk(anims.skeleton, *ikBones_, ikConfig_, local, footOut_.legLeft / scale,
                             footOut_.legRight / scale, true);
    if (pose.flipped) anim::flipOutput(world, 2);
    board_ = ch.boardTransform(world, pose.flipped);
  }
  ch.applyPose(world);
  if (riderGpu_.vbo) updateVertices(riderGpu_, ch.mesh);
}

// ---- driven by the physics ------------------------------------------------------------------------

void RiderView::setDriven(bool on) {
  driven_ = on;
  if (on) {
    trick_ = 0;
    hop_ = 0;
  }
  if (character_) {
    machine_->reset(anim::kNorm, false);
    feet_.reset();
    footOut_ = {};
    evaluate();
  }
}

void RiderView::driveTick(const anim::MorphInput& input, const model::Mat3& rotation, const model::Vec3& position,
                          const model::Vec3& velocity) {
  if (!character_ || !driven_) return;
  input_ = input;
  frame_ = rotation;
  drivenPosition_ = position;
  drivenVelocity_ = velocity;
  machine_->tick(input_);
  tickFeet();
  time_ += kTick;
  evaluate();
}

void RiderView::boardInBody(model::Mat3& rotation, model::Vec3& position) const {
  // board_ maps the board frame into model space (scaled by board_scale * uniform_scale); the model
  // space is the body frame, so only the scale comes out.
  for (int c = 0; c < 3; ++c) {
    const float l = std::sqrt(board_.r(0, c) * board_.r(0, c) + board_.r(1, c) * board_.r(1, c) + board_.r(2, c) * board_.r(2, c));
    for (int row = 0; row < 3; ++row) rotation.m[static_cast<std::size_t>(3 * row + c)] = l > 0.0f ? board_.r(row, c) / l : 0.0f;
  }
  position = board_.t;
}

// ---- replay playback ----------------------------------------------------------------------------

void RiderView::setReplay(std::shared_ptr<const replay::Replay> replay, std::string label) {
  if (replay && replay->playableFrames() == 0) replay = nullptr;
  replay_ = std::move(replay);
  replayLabel_ = std::move(label);
  replayTick_ = 0;
  replayPaused_ = false;
  replaySpeed_ = 1.0f;
  if (character_) evaluate();
  updateStatus();
}

void RiderView::seekReplay(double seconds) {
  if (!replay_) return;
  const double last = static_cast<double>(replay_->playableFrames() - 1);
  replayTick_ = std::clamp(seconds / replay::kTickSeconds, 0.0, last);
  if (character_) evaluate();
  updateStatus();
}

void RiderView::stepReplay(int ticks) {
  if (!replay_) return;
  seekReplay((std::floor(replayTick_ + 1e-6) + ticks) * replay::kTickSeconds);
}

void RiderView::setReplayPaused(bool paused) {
  replayPaused_ = paused;
  updateStatus();
}

void RiderView::setReplaySpeed(float speed) {
  replaySpeed_ = std::clamp(speed, 1.0f / 64.0f, 16.0f);
  updateStatus();
}

model::Affine RiderView::placement() const {
  if (replay_) return replayPlacement_;
  model::Affine a;
  a.r = frame_;
  a.t = riderPosition();
  if (ik_ && ikBones_) a.t.y -= footOut_.bodyOffset;
  return a;
}

// The Ghost_Player's frame (Supreme_Game FUN_1008dcd0): the two recorded poses around the playback
// position blended per bone, the leg IK with the recorded (interpolated) amounts, the mirror, then the
// model placed at the interpolated position. The recorded position already includes the IK's body
// offset and the model drop, so nothing is added here.
void RiderView::evaluateReplay() {
  anim::Character& ch = *character_;
  const anim::RiderAnimations& anims = *ch.animations;
  const replay::Sample s = replay::sample(*replay_, replayTick_);
  anim::LocalPose local;
  replay::evaluatePose(s, anims.slots, local);
  const bool mirrored = replay::flipped(s);
  anim::WorldPose world;
  if (ik_ && ikBones_) {
    const float scale = ch.player.uniformScale;
    world = anim::applyLegIk(anims.skeleton, *ikBones_, ikConfig_, local, s.legLeft / scale, s.legRight / scale, true);
  } else {
    world = anim::worldPose(anims.skeleton, local, true);
  }
  if (mirrored) anim::flipOutput(world, 2);
  board_ = ch.boardTransform(world, mirrored);
  ch.applyPose(world);
  if (riderGpu_.vbo) updateVertices(riderGpu_, ch.mesh);
  // The game's renderer turns the model with frame i + 1's rotation; the interpolated one (the game's
  // own getter, FUN_1009f070) is smoother when playing slowly and differs by at most one tick.
  for (std::size_t i = 0; i < 9; ++i) replayPlacement_.r.m[i] = s.rotation.m[i];
  replayPlacement_.t = {s.position.x, s.position.y, s.position.z};
}

void RiderView::updateStatus() {
  if (!character_) return;
  status_ = character_->player.name + " on " + character_->boardConfigFile + (ik_ ? "" : " | IK off");
  if (replay_) {
    char buf[256];
    std::snprintf(buf, sizeof buf, " | %s \"%s\" %.2f / %.2f s, race clock %.2f s, x%g%s", replayLabel_.c_str(),
                  replay_->name.c_str(), replaySeconds(), replay_->duration(), replay_->raceTime(replayTick_),
                  static_cast<double>(replaySpeed_), replayPaused_ ? " (paused)" : "");
    status_ += buf;
    return;
  }
  if (trick_ != 0) status_ += " | trick " + std::to_string(trick_) + " " + std::string(anim::trickName(trick_));
}

void RiderView::draw(const Mat4& viewProj, const ObjectsView::Lighting& light) {
  if (!character_) return;
  // Model space -> game: the slope frame, pelvis rideHeight (+ hop) above the ground point; the IK's
  // body offset moves it in world y (snapshot +0x30 -= m). A replay places it where it was recorded.
  const model::Affine where = placement();
  const Mat4 riderModel = toRender(where);
  const Mat4 boardModel = toRender(where * board_);

  program_.use();
  program_.set("uViewProj", viewProj);
  program_.set("uAmbient", light.ambient);
  program_.set("uSun", light.sun);
  program_.set("uSunDir", light.sunDir);
  program_.set("uExposure", light.exposure);
  program_.set("uTexture", 0);
  ActiveTexture(TEXTURE0);
  Enable(DEPTH_TEST);
  DepthFunc(LEQUAL);
  Disable(CULL_FACE);
  const std::pair<const GpuMesh*, const Mat4*> parts[] = {{&riderGpu_, &riderModel}, {&boardGpu_, &boardModel}};
  for (const auto& [gpu, matrix] : parts) {
    program_.set("uModel", *matrix);
    BindVertexArray(gpu->vao);
    for (const Group& g : gpu->groups) {
      BindTexture(TEXTURE_2D, g.texture);
      program_.set("uAlphaTest", g.alphaTest ? 1 : 0);
      DrawElements(TRIANGLES, g.count, UNSIGNED_INT, reinterpret_cast<const void*>(static_cast<std::size_t>(g.first) * 4));
    }
  }
  BindVertexArray(0);
}

}  // namespace supreme::viewer
