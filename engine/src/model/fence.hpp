#pragma once
// Fences (Supreme_Game.dll "Fence2", built by 0x1001d2b0 for every Object_Data `Fence` without
// `safety_spline`; the safety splines are physics/recovery.hpp).
//
// A fence is a row of Fence_Mesh pieces bent along its control-point spline [C]:
//
//   - The spline: a uniform cubic B-spline over the control points in x and z (0x1003fc80, the y of
//     the control points is not used), parameter p in [0, n - 1].
//   - The pieces: trimesh_idx_list ("38,37") names Fence_Mesh idx entries of Object_Classes.txt, used in
//     turn (piece k takes entry k mod count; an idx with no loadable mesh takes the lowest idx that
//     loaded). Each piece gets a scale s = (width, height, depth) + the random multipliers times
//     (rand() / 65536 - 0.5) per axis (0x1001f6d0; rand() <= 32767, so the random part only shrinks).
//     It spans the spline from p over the arc length of its mesh's x extent times s.x (0x100400d0:
//     steps of 0.005 in p, chord lengths in x and z), then a gap of spline_length_offset times s.x
//     (negative: the next piece overlaps). Pieces are laid until p reaches n - 1; a full turn of the
//     list that advances by nothing ends the fence.
//   - The bend (0x1001f840), per vertex v of the mesh (the level-object frame, Y down): the spline
//     parameter is the vertex's x across the mesh's x extent mapped onto the piece's span; the point
//     there moves sideways by v.z * s.z along cross(direction, (0, 1, 0)) (the direction as in
//     recovery.hpp, 0x1003fe50); y = v.y * s.y + the ground height there; then + location_offset.
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "model/mesh.hpp"
#include "model/objects.hpp"

namespace supreme::model {

// A Fence_Mesh segment: the mesh part plus the fence keys.
struct FenceMeshClass {
  MeshClass mesh;
  int idx = 0;
  float splineLengthOffset = 0;   // the gap after a piece, in mesh lengths along x (times s.x)
  float gradientBlendHeight = 0;  // not used yet [I: a shading ramp]
  static std::optional<FenceMeshClass> fromConfig(const config::Segment& segment);
};
// Every Fence_Mesh of the classes by idx (a later segment with the same idx wins).
std::map<int, FenceMeshClass> fenceMeshClasses(const ObjectClasses& classes);

// trimesh_idx_list: comma-separated integers ("19,17,17"); anything else is skipped.
std::vector<int> parseFenceIdxList(std::string_view list);

namespace fence_spline {
Vec3 point(std::span<const Vec3> controlPoints, float p);      // y = 0
Vec3 direction(std::span<const Vec3> controlPoints, float p);  // unit, y = 0
// The parameter step that covers `length` of arc (x, z) from p; negative lengths walk back.
float advance(std::span<const Vec3> controlPoints, float p, float length);
}  // namespace fence_spline

struct FenceSpec {
  std::vector<Vec3> controlPoints;
  Vec3 scale{1, 1, 1};  // (width, height, depth)
  Vec3 randomScale;     // (width, height, depth)_random_multiplier
  Vec3 offset;          // location_offset
  std::vector<int> meshes;  // trimesh_idx_list
};

// What the layout needs of a piece mesh.
struct FenceMeshInfo {
  float minX = 0, maxX = 0;  // the mesh's x extent (unscaled)
  float splineLengthOffset = 0;
};

struct FencePiece {
  int idx = 0;
  float start = 0, span = 0, gap = 0;  // spline parameters
  Vec3 scale;
};

// The pieces along the spline. `info` returns null for an idx with no mesh. `rng` is the rand()
// state (MSVC's generator; the game's own sequence depends on everything before it).
std::vector<FencePiece> layoutFence(const FenceSpec& fence, const std::function<const FenceMeshInfo*(int)>& info,
                                    std::uint32_t& rng);

// A copy of `mesh` bent onto the piece; `groundHeight(x, z)` is the ground's world y (Y down).
Mesh bendFencePiece(const Mesh& mesh, const FencePiece& piece, const FenceSpec& fence,
                    const std::function<float(float, float)>& groundHeight);

// Appends `src` to `dst` (vertices and groups; groups with the same material are merged).
void appendMesh(Mesh& dst, const Mesh& src);

}  // namespace supreme::model
