#include "viewer/rider_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <set>
#include <utility>

#include "anim/pose.hpp"
#include "anim/rider.hpp"
#include "core/image.hpp"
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

}  // namespace

void RiderView::GpuMesh::destroy() {
  if (vao) DeleteVertexArrays(1, &vao);
  const GLuint buffers[] = {vbo, ibo};
  if (vbo || ibo) DeleteBuffers(2, buffers);
  vao = vbo = ibo = 0;
  groups.clear();
}

RiderView::RiderView(const GameFs& fs, const level::Level& level)
    : loader_(fs), resolver_(std::make_unique<model::TextureResolver>(fs)), program_(kVs, kFs) {
  if (auto text = fs.readText("data/characters/morph_cnf.txt")) {
    try {
      morphConfig_ = anim::MorphConfig::parse(config::parse(*text));
    } catch (const config::ParseError&) {
    }
  }
  if (auto text = fs.readText("data/characters/plrgencnf.txt")) {
    try {
      tuning_ = anim::GenericTuning::parse(config::parse(*text));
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

  // Stand at the start point (else the first player start), facing downhill (+z) on the slope. (The
  // player starts carry Editor_Cross marker meshes, which the start point does not.)
  const level::Objects& objs = level.objects;
  const level::Terrain& t = level.terrain;
  level::Vec3 start{t.worldSizeX() * 0.5f, 0, 8.0f};
  if (objs.startPoint) start = objs.objects[*objs.startPoint].position;
  else if (!objs.playerStarts.empty()) start = objs.objects[objs.playerStarts.front()].position;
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
  time_ += kTick;
}

void RiderView::advance(float seconds) {
  if (!character_) return;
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
  anim::Character& ch = *character_;
  const anim::BlendPose& pose = machine_->pose();
  const anim::WorldPose world = anim::evaluateWorld(pose, *ch.animations, true);
  ch.applyPose(world);
  board_ = ch.boardTransform(world, pose.flipped);
  // On the snow, the board's lowest point carries the rider; in a trick the height stays where it was.
  if (trick_ == 0) {
    float lowest = -1e9f;
    for (const model::Vec3& p : ch.board.mesh.positions) lowest = std::max(lowest, board_.apply(p).y);
    rideHeight_ = lowest;
  }
  if (riderGpu_.vbo) updateVertices(riderGpu_, ch.mesh);
}

void RiderView::updateStatus() {
  if (!character_) return;
  status_ = character_->player.name + " on " + character_->boardConfigFile;
  if (trick_ != 0) status_ += " | trick " + std::to_string(trick_) + " " + std::string(anim::trickName(trick_));
}

void RiderView::draw(const Mat4& viewProj, const ObjectsView::Lighting& light) {
  if (!character_) return;
  // Model space -> game: the slope frame, pelvis rideHeight (+ hop) above the ground point.
  model::Affine placement;
  placement.r = frame_;
  const model::Vec3 down{frame_(0, 1), frame_(1, 1), frame_(2, 1)};
  placement.t = ground_ - down * (rideHeight_ + hop_);
  const Mat4 riderModel = toRender(placement);
  const Mat4 boardModel = toRender(placement * board_);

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
