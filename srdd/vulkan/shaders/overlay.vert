// The driver's overlay: window-pixel positions (top-left origin), font atlas UVs and a colour.
#version 450

layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec4 inColour;

layout(push_constant) uniform Push {
  vec2 scale;  // 2 / window size
} push;

layout(location = 0) out vec2 uv;
layout(location = 1) out vec4 colour;

void main() {
  uv = inUv;
  colour = inColour;
  gl_Position = vec4(inPosition * push.scale - 1.0, 0.0, 1.0);
}
