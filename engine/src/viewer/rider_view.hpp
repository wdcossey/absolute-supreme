#pragma once
// An animated rider standing at the course start: the rider's skinned mesh (CPU skinning every frame)
// and board, driven by the morph state machine with simple explicit inputs (riding with a slowly
// oscillating carve; tricks on request, with a hop so the grab happens in the air). The leg IK
// (anim/leg_ik.hpp) adapts the feet to the terrain and the snow under the rider; it can be switched off.
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "anim/character.hpp"
#include "anim/leg_ik.hpp"
#include "anim/morph.hpp"
#include "core/vfs.hpp"
#include "level/level.hpp"
#include "model/texture.hpp"
#include "render/gl.hpp"
#include "render/math.hpp"
#include "render/shader.hpp"
#include "viewer/objects_view.hpp"

namespace supreme::viewer {

class RiderView {
 public:
  // Reads player_types.txt and the morph configs; loads no rider yet. Needs a current GL context.
  RiderView(const GameFs& fs, const level::Level& level);
  ~RiderView();
  RiderView(const RiderView&) = delete;
  RiderView& operator=(const RiderView&) = delete;

  int riderCount() const;
  // Loads rider `index` (wrapped); false (and status() says why) if it cannot be loaded.
  bool select(int index);
  // By player name or character folder (case-insensitive), e.g. "Karl".
  bool select(std::string_view name);
  // The next rider that loads.
  void nextRider();

  // Starts trick 1..16 (hold to its break point, release, back to riding).
  void playTrick(int id);
  void nextTrick();

  // Advances the animation by `seconds` (100 Hz simulation ticks, like the game).
  void advance(float seconds);

  void draw(const render::Mat4& viewProj, const ObjectsView::Lighting& light);

  // Leg IK on/off (on by default). Off shows the plain animation, as before the IK existed.
  void setLegIk(bool on);
  bool legIk() const { return ik_; }

  bool loaded() const { return character_ != nullptr; }
  int current() const { return current_; }
  const std::string& status() const { return status_; }

 private:
  struct Group {
    gl::GLuint texture = 0;
    gl::GLsizei first = 0, count = 0;
    bool alphaTest = false, transparent = false;
  };
  struct GpuMesh {
    gl::GLuint vao = 0, vbo = 0, ibo = 0;
    std::vector<Group> groups;
    void destroy();
  };

  gl::GLuint texture(const std::string& configuredPath);
  void upload(GpuMesh& gpu, const model::Mesh& mesh, const model::MaterialList& materials, bool dynamic);
  void updateVertices(GpuMesh& gpu, const model::Mesh& mesh) const;
  void tick();
  void tickFeet();
  void evaluate();
  void updateStatus();
  model::Vec3 riderPosition() const;  // model origin in game space, before the IK's body offset

  const level::Level& level_;
  anim::CharacterLoader loader_;
  anim::MorphConfig morphConfig_;
  anim::GenericTuning tuning_;

  // Leg IK.
  bool ik_ = true;
  anim::LegIkConfig ikConfig_;
  std::optional<anim::LegIkBones> ikBones_;
  anim::FootAdapter feet_;
  anim::FootOutput footOut_;
  model::Vec3 boardBottom_;  // middle of the board's running surface, board frame (unscaled)

  int current_ = -1;
  std::unique_ptr<anim::Character> character_;
  std::unique_ptr<anim::MorphMachine> machine_;
  anim::MorphInput input_;

  // Simulation state.
  double time_ = 0;         // seconds of animation so far
  double pending_ = 0;      // time not yet simulated (< one tick)
  int trick_ = 0;           // trick being played (0 = riding)
  int lastTrick_ = 0;       // for nextTrick()
  float trickTime_ = 0;     // seconds since the trick started
  float trickHold_ = 0;     // seconds the trick is held (to its break point)
  float rideHeight_ = 0;    // pelvis height above the snow (model units), from the board's lowest point
  float hop_ = 0;           // extra height during a trick

  // Placement on the slope (game coordinates).
  model::Mat3 frame_;
  model::Vec3 ground_;
  model::Affine board_;  // board frame -> model space of the current pose

  std::unique_ptr<model::TextureResolver> resolver_;
  std::map<std::string, gl::GLuint> textureCache_;
  gl::GLuint white_ = 0;
  GpuMesh riderGpu_, boardGpu_;
  render::Program program_;
  std::string status_;
};

}  // namespace supreme::viewer
