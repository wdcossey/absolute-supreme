// The game's frame drawn into the window with a gamma correction, in place of the plain StretchRect
// (Gamma in [Renderer], ps_2_0).
sampler2D frame : register(s0);
float exponent : register(c0);  // 1 / gamma

float4 main(float2 uv : TEXCOORD0) : COLOR0 {
  return float4(pow(saturate(tex2D(frame, uv).rgb), exponent), 1.0);
}
