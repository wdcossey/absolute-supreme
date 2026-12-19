#include "viewer/sky_view.hpp"

#include <cstdint>
#include <optional>

#include "core/image.hpp"
#include "model/objects.hpp"
#include "model/texture.hpp"

namespace supreme::viewer {

using namespace supreme::gl;
using render::Mat4;

namespace {

const char* kVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;   // game frame
layout(location = 2) in vec2 aUv;
uniform mat4 uViewProj;               // rotation-only view: the cube follows the camera
out vec2 vUv;
void main() {
  vUv = aUv;
  vec4 p = uViewProj * vec4(aPos.x, -aPos.y, -aPos.z, 1.0);
  gl_Position = p.xyww;                // at the far plane
}
)";

const char* kFs = R"(#version 330 core
in vec2 vUv;
out vec4 fragColor;
uniform sampler2D uTexture;
void main() { fragColor = vec4(texture(uTexture, vUv).rgb, 1.0); }
)";

}  // namespace

SkyView::SkyView(const GameFs& fs, const level::EnvironmentCube& cube) : program_(kVs, kFs) {
  if (cube.envCubeFile.empty()) {
    error_ = "no environment cube";
    return;
  }
  // The cube is a 3ds Max scene (Z up) like the level objects, so it gets the same base rotation.
  model::ModelLoader loader = model::ModelLoader::forLevelObjects(fs);
  std::optional<model::Model> m = loader.load(cube.envCubeFile, cube.envCubeMat, 0);
  if (!m || m->mesh.positions.empty()) {
    error_ = "environment cube did not load: " + loader.lastError();
    return;
  }
  model::TextureResolver resolver(fs);
  std::vector<float> vertices;
  for (std::size_t i = 0; i < m->mesh.positions.size(); ++i) {
    const auto& p = m->mesh.positions[i];
    const auto uv = i < m->mesh.uvs.size() ? m->mesh.uvs[i] : model::Vec2{};
    vertices.insert(vertices.end(), {p.x, p.y, p.z, 0, 0, 0, uv.x, uv.y});
  }
  std::vector<std::uint32_t> indices;
  PixelStorei(UNPACK_ALIGNMENT, 1);
  for (const model::MeshGroup& g : m->mesh.groups) {
    if (g.indices.empty() || g.material < 0) continue;
    const model::MaterialDef& mat = m->materials.materials[static_cast<std::size_t>(g.material)];
    auto img = resolver.load(mat.texture);
    if (!img || img->width == 0) continue;
    GLuint tex = 0;
    GenTextures(1, &tex);
    BindTexture(TEXTURE_2D, tex);
    TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(RGBA8), img->width, img->height, 0, RGBA, UNSIGNED_BYTE, img->rgba.data());
    TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(LINEAR));
    TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(LINEAR));
    TexParameteri(TEXTURE_2D, TEXTURE_WRAP_S, static_cast<GLint>(REPEAT));  // UVs come V-flipped (-v): needs repeat
    TexParameteri(TEXTURE_2D, TEXTURE_WRAP_T, static_cast<GLint>(REPEAT));
    textures_.push_back(tex);
    groups_.push_back({tex, static_cast<GLsizei>(indices.size()), static_cast<GLsizei>(g.indices.size())});
    indices.insert(indices.end(), g.indices.begin(), g.indices.end());
  }
  if (groups_.empty()) {
    error_ = "environment cube has no textured faces";
    return;
  }
  GenVertexArrays(1, &vao_);
  GenBuffers(1, &vbo_);
  GenBuffers(1, &ibo_);
  BindVertexArray(vao_);
  BindBuffer(ARRAY_BUFFER, vbo_);
  BufferData(ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(float)), vertices.data(), STATIC_DRAW);
  VertexAttribPointer(0, 3, FLOAT, FALSE_, 8 * sizeof(float), reinterpret_cast<const void*>(0));
  EnableVertexAttribArray(0);
  VertexAttribPointer(2, 2, FLOAT, FALSE_, 8 * sizeof(float), reinterpret_cast<const void*>(6 * sizeof(float)));
  EnableVertexAttribArray(2);
  BindBuffer(ELEMENT_ARRAY_BUFFER, ibo_);
  BufferData(ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(std::uint32_t)), indices.data(), STATIC_DRAW);
  BindVertexArray(0);
}

SkyView::~SkyView() {
  if (vao_) DeleteVertexArrays(1, &vao_);
  const GLuint buffers[] = {vbo_, ibo_};
  DeleteBuffers(2, buffers);
  for (GLuint t : textures_) DeleteTextures(1, &t);
}

void SkyView::draw(const Mat4& proj, const Mat4& view) const {
  if (groups_.empty()) return;
  Mat4 rotation = view;
  rotation.m[3][0] = rotation.m[3][1] = rotation.m[3][2] = 0;  // follow the camera
  program_.use();
  program_.set("uViewProj", proj * rotation);
  program_.set("uTexture", 0);
  ActiveTexture(TEXTURE0);
  Disable(DEPTH_TEST);
  DepthMask(FALSE_);
  Disable(CULL_FACE);
  BindVertexArray(vao_);
  for (const Group& g : groups_) {
    BindTexture(TEXTURE_2D, g.texture);
    DrawElements(TRIANGLES, g.count, UNSIGNED_INT, reinterpret_cast<const void*>(static_cast<std::size_t>(g.first) * 4));
  }
  BindVertexArray(0);
  DepthMask(TRUE_);
  Enable(DEPTH_TEST);
}

}  // namespace supreme::viewer
