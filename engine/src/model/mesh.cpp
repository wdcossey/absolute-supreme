#include "model/mesh.hpp"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <unordered_map>

namespace supreme::model {

namespace {

struct WeldKey {
  std::uint32_t source, u, v, mask, face;
  bool operator==(const WeldKey&) const noexcept = default;
};

struct WeldHash {
  std::size_t operator()(const WeldKey& k) const noexcept {
    std::uint64_t h = 1469598103934665603ull;
    for (std::uint32_t x : {k.source, k.u, k.v, k.mask, k.face}) {
      h ^= x;
      h *= 1099511628211ull;
    }
    return static_cast<std::size_t>(h);
  }
};

Vec3 normalizedOr(const Vec3& v, const Vec3& fallback) {
  const float len = length(v);
  return len > 0 ? v * (1.0f / len) : fallback;
}

}  // namespace

std::size_t Mesh::triangleCount() const noexcept {
  std::size_t n = 0;
  for (const MeshGroup& g : groups) n += g.indices.size() / 3;
  return n;
}

Mesh buildMesh(const HxFile& file, const HxMesh& hx, const MeshOptions& options) {
  Mesh mesh;
  mesh.name = hx.name;

  // Bake every source vertex once.
  const Affine object = hx.transform.value_or(Affine{});
  std::vector<Vec3> baked(hx.vertices.size());
  for (std::size_t i = 0; i < baked.size(); ++i) {
    baked[i] = options.bakeTransform
                   ? mul(options.base * object.apply(hx.vertices[i]), options.scale) * options.baseScale
                   : hx.vertices[i];
  }
  if (options.bakeTransform) {
    const Mat3 scale{{options.scale.x * options.baseScale, 0, 0, 0, options.scale.y * options.baseScale, 0, 0, 0,
                      options.scale.z * options.baseScale}};
    mesh.mirrored = (scale * options.base * object.r).determinant() < 0;
  }

  // Material groups in order of first use.
  const HxMaterial* firstMaterial = file.materials.empty() ? nullptr : &file.materials.front();
  auto groupFor = [&](std::size_t face) -> MeshGroup& {
    std::uint32_t id = kNoMaterialId;
    const HxMaterial* material = firstMaterial;
    if (!hx.faceMaterials.empty()) {
      id = hx.faceMaterials[face];
      material = file.findMaterial(id);
    } else if (firstMaterial) {
      id = firstMaterial->id;
    }
    for (MeshGroup& g : mesh.groups)
      if (g.hxMaterialId == id) return g;
    MeshGroup g;
    g.hxMaterialId = id;
    g.hxBindingName = material ? material->bindingName() : "not_defined";
    return mesh.groups.emplace_back(std::move(g));
  };

  std::unordered_map<WeldKey, std::uint32_t, WeldHash> welded;
  for (std::size_t f = 0; f < hx.faces.size(); ++f) {
    const std::uint32_t mask = options.smoothing && !hx.faceSmoothing.empty() ? hx.faceSmoothing[f] : 0;
    MeshGroup& group = groupFor(f);
    std::uint32_t corner[3];
    for (std::size_t k = 0; k < 3; ++k) {
      const std::uint32_t source = hx.faces[f][k];
      Vec2 uv;
      if (hx.hasTexCoords()) uv = {hx.texCoords[f][k].x, -hx.texCoords[f][k].y};
      const WeldKey key{source, std::bit_cast<std::uint32_t>(uv.x), std::bit_cast<std::uint32_t>(uv.y), mask,
                        mask == 0 ? static_cast<std::uint32_t>(f) : 0xFFFFFFFFu};
      auto [it, inserted] = welded.try_emplace(key, static_cast<std::uint32_t>(mesh.positions.size()));
      if (inserted) {
        mesh.positions.push_back(baked[source]);
        mesh.uvs.push_back(uv);
        mesh.sourceVertex.push_back(source);
        mesh.smoothing.push_back(mask);
      }
      corner[k] = it->second;
    }
    if (mesh.mirrored) std::swap(corner[1], corner[2]);
    group.indices.insert(group.indices.end(), corner, corner + 3);
  }
  computeNormals(mesh);
  computeBounds(mesh);
  return mesh;
}

void computeNormals(Mesh& mesh) {
  const std::size_t n = mesh.positions.size();
  mesh.normals.assign(n, Vec3{});
  std::uint32_t sourceCount = 0;
  for (std::uint32_t s : mesh.sourceVertex) sourceCount = std::max(sourceCount, s + 1);

  struct Contribution {
    Vec3 normal;
    std::uint32_t mask;
  };
  std::vector<std::vector<Contribution>> bySource(sourceCount);
  std::vector<Vec3> faceNormalOf(n);  // a fallback per vertex: the normal of a face using it
  for (const MeshGroup& g : mesh.groups) {
    for (std::size_t i = 0; i + 2 < g.indices.size(); i += 3) {
      const std::uint32_t a = g.indices[i], b = g.indices[i + 1], c = g.indices[i + 2];
      const Vec3 normal = cross(mesh.positions[b] - mesh.positions[a], mesh.positions[c] - mesh.positions[a]);
      const std::uint32_t mask = mesh.smoothing[a];
      for (std::uint32_t v : {a, b, c}) {
        faceNormalOf[v] = normal;
        if (mask == 0)
          mesh.normals[v] += normal;  // flat vertices belong to this face only
      }
      if (mask != 0)
        for (std::uint32_t v : {a, b, c}) bySource[mesh.sourceVertex[v]].push_back({normal, mask});
    }
  }
  for (std::size_t v = 0; v < n; ++v) {
    const std::uint32_t mask = mesh.smoothing[v];
    if (mask != 0) {
      Vec3 sum;
      for (const Contribution& c : bySource[mesh.sourceVertex[v]])
        if (c.mask & mask) sum += c.normal;
      mesh.normals[v] = sum;
    }
    // Degenerate geometry: fall back to the face's own normal, then to "up" (Y is down in the game).
    mesh.normals[v] = normalizedOr(mesh.normals[v], normalizedOr(faceNormalOf[v], Vec3{0, -1, 0}));
  }
}

void computeBounds(Mesh& mesh) {
  if (mesh.positions.empty()) {
    mesh.boundsMin = mesh.boundsMax = Vec3{};
    return;
  }
  mesh.boundsMin = mesh.boundsMax = mesh.positions.front();
  for (const Vec3& p : mesh.positions) {
    mesh.boundsMin = {std::min(mesh.boundsMin.x, p.x), std::min(mesh.boundsMin.y, p.y), std::min(mesh.boundsMin.z, p.z)};
    mesh.boundsMax = {std::max(mesh.boundsMax.x, p.x), std::max(mesh.boundsMax.y, p.y), std::max(mesh.boundsMax.z, p.z)};
  }
}

void setSourcePositions(Mesh& mesh, std::span<const Vec3> source) {
  for (std::size_t v = 0; v < mesh.positions.size(); ++v) {
    const std::uint32_t s = mesh.sourceVertex[v];
    if (s >= source.size()) throw std::out_of_range("setSourcePositions: source vertex " + std::to_string(s) + " missing");
    mesh.positions[v] = source[s];
  }
  computeNormals(mesh);
  computeBounds(mesh);
}

}  // namespace supreme::model
