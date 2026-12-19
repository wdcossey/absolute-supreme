#pragma once
// A render-ready mesh built from an .hx object the way the game's srGFInterface::getModelByName does
// it (formats-models.md §1.6):
//
//   1. unindex the triangles: positions from chunk 0x02 through 0x01, UVs per corner from 0x05 with
//      the V coordinate negated (so with wrap-around sampling, v = 0 is the top row of the picture,
//      i.e. row 0 of a decoded core::Image);
//   2. smoothing groups from 0x15 (none: flat);
//   3. bake the transform: v' = (base · (R·v + t)) ∘ scale · baseScale, with R,t the object's 0x06
//      matrix, `scale` the trimesh config's scale (default 0.01) and `base` the Resource_Handler
//      matrix (identity for most handlers; level objects use Rot_X(π/2) from System_Classes.txt, see
//      objects.hpp).
//
// Vertices that share a position, UV and smoothing group are welded, so a vertex keeps its source
// .hx vertex index (the vertex index a .skn skin refers to).
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "model/hx.hpp"
#include "model/math.hpp"

namespace supreme::model {

constexpr std::uint32_t kNoMaterialId = 0xFFFFFFFFu;

struct MeshOptions {
  Vec3 scale{0.01f, 0.01f, 0.01f};  // trimesh config `scale`
  Mat3 base = Mat3::identity();     // Resource_Handler base matrix
  float baseScale = 1.0f;           // Resource_Handler scale argument (1.0 in the game)
  bool bakeTransform = true;        // false = Trimesh_Import_Skip_Transform_Hack (raw positions)
  bool smoothing = true;            // false for space (collision) models: all faces flat
};

// The triangles of one .hx material.
struct MeshGroup {
  std::uint32_t hxMaterialId = kNoMaterialId;  // the faces' 0x0A id (first .hx material without 0x0A)
  std::string hxBindingName;                   // HxMaterial::bindingName(), "not_defined" if none
  int material = -1;                           // index into the bound MaterialList; -1 = default material
  std::vector<std::uint32_t> indices;          // 3 per triangle, into the Mesh vertex arrays
};

struct Mesh {
  std::string name;
  std::vector<Vec3> positions;
  std::vector<Vec3> normals;
  std::vector<Vec2> uvs;
  std::vector<std::uint32_t> sourceVertex;  // HxMesh vertex index of each vertex
  std::vector<std::uint32_t> smoothing;     // smoothing-group mask of each vertex (0 = flat face)
  std::vector<MeshGroup> groups;
  Vec3 boundsMin, boundsMax;                // all zero for an empty mesh
  bool mirrored = false;                    // the bake had a negative determinant (winding reversed)

  std::size_t vertexCount() const noexcept { return positions.size(); }
  std::size_t triangleCount() const noexcept;
};

Mesh buildMesh(const HxFile& file, const HxMesh& mesh, const MeshOptions& options = {});

// Normals from the smoothing groups: a vertex of a face with mask m gets the area-weighted sum of the
// normals of every face that touches the same source vertex and shares a bit with m; flat faces
// (m = 0) get their own normal. Face normals are cross(b - a, c - a), which points out of closed
// meshes in the shipped data (180 of 184 closed meshes).
void computeNormals(Mesh& mesh);
void computeBounds(Mesh& mesh);

// Replaces the positions from per-source-vertex positions (for example a skinned pose; see
// skin.hpp), then recomputes normals and bounds. `source` must cover every source vertex.
void setSourcePositions(Mesh& mesh, std::span<const Vec3> source);

}  // namespace supreme::model
