cmake_minimum_required(VERSION 3.25)
project(srDDVulkan LANGUAGES CXX)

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

add_library(srDD_Vulkan SHARED
  src/exports.cpp
  src/vulkan_device.cpp
  src/vk.cpp
  src/log.cpp
  src/srDD_Vulkan.def
)
target_include_directories(srDD_Vulkan PRIVATE include src)
target_link_libraries(srDD_Vulkan PRIVATE Vulkan::Headers user32)
target_compile_definitions(srDD_Vulkan PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(srDD_Vulkan PRIVATE /W4 /permissive- /utf-8)

if(SRDD_VULKAN_BUILD_TESTS)
  enable_testing()
  add_executable(srdd_vulkan_harness tests/harness.cpp)
  target_include_directories(srdd_vulkan_harness PRIVATE include)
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
