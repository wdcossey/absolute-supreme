// Supreme track viewer (milestone 2 of issue #14): loads a level from the player's game folder and
// lets you fly over it.
//
//   supreme_viewer --game <GAME_DIR> [--level village/tracks/easy/day] [--detail 2]
//                  [--screenshot out.png] [--size 1600x900] [--eye x,y,z --look x,y,z]
//                  [--rider NAME] [--trick ID] [--anim-time SECONDS] [--no-ik]
//                  [--replay 0..4|guide] [--replay-time SECONDS]
//                  [--ride] [--ride-input SCRIPT] [--ride-time SECONDS]
//
// --level matches the first level whose "env/type/difficulty/weather" name contains the text
// (case-insensitive). --eye/--look take game coordinates (Y down). --screenshot renders one frame,
// writes it as a PNG and exits. --rider picks the rider standing at the start (player name or
// character folder, e.g. Karl), --trick starts trick 1..16 at once, and --anim-time advances the
// animation by that many seconds before the first frame (so a screenshot can show mid-trick).
// --no-ik starts with the rider's leg IK off. --replay plays the course's Replay_N.dat or Guide.dat
// (on the rider the game uses for it, Vincent or Guide, unless --rider is given) with a chase camera;
// --replay-time jumps to that many seconds into it (for screenshots).
// --ride puts the rider on the physics at the course start: arrows steer (Left / Right) and crouch /
// push (Up) or slow down (Down), Ctrl jumps (hold to charge; arrows while charging pick a spin or
// flip), Shift sharpens the turn and gives air control, Alt is the trick key, Backspace restarts.
// --ride-input scripts the keys instead (physics::InputScript, e.g. "forward@0.2+1,steer=-1@2,jump@5")
// and --ride-time simulates that many seconds before the first frame (for screenshots).
//
// Keys: right mouse drag = look, WASD = move, Q/E = down/up, Shift = fast, Ctrl = slow,
// PageUp/PageDown = previous/next level, Home = back to the start, F fog, H baked shadows,
// K sky, M object meshes, O object markers, P AI paths, G fences, X wireframe, +/- exposure,
// R next rider, T next trick, V rider on/off, I leg IK on/off, Esc = quit.
// Replays: L next replay (Replay_0..4, Guide, off), Space pause, [ / ] slower / faster (one tick back /
// forward while paused), Backspace restart, C chase camera on/off (moving the camera turns it off).
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/image.hpp"
#include "core/strings.hpp"
#include "core/vfs.hpp"
#include "level/discovery.hpp"
#include "level/level.hpp"
#include "render/gl.hpp"
#include "render/math.hpp"
#include "replay/replay.hpp"
#include "physics/control.hpp"
#include "viewer/ride.hpp"
#include "viewer/rider_view.hpp"
#include "viewer/scene.hpp"

using namespace supreme;
using render::Vec3;

namespace {

struct Options {
  std::string gameDir;
  std::string level = "village/tracks/easy/day";
  int detail = 1;
  std::string screenshot;
  int width = 1600, height = 900;
  bool haveEye = false, haveLook = false;
  Vec3 eye, look;  // game coordinates
  std::string rider;
  int trick = 0;
  float animTime = 0;
  bool legIk = true;
  std::string replay;       // "", "0".."4" or "guide"
  float replayTime = 0;
  bool ride = false;
  std::string rideInput;
  float rideTime = 0;
};

// Replay choices: Replay_0..4.dat, then Guide.dat.
constexpr int kGuideChoice = 5;

std::string replayLabel(int choice) { return choice == kGuideChoice ? "Guide" : "Replay_" + std::to_string(choice); }

bool parseVec3(const char* s, Vec3& out) { return std::sscanf(s, "%f,%f,%f", &out.x, &out.y, &out.z) == 3; }

void* glLookup(const char* name) { return reinterpret_cast<void*>(SDL_GL_GetProcAddress(name)); }

int fail(const std::string& message) {
  std::fprintf(stderr, "%s\n", message.c_str());
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Supreme viewer", message.c_str(), nullptr);
  return 1;
}

struct Viewer {
  Options options;
  std::unique_ptr<GameFs> fs;
  std::vector<level::LevelRef> levels;
  int current = -1;
  std::unique_ptr<viewer::Scene> scene;
  std::unique_ptr<viewer::RideSession> ride;  // refers to rider and the level: reset before them
  std::unique_ptr<viewer::RiderView> rider;  // refers to scene->level(): reset before the scene
  int riderIndex = -1;
  bool showRider = true;
  bool legIk = true;
  render::FlyCamera camera;
  viewer::ViewSettings view;
  std::string status;
  int replayChoice = -1;  // -1 none, 0..4 Replay_N, kGuideChoice the guide
  bool chase = true;      // the camera follows a playing replay
  bool chaseReset = true;
  Vec3 chaseDir;          // smoothed horizontal heading (game space)

  bool load(int index) {
    if (levels.empty()) return false;
    index = ((index % static_cast<int>(levels.size())) + static_cast<int>(levels.size())) % static_cast<int>(levels.size());
    try {
      const std::uint64_t t0 = SDL_GetTicks();
      level::Level lvl = level::loadLevel(*fs, levels[static_cast<std::size_t>(index)]);
      auto next = std::make_unique<viewer::Scene>(*fs, std::move(lvl), options.detail);
      ride.reset();
      rider.reset();
      scene = std::move(next);
      loadRider();
      current = index;
      loadReplay();
      resetCamera();
      status = scene->summary();
      std::printf("loaded %s in %llu ms\n", status.c_str(), static_cast<unsigned long long>(SDL_GetTicks() - t0));
      for (const std::string& w : scene->level().warnings) std::printf("  warning: %s\n", w.c_str());
      return true;
    } catch (const std::exception& e) {
      status = levels[static_cast<std::size_t>(index)].name() + ": " + e.what();
      std::fprintf(stderr, "%s\n", status.c_str());
      return false;
    }
  }

  void loadRider() {
    try {
      rider = std::make_unique<viewer::RiderView>(*fs, scene->level());
    } catch (const std::exception& e) {
      std::fprintf(stderr, "rider: %s\n", e.what());
      return;
    }
    bool ok = false;
    if (riderIndex >= 0) ok = rider->select(riderIndex);
    else if (!options.rider.empty()) ok = rider->select(options.rider);
    if (!ok) ok = rider->select(0);
    if (!ok) rider->nextRider();
    rider->setLegIk(legIk);
    startRide();
  }

  // --ride: a physics session on the current rider (again after a rider change).
  void startRide() {
    ride.reset();
    if (!options.ride || !rider || !rider->loaded()) return;
    ride = std::make_unique<viewer::RideSession>(*fs, scene->level(), *rider);
    chaseReset = true;
  }

  void resetCamera() {
    camera.position = scene->startEye();
    camera.lookTowards(scene->startTarget());
    chase = true;
    chaseReset = true;
  }

  replay::CourseReplays courseReplays() const { return replay::findReplays(*fs, scene->level().ref.courseDir()); }

  // Plays replayChoice on the current course (or stops playback when there is none).
  void loadReplay() {
    if (!rider) return;
    if (replayChoice < 0) {
      if (rider->replaying()) rider->setReplay(nullptr);
      return;
    }
    const replay::CourseReplays files = courseReplays();
    const std::string& path =
        replayChoice == kGuideChoice ? files.guide : files.replays[static_cast<std::size_t>(replayChoice)];
    const std::string label = replayLabel(replayChoice);
    std::shared_ptr<const replay::Replay> r;
    if (path.empty()) {
      std::fprintf(stderr, "%s: no %s on this course\n", scene->level().ref.name().c_str(), label.c_str());
    } else {
      try {
        r = std::make_shared<const replay::Replay>(replay::parse(fs->readBytes(path).value_or(std::vector<std::uint8_t>{})));
      } catch (const std::exception& e) {
        std::fprintf(stderr, "%s: %s\n", path.c_str(), e.what());
      }
    }
    // The rider the game puts on it, unless one was picked.
    if (r && riderIndex < 0 && options.rider.empty())
      rider->select(replayChoice == kGuideChoice ? replay::kGuideRider : replay::kGhostRider);
    rider->setReplay(r, label);
    if (r)
      std::printf("replay %s: \"%s\", %zu frames (%.2f s), %zu checkpoints\n", path.c_str(), r->name.c_str(),
                  r->frames.size(), r->duration(), r->checkpoints.size());
    chaseReset = true;
  }

  // L: the next replay this course has, then off.
  void nextReplay() {
    const replay::CourseReplays files = courseReplays();
    for (int step = 1; step <= kGuideChoice + 2; ++step) {
      const int c = (replayChoice + 1 + step) % (kGuideChoice + 2) - 1;  // -1, 0..5
      const bool available = c < 0 || (c == kGuideChoice ? !files.guide.empty() : !files.replays[static_cast<std::size_t>(c)].empty());
      if (!available) continue;
      replayChoice = c;
      loadReplay();
      if (c < 0 && rider && riderIndex < 0 && options.rider.empty()) rider->select(0);
      if (c >= 0) chase = true;
      return;
    }
  }

  // Chase camera behind and above the replay rider, heading smoothed over about a third of a second.
  void updateChase(float dt) {
    if (!rider || !(rider->replaying() || ride) || !chase) return;
    const model::Affine p = rider->placement();
    Vec3 forward{p.r(0, 2), 0.0f, p.r(2, 2)};
    const float len = std::sqrt(forward.x * forward.x + forward.z * forward.z);
    if (len > 1e-3f) forward = forward * (1.0f / len);
    else forward = chaseDir;
    if (chaseReset) {
      chaseDir = forward;
      chaseReset = false;
    } else {
      const float k = 1.0f - std::exp(-dt * 3.0f);
      chaseDir = chaseDir + (forward - chaseDir) * k;
      const float l = std::sqrt(chaseDir.x * chaseDir.x + chaseDir.z * chaseDir.z);
      if (l > 1e-3f) chaseDir = chaseDir * (1.0f / l);
    }
    const Vec3 rider3{p.t.x, p.t.y, p.t.z};
    Vec3 eye = rider3 - chaseDir * 6.5f + Vec3{0, -2.2f, 0};  // Y down: -y is up
    // Behind a rider on a steep slope that point can be inside the hill: keep it above the snow.
    const float clearance = static_cast<float>(scene->level().ground(eye.x, eye.z)) - 1.5f;
    eye.y = std::min(eye.y, clearance);
    const Vec3 target = rider3 + chaseDir * 2.0f + Vec3{0, -0.6f, 0};
    camera.position = render::fromGame(eye.x, eye.y, eye.z);
    camera.lookTowards(render::fromGame(target.x, target.y, target.z));
  }
};

}  // namespace

int main(int argc, char** argv) {
  Options opt;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--game") opt.gameDir = next();
    else if (a == "--level") opt.level = next();
    else if (a == "--detail") opt.detail = std::atoi(next());
    else if (a == "--screenshot") opt.screenshot = next();
    else if (a == "--size") std::sscanf(next(), "%dx%d", &opt.width, &opt.height);
    else if (a == "--eye") opt.haveEye = parseVec3(next(), opt.eye);
    else if (a == "--look") opt.haveLook = parseVec3(next(), opt.look);
    else if (a == "--rider") opt.rider = next();
    else if (a == "--trick") opt.trick = std::atoi(next());
    else if (a == "--anim-time") opt.animTime = static_cast<float>(std::atof(next()));
    else if (a == "--no-ik") opt.legIk = false;
    else if (a == "--replay") opt.replay = next();
    else if (a == "--replay-time") opt.replayTime = static_cast<float>(std::atof(next()));
    else if (a == "--ride") opt.ride = true;
    else if (a == "--ride-input") opt.rideInput = next(), opt.ride = true;
    else if (a == "--ride-time") opt.rideTime = static_cast<float>(std::atof(next())), opt.ride = true;
  }
  if (opt.gameDir.empty()) {
    if (const char* env = SDL_getenv("SUPREME_GAME_DIR")) opt.gameDir = env;
  }

  if (!SDL_Init(SDL_INIT_VIDEO)) return fail(std::string("SDL_Init: ") + SDL_GetError());
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);  // macOS
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
  SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);

  const SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
  SDL_Window* window = SDL_CreateWindow("Supreme viewer", opt.width, opt.height, flags);
  if (!window) return fail(std::string("SDL_CreateWindow: ") + SDL_GetError());
  SDL_GLContext context = SDL_GL_CreateContext(window);
  if (!context) return fail(std::string("OpenGL 3.3: ") + SDL_GetError());
  SDL_GL_SetSwapInterval(1);
  if (const char* missing = gl::load(&glLookup)) return fail(std::string("OpenGL function missing: ") + missing);

  Viewer v;
  v.options = opt;
  v.legIk = opt.legIk;
  if (!opt.replay.empty()) {
    if (equalsIgnoreCase(opt.replay, "guide")) v.replayChoice = kGuideChoice;
    else if (opt.replay.size() == 1 && opt.replay[0] >= '0' && opt.replay[0] <= '4') v.replayChoice = opt.replay[0] - '0';
    else return fail("--replay takes 0..4 or guide");
  }
  std::optional<physics::InputScript> script;
  if (!opt.rideInput.empty()) {
    std::string error;
    script = physics::InputScript::parse(opt.rideInput, error);
    if (!script) return fail("--ride-input: " + error);
  }
  if (opt.gameDir.empty()) return fail("No game folder. Start with --game <folder with Supreme.exe> or set SUPREME_GAME_DIR.");
  v.fs = std::make_unique<GameFs>(opt.gameDir);
  v.levels = level::findLevels(*v.fs);
  if (v.levels.empty()) return fail("No levels found under " + opt.gameDir + "/Data/Levels. Is this a full install?");
  int first = 0;
  const std::string wanted = toLowerAscii(opt.level);
  for (std::size_t i = 0; i < v.levels.size(); ++i) {
    if (toLowerAscii(v.levels[i].name()).find(wanted) != std::string::npos) {
      first = static_cast<int>(i);
      break;
    }
  }
  if (!v.load(first)) return fail(v.status);
  if (opt.haveEye) v.camera.position = render::fromGame(opt.eye.x, opt.eye.y, opt.eye.z);
  if (opt.haveLook) v.camera.lookTowards(render::fromGame(opt.look.x, opt.look.y, opt.look.z));
  if (opt.haveEye || opt.haveLook) v.chase = false;
  // Keys for one ride tick: the script, else the keyboard.
  auto rideKeys = [&](double seconds) {
    if (script) return script->at(seconds);
    const bool* k = SDL_GetKeyboardState(nullptr);
    physics::Keys keys;
    keys.sharpen = k[SDL_SCANCODE_LSHIFT] || k[SDL_SCANCODE_RSHIFT];
    keys.jump = k[SDL_SCANCODE_LCTRL] || k[SDL_SCANCODE_RCTRL];
    keys.trick = k[SDL_SCANCODE_LALT] || k[SDL_SCANCODE_RALT];
    keys.left = k[SDL_SCANCODE_LEFT];
    keys.right = k[SDL_SCANCODE_RIGHT];
    keys.forward = k[SDL_SCANCODE_UP];
    keys.backward = k[SDL_SCANCODE_DOWN];
    return keys;
  };
  if (v.ride) {
    const long long ticks = std::llround(static_cast<double>(opt.rideTime) / physics::kTickSeconds);
    for (long long i = 0; i < ticks && v.ride; ++i) v.ride->tick(rideKeys(v.ride->seconds()));
    v.updateChase(10.0f);
    std::printf("%s\n", v.ride->status().c_str());
  } else if (v.rider) {
    if (v.rider->replaying()) {
      v.rider->seekReplay(opt.replayTime);
    } else {
      if (opt.trick > 0) v.rider->playTrick(opt.trick);
      for (float t = 0; t < opt.animTime; t += 0.25f) v.rider->advance(std::min(0.25f, opt.animTime - t));
    }
  }

  bool running = true, mouseLook = false;
  std::uint64_t last = SDL_GetTicksNS(), fpsTimer = last;
  int frames = 0;
  float fps = 0;
  double ridePending = 0;
  while (running) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      switch (e.type) {
        case SDL_EVENT_QUIT: running = false; break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
          if (e.button.button == SDL_BUTTON_RIGHT) {
            mouseLook = true;
            v.chase = false;
            SDL_SetWindowRelativeMouseMode(window, true);
          }
          break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
          if (e.button.button == SDL_BUTTON_RIGHT) {
            mouseLook = false;
            SDL_SetWindowRelativeMouseMode(window, false);
          }
          break;
        case SDL_EVENT_MOUSE_MOTION:
          if (mouseLook) v.camera.look(-e.motion.xrel * 0.0035f, -e.motion.yrel * 0.0035f);
          break;
        case SDL_EVENT_KEY_DOWN:
          switch (e.key.key) {
            case SDLK_ESCAPE: running = false; break;
            case SDLK_PAGEDOWN: v.load(v.current + 1); break;
            case SDLK_PAGEUP: v.load(v.current - 1); break;
            case SDLK_HOME: v.resetCamera(); break;
            case SDLK_L: v.nextReplay(); break;
            case SDLK_C:
              v.chase = !v.chase;
              v.chaseReset = true;
              break;
            case SDLK_SPACE: if (v.rider) v.rider->setReplayPaused(!v.rider->replayPaused()); break;
            case SDLK_BACKSPACE:
              if (v.ride) v.ride->restart();
              else if (v.rider) v.rider->seekReplay(0);
              break;
            case SDLK_LEFTBRACKET:
              if (v.rider && v.rider->replayPaused()) v.rider->stepReplay(-1);
              else if (v.rider) v.rider->setReplaySpeed(v.rider->replaySpeed() * 0.5f);
              break;
            case SDLK_RIGHTBRACKET:
              if (v.rider && v.rider->replayPaused()) v.rider->stepReplay(1);
              else if (v.rider) v.rider->setReplaySpeed(v.rider->replaySpeed() * 2.0f);
              break;
            case SDLK_F: v.view.fog = !v.view.fog; break;
            case SDLK_H: v.view.shadows = !v.view.shadows; break;
            case SDLK_O: v.view.markers = !v.view.markers; break;
            case SDLK_M: v.view.objects = !v.view.objects; break;
            case SDLK_K: v.view.sky = !v.view.sky; break;
            case SDLK_P: v.view.aiPaths = !v.view.aiPaths; break;
            case SDLK_G: v.view.fences = !v.view.fences; break;
            case SDLK_X: v.view.wireframe = !v.view.wireframe; break;
            case SDLK_EQUALS: case SDLK_KP_PLUS: v.view.exposure *= 1.1f; break;
            case SDLK_MINUS: case SDLK_KP_MINUS: v.view.exposure /= 1.1f; break;
            case SDLK_R:
              if (v.rider) {
                v.rider->nextRider();
                v.riderIndex = v.rider->current();
                v.startRide();
              }
              break;
            case SDLK_T: if (v.rider) v.rider->nextTrick(); break;
            case SDLK_V: v.showRider = !v.showRider; break;
            case SDLK_I:
              v.legIk = !v.legIk;
              if (v.rider) v.rider->setLegIk(v.legIk);
              break;
            default: break;
          }
          break;
        default: break;
      }
    }

    const std::uint64_t now = SDL_GetTicksNS();
    const float dt = static_cast<float>(now - last) * 1e-9f;
    last = now;
    const bool* keys = SDL_GetKeyboardState(nullptr);
    float speed = 40.0f;
    if (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]) speed *= 5.0f;
    if (keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL]) speed *= 0.2f;
    Vec3 move;
    if (keys[SDL_SCANCODE_W]) move += v.camera.forward();
    if (keys[SDL_SCANCODE_S]) move += -v.camera.forward();
    if (keys[SDL_SCANCODE_D]) move += v.camera.right();
    if (keys[SDL_SCANCODE_A]) move += -v.camera.right();
    if (keys[SDL_SCANCODE_E]) move += Vec3{0, 1, 0};
    if (keys[SDL_SCANCODE_Q]) move += Vec3{0, -1, 0};
    if (move.x != 0 || move.y != 0 || move.z != 0) v.chase = false;
    if (v.ride && opt.screenshot.empty()) {
      // The physics at its fixed 100 Hz, at most a quarter of a second per frame.
      ridePending = std::min(ridePending + static_cast<double>(dt), 0.25);
      while (ridePending >= physics::kTickSeconds) {
        v.ride->tick(rideKeys(v.ride->seconds()));
        ridePending -= physics::kTickSeconds;
      }
    }
    v.camera.position += move * (speed * dt);

    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    gl::Viewport(0, 0, w, h);
    const Vec3 clear = v.scene->clearColor();
    gl::ClearColor(clear.x, clear.y, clear.z, 1.0f);
    gl::Clear(gl::COLOR_BUFFER_BIT | gl::DEPTH_BUFFER_BIT);
    const render::Mat4 proj = render::Mat4::perspective(v.camera.fovY, h > 0 ? static_cast<float>(w) / static_cast<float>(h) : 1.0f, 0.5f, 6000.0f);
    // A screenshot shows exactly --anim-time / --replay-time.
    if (v.rider && opt.screenshot.empty()) v.rider->advance(dt);
    v.updateChase(dt);
    v.scene->draw(proj, v.camera.view(), v.camera.position, v.view);
    if (v.rider && v.showRider) v.rider->draw(proj * v.camera.view(), v.scene->lighting(v.camera.position, v.view));

    if (!opt.screenshot.empty()) {
      std::vector<std::uint8_t> pixels(static_cast<std::size_t>(w) * h * 4);
      gl::PixelStorei(gl::PACK_ALIGNMENT, 1);
      gl::ReadPixels(0, 0, w, h, gl::RGBA, gl::UNSIGNED_BYTE, pixels.data());
      std::vector<std::uint8_t> flipped(pixels.size());
      for (int y = 0; y < h; ++y)
        std::copy_n(pixels.data() + static_cast<std::size_t>(h - 1 - y) * w * 4, static_cast<std::size_t>(w) * 4,
                    flipped.data() + static_cast<std::size_t>(y) * w * 4);
      const bool ok = writePng(opt.screenshot, w, h, flipped.data());
      std::printf("%s %s\n", ok ? "wrote" : "could not write", opt.screenshot.c_str());
      running = false;
    }
    SDL_GL_SwapWindow(window);

    ++frames;
    if (now - fpsTimer > 500'000'000ULL) {
      fps = static_cast<float>(frames) * 1e9f / static_cast<float>(now - fpsTimer);
      frames = 0;
      fpsTimer = now;
      const Vec3 p = v.camera.position;
      char title[768];
      std::snprintf(title, sizeof title, "Supreme viewer | %s | %s | %.0f fps | game x %.0f y %.0f z %.0f | PgUp/PgDn level, R/T rider/trick, L replay, RMB look, WASD/QE",
                    v.status.c_str(), v.ride ? v.ride->status().c_str() : v.rider ? v.rider->status().c_str() : "no rider", static_cast<double>(fps),
                    static_cast<double>(p.x), static_cast<double>(-p.y), static_cast<double>(-p.z));
      SDL_SetWindowTitle(window, title);
    }
  }

  v.ride.reset();
  v.rider.reset();
  v.scene.reset();
  SDL_GL_DestroyContext(context);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
