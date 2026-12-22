// srDD_D3D9 vertex shader (vs_2_0). sr.dll sends eye-space float4 positions and a GL-style projection
// matrix; the driver folds the Direct3D fix-ups (z to 0..w, the half-pixel offset) into it on the CPU.
// Everything after the vertex shader is fixed function, as in Direct3D 7.
float4 projection[4] : register(c0);  // rows: clip = P * v
float4 options : register(c4);        // x: 1 = stage 1 reads uv1, 0 = uv0

struct Input {
  float4 position : POSITION;
  float4 diffuse : COLOR0;    // RGBA8 in memory, declared D3DCOLOR (BGRA): swizzled below
  float4 specular : COLOR1;   // rgb, alpha = fog factor (1 = no fog)
  float2 uv0 : TEXCOORD0;
  float2 uv1 : TEXCOORD1;
};

struct Output {
  float4 position : POSITION;
  float4 diffuse : COLOR0;
  float4 specular : COLOR1;
  float2 uv0 : TEXCOORD0;
  float2 uv1 : TEXCOORD1;
  float fog : FOG;
};

Output main(Input i) {
  Output o;
  o.position = float4(dot(projection[0], i.position), dot(projection[1], i.position), dot(projection[2], i.position),
                      dot(projection[3], i.position));
  o.diffuse = i.diffuse.bgra;
  o.specular = i.specular.bgra;
  o.uv0 = i.uv0;
  o.uv1 = lerp(i.uv0, i.uv1, options.x);
  o.fog = i.specular.a;
  return o;
}
