#include "model/hx.hpp"

#include <cstring>

#include "core/bytes.hpp"
#include "core/strings.hpp"

namespace supreme::model {

namespace {

constexpr std::size_t kHeaderSize = 0x1AC;
constexpr std::size_t kNodeSize = 28;
constexpr int kMaxDepth = 256;
constexpr char kMagic[] = "SurRender database file\x1a";
constexpr std::uint8_t kSignature[] = {0xDE, 0xAD, 0xBA, 0xBE, 0xC0, 0x01, 0xBE, 0xEF};

using Bytes = std::span<const std::uint8_t>;

// One node record, with its data block resolved.
struct RawNode {
  std::int32_t type = 0;
  bool hasData = false;
  Bytes data;
  std::vector<RawNode> children;

  const RawNode* child(HxChunk t) const noexcept {
    for (const RawNode& c : children)
      if (c.type == static_cast<std::int32_t>(t)) return &c;
    return nullptr;
  }
  // Data of the first child of type t (empty span if absent); `present` tells absent from empty.
  Bytes childData(HxChunk t, bool* present = nullptr) const noexcept {
    const RawNode* c = child(t);
    if (present) *present = c && c->hasData;
    return c && c->hasData ? c->data : Bytes{};
  }
};

std::string cString(Bytes b) {
  std::size_t n = 0;
  while (n < b.size() && b[n] != 0) ++n;
  return std::string(reinterpret_cast<const char*>(b.data()), n);
}

std::uint32_t u32At(Bytes b, std::size_t offset) {
  std::uint32_t v;
  std::memcpy(&v, b.data() + offset, 4);
  return v;
}
float f32At(Bytes b, std::size_t offset) {
  float v;
  std::memcpy(&v, b.data() + offset, 4);
  return v;
}

[[noreturn]] void fail(const std::string& what) { throw FormatError("hx: " + what); }

class TreeReader {
 public:
  TreeReader(Bytes file, std::size_t tableOffset, std::vector<std::pair<std::uint32_t, std::uint32_t>> blocks)
      : file_(file), tableOffset_(tableOffset), blocks_(std::move(blocks)) {}

  // Reads the sibling list starting at the record at `offset`; next/child are absolute record offsets.
  std::vector<RawNode> readList(std::size_t offset, int depth) {
    if (depth > kMaxDepth) fail("node tree too deep");
    std::vector<RawNode> out;
    while (offset != 0) {
      if (offset < kHeaderSize || offset >= tableOffset_ || (offset - kHeaderSize) % kNodeSize != 0)
        fail("bad node offset " + std::to_string(offset));
      if (++visited_ > (tableOffset_ - kHeaderSize) / kNodeSize) fail("node links form a cycle");
      ByteReader r(file_);
      r.seek(offset);
      RawNode n;
      n.type = r.i32();
      const std::int32_t block = r.i32();
      r.skip(4);
      const std::uint32_t next = r.u32();
      const std::uint32_t child = r.u32();
      if (block >= 0) {
        if (static_cast<std::size_t>(block) >= blocks_.size()) fail("bad block index " + std::to_string(block));
        const auto [blockOffset, blockSize] = blocks_[static_cast<std::size_t>(block)];
        n.hasData = true;
        n.data = file_.subspan(blockOffset, blockSize);
      }
      if (child != 0) n.children = readList(child, depth + 1);
      out.push_back(std::move(n));
      offset = next;
    }
    return out;
  }

  std::size_t visited() const noexcept { return visited_; }

 private:
  Bytes file_;
  std::size_t tableOffset_;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> blocks_;
  std::size_t visited_ = 0;
};

Affine readTransform(Bytes b, const std::string& owner) {
  if (b.size() != 64) fail(owner + ": transform is " + std::to_string(b.size()) + " bytes, expected 64");
  std::array<float, 16> m{};
  for (std::size_t i = 0; i < 16; ++i) m[i] = f32At(b, i * 4);
  return Affine::fromRowMajor4x4(m);
}

std::int32_t readNodeId(const RawNode& n) {
  const Bytes b = n.childData(HxChunk::NodeId);
  return b.size() >= 4 ? static_cast<std::int32_t>(u32At(b, 0)) : -1;
}

HxMaterial readMaterial(const RawNode& n) {
  HxMaterial m;
  const Bytes p = n.childData(HxChunk::MaterialParams);
  if (p.size() < 4) fail("material without parameters");
  m.id = u32At(p, 0);
  for (std::size_t o = 4; o + 4 <= p.size(); o += 4) m.params.push_back(f32At(p, o));
  for (const RawNode& c : n.children) {
    if (c.type != static_cast<std::int32_t>(HxChunk::Texture)) continue;
    HxTexture t;
    const Bytes tp = c.childData(HxChunk::TextureParams);
    if (tp.size() >= 4) t.slot = u32At(tp, 0);
    t.path = cString(c.childData(HxChunk::TexturePath));
    m.textures.push_back(std::move(t));
  }
  return m;
}

std::vector<std::uint32_t> readPerFace(const RawNode& g, HxChunk type, std::size_t faceCount, const std::string& owner) {
  bool present = false;
  const Bytes b = g.childData(type, &present);
  std::vector<std::uint32_t> out;
  if (!present) return out;
  if (b.size() != faceCount * 4)
    fail(owner + ": per-face chunk " + std::to_string(static_cast<int>(type)) + " has " + std::to_string(b.size()) +
         " bytes for " + std::to_string(faceCount) + " faces");
  out.resize(faceCount);
  if (faceCount) std::memcpy(out.data(), b.data(), faceCount * 4);
  return out;
}

HxMesh readMesh(std::string name, std::int32_t nodeId, const RawNode& g) {
  HxMesh m;
  m.name = std::move(name);
  m.nodeId = nodeId;
  const Bytes vb = g.childData(HxChunk::Vertices);
  const Bytes fb = g.childData(HxChunk::Faces);
  if (vb.size() % 12 || fb.size() % 12) fail(m.name + ": vertex or face block size is not a multiple of 12");
  m.vertices.resize(vb.size() / 12);
  for (std::size_t i = 0; i < m.vertices.size(); ++i)
    m.vertices[i] = {f32At(vb, i * 12), f32At(vb, i * 12 + 4), f32At(vb, i * 12 + 8)};
  const std::size_t faceCount = fb.size() / 12;
  m.faces.resize(faceCount);
  for (std::size_t i = 0; i < faceCount; ++i) {
    for (std::size_t k = 0; k < 3; ++k) {
      const std::uint32_t index = u32At(fb, i * 12 + k * 4);
      if (index >= m.vertices.size()) fail(m.name + ": face index out of range");
      m.faces[i][k] = index;
    }
  }
  bool hasUv = false;
  const Bytes ub = g.childData(HxChunk::TexCoords, &hasUv);
  if (hasUv) {
    if (ub.size() != faceCount * 24)
      fail(m.name + ": uv block has " + std::to_string(ub.size()) + " bytes for " + std::to_string(faceCount) + " faces");
    m.texCoords.resize(faceCount);
    for (std::size_t i = 0; i < faceCount; ++i)
      for (std::size_t k = 0; k < 3; ++k) m.texCoords[i][k] = {f32At(ub, i * 24 + k * 8), f32At(ub, i * 24 + k * 8 + 4)};
  }
  m.faceMaterials = readPerFace(g, HxChunk::FaceMaterial, faceCount, m.name);
  m.faceSmoothing = readPerFace(g, HxChunk::FaceSmoothing, faceCount, m.name);
  m.faceMaxIds = readPerFace(g, HxChunk::FaceMaxId, faceCount, m.name);
  bool hasXform = false;
  const Bytes xb = g.childData(HxChunk::Transform, &hasXform);
  if (hasXform) m.transform = readTransform(xb, m.name);
  return m;
}

void readSceneGraph(const RawNode& n, int parent, std::vector<HxSceneNode>& out) {
  for (const RawNode& c : n.children) {
    if (c.type != static_cast<std::int32_t>(HxChunk::Object)) continue;
    HxSceneNode s;
    s.id = readNodeId(c);
    s.parent = parent;
    bool hasXform = false;
    const Bytes xb = c.childData(HxChunk::Transform, &hasXform);
    if (hasXform) s.local = readTransform(xb, "scene node " + std::to_string(s.id));
    s.world = parent < 0 ? s.local : out[static_cast<std::size_t>(parent)].world * s.local;
    out.push_back(s);
    readSceneGraph(c, static_cast<int>(out.size() - 1), out);
  }
}

}  // namespace

std::string HxMaterial::bindingName() const {
  if (textures.empty()) return "not_defined";
  const std::string& path = textures.back().path;
  const std::size_t slash = path.find_last_of("/\\");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

HxFile HxFile::parse(std::span<const std::uint8_t> bytes) {
  if (bytes.size() < kHeaderSize) fail("file shorter than the header");
  if (std::memcmp(bytes.data(), kMagic, sizeof(kMagic) - 1) != 0) fail("not a SurRender database file");
  if (std::memcmp(bytes.data() + 0x40, kSignature, sizeof(kSignature)) != 0) fail("bad signature");
  ByteReader r(bytes);
  HxFile hx;
  r.seek(0x48);
  hx.version = r.u32();
  r.seek(0x5C);
  if (r.u32() != kHeaderSize) fail("unexpected header size");
  hx.nodeCount = r.u32();
  const std::uint32_t tableOffset = r.u32();
  hx.blockCount = r.u32();
  // 32-byte text fields; the exporter strcpy'd them, so a long one may run into the next.
  hx.appName = cString(bytes.subspan(0x6C, 0xCC - 0x6C));
  hx.description = cString(bytes.subspan(0x8C, 0xCC - 0x8C));
  hx.databaseName = cString(bytes.subspan(0xAC, 0xCC - 0xAC));

  if (tableOffset != kHeaderSize + std::size_t{hx.nodeCount} * kNodeSize) fail("block table offset mismatch");
  if (tableOffset + std::size_t{hx.blockCount} * 8 > bytes.size()) fail("block table runs past the end");
  std::vector<std::pair<std::uint32_t, std::uint32_t>> blocks(hx.blockCount);
  r.seek(tableOffset);
  for (auto& [offset, size] : blocks) {
    offset = r.u32();
    size = r.u32();
    if (std::size_t{offset} + size > bytes.size()) fail("data block runs past the end");
  }

  TreeReader tree(bytes, tableOffset, std::move(blocks));
  const std::vector<RawNode> roots = hx.nodeCount ? tree.readList(kHeaderSize, 0) : std::vector<RawNode>{};
  if (tree.visited() != hx.nodeCount)
    fail("node tree has " + std::to_string(tree.visited()) + " nodes, header says " + std::to_string(hx.nodeCount));

  for (const RawNode& n : roots) {
    switch (static_cast<HxChunk>(n.type)) {
      case HxChunk::Material:
        hx.materials.push_back(readMaterial(n));
        break;
      case HxChunk::SceneGraph:
        readSceneGraph(n, -1, hx.sceneNodes);
        break;
      case HxChunk::Object: {
        std::string name = cString(n.childData(HxChunk::Name));
        const std::int32_t nodeId = readNodeId(n);
        if (const RawNode* g = n.child(HxChunk::Mesh)) {
          hx.meshes.push_back(readMesh(std::move(name), nodeId, *g));
        } else if (const RawNode* l = n.child(HxChunk::PointLight)) {
          HxLight light;
          light.name = std::move(name);
          light.nodeId = nodeId;
          const Bytes p = l->childData(HxChunk::LightPosition), c = l->childData(HxChunk::LightColor);
          if (p.size() >= 12) light.position = {f32At(p, 0), f32At(p, 4), f32At(p, 8)};
          if (c.size() >= 12) light.color = {f32At(c, 0), f32At(c, 4), f32At(c, 8)};
          hx.lights.push_back(std::move(light));
        } else {
          hx.otherObjects.push_back(std::move(name));
        }
        break;
      }
      default:
        break;  // nothing else appears at the top level of shipped files; ignore it like the game
    }
  }
  return hx;
}

const HxMesh* HxFile::findMesh(std::string_view name) const noexcept {
  for (const HxMesh& m : meshes)
    if (equalsIgnoreCase(m.name, name)) return &m;
  return nullptr;
}

const HxMaterial* HxFile::findMaterial(std::uint32_t id) const noexcept {
  for (const HxMaterial& m : materials)
    if (m.id == id) return &m;
  return nullptr;
}

const HxSceneNode* HxFile::findSceneNode(std::int32_t id) const noexcept {
  for (const HxSceneNode& n : sceneNodes)
    if (n.id == id) return &n;
  return nullptr;
}

}  // namespace supreme::model
