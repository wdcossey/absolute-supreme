cmake_minimum_required(VERSION 3.25)
project(srVP LANGUAGES CXX)

# srVP_Modern.dll: a vertex pipeline for sr.dll in SSE2, replacing the 1999 x87 srVP_*.dll at run time
# (sr.dll loads every srVP_*.dll next to it and uses the highest priority). See README.md.

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "sr.dll is a 32-bit DLL: configure with -A Win32")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(SRVP_VERSION "dev" CACHE STRING "Build label written to srVP_Modern.log (CI passes the tag or commit)")
option(SRVP_BUILD_TESTS "Build the comparison harness (srvp_harness.exe, run with ctest)" ON)
set(SRVP_REFERENCE_DIR "" CACHE PATH "Folder with the original srVP_*.dll to compare against (the game folder); empty skips the comparison tests")

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/Version.cmake)
supreme_version_setup("${SRVP_VERSION}")

set(SRVP_WARNINGS /W4 /permissive- /utf-8)
set(SRVP_DEFINES WIN32_LEAN_AND_MEAN NOMINMAX)

add_library(srVP_Modern SHARED
  src/exports.cpp
  src/log.cpp
  src/modern.cpp
  src/modern_arith.cpp
  src/modern_memory.cpp
  src/slot_names.cpp
  src/verify.cpp
  tests/slot_table.cpp
  src/srVP_Modern.def)
target_include_directories(srVP_Modern PRIVATE include src tests)
target_compile_definitions(srVP_Modern PRIVATE ${SRVP_DEFINES})
supreme_version_resource(srVP_Modern srVP_Modern.dll "Absolute Supreme geometry pipeline (SSE2)")
# SSE2 is MSVC's default for x86; spelled out because it is the point of this DLL.
target_compile_options(srVP_Modern PRIVATE ${SRVP_WARNINGS} /arch:SSE2)

if(SRVP_BUILD_TESTS)
  enable_testing()
  add_executable(srvp_harness tests/vp_harness.cpp tests/slot_table.cpp src/slot_names.cpp)
  target_include_directories(srvp_harness PRIVATE include src tests)
  target_compile_definitions(srvp_harness PRIVATE ${SRVP_DEFINES})
  target_compile_options(srvp_harness PRIVATE ${SRVP_WARNINGS})
  add_dependencies(srvp_harness srVP_Modern)
  # Without the originals the comparison cannot run: exit 77 = skipped (CI has no game files).
  # Generic is the reference semantics. PentiumII (x87 + MMX) rounds differently and crashes or overruns
  # for n = 0 in several slots, hence the looser tolerance and --min-n 1.
  set(SRVP_ARGS_Generic "")
  set(SRVP_ARGS_PentiumII --tol 1e-3 --min-n 1)
  foreach(ref Generic PentiumII)
    add_test(NAME srvp_vs_${ref} COMMAND srvp_harness --dll $<TARGET_FILE:srVP_Modern>
             --ref "${SRVP_REFERENCE_DIR}/srVP_${ref}.dll" ${SRVP_ARGS_${ref}})
    set_tests_properties(srvp_vs_${ref} PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()
endif()
