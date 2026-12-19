#include "render/shader.hpp"

#include <vector>

namespace supreme::render {

namespace {

gl::GLuint compile(gl::GLenum type, const char* source) {
  const gl::GLuint shader = gl::CreateShader(type);
  gl::ShaderSource(shader, 1, &source, nullptr);
  gl::CompileShader(shader);
  gl::GLint ok = 0;
  gl::GetShaderiv(shader, gl::COMPILE_STATUS, &ok);
  if (!ok) {
    gl::GLint length = 0;
    gl::GetShaderiv(shader, gl::INFO_LOG_LENGTH, &length);
    std::vector<char> log(static_cast<std::size_t>(length > 1 ? length : 1));
    gl::GetShaderInfoLog(shader, length, nullptr, log.data());
    gl::DeleteShader(shader);
    throw ShaderError(std::string(type == gl::VERTEX_SHADER ? "vertex" : "fragment") + " shader: " + log.data());
  }
  return shader;
}

}  // namespace

Program::Program(const char* vertexSource, const char* fragmentSource) {
  const gl::GLuint vs = compile(gl::VERTEX_SHADER, vertexSource);
  gl::GLuint fs = 0;
  try {
    fs = compile(gl::FRAGMENT_SHADER, fragmentSource);
  } catch (...) {
    gl::DeleteShader(vs);
    throw;
  }
  id_ = gl::CreateProgram();
  gl::AttachShader(id_, vs);
  gl::AttachShader(id_, fs);
  gl::LinkProgram(id_);
  gl::DeleteShader(vs);
  gl::DeleteShader(fs);
  gl::GLint ok = 0;
  gl::GetProgramiv(id_, gl::LINK_STATUS, &ok);
  if (!ok) {
    gl::GLint length = 0;
    gl::GetProgramiv(id_, gl::INFO_LOG_LENGTH, &length);
    std::vector<char> log(static_cast<std::size_t>(length > 1 ? length : 1));
    gl::GetProgramInfoLog(id_, length, nullptr, log.data());
    gl::DeleteProgram(id_);
    id_ = 0;
    throw ShaderError(std::string("link: ") + log.data());
  }
}

Program::~Program() {
  if (id_) gl::DeleteProgram(id_);
}

Program& Program::operator=(Program&& other) noexcept {
  if (this != &other) {
    if (id_) gl::DeleteProgram(id_);
    id_ = other.id_;
    other.id_ = 0;
  }
  return *this;
}

}  // namespace supreme::render
