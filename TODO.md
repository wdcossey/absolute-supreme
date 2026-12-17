
- [ ] Optional 4:3 pillarbox mode ([Display] Widescreen = pillarbox): restrict rendering with sr.dll srGERD::setViewPort(x, y, w, h). dxwrapper DdrawMaintainAspectRatio does not apply to the game's 3D output (tested).
- [ ] OpenGL renderer (--renderer OpenGL --card 0): runs, but the skybox doesn't render and it's buggier than DirectX. There's reportedly a Wine bugfix for the OpenGL path; look it up. Also check whether enable_fog works there (it breaks the ground under DirectX/dxwrapper).
- [ ] Detail settings: test benchmark_mode and the level editor (editable = 1, 'imhotep' debug cheat, press E). Draw distance 600 works fine; enable_fog and ground_detail 5 break the ground.
