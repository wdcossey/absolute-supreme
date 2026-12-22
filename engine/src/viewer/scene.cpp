#include "viewer/scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "core/strings.hpp"
#include "render/gl.hpp"
#include "viewer/ground_textures.hpp"
#include "viewer/objects_view.hpp"
#include "viewer/sky_view.hpp"

namespace supreme::viewer {

using namespace supreme::gl;
using render::Mat4;
using render::Vec3;

namespace {

// Light values in Level_Data are not used as-is by the original (ambient 1.4 and sun 5.4 would blow
// out everything); these scales are a first approximation, tuned by eye. See issue #14.
constexpr float kAmbientScale = 0.55f;
constexpr float kSunScale = 0.14f;

const char* kTerrainVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;     // renderer frame (x, -y, -z of the game)
layout(location = 1) in vec3 aNormal;
uniform mat4 uViewProj;
out vec3 vPos;
out vec3 vNormal;
out vec2 vGame;                         // game x, z
void main() {
  vPos = aPos;
  vNormal = aNormal;
  vGame = vec2(aPos.x, -aPos.z);
  gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

const char* kTerrainFs = R"(#version 330 core
in vec3 vPos;
in vec3 vNormal;
in vec2 vGame;
out vec4 fragColor;
uniform sampler2DArray uGround;
uniform sampler2D uMatMap;     // r = weight of m0, g = m0, b = m1 (per material texel)
uniform sampler2D uShadow;     // baked shadow depth, 1 byte per 2x2 world units
uniform int uHasMatMap;
uniform vec2 uMatTexelsPerUnit;
uniform float uTexU[16];
uniform float uTexV[16];
uniform float uVoid[16];
uniform int uShadows;
uniform vec3 uAmbient;
uniform vec3 uSunColor;
uniform vec3 uSunDir;          // towards the sun, renderer frame, normalised
uniform vec3 uShadowColor;
uniform float uExposure;
uniform int uFog;
uniform vec3 uFogColor;
uniform float uFogStart;
uniform float uFogEnd;
uniform vec3 uEye;

vec3 materialColor(int m, vec2 game) {
  vec3 c = texture(uGround, vec3(game.x * uTexU[m], game.y * uTexV[m], float(m))).rgb;
  return c;  // the Void material has its own texture (Snow00); drawn like any other
}

vec3 texelColor(ivec2 t, vec2 game) {
  ivec2 size = textureSize(uMatMap, 0);
  vec4 s = texelFetch(uMatMap, clamp(t, ivec2(0), size - 1), 0);
  int m0 = int(s.g * 255.0 + 0.5);
  int m1 = int(s.b * 255.0 + 0.5);
  return mix(materialColor(m1, game), materialColor(m0, game), s.r);
}

// The game's lookup is light = 1 - (sum of the 2x2 texels from round(world * 0.5)) / 1024, 0 outside
// the map. It evaluated that per ground vertex, so its shadows were interpolated; per pixel the exact
// lookup shows hard 2-unit steps. This is the same 2x2 average, but bilinear in the position: the
// sampler (LINEAR) does the 4 taps, centred where the game's 2x2 box is centred.
float shadowLight(vec2 game) {
  vec2 size = vec2(textureSize(uShadow, 0));
  vec2 t = game * 0.5 + 0.5;  // texel index space; the game's box spans [round(p), round(p) + 1]
  if (t.x < 0.0 || t.y < 0.0 || t.x > size.x - 1.0 || t.y > size.y - 1.0) return 0.0;
  float average = texture(uShadow, (t + 0.5) / size).r;
  return 1.0 - average * 4.0 * 255.0 / 1024.0;
}

void main() {
  vec3 base = vec3(0.85);
  if (uHasMatMap != 0) {
    vec2 p = vGame * uMatTexelsPerUnit - 0.5;
    ivec2 i = ivec2(floor(p));
    vec2 f = fract(p);
    base = mix(mix(texelColor(i, vGame), texelColor(i + ivec2(1, 0), vGame), f.x),
               mix(texelColor(i + ivec2(0, 1), vGame), texelColor(i + ivec2(1, 1), vGame), f.x), f.y);
  }
  vec3 n = normalize(vNormal);
  float ndl = max(dot(n, uSunDir), 0.0);
  float lit = uShadows != 0 ? shadowLight(vGame) : 1.0;
  vec3 light = uAmbient + mix(uShadowColor, uSunColor * ndl, lit);
  vec3 color = base * light * uExposure;
  if (uFog != 0) {
    float f = clamp((distance(vPos, uEye) - uFogStart) / max(uFogEnd - uFogStart, 1.0), 0.0, 1.0);
    color = mix(color, uFogColor, f);
  }
  fragColor = vec4(color, 1.0);
}
)";

const char* kLineVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aColor;
uniform mat4 uViewProj;
out vec3 vColor;
void main() {
  vColor = aColor;
  gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

const char* kLineFs = R"(#version 330 core
in vec3 vColor;
out vec4 fragColor;
void main() { fragColor = vec4(vColor, 1.0); }
)";

struct LineVertex {
  Vec3 pos;
  Vec3 color;
};

Vec3 toRender(level::Vec3 v) { return render::fromGame(v.x, v.y, v.z); }

Vec3 markerColor(const std::string& type) {
  const std::string t = toLowerAscii(type);
  if (t.find("start_point") != std::string::npos) return {0.1f, 0.9f, 0.2f};
  if (t.find("finish") != std::string::npos) return {0.95f, 0.1f, 0.1f};
  if (t.find("check_point") != std::string::npos) return {0.2f, 0.4f, 1.0f};
  if (t.find("player_start") != std::string::npos) return {0.1f, 0.9f, 0.9f};
  if (t.find("camera") != std::string::npos) return {0.9f, 0.2f, 0.9f};
  if (t.find("tree") != std::string::npos || t.find("kuusi") != std::string::npos) return {0.1f, 0.45f, 0.15f};
  if (t.find("light") != std::string::npos || t.find("lamp") != std::string::npos || t.find("tolppa") != std::string::npos)
    return {1.0f, 0.85f, 0.2f};
  return {0.85f, 0.55f, 0.25f};
}

void uploadLines(GLuint vao, GLuint vbo, const std::vector<LineVertex>& lines) {
  BindVertexArray(vao);
  BindBuffer(ARRAY_BUFFER, vbo);
  BufferData(ARRAY_BUFFER, static_cast<GLsizeiptr>(lines.size() * sizeof(LineVertex)), lines.data(), STATIC_DRAW);
  VertexAttribPointer(0, 3, FLOAT, FALSE_, sizeof(LineVertex), reinterpret_cast<const void*>(0));
  EnableVertexAttribArray(0);
  VertexAttribPointer(1, 3, FLOAT, FALSE_, sizeof(LineVertex), reinterpret_cast<const void*>(sizeof(Vec3)));
  EnableVertexAttribArray(1);
  BindVertexArray(0);
}

}  // namespace

struct Scene::Gpu {
  render::Program terrain;
  render::Program lines;
  GLuint terrainVao = 0, terrainVbo = 0, terrainIbo = 0;
  GLsizei terrainIndices = 0;
  GLuint groundArray = 0, matMap = 0, shadow = 0;
  bool hasMatMap = false;
  bool hasShadow = false;
  float matTexelsX = 1, matTexelsZ = 1;
  std::array<float, 16> texU{}, texV{}, isVoid{};
  GLuint markerVao = 0, markerVbo = 0, aiVao = 0, aiVbo = 0, fenceVao = 0, fenceVbo = 0;
  GLsizei markerCount = 0, aiCount = 0, fenceCount = 0;

  ~Gpu() {
    const GLuint vaos[] = {terrainVao, markerVao, aiVao, fenceVao};
    DeleteVertexArrays(4, vaos);
    const GLuint buffers[] = {terrainVbo, terrainIbo, markerVbo, aiVbo, fenceVbo};
    DeleteBuffers(5, buffers);
    const GLuint textures[] = {groundArray, matMap, shadow};
    DeleteTextures(3, textures);
  }
};

Scene::Scene(const GameFs& fs, level::Level level, int detail) : level_(std::move(level)), gpu_(std::make_unique<Gpu>()) {
  Gpu& g = *gpu_;
  g.terrain = render::Program(kTerrainVs, kTerrainFs);
  g.lines = render::Program(kLineVs, kLineFs);
  const level::Terrain& t = level_.terrain;
  detail = std::clamp(detail, 1, 4);

  // ---- ground mesh: the B-spline surface sampled on the grid (or finer) ----
  const int nx = t.width() * detail + 1, nz = t.height() * detail + 1;
  const float step = t.pixelSize() / static_cast<float>(detail);
  std::vector<float> vertices;
  vertices.reserve(static_cast<std::size_t>(nx) * nz * 6);
  for (int iz = 0; iz < nz; ++iz) {
    for (int ix = 0; ix < nx; ++ix) {
      const double x = ix * static_cast<double>(step), z = iz * static_cast<double>(step);
      const Vec3 p = render::fromGame(static_cast<float>(x), static_cast<float>(t.sample(x, z)), static_cast<float>(z));
      const level::Vec3 n = t.normal(x, z);
      const Vec3 rn = render::fromGame(n.x, n.y, n.z);
      vertices.insert(vertices.end(), {p.x, p.y, p.z, rn.x, rn.y, rn.z});
    }
  }
  std::vector<std::uint32_t> indices;
  indices.reserve(static_cast<std::size_t>(nx - 1) * (nz - 1) * 6);
  for (int iz = 0; iz + 1 < nz; ++iz) {
    for (int ix = 0; ix + 1 < nx; ++ix) {
      const std::uint32_t a = static_cast<std::uint32_t>(iz * nx + ix), b = a + 1;
      const std::uint32_t c = a + static_cast<std::uint32_t>(nx), d = c + 1;
      indices.insert(indices.end(), {a, c, b, b, c, d});
    }
  }
  g.terrainIndices = static_cast<GLsizei>(indices.size());
  GenVertexArrays(1, &g.terrainVao);
  GenBuffers(1, &g.terrainVbo);
  GenBuffers(1, &g.terrainIbo);
  BindVertexArray(g.terrainVao);
  BindBuffer(ARRAY_BUFFER, g.terrainVbo);
  BufferData(ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(float)), vertices.data(), STATIC_DRAW);
  VertexAttribPointer(0, 3, FLOAT, FALSE_, 6 * sizeof(float), reinterpret_cast<const void*>(0));
  EnableVertexAttribArray(0);
  VertexAttribPointer(1, 3, FLOAT, FALSE_, 6 * sizeof(float), reinterpret_cast<const void*>(3 * sizeof(float)));
  EnableVertexAttribArray(1);
  BindBuffer(ELEMENT_ARRAY_BUFFER, g.terrainIbo);
  BufferData(ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(std::uint32_t)), indices.data(), STATIC_DRAW);
  BindVertexArray(0);

  PixelStorei(UNPACK_ALIGNMENT, 1);

  // ---- ground textures (one array layer per land material) ----
  const GroundTextureSet set = loadGroundTextures(fs, level_.landMaterials);
  groundTextures_ = set.count;
  missingTextures_ = static_cast<int>(std::count(set.resolved.begin(), set.resolved.end(), std::string()));
  g.texU = set.textureU;
  g.texV = set.textureV;
  g.isVoid = set.isVoid;
  GenTextures(1, &g.groundArray);
  BindTexture(TEXTURE_2D_ARRAY, g.groundArray);
  TexImage3D(TEXTURE_2D_ARRAY, 0, static_cast<GLint>(RGBA8), kGroundTextureSize, kGroundTextureSize, std::max(set.count, 1), 0,
             RGBA, UNSIGNED_BYTE, set.layers.data());
  TexParameteri(TEXTURE_2D_ARRAY, TEXTURE_MIN_FILTER, static_cast<GLint>(LINEAR_MIPMAP_LINEAR));
  TexParameteri(TEXTURE_2D_ARRAY, TEXTURE_MAG_FILTER, static_cast<GLint>(LINEAR));
  TexParameteri(TEXTURE_2D_ARRAY, TEXTURE_WRAP_S, static_cast<GLint>(REPEAT));
  TexParameteri(TEXTURE_2D_ARRAY, TEXTURE_WRAP_T, static_cast<GLint>(REPEAT));
  TexParameterf(TEXTURE_2D_ARRAY, TEXTURE_MAX_ANISOTROPY, 16.0f);  // ignored (GL error) where unsupported
  GenerateMipmap(TEXTURE_2D_ARRAY);
  (void)GetError();

  // ---- material map level 0: (w0, m0, m1) per texel ----
  if (const auto& mm = level_.materialMaps[0]; mm && mm->width > 0) {
    std::vector<std::uint8_t> texels(static_cast<std::size_t>(mm->width) * mm->height * 4, 0);
    for (std::size_t i = 0; i < mm->w0.size(); ++i) {
      texels[i * 4 + 0] = mm->w0[i];
      texels[i * 4 + 1] = mm->m0[i];
      texels[i * 4 + 2] = mm->m1[i];
    }
    GenTextures(1, &g.matMap);
    BindTexture(TEXTURE_2D, g.matMap);
    TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(RGBA8), mm->width, mm->height, 0, RGBA, UNSIGNED_BYTE, texels.data());
    TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(NEAREST));
    TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(NEAREST));
    g.hasMatMap = true;
    // Material texels per world unit: material_map_scale texels per height cell of ps units.
    g.matTexelsX = level_.resource.materialMapScale.x / t.pixelSize();
    g.matTexelsZ = level_.resource.materialMapScale.y / t.pixelSize();
  }

  // ---- baked shadow map (zero-filled = all lit when missing or the wrong size) ----
  const level::ShadowMap& sm = level_.shadow;
  GenTextures(1, &g.shadow);
  BindTexture(TEXTURE_2D, g.shadow);
  const std::uint8_t lit = 0;
  const bool hasShadow = sm.width > 0 && sm.height > 0 && !sm.depth.empty();
  TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(R8), hasShadow ? sm.width : 1, hasShadow ? sm.height : 1, 0, RED, UNSIGNED_BYTE,
             hasShadow ? sm.depth.data() : &lit);
  TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(LINEAR));
  TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(LINEAR));
  TexParameteri(TEXTURE_2D, TEXTURE_WRAP_S, static_cast<GLint>(CLAMP_TO_EDGE));
  TexParameteri(TEXTURE_2D, TEXTURE_WRAP_T, static_cast<GLint>(CLAMP_TO_EDGE));
  g.hasShadow = hasShadow;

  // ---- overlays ----
  std::vector<LineVertex> markers;
  for (const level::PlacedObject& o : level_.objects.objects) {
    const Vec3 p = toRender(o.position);
    const Vec3 c = markerColor(o.type);
    const float h = (c.x < 0.2f && c.y > 0.8f) || c.x > 0.9f ? 12.0f : 4.0f;  // tall posts for start/finish/checkpoints
    markers.push_back({p, c});
    markers.push_back({p + Vec3{0, h, 0}, c});
  }
  std::vector<LineVertex> ai;
  for (std::size_t pi = 0; pi < level_.ai.paths.size(); ++pi) {
    const auto& wp = level_.ai.paths[pi].waypoints;
    for (std::size_t i = 0; i + 1 < wp.size(); ++i) {
      auto at = [&](const level::AiWaypoint& w) {
        return render::fromGame(w.x, static_cast<float>(t.sample(w.x, w.z)) - 0.4f, w.z);
      };
      const Vec3 c = wp[i].kind == 2 ? Vec3{1.0f, 0.15f, 0.1f} : Vec3{1.0f, 0.5f, 0.1f};
      ai.push_back({at(wp[i]), c});
      ai.push_back({at(wp[i + 1]), c});
    }
  }
  std::vector<LineVertex> fences;
  for (const level::Fence& f : level_.objects.fences) {
    for (std::size_t i = 0; i + 1 < f.controlPoints.size(); ++i) {
      auto at = [&](const level::Vec3& p) {
        return render::fromGame(p.x, static_cast<float>(t.sample(p.x, p.z)) - 1.0f, p.z);
      };
      const Vec3 c{0.55f, 0.55f, 0.6f};
      fences.push_back({at(f.controlPoints[i]), c});
      fences.push_back({at(f.controlPoints[i + 1]), c});
    }
  }
  GenVertexArrays(1, &g.markerVao);
  GenBuffers(1, &g.markerVbo);
  uploadLines(g.markerVao, g.markerVbo, markers);
  g.markerCount = static_cast<GLsizei>(markers.size());
  GenVertexArrays(1, &g.aiVao);
  GenBuffers(1, &g.aiVbo);
  uploadLines(g.aiVao, g.aiVbo, ai);
  g.aiCount = static_cast<GLsizei>(ai.size());
  GenVertexArrays(1, &g.fenceVao);
  GenBuffers(1, &g.fenceVbo);
  uploadLines(g.fenceVao, g.fenceVbo, fences);
  g.fenceCount = static_cast<GLsizei>(fences.size());

  objects_ = std::make_unique<ObjectsView>(fs, level_);
  if (level_.environmentCube) {
    sky_ = std::make_unique<SkyView>(fs, *level_.environmentCube);
    if (!sky_->loaded()) std::printf("  sky: %s\n", sky_->error().c_str());
  }
}

Scene::~Scene() = default;

void Scene::draw(const Mat4& proj, const Mat4& view, Vec3 eye, const ViewSettings& s) const {
  const Gpu& g = *gpu_;
  const Mat4 viewProj = proj * view;
  if (s.sky && sky_) sky_->draw(proj, view);
  const level::LightSettings& L = level_.light;
  Enable(DEPTH_TEST);
  DepthFunc(LEQUAL);
  Disable(CULL_FACE);
  PolygonMode(FRONT_AND_BACK, s.wireframe ? LINE : FILL);

  g.terrain.use();
  g.terrain.set("uViewProj", viewProj);
  g.terrain.set("uEye", eye);
  ActiveTexture(TEXTURE0);
  BindTexture(TEXTURE_2D_ARRAY, g.groundArray);
  g.terrain.set("uGround", 0);
  ActiveTexture(TEXTURE0 + 1);
  BindTexture(TEXTURE_2D, g.matMap);
  g.terrain.set("uMatMap", 1);
  ActiveTexture(TEXTURE0 + 2);
  BindTexture(TEXTURE_2D, g.shadow);
  g.terrain.set("uShadow", 2);
  g.terrain.set("uHasMatMap", g.hasMatMap ? 1 : 0);
  gl::Uniform2f(g.terrain.uniform("uMatTexelsPerUnit"), g.matTexelsX, g.matTexelsZ);
  gl::Uniform1fv(g.terrain.uniform("uTexU"), 16, g.texU.data());
  gl::Uniform1fv(g.terrain.uniform("uTexV"), 16, g.texV.data());
  gl::Uniform1fv(g.terrain.uniform("uVoid"), 16, g.isVoid.data());
  g.terrain.set("uShadows", s.shadows && g.hasShadow ? 1 : 0);
  const Vec3 ambient = Vec3{L.ambientColor.x, L.ambientColor.y, L.ambientColor.z} * (L.ambientIntensity * kAmbientScale);
  const Vec3 sun = Vec3{L.sunColor.x, L.sunColor.y, L.sunColor.z} * (L.sunIntensity * kSunScale);
  g.terrain.set("uAmbient", ambient);
  g.terrain.set("uSunColor", sun);
  g.terrain.set("uSunDir", render::normalize(render::fromGame(L.sunDirection.x, L.sunDirection.y, L.sunDirection.z)));
  g.terrain.set("uShadowColor", Vec3{L.sunShadowColor.x, L.sunShadowColor.y, L.sunShadowColor.z});
  g.terrain.set("uExposure", s.exposure);
  g.terrain.set("uFog", s.fog ? 1 : 0);
  g.terrain.set("uFogColor", Vec3{L.fogColor.x, L.fogColor.y, L.fogColor.z});
  g.terrain.set("uFogStart", L.fogStart);
  g.terrain.set("uFogEnd", L.fogEnd);
  BindVertexArray(g.terrainVao);
  DrawElements(TRIANGLES, g.terrainIndices, UNSIGNED_INT, nullptr);

  if (s.objects && objects_) objects_->draw(viewProj, lighting(eye, s));

  PolygonMode(FRONT_AND_BACK, FILL);
  g.lines.use();
  g.lines.set("uViewProj", viewProj);
  if (s.markers && g.markerCount) {
    BindVertexArray(g.markerVao);
    DrawArrays(LINES, 0, g.markerCount);
  }
  if (s.aiPaths && g.aiCount) {
    BindVertexArray(g.aiVao);
    DrawArrays(LINES, 0, g.aiCount);
  }
  if (s.fences && g.fenceCount) {
    BindVertexArray(g.fenceVao);
    DrawArrays(LINES, 0, g.fenceCount);
  }
  BindVertexArray(0);
}

ObjectsView::Lighting Scene::lighting(Vec3 eye, const ViewSettings& s) const {
  const level::LightSettings& L = level_.light;
  const Vec3 ambient = Vec3{L.ambientColor.x, L.ambientColor.y, L.ambientColor.z} * (L.ambientIntensity * kAmbientScale);
  const Vec3 sun = Vec3{L.sunColor.x, L.sunColor.y, L.sunColor.z} * (L.sunIntensity * kSunScale);
  return {ambient, sun, render::normalize(render::fromGame(L.sunDirection.x, L.sunDirection.y, L.sunDirection.z)), eye,
          s.exposure};
}

Vec3 Scene::startEye() const {
  const auto& objs = level_.objects;
  const level::Terrain& t = level_.terrain;
  level::Vec3 start{t.worldSizeX() * 0.5f, 0, 0};
  if (!objs.playerStarts.empty()) start = objs.objects[objs.playerStarts.front()].position;
  else if (objs.startPoint) start = objs.objects[*objs.startPoint].position;
  else start.y = static_cast<float>(t.sample(start.x, start.z));
  // Behind (uphill of) the start and above it.
  // Some starts sit at the top edge of the map (Alpine): stay inside the terrain.
  const float z = std::max(start.z - 40.0f, 2.0f);
  // Clear the highest ground between the eye and the start, halfpipe walls included (Y is down).
  float highest = start.y;
  for (float sz = z; sz <= start.z + 10.0f; sz += 2.0f)
    for (float sx = start.x - 30.0f; sx <= start.x + 30.0f; sx += 2.0f) {
      const float cx = std::clamp(sx, 0.0f, t.worldSizeX());
      const float cz = std::clamp(sz, 0.0f, t.worldSizeZ());
      highest = std::min(highest, static_cast<float>(t.sample(cx, cz)));
    }
  return render::fromGame(start.x, highest - 25.0f, z);
}

Vec3 Scene::startTarget() const {
  const auto& objs = level_.objects;
  const level::Terrain& t = level_.terrain;
  level::Vec3 start{t.worldSizeX() * 0.5f, 0, 0};
  if (!objs.playerStarts.empty()) start = objs.objects[objs.playerStarts.front()].position;
  else if (objs.startPoint) start = objs.objects[*objs.startPoint].position;
  else start.y = static_cast<float>(t.sample(start.x, start.z));
  const float z = start.z + 120.0f;
  return render::fromGame(start.x, static_cast<float>(t.sample(start.x, z)), z);
}

Vec3 Scene::clearColor() const {
  const level::Vec3& b = level_.light.backgroundColor;
  if (b.x == 0 && b.y == 0 && b.z == 0) return {0.22f, 0.27f, 0.34f};  // no sky box yet: avoid pure black
  return {b.x, b.y, b.z};
}

std::string Scene::summary() const {
  const level::Terrain& t = level_.terrain;
  const char* shadow = level_.shadow.status == level::ShadowMap::Status::Loaded      ? "baked shadows"
                       : level_.shadow.status == level::ShadowMap::Status::WrongSize ? "shadow map wrong size (ignored)"
                                                                                     : "no shadow map";
  char buf[256];
  std::snprintf(buf, sizeof buf, "%s | %dx%d grid x %.3g | %s | %d materials (%d textures missing) | %zu objects, %d types drawn, %d editor-only, %d missing",
                level_.ref.name().c_str(), t.width(), t.height(), static_cast<double>(t.pixelSize()), shadow, groundTextures_,
                missingTextures_, level_.objects.objects.size(), objects_ ? objects_->typesLoaded() : 0,
                objects_ ? objects_->typesEditorOnly() : 0, objects_ ? objects_->typesMissing() : 0);
  std::string out = buf;
  if (objects_ && !objects_->missingTypes().empty()) {
    out += " (";
    for (std::size_t i = 0; i < objects_->missingTypes().size(); ++i)
      out += (i ? ", " : "") + objects_->missingTypes()[i];
    out += ")";
  }
  if (objects_) out += " | " + std::to_string(objects_->fences()) + " fences, " + std::to_string(objects_->fencePieces()) + " pieces";
  return out;
}

}  // namespace supreme::viewer
