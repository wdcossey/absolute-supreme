#include "viewer/objects_view.hpp"

#include <cstdint>
#include <cstdio>
#include <set>

#include "core/image.hpp"
#include "core/strings.hpp"
#include "model/fence.hpp"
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
  const std::map<int, std::string> bannerTextures = classes.animatedMeshTextures();

  for (const auto& [lowerType, objects] : byType) {
    const std::string& typeName = objects.front()->type;
    const model::DrawKind kind = model::drawKind(classes, typeName);
    if (kind == model::DrawKind::EditorOnly) {
      // Start positions, cameras, fixplane points and the race's trigger points (Start_Point,
      // Check_Point_N, Finish_Point) have no mesh a race shows; the line overlays mark them, and the
      // banners over the gates are Banner_Wide objects.
      ++typesEditorOnly_;
      continue;
    }
    if (kind == model::DrawKind::Animated) {
      // Banners: a morphing mesh with a texture per placed object (model/morph_mesh.hpp).
      addAnimatedType(loader.loadAnimatedObject(classes, typeName), objects, bannerTextures);
      continue;
    }
    std::vector<model::ObjectPart> parts;
    if (kind == model::DrawKind::Mesh) {
      parts = loader.loadObject(classes, typeName);
      for (model::ObjectPart& p : loader.loadFlatObject(classes, typeName)) parts.push_back(std::move(p));
    }
    std::erase_if(parts, [](const model::ObjectPart& p) { return model::isEditorMesh(p.meshClass); });
    Type type;
    for (const model::ObjectPart& part : parts) {
      Part gpuPart = upload(part.model.mesh, part.model.materials, part.meshClass.twoSided,
                            part.meshClass.transparent, 0);
      if (!gpuPart.groups.empty()) type.parts.push_back(std::move(gpuPart));
    }
    if (type.parts.empty()) {
      ++typesMissing_;
      missingTypes_.push_back(typeName);
      continue;
    }
    for (const level::PlacedObject* o : objects) type.instances.push_back(placement(*o));
    instances_ += static_cast<int>(objects.size());
    ++typesLoaded_;
    types_.push_back(std::move(type));
  }
  addFences(level, classes, loader);
}

void ObjectsView::addFences(const level::Level& level, const model::ObjectClasses& classes, model::ModelLoader& loader) {
  // Fences (model/fence.hpp): every piece bent onto the spline and the ground, one mesh per Fence_Mesh
  // idx for the whole level, drawn in world coordinates.
  const std::map<int, model::FenceMeshClass> fenceClasses = model::fenceMeshClasses(classes);
  std::map<int, std::optional<model::Model>> models;
  std::map<int, model::FenceMeshInfo> infos;
  auto modelFor = [&](int idx) -> const model::Model* {
    auto it = models.find(idx);
    if (it == models.end()) {
      std::optional<model::Model> m;
      if (auto c = fenceClasses.find(idx); c != fenceClasses.end())
        m = loader.load(c->second.mesh.trimeshFile, c->second.mesh.materialFile);
      if (m && m->mesh.positions.empty()) m.reset();
      it = models.emplace(idx, std::move(m)).first;
      if (it->second)
        infos[idx] = {it->second->mesh.boundsMin.x, it->second->mesh.boundsMax.x, fenceClasses.at(idx).splineLengthOffset};
    }
    return it->second ? &*it->second : nullptr;
  };
  // An idx with no mesh falls back to the lowest idx that loads (FUN_1001d2b0).
  auto resolve = [&](int idx) -> int {
    if (modelFor(idx)) return idx;
    for (const auto& [other, c] : fenceClasses)
      if (modelFor(other)) return other;
    return -1;
  };
  std::map<int, model::Mesh> merged;
  std::uint32_t rng = 1;
  for (const level::Fence& f : level.objects.fences) {
    if (f.safetySpline) continue;
    model::FenceSpec spec;
    for (const level::Vec3& p : f.controlPoints) spec.controlPoints.push_back({p.x, 0.0f, p.z});
    spec.scale = {f.width, f.height, f.depth};
    spec.randomScale = {f.widthRandomMultiplier, f.heightRandomMultiplier, f.depthRandomMultiplier};
    spec.offset = {f.locationOffset.x, f.locationOffset.y, f.locationOffset.z};
    spec.meshes = model::parseFenceIdxList(f.trimeshIdxList);
    std::map<int, int> resolved;
    const auto pieces = model::layoutFence(
        spec,
        [&](int idx) -> const model::FenceMeshInfo* {
          const int r = resolve(idx);
          if (r < 0) return nullptr;
          resolved[idx] = r;
          return &infos.at(r);
        },
        rng);
    for (const model::FencePiece& piece : pieces) {
      const int r = resolved.at(piece.idx);
      model::appendMesh(merged[r], model::bendFencePiece(models.at(r)->mesh, piece, spec, [&](float x, float z) {
                          return static_cast<float>(level.terrain.sample(x, z));
                        }));
      ++fencePieces_;
    }
    if (!pieces.empty()) ++fences_;
  }
  for (const auto& [idx, mesh] : merged) {
    const model::FenceMeshClass& c = fenceClasses.at(idx);
    Type type;
    Part gpuPart = upload(mesh, models.at(idx)->materials, c.mesh.twoSided, c.mesh.transparent, 0);
    if (gpuPart.groups.empty()) continue;
    type.parts.push_back(std::move(gpuPart));
    type.instances.push_back(gameToRender());
    types_.push_back(std::move(type));
  }
}

void ObjectsView::addAnimatedType(const std::vector<model::AnimatedPart>& parts,
                                  const std::vector<const level::PlacedObject*>& objects,
                                  const std::map<int, std::string>& textures) {
  // One drawable per texture id: each placed banner shows Animated_Mesh_Texture[animated_mesh_texture_id].
  std::map<int, std::vector<const level::PlacedObject*>> byTexture;
  for (const level::PlacedObject* o : objects)
    byTexture[o->config ? o->config->integer("animated_mesh_texture_id", 0) : 0].push_back(o);
  bool any = false;
  for (const auto& [id, group] : byTexture) {
    Type type;
    for (const model::AnimatedPart& part : parts) {
      // An id without a table entry: the game binds no texture [I: we keep the morph file's own].
      GLuint tex = 0;
      if (auto it = textures.find(id); it != textures.end()) tex = texture(it->second);
      Part gpuPart = upload(part.mesh, part.morph.materials, true, false, tex);
      if (!gpuPart.groups.empty()) type.parts.push_back(std::move(gpuPart));
    }
    if (type.parts.empty()) continue;
    for (const level::PlacedObject* o : group) type.instances.push_back(placement(*o));
    instances_ += static_cast<int>(group.size());
    types_.push_back(std::move(type));
    any = true;
  }
  if (any) {
    ++typesLoaded_;
  } else {
    ++typesMissing_;
    missingTypes_.push_back(objects.front()->type);
  }
}

ObjectsView::Part ObjectsView::upload(const model::Mesh& mesh, const model::MaterialList& materials, bool twoSided,
                                      bool transparent, GLuint textureOverride) {
  Part gpuPart;
  if (mesh.positions.empty()) return gpuPart;
  std::vector<float> vertices;
  vertices.reserve(mesh.positions.size() * 8);
  for (std::size_t i = 0; i < mesh.positions.size(); ++i) {
    const auto& p = mesh.positions[i];
    const auto n = i < mesh.normals.size() ? mesh.normals[i] : model::Vec3{0, -1, 0};
    const auto uv = i < mesh.uvs.size() ? mesh.uvs[i] : model::Vec2{};
    vertices.insert(vertices.end(), {p.x, p.y, p.z, n.x, n.y, n.z, uv.x, uv.y});
  }
  std::vector<std::uint32_t> indices;
  for (const model::MeshGroup& g : mesh.groups) {
    if (g.indices.empty()) continue;
    Group group;
    group.first = static_cast<GLsizei>(indices.size());
    group.count = static_cast<GLsizei>(g.indices.size());
    indices.insert(indices.end(), g.indices.begin(), g.indices.end());
    group.twoSided = twoSided;
    group.transparent = transparent;
    if (g.material >= 0 && static_cast<std::size_t>(g.material) < materials.size()) {
      const model::MaterialDef& mat = materials.materials[static_cast<std::size_t>(g.material)];
      group.texture = texture(mat.type == model::MaterialType::Additive ? mat.additiveTexture : mat.texture);
      group.transparent = group.transparent || mat.type == model::MaterialType::Transparent;
      group.additive = mat.type == model::MaterialType::Additive;
      group.alphaTest = mat.alphaTest;
    } else {
      group.texture = white_;
    }
    if (textureOverride != 0) group.texture = textureOverride;
    // Textures with real alpha on opaque materials are cut-outs (tree branches, railings).
    if (!group.transparent && !group.additive) group.alphaTest = true;
    gpuPart.groups.push_back(group);
  }
  if (gpuPart.groups.empty()) return gpuPart;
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
  return gpuPart;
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
