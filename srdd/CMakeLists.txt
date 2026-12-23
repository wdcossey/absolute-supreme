cmake_minimum_required(VERSION 3.25)
project(srDD LANGUAGES C CXX)

# Our renderer drivers for sr.dll: a shared core (srdd_core, a static library) and one DLL per back end
# (srDD_<name>.dll). See README.md.

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "sr.dll is a 32-bit DLL: configure with -A Win32")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(SRDD_VERSION "dev" CACHE STRING "Build label written to srDD_<name>.log (CI passes the tag or commit)")
option(SRDD_BUILD_TESTS "Build the test harness (srdd_harness.exe, run with ctest)" ON)
option(SRDD_BACKEND_VULKAN "Build srDD_Vulkan.dll" ON)
option(SRDD_BACKEND_D3D9 "Build srDD_D3D9.dll" ON)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/Version.cmake)
supreme_version_setup("${SRDD_VERSION}")

set(SRDD_WARNINGS /W4 /permissive- /utf-8)
set(SRDD_DEFINES WIN32_LEAN_AND_MEAN NOMINMAX)

# ---- The shared core: everything that does not depend on the graphics API ----
add_library(srdd_core STATIC
  core/config.cpp
  core/overlay.cpp
  core/png.cpp
  core/core_device.cpp
  core/fpu.cpp
  core/exports.cpp
  core/log.cpp
  core/shader_state.cpp
  core/texture_rules.cpp
  core/vertex.cpp
)
target_include_directories(srdd_core PUBLIC include core)
target_compile_definitions(srdd_core PUBLIC ${SRDD_DEFINES})
target_compile_options(srdd_core PRIVATE ${SRDD_WARNINGS})
supreme_version_header(srdd_core)
target_link_libraries(srdd_core PUBLIC user32)

# srdd_add_backend(<name> <sources...>): srDD_<name>.dll on the core. The .def keeps the export names
# undecorated (sr.dll looks them up by name) and pulls the core's export glue out of the library.
set(SRDD_BACKENDS)
function(srdd_add_backend name)
  set(SRDD_NAME ${name})
  set(def ${CMAKE_CURRENT_BINARY_DIR}/srDD_${name}.def)
  configure_file(${CMAKE_CURRENT_SOURCE_DIR}/core/srDD.def.in ${def} @ONLY)
  add_library(srDD_${name} SHARED ${ARGN} ${def})
  target_link_libraries(srDD_${name} PRIVATE srdd_core)
  supreme_version_resource(srDD_${name} srDD_${name}.dll "Absolute Supreme renderer: ${name}")
  target_compile_options(srDD_${name} PRIVATE ${SRDD_WARNINGS})
  set(SRDD_BACKENDS ${SRDD_BACKENDS} ${name} PARENT_SCOPE)
endfunction()

# ---- Vulkan ----
if(SRDD_BACKEND_VULKAN)
  # Vulkan headers only: there is no Vulkan SDK to link against. The driver opens vulkan-1.dll (the
  # loader every current GPU driver installs) at run time.
  include(FetchContent)
  set(VULKAN_HEADERS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
  set(VULKAN_HEADERS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  set(VULKAN_HEADERS_ENABLE_MODULE OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(VulkanHeaders
    URL https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/v1.4.372.tar.gz
    URL_HASH SHA256=836b7b577972bbc7b263a0f42471dae3763f73b1c9936c07995abf53daaaa182
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM)
  FetchContent_MakeAvailable(VulkanHeaders)

  # The shaders (vulkan/shaders/*) are compiled to SPIR-V at build time by glslang, built here from
  # source at a pinned release (no SDK, no prebuilt tools). Only the compiler executable is built; the
  # SPIR-V ends up in the DLL as arrays, nothing of glslang is linked into it.
  set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
  set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
  set(ENABLE_PCH OFF CACHE BOOL "" FORCE)
  set(BUILD_EXTERNAL OFF CACHE BOOL "" FORCE)
  set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
  set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  set(ENABLE_GLSLANG_BINARIES ON CACHE BOOL "" FORCE)
  FetchContent_Declare(glslang
    URL https://github.com/KhronosGroup/glslang/archive/refs/tags/16.7.0.tar.gz
    URL_HASH SHA256=68b6beb0d4575fdac61b0530a46a427993543124f751fd08954048b4bf6ec04e
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM)
  # Third-party code: CI's warnings-as-errors applies to our targets only.
  set(SRDD_SAVED_WERROR ${CMAKE_COMPILE_WARNING_AS_ERROR})
  set(CMAKE_COMPILE_WARNING_AS_ERROR OFF)
  FetchContent_MakeAvailable(glslang)
  set(CMAKE_COMPILE_WARNING_AS_ERROR ${SRDD_SAVED_WERROR})

  set(SRDD_SHADER_DIR ${CMAKE_CURRENT_BINARY_DIR}/shaders)
  set(SRDD_SHADERS srdd.vert srdd.frag fullscreen.vert depth_copy.frag overlay.vert overlay.frag gamma.frag)
  set(SRDD_SHADER_HEADERS)
  set(SRDD_SHADER_SOURCES)
  foreach(shader ${SRDD_SHADERS})
    string(REPLACE "." "_" name ${shader})
    set(in ${CMAKE_CURRENT_SOURCE_DIR}/vulkan/shaders/${shader})
    set(out ${SRDD_SHADER_DIR}/${shader}.h)
    add_custom_command(
      OUTPUT ${out}
      COMMAND ${CMAKE_COMMAND} -E make_directory ${SRDD_SHADER_DIR}
      COMMAND $<TARGET_FILE:glslang-standalone> -V --target-env vulkan1.0 --quiet --vn kSpirv_${name} -o ${out} ${in}
      DEPENDS ${in} glslang-standalone
      COMMENT "glslang: vulkan/shaders/${shader}"
      VERBATIM)
    list(APPEND SRDD_SHADER_HEADERS ${out})
    list(APPEND SRDD_SHADER_SOURCES ${in})
  endforeach()

  srdd_add_backend(Vulkan
    vulkan/vulkan_backend.cpp
    vulkan/vulkan_draw.cpp
    vulkan/vulkan_texture.cpp
    vulkan/vulkan_overlay.cpp
    vulkan/shaders.cpp
    vulkan/vk.cpp
    ${SRDD_SHADER_HEADERS}
    ${SRDD_SHADER_SOURCES})
  target_include_directories(srDD_Vulkan PRIVATE vulkan ${SRDD_SHADER_DIR})
  target_link_libraries(srDD_Vulkan PRIVATE Vulkan::Headers)
endif()

# ---- Direct3D 9 ----
if(SRDD_BACKEND_D3D9)
  # d3d9.h comes with the Windows SDK and d3d9.dll is opened at run time. The small shaders are
  # compiled at build time by the SDK's fxc.exe, so nothing needs d3dcompiler_47.dll.
  set(SRDD_PF86 "ProgramFiles(x86)")
  file(GLOB SRDD_FXC_DIRS "$ENV{${SRDD_PF86}}/Windows Kits/10/bin/10.*/x64")
  list(SORT SRDD_FXC_DIRS COMPARE NATURAL ORDER DESCENDING)
  find_program(SRDD_FXC fxc HINTS ${SRDD_FXC_DIRS})
  if(NOT SRDD_FXC)
    message(FATAL_ERROR "fxc.exe not found: install the Windows 10/11 SDK, or configure with -DSRDD_BACKEND_D3D9=OFF")
  endif()
  set(SRDD_D3D9_DIR ${CMAKE_CURRENT_BINARY_DIR}/d3d9)
  file(MAKE_DIRECTORY ${SRDD_D3D9_DIR})
  function(srdd_hlsl file profile name out)
    add_custom_command(
      OUTPUT ${SRDD_D3D9_DIR}/${out}
      COMMAND ${SRDD_FXC} /nologo /T ${profile} /E main /O3 /Vn ${name} /Fh ${SRDD_D3D9_DIR}/${out}
              ${CMAKE_CURRENT_SOURCE_DIR}/d3d9/shaders/${file}
      DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/d3d9/shaders/${file}
      COMMENT "fxc: d3d9/shaders/${file}"
      VERBATIM)
  endfunction()
  srdd_hlsl(scene.hlsl vs_2_0 kSceneVs scene_vs.h)
  srdd_hlsl(depth.hlsl ps_2_0 kDepthPs depth_ps.h)
  srdd_hlsl(gamma.hlsl ps_2_0 kGammaPs gamma_ps.h)

  srdd_add_backend(D3D9
    d3d9/d3d9_backend.cpp
    d3d9/d3d9_draw.cpp
    d3d9/d3d9_texture.cpp
    ${SRDD_D3D9_DIR}/scene_vs.h
    ${SRDD_D3D9_DIR}/depth_ps.h
    ${SRDD_D3D9_DIR}/gamma_ps.h)
  target_include_directories(srDD_D3D9 PRIVATE d3d9 ${SRDD_D3D9_DIR})
endif()

# ---- Tests ----
if(SRDD_BUILD_TESTS)
  enable_testing()
  # The harness loads a back end DLL the way sr.dll does; the same tests run against every back end.
  add_executable(srdd_harness tests/harness.cpp tests/render_tests.cpp tests/feature_tests.cpp)
  target_include_directories(srdd_harness PRIVATE include tests)
  target_compile_definitions(srdd_harness PRIVATE ${SRDD_DEFINES})
  target_compile_options(srdd_harness PRIVATE ${SRDD_WARNINGS})
  target_link_libraries(srdd_harness PRIVATE user32)
  foreach(backend ${SRDD_BACKENDS})
    string(TOLOWER ${backend} lower)
    add_dependencies(srdd_harness srDD_${backend})
    # The interface checks need no GPU. The render checks exit 77 (skipped) when the back end finds no
    # device or nothing to present to, e.g. on CI runners or with the monitor off.
    add_test(NAME srdd_${lower}_interface COMMAND srdd_harness --interface --dll $<TARGET_FILE:srDD_${backend}>)
    add_test(NAME srdd_${lower}_render COMMAND srdd_harness --render --dll $<TARGET_FILE:srDD_${backend}>)
    set_tests_properties(srdd_${lower}_render PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()
  # The core's own unit tests (settings, overlay layout): no DLL, no GPU.
  add_executable(srdd_core_tests tests/core_tests.cpp)
  target_compile_options(srdd_core_tests PRIVATE ${SRDD_WARNINGS})
  target_link_libraries(srdd_core_tests PRIVATE srdd_core)
  add_test(NAME srdd_core COMMAND srdd_core_tests)
endif()
