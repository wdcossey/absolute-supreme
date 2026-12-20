#pragma once
// An animated rider standing at the course start: the rider's skinned mesh (CPU skinning every frame)
// and board, driven by the morph state machine with simple explicit inputs (riding with a slowly
// oscillating carve; tricks on request, with a hop so the grab happens in the air). The leg IK
// (anim/leg_ik.hpp) adapts the feet to the terrain and the snow under the rider; it can be switched off.
//
// With a replay set (setReplay), the rider instead plays the recording: position, rotation, the
// recorded animation blend and leg IK amounts, interpolated between the 100 Hz frames like the game's
// Ghost_Player (replay/replay.hpp).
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
#include "replay/replay.hpp"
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

  // ---- replay playback ----
  // Plays a replay (nullptr: back to the rider at the start); the label names it in the status line.
  // Starts at the beginning, unpaused, at normal speed.
  void setReplay(std::shared_ptr<const replay::Replay> replay, std::string label = {});
  bool replaying() const { return replay_ != nullptr; }
  void seekReplay(double seconds);  // playback position in seconds from the first frame
  void stepReplay(int ticks);       // move by whole ticks (frames)
  double replaySeconds() const { return replayTick_ * replay::kTickSeconds; }
  void setReplayPaused(bool paused);
  bool replayPaused() const { return replayPaused_; }
  void setReplaySpeed(float speed);  // 1 = real time
  float replaySpeed() const { return replaySpeed_; }
  // The rider's model frame in game space (position = pelvis), for a chase camera.
  model::Affine placement() const;

  // ---- driven by the physics (--ride) ----
  // While driven, advance() does nothing: each 100 Hz tick comes from driveTick with the animation
  // request and the body's pose and velocity (game space), and the pose is evaluated at once.
  void setDriven(bool on);
  bool driven() const { return driven_; }
  void driveTick(const anim::MorphInput& input, const model::Mat3& rotation, const model::Vec3& position,
                 const model::Vec3& velocity);
  // The board frame in the body for the current pose (unit axes, metres): what the physics reads.
  void boardInBody(model::Mat3& rotation, model::Vec3& position) const;
  const anim::Character* character() const { return character_.get(); }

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
  void evaluateReplay();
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

  // Driven by the physics.
  bool driven_ = false;
  model::Vec3 drivenPosition_, drivenVelocity_;

  // Replay playback.
  std::shared_ptr<const replay::Replay> replay_;
  std::string replayLabel_;
  double replayTick_ = 0;  // playback position in ticks (the game's float frame position)
  float replaySpeed_ = 1.0f;
  bool replayPaused_ = false;
  model::Affine replayPlacement_;  // model -> game for the current replay sample

  std::unique_ptr<model::TextureResolver> resolver_;
  std::map<std::string, gl::GLuint> textureCache_;
  gl::GLuint white_ = 0;
  GpuMesh riderGpu_, boardGpu_;
  render::Program program_;
  std::string status_;
};

}  // namespace supreme::viewer
