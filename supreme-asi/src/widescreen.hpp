#pragma once

namespace supreme::widescreen {

struct Options {
  double aspect = 0.0;       // output width / height; <= 4:3 disables the fix
  bool widenOverlays = true; // race HUD: true keeps its proportions, false stretches it as the original did
  bool widenMenus = false;   // menus and loading images are flat 4:3 artwork with nothing drawn beside it,
                             // so widening leaves uncleared bands at the sides; stretched by default
  bool pillarbox = false;    // instead of widening: render everything in a centred 4:3 area with black bars
};

// Hor+ widescreen: every Housemarque scene is set up with a 4:3 view plane
// (u -1..1, v -0.75..0.75). Scene::Set_Plane is wrapped in Supreme_Game.dll and
// Main_Menu.dll so the horizontal extent matches the screen while the vertical view
// stays as designed.
//
// Pillarbox: the planes stay 4:3 and sr.dll's viewport is narrowed to a centred 4:3
// rectangle, with the bars beside it cleared to black once per frame (hooks on
// srGERD::clear / flipFrame as imported by HMG_3DE.dll). Applies to races and menus.
void install(const Options& options);

}  // namespace supreme::widescreen
