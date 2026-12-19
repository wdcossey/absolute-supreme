#include "viewer/objects_view.hpp"

#include <cstdint>
#include <cstdio>
#include <set>

#include "core/image.hpp"
#include "core/strings.hpp"
#include "model/objects.hpp"
#include "model/texture.hpp"

namespace supreme::viewer {

using namespace supreme::gl;
using render::Mat4;
using render::Vec3;

struct TextureLoader {
  model::TextureResolver resolver;
  explicit TextureLoader(const GameFs& fs) : resolver(fs) {}
};

namespace {

const char* kVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
uniform mat4 uViewProj;
uniform mat4 uModel;     // game model matrix, already converted to the renderer frame
out vec3 vNormal;
out vec2 vUv;
out vec3 vPos;
void main() {
  vec4 p = uModel * vec4(aPos, 1.0);
  vPos = p.xyz;
  vNormal = mat3(uModel) * aNormal;
  vUv = aUv;
  gl_Position = uViewProj * p;
}
)";

const char* kFs = R"(#version 330 core
in vec3 vNormal;
in vec2 vUv;
in vec3 vPos;
out vec4 fragColor;
uniform sampler2D uTexture;
uniform int uAlphaTest;
uniform int uTwoSided;
uniform vec3 uAmbient;
uniform vec3 uSun;
uniform vec3 uSunDir;
uniform float uExposure;
void main() {
  vec4 c = texture(uTexture, vUv);
  if (uAlphaTest != 0 && c.a < 0.5) discard;
  vec3 n = normalize(vNormal);
  if (uTwoSided != 0 && !gl_FrontFacing) n = -n;
  float ndl = max(dot(n, uSunDir), 0.0);
  fragColor = vec4(c.rgb * (uAmbient + uSun * ndl) * uExposure, c.a);
}
)";

// Game point -> renderer point is (x, -y, -z): the matrix diag(1, -1, -1).
Mat4 gameToRender() {
  Mat4 c;
  c.m[1][1] = -1;
  c.m[2][2] = -1;
  return c;
}

Mat4 placement(const level::PlacedObject& o) {
  const auto r = o.quat.matrix();  // row-major 3x3
  Mat4 m;
  const float s = o.uniformScale;
  for (int row = 0; row < 3; ++row)
    for (int col = 0; col < 3; ++col) m.m[col][row] = r[static_cast<std::size_t>(row * 3 + col)] * s;
  m.m[3][0] = o.position.x;
  m.m[3][1] = o.position.y;
  m.m[3][2] = o.position.z;
  return gameToRender() * m;
}

}  // namespace

GLuint ObjectsView::texture(const std::string& configuredPath) {
  if (configuredPath.empty() || equalsIgnoreCase(configuredPath, "not_defined")) return white_;
  const std::string key = toLowerAscii(configuredPath);
  if (auto it = textureCache_.find(key); it != textureCache_.end()) return it->second;
  GLuint id = white_;
  if (auto img = textures_->resolver.load(configuredPath); img && img->width > 0) {
    GenTextures(1, &id);
    BindTexture(TEXTURE_2D, id);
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

ObjectsView::ObjectsView(const GameFs& fs, const level::Level& level)
    : textures_(std::make_unique<TextureLoader>(fs)), program_(kVs, kFs) {
  const std::uint8_t whitePixel[4] = {255, 255, 255, 255};
  GenTextures(1, &white_);
  BindTexture(TEXTURE_2D, white_);
  PixelStorei(UNPACK_ALIGNMENT, 1);
  TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(RGBA8), 1, 1, 0, RGBA, UNSIGNED_BYTE, whitePixel);
  TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(NEAREST));
  TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(NEAREST));

  const model::ObjectClasses classes = model::ObjectClasses::load(fs, toLowerAscii(level.ref.weather));
  model::ModelLoader loader = model::ModelLoader::forLevelObjects(fs);

  // Group the placed objects by type so each mesh is uploaded once.
  std::map<std::string, std::vector<const level::PlacedObject*>> byType;
  for (const level::PlacedObject& o : level.objects.objects) byType[toLowerAscii(o.type)].push_back(&o);

  for (const auto& [lowerType, objects] : byType) {
    std::vector<model::ObjectPart> parts = loader.loadObject(classes, objects.front()->type);
    // Start positions, points, cameras and fence splines use the level editor's marker meshes
    // (data/general/objects/editor_*), which a race never shows; the line overlays mark them.
    const bool loadedAny = !parts.empty();
    std::erase_if(parts, [](const model::ObjectPart& p) {
      return toLowerAscii(p.meshClass.trimeshFile).find("/objects/editor_") != std::string::npos;
    });
    if (loadedAny && parts.empty()) {
      ++typesEditorOnly_;
      continue;
    }
    if (parts.empty()) {
      ++typesMissing_;
      continue;
    }
    Type type;
    for (const model::ObjectPart& part : parts) {
      const model::Mesh& mesh = part.model.mesh;
      if (mesh.positions.empty()) continue;
      std::vector<float> vertices;
      vertices.reserve(mesh.positions.size() * 8);
      for (std::size_t i = 0; i < mesh.positions.size(); ++i) {
        const auto& p = mesh.positions[i];
        const auto n = i < mesh.normals.size() ? mesh.normals[i] : model::Vec3{0, -1, 0};
        const auto uv = i < mesh.uvs.size() ? mesh.uvs[i] : model::Vec2{};
        vertices.insert(vertices.end(), {p.x, p.y, p.z, n.x, n.y, n.z, uv.x, uv.y});
      }
      std::vector<std::uint32_t> indices;
      Part gpuPart;
      for (const model::MeshGroup& g : mesh.groups) {
        if (g.indices.empty()) continue;
        Group group;
        group.first = static_cast<GLsizei>(indices.size());
        group.count = static_cast<GLsizei>(g.indices.size());
        indices.insert(indices.end(), g.indices.begin(), g.indices.end());
        group.twoSided = part.meshClass.twoSided;
        group.transparent = part.meshClass.transparent;
        if (g.material >= 0 && static_cast<std::size_t>(g.material) < part.model.materials.size()) {
          const model::MaterialDef& mat = part.model.materials.materials[static_cast<std::size_t>(g.material)];
          group.texture = texture(mat.type == model::MaterialType::Additive ? mat.additiveTexture : mat.texture);
          group.transparent = group.transparent || mat.type == model::MaterialType::Transparent;
          group.additive = mat.type == model::MaterialType::Additive;
          group.alphaTest = mat.alphaTest;
        } else {
          group.texture = white_;
        }
        // Textures with real alpha on opaque materials are cut-outs (tree branches, railings).
        if (!group.transparent && !group.additive) group.alphaTest = true;
        gpuPart.groups.push_back(group);
      }
      if (gpuPart.groups.empty()) continue;
      GenVertexArrays(1, &gpuPart.vao);
      GenBuffers(1, &gpuPart.vbo);
      GenBuffers(1, &gpuPart.ibo);
      BindVertexArray(gpuPart.vao);
      BindBuffer(ARRAY_BUFFER, gpuPart.vbo);
      BufferData(ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(float)), vertices.data(), STATIC_DRAW);
      VertexAttribPointer(0, 3, FLOAT, FALSE_, 8 * sizeof(float), reinterpret_cast<const void*>(0));
      EnableVertexAttribArray(0);
      VertexAttribPointer(1, 3, FLOAT, FALSE_, 8 * sizeof(float), reinterpret_cast<const void*>(3 * sizeof(float)));
      EnableVertexAttribArray(1);
      VertexAttribPointer(2, 2, FLOAT, FALSE_, 8 * sizeof(float), reinterpret_cast<const void*>(6 * sizeof(float)));
      EnableVertexAttribArray(2);
      BindBuffer(ELEMENT_ARRAY_BUFFER, gpuPart.ibo);
      BufferData(ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(std::uint32_t)), indices.data(), STATIC_DRAW);
      BindVertexArray(0);
      type.parts.push_back(std::move(gpuPart));
    }
    if (type.parts.empty()) {
      ++typesMissing_;
      continue;
    }
    for (const level::PlacedObject* o : objects) type.instances.push_back(placement(*o));
    instances_ += static_cast<int>(objects.size());
    ++typesLoaded_;
    types_.push_back(std::move(type));
  }
}

ObjectsView::~ObjectsView() {
  for (const Type& t : types_)
    for (const Part& p : t.parts) {
      DeleteVertexArrays(1, &p.vao);
      const GLuint buffers[] = {p.vbo, p.ibo};
      DeleteBuffers(2, buffers);
    }
  std::set<GLuint> textures;
  for (const auto& [k, id] : textureCache_) textures.insert(id);
  textures.insert(white_);
  for (GLuint id : textures) DeleteTextures(1, &id);
}

void ObjectsView::draw(const Mat4& viewProj, const Lighting& light) const {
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
  // Two passes: opaque (and cut-out) first, then blended groups without depth writes.
  for (int pass = 0; pass < 2; ++pass) {
    if (pass == 1) {
      Enable(BLEND);
      DepthMask(FALSE_);
    }
    for (const Type& t : types_) {
      for (const Part& p : t.parts) {
        BindVertexArray(p.vao);
        for (const Group& g : p.groups) {
          const bool blended = g.transparent || g.additive;
          if (blended != (pass == 1)) continue;
          if (pass == 1) BlendFunc(SRC_ALPHA, g.additive ? ONE : ONE_MINUS_SRC_ALPHA);
          BindTexture(TEXTURE_2D, g.texture);
          program_.set("uAlphaTest", g.alphaTest ? 1 : 0);
          program_.set("uTwoSided", g.twoSided ? 1 : 0);
          for (const Mat4& m : t.instances) {
            program_.set("uModel", m);
            DrawElements(TRIANGLES, g.count, UNSIGNED_INT, reinterpret_cast<const void*>(static_cast<std::size_t>(g.first) * 4));
          }
        }
      }
    }
  }
  DepthMask(TRUE_);
  Disable(BLEND);
  BindVertexArray(0);
}

}  // namespace supreme::viewer
