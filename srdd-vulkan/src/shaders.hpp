// The SPIR-V of shaders/srdd.vert and srdd.frag, compiled at build time by glslang (CMakeLists.txt).
#pragma once

#include <cstddef>
#include <cstdint>

namespace srdd::shaders {

struct Code {
  const uint32_t* words;
  size_t bytes;
};

Code vertex();
Code fragment();

}  // namespace srdd::shaders
