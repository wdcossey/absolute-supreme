#include "shaders.hpp"

namespace srdd::shaders {
namespace {
#include "srdd.vert.h"
#include "srdd.frag.h"
}  // namespace

Code vertex() {
  return {kSpirv_srdd_vert, sizeof(kSpirv_srdd_vert)};
}

Code fragment() {
  return {kSpirv_srdd_frag, sizeof(kSpirv_srdd_frag)};
}

}  // namespace srdd::shaders
