#include "level/types.hpp"

#include <cmath>

#include "core/config.hpp"
#include "level/files.hpp"

namespace supreme::level {

std::array<float, 9> Quat::matrix() const {
  double qw = w, qx = x, qy = y, qz = z;
  const double n = std::sqrt(qw * qw + qx * qx + qy * qy + qz * qz);
  if (n == 0.0) return {1, 0, 0, 0, 1, 0, 0, 0, 1};
  qw /= n, qx /= n, qy /= n, qz /= n;
  auto f = [](double v) { return static_cast<float>(v); };
  return {f(1 - 2 * (qy * qy + qz * qz)), f(2 * (qx * qy - qz * qw)),     f(2 * (qx * qz + qy * qw)),
          f(2 * (qx * qy + qz * qw)),     f(1 - 2 * (qx * qx + qz * qz)), f(2 * (qy * qz - qx * qw)),
          f(2 * (qx * qz - qy * qw)),     f(2 * (qy * qz + qx * qw)),     f(1 - 2 * (qx * qx + qy * qy))};
}

Vec3 toVec3(const config::Value& value, Vec3 fallback) {
  if (!value.isList()) return fallback;
  return {static_cast<float>(value.at(0, fallback.x)), static_cast<float>(value.at(1, fallback.y)),
          static_cast<float>(value.at(2, fallback.z))};
}

Vec3 readVec3(const config::Segment& seg, const char* key, Vec3 fallback) {
  const config::Value* v = seg.find(key);
  return v ? toVec3(*v, fallback) : fallback;
}

Quat readQuat(const config::Segment& seg, const char* key) {
  Quat q;
  const config::Value* v = seg.find(key);
  if (!v || !v->isList() || v->list.empty()) return q;
  q.w = static_cast<float>(v->list[0].number(1.0));
  if (v->list.size() > 1) {
    const Vec3 axis = toVec3(v->list[1]);
    q.x = axis.x, q.y = axis.y, q.z = axis.z;
  }
  return q;
}

float readFloat(const config::Segment& seg, const char* key, float fallback) {
  return static_cast<float>(seg.number(key, fallback));
}

int readInt(const config::Segment& seg, const char* key, int fallback) {
  const config::Value* v = seg.find(key);
  if (!v || !v->isNumber()) return fallback;
  return v->kind == config::Value::Kind::Int ? static_cast<int>(v->integer) : static_cast<int>(v->real);
}

// ---- files --------------------------------------------------------------------------------------

std::vector<std::uint8_t> readRequired(const GameFs& fs, const std::string& path) {
  if (path.empty()) throw LevelError("(empty path)", "no file named");
  auto bytes = fs.readBytes(path);
  if (!bytes) throw LevelError(path, "not found");
  return std::move(*bytes);
}

ConfigDoc parseConfig(std::string_view text, const std::string& path) {
  return withPath(path, [&] { return std::make_shared<const config::Segment>(config::parse(text)); });
}

ConfigDoc loadConfig(const GameFs& fs, const std::string& path) {
  const auto bytes = readRequired(fs, path);
  return parseConfig(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), path);
}

ConfigDoc loadOptionalConfig(const GameFs& fs, const std::string& path) {
  if (path.empty()) return nullptr;
  auto bytes = fs.readBytes(path);
  if (!bytes) return nullptr;
  return parseConfig(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()), path);
}

}  // namespace supreme::level
