#include "level/shadow.hpp"

#include <cmath>
#include <string>

#include "core/bytes.hpp"
#include "level/terrain.hpp"

namespace supreme::level {

float ShadowMap::light(double x, double z) const {
  const double fu = std::nearbyint(x * 0.5), fv = std::nearbyint(z * 0.5);
  // The 2x2 block at (u, v) must lie inside the map.
  if (!(fu >= 0.0 && fu < width - 1.0 && fv >= 0.0 && fv < height - 1.0)) return 0.0f;
  const int u = static_cast<int>(fu), v = static_cast<int>(fv);
  const int sum = at(u, v) + at(u + 1, v) + at(u, v + 1) + at(u + 1, v + 1);
  return 1.0f - static_cast<float>(sum) / 1024.0f;
}

void expectedShadowSize(const Terrain& terrain, int& width, int& height) {
  const float ps = terrain.pixelSize();
  width = static_cast<int>(static_cast<float>(terrain.width()) * ps * 0.5f);
  height = static_cast<int>(static_cast<float>(terrain.height()) * ps * 0.5f);
}

ShadowMap emptyShadowMap(int width, int height) {
  ShadowMap m;
  m.status = ShadowMap::Status::Missing;
  m.width = width;
  m.height = height;
  m.depth.assign(static_cast<std::size_t>(width) * height, 0);
  return m;
}

ShadowMap decodeShadowMap(std::span<const std::uint8_t> file, int expectedWidth, int expectedHeight) {
  ByteReader r(file);
  ShadowMap m = emptyShadowMap(expectedWidth, expectedHeight);
  m.version = r.u32();
  const std::uint32_t w = r.u32(), h = r.u32();
  const std::uint64_t need = static_cast<std::uint64_t>(w) * h;
  if (need != r.remaining())
    throw FormatError("shadow map " + std::to_string(w) + "x" + std::to_string(h) + " needs " + std::to_string(need) +
                      " bytes after the header, file has " + std::to_string(r.remaining()));
  m.fileWidth = static_cast<int>(w);
  m.fileHeight = static_cast<int>(h);
  if (m.fileWidth != expectedWidth || m.fileHeight != expectedHeight) {
    m.status = ShadowMap::Status::WrongSize;  // the game zero-fills: no baked shadows
    return m;
  }
  const auto bytes = r.bytes(static_cast<std::size_t>(need));
  m.depth.assign(bytes.begin(), bytes.end());
  m.status = ShadowMap::Status::Loaded;
  return m;
}

}  // namespace supreme::level
