#pragma once
// The level's environment cube (Level_Data Environment_Cube: a trimesh config + per-weather material
// list), drawn unlit around the camera behind everything else.
#include <memory>
#include <string>
#include <vector>

#include "core/vfs.hpp"
#include "level/settings.hpp"
#include "render/gl.hpp"
#include "render/math.hpp"
#include "render/shader.hpp"

namespace supreme::viewer {

class SkyView {
 public:
  SkyView(const GameFs& fs, const level::EnvironmentCube& cube);
  ~SkyView();
  SkyView(const SkyView&) = delete;
  SkyView& operator=(const SkyView&) = delete;

  bool loaded() const { return !groups_.empty(); }
  const std::string& error() const { return error_; }
  // `viewProj` without translation is built here from `view` and `proj`.
  void draw(const render::Mat4& proj, const render::Mat4& view) const;

 private:
  struct Group {
    gl::GLuint texture = 0;
    gl::GLsizei first = 0, count = 0;
  };
  gl::GLuint vao_ = 0, vbo_ = 0, ibo_ = 0;
  std::vector<Group> groups_;
  std::vector<gl::GLuint> textures_;
  render::Program program_;
  std::string error_;
};

}  // namespace supreme::viewer
