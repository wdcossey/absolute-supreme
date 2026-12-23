// The game's frame scaled into the window with a gamma correction, in place of the plain blit
// (Gamma in [Renderer]). The vertices come from overlay.vert.
#version 450

layout(set = 0, binding = 0) uniform sampler2D frame;

layout(push_constant) uniform Push {
  layout(offset = 16) float exponent;  // 1 / gamma
} push;

layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 colour;

layout(location = 0) out vec4 outColour;

void main() {
  outColour = vec4(pow(texture(frame, uv).rgb, vec3(push.exponent)), 1.0) * colour;
}
