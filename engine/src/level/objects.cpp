#include "level/objects.hpp"

#include <algorithm>
#include <charconv>
#include <system_error>

#include "core/config.hpp"
#include "core/strings.hpp"
#include "level/terrain.hpp"

namespace supreme::level {

namespace {

constexpr std::string_view kCheckPointPrefix = "Check_Point_";

Fence readFence(const config::Segment& s) {
  Fence f;
  f.name = s.string("name");
  f.materialFlags = readInt(s, "material_flags");
  f.height = readFloat(s, "height", f.height);
  f.width = readFloat(s, "width", f.width);
  f.depth = readFloat(s, "depth", f.depth);
  f.heightRandomMultiplier = readFloat(s, "height_random_multiplier");
  f.widthRandomMultiplier = readFloat(s, "width_random_multiplier");
  f.depthRandomMultiplier = readFloat(s, "depth_random_multiplier");
  f.locationOffset = readVec3(s, "location_offset");
  f.trimeshIdxList = s.string("trimesh_idx_list");
  f.transparent = readInt(s, "transparent") != 0;
  f.safetySpline = readInt(s, "safety_spline") != 0;
  if (const config::Value* cp = s.find("control_points"); cp && cp->isList())
    for (const config::Value& p : cp->list) f.controlPoints.push_back(toVec3(p));
  f.config = &s;
  return f;
}

CameraInfo readCamera(const config::Segment& s, std::size_t index) {
  CameraInfo c;
  c.object = index;
  c.cameraType = readInt(s, "camera_type");
  c.viewAngle = readVec3(s, "view_angle");
  c.viewDistance = readVec3(s, "view_distance");
  c.viewRoll = readVec3(s, "view_roll");
  c.cameraTarget = readVec3(s, "camera_target");
  c.cameraShake = readVec3(s, "camera_shake");
  c.cameraSpeed = readVec3(s, "camera_speed");
  c.cameraRangeStart = readFloat(s, "camera_range_start");
  c.cameraRangeEnd = readFloat(s, "camera_range_end");
  c.timeout = readFloat(s, "timeout");
  c.time = readFloat(s, "time");
  return c;
}

}  // namespace

Objects readObjects(ConfigDoc document, const Terrain& terrain, PlacementOffset offset) {
  Objects out;
  out.document = std::move(document);
  if (!out.document) return out;
  for (const config::Segment* s : out.document->segments()) {
    if (equalsIgnoreCase(s->name, "Fence")) {
      out.fences.push_back(readFence(*s));
      continue;
    }
    PlacedObject o;
    o.type = s->name;
    o.uniformScale = readFloat(*s, "uniform_scale", 1.0f);
    o.loc = readVec3(*s, "loc");
    o.levelInclusionMask = readInt(*s, "level_inclusion_mask", -1);
    o.offset = readVec3(*s, "offset");
    o.quat = readQuat(*s, "quat");
    o.meltHeight = readFloat(*s, "melt_height");
    o.config = s;
    const float x = o.loc.x + offset.x, z = o.loc.z + offset.z;
    o.position = Vec3{x, static_cast<float>(terrain.sample(x, z)), z} + o.offset;

    const std::size_t index = out.objects.size();
    const std::string_view type = o.type;
    if (equalsIgnoreCase(type, "Camera")) {
      out.cameras.push_back(readCamera(*s, index));
    } else if (equalsIgnoreCase(type, "Player_Start_Location")) {
      out.playerStarts.push_back(index);
    } else if (equalsIgnoreCase(type, "Start_Point")) {
      if (!out.startPoint) out.startPoint = index;
    } else if (equalsIgnoreCase(type, "Finish_Point")) {
      if (!out.finishPoint) out.finishPoint = index;
    } else if (type.size() > kCheckPointPrefix.size() &&
               equalsIgnoreCase(type.substr(0, kCheckPointPrefix.size()), kCheckPointPrefix)) {
      const std::string_view digits = type.substr(kCheckPointPrefix.size());
      int n = 0;
      const auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), n);
      if (ec == std::errc() && end == digits.data() + digits.size()) out.checkPoints.emplace_back(n, index);
    }
    out.objects.push_back(std::move(o));
  }
  std::stable_sort(out.checkPoints.begin(), out.checkPoints.end(),
                   [](const auto& a, const auto& b) { return a.first < b.first; });
  return out;
}

std::vector<std::size_t> Objects::ofType(std::string_view type) const {
  std::vector<std::size_t> out;
  for (std::size_t i = 0; i < objects.size(); ++i)
    if (equalsIgnoreCase(objects[i].type, type)) out.push_back(i);
  return out;
}

const PlacedObject* Objects::first(std::string_view type) const {
  for (const PlacedObject& o : objects)
    if (equalsIgnoreCase(o.type, type)) return &o;
  return nullptr;
}

}  // namespace supreme::level
