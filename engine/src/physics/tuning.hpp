#pragma once
// The physics tuning the rider's tick reads, from four kinds of config file (engine/docs/physics.md):
//
//   Data/Characters/plrgencnf.txt           GenericPhysics   (Generic_Config, loader FUN_100904f0)
//   Data/Characters/<rider>/plrcnf.txt      PlayerPhysics    (Player_Config, loader FUN_1008ff20)
//   Data/Boards/<board>/boardcnf.txt        BoardPhysics     (board config, loader FUN_1007b780)
//   Data/Levels/Material_Configs/*.txt      MaterialPhysics  (Material_Physics, loader FUN_100c2ec0)
//
// Every default below is the game's own (used when a key is missing), not the shipped value.
#include <string>
#include <string_view>

#include "core/config.hpp"
#include "core/vfs.hpp"

namespace supreme::physics {

// plrgencnf.txt: only the keys the physics step uses (the rest drive animation, sound and tricks).
struct GenericPhysics {
  float normal_friction_coeff = 0.1f;                  // +0x48 Coulomb friction (times m g)
  float air_fluid_friction_coeff = 4.0f;               // +0x4c linear air drag, N per m/s
  float air_fluid_friction_coeff_fall = 12.0f;         // +0x50 the same while fallen
  float board_canting_friction_coeff = 0.5f;           // +0x54 edge grip from the canting angle
  float board_friction_coeff = 0.5f;                   // +0x58 edge grip, base
  float board_friction_scale = 200.0f;                 // +0x5c edge grip, overall scale
  float board_dir_scale_air = 0.7f;                    // +0x60 steering in the air (angular)
  float board_dir_scale = 0.7f;                        // +0x64 steering angle of the grip axis
  float updown_dir_scale = 2.2f;                       // +0x68 flip input in the air (angular)
  float halfpipe_board_canting_friction_coeff = 0.75f; // +0x6c
  float halfpipe_board_friction_coeff = 1.0f;          // +0x70
  float turning_factor = 0.16f;                        // +0x74 turning (angular)
  float squat_control_factor = 0.4f;                   // +0x7c steering scale while crouched
  float squat_speed_limit = 12.0f;                     // +0x80 crouching needs more speed than this
  float squat_fluid_friction_factor = 0.5f;            // +0x84 fluid friction factor while crouched
  float reference_speed = 20.0f;                       // +0x88 speed the rider is pulled towards
  float reference_speed_factor = 0.001f;               // +0x8c ... by this fraction per tick
  float halfpipe_reference_speed = 16.0f;              // +0x90
  float halfpipe_reference_speed_factor = 0.002f;      // +0x94
  float canting_damping_start_speed = 17.0f;           // +0x98 edge grip falls off from this speed ...
  float canting_damping_end_speed = 35.0f;             // +0x9c ... to this one ...
  float max_canting_damping = 0.15f;                   // +0xa0 ... down to this factor
  float start_height = 1.65f;                          // +0xb0 rider origin above the snow at a reset
  float landing_reacting_time = 0.5f;                  // +0xb4 landing prediction: seconds ahead ...
  float landing_prediction_offset = 0.8f;              // +0xb8 ... and this much lower
  float landing_start_height = 5.0f;                   // +0xc4 predict only this high above the snow
  float fall_end_speed = 0.5f;                         // +0xf4 a fall ends below this speed ...
  float fall_impulse_limit = 700.0f;                   // +0xf8 landing impact that makes the rider fall
  float fall_wait_time = 2.5f;                         // +0xfc ... after this long on the ground
  float fall_friction_factor_fluid = 10.0f;            // +0x100 fluid friction while fallen
  float fall_friction_factor_norm = 6.0f;              // +0x104 Coulomb factor while fallen
  float hjf_p_factor = -1.0f;                          // +0x108 halfpipe plane spring (per m, times m) ...
  float hjf_d_factor = -1.0f;                          // +0x10c ... and damping (times m)
  float hjf_plane_pos_width = 0.7f;                    // +0x110 the plane acts this far in front ...
  float hjf_plane_neg_width = 2.0f;                    // +0x114 ... and this far behind
  float spin_scale = 1.0f;                             // +0x118 take-off spin impulse (times m)
  float flip_scale = 2.5f;                             // +0x11c take-off flip impulse (times m)
  float jump_init_magnitude_factor = 0.6f;             // +0x120 jump strength without charging
  float jump_max_load_time = 2.0f;                     // +0x124 seconds of charging to full strength
  float jump_move_time_len = 0.04f;                    // +0x128 the jump push lasts this long ...
  float jump_move_up = 0.3f;                           // +0x12c ... and lifts the body this far
  float start_push_speed_limit = 2.5f;                 // +0x138 pushing off works below this speed
  float start_push_impulse_speed = 4.5f;               // +0x13c speed one push adds
  float tumble_impulse_limit = 200.0f;                 // +0x140 landing impact that makes the rider stumble

  static GenericPhysics parse(const config::Segment& root);
};

// plrcnf.txt of the rider (Particular_Player_Config).
struct PlayerPhysics {
  float fluid_friction_coeff = 3.0f;  // +0x34 linear drag on the snow, N per m/s (times the material's)
  float mass = 70.0f;                 // +0x58 kg; body mass and the gravity / friction weight
  float max_jump_impulse = 450.0f;    // +0x6c N s, a full jump along the rider's up axis

  static PlayerPhysics parse(const config::Segment& root);
};

// boardcnf.txt (all shipped boards use 1 for the three).
struct BoardPhysics {
  float norm_friction_scale = 1.0f;      // Coulomb friction scale
  float dir_friction_scale = 1.0f;       // edge grip scale
  float speed_compesation_scale = 1.0f;  // (sic) scales reference_speed

  static BoardPhysics parse(const config::Segment& root);
};

// The physics half of a ground material config.
struct MaterialPhysics {
  float friction_factor = 1.0f;            // +0x20 Coulomb friction factor
  float fluid_friction_factor = 1.0f;      // +0x24 fluid friction factor
  float direction_friction_factor = 1.0f;  // +0x28 edge grip factor
  float snow_depth_player = 0.0f;          // +0x2c (the leg IK's snow softness)

  static MaterialPhysics parse(const config::Segment& root);
  // w0 * a + w1 * b, how the game mixes the two materials of a material-map texel.
  static MaterialPhysics mix(const MaterialPhysics& a, float w0, const MaterialPhysics& b, float w1) noexcept;
};

// Read a config through the game folder. A missing or unparsable file leaves the defaults and returns
// false.
bool loadGeneric(const GameFs& fs, GenericPhysics& out, std::string_view path = "data/characters/plrgencnf.txt");
bool loadPlayer(const GameFs& fs, std::string_view plrcnfPath, PlayerPhysics& out);
bool loadBoard(const GameFs& fs, std::string_view boardcnfPath, BoardPhysics& out);

}  // namespace supreme::physics
