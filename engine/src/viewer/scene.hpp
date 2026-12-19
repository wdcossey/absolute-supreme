#pragma once
// GPU side of one loaded level for the viewer: the ground mesh (B-spline surface), its material
// blend, baked shadows and lighting, plus line overlays (objects, AI paths, fences).
#include <memory>
#include <string>

#include "core/vfs.hpp"
#include "level/level.hpp"
#include "render/math.hpp"
#include "render/shader.hpp"
#include "viewer/objects_view.hpp"

namespace supreme::viewer {

struct ViewSettings {
  bool fog = false;          // the D3D9 path of the original showed no fog, so off by default
  bool objects = true;       // object meshes
  bool markers = false;      // object marker posts, start/finish, checkpoints
  bool aiPaths = true;
  bool fences = true;
  bool wireframe = false;
  bool shadows = true;
  bool sky = true;
  float exposure = 1.0f;
};

class SkyView;

class Scene {
 public:
  // Builds all GPU resources; needs a current GL context. `detail` subdivides each height cell
  // (1 = one quad per cell; the surface is sampled from the exact B-spline either way).
  Scene(const GameFs& fs, level::Level level, int detail = 1);
  ~Scene();
  Scene(const Scene&) = delete;
  Scene& operator=(const Scene&) = delete;

  void draw(const render::Mat4& proj, const render::Mat4& view, render::Vec3 eye, const ViewSettings& settings) const;

  const level::Level& level() const { return level_; }
  // The light the scene draws its meshes with (for other views: the rider).
  ObjectsView::Lighting lighting(render::Vec3 eye, const ViewSettings& settings) const;
  // Where to start the camera: above the start point, looking downhill. Renderer coordinates.
  render::Vec3 startEye() const;
  render::Vec3 startTarget() const;
  render::Vec3 clearColor() const;
  std::string summary() const;  // one line for the title bar / log

 private:
  struct Gpu;
  level::Level level_;
  std::unique_ptr<Gpu> gpu_;
  std::unique_ptr<ObjectsView> objects_;
  std::unique_ptr<SkyView> sky_;
  int groundTextures_ = 0;
  int missingTextures_ = 0;
};

}  // namespace supreme::viewer
