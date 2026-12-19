#include "anim/rider.hpp"

#include "core/bytes.hpp"
#include "core/strings.hpp"

namespace supreme::anim {

namespace {

constexpr std::array<std::string_view, kSlotCount> kHandles = {
    "canting_down0",    "canting_down0_tilt", "canting_down1",     "canting_down1_tilt", "canting_squat",
    "push",             "b_flip_push",        "f_flip_push",       "bs_spin_push",       "fs_spin_push",
    "ollie",            "landing",            "landing_left",      "landing_right",      "on_air",
    "stance_simple",    "start_push",         "fall_roll",         "fall_roll_air",      "fall_ground_face",
    "fall_ground_back", "fall_falling_face",  "fall_falling_back", "tumble_front",       "tumble_back",
    "tumble_left",      "tumble_right",       "null_trick",        "trick0",             "trick1",
    "trick2",           "trick3",             "trick4",            "trick5",             "trick6",
    "trick7",           "trick8",             "trick9",            "trick10",            "trick11",
    "trick12",          "trick13",            "trick14",           "trick15",
};

constexpr std::array<std::string_view, kTrickCount + 1> kTrickNames = {
    "",          "Mute",       "Slob", "Nosegrab",   "Method", "Melanchollie",
    "Stalefish", "Tailgrab",   "Indy", "Japan Air",  "Backside Shifty",
    "Nosebone",  "Frontside Shifty",   "Lien",       "Roast Beef", "Stiffy", "Candle",
};

}  // namespace

std::string_view slotHandle(int slot) { return kHandles.at(static_cast<std::size_t>(slot)); }

int slotOfHandle(std::string_view handle) noexcept {
  for (std::size_t i = 0; i < kHandles.size(); ++i)
    if (equalsIgnoreCase(kHandles[i], handle)) return static_cast<int>(i);
  return -1;
}

std::string_view trickName(int trickId) noexcept {
  if (trickId < 0 || trickId > kTrickCount) return {};
  return kTrickNames[static_cast<std::size_t>(trickId)];
}

BoneConfig BoneConfig::parse(const config::Segment& root) {
  BoneConfig c;
  if (const config::Segment* bc = root.segment("bone_config")) {
    c.configName = bc->string("config_name");
    c.defSkl = bc->string("def_skl");
    c.infoSkin = bc->string("info_skin");
  }
  if (const config::Segment* info = root.segment("info_skin"))
    for (const config::Segment* p : info->segments("skin_point")) c.skinPoints.push_back(p->string("handle"));
  if (const config::Segment* data = root.segment("sequence_data")) {
    for (const config::Segment* s : data->segments("seq")) {
      SequenceDef def;
      def.handle = s->string("handle");
      def.filename = s->string("filename");
      def.breakPoint = static_cast<float>(s->number("break_point", 0.0));
      c.sequences.push_back(std::move(def));
    }
  }
  return c;
}

const SequenceDef* BoneConfig::find(std::string_view handle) const noexcept {
  for (const SequenceDef& d : sequences)
    if (equalsIgnoreCase(d.handle, handle)) return &d;
  return nullptr;
}

std::vector<PlayerType> parsePlayerTypes(const config::Segment& root) {
  std::vector<PlayerType> out;
  for (const config::Segment* p : root.segments("player")) {
    PlayerType t;
    t.boneConfigFile = p->string("bone_config_file");
    t.meshConfigFile = p->string("mesh_config_file");
    t.playerConfigFile = p->string("player_config_file");
    out.push_back(std::move(t));
  }
  return out;
}

Sequence loadSequence(const GameFs& fs, std::string_view path) {
  auto bytes = fs.readBytes(path);
  if (!bytes) throw LoadError("missing file " + std::string(path));
  try {
    return Sequence::parse(*bytes);
  } catch (const FormatError& e) {
    throw FormatError(std::string(path) + ": " + e.what());
  }
}

config::Segment loadConfig(const GameFs& fs, std::string_view path) {
  auto text = fs.readText(path);
  if (!text) throw LoadError("missing file " + std::string(path));
  return config::parse(*text);
}

RiderAnimations RiderAnimations::load(const GameFs& fs, std::string_view boneConfigPath, const LoadOptions& options) {
  RiderAnimations r;
  r.config = BoneConfig::parse(loadConfig(fs, boneConfigPath));
  if (r.config.defSkl.empty()) throw LoadError(std::string(boneConfigPath) + ": no def_skl");
  r.skeleton = Skeleton::fromSequence(loadSequence(fs, r.config.defSkl));
  const Mat3 rootRotation = gameRootRotation();
  for (int s = 0; s < kSlotCount; ++s) {
    const SequenceDef* def = r.config.find(slotHandle(s));
    if (!def) throw LoadError(std::string(boneConfigPath) + ": no sequence \"" + std::string(slotHandle(s)) + "\"");
    Sequence seq;
    try {
      seq = loadSequence(fs, def->filename).bind(r.skeleton);
    } catch (const BindError& e) {
      throw BindError(def->filename + ": " + e.what());
    }
    if (options.optimize) seq.optimize();
    if (options.rotateRoot) seq.rotateBone(static_cast<std::size_t>(r.skeleton.root()), rootRotation);
    const std::size_t i = static_cast<std::size_t>(s);
    r.slots[i] = std::move(seq);
    r.breakPoints[i] = def->breakPoint;
    r.files[i] = def->filename;
  }
  return r;
}

std::vector<TrickInfo> trickTable(const RiderAnimations& rider) {
  std::vector<TrickInfo> out;
  for (int id = 1; id <= kTrickCount; ++id) {
    const std::size_t s = static_cast<std::size_t>(trickSlot(id));
    TrickInfo t;
    t.id = id;
    t.slot = trickSlot(id);
    t.name = trickName(id);
    t.file = rider.files[s];
    t.length = rider.slots[s].length;
    t.breakPoint = rider.breakPoints[s];
    out.push_back(std::move(t));
  }
  return out;
}

}  // namespace supreme::anim
