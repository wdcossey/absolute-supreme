#pragma once
// Level discovery. A playable variant is a folder
//   Data/Levels/<env>/<type>/<difficulty>/<weather>/Level_Data.txt
// envs Village, Alpine, Forest, PRACTICE, SPECIAL; types Tracks, HALFPIPE, RAMP; difficulties Easy,
// Medium, Hard; weathers day, night, sunset, cloudy. The stock install has 68 variants (17 courses).
// The data spells these in mixed case; LevelRef keeps the real on-disk names.
#include <string>
#include <vector>

#include "core/vfs.hpp"

namespace supreme::level {

struct LevelRef {
  std::string env, type, difficulty, weather;

  // "Data/Levels/<env>/<type>/<difficulty>": Object_Data.txt, AI_Paths/, map.tga live here.
  std::string courseDir() const;
  std::string levelDataPath() const;   // <course>/<weather>/Level_Data.txt
  std::string objectDataPath() const;  // <course>/Object_Data.txt
  std::string aiPathsDir() const;      // <course>/AI_Paths
  std::string name() const;            // "<env>/<type>/<difficulty>/<weather>"

  bool operator==(const LevelRef&) const = default;
};

// Every variant under Data/Levels, sorted case-insensitively by name. Empty if there is no Data/Levels.
std::vector<LevelRef> findLevels(const GameFs& fs);

}  // namespace supreme::level
