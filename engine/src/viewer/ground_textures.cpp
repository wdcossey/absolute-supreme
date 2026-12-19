#include "viewer/ground_textures.hpp"

#include <algorithm>
#include <cmath>

#include "core/image.hpp"

namespace supreme::viewer {

namespace {

// Bilinear resample of an RGBA image into a size x size square (repeat-wrapped, as tiles are).
void resample(const Image& src, int size, std::uint8_t* out) {
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      const float fx = (static_cast<float>(x) + 0.5f) * static_cast<float>(src.width) / static_cast<float>(size) - 0.5f;
      const float fy = (static_cast<float>(y) + 0.5f) * static_cast<float>(src.height) / static_cast<float>(size) - 0.5f;
      const int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
      const float tx = fx - static_cast<float>(x0), ty = fy - static_cast<float>(y0);
      auto px = [&](int xi, int yi) {
        xi = ((xi % src.width) + src.width) % src.width;
        yi = ((yi % src.height) + src.height) % src.height;
        return src.pixel(xi, yi);
      };
      const std::uint8_t* a = px(x0, y0);
      const std::uint8_t* b = px(x0 + 1, y0);
      const std::uint8_t* c = px(x0, y0 + 1);
      const std::uint8_t* d = px(x0 + 1, y0 + 1);
      for (int ch = 0; ch < 4; ++ch) {
        const float top = static_cast<float>(a[ch]) + (static_cast<float>(b[ch]) - static_cast<float>(a[ch])) * tx;
        const float bottom = static_cast<float>(c[ch]) + (static_cast<float>(d[ch]) - static_cast<float>(c[ch])) * tx;
        const float v = top + (bottom - top) * ty;
        out[(static_cast<std::size_t>(y) * size + x) * 4 + ch] = static_cast<std::uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f));
      }
    }
  }
}

}  // namespace

std::string resolveTexture(const GameFs& fs, const std::string& path) {
  if (path.empty()) return {};
  const std::size_t slash = path.find_last_of("/\\");
  const std::string dir = slash == std::string::npos ? std::string() : path.substr(0, slash);
  const std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
  auto in = [&](const char* res, const char* depth) {
    return GameFs::join(GameFs::join(GameFs::join(dir, res), depth), file);
  };
  const std::string candidates[] = {in("hires", "24bit"), path,           in("medres", "24bit"), in("lores", "24bit"),
                                    in("vlores", "24bit"), in("hires", "256"), in("medres", "256"), in("lores", "256"),
                                    in("vlores", "256")};
  for (const std::string& c : candidates) {
    if (auto real = fs.resolve(c)) return real->string();
  }
  return {};
}

GroundTextureSet loadGroundTextures(const GameFs& fs, const level::LandMaterials& materials) {
  GroundTextureSet set;
  set.count = static_cast<int>(std::min<std::size_t>(materials.materials.size(), level::kMaxMaterials));
  const int size = kGroundTextureSize;
  set.layers.assign(static_cast<std::size_t>(std::max(set.count, 1)) * size * size * 4, 128);
  for (int i = 0; i < set.count; ++i) {
    const level::LandMaterial& m = materials.materials[static_cast<std::size_t>(i)];
    set.textureU[static_cast<std::size_t>(i)] = m.config.textureU;
    set.textureV[static_cast<std::size_t>(i)] = m.config.textureV;
    set.isVoid[static_cast<std::size_t>(i)] = m.isVoid ? 1.0f : 0.0f;
    std::string real = resolveTexture(fs, m.config.textureFile);
    set.resolved.push_back(real);
    if (real.empty()) continue;
    auto bytes = readFileBytes(real);
    if (!bytes) continue;
    auto img = decodeImage(*bytes);
    if (!img || img->width == 0) continue;
    resample(*img, size, set.layers.data() + static_cast<std::size_t>(i) * size * size * 4);
  }
  return set;
}

}  // namespace supreme::viewer
