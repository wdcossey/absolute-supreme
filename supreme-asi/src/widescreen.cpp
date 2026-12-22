#include "widescreen.hpp"

#include <windows.h>

#include <array>
#include <cmath>
#include <map>
#include <string>

#include "iat.hpp"
#include "log.hpp"

namespace supreme::widescreen {
namespace {

constexpr const char* kSetPlane = "?Set_Plane@Scene@Threedee_Engine@Housemarque@@QAIXMMMMM@Z";
constexpr const char* kSceneCtor = "??0Scene@Threedee_Engine@Housemarque@@QAE@PBDPAVEngine@12@@Z";
constexpr double kDesignAspect = 4.0 / 3.0;

// Scene::Set_Plane is __fastcall (this in ecx, the five floats on the stack, callee pops);
// the constructor is __thiscall, which a __fastcall with an unused edx matches.
// The plane is a rectangle (left, bottom, right, top) followed by its distance.
using SetPlaneFn = void(__fastcall*)(void* scene, void* edx, float minU, float minV, float maxU, float maxV,
                                     float distance);
using SceneCtorFn = void*(__fastcall*)(void* scene, void* edx, const char* name, void* engine);

SetPlaneFn g_setPlane = nullptr;
SceneCtorFn g_sceneCtor = nullptr;
Options g_options;
double g_scale = 1.0;
std::map<void*, std::string> g_sceneNames;  // scenes made by Supreme_Game.dll; the menu's are unnamed
// The last plane logged per scene name. The menus call Set_Plane every frame, so log only changes.
std::map<std::string, std::array<float, 4>> g_loggedPlanes;

bool planeChanged(const std::string& name, float minU, float minV, float maxU, float maxV) {
  const std::array<float, 4> plane{minU, minV, maxU, maxV};
  auto [it, inserted] = g_loggedPlanes.try_emplace(name, plane);
  if (inserted) return true;
  if (it->second == plane) return false;
  it->second = plane;
  return true;
}

bool isOverlay(const std::string& name) { return name == "overlay_scene"; }
bool isFlatImage(const std::string& name) { return name == "menu" || name == "image_scene"; }

void* __fastcall sceneCtorHook(void* scene, void* edx, const char* name, void* engine) {
  void* result = g_sceneCtor(scene, edx, name, engine);
  g_sceneNames[scene] = name ? name : "";
  return result;
}

void __fastcall setPlaneHook(void* scene, void* edx, float minU, float minV, float maxU, float maxV, float distance) {
  const auto it = g_sceneNames.find(scene);
  const std::string name = it != g_sceneNames.end() ? it->second : "menu";
  const float width = maxU - minU;
  const float height = maxV - minV;
  const bool designedFor4x3 = height > 0 && std::fabs(width / height - kDesignAspect) < 0.01;
  const bool log = planeChanged(name, minU, minV, maxU, maxV);
  bool widen = designedFor4x3;
  if (isOverlay(name)) widen = widen && g_options.widenOverlays;
  if (isFlatImage(name)) widen = widen && g_options.widenMenus;

  if (widen) {
    const float centre = (minU + maxU) * 0.5f;
    const float half = static_cast<float>(width * 0.5 * g_scale);
    if (log) {
      SLOG("widescreen: %s plane u %.3f..%.3f -> %.3f..%.3f (v %.3f..%.3f)", name.c_str(), minU, maxU, centre - half,
           centre + half, minV, maxV);
    }
    minU = centre - half;
    maxU = centre + half;
  } else if (log) {
    SLOG("widescreen: %s plane u %.3f..%.3f v %.3f..%.3f left as is", name.c_str(), minU, maxU, minV, maxV);
  }
  g_setPlane(scene, edx, minU, minV, maxU, maxV, distance);
}

// ---- Pillarbox -------------------------------------------------------------------------
//
// How sr.dll (the Surrender renderer under HMG_3DE) handles the screen rectangles, from
// static analysis of the shipped DLLs:
// - srGERD keeps a viewport (+0x1638) and a scissor (+0x1628). openWindowInternal sets both
//   to the full window; after that only setViewPort / setScissor change them, and nothing in
//   the game calls either (no imports, no internal callers). So a viewport we set stays until
//   the window is opened again (mode change), and we re-check it on every clear.
// - setViewPort only marks the view state dirty; the next clear / draw applies it to the
//   driver (srDD::setViewPort), which also derives its screen mapping from it. The projection
//   comes from the scene planes alone, so 4:3 planes in a 4:3 viewport give the original image.
// - srDD_DirectX7 sets the D3D viewport to viewport intersected with scissor, and its clear clears the
//   *scissor* rectangle, not the viewport. The game never clears colour in normal play
//   (Scene::Begin_Frame clears depth only), which is why widened menus show leftovers. So the
//   bars are cleared here: scissor = one bar, clear colour = black, clear colour buffer.
// - Scene::Begin_Frame calls srGERD::clear before each scene is drawn and Scene::End_Frame
//   calls flipFrame, both through HMG_3DE.dll's imports, which is where the hooks sit.

constexpr const char* kSrClear = "?clear@srGERD@@QAEXABV?$srFlags@W4e_buffer@srGERD@@@@@Z";
constexpr const char* kSrFlipFrame = "?flipFrame@srGERD@@QAEXXZ";
constexpr unsigned kClearColor = 1;  // srGERD::e_buffer bits: 1 colour, 2 depth, 4 accum, 8 stencil

// srGERD methods are __thiscall; a __fastcall with an unused edx matches.
using SrClearFn = void(__fastcall*)(void* gerd, void* edx, const unsigned* buffers);
using SrVoidFn = void(__fastcall*)(void* gerd, void* edx);
using SrIntFn = long(__fastcall*)(void* gerd, void* edx);
using SrSetRectFn = void(__fastcall*)(void* gerd, void* edx, unsigned long x, unsigned long y, unsigned long w,
                                      unsigned long h);
using SrGetRectFn = void(__fastcall*)(void* gerd, void* edx, unsigned long* x, unsigned long* y, unsigned long* w,
                                      unsigned long* h);
using SrColorFn = void(__fastcall*)(void* gerd, void* edx, float* rgba);  // get or set (srVector4T<float>&)

struct SrGerd {
  SrClearFn clear = nullptr;  // original, as HMG_3DE imported it
  SrVoidFn flipFrame = nullptr;
  SrIntFn isWindowOpen = nullptr, getWidth = nullptr, getHeight = nullptr;
  SrSetRectFn setViewPort = nullptr, setScissor = nullptr;
  SrGetRectFn getViewPort = nullptr, getScissor = nullptr;
  SrColorFn getClearColor = nullptr, setClearColor = nullptr;
};

struct Rect {
  unsigned long x = 0, y = 0, w = 0, h = 0;
  bool operator==(const Rect&) const = default;
};

SrGerd g_sr;
bool g_barsPending = true;  // set by every flip: the next clear also blacks out the bars
Rect g_loggedView;

// The largest centred 4:3 rectangle, plus the two bars beside (or above and below) it.
// Returns false when the screen is 4:3 already (within a pixel).
bool fit4x3(long width, long height, Rect& view, Rect (&bars)[2]) {
  if (width <= 0 || height <= 0) return false;
  const auto w = static_cast<unsigned long>(width), h = static_cast<unsigned long>(height);
  const auto fitW = static_cast<unsigned long>(std::lround(h * kDesignAspect));
  if (fitW + 1 < w) {  // wider than 4:3: bars left and right
    view = {(w - fitW) / 2, 0, fitW, h};
    bars[0] = {0, 0, view.x, h};
    bars[1] = {view.x + fitW, 0, w - view.x - fitW, h};
    return true;
  }
  const auto fitH = static_cast<unsigned long>(std::lround(w / kDesignAspect));
  if (fitH + 1 < h) {  // narrower (5:4): bars top and bottom
    view = {0, (h - fitH) / 2, w, fitH};
    bars[0] = {0, 0, w, view.y};
    bars[1] = {0, view.y + fitH, w, h - view.y - fitH};
    return true;
  }
  return false;
}

Rect currentViewPort(void* gerd) {
  Rect r;
  g_sr.getViewPort(gerd, nullptr, &r.x, &r.y, &r.w, &r.h);
  return r;
}

void setViewPort(void* gerd, const Rect& r) { g_sr.setViewPort(gerd, nullptr, r.x, r.y, r.w, r.h); }

void __fastcall srClearHook(void* gerd, void* edx, const unsigned* buffers) {
  if (!g_sr.isWindowOpen(gerd, nullptr)) {
    g_sr.clear(gerd, edx, buffers);
    return;
  }
  const long width = g_sr.getWidth(gerd, nullptr);
  const long height = g_sr.getHeight(gerd, nullptr);
  Rect view;
  Rect bars[2];
  if (!fit4x3(width, height, view, bars)) {
    g_sr.clear(gerd, edx, buffers);
    return;
  }
  if (!(view == g_loggedView)) {
    g_loggedView = view;
    SLOG("widescreen: pillarbox %ldx%ld -> 4:3 viewport %lu,%lu %lux%lu", width, height, view.x, view.y, view.w,
         view.h);
  }
  // The bars need the game's clear to apply the full-screen viewport first (below), and
  // srGERD::clear applies pending view state only when it has buffers to clear.
  if (!g_barsPending || !buffers || *buffers == 0) {
    if (!(currentViewPort(gerd) == view)) setViewPort(gerd, view);
    g_sr.clear(gerd, edx, buffers);
    return;
  }
  if (g_sr.flipFrame) g_barsPending = false;  // without the flip hook: every clear

  // srDD_DirectX7 sets the D3D viewport to viewport intersected with scissor, so the viewport goes back to
  // full screen first: a bar scissor against the 4:3 viewport would give a zero-width D3D
  // viewport. The game's own clear (depth, over the full scissor as always) applies it.
  setViewPort(gerd, {0, 0, static_cast<unsigned long>(width), static_cast<unsigned long>(height)});
  g_sr.clear(gerd, edx, buffers);

  Rect scissor;
  g_sr.getScissor(gerd, nullptr, &scissor.x, &scissor.y, &scissor.w, &scissor.h);
  float clearColor[4] = {};
  g_sr.getClearColor(gerd, nullptr, clearColor);
  float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
  g_sr.setClearColor(gerd, nullptr, black);
  for (const Rect& bar : bars) {
    if (bar.w == 0 || bar.h == 0) continue;
    g_sr.setScissor(gerd, nullptr, bar.x, bar.y, bar.w, bar.h);
    g_sr.clear(gerd, edx, &kClearColor);
  }
  g_sr.setScissor(gerd, nullptr, scissor.x, scissor.y, scissor.w, scissor.h);
  g_sr.setClearColor(gerd, nullptr, clearColor);
  setViewPort(gerd, view);  // applied before the scene's first draw
}

void __fastcall srFlipFrameHook(void* gerd, void* edx) {
  g_barsPending = true;
  g_sr.flipFrame(gerd, edx);
}

template <typename Fn>
bool resolve(HMODULE module, const char* name, Fn& fn) {
  fn = reinterpret_cast<Fn>(GetProcAddress(module, name));
  if (!fn) SLOG("widescreen: pillarbox: sr.dll has no %s", name);
  return fn != nullptr;
}

void installPillarbox() {
  HMODULE sr = GetModuleHandleA("sr.dll");
  HMODULE engine = GetModuleHandleA("HMG_3DE.dll");
  if (!sr || !engine) {
    SLOG("widescreen: pillarbox: sr.dll / HMG_3DE.dll not loaded, staying off");
    return;
  }
  bool ok = resolve(sr, "?isWindowOpen@srGERD@@QBEHXZ", g_sr.isWindowOpen);
  ok &= resolve(sr, "?getWidth@srGERD@@QBEJXZ", g_sr.getWidth);
  ok &= resolve(sr, "?getHeight@srGERD@@QBEJXZ", g_sr.getHeight);
  ok &= resolve(sr, "?setViewPort@srGERD@@QAEXKKKK@Z", g_sr.setViewPort);
  ok &= resolve(sr, "?getViewPort@srGERD@@QBEXAAK000@Z", g_sr.getViewPort);
  ok &= resolve(sr, "?setScissor@srGERD@@QAEXKKKK@Z", g_sr.setScissor);
  ok &= resolve(sr, "?getScissor@srGERD@@QBEXAAK000@Z", g_sr.getScissor);
  ok &= resolve(sr, "?getClearColor@srGERD@@QBEXAAV?$srVector4T@M@@@Z", g_sr.getClearColor);
  ok &= resolve(sr, "?setClearColor@srGERD@@QAEXABV?$srVector4T@M@@@Z", g_sr.setClearColor);
  if (!ok) {
    SLOG("widescreen: pillarbox: unexpected sr.dll, staying off");
    return;
  }

  void* clear = patchImport(engine, "sr.dll", kSrClear, reinterpret_cast<void*>(&srClearHook));
  if (!clear) {
    SLOG("widescreen: pillarbox: HMG_3DE.dll does not import srGERD::clear, staying off");
    return;
  }
  g_sr.clear = reinterpret_cast<SrClearFn>(clear);
  if (void* flip = patchImport(engine, "sr.dll", kSrFlipFrame, reinterpret_cast<void*>(&srFlipFrameHook))) {
    g_sr.flipFrame = reinterpret_cast<SrVoidFn>(flip);
  } else {
    // Without the flip hook the bars would be cleared only once; keep clearing them every time.
    SLOG("widescreen: pillarbox: flipFrame not hooked, clearing the bars on every clear");
  }
  SLOG("widescreen: pillarbox (4:3 view planes, 4:3 viewport, black bars); races and menus");
}

}  // namespace

void install(const Options& options) {
  if (options.pillarbox) {
    installPillarbox();
    return;
  }
  if (options.aspect <= kDesignAspect + 0.01) {
    SLOG("widescreen: off (aspect %.3f)", options.aspect);
    return;
  }
  g_options = options;
  g_scale = options.aspect / kDesignAspect;

  int hooked = 0;
  for (const char* module : {"Supreme_Game.dll", "Main_Menu.dll"}) {
    HMODULE handle = GetModuleHandleA(module);
    if (!handle) continue;
    if (void* original = patchImport(handle, "HMG_3DE.dll", kSetPlane, reinterpret_cast<void*>(&setPlaneHook))) {
      g_setPlane = reinterpret_cast<SetPlaneFn>(original);
      ++hooked;
    }
  }
  if (HMODULE game = GetModuleHandleA("Supreme_Game.dll")) {
    if (void* original = patchImport(game, "HMG_3DE.dll", kSceneCtor, reinterpret_cast<void*>(&sceneCtorHook))) {
      g_sceneCtor = reinterpret_cast<SceneCtorFn>(original);
    }
  }
  SLOG("widescreen: aspect %.4f (x%.4f horizontally), %d module(s) hooked, HUD %s, menus %s", options.aspect,
       g_scale, hooked, options.widenOverlays ? "keep" : "stretch", options.widenMenus ? "keep" : "stretch");
}

}  // namespace supreme::widescreen
