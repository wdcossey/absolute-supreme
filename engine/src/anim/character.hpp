#pragma once
// A complete rider: one `player { }` of player_types.txt with its animation set, its skinned mesh, its
// helper points and its board, plus the maths that put them together each frame.
//
//   player_types.txt  bone_config_file  -> RiderAnimations (skeleton + 44 sequences, rider.hpp)
//                     mesh_config_file  -> plrmshcnf.txt: skin { mesh_file, skin_file, names per LOD },
//                                          mat_list { material ... }
//                     player_config_file -> plrcnf.txt: player_name, uniform_scale, board_offset,
//                                          board_scale (Supreme_Game FUN_1008ff20: +0x70, +0x74, +0x80)
//   bone config info_skin (helpskin_*.skn): single-vertex skins; three of them carry the board.
//   Data/Boards/board_types.txt -> boardcnf.txt: tri_file, mat_file, rotate_x/y/z, y_offset.
//
// Model space is the game's rider frame: Y down, the board's nose along +z, the rider's toes towards
// +x, the pelvis (skeleton root) at the origin. The game builds every Frame with the "drop root
// translation" flag (Supreme_Game FUN_1008c3e0), and the root rotation of the sequences
// (gameRootRotation) already turns the exporter's Z-up space into this frame, so the skinned mesh
// needs no base matrix. Skin offsets, bone offsets and helper points are in file units (about cm) and
// are multiplied by uniform_scale (Skin::Import_Skin and the info-skin evaluation FUN_1007cc80 get it).
//
// Board (Supreme_Game FUN_1008e240, every rendered frame): with p0 = point_lfoot, p1 = point_rfoot,
// p2 = point_board_triangle (in model space),
//   a = normalize(p0 - p1)  (negated when the pose is mirrored),  c = normalize((p1 - p2) x a),
//   R = [c x a | c | a]  (columns),  position = R * board_offset + (p0 + p1) / 2.
// The board mesh itself is imported with Rot_XYZ(rotate_x, rotate_y, rotate_z) * the level-object base
// Rot_X(pi/2) (every shipped boardcnf has rotate_y = -pi/2), which maps the exporter's board (length
// along x, deck up +z) to length +z, deck up -y: the frame R expects. [I: the board is scaled by
// board_scale * uniform_scale in that frame; the consumer of board_scale was not traced.]
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "anim/morph.hpp"
#include "anim/pose.hpp"
#include "anim/rider.hpp"
#include "core/vfs.hpp"
#include "model/material.hpp"
#include "model/math.hpp"
#include "model/mesh.hpp"
#include "model/objects.hpp"
#include "model/skin.hpp"
#include "model/trimesh.hpp"

namespace supreme::anim {

// plrcnf.txt (the keys the renderer needs). Defaults are the game's.
struct PlayerConfig {
  std::string name;            // player_name
  float uniformScale = 0.01f;  // uniform_scale
  model::Vec3 boardOffset;     // board_offset, game units in the board frame
  model::Vec3 boardScale{1.0f, 1.0f, 1.0f};  // board_scale

  static PlayerConfig parse(const config::Segment& root);
};

// boardcnf.txt (Supreme_Game FUN_1007b780).
struct BoardConfig {
  std::string triFile, matFile;
  float rotateX = 0.0f, rotateY = 0.0f, rotateZ = 0.0f;  // +0x38, +0x3c, +0x40
  float yOffset = 0.0f;                                  // +0x44 (0 in every shipped board; not applied)

  static BoardConfig parse(const config::Segment& root);
};

// A skin whose bone indices are mapped onto a skeleton.
struct BoundSkin {
  model::Skin skin;
  std::vector<int> boneToSkeleton;  // .skn bone index -> skeleton bone, -1 if the skeleton lacks it
};

// Binds a skin of `file` to `skeleton` by bone name. Throws LoadError if an influence uses a bone the
// skeleton does not have.
BoundSkin bindSkin(const model::SkinFile& file, const model::Skin& skin, const Skeleton& skeleton);

// Model::Affine from an animation transform.
model::Affine toAffine(const Transform& t) noexcept;

// v = sum w * W_bone.apply(offset), times `scale` (both offsets and bone translations scale).
std::vector<model::Vec3> skinPositions(const BoundSkin& skin, const WorldPose& pose, std::size_t vertexCount,
                                       float scale);

struct Character {
  PlayerType type;
  PlayerConfig player;
  std::shared_ptr<const RiderAnimations> animations;
  model::CharacterMeshConfig meshConfig;
  int lod = 0;

  model::MaterialList materials;  // plrmshcnf.txt mat_list
  model::Mesh mesh;               // the skinned LOD, built without the .hx transform; bound to `materials`
  BoundSkin skin;
  std::size_t sourceVertexCount = 0;  // .hx vertices of the mesh (what skinPositions must cover)

  BoundSkin lfoot, rfoot, boardTriangle;  // info_skin points carrying the board

  BoardConfig boardConfig;
  std::string boardConfigFile;
  model::Model board;  // board mesh in the board frame (base applied, not yet scaled)

  // Skins the mesh in a pose (model space, scaled): fills mesh positions, normals and bounds.
  void applyPose(const WorldPose& pose);
  // A helper point in model space (scaled).
  model::Vec3 point(const BoundSkin& p, const WorldPose& pose) const;
  // Board frame -> model space for a pose, including board_scale * uniform_scale.
  model::Affine boardTransform(const WorldPose& pose, bool flipped) const;
  // The board's width across (board frame x) in game units, scaled like the drawn board: the game's
  // board +0x48 (FUN_1007bbb0: twice the bounding-box x of the centred, rotated, scaled mesh), which the
  // leg IK reads. Here the mesh's x extent times board_scale.x * uniform_scale.
  float boardWidth() const;
};

// Loads riders, caching the animation sets (two bone configs serve every rider).
class CharacterLoader {
 public:
  explicit CharacterLoader(const GameFs& fs);

  const std::vector<PlayerType>& players() const noexcept { return players_; }
  // player_name of plrcnf.txt, else the mesh config's folder name.
  std::string playerName(std::size_t index) const;
  // Index of the first player whose name or mesh config folder equals `name` (case-insensitive), or -1.
  int find(std::string_view name) const;

  // The board every rider uses here: the first entry of Data/Boards/board_types.txt.
  const std::string& defaultBoard() const noexcept { return defaultBoard_; }

  // Loads player `index` (LOD `lod` of its mesh) with board config `boardConfigFile` (empty = default).
  // Throws LoadError (rider.hpp) for missing files and FormatError/BindError for bad data.
  Character load(std::size_t index, int lod = 0, std::string_view boardConfigFile = {});

 private:
  const GameFs& fs_;
  std::vector<PlayerType> players_;
  std::string defaultBoard_;
  std::map<std::string, std::shared_ptr<const RiderAnimations>> animations_;  // key: lower-case path
};

}  // namespace supreme::anim
