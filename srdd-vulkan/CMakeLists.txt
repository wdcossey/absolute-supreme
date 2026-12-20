cmake_minimum_required(VERSION 3.25)
project(srDDVulkan LANGUAGES C CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "sr.dll is a 32-bit DLL: configure with -A Win32")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(SRDD_VULKAN_BUILD_TESTS "Build the test harness (srdd_vulkan_harness.exe, run with ctest)" ON)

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

# The shaders (shaders/*.vert, *.frag) are compiled to SPIR-V at build time by glslang, built here from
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
set(SRDD_SHADER_HEADERS)
foreach(shader srdd.vert srdd.frag)
  string(REPLACE "." "_" name ${shader})
  set(out ${SRDD_SHADER_DIR}/${shader}.h)
  add_custom_command(
    OUTPUT ${out}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${SRDD_SHADER_DIR}
    COMMAND $<TARGET_FILE:glslang-standalone> -V --target-env vulkan1.0 --quiet --vn kSpirv_${name}
            -o ${out} ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader} glslang-standalone
    COMMENT "glslang: shaders/${shader}"
    VERBATIM)
  list(APPEND SRDD_SHADER_HEADERS ${out})
endforeach()

add_library(srDD_Vulkan SHARED
  src/exports.cpp
  src/vulkan_device.cpp
  src/draw.cpp
  src/texture.cpp
  src/vertex.cpp
  src/shaders.cpp
  src/vk.cpp
  src/log.cpp
  src/srDD_Vulkan.def
  ${SRDD_SHADER_HEADERS}
  shaders/srdd.vert
  shaders/srdd.frag
)
target_include_directories(srDD_Vulkan PRIVATE include src ${SRDD_SHADER_DIR})
target_link_libraries(srDD_Vulkan PRIVATE Vulkan::Headers user32)
target_compile_definitions(srDD_Vulkan PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(srDD_Vulkan PRIVATE /W4 /permissive- /utf-8)

if(SRDD_VULKAN_BUILD_TESTS)
  enable_testing()
  add_executable(srdd_vulkan_harness tests/harness.cpp tests/render_tests.cpp)
  target_include_directories(srdd_vulkan_harness PRIVATE include tests)
  target_compile_definitions(srdd_vulkan_harness PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(srdd_vulkan_harness PRIVATE /W4 /permissive- /utf-8)
  target_link_libraries(srdd_vulkan_harness PRIVATE user32)
  add_dependencies(srdd_vulkan_harness srDD_Vulkan)
  # The interface checks need no GPU. The render checks exit 77 (skipped) when there is no Vulkan
  # device or nothing to present to, e.g. on CI runners or with the monitor off.
  add_test(NAME srdd_vulkan_interface COMMAND srdd_vulkan_harness --interface --dll $<TARGET_FILE:srDD_Vulkan>)
  add_test(NAME srdd_vulkan_render COMMAND srdd_vulkan_harness --render --dll $<TARGET_FILE:srDD_Vulkan>)
  set_tests_properties(srdd_vulkan_render PROPERTIES SKIP_RETURN_CODE 77)
endif()
