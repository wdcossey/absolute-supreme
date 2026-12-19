#pragma once
// Object_Data.txt (docs/research/formats-levels.md section 7.1): a flat list of segments whose name
// is the object type. Every segment except `Fence` is a placed object; `Fence` is a mesh swept along
// a spline. Cameras, start/finish/check points and player start locations are placed objects with
// a special type name.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "level/types.hpp"

namespace supreme::level {

class Terrain;

struct PlacedObject {
  std::string type;             // segment name, e.g. "Tree_Fir_2"; its class is "<type>_Class"
  Vec3 loc;                     // as written (y is a stale editor value, the game ignores it)
  float uniformScale = 1;
  std::int32_t levelInclusionMask = -1;
  Vec3 offset;                  // added after snapping to the ground
  Quat quat;                    // {w, {x, y, z}}
  float meltHeight = 0;
  // Where the game puts it (placement, 0x100d38c0):
  //   (loc.x + ox, ground(loc.x + ox, loc.z + oz), loc.z + oz) + offset
  // with (ox, oz) = Detail_Config's object_location_offset_x/z (0 in the stock data).
  Vec3 position;
  const config::Segment* config = nullptr;  // the whole segment (extra keys such as camera fields)
};

// A Camera segment's extra keys (replay / TV cameras). `object` indexes Objects::objects.
struct CameraInfo {
  std::size_t object = 0;
  int cameraType = 0;
  Vec3 viewAngle, viewDistance, viewRoll, cameraTarget, cameraShake, cameraSpeed;
  float cameraRangeStart = 0, cameraRangeEnd = 0;
  float timeout = 0, time = 0;
};

struct Fence {
  std::string name;
  int materialFlags = 0;
  float height = 1, width = 1, depth = 1;
  float heightRandomMultiplier = 0, widthRandomMultiplier = 0, depthRandomMultiplier = 0;
  Vec3 locationOffset;
  std::string trimeshIdxList;  // e.g. "41": Fence_Mesh idx entries in Object_Classes
  bool transparent = false;
  bool safetySpline = false;
  std::vector<Vec3> controlPoints;  // {x, 0, z}: y is not used
  const config::Segment* config = nullptr;
};

struct Objects {
  ConfigDoc document;                 // keeps the `config` pointers valid
  std::vector<PlacedObject> objects;  // every non-Fence segment, in file order
  std::vector<Fence> fences;
  std::vector<CameraInfo> cameras;
  // Indices into `objects` of the special types.
  std::vector<std::size_t> playerStarts;        // Player_Start_Location
  std::optional<std::size_t> startPoint;        // Start_Point (first)
  std::optional<std::size_t> finishPoint;       // Finish_Point (first)
  std::vector<std::pair<int, std::size_t>> checkPoints;  // Check_Point_<n>: (n, index), sorted by n

  std::vector<std::size_t> ofType(std::string_view type) const;  // case-insensitive
  const PlacedObject* first(std::string_view type) const;
};

struct PlacementOffset {
  float x = 0, z = 0;  // Detail_Config.txt object_location_offset_x / _z
};

// Reads a parsed Object_Data and places every object on the terrain.
Objects readObjects(ConfigDoc document, const Terrain& terrain, PlacementOffset offset = {});

}  // namespace supreme::level
