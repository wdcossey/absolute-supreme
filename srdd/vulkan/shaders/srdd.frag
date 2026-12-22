// srDD_Vulkan fragment shader: the fixed-function part of srShader (spec 3.10) that is not pipeline
// state, as Direct3D 7 does it (srDD_DirectX7.dll is the reference, see draw.cpp):
//   stage 0 texture environment, stage 1 (detail texture), specular add, vertex fog, alpha test.
#version 450

layout(push_constant) uniform PushConstants {
  mat4 projection;
  vec4 fogColour;
  // flags:
  //   bits 0-1   alpha test: 0 off, 1 discard alpha == 0, 2 discard alpha == 1 (8-bit compare, NOTEQUAL)
  //   bit 2      add specular
  //   bit 3      fog (colour = fogColour, factor = specular alpha)
  //   bit 4      stage 0 texturing
  //   bits 5-6   stage 0: 0 select texture, 1 modulate, 2 add (D3D's ops for env modes replace/modulate/blend)
  //   bit 7      stage 1 texturing
  //   bits 8-11  stage 1 colour op code (srShader bits 25-28)
  //   bits 12-14 stage 1 alpha op code (srShader bits 29-31)
  //   bit 15     stage 1 reads uv1 (else uv0)
  //   bit 16     constant colour: fogColour, nothing else (the Wireframe = edges pass)
  uint flags;
} pc;

layout(set = 0, binding = 0) uniform sampler2D texture0;
layout(set = 0, binding = 1) uniform sampler2D texture1;

layout(location = 0) in vec4 vDiffuse;
layout(location = 1) in vec4 vSpecular;
layout(location = 2) in vec2 vUv0;
layout(location = 3) in vec2 vUv1;

layout(location = 0) out vec4 outColour;

void main() {
  const uint f = pc.flags;
  if ((f & 65536u) != 0u) {
    outColour = pc.fogColour;
    return;
  }
  vec4 c = vDiffuse;
  if ((f & 16u) != 0u) {
    const vec4 t = texture(texture0, vUv0);
    const uint env = (f >> 5) & 3u;
    if (env == 0u) {
      c = t;                                  // D3DTOP_SELECTARG1 (texture), colour and alpha
    } else if (env == 1u) {
      c = t * vDiffuse;                       // D3DTOP_MODULATE
    } else {
      c = vec4(t.rgb + vDiffuse.rgb, t.a);    // D3DTOP_ADD, alpha from the texture
    }
    c = clamp(c, 0.0, 1.0);
    if ((f & 128u) != 0u) {
      const vec4 d = texture(texture1, (f & 32768u) != 0u ? vUv1 : vUv0);
      vec3 rgb = c.rgb;
      switch ((f >> 8) & 15u) {
        case 1u: rgb = d.rgb; break;                                   // SELECTARG1
        case 2u: rgb = d.rgb * c.rgb; break;                           // MODULATE
        case 3u: rgb = d.rgb + c.rgb - d.rgb * c.rgb; break;           // ADDSMOOTH
        case 4u: rgb = d.rgb + c.rgb; break;                           // ADD
        case 5u: rgb = d.rgb - c.rgb; break;                           // SUBTRACT texture - current
        case 6u: rgb = c.rgb - d.rgb; break;                           // SUBTRACT current - texture
        case 7u: rgb = mix(c.rgb, d.rgb, d.a); break;                  // BLENDTEXTUREALPHA
        case 8u: rgb = mix(c.rgb, d.rgb, c.a); break;                  // BLENDCURRENTALPHA
        default: break;
      }
      float a = c.a;
      switch ((f >> 12) & 7u) {
        case 1u: a = d.a; break;                                       // SELECTARG1
        case 2u: a = d.a * c.a; break;                                 // MODULATE
        case 3u: a = d.a + c.a - d.a * c.a; break;                     // ADDSMOOTH
        default: break;
      }
      c = clamp(vec4(rgb, a), 0.0, 1.0);
    }
  }
  if ((f & 4u) != 0u) c.rgb = min(c.rgb + vSpecular.rgb, vec3(1.0));
  if ((f & 8u) != 0u) c.rgb = mix(pc.fogColour.rgb, c.rgb, clamp(vSpecular.a, 0.0, 1.0));
  const uint alphaTest = f & 3u;
  if (alphaTest != 0u) {
    const float a8 = floor(clamp(c.a, 0.0, 1.0) * 255.0 + 0.5);
    if (a8 == (alphaTest == 1u ? 0.0 : 255.0)) discard;
  }
  outColour = c;
}
