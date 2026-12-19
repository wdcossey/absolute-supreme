// Supreme track viewer (milestone 2 of issue #14). For now: opens an OpenGL 3.3 core window via SDL3
// and checks the game folder. The level renderer is built on src/level and src/model.
//
//   supreme_viewer --game <GAME_DIR>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <string>

#include "core/vfs.hpp"

namespace {

using GlClearColor = void (*)(float, float, float, float);
using GlClear = void (*)(unsigned int);
constexpr unsigned int kGlColorBufferBit = 0x00004000;

int fail(const char* what) {
  std::fprintf(stderr, "%s: %s\n", what, SDL_GetError());
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Supreme viewer", SDL_GetError(), nullptr);
  return 1;
}

}  // namespace

int main(int argc, char** argv) {
  std::string gameDir;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--game" && i + 1 < argc) gameDir = argv[++i];
  }
  if (gameDir.empty()) {
    if (const char* env = SDL_getenv("SUPREME_GAME_DIR")) gameDir = env;
  }

  if (!SDL_Init(SDL_INIT_VIDEO)) return fail("SDL_Init");
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);  // macOS
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

  SDL_Window* window = SDL_CreateWindow("Supreme viewer", 1280, 720, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
  if (!window) return fail("SDL_CreateWindow");
  SDL_GLContext context = SDL_GL_CreateContext(window);
  if (!context) return fail("SDL_GL_CreateContext");
  SDL_GL_SetSwapInterval(1);

  auto glClearColor = reinterpret_cast<GlClearColor>(SDL_GL_GetProcAddress("glClearColor"));
  auto glClear = reinterpret_cast<GlClear>(SDL_GL_GetProcAddress("glClear"));
  if (!glClearColor || !glClear) return fail("OpenGL functions");

  const bool haveData = !gameDir.empty() && supreme::GameFs(gameDir).exists("Data/Levels");
  std::string title = haveData ? "Supreme viewer - " + gameDir : "Supreme viewer - no game folder (--game <dir>)";
  SDL_SetWindowTitle(window, title.c_str());

  bool running = true;
  while (running) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_EVENT_QUIT) running = false;
      if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) running = false;
    }
    glClearColor(0.55f, 0.65f, 0.8f, 1.0f);
    glClear(kGlColorBufferBit);
    SDL_GL_SwapWindow(window);
  }

  SDL_GL_DestroyContext(context);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
