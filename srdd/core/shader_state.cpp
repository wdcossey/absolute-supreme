#include "shader_state.hpp"

namespace srdd {

ShaderState decodeShader(K s, bool stage1Bound, bool uv1Array) {
  ShaderState st;
  st.depthFunc = static_cast<uint8_t>(s & 7);
  st.depthWrite = ((s >> 3) & 1) != 0;
  st.colourWrite = ((s >> 4) & 1) != 0;
  uint32_t src = (s >> 13) & 3, dst = (s >> 5) & 7;
  if (dst == 7) dst = 0;  // 7 is a second "zero" and 6 a second "src colour" (spec 3.10)
  if (dst == 6) dst = 2;
  if (!st.colourWrite) {
    src = 1;
    dst = 0;
  }
  st.srcBlend = static_cast<uint8_t>(src);
  st.dstBlend = static_cast<uint8_t>(dst);
  st.blend = !(src == 1 && dst == 0);
  if ((s >> 23) & 1) st.alphaTest = src == 3 ? 2 : 1;  // ref 255 with a 1 - src alpha source (DX7)
  st.specular = ((s >> 12) & 1) != 0;
  const uint32_t fog = (s >> 8) & 3;
  st.fog = fog == 0 ? 0 : fog == 2 ? 2 : 1;
  st.texture = ((s >> 15) & 1) != 0;
  if (st.texture) {
    const uint32_t env = (s >> 10) & 3;
    st.stage0 = static_cast<uint8_t>(env == 0 ? 0 : env == 2 ? 2 : 1);
    const uint32_t colourOp = (s >> 25) & 15, alphaOp = (s >> 29) & 7;
    if (colourOp >= 1 && colourOp <= 8 && stage1Bound) {
      st.stage1 = true;
      st.stage1Colour = static_cast<uint8_t>(colourOp);
      st.stage1Alpha = static_cast<uint8_t>(alphaOp);
      st.stage1Uv1 = uv1Array;
    }
  }
  return st;
}

}  // namespace srdd
