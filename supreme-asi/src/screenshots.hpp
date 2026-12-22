#pragma once
#include <string>
#include <vector>

namespace supreme::screenshots {

// One above the highest number among `names` that read PREFIX + digits + ".tga" (any case), or 0.
int nextNumber(const std::vector<std::string>& names, const std::string& prefix);

// The game numbers its screenshots (F4: images/pic00000.tga ...) and the video-grab cheat's frames
// (images/img00000.tga ...) from 0 at every start and overwrites the older ones (#67). Starts both
// counters after the files that are already there.
void install(const std::wstring& gameDir);

}  // namespace supreme::screenshots
