#pragma once

namespace supreme::widescreen {

struct Options {
  double aspect = 0.0;       // output width / height; <= 4:3 disables the fix
  bool widenOverlays = true; // HUD / loading images: true keeps their proportions (centred),
                             // false stretches them across the screen as the original did
};

// Hor+ widescreen: every Housemarque scene is set up with a 4:3 view plane
// (u -1..1, v -0.75..0.75). Scene::Set_Plane is wrapped in Supreme_Game.dll and
// Main_Menu.dll so the horizontal extent matches the screen while the vertical view
// stays as designed.
void install(const Options& options);

}  // namespace supreme::widescreen
