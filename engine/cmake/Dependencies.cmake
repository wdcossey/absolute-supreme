# Third-party code, fetched at configure time and pinned. Both are permissively licensed
# (SDL3: zlib; stb: public domain / MIT) and are linked statically.
include(FetchContent)

# stb_image: PNG/JPEG/TGA decoding (the game ships TGA and JPEG textures).
FetchContent_Declare(stb
  GIT_REPOSITORY https://github.com/nothings/stb.git
  GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7
)
FetchContent_MakeAvailable(stb)
add_library(supreme_stb INTERFACE)
target_include_directories(supreme_stb SYSTEM INTERFACE ${stb_SOURCE_DIR})

# SDL3: window, input, audio, OpenGL context. Only needed for the viewer.
if(SUPREME_ENGINE_VIEWER)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.4.22
    GIT_SHALLOW ON
  )
  FetchContent_MakeAvailable(SDL3)
endif()
