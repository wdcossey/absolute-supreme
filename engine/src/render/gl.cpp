#include "render/gl.hpp"

namespace supreme::gl {

#define SUPREME_GL_DEFINE(name, ret, params) PFN_##name name = nullptr;
SUPREME_GL_FUNCTIONS(SUPREME_GL_DEFINE)
#undef SUPREME_GL_DEFINE

const char* load(ProcLookup lookup) {
#define SUPREME_GL_LOAD(name, ret, params)                                  \
  name = reinterpret_cast<PFN_##name>(lookup("gl" #name));                  \
  if (!name) return "gl" #name;
  SUPREME_GL_FUNCTIONS(SUPREME_GL_LOAD)
#undef SUPREME_GL_LOAD
  return nullptr;
}

}  // namespace supreme::gl
