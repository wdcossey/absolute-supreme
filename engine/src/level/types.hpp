#pragma once
// Small value types shared by the level loaders, and the error type they throw.
//
// Coordinates are the game's own (docs/research/formats-levels.md section 1): x across the slope,
// z downhill, **y down** (a larger y is lower). Nothing here converts to a renderer's convention.
#include <array>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace supreme::config {
struct Segment;
struct Value;
}  // namespace supreme::config

namespace supreme::level {

struct Vec3 {
  float x = 0, y = 0, z = 0;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

// A rotation as written in the data: `quat = {w, {x, y, z}}`.
struct Quat {
  float w = 1, x = 0, y = 0, z = 0;

  // 3x3 rotation matrix, row-major, standard Hamilton convention (inferred, see the spec 7.1).
  // The quaternion is normalised first; a zero quaternion gives the identity.
  std::array<float, 9> matrix() const;
};

// A loader failure. what() reads "<game-relative path>: <message>".
struct LevelError : std::runtime_error {
  LevelError(std::string path, const std::string& message)
      : std::runtime_error(path + ": " + message), path(std::move(path)) {}
  std::string path;
};

// Non-fatal findings (a wrong-size shadow map, a missing optional file, a data defect). Loading goes
// on exactly as the game would; the message names the file.
using Warnings = std::vector<std::string>;

// A parsed config file kept alive so that `const config::Segment*` views into it stay valid.
using ConfigDoc = std::shared_ptr<const config::Segment>;

// Helpers for reading config values (case-insensitive keys, caller's default when absent).
Vec3 readVec3(const config::Segment& seg, const char* key, Vec3 fallback = {});
Vec3 toVec3(const config::Value& value, Vec3 fallback = {});
Quat readQuat(const config::Segment& seg, const char* key);
float readFloat(const config::Segment& seg, const char* key, float fallback = 0);
int readInt(const config::Segment& seg, const char* key, int fallback = 0);

}  // namespace supreme::level
