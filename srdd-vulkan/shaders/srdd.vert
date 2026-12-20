// srDD_Vulkan vertex shader. sr.dll sends eye-space float4 positions and a GL-style projection matrix
// (spec 4.2); the driver folds the Vulkan clip-space fix-ups (z from -w..w to 0..w, and y when there is
// no negative-height viewport) into pc.projection on the CPU, so this is just clip = P * v.
#version 450

layout(push_constant) uniform PushConstants {
  mat4 projection;  // column-major here; row-major with column vectors in sr.dll
  vec4 fogColour;
  uint flags;       // see srdd.frag
} pc;

layout(location = 0) in vec4 inPosition;
layout(location = 1) in vec4 inDiffuse;   // RGBA8
layout(location = 2) in vec4 inSpecular;  // RGB8 specular, alpha = fog factor (1 = no fog)
layout(location = 3) in vec2 inUv0;
layout(location = 4) in vec2 inUv1;

layout(location = 0) out vec4 vDiffuse;
layout(location = 1) out vec4 vSpecular;
layout(location = 2) out vec2 vUv0;
layout(location = 3) out vec2 vUv1;

void main() {
  gl_Position = pc.projection * inPosition;
  gl_PointSize = 1.0;
  vDiffuse = inDiffuse;
  vSpecular = inSpecular;
  vUv0 = inUv0;
  vUv1 = inUv1;
}
