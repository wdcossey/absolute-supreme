#pragma once
// .hx: the SurRender "database file" written by the SRMAX 3ds Max exporter (docs/research
// formats-models.md §1). A header, a table of 28-byte nodes forming a tree in depth-first pre-order,
// and a table of data blocks the nodes point at:
//
//   root
//   ├── 0x0B material  × M   (0x0C params: u32 id + floats; 0x0D texture × k {0x0E slot, 0x0F path})
//   ├── 0x10 scene graph     (nested 0x11 nodes: 0x12 id, 0x06 local matrix; no names)
//   └── 0x11 object    × K   (0x03 name, 0x12 node id, and a 0x00 mesh or a 0x07 point light)
//
// HxFile decodes every chunk the game reads and keeps the data as stored: positions in the exporter's
// (3ds Max, Z-up) space before the 0x06 transform, UVs before the game's V flip. buildMesh (mesh.hpp)
// turns an HxMesh into what the game renders.
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "model/math.hpp"

namespace supreme::model {

// Chunk (node) type ids (formats-models.md §1.4).
enum class HxChunk : std::int32_t {
  Mesh = 0x00,
  Faces = 0x01,
  Vertices = 0x02,
  Name = 0x03,
  ClassTag = 0x04,
  TexCoords = 0x05,
  Transform = 0x06,
  PointLight = 0x07,
  LightPosition = 0x08,
  LightColor = 0x09,
  FaceMaterial = 0x0A,
  Material = 0x0B,
  MaterialParams = 0x0C,
  Texture = 0x0D,
  TextureParams = 0x0E,
  TexturePath = 0x0F,
  SceneGraph = 0x10,
  Object = 0x11,
  NodeId = 0x12,
  FaceMaxId = 0x13,
  FaceSmoothing = 0x15,
};

struct HxTexture {
  std::uint32_t slot = 0;  // 0x0E: 0 diffuse, 1 reflection/env, 2 other (not read by the game)
  std::string path;        // 0x0F: the artist's absolute path, as exported
};

struct HxMaterial {
  std::uint32_t id = 0;       // 0x0C[0]: what the per-face material ids refer to
  std::vector<float> params;  // the rest of 0x0C (colours; the game ignores them)
  std::vector<HxTexture> textures;

  // The name the game binds the material by: the file name (with extension) of the LAST texture
  // chunk, any slot; "not_defined" without textures (srGFInterface::loadMaterials).
  std::string bindingName() const;
};

struct HxMesh {
  std::string name;
  std::int32_t nodeId = -1;
  std::vector<Vec3> vertices;                        // 0x02
  std::vector<std::array<std::uint32_t, 3>> faces;   // 0x01, indices into vertices
  std::vector<std::array<Vec2, 3>> texCoords;        // 0x05 per face corner, as stored (V not flipped)
  std::vector<std::uint32_t> faceMaterials;          // 0x0A per face (may hold 0xFDFDFDFD)
  std::vector<std::uint32_t> faceSmoothing;          // 0x15 per face, smoothing-group bit mask
  std::vector<std::uint32_t> faceMaxIds;             // 0x13 per face (not read by the game)
  std::optional<Affine> transform;                   // 0x06

  bool hasTexCoords() const noexcept { return !texCoords.empty(); }
};

struct HxLight {
  std::string name;
  std::int32_t nodeId = -1;
  Vec3 position, color;
};

struct HxSceneNode {
  std::int32_t id = -1;
  int parent = -1;  // index into HxFile::sceneNodes, -1 for a root
  Affine local;
  Affine world;     // parent.world * local
};

class HxFile {
 public:
  // Parses a whole file. Throws FormatError (core/bytes.hpp) on a damaged or foreign file.
  static HxFile parse(std::span<const std::uint8_t> bytes);

  std::uint32_t version = 0;
  std::uint32_t nodeCount = 0;
  std::uint32_t blockCount = 0;
  std::string appName, description, databaseName;

  std::vector<HxMaterial> materials;
  std::vector<HxSceneNode> sceneNodes;  // depth-first order
  std::vector<HxMesh> meshes;
  std::vector<HxLight> lights;
  std::vector<std::string> otherObjects;  // objects with neither mesh nor light (Direct01 lights)

  // Case-insensitive lookup by object name, like srGFInterface::getModelByName.
  const HxMesh* findMesh(std::string_view name) const noexcept;
  const HxMaterial* findMaterial(std::uint32_t id) const noexcept;
  const HxSceneNode* findSceneNode(std::int32_t id) const noexcept;
};

}  // namespace supreme::model
