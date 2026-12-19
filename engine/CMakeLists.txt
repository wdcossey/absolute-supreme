# Supreme engine: a clean-room, cross-platform reimplementation of Supreme Snowboarding (issue #14).
# It loads the player's own game data; nothing from the game is bundled.
cmake_minimum_required(VERSION 3.25)
project(supreme_engine VERSION 0.1.0 LANGUAGES C CXX)

option(SUPREME_ENGINE_VIEWER "Build the SDL3 track viewer" ON)
option(SUPREME_ENGINE_TESTS "Build the unit tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Static CRT on Windows, like Supreme.asi: no redistributable needed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(cmake/Dependencies.cmake)

# Warnings for our own targets only (dependencies keep their own flags).
function(supreme_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endfunction()

# ---- core: file system, config language, images ------------------------------------------------
add_library(supreme_core STATIC
  src/core/bytes.hpp
  src/core/config.cpp
  src/core/config.hpp
  src/core/image.cpp
  src/core/image.hpp
  src/core/strings.hpp
  src/core/vfs.cpp
  src/core/vfs.hpp
)
target_include_directories(supreme_core PUBLIC src)
target_link_libraries(supreme_core PRIVATE supreme_stb)
supreme_warnings(supreme_core)

# ---- viewer -----------------------------------------------------------------------------------
if(SUPREME_ENGINE_VIEWER)
  add_executable(supreme_viewer
    src/viewer/main.cpp
  )
  target_link_libraries(supreme_viewer PRIVATE supreme_core SDL3::SDL3-static)
  supreme_warnings(supreme_viewer)
  if(WIN32)
    set_target_properties(supreme_viewer PROPERTIES WIN32_EXECUTABLE ON)
  endif()
endif()

# ---- tests ------------------------------------------------------------------------------------
if(SUPREME_ENGINE_TESTS)
  enable_testing()
  add_executable(supreme_tests
    tests/test.hpp
    tests/test_main.cpp
    tests/test_config.cpp
    tests/test_data.cpp
    tests/test_vfs.cpp
  )
  target_link_libraries(supreme_tests PRIVATE supreme_core)
  supreme_warnings(supreme_tests)
  # Unit tests run everywhere. Tests marked [data] also run over a real game folder when the
  # environment variable SUPREME_GAME_DIR points at one; otherwise they are skipped.
  add_test(NAME unit COMMAND supreme_tests)
endif()
