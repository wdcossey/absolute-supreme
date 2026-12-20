#include "physics/tuning.hpp"

#include <optional>

namespace supreme::physics {
namespace {

float key(const config::Segment& root, std::string_view name, float fallback) {
  return static_cast<float>(root.number(name, fallback));
}

std::optional<config::Segment> parseFile(const GameFs& fs, std::string_view path) {
  const auto text = fs.readText(path);
  if (!text) return std::nullopt;
  try {
    return config::parse(*text);
  } catch (const config::ParseError&) {
    return std::nullopt;
  }
}

}  // namespace

GenericPhysics GenericPhysics::parse(const config::Segment& root) {
  GenericPhysics g;
#define SUPREME_KEY(k) g.k = key(root, #k, g.k)
  SUPREME_KEY(normal_friction_coeff);
  SUPREME_KEY(air_fluid_friction_coeff);
  SUPREME_KEY(air_fluid_friction_coeff_fall);
  SUPREME_KEY(board_canting_friction_coeff);
  SUPREME_KEY(board_friction_coeff);
  SUPREME_KEY(board_friction_scale);
  SUPREME_KEY(board_dir_scale_air);
  SUPREME_KEY(board_dir_scale);
  SUPREME_KEY(updown_dir_scale);
  SUPREME_KEY(halfpipe_board_canting_friction_coeff);
  SUPREME_KEY(halfpipe_board_friction_coeff);
  SUPREME_KEY(turning_factor);
  SUPREME_KEY(squat_control_factor);
  SUPREME_KEY(squat_speed_limit);
  SUPREME_KEY(squat_fluid_friction_factor);
  SUPREME_KEY(reference_speed);
  SUPREME_KEY(reference_speed_factor);
  SUPREME_KEY(halfpipe_reference_speed);
  SUPREME_KEY(halfpipe_reference_speed_factor);
  SUPREME_KEY(canting_damping_start_speed);
  SUPREME_KEY(canting_damping_end_speed);
  SUPREME_KEY(max_canting_damping);
  SUPREME_KEY(start_height);
  SUPREME_KEY(landing_reacting_time);
  SUPREME_KEY(landing_prediction_offset);
  SUPREME_KEY(landing_start_height);
  SUPREME_KEY(fall_end_speed);
  SUPREME_KEY(fall_impulse_limit);
  SUPREME_KEY(fall_wait_time);
  SUPREME_KEY(fall_friction_factor_fluid);
  SUPREME_KEY(fall_friction_factor_norm);
  SUPREME_KEY(hjf_p_factor);
  SUPREME_KEY(hjf_d_factor);
  SUPREME_KEY(hjf_plane_pos_width);
  SUPREME_KEY(hjf_plane_neg_width);
  SUPREME_KEY(spin_scale);
  SUPREME_KEY(flip_scale);
  SUPREME_KEY(jump_init_magnitude_factor);
  SUPREME_KEY(jump_max_load_time);
  SUPREME_KEY(jump_move_time_len);
  SUPREME_KEY(jump_move_up);
  SUPREME_KEY(start_push_speed_limit);
  SUPREME_KEY(start_push_impulse_speed);
  SUPREME_KEY(tumble_impulse_limit);
#undef SUPREME_KEY
  return g;
}

PlayerPhysics PlayerPhysics::parse(const config::Segment& root) {
  PlayerPhysics p;
  p.fluid_friction_coeff = key(root, "fluid_friction_coeff", p.fluid_friction_coeff);
  p.mass = key(root, "mass", p.mass);
  p.max_jump_impulse = key(root, "max_jump_impulse", p.max_jump_impulse);
  return p;
}

BoardPhysics BoardPhysics::parse(const config::Segment& root) {
  BoardPhysics b;
  b.norm_friction_scale = key(root, "norm_friction_scale", b.norm_friction_scale);
  b.dir_friction_scale = key(root, "dir_friction_scale", b.dir_friction_scale);
  b.speed_compesation_scale = key(root, "speed_compesation_scale", b.speed_compesation_scale);
  return b;
}

MaterialPhysics MaterialPhysics::parse(const config::Segment& root) {
  MaterialPhysics m;
  m.friction_factor = key(root, "friction_factor", m.friction_factor);
  m.fluid_friction_factor = key(root, "fluid_friction_factor", m.fluid_friction_factor);
  m.direction_friction_factor = key(root, "direction_friction_factor", m.direction_friction_factor);
  m.snow_depth_player = key(root, "snow_depth_player", m.snow_depth_player);
  return m;
}

MaterialPhysics MaterialPhysics::mix(const MaterialPhysics& a, float w0, const MaterialPhysics& b, float w1) noexcept {
  MaterialPhysics m;
  m.friction_factor = a.friction_factor * w0 + b.friction_factor * w1;
  m.fluid_friction_factor = a.fluid_friction_factor * w0 + b.fluid_friction_factor * w1;
  m.direction_friction_factor = a.direction_friction_factor * w0 + b.direction_friction_factor * w1;
  m.snow_depth_player = a.snow_depth_player * w0 + b.snow_depth_player * w1;
  return m;
}

bool loadGeneric(const GameFs& fs, GenericPhysics& out, std::string_view path) {
  const auto root = parseFile(fs, path);
  out = root ? GenericPhysics::parse(*root) : GenericPhysics{};
  return root.has_value();
}

bool loadPlayer(const GameFs& fs, std::string_view plrcnfPath, PlayerPhysics& out) {
  const auto root = parseFile(fs, plrcnfPath);
  out = root ? PlayerPhysics::parse(*root) : PlayerPhysics{};
  return root.has_value();
}

bool loadBoard(const GameFs& fs, std::string_view boardcnfPath, BoardPhysics& out) {
  const auto root = parseFile(fs, boardcnfPath);
  out = root ? BoardPhysics::parse(*root) : BoardPhysics{};
  return root.has_value();
}

}  // namespace supreme::physics
