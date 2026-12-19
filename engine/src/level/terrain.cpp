#include "level/terrain.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

#include "core/bytes.hpp"
#include "level/files.hpp"

namespace supreme::level {

FloatGrid decodeFloatGrid(std::span<const std::uint8_t> file) {
  ByteReader r(file);
  const std::uint32_t w = r.u32();
  const std::uint32_t h = r.u32();
  const std::uint64_t expected = 8ull + 4ull * w * h;
  if (expected != file.size())
    throw FormatError("float grid " + std::to_string(w) + "x" + std::to_string(h) + " needs " +
                      std::to_string(expected) + " bytes, file has " + std::to_string(file.size()));
  FloatGrid g;
  g.width = static_cast<int>(w);
  g.height = static_cast<int>(h);
  g.values.resize(static_cast<std::size_t>(w) * h);
  for (float& v : g.values) v = r.f32();
  return g;
}

// ---- Terrain ------------------------------------------------------------------------------------

Terrain::Terrain(int width, int height, float ps, std::vector<float> F, Source source)
    : width_(width), height_(height), ps_(ps), source_(source), F_(std::move(F)) {
  if (width <= 0 || height <= 0 || F_.size() != static_cast<std::size_t>(width) * height)
    throw std::invalid_argument("Terrain: grid size does not match its data");
  if (!(ps > 0)) throw std::invalid_argument("Terrain: height_map_pixel_size must be positive");
}

namespace {

// Uniform cubic B-spline basis and its derivative at t in [0, 1).
void basis(double t, double w[4]) {
  const double t2 = t * t, t3 = t2 * t, s = 1.0 - t;
  w[0] = s * s * s / 6.0;
  w[1] = (3.0 * t3 - 6.0 * t2 + 4.0) / 6.0;
  w[2] = (-3.0 * t3 + 3.0 * t2 + 3.0 * t + 1.0) / 6.0;
  w[3] = t3 / 6.0;
}

void basisDerivative(double t, double d[4]) {
  const double t2 = t * t, s = 1.0 - t;
  d[0] = -s * s / 2.0;
  d[1] = (3.0 * t2 - 4.0 * t) / 2.0;
  d[2] = (-3.0 * t2 + 2.0 * t + 1.0) / 2.0;
  d[3] = t2 / 2.0;
}

// Splits a grid coordinate into the first control index and the fraction. Far-away coordinates are
// pulled in first (all four indices clamp to the edge there anyway, and the weights sum to 1).
void split(double p, int cells, int& i0, double& t) {
  p = std::clamp(p, -8.0, static_cast<double>(cells) + 8.0);
  const double f = std::floor(p);
  i0 = static_cast<int>(f);
  t = p - f;
}

}  // namespace

double Terrain::sample(double x, double z) const {
  if (F_.empty() || std::isnan(x) || std::isnan(z)) return std::nan("");
  int ix, iz;
  double tx, tz, wx[4], wz[4];
  split(x / ps_ - 2.0, width_, ix, tx);
  split(z / ps_ - 2.0, height_, iz, tz);
  basis(tx, wx);
  basis(tz, wz);
  double acc = 0.0;
  for (int a = 0; a < 4; ++a) {
    const int zi = std::clamp(iz + a, 0, height_ - 1);
    double row = 0.0;
    for (int c = 0; c < 4; ++c) row += wx[c] * F_[static_cast<std::size_t>(zi) * width_ + std::clamp(ix + c, 0, width_ - 1)];
    acc += wz[a] * row;
  }
  return acc * ps_;
}

Vec3 Terrain::normal(double x, double z) const {
  if (F_.empty() || std::isnan(x) || std::isnan(z)) return {0, -1, 0};
  int ix, iz;
  double tx, tz, wx[4], wz[4], dx[4], dz[4];
  split(x / ps_ - 2.0, width_, ix, tx);
  split(z / ps_ - 2.0, height_, iz, tz);
  basis(tx, wx);
  basis(tz, wz);
  basisDerivative(tx, dx);
  basisDerivative(tz, dz);
  // y = ps * S(x/ps - 2, z/ps - 2), so dy/dx = dS/du and dy/dz = dS/dv.
  double gx = 0.0, gz = 0.0;
  for (int a = 0; a < 4; ++a) {
    const int zi = std::clamp(iz + a, 0, height_ - 1);
    double rowW = 0.0, rowD = 0.0;
    for (int c = 0; c < 4; ++c) {
      const double f = F_[static_cast<std::size_t>(zi) * width_ + std::clamp(ix + c, 0, width_ - 1)];
      rowW += wx[c] * f;
      rowD += dx[c] * f;
    }
    gx += wz[a] * rowD;
    gz += dz[a] * rowW;
  }
  // The surface is y - h(x, z) = 0; (h_x, -1, h_z) points towards smaller y, i.e. up.
  const double len = std::sqrt(gx * gx + 1.0 + gz * gz);
  return {static_cast<float>(gx / len), static_cast<float>(-1.0 / len), static_cast<float>(gz / len)};
}

// ---- loading ------------------------------------------------------------------------------------

namespace {

// Byte 0 of a TGA pixel, which the game reads: blue in a 24/32-bit TGA (RGBA index 2 after decoding).
double tgaByte0(const Image& img, int x, int z) { return img.pixel(x, z)[2]; }

// Supreme_Game.dll 0x10121130: bilinear sample of byte 0 at normalised (u, v) in [0, 1).
double bilinearByte0(const Image& img, double u, double v) {
  const int w = img.width, h = img.height;
  const double fx = w * u, fz = h * v;
  int ix = static_cast<int>(std::floor(fx)), iz = static_cast<int>(std::floor(fz));
  double tx = fx - ix, tz = fz - iz;
  if (ix >= w - 1) ix = w - 2, tx = 1.0;
  if (iz >= h - 1) iz = h - 2, tz = 1.0;
  // Degenerate 1-pixel-wide images: sample the single column / row.
  const int ix1 = std::min(ix + 1, w - 1), iz1 = std::min(iz + 1, h - 1);
  ix = std::max(ix, 0), iz = std::max(iz, 0);
  const double c00 = tgaByte0(img, ix, iz), c10 = tgaByte0(img, ix1, iz);
  const double c01 = tgaByte0(img, ix, iz1), c11 = tgaByte0(img, ix1, iz1);
  const double a = c00 + (c10 - c00) * tx;
  const double b = c01 + (c11 - c01) * tx;
  return a + (b - a) * tz;
}

Image loadImage(const GameFs& fs, const std::string& path) {
  const auto bytes = readRequired(fs, path);
  std::string error;
  auto img = decodeImage(bytes, &error);
  if (!img) throw LevelError(path, "cannot decode image: " + error);
  if (img->width == 0 || img->height == 0) throw LevelError(path, "empty image");
  return std::move(*img);
}

constexpr float kDeltaLimit = 1e6f;

std::string shortFloat(float v) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.8g", static_cast<double>(v));
  return buf;
}

}  // namespace

std::vector<float> tgaHeights(const Image& detail, const Image* profile, Vec3 profileRange, Vec3 heightRange) {
  const int w = detail.width, h = detail.height;
  std::vector<float> raw(static_cast<std::size_t>(w) * h);
  const double pScale = (static_cast<double>(profileRange.y) - profileRange.x) / 255.0;
  const double hScale = (static_cast<double>(heightRange.y) - heightRange.x) / 255.0;
  for (int i = 0; i < h; ++i) {
    for (int j = 0; j < w; ++j) {
      double v = 0.0;
      if (profile)
        v += bilinearByte0(*profile, static_cast<double>(j) / w, static_cast<double>(i) / h) * pScale + profileRange.x;
      v += tgaByte0(detail, j, i) * hScale + heightRange.x;
      raw[static_cast<std::size_t>(i) * w + j] = static_cast<float>(v);
    }
  }
  return raw;
}

Terrain loadTerrain(const GameFs& fs, const ResourceConfig& rc, Warnings& warnings) {
  int w = 0, h = 0;
  std::vector<float> raw;
  Terrain::Source source = Terrain::Source::Grid;
  std::string what;
  if (!rc.binaryMapFile.empty()) {
    what = rc.binaryMapFile;
    FloatGrid g = withPath(what, [&] { return decodeFloatGrid(readRequired(fs, what)); });
    w = g.width, h = g.height;
    raw = std::move(g.values);
    for (float& v : raw) v *= rc.binaryMapScale;
    source = Terrain::Source::Binary;
  } else {
    if (rc.heightMapFile.empty()) throw LevelError("Resource_Config", "neither binary_map_file nor height_map_file is set");
    what = rc.heightMapFile;
    const Image detail = loadImage(fs, rc.heightMapFile);
    std::optional<Image> profile;
    if (!rc.profileMapFile.empty()) profile = loadImage(fs, rc.profileMapFile);
    w = detail.width, h = detail.height;
    raw = tgaHeights(detail, profile ? &*profile : nullptr, rc.profileMapRange, rc.heightMapRange);
    source = Terrain::Source::Tga;
  }
  if (w % 32 || h % 32)
    throw LevelError(what, "height map " + std::to_string(w) + "x" + std::to_string(h) + " is not a multiple of 32");
  if (!(rc.heightMapPixelSize > 0)) throw LevelError(what, "height_map_pixel_size must be positive");

  int clamped = 0;
  if (!rc.heightMapDeltaFile.empty()) {
    if (auto bytes = fs.readBytes(rc.heightMapDeltaFile)) {
      const std::string& dp = rc.heightMapDeltaFile;
      const FloatGrid delta = withPath(dp, [&] { return decodeFloatGrid(*bytes); });
      if (delta.width != w || delta.height != h)
        throw LevelError(dp, "delta map " + std::to_string(delta.width) + "x" + std::to_string(delta.height) +
                                 " does not match the height map " + std::to_string(w) + "x" + std::to_string(h));
      for (std::size_t k = 0; k < raw.size(); ++k) {
        const float d = delta.values[k];
        if (!std::isfinite(d) || std::fabs(d) > kDeltaLimit) {
          if (clamped == 0)
            warnings.push_back(dp + ": garbage delta value " + shortFloat(d) + " at row " +
                               std::to_string(k / w) + ", column " + std::to_string(k % w) + " treated as 0");
          ++clamped;
          continue;
        }
        raw[k] -= d;
      }
      if (clamped > 1) warnings.push_back(dp + ": " + std::to_string(clamped) + " garbage delta values treated as 0");
    } else {
      warnings.push_back(rc.heightMapDeltaFile + ": height delta file missing, using no delta");
    }
  }
  Terrain t(w, h, rc.heightMapPixelSize, std::move(raw), source);
  t.clampedDeltaValues = clamped;
  return t;
}

}  // namespace supreme::level
