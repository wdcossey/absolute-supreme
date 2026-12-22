#pragma once

namespace supreme::controller {

// Buttons are numbered as Windows shows them (1-based; DualSense: 1 = Square,
// 2 = Cross, 3 = Circle, 4 = Triangle, 5/6 = L1/R1, 7/8 = L2/R2, 9 = Create,
// 10 = Options). 0 = unused.
struct Options {
  bool enabled = true;
  // The names follow the ini keys, which predate knowing what the game does with each button
  // (#66): `jump` is the game's button 2 (keyboard Shift: sharper turns, body position in the
  // air) and `boost` its button 1 (keyboard Ctrl: jump). There is no boost in the game.
  int jump = 2;          // menus: Enter. Race remap: the game's button 2 (Shift; also Alt with jumpTricks)
  int trick = 3;         // menus: Esc. Race remap: Alt (trick) on its own
  bool jumpTricks = true; // race remap: `jump` also sends Alt, as the original pad does
  int boost = 1;         // race remap: the game's button 1 (Ctrl: hold to charge a jump, release to jump)
  int menu = 10;         // Pause / back (Esc)
  int cameraF1 = 5;      // race camera keys, sent only while racing: F1 zooms in (L1), F2 out (R1); 0 = off
  int cameraF2 = 6;
  bool dpad = true;      // D-pad steers and leans like the stick
  bool menus = true;     // pad drives the menus: stick/D-pad = arrows, jump = Enter, trick = Esc
  bool race = false;     // EXPERIMENTAL: remap the pad in races (trick button, boost, D-pad, Options = pause)
  bool gameWinmmPad = false;  // let the game's own winmm pad reader (HMG_Cetsup_Win32) see the pad; it breaks menu navigation
};

// Replaces Supreme.exe's joystick reader (Structure::Joystick_Input::Update) with a
// wrapper; call once from DllMain (Supreme.exe is mapped by then).
void install(const Options& options);

}  // namespace supreme::controller
