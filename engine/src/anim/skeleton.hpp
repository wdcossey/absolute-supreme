#pragma once
// Rider bone animation: .skl sequences ("BONE" files) and the skeleton hierarchy.
//
// Format and maths from our research (formats-animation.md §1) and HMG_BNI.dll ("Bone_Import"):
//
//   .skl   "BONE\0", u32 bone count, f32 length (s), "SIGN\0",
//          bones { name\0, parent\0, u32 key count (> 1), u32 flag, keys[count] { f32 t, rx, ry, rz, tx, ty, tz },
//                  "SIGN\0" }, "SIGN\0"
//
// Each key's Euler angles become R = Rz(rz) * Ry(ry) * Rx(rx), stored as a quaternion. Keys are 25 fps.
// The hierarchy (names and parents) is read from one .skl, the bone config's def_skl; every other
// sequence is matched to it by bone name (the parent names inside a sequence are ignored).
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "anim/math.hpp"

namespace supreme::anim {

struct Key {
  float time = 0.0f;  // seconds
  Quat rotation;      // local rotation (to the parent's frame)
  Vec3 offset;        // bone origin in the parent's frame, file units (about cm)
};

struct BoneTrack {
  std::string name;
  std::string parent;       // as written in the file; only the def_skl's parents are used
  std::uint32_t flag = 0;   // 1 on the root bone; not used by the game's sampler
  std::vector<Key> keys;    // at least 2, increasing time
};

struct BindError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

class Skeleton;

class Sequence {
 public:
  float length = 0.0f;            // seconds (Sequence::Lenght); sampling clamps to it
  std::vector<BoneTrack> bones;   // file order, or skeleton order after bind()

  // Parses a .skl file. Throws FormatError on a malformed file (same checks as Sequence::Import).
  // Bytes after the final "SIGN" are ignored (the game does not read them); `bytesRead` reports where
  // the data ended.
  static Sequence parse(std::span<const std::uint8_t> bytes, std::size_t* bytesRead = nullptr);

  // Index of the bone with this exact name, or -1.
  int find(std::string_view name) const noexcept;

  // The game's Sequence::Import: tracks reordered into the skeleton's bone order, matched by name.
  // Throws BindError if the bone counts differ or a skeleton bone is missing.
  Sequence bind(const Skeleton& skeleton) const;

  // Sequence::Optimize(minDot, maxDistance) (HMG_BNI 0x100026c0). Per bone, walks the keys with
  // A = last kept key, B = candidate, C = the key after B, and drops B when the interpolation of A and
  // C at B's time is close enough: |lerp(A.offset, C.offset) - B.offset| <= maxDistance and
  // dot(nlerp(A.rotation, C.rotation), B.rotation) >= minDot (signed). First and last keys stay.
  // The game calls it with (0.99996, 0.05) on every sequence it loads. Returns the keys removed.
  std::size_t optimize(float minDot = 0.99996f, float maxDistance = 0.05f);

  // Sequence::Rotate(M) (HMG_BNI 0x10003120): premultiplies the rotation keys of one bone (the root)
  // by M. Translations are untouched.
  void rotateBone(std::size_t bone, const Mat3& m);
};

// The root rotation the game applies to every loaded sequence: Rz(+90 deg) * Ry(-90 deg), i.e.
// [[0,-1,0],[0,0,-1],[1,0,0]] (Max rider space (x, y, z) -> (-y, -z, x)), from Supreme_Game FUN_1007d320.
Mat3 gameRootRotation() noexcept;

// The bone hierarchy, built from the def_skl sequence (Hierarchy::Import).
class Skeleton {
 public:
  Skeleton() = default;
  // Names and parents from a parsed .skl; keys are ignored. A bone whose parent is not in the file is
  // a root; the game requires one (it keeps one root index). Throws BindError if there is none or the
  // parents form a cycle.
  static Skeleton fromSequence(const Sequence& defSkl);

  std::size_t size() const noexcept { return names_.size(); }
  const std::string& name(std::size_t bone) const { return names_.at(bone); }
  int parent(std::size_t bone) const { return parents_.at(bone); }  // -1 for a root
  int root() const noexcept { return root_; }                       // the first root
  int find(std::string_view name) const noexcept;
  const std::vector<std::string>& names() const noexcept { return names_; }

  // Bones with no children (Hierarchy+0xc, HMG_BNI 0x10004912): the game skips them when it samples or
  // blends frames, so their local transforms stay uninitialised there. In the shipped skeletons these
  // are the 7 "Dummy" end bones, which no skin uses. Our sampler fills them anyway (harmless).
  bool isLeaf(std::size_t bone) const { return leaf_.at(bone) != 0; }

  // Bones ordered so that every parent comes before its children.
  const std::vector<std::size_t>& order() const noexcept { return order_; }

 private:
  std::vector<std::string> names_;
  std::vector<int> parents_;
  std::vector<std::uint8_t> leaf_;
  std::vector<std::size_t> order_;
  int root_ = -1;
};

}  // namespace supreme::anim
