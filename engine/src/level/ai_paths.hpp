#pragma once
// AI paths (docs/research/formats-levels.md section 9.1): <course>/AI_Paths/AI_Path_<n>.dat, loaded
// for n = 0, 1, ... until one is missing (AI_Manager, Supreme_Game.dll 0x10126010), plus Summary.lst.
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/vfs.hpp"

namespace supreme::level {

// One 16-byte record: u32 kind, f32 x, f32 z, f32 param. y comes from the ground.
// kind 1 = waypoint; kind 2 (param 0.7-1.0) sits at jumps; kind 3 has param 0 [I].
struct AiWaypoint {
  std::uint32_t kind = 0;
  float x = 0, z = 0;
  float param = 0;
};

struct AiPath {
  std::vector<AiWaypoint> waypoints;
};

// Summary.lst line: "index<TAB>time<TAB>runs" (best time in seconds, recorded runs; 600 = unrated).
struct AiSummaryRow {
  int index = 0;
  double time = 0;
  int runs = 0;
};

struct AiPaths {
  std::vector<AiPath> paths;
  std::optional<std::vector<AiSummaryRow>> summary;  // nullopt when Summary.lst is missing
};

// Throws FormatError when the size is not a multiple of 16.
AiPath decodeAiPath(std::span<const std::uint8_t> file);
// Lines with fewer than three fields are skipped.
std::vector<AiSummaryRow> parseAiSummary(std::string_view text);
// Loads every path of a course (an empty AiPaths when the course has none).
AiPaths loadAiPaths(const GameFs& fs, const std::string& aiPathsDir);

}  // namespace supreme::level
