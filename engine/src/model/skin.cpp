#include "model/skin.hpp"

#include <algorithm>
#include <stdexcept>

#include "core/bytes.hpp"
#include "core/strings.hpp"

namespace supreme::model {

namespace {

std::string readCString(ByteReader& r) {
  std::string s;
  for (std::uint8_t c = r.u8(); c != 0; c = r.u8()) s.push_back(static_cast<char>(c));
  return s;
}

void expectTag(ByteReader& r, std::string_view tag, const std::string& where) {
  const std::size_t at = r.offset();
  if (readCString(r) != tag)
    throw FormatError("skn: expected \"" + std::string(tag) + "\" " + where + " at offset " + std::to_string(at));
}

}  // namespace

std::uint32_t Skin::vertexCount() const noexcept {
  std::uint32_t n = 0;
  for (const SkinInfluence& i : influences) n = std::max(n, i.vertex + 1);
  return n;
}

SkinFile SkinFile::parse(std::span<const std::uint8_t> bytes) {
  ByteReader r(bytes);
  SkinFile file;
  expectTag(r, "SKIN", "at the start");
  const std::uint32_t skinCount = r.u32();
  const std::uint32_t boneCount = r.u32();
  // Every bone record takes at least 5 bytes and every skin at least 10: reject absurd counts early.
  if (std::size_t{boneCount} * 5 > r.remaining() || std::size_t{skinCount} * 10 > r.remaining())
    throw FormatError("skn: bone/skin counts exceed the file size");
  file.bones.resize(boneCount);
  for (std::uint32_t i = 0; i < boneCount; ++i) {
    r.u32();  // the stored index equals the position in every shipped file; the position is what counts
    file.bones[i] = readCString(r);
  }
  expectTag(r, "SIGN", "after the bone table");
  file.skins.resize(skinCount);
  for (Skin& skin : file.skins) {
    skin.name = readCString(r);
    const std::uint32_t n = r.u32();
    if (std::size_t{n} * 24 > r.remaining()) throw FormatError("skn: skin " + skin.name + " runs past the end");
    skin.influences.resize(n);
    for (SkinInfluence& in : skin.influences) {
      in.bone = r.u32();
      in.offset = {r.f32(), r.f32(), r.f32()};
      in.weight = r.f32();
      in.vertex = r.u32();
      if (in.bone >= boneCount) throw FormatError("skn: skin " + skin.name + " uses bone " + std::to_string(in.bone));
    }
    expectTag(r, "SIGN", "after skin " + skin.name);
  }
  const auto rest = r.bytes(r.remaining());
  file.hasTrailer = rest.size() == 5 && std::equal(rest.begin(), rest.end(), "SIGN");
  return file;
}

const Skin* SkinFile::find(std::string_view name) const noexcept {
  for (const Skin& s : skins)
    if (s.name == name) return &s;
  for (const Skin& s : skins)
    if (equalsIgnoreCase(s.name, name)) return &s;
  return nullptr;
}

std::vector<Vec3> skinVertices(const Skin& skin, std::span<const Affine> boneWorld, std::size_t vertexCount,
                               float scale) {
  std::vector<Vec3> out(std::max<std::size_t>(vertexCount, skin.vertexCount()));
  for (const SkinInfluence& in : skin.influences) {
    if (in.bone >= boneWorld.size())
      throw std::out_of_range("skinVertices: no transform for bone " + std::to_string(in.bone));
    out[in.vertex] += boneWorld[in.bone].apply(in.offset * scale) * in.weight;
  }
  return out;
}

}  // namespace supreme::model
