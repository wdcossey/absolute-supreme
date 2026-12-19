
- [ ] Optional 4:3 pillarbox mode ([Display] Widescreen = pillarbox): restrict rendering with sr.dll srGERD::setViewPort(x, y, w, h). dxwrapper DdrawMaintainAspectRatio does not apply to the game's 3D output (tested).
- [ ] OpenGL renderer (--renderer OpenGL --card 0): runs, but the skybox doesn't render and it's buggier than DirectX. There's reportedly a Wine bugfix for the OpenGL path; look it up. Also check whether enable_fog works there (it breaks the ground under DirectX/dxwrapper).
- [ ] Detail settings: test benchmark_mode and the level editor (editable = 1, 'imhotep' debug cheat, press E). Draw distance 600 works fine; enable_fog and ground_detail 5 break the ground.
- [ ] Fog: enable_fog switches the ground to a different draw path (texture lost, flat-shaded triangles) and no fog shows under D3D9, even with the community add-on's fog_start -500 / fog_end 500. Parked.
- [ ] OpenGL black sky = 8-bit palettised sky TGAs (add-on re-saves them as 24-bit). Pure fix: expand palettised TGAs in memory when using OpenGL.
- [ ] Stock bugs the add-on fixes: Alpine Hard/Medium Level_Data point at Easy's Resource_Config.txt; path capitalisation.
- [ ] Pad camera keys (L1/R1 -> F1/F2): race detection and button reads work (logged), but the game ignores the keys. Likely it polls key state per frame and our instant down+up tap falls between polls; the hold-down version is implemented (commit 686a0fa) but untested; retest with a charged pad.

## Long-term: browser port (fun side project)

- [ ] Quick test: run the original in the browser via an x86/Wine-in-WebAssembly emulator (e.g. BoxedWine). Expect it to be slow (x86 emulation + D3D -> WebGL); mainly to see how far it gets.
- [ ] Static recompilation (x86 -> C -> WebAssembly): hard for x86 (indirect jumps, C++ virtual calls), ~40 modules incl. SurRender (sr.dll), ~14,000 functions in Supreme_Game.dll alone; Direct3D 7 / DirectInput / DirectSound / MCI replaced with WebGL / Gamepad API / Web Audio.
- [ ] Engine reimplementation that reads the original data (OpenRCT2-style). Most work, best result. Configs are readable text (much already decoded), models/tracks/animations are .hx/.hms, textures .tga. First milestone: a browser track viewer (load a level, fly the camera). Then board physics, tricks and AI from the decompiled Supreme_Game.dll (Ghidra + RTTI class names).
- Legal: the game's files stay Housemarque's; any port loads the player's own copy (e.g. their disc image), never ships them.
- Suggested order: quick emulator test, then the reimplementation starting with the track viewer.
