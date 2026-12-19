#pragma once
// Pose evaluation: sampling a bound sequence, blending poses, and the per-bone world transforms that
// skinning needs (formats-animation.md §1.3; HMG_BNI Sequence::Get_Frame_Time, Interpolate, Frame).
//
// A "local pose" has one (rotation, offset) per skeleton bone, relative to the parent. The world pose
// composes them down the hierarchy:
//
//   W_root = [R_root | t_root]   (t_root = 0 if the root translation is dropped)
//   W_i    = W_parent * [R_i | t_i]:  R = R_parent * R_i,  t = R_parent * t_i + t_parent
//
// Skinning a .skn vertex is then  v = sum_i w_i * W_bone(i).apply(p_i).
#include <span>
#include <vector>

#include "anim/math.hpp"
#include "anim/skeleton.hpp"

namespace supreme::anim {

struct BoneTransform {
  Quat rotation;
  Vec3 offset;
};

using LocalPose = std::vector<BoneTransform>;
using WorldPose = std::vector<Transform>;

// Samples a sequence that was bound to a skeleton (Sequence::bind) at `seconds`, clamped to
// [0, length]. Per bone: the key interval containing the time, then nlerp of the rotations and lerp of
// the offsets. `out` is resized to the bone count.
void sampleTime(const Sequence& sequence, float seconds, LocalPose& out);

// Sequence::Get_Frame: the same at a normalised time u in [0, 1] (seconds = u * length). This is how
// every morph state addresses its sequences.
void sample(const Sequence& sequence, float u, LocalPose& out);
LocalPose sample(const Sequence& sequence, float u);

// Interpolate(out, a, b, w) (HMG_BNI 0x10003610): per bone nlerp(a, b, w) and lerp of the offsets.
// w = 0 gives a, w = 1 gives b. The poses must have the same size.
void interpolate(const LocalPose& a, const LocalPose& b, float w, LocalPose& out);

// Weighted blend of any number of poses: successive pairwise interpolation, so that
// blend({a, b}, {1 - w, w}) == interpolate(a, b, w). Weights need not be normalised; at least one must
// be positive. The game itself only ever blends two at a time (see morph.hpp's two-level blend).
LocalPose blend(std::span<const LocalPose* const> poses, std::span<const float> weights);

// World transforms of every bone (Frame update, HMG_BNI 0x100033e0). The local pose must have one
// entry per skeleton bone. `dropRootTranslation` is the Frame constructor's flag.
WorldPose worldPose(const Skeleton& skeleton, const LocalPose& pose, bool dropRootTranslation = false);

// Frame::Flip_Output_X/Y/Z (axis 0/1/2): negates that row of every world rotation and that component of
// every world translation, i.e. mirrors the output across the plane axis = 0. The game mirrors with Z
// for the switch stance. The result is a reflection (det = -1), so triangle winding flips.
void flipOutput(WorldPose& pose, int axis);

}  // namespace supreme::anim
