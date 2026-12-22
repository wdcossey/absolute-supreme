#pragma once

namespace supreme::controller {

// Buttons are numbered as Windows shows them (1-based; DualSense: 1 = Square,
// 2 = Cross, 3 = Circle, 4 = Triangle, 5/6 = L1/R1, 7/8 = L2/R2, 9 = Create,
// 10 = Options). 0 = unused.
struct Options {
  bool enabled = true;
  int jump = 2;          // Jump / break trick (keyboard Shift)
  int trick = 3;         // Trick on its own (keyboard Alt)
  bool jumpTricks = true; // the jump button also tricks, as on the original pad
  int boost = 1;         // Sharpen / boost (keyboard Ctrl)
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
