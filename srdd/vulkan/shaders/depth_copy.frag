// MSAA depth read-back: sample 0 of each pixel of the multisampled depth buffer into an R32F image,
// which can be copied to a buffer (a multisampled image cannot).
#version 450

layout(set = 0, binding = 0) uniform sampler2DMS depthTexture;

layout(location = 0) out float outDepth;

void main() {
  outDepth = texelFetch(depthTexture, ivec2(gl_FragCoord.xy), 0).r;
}
