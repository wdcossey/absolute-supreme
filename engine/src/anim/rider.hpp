#pragma once
// A rider's animation set: player_types.txt -> bone config (plrbnecnf_*.txt) -> def_skl hierarchy and
// the 44 sequence slots the game addresses by index (formats-animation.md §1.6, §1.7, §3).
//
//   bone_config   { config_name = "..."; def_skl = "<.skl>"; info_skin = "<.skn>"; };
//   info_skin     { skin_point { handle = "point_head"; }; ... };
//   sequence_data { seq { handle = "<slot>"; filename = "<.skl>"; [break_point = 0..1;] }; ... };
#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "anim/skeleton.hpp"
#include "core/config.hpp"
#include "core/vfs.hpp"

namespace supreme::anim {

// ---- the fixed slot table (Supreme_Game 0x10169f28, 44 handles of 50 bytes) ----------------------

inline constexpr int kSlotCount = 44;
inline constexpr int kTrickCount = 16;  // trick ids 1..16; id 0 is the null trick

namespace slot {
inline constexpr int kCantingDown0 = 0;      // turn_hi.skl: lean sweep, high stance
inline constexpr int kCantingDown0Tilt = 1;  // turn_hi_b.skl
inline constexpr int kCantingDown1 = 2;      // turn_low.skl: lean sweep, low stance
inline constexpr int kCantingDown1Tilt = 3;  // turn_low_b.skl
inline constexpr int kCantingSquat = 4;
inline constexpr int kPush = 5;
inline constexpr int kBackFlipPush = 6;
inline constexpr int kFrontFlipPush = 7;
inline constexpr int kBacksideSpinPush = 8;
inline constexpr int kFrontsideSpinPush = 9;
inline constexpr int kOllie = 10;
inline constexpr int kLanding = 11;
inline constexpr int kLandingLeft = 12;
inline constexpr int kLandingRight = 13;
inline constexpr int kOnAir = 14;
inline constexpr int kStanceSimple = 15;
inline constexpr int kStartPush = 16;
inline constexpr int kFallRoll = 17;
inline constexpr int kFallRollAir = 18;
inline constexpr int kFallGroundFace = 19;
inline constexpr int kFallGroundBack = 20;
inline constexpr int kFallFallingFace = 21;
inline constexpr int kFallFallingBack = 22;
inline constexpr int kTumbleFront = 23;  // + direction 0..3: front, back, left, right
inline constexpr int kNullTrick = 27;    // + trick id 1..16 -> trick0..trick15
}  // namespace slot

// Handle of a slot ("canting_down0" ... "trick15").
std::string_view slotHandle(int slot);
// Slot of a handle (case-insensitive), or -1.
int slotOfHandle(std::string_view handle) noexcept;
// Display name of a trick id 1..16 (Supreme_Game 0x1016aac0; the exe stores them with a leading '*',
// which is dropped here). Empty for id 0 and out-of-range ids.
std::string_view trickName(int trickId) noexcept;
constexpr int trickSlot(int trickId) noexcept { return slot::kNullTrick + trickId; }

// ---- text configs ---------------------------------------------------------------------------------

struct SequenceDef {
  std::string handle;
  std::string filename;   // game-relative path
  float breakPoint = 0.0f;  // normalised; 0 when not given (the game's default)
};

struct BoneConfig {
  std::string configName;
  std::string defSkl;    // hierarchy .skl
  std::string infoSkin;  // helper skin (.skn) with the skin points
  std::vector<std::string> skinPoints;
  std::vector<SequenceDef> sequences;  // file order

  static BoneConfig parse(const config::Segment& root);
  // The definition for a handle (case-insensitive), or nullptr.
  const SequenceDef* find(std::string_view handle) const noexcept;
};

// One `player { ... }` of Data/Characters/player_types.txt.
struct PlayerType {
  std::string boneConfigFile;
  std::string meshConfigFile;
  std::string playerConfigFile;
};
std::vector<PlayerType> parsePlayerTypes(const config::Segment& root);

// ---- the loaded animation set ---------------------------------------------------------------------

struct LoadOptions {
  bool optimize = true;    // Sequence::optimize(0.99996, 0.05), as the game does
  bool rotateRoot = true;  // premultiply the root rotation by gameRootRotation(), as the game does
};

struct LoadError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// Everything the morph states need for one bone config: the skeleton and the 44 slots, each bound to
// the skeleton (bone order = skeleton order), optimised and root-rotated like the game does it.
struct RiderAnimations {
  BoneConfig config;
  Skeleton skeleton;
  std::array<Sequence, kSlotCount> slots;
  std::array<float, kSlotCount> breakPoints{};
  std::array<std::string, kSlotCount> files;

  // Loads a bone config (game-relative path, e.g. "data/characters/plrbnecnf_2.txt"). Throws LoadError
  // when a file is missing or a slot handle is not defined, FormatError / BindError for bad data.
  static RiderAnimations load(const GameFs& fs, std::string_view boneConfigPath, const LoadOptions& options = {});
};

// Loads one .skl (game-relative path). Throws LoadError if missing, FormatError if malformed.
Sequence loadSequence(const GameFs& fs, std::string_view path);
// Parses a text config file. Throws LoadError if missing, config::ParseError if malformed.
config::Segment loadConfig(const GameFs& fs, std::string_view path);

// ---- the trick table ------------------------------------------------------------------------------

struct TrickInfo {
  int id = 0;    // 1..16 (the animation request's trick id)
  int slot = 0;  // 28..43
  std::string_view name;
  std::string file;
  float length = 0.0f;  // seconds
  float breakPoint = 0.0f;
};

// Trick ids 1..16 with their files, lengths and break points.
std::vector<TrickInfo> trickTable(const RiderAnimations& rider);

}  // namespace supreme::anim
