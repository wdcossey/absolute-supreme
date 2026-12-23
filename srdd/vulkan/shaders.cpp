#include "shaders.hpp"

namespace srdd::shaders {
namespace {
#include "srdd.vert.h"
#include "srdd.frag.h"
#include "fullscreen.vert.h"
#include "depth_copy.frag.h"
#include "overlay.vert.h"
#include "overlay.frag.h"
#include "gamma.frag.h"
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

Code overlayVertex() {
  return {kSpirv_overlay_vert, sizeof(kSpirv_overlay_vert)};
}

Code overlayFragment() {
  return {kSpirv_overlay_frag, sizeof(kSpirv_overlay_frag)};
}

Code gamma() {
  return {kSpirv_gamma_frag, sizeof(kSpirv_gamma_frag)};
}

}  // namespace srdd::shaders
