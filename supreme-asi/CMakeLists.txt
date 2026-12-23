cmake_minimum_required(VERSION 3.25)
project(SupremeAsi LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Supreme Snowboarding is a 32-bit game: configure with -A Win32")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(SUPREME_VERSION "dev" CACHE STRING "Build label written to Supreme.log (CI passes the tag or commit)")
set(SUPREME_GAME_DIR "" CACHE PATH "Optional: copy Supreme.asi and a default Supreme.ini here after each build")
option(SUPREME_BUILD_TESTS "Build the unit tests (supreme_tests.exe, run with ctest); not part of the package" ON)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/Version.cmake)
supreme_version_setup("${SUPREME_VERSION}")

add_library(Supreme SHARED
  src/dllmain.cpp
  src/log.cpp
  src/file_versions.cpp
  src/config.cpp
  src/iat.cpp
  src/dinput_filter.cpp
  src/joystick_format.cpp
  src/dialog_skip.cpp
  src/cmdline.cpp
  src/file_redirect.cpp
  src/config_merge.cpp
  src/stock_fixes.cpp
  src/instant_play.cpp
  src/benchmark.cpp
  src/replay.cpp
  src/screenshots.cpp
  src/timer_fix.cpp
  src/widescreen.cpp
  src/controller.cpp
  src/engine_log.cpp
  src/game_config.cpp
  src/renderer.cpp
  src/vulkan_window.cpp
  src/profiler.cpp
  src/crash_report.cpp
)
set_target_properties(Supreme PROPERTIES PREFIX "" SUFFIX ".asi" OUTPUT_NAME "Supreme")
target_compile_definitions(Supreme PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX DIRECTINPUT_VERSION=0x0500)
target_link_libraries(Supreme PRIVATE dxguid shell32 psapi version)
supreme_version_resource(Supreme Supreme.asi "Absolute Supreme: fixes for Supreme Snowboarding")
target_compile_options(Supreme PRIVATE /W4 /permissive- /utf-8)

if(SUPREME_GAME_DIR)
  add_custom_command(TARGET Supreme POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:Supreme> "${SUPREME_GAME_DIR}/Supreme.asi"
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR}/Supreme.ini -DDST=${SUPREME_GAME_DIR}/Supreme.ini
            -P ${CMAKE_SOURCE_DIR}/cmake/copy_if_missing.cmake
    COMMENT "Deploying Supreme.asi to ${SUPREME_GAME_DIR}")
endif()

# Unit tests for the parts that run without the game (config merging, stock fixes, command line).
# A separate executable: Supreme.asi is built exactly the same with or without it.
if(SUPREME_BUILD_TESTS)
  enable_testing()
  add_executable(supreme_tests
    tests/tests.cpp
    src/config_merge.cpp
    src/stock_fixes.cpp
    src/cmdline.cpp
    src/benchmark.cpp
    src/replay.cpp
    src/screenshots.cpp
    src/timer_fix.cpp
    src/iat.cpp
    src/log.cpp
    src/file_versions.cpp
    src/joystick_format.cpp
    src/game_config.cpp
    src/renderer.cpp
  )
  target_include_directories(supreme_tests PRIVATE src)
  target_compile_definitions(supreme_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX DIRECTINPUT_VERSION=0x0500)
  target_link_libraries(supreme_tests PRIVATE shell32 dxguid version)
  target_compile_options(supreme_tests PRIVATE /W4 /permissive- /utf-8)
  add_test(NAME supreme_tests COMMAND supreme_tests)
endif()
