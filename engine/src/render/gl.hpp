#pragma once
// A minimal OpenGL 3.3 core loader: only the functions the engine uses, resolved at runtime through a
// caller-supplied lookup (SDL_GL_GetProcAddress in the viewer). Keeps the engine free of a generated
// loader and of platform GL headers.
#include <cstddef>
#include <cstdint>

#if defined(_WIN32) && !defined(_WIN64)
#define SUPREME_GLAPI __stdcall
#else
#define SUPREME_GLAPI
#endif

namespace supreme::gl {

using GLenum = unsigned int;
using GLuint = unsigned int;
using GLint = int;
using GLsizei = int;
using GLfloat = float;
using GLboolean = unsigned char;
using GLbitfield = unsigned int;
using GLchar = char;
using GLubyte = unsigned char;
using GLsizeiptr = std::ptrdiff_t;
using GLintptr = std::ptrdiff_t;

// Constants (values from the OpenGL registry).
inline constexpr GLenum NO_ERROR_ = 0;
inline constexpr GLenum FALSE_ = 0, TRUE_ = 1;
inline constexpr GLbitfield COLOR_BUFFER_BIT = 0x00004000, DEPTH_BUFFER_BIT = 0x00000100;
inline constexpr GLenum POINTS = 0x0000, LINES = 0x0001, LINE_STRIP = 0x0003, TRIANGLES = 0x0004, TRIANGLE_STRIP = 0x0005;
inline constexpr GLenum DEPTH_TEST = 0x0B71, CULL_FACE = 0x0B44, BLEND = 0x0BE2, PROGRAM_POINT_SIZE = 0x8642;
inline constexpr GLenum LESS = 0x0201, LEQUAL = 0x0203;
inline constexpr GLenum BACK = 0x0405, FRONT_AND_BACK = 0x0408, CW = 0x0900, CCW = 0x0901;
inline constexpr GLenum LINE = 0x1B01, FILL = 0x1B02;
inline constexpr GLenum SRC_ALPHA = 0x0302, ONE_MINUS_SRC_ALPHA = 0x0303, ONE = 1;
inline constexpr GLenum BYTE = 0x1400, UNSIGNED_BYTE = 0x1401, SHORT = 0x1402, UNSIGNED_SHORT = 0x1403, INT = 0x1404,
                        UNSIGNED_INT = 0x1405, FLOAT = 0x1406;
inline constexpr GLenum ARRAY_BUFFER = 0x8892, ELEMENT_ARRAY_BUFFER = 0x8893, STATIC_DRAW = 0x88E4, DYNAMIC_DRAW = 0x88E8;
inline constexpr GLenum VERTEX_SHADER = 0x8B31, FRAGMENT_SHADER = 0x8B30, COMPILE_STATUS = 0x8B81, LINK_STATUS = 0x8B82,
                        INFO_LOG_LENGTH = 0x8B84;
inline constexpr GLenum TEXTURE_2D = 0x0DE1, TEXTURE_2D_ARRAY = 0x8C1A, TEXTURE0 = 0x84C0;
inline constexpr GLenum TEXTURE_MIN_FILTER = 0x2801, TEXTURE_MAG_FILTER = 0x2800, TEXTURE_WRAP_S = 0x2802,
                        TEXTURE_WRAP_T = 0x2803, TEXTURE_MAX_ANISOTROPY = 0x84FE;
inline constexpr GLenum NEAREST = 0x2600, LINEAR = 0x2601, LINEAR_MIPMAP_LINEAR = 0x2703, REPEAT = 0x2901,
                        CLAMP_TO_EDGE = 0x812F;
inline constexpr GLenum RED = 0x1903, RG = 0x8227, RGB = 0x1907, RGBA = 0x1908, R8 = 0x8229, R32F = 0x822E, RGBA8 = 0x8058,
                        SRGB8_ALPHA8 = 0x8C43;
inline constexpr GLenum UNPACK_ALIGNMENT = 0x0CF5, PACK_ALIGNMENT = 0x0D05;
inline constexpr GLenum VENDOR = 0x1F00, RENDERER = 0x1F01, VERSION = 0x1F02;

// name, return type, parameter list
#define SUPREME_GL_FUNCTIONS(X)                                                                         \
  X(GetString, const GLubyte*, (GLenum))                                                               \
  X(GetError, GLenum, ())                                                                              \
  X(Viewport, void, (GLint, GLint, GLsizei, GLsizei))                                                  \
  X(ClearColor, void, (GLfloat, GLfloat, GLfloat, GLfloat))                                            \
  X(Clear, void, (GLbitfield))                                                                         \
  X(Enable, void, (GLenum))                                                                            \
  X(Disable, void, (GLenum))                                                                           \
  X(DepthFunc, void, (GLenum))                                                                         \
  X(DepthMask, void, (GLboolean))                                                                      \
  X(CullFace, void, (GLenum))                                                                          \
  X(FrontFace, void, (GLenum))                                                                         \
  X(BlendFunc, void, (GLenum, GLenum))                                                                 \
  X(PolygonMode, void, (GLenum, GLenum))                                                               \
  X(LineWidth, void, (GLfloat))                                                                        \
  X(PixelStorei, void, (GLenum, GLint))                                                                \
  X(GenVertexArrays, void, (GLsizei, GLuint*))                                                         \
  X(BindVertexArray, void, (GLuint))                                                                   \
  X(DeleteVertexArrays, void, (GLsizei, const GLuint*))                                                \
  X(GenBuffers, void, (GLsizei, GLuint*))                                                              \
  X(BindBuffer, void, (GLenum, GLuint))                                                                \
  X(BufferData, void, (GLenum, GLsizeiptr, const void*, GLenum))                                       \
  X(BufferSubData, void, (GLenum, GLintptr, GLsizeiptr, const void*))                                  \
  X(DeleteBuffers, void, (GLsizei, const GLuint*))                                                     \
  X(VertexAttribPointer, void, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*))               \
  X(VertexAttribIPointer, void, (GLuint, GLint, GLenum, GLsizei, const void*))                         \
  X(EnableVertexAttribArray, void, (GLuint))                                                           \
  X(CreateShader, GLuint, (GLenum))                                                                    \
  X(ShaderSource, void, (GLuint, GLsizei, const GLchar* const*, const GLint*))                         \
  X(CompileShader, void, (GLuint))                                                                     \
  X(GetShaderiv, void, (GLuint, GLenum, GLint*))                                                       \
  X(GetShaderInfoLog, void, (GLuint, GLsizei, GLsizei*, GLchar*))                                      \
  X(DeleteShader, void, (GLuint))                                                                      \
  X(CreateProgram, GLuint, ())                                                                         \
  X(AttachShader, void, (GLuint, GLuint))                                                              \
  X(LinkProgram, void, (GLuint))                                                                       \
  X(GetProgramiv, void, (GLuint, GLenum, GLint*))                                                      \
  X(GetProgramInfoLog, void, (GLuint, GLsizei, GLsizei*, GLchar*))                                     \
  X(DeleteProgram, void, (GLuint))                                                                     \
  X(UseProgram, void, (GLuint))                                                                        \
  X(GetUniformLocation, GLint, (GLuint, const GLchar*))                                                \
  X(Uniform1i, void, (GLint, GLint))                                                                   \
  X(Uniform1f, void, (GLint, GLfloat))                                                                 \
  X(Uniform2f, void, (GLint, GLfloat, GLfloat))                                                        \
  X(Uniform3f, void, (GLint, GLfloat, GLfloat, GLfloat))                                               \
  X(Uniform4f, void, (GLint, GLfloat, GLfloat, GLfloat, GLfloat))                                      \
  X(Uniform1fv, void, (GLint, GLsizei, const GLfloat*))                                                \
  X(Uniform4fv, void, (GLint, GLsizei, const GLfloat*))                                                \
  X(UniformMatrix4fv, void, (GLint, GLsizei, GLboolean, const GLfloat*))                               \
  X(GenTextures, void, (GLsizei, GLuint*))                                                             \
  X(BindTexture, void, (GLenum, GLuint))                                                               \
  X(ActiveTexture, void, (GLenum))                                                                     \
  X(TexImage2D, void, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*))    \
  X(TexImage3D, void, (GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)) \
  X(TexSubImage3D, void, (GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void*)) \
  X(TexParameteri, void, (GLenum, GLenum, GLint))                                                      \
  X(TexParameterf, void, (GLenum, GLenum, GLfloat))                                                    \
  X(GenerateMipmap, void, (GLenum))                                                                    \
  X(DeleteTextures, void, (GLsizei, const GLuint*))                                                    \
  X(DrawArrays, void, (GLenum, GLint, GLsizei))                                                        \
  X(DrawElements, void, (GLenum, GLsizei, GLenum, const void*))                                        \
  X(ReadPixels, void, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*))

#define SUPREME_GL_DECLARE(name, ret, params) \
  using PFN_##name = ret(SUPREME_GLAPI*) params;  \
  extern PFN_##name name;
SUPREME_GL_FUNCTIONS(SUPREME_GL_DECLARE)
#undef SUPREME_GL_DECLARE

using ProcLookup = void* (*)(const char* name);

// Resolves every function; returns the name of the first missing one, or nullptr on success.
const char* load(ProcLookup lookup);

}  // namespace supreme::gl
