cmake_minimum_required(VERSION 3.25)
project(SupremeLoader LANGUAGES CXX)

# dinput.dll: loads Supreme.asi at process start and passes DirectInput on to Windows. See README.md.

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Supreme Snowboarding is a 32-bit game: configure with -A Win32")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(LOADER_VERSION "dev" CACHE STRING "Build label in the file's properties (CI passes the tag or commit)")
option(LOADER_BUILD_TESTS "Build the loader's test (run with ctest)" ON)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/Version.cmake)
supreme_version_setup("${LOADER_VERSION}")

add_library(dinput SHARED src/loader.cpp src/dinput.def)
target_compile_definitions(dinput PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(dinput PRIVATE /W4 /permissive- /utf-8)
supreme_version_resource(dinput dinput.dll "Absolute Supreme loader")

if(LOADER_BUILD_TESTS)
  enable_testing()
  # A stand-in Supreme.asi and a program that imports DINPUT.dll statically, as HMG_Cetsup_DI.dll does,
  # in a folder with the built dinput.dll.
  set(stage ${CMAKE_CURRENT_BINARY_DIR}/test/$<CONFIG>)
  add_library(loader_test_plugin SHARED tests/plugin.cpp)
  set_target_properties(loader_test_plugin PROPERTIES PREFIX "" OUTPUT_NAME "Supreme" SUFFIX ".asi"
                        RUNTIME_OUTPUT_DIRECTORY ${stage} PDB_OUTPUT_DIRECTORY ${stage}/plugin)
  add_executable(loader_test tests/loader_test.cpp)
  set_target_properties(loader_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${stage})
  target_link_libraries(loader_test PRIVATE dinput dxguid)
  foreach(target loader_test_plugin loader_test)
    target_compile_definitions(${target} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX DIRECTINPUT_VERSION=0x0500)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
  endforeach()
  add_dependencies(loader_test loader_test_plugin)
  add_custom_command(TARGET loader_test POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:dinput> ${stage})
  add_test(NAME loader COMMAND loader_test)
endif()
