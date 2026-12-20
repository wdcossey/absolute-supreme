#pragma once
// Replays and the Guide rider (Supreme_Game.dll Player_Replay.cpp; issue #14, milestone 4).
//
// A replay is the rider's state recorded once per simulation tick (100 Hz): the animation blend the
// morph machine produced, where the rider was and how it was turned, the leg IK amounts and two more
// values. Playback (Ghost_Player) runs no physics; it reads the frames back and draws the rider.
// See engine/docs/formats-replay.md for the file layout and what is still unknown.
//
//   Data/Levels/<env>/<type>/<difficulty>/replays/Replay_0..4.dat   the course's ghosts (top runs)
//                                                 /Guide.dat         the "Guide rider" cheat
//
// The game loads Replay_N.dat as a Ghost_Player on the rider "Vincent" and Guide.dat as the
// "Guide Rider" on the rider "Guide" (Supreme_Game FUN_1007ab20).
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "anim/math.hpp"
#include "anim/morph.hpp"
#include "anim/pose.hpp"
#include "anim/rider.hpp"
#include "core/bytes.hpp"
#include "core/vfs.hpp"

namespace supreme::replay {

inline constexpr std::int32_t kVersion = 5;      // the only version the game reads (0..4 are refused)
inline constexpr std::size_t kHeaderSize = 24;   // six i32 before the name
inline constexpr std::size_t kFrameSize = 109;   // bytes per frame on disk (0x6d)
inline constexpr double kTickSeconds = 0.01;     // one frame per 100 Hz simulation tick

// One tick of the rider (the game keeps it as a 0x70-byte struct and writes its first 0x6d bytes).
struct Frame {
  anim::BlendPose pose;          // +0x00 p0, +0x14 p1, +0x28 w; +0x64 flipped (switch-stance mirror)
  anim::Vec3 position;           // +0x2c the model origin (pelvis) in game space, Y down
  anim::Mat3 rotation;           // +0x38 model -> game, row-major; columns = right, down, forward
  float legLeft = 0.0f;          // +0x5c leg IK amount, game units (anim/leg_ik.hpp)
  float legRight = 0.0f;         // +0x60
  float control = 0.0f;          // +0x68 [I] a control value in -0.5..0.5 (request +0x28); unused here
  bool airborne = false;         // +0x6c [I] player +0x370, the flag the morph machine reads as airborne

  // An all-zero position marks the end: the game stops playback at such a frame.
  bool empty() const noexcept { return position.x == 0.0f && position.y == 0.0f && position.z == 0.0f; }
};

struct Replay {
  std::string name;                        // the rider's player name ("Default", "Guide", a profile)
  std::vector<std::int32_t> checkpoints;   // tick of each checkpoint passed; first = race start,
                                           // last = finish (one entry on halfpipe / ramp)
  std::vector<Frame> frames;               // the header's frame count
  std::size_t extraFrames = 0;             // whole records after those (the game writes one more)
  std::size_t trailingBytes = 0;           // bytes after the last whole record (0 in every shipped file)

  // Frames up to (not including) the first empty one.
  std::size_t playableFrames() const noexcept;
  // Seconds from the first to the last playable frame.
  double duration() const noexcept;
  // The race clock at a playback position in ticks (FUN_1009e6a0): seconds since the first
  // checkpoint, at least 0, frozen at the last checkpoint once it is passed.
  double raceTime(double tick) const noexcept;
};

// Parses a replay file. Throws FormatError for anything the game would not read (wrong version, short
// file, a name or checkpoint table that runs past the end) and for counts that do not fit the size.
Replay parse(std::span<const std::uint8_t> bytes);
// Writes the game's layout (the inverse of parse, for tests and tools): header, name, checkpoints, the
// frames, then extraFrames all-zero frames.
std::vector<std::uint8_t> serialize(const Replay& replay);

// One frame decoded / encoded on its own (exactly kFrameSize bytes).
Frame decodeFrame(std::span<const std::uint8_t> bytes);
void encodeFrame(const Frame& frame, std::span<std::uint8_t> out);

// ---- playback -------------------------------------------------------------------------------------

// The game's playback position is a float tick count p; frame i = floor(p) and f = p - i
// (Replay +0x18 / +0x10, FUN_1009eb60). Positions and leg amounts are interpolated between frame i and
// i + 1, the rotation too (lerp then Gram-Schmidt, FUN_1009f070). The renderer (FUN_1008dcd0) blends
// the two frames' animation poses per bone when their mirror flags agree and f > 0, and otherwise shows
// frame i + 1's pose alone; see evaluatePose.
struct Sample {
  std::size_t index = 0;        // frame i
  float fraction = 0.0f;        // f in [0, 1)
  const Frame* current = nullptr;  // frame i
  const Frame* next = nullptr;     // frame i + 1 (= current at the last frame)
  anim::Vec3 position;
  anim::Mat3 rotation;
  float legLeft = 0.0f, legRight = 0.0f;
  bool finished = false;  // p reached the last playable frame
};

// Samples at a playback position in ticks (clamped to [0, last playable frame]). The replay must have
// at least one playable frame.
Sample sample(const Replay& replay, double tick);

// HMG_HTL_2 M3x3_Gram_Schmidt: rows orthonormalised in order (row 0, then 1, then 2).
anim::Mat3 gramSchmidt(const anim::Mat3& m) noexcept;

// The rider's local pose (unmirrored) for a sample, as FUN_1008dcd0 builds it: both recorded blend
// poses evaluated and interpolated per bone (Interpolate) when their mirror flags agree and the fraction
// is not 0, otherwise frame i + 1's pose alone. Mirror the world pose afterwards if flipped(sample).
void evaluatePose(const Sample& s, const std::array<anim::Sequence, anim::kSlotCount>& slots, anim::LocalPose& out);
// Whether the drawn pose is mirrored (frame i + 1's flag, as in FUN_1008dcd0).
inline bool flipped(const Sample& s) noexcept { return s.next->pose.flipped; }

// ---- files ----------------------------------------------------------------------------------------

// The replay files of a course folder ("Data/Levels/<env>/<type>/<difficulty>"), real on-disk paths
// relative to the game folder: replays[n] is Replay_n.dat (empty if missing), guide is Guide.dat.
struct CourseReplays {
  std::array<std::string, 5> replays;
  std::string guide;
  bool any() const noexcept;
};
CourseReplays findReplays(const GameFs& fs, std::string_view courseDir);

// The rider the game puts on a replay: "Vincent" for Replay_N.dat, "Guide" for Guide.dat.
inline constexpr std::string_view kGhostRider = "Vincent";
inline constexpr std::string_view kGuideRider = "Guide";

}  // namespace supreme::replay
