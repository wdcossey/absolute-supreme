// Fence layout and bending (model/fence.hpp), synthetic.
#include <cmath>

#include "model/fence.hpp"
#include "test.hpp"

using namespace supreme;
using namespace supreme::model;

TEST_CASE("fence: idx lists, arc-length steps and the piece layout") {
  CHECK(parseFenceIdxList("19,17, 18") == std::vector<int>({19, 17, 18}));
  CHECK(parseFenceIdxList("0") == std::vector<int>({0}));
  CHECK(parseFenceIdxList("").empty());

  // A straight spline along +z, 10 m between control points.
  FenceSpec f;
  for (int i = 0; i < 6; ++i) f.controlPoints.push_back({0.0f, 0.0f, 10.0f * static_cast<float>(i)});
  // p = 1 blends points 1 .. 4: (P1 + 4 P2 + P3) / 6, z = 20 (evenly spaced points on a line give the line)
  CHECK_NEAR(fence_spline::point(f.controlPoints, 1.0f).z, 20.0, 1e-4);
  const float step = fence_spline::advance(f.controlPoints, 1.0f, 2.0f);
  CHECK_NEAR(step, 0.2, 0.006);  // 2 m of 10 m per unit, in steps of 0.005
  CHECK_NEAR(fence_spline::advance(f.controlPoints, 1.0f, -2.0f), -0.2, 0.006);
  CHECK(fence_spline::advance(f.controlPoints, 1.0f, 0.0f) == 0.0f);

  // Pieces 2 m long with a 0.5 m overlap (spline_length_offset -0.25 of a 2 m mesh at s.x = 1).
  f.meshes = {3, 4};
  const FenceMeshInfo a{-1.0f, 1.0f, -0.25f};
  std::uint32_t rng = 1;
  const auto pieces = layoutFence(f, [&](int) { return &a; }, rng);
  REQUIRE(!pieces.empty());
  CHECK(pieces[0].idx == 3);
  CHECK(pieces[1].idx == 4);
  CHECK(pieces[2].idx == 3);
  CHECK_NEAR(pieces[0].span, 0.2, 0.006);
  CHECK_NEAR(pieces[0].gap, -0.025, 0.006);
  CHECK_NEAR(pieces[1].start, pieces[0].span + pieces[0].gap, 1e-6);
  CHECK(pieces.back().start < 5.0f);  // up to n - 1
  // about (n - 1) * 10 m / 1.75 m pieces, give or take the spline's ends
  CHECK(pieces.size() > 20);

  // No mesh: no pieces.
  rng = 1;
  CHECK(layoutFence(f, [](int) { return static_cast<const FenceMeshInfo*>(nullptr); }, rng).empty());

  // Random multipliers only shrink: s in [base - r / 2, base).
  f.randomScale = {0.4f, 0.4f, 0.4f};
  rng = 7;
  for (const FencePiece& p : layoutFence(f, [&](int) { return &a; }, rng)) {
    CHECK(p.scale.x <= 1.0f && p.scale.x >= 0.8f);
    CHECK(p.scale.y <= 1.0f && p.scale.y >= 0.8f);
  }
}

TEST_CASE("fence: a piece is bent along the spline, sideways by z and onto the ground") {
  FenceSpec f;
  for (int i = 0; i < 6; ++i) f.controlPoints.push_back({10.0f * static_cast<float>(i), 0.0f, 0.0f});  // along +x
  f.scale = {1.0f, 2.0f, 3.0f};
  f.offset = {0.0f, 0.5f, 0.0f};
  Mesh m;
  m.positions = {{-1.0f, -1.0f, 0.0f}, {1.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 1.0f}};
  m.sourceVertex = {0, 1, 2};
  m.smoothing = {0, 0, 0};
  m.uvs.resize(3);
  m.groups.push_back({});
  m.groups[0].indices = {0, 1, 2};
  computeBounds(m);
  FencePiece p;
  p.start = 1.0f;
  p.span = 0.2f;
  p.scale = f.scale;
  const Mesh b = bendFencePiece(m, p, f, [](float x, float) { return 100.0f + x; });
  REQUIRE(b.positions.size() == 3);
  // vertex 0: the start of the span (p = 1: x = 20), height -1 * 2 over the ground (120) + 0.5
  CHECK_NEAR(b.positions[0].x, 20.0, 1e-3);
  CHECK_NEAR(b.positions[0].y, 120.0 - 2.0 + 0.5, 1e-3);
  // vertex 1: the end of the span (p = 1.2: x = 22)
  CHECK_NEAR(b.positions[1].x, 22.0, 1e-3);
  // vertex 2: z = 1 * 3 along cross(+x, (0, 1, 0)) = (0, 0, 1)
  CHECK_NEAR(b.positions[2].z, 3.0, 1e-3);
  CHECK_NEAR(b.positions[2].y, 122.0 + 0.5, 1e-3);

  Mesh all;
  appendMesh(all, b);
  appendMesh(all, b);
  CHECK(all.positions.size() == 6);
  CHECK(all.groups.size() == 1);
  CHECK(all.groups[0].indices.size() == 6);
  CHECK(all.groups[0].indices[3] == 3);
}
