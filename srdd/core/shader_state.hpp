// srShader (spec 3.10), decoded the way srDD_DirectX7.dll reads it. API-neutral: every back end
// turns this into its own pipeline state and shader flags.
//
//  - depth: ZFUNC = bits 0-2 + 1 (never, less, equal, lequal, greater, notequal, gequal, always: the
//    VkCompareOp order, and D3DCMP_* - 1), ZWRITEENABLE = bit 3, the test always on;
//  - colour write off (bit 4) = blend ZERO/ONE in DX7, a zero colour write mask here; alpha is never written;
//  - blending off when source = ONE and destination = ZERO;
//  - alpha test (bit 23): discard alpha == 0, or alpha == 1 (255) when the source factor is 1 - src alpha;
//  - fog (bits 8-9): 2 = black fog (DX7), 1 and 3 use setFogColor;
//  - stage 0 (bit 15, env bits 10-11): 0 replace = select texture, 1 modulate, 2 "blend" = D3DTOP_ADD,
//    3 = modulate (DX7 treats it like 1; GL leaves the old mode);
//  - stage 1 (bits 25-28 colour op, 29-31 alpha op): only with stage 0 on and a stage-1 texture bound.
#pragma once

#include <cstdint>

#include "srdd.hpp"

namespace srdd {

struct ShaderState {
  uint8_t depthFunc = 3;      // 0..7, see above
  bool depthWrite = true;
  bool colourWrite = true;
  uint8_t srcBlend = 1;       // 0 zero, 1 one, 2 src alpha, 3 1 - src alpha (1 when colour write is off)
  uint8_t dstBlend = 0;       // 0 zero, 1 one, 2 src colour, 3 1 - src colour, 4 src alpha, 5 1 - src alpha
  bool blend = false;         // false for one/zero
  uint8_t alphaTest = 0;      // 0 off, 1 discard alpha 0, 2 discard alpha 255
  bool specular = false;
  uint8_t fog = 0;            // 0 off, 1 fog colour, 2 black
  bool texture = false;       // stage 0 texturing
  uint8_t stage0 = 1;         // 0 select texture, 1 modulate, 2 add
  bool stage1 = false;        // stage 1 (detail texture) active
  uint8_t stage1Colour = 0;   // srShader bits 25-28 (1..8 when stage1)
  uint8_t stage1Alpha = 0;    // srShader bits 29-31
  bool stage1Uv1 = false;     // stage 1 reads uv1 (else uv0)
};

// stage1Bound: a texture is bound to stage 1; uv1Array: the vertex arrays have a second UV set.
ShaderState decodeShader(K bits, bool stage1Bound, bool uv1Array);

constexpr K kDefaultShader = 0x0100241b;  // sr.dll's default word (spec 5)

}  // namespace srdd
