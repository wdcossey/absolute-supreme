#include "shaders.hpp"

namespace srdd::shaders {
namespace {
#include "srdd.vert.h"
#include "srdd.frag.h"
#include "fullscreen.vert.h"
#include "depth_copy.frag.h"
}  // namespace

Code vertex() {
  return {kSpirv_srdd_vert, sizeof(kSpirv_srdd_vert)};
}

Code fragment() {
  return {kSpirv_srdd_frag, sizeof(kSpirv_srdd_frag)};
}

Code fullscreen() {
  return {kSpirv_fullscreen_vert, sizeof(kSpirv_fullscreen_vert)};
}

Code depthCopy() {
  return {kSpirv_depth_copy_frag, sizeof(kSpirv_depth_copy_frag)};
}

}  // namespace srdd::shaders
