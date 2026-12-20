// The driver's overlay: the font atlas (white, glyph in alpha) times the vertex colour.
#version 450

layout(set = 0, binding = 0) uniform sampler2D font;

layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 colour;

layout(location = 0) out vec4 outColour;

void main() {
  outColour = texture(font, uv) * colour;
}
