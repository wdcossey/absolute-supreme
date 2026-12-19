#pragma once
// GLSL program helper (OpenGL 3.3 core). Needs a current context and gl::load() done.
#include <stdexcept>
#include <string>

#include "render/gl.hpp"
#include "render/math.hpp"

namespace supreme::render {

struct ShaderError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

class Program {
 public:
  Program() = default;
  // Compiles and links; throws ShaderError with the driver's log.
  Program(const char* vertexSource, const char* fragmentSource);
  ~Program();
  Program(Program&& other) noexcept : id_(other.id_) { other.id_ = 0; }
  Program& operator=(Program&& other) noexcept;
  Program(const Program&) = delete;
  Program& operator=(const Program&) = delete;

  void use() const { gl::UseProgram(id_); }
  gl::GLuint id() const { return id_; }
  gl::GLint uniform(const char* name) const { return gl::GetUniformLocation(id_, name); }

  void set(const char* name, int v) const { gl::Uniform1i(uniform(name), v); }
  void set(const char* name, float v) const { gl::Uniform1f(uniform(name), v); }
  void set(const char* name, Vec3 v) const { gl::Uniform3f(uniform(name), v.x, v.y, v.z); }
  void set(const char* name, const Mat4& m) const { gl::UniformMatrix4fv(uniform(name), 1, gl::FALSE_, m.data()); }

 private:
  gl::GLuint id_ = 0;
};

}  // namespace supreme::render
