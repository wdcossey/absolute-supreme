#include "widescreen.hpp"

#include <windows.h>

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
  bool widen = designedFor4x3;
  if (isOverlay(name)) widen = widen && g_options.widenOverlays;
  if (isFlatImage(name)) widen = widen && g_options.widenMenus;

  if (widen) {
    const float centre = (minU + maxU) * 0.5f;
    const float half = static_cast<float>(width * 0.5 * g_scale);
    SLOG("widescreen: %s plane u %.3f..%.3f -> %.3f..%.3f (v %.3f..%.3f)", name.c_str(), minU, maxU, centre - half,
         centre + half, minV, maxV);
    minU = centre - half;
    maxU = centre + half;
  } else {
    SLOG("widescreen: %s plane u %.3f..%.3f v %.3f..%.3f left as is", name.c_str(), minU, maxU, minV, maxV);
  }
  g_setPlane(scene, edx, minU, minV, maxU, maxV, distance);
}

}  // namespace

void install(const Options& options) {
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
