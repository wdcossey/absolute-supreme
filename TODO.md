
- [ ] Optional 4:3 pillarbox mode ([Display] Widescreen = pillarbox): restrict rendering with sr.dll srGERD::setViewPort(x, y, w, h). dxwrapper DdrawMaintainAspectRatio does not apply to the game's 3D output (tested).
- [ ] OpenGL renderer (--renderer OpenGL --card 0): runs, but the skybox doesn't render and it's buggier than DirectX. There's reportedly a Wine bugfix for the OpenGL path; look it up. Also check whether enable_fog works there (it breaks the ground under DirectX/dxwrapper).
- [ ] Detail settings: test benchmark_mode and the level editor (editable = 1, 'imhotep' debug cheat, press E). Draw distance 600 works fine; enable_fog and ground_detail 5 break the ground.
- [ ] Fog: enable_fog switches the ground to a different draw path (texture lost, flat-shaded triangles) and no fog shows under D3D9, even with the community add-on's fog_start -500 / fog_end 500. Parked.
- [ ] OpenGL black sky = 8-bit palettised sky TGAs (add-on re-saves them as 24-bit). Pure fix: expand palettised TGAs in memory when using OpenGL.
- [ ] Stock bugs the add-on fixes: Alpine Hard/Medium Level_Data point at Easy's Resource_Config.txt; path capitalisation.
- [ ] Pad camera keys (L1/R1 -> F1/F2): race detection and button reads work (logged), but the game ignores the keys. Likely it polls key state per frame and our instant down+up tap falls between polls; hold the key down while the button is held, then retest.
