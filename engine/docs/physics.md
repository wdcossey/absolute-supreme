# Rider physics

How the game moves the rider: the rigid body, the forces of one tick and where every constant comes from.
Code: `src/physics` (phase 1: flight and riding without steering); tests: `tests/test_physics.cpp`
(synthetic) and `tests/test_physics_data.cpp` (against the shipped replays).

Markers: **[C]** confirmed in the binary (Supreme_Game.dll addresses) and, where it says so, against the
replays; **[I]** inferred, not proven. Source file names come from the game's assert strings
(`Player_Physics.cpp`).

## Units and the tick

- Metres, seconds, kilograms. World Y points down (x across the slope, z downhill), as everywhere in the
  engine. Gravity is `(0, +9.81, 0)`.
- One physics tick per 10 ms. The step size is the constant 0.01 in the physics step, not the frame time
  [C, FUN_10098360]. Replays record one frame per tick, so frame i+1 is one step after frame i.
- Gravity 9.81 is a constant in the binary (0x10169c48) [C]. Fitting free flights in the replays gives
  g = 9.806 (median over 788 clean flights) [C, data].
- Floats throughout (x87 code storing every intermediate as float).

## The rigid body [C]

The rider is one rigid body at player +0x208 (helpers in Supreme_Game.dll):

| Offset | Field |
|---|---|
| +0x00 | velocity v (derived; see below) |
| +0x0c | angular velocity w (derived) |
| +0x18 | acceleration (derived by FUN_10015dc0) |
| +0x30 / +0x34 | mass / inverse mass |
| +0x38 / +0x5c | body inertia / inverse inertia (3x3) |
| +0x80 | position x (the rider origin, the pelvis) |
| +0x8c | rotation R, model to world, row-major; columns = right, down, forward |
| +0xb0 | linear momentum P |
| +0xbc | angular momentum L |
| +0xcc | dt of the last step |
| +0xd0 .. +0x164 | copy of the state before the last step (FUN_10015810 puts it back) |

Operations:

- **Integrate** (FUN_100158b0, forces through the centre of mass only, no torque): save the state;
  P += (sum of forces) dt; v = P / m; w = R I^-1 R^T L; x += v dt (the new v: semi-implicit Euler);
  R += dt [w]x R.
- **Repose** (FUN_10015dc0): set x and R; v = (x - x_saved) / dt; P = m v, then P is rescaled to the
  length it had before the call. w and the acceleration are derived from the change too. So a contact
  correction changes the direction of travel, not the speed held in P; v (the actual move) can be
  shorter than |P| / m until the next integrate.
- **Set momentum size** (FUN_100161f0): P *= s / |P| when |P|^2 > FLT_EPSILON. v is not touched.
- **Impulse at a point** (FUN_10016030), **add angular momentum** (FUN_10016170), **clamp |L|**
  (FUN_100162a0; the step passes 2 m).
- Reset (FUN_10015480, from the physics reset FUN_10097b70): mass, inertia = a diagonal times mass /
  12 (0x1016aca4 = 1/12) [C], position, rotation, P = m * speed * direction. The diagonal itself is not
  traced [I]; phase 1 does not rotate the body, so it does not matter yet.

## One tick (FUN_10098360) [C]

The order inside the step; what phase 1 implements is marked **(P1)**.

1. Sample the ground material at the rider position (FUN_1009bd30: the two materials and weights of the
   material map texel, stored at physics +0..+0xc) **(P1)**.
2. Contact points: three points from a table (0x101c2548) transformed by a bone matrix of the current
   pose, smoothed 0.25 new + 0.75 old, and a fourth point (FUN_1009cb10). These are the board points
   the ground contact works with.
3. Optional cheat force; a rock-fall branch (on the ground only).
4. **Speed compensation (P1).** If the rider may ride (FUN_10096ca0, below) and v.y > 0 (moving
   downwards): |P| = m (Vref f + |v| (1 - f)). Vref = reference_speed * the board's
   speed_compesation_scale, f = reference_speed_factor (halfpipe: halfpipe_reference_speed and
   halfpipe_reference_speed_factor), set at reset in physics +0x420 / +0x424. Each downhill tick the
   speed closes a fraction f of its gap to Vref: 0.1 % per tick towards 20 m/s with the shipped values.
   Note that |v| is the move of the last tick, so on the ground this also drops the part of |P| the
   contact kept (above).
5. Halfpipe processing when the level's halfpipe flag is set (FUN_1009dad0, FUN_10080bb0, FUN_1009d970;
   the hjf_* plane keys). Not decoded.
6. **Forces (P1)**, air or ground branch, below, plus gravity (0, m * 9.81, 0), m = plrcnf mass.
7. **Integrate (P1)** with dt = 0.01, then clamp |L| to 2 m.
8. Object collisions: octree query (FUN_1009bef0, radius sqrt(d) * 0.5 + 1.3), impulses at contact points
   (FUN_10016030), sub-stepping.
9. Ground contact: the airborne flag (player +0x370) is set to 1, then FUN_1009cc30 (resting contact) and
   FUN_1009c250 for each board point clear it when a point touches. A touching point is pushed out of
   the terrain along the normal (FUN_1009c3e0: depth = p.y - h(x, z), normal = normalize(dh/dx, -1,
   dh/dz), up to five projections); depth is clamped to [0, 0.2], and inside a 0.1 m skin only an
   inward-moving point is corrected.
10. Pose from the points: target position from the corrected points, new position = 0.2 * integrated +
    0.8 * target; new rotation built from the points (FUN_1009c0a0, cross products; blended 0.995 /
    0.005 on the ground); then repose (FUN_10015dc0).
11. Jumps: while request +0x7c runs, the body is shifted by -up * jump_move_up / (jump_move_time_len *
    100) per tick (0.3 m over 4 ticks shipped); request +0x80 > 0 gives an impulse along -up of up to
    max_jump_impulse (plrcnf), and spin / flip angular impulses spin_scale * request +0x64 and
    flip_scale * request +0x68.
12. Push-out (FUN_1009c670, up to five tries, halving), snapshot: position (+0x3b4), Gram-Schmidt
    rotation (+0x3cc), speed (+0x394), velocity (+0x37c), filtered acceleration (+0x3a4), clearance
    (+0x398).

**May ride** (FUN_10096ca0): not fallen (request +0x98), and when the request is in the trick state (+0x18
== 6), both the spin and the flip input (+0x64, +0x68) are within 0.05. It gates the speed compensation
and the edge grip. Checked on the replays: during a spin trick the speed is not pulled, after landing it
is; a fallen rider has no pull [C, data].

### Air forces [C]

    F = -k_air v + gravity,     k_air = air_fluid_friction_coeff (shipped 4) or, fallen,
                                        air_fluid_friction_coeff_fall (shipped 14)

That is the whole linear air model: **there is no linear air control.** Input in the air is angular only:
steering turns the body with board_dir_scale_air, up / down with updown_dir_scale, and spin / flip
impulses come at take-off (step 11). The air branch of FUN_10098360 also damps internal accumulators
(+0x438, +0x444, +0x2c4) by 0.9954 per tick (0.95 on the ground).

### Ground forces [C]

Friction (one force):

    F_fric = -k v + (-v / |v|) mu m g
    mu = normal_friction_coeff * board norm_friction_scale * material friction_factor
    k  = plrcnf fluid_friction_coeff * material fluid_friction_factor
         (* squat_fluid_friction_factor while crouched, request +0x38)
    fallen: mu = fall_friction_factor_norm * norm_friction_scale * normal_friction_coeff,
            k  = fall_friction_factor_fluid * fluid_friction_coeff

The Coulomb part is weighted by m g, not by the contact force, so it is the same on any slope.

Edge grip (only when the rider may ride):

    n      = R col 0 (right) turned about R col 1 (down) by board_dir_scale * steer (request +0x24)
    c      = (board_canting_friction_coeff * sin|canting| + board_friction_coeff) * grip
             (halfpipe: halfpipe_board_canting_friction_coeff * sin|canting| + halfpipe_board_friction_coeff)
    F_grip = -c * falloff(|v|) * m * board_friction_scale
               * (board dir_friction_scale * material direction_friction_factor) * (n . v) n

canting = request +0x28, the value the replays record at frame +0x68. grip = physics +0x428 (1 for people,
1.5 for AI riders). falloff (table at physics +0x4f0, FUN_100d2f00) is 1 up to
canting_damping_start_speed and falls linearly to max_canting_damping at canting_damping_end_speed,
clamped (1 at 17 m/s to 0.15 at 60 m/s shipped). The turning torque (turning_factor) is not decoded in
detail.

Ground materials: the two materials of the material-map texel are mixed by their weights / 255 (factors
at Material_Physics +0x20 friction_factor, +0x24 fluid_friction_factor, +0x28
direction_friction_factor, +0x2c snow_depth_player, all default 1 except snow depth 0; FUN_100c2ec0).
The ice_* keys of plrgencnf are read but their use is not traced.

## Constants and where they come from

`plrgencnf.txt` (Data/Characters, Generic_Config at physics +0x1fc, reader FUN_100904f0). "Default" is the
game's value for a missing key [C]; "shipped" is the 1.035 file.

| Key | Offset | Default | Shipped | Used for |
|---|---|---|---|---|
| normal_friction_coeff | +0x48 | 0.1 | 0.075 | Coulomb friction |
| air_fluid_friction_coeff | +0x4c | 4 | 4 | air drag |
| air_fluid_friction_coeff_fall | +0x50 | 12 | 14 | air drag, fallen |
| board_canting_friction_coeff | +0x54 | 0.5 | 0.5 | edge grip from canting |
| board_friction_coeff | +0x58 | 0.5 | 0.5 | edge grip, base |
| board_friction_scale | +0x5c | 200 | 3.3 | edge grip, overall |
| board_dir_scale_air | +0x60 | 0.7 | 0.7 | steering in the air (angular) |
| board_dir_scale | +0x64 | 0.7 | 0.7 | steering angle of the grip axis |
| updown_dir_scale | +0x68 | 2.2 | 2 | up / down input in the air (angular) |
| halfpipe_board_canting_friction_coeff | +0x6c | 0.75 | 0.75 | halfpipe edge grip |
| halfpipe_board_friction_coeff | +0x70 | 1 | 1 | halfpipe edge grip |
| turning_factor | +0x74 | 0.16 | 0.16 | turning torque |
| squat_fluid_friction_factor | +0x84 | 0.5 | 0.5 | fluid friction while crouched |
| reference_speed / _factor | +0x88 / +0x8c | 20 / 0.001 | 20 / 0.001 | speed compensation |
| halfpipe_reference_speed / _factor | +0x90 / +0x94 | 16 / 0.002 | 16 / 0.002 | the same on halfpipes |
| canting_damping_start_speed / end / max_canting_damping | +0x98 / +0x9c / +0xa0 | 17 / 35 / 0.15 | 17 / 60 / 0.15 | grip falloff |
| start_height | +0xb0 | 1.65 | 1.1 | origin above the ground at a reset |
| fall_friction_factor_fluid / _norm | +0x100 / +0x104 | 10 / 6 | 7.5 / 8 | ground friction, fallen |
| spin_scale / flip_scale | +0x118 / +0x11c | 1 / 2.5 | 1 / 2.5 | take-off angular impulses |
| jump_move_time_len / jump_move_up | +0x128 / +0x12c | 0.04 / 0.3 | 0.04 / 0.3 | jump push |

`plrcnf.txt` (Data/Characters/<rider>, Player_Config at +0x200, reader FUN_1008ff20): fluid_friction_coeff
+0x34 (default 3, shipped 3), mass +0x58 (default 70; shipped 50, 55 or 60 per rider), max_jump_impulse
+0x6c (default 450; shipped 250 to 350). `boardcnf.txt` (board config at +0x1f4, reader FUN_1007b780):
norm_friction_scale, dir_friction_scale, speed_compesation_scale (sic), all 1 in every shipped board.

Hard-coded [C]: dt 0.01, g 9.81, |L| limit 2 m, contact blend 0.2 / 0.8, contact skin 0.1 and depth clamp
0.2, trick-input threshold 0.05, contact-point smoothing 0.25.

## Phase 1 in the engine

`physics::RigidBody` follows the game's body exactly (integrate, repose, momentum size, impulses, clamp,
Gram-Schmidt). `physics::RiderPhysics::step` runs steps 1, 4, 6 and 7 as above with the
`RiderInput` the caller gives (steer, canting, squat, fallen, trick spin), and a **stand-in ground
contact** [I] for steps 9 and 10: one contact point `rideHeight` below the origin, pushed out along the
terrain normal, the body moved 80 % of the way (0.2 / 0.8 blend) and reposed, so the speed held in P is
kept and its direction follows the surface. The board points, their pose-driven positions, the
rotation from the points, the halfpipe code, object collisions, jumps, falls and steering torques are
later phases. `LevelGround` reads the level's B-spline terrain and material map; the tuning structs read
the four config files with the game's defaults.

## Validation against the replays

Replays record the position after the physics and two small display offsets (foot adapter, model drop)
[C, FUN_1008d770]; their mass is not recorded. Every replay fits one of the shipped masses clearly
(median landing error 1 to 4 mm with the right one, 2 to 30 cm with the others), so the test picks the
best of 50 / 55 / 60 per file.

**Flights** (`tests/test_physics_data.cpp`): every airborne run of at least 10 frames that does not
start at frame 0 (replays start with a hold); the simulation starts 6 ticks after take-off (the jump push
and contact blend act before that) from the recorded position and velocity (x_i - x_(i-1)) / dt, and runs
without input to the last airborne frame. A run is cut short where the recorded path stops being free
flight (an acceleration more than 25 m/s^2 off gravity plus drag: object hits, falls). Result over the 61
shipped files (error = distance to the recorded position):

| Courses | Flights | Per tick median / p95 | At landing median / p75 / p90 / p95 / max |
|---|---|---|---|
| Tracks | 1476 | 1.5 mm / 0.11 m | 1.5 mm / 3.6 mm / 8 mm / 2.5 cm / 17.4 m |
| HALFPIPE | 11 | 0.17 m / 0.89 m | 0.54 m / 1.0 m / 1.1 m / 1.1 m / 1.1 m |
| RAMP | 7 | 1.7 mm / 0.15 m | 0.2 mm / 0.3 mm / 1 mm / 1 mm / 0.15 m |

Track and ramp flights are reproduced to millimetres: gravity, linear drag and the speed compensation are
the whole flight model. The tail is a trick with spin or flip input (the compensation pauses; the replay
does not record the input), collisions the cut misses and falls; one Forest flight shows a mid-air object
hit after which the drag is air_fluid_friction_coeff_fall (fallen). Halfpipe flights miss by decimetres
to a metre: the halfpipe code (step 5) is not modelled.

**Straight runs on the snow:** 118 windows of 1 s on the Tracks courses (on the ground throughout, canting
below 0.02, heading change below 2 degrees, speed above 5 m/s), started from the recorded state with the
recorded rotation fed in each tick and the crouch flag taken from the pose (blend towards canting_squat
above 0.5; crouched in nearly all such windows). Position error after 1 s: median 0.15 m, p90 0.46 m;
speed error median 0.22 m/s, p90 0.83 m/s, against a recorded speed change of 1.26 m/s (median). The
simulation runs about 0.1 m/s fast on average. Without the crouch flag it runs 0.36 m/s slow; without
grip the position error doubles. This is consistent with the force model; the residual is the stand-in
contact, the unknown steering input and the display offsets [I].

## The Alpine ramp run-out (Alpine/RAMP/Easy guide)

After its landing (frame ~1750 on) the guide rides on at y = 144.5 while our terrain there is a flat at
112.8: the rider is about 30 m under the visible ground. The terrain loader is right: the game builds
the ground of this level exactly as we do [C]: alpine_kicker.bin times 0.5 minus height_delta.bin
(FUN_100b9760, FUN_100ba650, a plain subtraction), sampled by the same B-spline (FUN_100c8e30) and contact
sampler (FUN_100ca9f0) as every level. The installed files are identical to the stock install.

The height map itself is clipped: its largest value (the lowest ground) covers about 6,400 of 90,112
cells, the whole run-out. The placed objects say what happened: their stale editor y values agree with
the ground within a few metres everywhere except on that flat, where all of them (finish point, audience,
helicopter, rocks, light flares, camera) are 14 to 41 m lower, at 126 to 153, the depth the guide rides
at. So the guide and the object layout were recorded on an older, deeper run-out, and the terrain was
flattened afterwards. The game snaps objects to the current ground, and Ghost_Player has no physics, so
in the shipped game the guide must sink into the snow there too [I: the owner can check this hands-on
with the guide cheat]. Nothing to fix in the loader; `tests/test_physics_data.cpp` checks the clip, the
guide's depth and the stale object heights.

## Open questions

- PRACTICE's guide.dat fits the flight model worse than any other file (best median 0.15 m at landing):
  a different rider config, or a recording from an older build?
- The halfpipe branch (hjf_* keys, the halfpipe flag at +0x174 of the global object) and the halfpipe
  flights.
- The board contact points (table 0x101c2548, the bone they hang on) and FUN_1009cc30 (resting contact,
  23 KB) in detail; the rotation built from the points.
- The inertia diagonal at reset; the turning torque; where the ice_* keys are used.
- The steer input is not recorded in replays, so steering can only be validated in a later phase from
  the recorded rotation.
