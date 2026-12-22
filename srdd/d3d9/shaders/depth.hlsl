// The depth buffer (an INTZ texture) into an R32F target, for depth read-backs (ps_2_0).
sampler2D depth : register(s0);

float4 main(float2 uv : TEXCOORD0) : COLOR0 {
  return tex2D(depth, uv).rrrr;
}
