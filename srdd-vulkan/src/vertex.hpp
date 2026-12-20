// sr.dll's client vertex arrays (VertexArrayInfo, spec 3.13) to the driver's one vertex format.
// Pure functions, no Vulkan: the arrays are read during the draw call and copied, never kept.
#pragma once

#include <cstdint>

#include "srdd.hpp"

namespace srdd {

// The vertex the pipelines read (srdd.vert). Colours are 8-bit like Direct3D 7's: sr.dll's float colours
// are clamped to 0..1, as both GL and D3D do.
struct Vertex {
  float position[4];    // eye space; the projection is applied in the shader
  uint8_t diffuse[4];   // RGBA; white when the array is missing (the GL/D3D default)
  uint8_t specular[4];  // RGB specular; A = fog factor (1 = no fog), from the fog array or specular.w
  float uv0[2];
  float uv1[2];
};
static_assert(sizeof(Vertex) == 40, "keep in sync with the vertex input state in draw.cpp");

// Array indices in VertexArrayInfo (e_vertexArray).
enum VertexArray : int { kPosition = 0, kDiffuse = 1, kSpecular = 2, kFog = 3, kUv0 = 4, kUv1 = 5 };

// True if array i is in the mask and has data.
bool hasArray(const VertexArrayInfo& info, int i);

// Converts vertices [first, first + count) of the client arrays into out[0 .. count).
// A stride of 0 means one constant value for every vertex (spec 3.13).
void convertVertices(const VertexArrayInfo& info, uint32_t first, uint32_t count, Vertex* out);

// Smallest and largest index in a u8/u16/u32 index list (e_indexType 0/1/2). False for an unknown type.
bool indexRange(K indexType, const void* indices, uint32_t count, uint32_t& lowest, uint32_t& highest);

// Writes the indices as u32, minus `base`.
void rebaseIndices(K indexType, const void* indices, uint32_t count, uint32_t base, uint32_t* out);

}  // namespace srdd
