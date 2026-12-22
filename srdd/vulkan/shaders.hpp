// The SPIR-V of vulkan/shaders/*, compiled at build time by glslang (CMakeLists.txt).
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
Code fullscreen();  // fullscreen.vert
Code depthCopy();   // depth_copy.frag
Code overlayVertex();    // overlay.vert
Code overlayFragment();  // overlay.frag
Code gamma();            // gamma.frag

}  // namespace srdd::shaders
