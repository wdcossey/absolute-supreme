# Rider physics

How the game moves the rider: the rigid body, the forces of one tick and where every constant comes from.
Code: `src/physics` (phase 1: flight and the forces; phase 2: board contact, rotation, steering, jumps and
the controller); tests: `tests/test_physics.cpp`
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
- Reset (FUN_10015480, from the physics reset FUN_10097b70): mass, inertia = diag(3.6125, 1.145, 3.3125)
  * m / 12 (0x1016aca4 = 1/12) [C], position, rotation, P = m * speed * direction. The diagonal is the
  inertia of a solid box 0.65 m wide (x), 1.7 m tall (y) and 0.85 m deep (z): 1.7^2 + 0.85^2 = 3.6125,
  0.65^2 + 0.85^2 = 1.145, 0.65^2 + 1.7^2 = 3.3125.
- The repose also derives the acceleration (m v - P_saved) / (m dt), the angular velocity from (R -
  R_saved) / dt * R^T and L = R I R^T w [C]: a contact that turns the body sets its spin.

## One tick (FUN_10098360) [C]

The order inside the step; what phase 1 implements is marked **(P1)**, phase 2 **(P2)**, the object
collisions **(P3)**. (Earlier notes put the push-out after the jumps; it comes before them, right after
the pose and landing.)

1. Sample the ground material at the rider position (FUN_1009bd30: the two materials and weights of the
   material map texel, stored at physics +0..+0xc) **(P1)**.
2. Contact points (below): three board points from the pose, smoothed 0.25 new + 0.75 old, plus the
   head point **(P2)**.
3. Optional cheat force; a rock-fall branch (on the ground only).
4. **Speed compensation (P1).** If the rider may ride (FUN_10096ca0, below) and v.y > 0 (moving
   downwards): |P| = m (Vref f + |v| (1 - f)). Vref = reference_speed * the board's
   speed_compesation_scale, f = reference_speed_factor (halfpipe: halfpipe_reference_speed and
   halfpipe_reference_speed_factor), set at reset in physics +0x420 / +0x424. Each downhill tick the
   speed closes a fraction f of its gap to Vref: 0.1 % per tick towards 20 m/s with the shipped values.
   Note that |v| is the move of the last tick, so on the ground this also drops the part of |P| the
   contact kept (above).
5. Halfpipe processing when the level's halfpipe flag is set (global object +0x174): the fixplane spring
   **(P2)** and a rotation helper (FUN_10080bb0, not decoded); below.
6. **Forces (P1)**, air or ground branch, below, plus gravity (0, m * 9.81, 0), m = plrcnf mass; the
   turning and flipping torques and the spin damping **(P2)**.
7. **Integrate (P1)** with dt = 0.01, then clamp |L| to 2 m.
8. **Object collisions (P3)**: the board outline swept against the objects near the move, the first
   hit resolved at its time of impact with one impulse (FUN_1009bef0, FUN_10004010, FUN_10016030);
   below.
9. Ground contact **(P2; objects P3)**: the airborne flag (player +0x370) is set to 1, then
   FUN_1009cc30 (the board points inside objects) and FUN_1009c250 for each point; below.
10. Pose from the points, landing, or righting in the air **(P2)**; below.
11. **Push-out from objects (P3)** (FUN_1009c670): a body left inside an object is moved out in steps of
    0.2 m, halving back five times; below.
12. Jumps **(P2)**: while request +0x7c runs, the body is shifted by -up * jump_move_up / (jump_move_time_len *
    100) per tick (0.3 m over 4 ticks shipped); request +0x80 > 0 gives an impulse along -up of up to
    max_jump_impulse (plrcnf), and spin / flip angular impulses spin_scale * request +0x64 and
    flip_scale * request +0x68.
13. Snapshot: position (+0x3b4), Gram-Schmidt rotation (+0x3cc), speed (+0x394), velocity (+0x37c),
    filtered acceleration (+0x3a4), clearance (+0x398).

**May ride** (FUN_10096ca0): not fallen (request +0x98), and when the request is in the trick state (+0x18
== 6), both the spin and the flip input (+0x64, +0x68) are within 0.05. It gates the speed compensation
and the edge grip. Checked on the replays: during a spin trick the speed is not pulled, after landing it
is; a fallen rider has no pull [C, data].

## Board contact (FUN_10098360, FUN_1009c250, FUN_1009c3e0) [C]

**The points.** A table at 0x101c2548 holds three points in the board's frame: (0, 0.1, 0) middle,
(0, 0.1, 0.42) nose, (0, 0.1, -0.42) tail. Each tick they go through the board matrix of the current
pose (the request object's +0x1e4 rotation and +0x208 position, i.e. the board placed on the feet by
FUN_1008e240, which the engine has as `anim::Character::boardTransform`), then into the body frame
(R^T (p - x)). Only the body-frame **y** of each point is kept; x and z stay the table's. So the pose
decides how deep under the pelvis the board is (crouching, leg IK), not where along it the points are.
The points are smoothed 0.25 new + 0.75 old, except on the first tick after a reset. A fourth point,
the head, is (0, -0.6, 0) in the body. (A second table at 0x101c2500, six outline points at (+-0.14,
-0.13, +-0.55) and (+-0.2, -0.13, 0), is used for object collisions only: below.)

**Push-out per point.** The points are taken to the world with the integrated pose and handled in the
order nose, middle, tail, head:

- depth d = p.y - h(p.x, p.z) (Y down). Negative: no contact (the clearance at physics +0x374 keeps
  the smallest gap, capped at 1).
- Otherwise the point is grounded (the airborne flag is cleared). n = the terrain normal, a = -n.y d;
  up to five times: q = p + n a, n = the normal at q, a = -n.y d, until two normals agree (dot >= 0.95).
- The depth a is clamped to [0, 0.2]. Deeper than the **0.1 m skin**: p += n (a - 0.1). Inside the
  skin: only a point moving inwards (n . v <= 0) is corrected, by -(n . v) a 10 dt. So a resting board
  sits about 0.1 m into the snow, pushed back to the skin each tick.
- A head point in the snow is a fall (FUN_100970b0: request +0x98 = 1, state 11).
- A fallen rider's touching points are also held back by v * min(|v| 0.00175, 0.0025).

**The pose from the points** (only when grounded):

- forward: the board axis before (nose - tail with the integrated pose) and after the push-out (3 *
  (nose' - tail'), the factor only scales) give a rotation (FUN_1009c0a0: axis = the cross product,
  angle = **asin** of its length, none below 5e-6). forward = normalize(0.2 * forward + 0.8 * the
  turned forward).
- down: R's down axis (if fallen, or the head touched: middle' - head'). While riding it moves 0.5 %
  a tick towards a target (FUN_1009d760): t = max(0, steer, negated when the slope's fall line points
  the other way: (n_g x (0, 1, 0)) . v > 0); target = normalize(-n_g 0.65 t + (0, 1, 0) (1 - 0.65 t)),
  n_g the terrain normal under the body. So with no steering the target is **world vertical**, not
  the slope normal; the board points keep the body square to the slope, and steering leans it in.
- right = normalize(down x forward), down = forward x right.
- position: riding, the middle point goes to the average of the three corrected board points
  (target = avg(nose', middle', tail') - R_new middle); fallen, the midpoint of head and middle (an
  untouched one put back at its distance along down). new position = 0.2 x + 0.8 target.
- **Landing** (airborne before, grounded now): f = clamp(|v along the ground| / |v|, 0.1, 1); P is
  scaled by f, then by f^2 (f^3 in all). The loss of the first scaling, x and z times 0.7, divided by
  0.4 c^2 + 0.6 (c = cos of the angle between the board, flattened onto the ground, and the velocity),
  per kg in the body frame, is the impact. The controller (FUN_10096f60) turns |impact| * 60 above
  fall_impulse_limit (700) into a fall and above tumble_impulse_limit (200) into a stumble.
- Repose (above), clamp |L| to 2 m.

**In the air**, while the rider may ride: L = 0.99 L + 0.01 * 0.05 m * normalize(down x target)
(halfpipe 0.975 and 0.15). The target is world down on the ground; in the air the controller
(FUN_10096d80) looks landing_reacting_time ahead, from landing_start_height up:
p = x + v T + (0, 9.81 T^2 + landing_prediction_offset, 0); if that point is under the ground the
target becomes the ground's down normal there. The torque is small: 0.5 rad of roll takes about 4.5 s.

## Object collisions (FUN_10098360 steps 8, 9 and 11) [C unless marked]

**What is solid.** Every mesh part of every placed object becomes a `Polygon_Model_Space_Object`
(FUN_101368f0 creates one per `Polygon_Model_Scene` instance, constructor FUN_10139210). Its collision
geometry is the trimesh's *space model*, the mesh that `hx_mesh_name_space_model` names in the
trimesh config (`Trimesh::Space_Model`, HMG_3DE 0x10011810), partitioned into blocks
(`min_space_partition_block`, Supreme::Supreme 0x1013dae0). 149 shipped trimesh configs have one:
trees, rocks, huts, ramps, rails, signs, vehicles, fences. There are no spheres, boxes or capsules:
the narrow phase is always points (or segments) against triangles. Each object also has a bounding
sphere (FUN_10133650: the centre and half diagonal of the box around the space model and the visible
meshes; the engine uses LOD 0 [I]) in an octree (player +0x4dc, FUN_10007f40). The object's physics interface (vtable 0x1016e12c)
returns a mass of 100000 (0x10163d88) for every space object; objects with mass <= 0 would only get the
hit callback. The shipped courses have 29 to 1190 shapes each, 7291 in all, 137,821 triangles
(`tests/test_collision_data.cpp`).

**The query** (FUN_1009bef0): the objects whose bounding sphere overlaps a sphere, |c - q| < R + r. It
returns nothing while the rider is in the AI's no-collision mode (player +0x378, set to 1 or 2 by
FUN_1009de50 from the AI code at 0x10129fec; mode 2 ends at a tick start once the rider is not inside an
object, FUN_1009c650). A human rider is always 0.

**The swept points.** Eight points in the body frame, kept in two buffers (player +0xc0 + i * 0x78, the
current one at +0x10; FUN_1009cb10 fills it once a tick, lazily, after the integration):

- slots 0..5: the outline table (0x101c2500) through the pose's board matrix (request +0x1e4 / +0x208,
  world) into the frame of the *integrated* body. The pose was built before the step from the body as
  it was then, so in the world these points are where the board was at the start of the tick;
- slot 6: (0, -0.1, 0), a point just above the origin; slot 7: (0, -0.6, 0), the head (both set at a
  reset, FUN_10097b70).

The sweep moves each point from last tick's buffer with the start-of-tick body (R_s p_prev + x_s) to this
tick's with the integrated body (R' p + x'), i.e. from where the board was a tick ago to where it was at
the start of this tick: the swept outline runs one tick behind the body. On the first tick after a reset
the two buffers are the same (no sweep).

**The hit (step 8).** Query around the middle of the move, (x' + x_s) / 2, radius |x' - x_s| * 0.5
(0x10163f88) + 1.3 (0x1016acc0). Per object, FUN_10004010 takes the points into object space
(FUN_10003570: R_obj^T (p - c_obj) / scale) and FUN_10002a80 tests each segment against each triangle
of the space model's partition blocks:

- the triangle's normal n = (v1 - v0) x (v2 - v0) (not normalised), plane n . p = n . v0;
- the segment test (`Collision_Primitive`, DAT_101d5c90; generic 0x1011ae00, 3DNow! twin, same result):
  with denom = (b - a) . n and num = d - n . a, no hit if denom = 0 or num / denom is outside [0, 1];
  the crossing a + (b - a) num / denom must be inside the triangle or on its edges (the three edge
  cross products all agree with the first);
- t = |hit - a| / |b - a| (0 if |b - a|^2 < 1e-5, 0x10163a3c); kept if t is the smallest so far and the
  segment moves against the normal ((b - a) . n <= 0).

Over all objects the smallest t < 1 wins if, in addition, n . v <= 0 for the integrated body's velocity.
At most one hit is resolved per tick. The response (FUN_10098360, FUN_10016030):

- n unit, the lever r = 0.2 (0x10164090) times the contact point (the swept point at t, body frame);
- J = n (v . n - 0.5 (0x10163a68)) m (-1.1) (0x1016acbc): the normal speed reversed with 10 % extra and
  0.5 m/s of bounce;
- the object's hit callback gets |J|; player +0x414 = J / m; the impact R'^T J / m goes to the fall check
  (FUN_10096f60, as a landing: times 60 above fall_impulse_limit = fallen (+0x98, state 11), above
  tumble_impulse_limit a stumble when riding); then, if the rider may still ride, r.y = 0 (the impulse
  turns the rider only about its down axis);
- the body is undone to the start of the tick and integrated to 3 ms before the hit (t * 0.01 - 0.003,
  0x1016acb8; skipped if not positive), |L| clamped;
- the impulse at r: P += J, L += r x (R^T J), v = P / m, w recomputed; |L| clamped;
- the momentum is scaled by |v after| / |v before| (clamped to [0, 1]; a zero speed counts as 0.01): a
  hit costs that fraction of the speed a second time, so a head-on hit at 15 m/s leaves about 0.3 m/s;
- the rest of the tick plus 2 ms (0.01 - t' + 0.002, 0x1016acb4) with the same forces, |L| clamped.

**Resting on objects (step 9, FUN_1009cc30).** Query around x, radius 1.3; objects with |c - x| > R +
1.55 (0x1016acd8) are skipped. For the three board points (middle, nose, tail, the smoothed contact
points), a ray from the point towards the body origin, normalize(-p) * (2R + 3.1) (0x1016ace0), in the
world: a point is inside when the ray crosses the space model an odd number of times (FUN_10004070,
FUN_10002d50 count both windings; FUN_10003c10). The depth is the distance to the nearest crossing (in
the object's unscaled units), the normal that triangle's. Per point the smallest depth is kept (player
+0xa4, FLT_MAX when none, normal +0x74, the object +0x1e8); a depth over 0.3 (0x10169c44) logs
"Resting contact ERROR sp depth". FUN_1009c250 then asks the terrain (FUN_1009c3e0) and the objects
(FUN_1009c5a0: a depth below 1.7e38, 0x1016acd4, counts and sets +0x371) for each point and takes the
object when the terrain depth is not larger; the clamp to [0, 0.2], the 0.1 m skin and the 10 dt
damping are the snow's. So a board on a rail, a log or a roof rests and slides on it like on the snow.

**Push-out (step 11, FUN_1009c670).** Query radius 1.3, objects within R + 1.55. All eight points of the
current buffer, placed with the body as it is now, each with a ray (0.01, 1, 0.02) * (2R + 3.1) (down,
slightly skewed so it never runs along an edge): inside when one of them crosses an object's triangles
an odd number of times. The direction is, per object it is inside, the normal of the triangle nearest
to the points' centroid (FUN_10004130, FUN_10003000, FUN_10003cf0: distance to the plane inside the
triangle, else to the edges and corners; triangles with all three corners under the terrain skipped;
triangles within 1e-4 m^2 (0x10163a44) of the best summed), summed over the objects and normalised,
(1, 0, 0) when it comes out zero. Then: d = 0.2 m along it; until five halvings, move the body (and its
saved position, so the move is not velocity) by d; once it is out (FUN_1009c650), move back and halve d.
The rider ends just inside the surface, where the resting contact holds it. The engine stops after 500
moves [I]; the game has no limit.

**What the engine leaves out [I].** Fence collisions (the viewer draws the fences, objects.md, but their
`Fence_Mesh` space models are not bent and added to the collision world yet), the per-instance random angle /
scale / offset (zero on every type checked: Rock_1, Tree_Fir_Cross, Tree_Stump_1/2, Workshop, Truck),
the stumble on a medium hit, and the AI's no-collision mode (the engine has no AI riders).

## Halfpipe fixplanes [C]

Halfpipe levels place `Fixplane_Point` objects (four in Alpine and Village, five in Forest; the game
warns "illegal fixplane point count" for an odd count and uses count & ~1, at most 4: FUN_10097320).
Each pair (in the order of the game's object list; taken as file order [I]) spans a vertical plane
through one lip of the pipe (FUN_1009db80): a and b with y = 0, n = normalize((b - a) x (0, 10, 0)),
offset n . a. The distance of a point p is d = n . p - offset, counted only while the foot point lies
between a and b (the two distances to them add up to at most 1.01 lengths; FUN_1009dcb0).

Each airborne tick (FUN_1009d970) the first plane with -hjf_plane_neg_width <= d <= hjf_plane_pos_width
(2 and 0.7) gives an impulse at the centre of mass:

    j = (hjf_p_factor d + hjf_d_factor (n . v)) m n          (both factors -1 shipped and by default)

With both factors -1 that sets the speed across the plane to -d: the rider drifts back onto the lip's
plane, 1 % of the distance a tick, so an air out of the pipe comes back down into it. The plane's
normal is remembered (+0x450, flag +0x45c), and while it is set the air righting turns the rider's
down axis towards -n instead of the landing target (FUN_1009dad0, with the halfpipe constants 0.15 and
0.975). The same -n goes to a rotation helper (FUN_10080bb0, a table of angles and FUN_100807f0) that
adds angular momentum in the air; it is not decoded.

## Angular dynamics [C]

Torques are angular momentum targets, kept in two accumulators (physics +0x438 turning, +0x444 flipping):

    acc   = k acc
    dL    = R_down * (m turning_factor T) - acc        (flip: -R_right * (m turning_factor F))
    L    += dL;  clamp |L| <= 2 m;  acc += dL
    then L = k L  (physics +0x2c4)

- On the ground: T = steer * falloff(|v|) * board_dir_scale (falloff is the grip's), F = 0, k = 0.95.
  The accumulator reaches the target on the first tick, so L = 0.95 m turning_factor T while steering;
  as the contact reposes the body every tick, L follows the actual turn. Positive steer turns the
  nose to the right (+x).
- In the air: T = board_dir_scale_air * steer * a, F = updown_dir_scale * updown * a, k = 0.9954. The
  air-control factor a (FUN_10097180) is 0 unless the request's air-control flag (+0x97, the
  sharpen / boost button) is held and the rider is not fallen; in the trick state it is clamped((|spin|
  + |flip|) * +0x9c + +0xa8) between +0xa0 and +0xa4 [I: those request fields are set by the trick
  code, not traced]; else 1.
- Take-off: L += m spin spin_scale R_down + m flip flip_scale R_right (spin, flip: the request's charged
  values, below).
- The jump impulse is -R_down * max_jump_impulse * s, s = clamp(jump power * factor,
  jump_init_magnitude_factor, 1), factor = clamp(1 + 0.1 * (R_down . filtered acceleration), 0.2, 1);
  the filtered acceleration (+0x42c) is 0.98 old + 0.02 the body's acceleration, per tick.

## Forces

### Air forces [C]

    F = -k_air v + gravity,     k_air = air_fluid_friction_coeff (shipped 4) or, fallen,
                                        air_fluid_friction_coeff_fall (shipped 14)

That is the whole linear air model: **there is no linear air control.** Input in the air is angular only:
steering turns the body with board_dir_scale_air, up / down with updown_dir_scale, and spin / flip
impulses come at take-off (step 11); see Angular dynamics.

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
clamped (1 at 17 m/s to 0.15 at 60 m/s shipped). The recorded value is half the steering input (the
controller sets canting = steer / 2), so steer = 2 * the recorded control [C].

Ground materials: the two materials of the material-map texel are mixed by their weights / 255 (factors
at Material_Physics +0x20 friction_factor, +0x24 fluid_friction_factor, +0x28
direction_friction_factor, +0x2c snow_depth_player, all default 1 except snow depth 0; FUN_100c2ec0).
The ice_* keys of plrgencnf are read but their use is not traced.

## Input: devices and the player controller

### Devices (Supreme.exe) [C]

Each device object is updated once a tick and leaves the same fields for the controller: +0x04 / +0x05
(crouch / start-push request), +0x06 (air control), +0x07 (trick), +0x08 (jump charge), +0x0c (steering),
+0x18 (spin / flip charge rate, 0.01), +0x28 / +0x2c (stick x / y, -1..1, y forward positive).

**Keyboard** (`Input_Keyboard`, vtable 0x46d80c, Update 0x40e1f0). The key table (pointer at 0x4889c4,
+0x14, then +0x238) has seven keys; the menu labels (Main_Menu's `TEXT_ID_BUTTON_*` strings) and the
default bindings (set at 0x448560 as Cetsup key codes 0x24, 0x27, 0x2a, 0x3a, 0x3b, 0x38, 0x39;
HMG_Cetsup_Win32's VK table maps 0x24 = VK_SHIFT, 0x27 = VK_CONTROL, 0x2a = VK_MENU, as the manual says):

| Key | Label | Default | Effect |
|---|---|---|---|
| 0 | Sharpen / Boost | Shift | full steering instead of half; +0x06 (air control) |
| 1 | Jump | Ctrl | +0x08 (charge while held); while held, steering target 0.3 x if key 0 is held, else 0 |
| 2 | Trick | Alt | +0x07 |
| 3 / 4 | Left / Right | arrows | x = -1 / +1 |
| 5 | Crouch / Jump forward | Up | y = +1 |
| 6 | Slow down / Backflip | Down | y = -1 |

The steering moves towards its target (x * 0.5, or x with key 0) by 0.03 a tick (a full half turn in
0.17 s). +0x04 = +0x05 = (y > 0.2).

**Joystick** (`Joystick_Input`, vtable 0x46d864, Update 0x40e9c0): x, y = clamp(1.25 * axis, -1, 1);
+0x06 = +0x07 = button 2 (device table +0x14), +0x08 = button 1 (+0x10). Steering: with button 1 held
sign(X) * max(0, |X| - 0.8) * 1.1 (only the outer fifth of the stick steers while charging a jump), else
(clamp(-Y, 0, 1) + 1) / 2 * X, so pulling the stick back turns up to twice as hard. +0x04 = +0x05 =
Y > 0.2. So on a pad button 1 (Square on a DualSense) is the jump charge and button 2 (Cross) is air
control and trick together; the D-pad is never read.

### The controller (FUN_10095f40) [C unless marked]

It fills the request object the physics reads:

- +0x24 steer = device steering, times squat_control_factor (0.4) while crouched; +0x28 canting =
  +0x24 * 0.5 (the replays' control value); +0x2c = y (negated in switch stance, player +0x39);
  +0x38 crouch only while riding, with +0x04 and faster than squat_speed_limit; +0x97 air control =
  +0x06.
- The state (+0x18, the animation state ids): 1 riding; jump held on the snow: 3 charge (timer +
  0.01 a tick; spin +0x64 moves towards x and flip +0x68 towards -y by the device rate, nothing while
  |x| or |y| <= 0.2). On release: charged 0.08 s or more: 5 take-off with power = lerp(jump_init_
  magnitude_factor, 1, min(t / jump_max_load_time, 1)); shorter: 4 hop with power 0.7 and no spin or
  flip. 5 / 4 go to 6 once airborne, or back to 1 after 0.5 s on the snow. 6 (in the air) to 8 (landing)
  when a landing is predicted or the jump is pressed; 8 back to 1. 10 start push: +0x05 slower than
  start_push_speed_limit; after 0.5 s an impulse of m * start_push_impulse_speed along the nose. 11
  fall: the head in the snow, or a landing impact * 60 above fall_impulse_limit; a stumble (state 2)
  above tumble_impulse_limit.
- The jump: once the power is set, the push (+0x7c) runs while its timer (+0x78, +0.01 a tick) is
  within jump_move_time_len; then +0x80 = the power (the impulse tick) and the power is cleared.

`physics::KeyboardDevice`, `physics::joystickDevice` and `physics::Controller` implement this. Not
decoded, so simplified [I]: the landing state's exit (0.25 s), state 7 for leaving the snow without a
jump, the stumble, the trick ids picked by the trick key, and the switch stance.

## Falls and the recovery [C]

**The end of a fall** (FUN_10095f40, states 2 and 11, once the animation has reached the fall state): a
timer (+0x44, zeroed at every state change) is nudged off zero (+0.0001, 0x10163a44) on the first tick
the speed (+0x394) is below fall_end_speed (8 m/s shipped) and from then on grows by 0.01 a tick
whatever the speed; past fall_wait_time (2.5 s) the player is reset (FUN_10085170). So a fall lasts
about 2.5 s after the rider has slowed down, sliding on or not.

**Where the rider comes back** (FUN_10085170): at the point a "Nearest_Spline" tracker (player +0x1bc,
0x10053d20) keeps, facing along the spline there; the direction is negated when the request's flag
+0x39 is set (the replays show it is the switch stance: the two resets of switch riders face up the
spline, the body being mirrored). With no point kept since the race start, the reset is where the
rider is, facing the body's forward column (what the viewer did before).

The tracker runs every tick (from the player update FUN_100849e0, fallen or not) and searches every
10th tick. The lines it searches are the **safety splines**: the `Fence` segments with
`safety_spline = 1` (28 of the 34 on Alpine easy), which build no fence (FUN_1003f580) but a
Safety_Spline (FUN_10054260), an invisible line down the course. Each is a uniform cubic B-spline over
its control points in x and z (FUN_1003fc80: parameter p from 0 to n - 1, control points trunc(p) ..
trunc(p) + 3 clamped to the ends, weights (1 - 3t + 3t^2 - t^3, 4 - 6t^2 + 3t^3, 1 + 3t + 3t^2 - 3t^3,
t^3) / 6). The search (FUN_10053f30) takes the spline's control point nearest the rider and then the
nearest of the points p = k - 3 .. k + 3 in steps of 0.05 (FUN_10040000). It stays on the spline it
found last, except on the first search and whenever a 50-update counter wraps: then it tries every
spline whose box (its samples grown by Safety_Spline_Class `scale` 150 / 2 = 75 m, FUN_10054630) holds
the rider's x and z. The direction is the flattened chord from p to p + 0.01 (FUN_1003fe50, p clamped
to n - 3.5). When no box holds the rider, the point found last stays.

Checked against the replays (`tests/test_recovery_data.cpp`): all 13 fall resets in the 61 shipped
replays (a jump of 2.6 to 51 m in one frame) land 3 cm from the point the tracker predicts from the
recorded path, facing within 8 degrees of the spline's direction (negated for the two switch riders).
`physics::SafetySplines` and `physics::RecoveryTracker` (`src/physics/recovery.hpp`) implement it;
`--ride` uses them.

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
| squat_control_factor / squat_speed_limit | +0x7c / +0x80 | 0.4 / 12 | | steering while crouched / crouch from this speed |
| start_height | +0xb0 | 1.65 | 1.1 | origin above the ground at a reset |
| landing_reacting_time / _prediction_offset | +0xb4 / +0xb8 | 0.5 / 0.8 | | landing target prediction |
| landing_start_height | +0xc4 | 5 | 2.8 | predict from this clearance up |
| fall_impulse_limit / tumble_impulse_limit | +0xf8 / +0x140 | 700 / 200 | | landing impact: fall / stumble |
| fall_end_speed / fall_wait_time | +0xf4 / +0xfc | 0.5 / 2.5 | | the end of a fall |
| fall_friction_factor_fluid / _norm | +0x100 / +0x104 | 10 / 6 | 7.5 / 8 | ground friction, fallen |
| hjf_p_factor / hjf_d_factor | +0x108 / +0x10c | -1 / -1 | -1 / -1 | halfpipe fixplane spring / damping |
| hjf_plane_pos_width / _neg_width | +0x110 / +0x114 | 0.7 / 2 | 0.7 / 2 | fixplane range in front / behind |
| spin_scale / flip_scale | +0x118 / +0x11c | 1 / 2.5 | 1 / 2.5 | take-off angular impulses |
| jump_init_magnitude_factor / jump_max_load_time | +0x120 / +0x124 | 0.6 / 2 | 0.4 / 0.85 | jump power from the charge time |
| jump_move_time_len / jump_move_up | +0x128 / +0x12c | 0.04 / 0.3 | 0.04 / 0.3 | jump push |
| start_push_speed_limit / start_push_impulse_speed | +0x138 / +0x13c | 2.5 / 4.5 | 9.7 / 5.5 | push off when slow |

`plrcnf.txt` (Data/Characters/<rider>, Player_Config at +0x200, reader FUN_1008ff20): fluid_friction_coeff
+0x34 (default 3, shipped 3), mass +0x58 (default 70; shipped 50, 55 or 60 per rider), max_jump_impulse
+0x6c (default 450; shipped 250 to 350). `boardcnf.txt` (board config at +0x1f4, reader FUN_1007b780):
norm_friction_scale, dir_friction_scale, speed_compesation_scale (sic), all 1 in every shipped board.

Hard-coded [C]: dt 0.01, g 9.81, |L| limit 2 m, contact blend 0.2 / 0.8 (position and forward), down
blend 0.005, lean 0.65, contact skin 0.1, skin stiffness 10, depth clamp 0.2, normal agreement 0.95,
trick-input threshold 0.05, contact-point smoothing 0.25, spin damping 0.95 ground / 0.9954 air, air
righting 0.05 m and 0.99 (halfpipe 0.15 and 0.975), landing loss floor 0.1, impact weights 0.7 and
0.4 / 0.6, impact scale 60, acceleration filter 0.02. Objects: query radius move / 2 + 1.3, near margin 1.55, rays 2R
+ 3.1 long, lever 0.2, restitution 1.1 plus 0.5 m/s, hit resolved 3 ms early and the tick run 2 ms long,
resting depth sentinel 1.7e38 (error log above 0.3), push step 0.2 m with five halvings.

## In the engine

`physics::RigidBody` follows the game's body exactly (integrate, repose with the angular part, momentum
size, impulses, clamp, Gram-Schmidt). `physics::RiderPhysics::step` runs steps 1, 2, 4, 6 to 13 as above with the `RiderInput` the caller gives (steer, canting, updown, squat,
fallen, trick spin, air control, jump push, jump power, spin, flip). The caller sets the board frame
from the pose each tick (`setBoardFrame`; without one the default frame puts the board points
`rideHeight` under the origin). Objects come from `physics::CollisionWorld` (`physics/collision.hpp`:
`buildCollisionWorld` places every space model of the level like the renderer places the visible mesh,
with a 16 m grid as the broad phase; `setCollisionWorld`); the events report the hit (shape, point,
impact, fall), a resting contact and a push-out, and the controller enters the fallen state on a hard
hit. Not modelled: the halfpipe rotation helper (step 5), the rock fall, the nose-only / tail-only edge corrections of
a riding rider (FUN_10092de0, a small push against the motion when one end touches) and the cheat force.
`physics::Controller` is the request state machine and the keyboard device (below). The viewer's
`--ride` (`viewer/ride.cpp`) runs it all at 100 Hz from the keyboard or a script, sends the
controller's state to the animation state machine and the pose's board frame back to the physics. `LevelGround`
reads the level's B-spline terrain and material map; the tuning structs read the four config files
with the game's defaults.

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

Halfpipe airs are mostly not free flight (the fixplane acts on them), so the cut above keeps only 11
short pieces. Cut only at teleports, the three halfpipe guides give 17 flights:

| Halfpipe flights (17) | Per tick median / p95 | At landing median / p75 / p90 / max |
|---|---|---|
| without the fixplanes | 0.29 m / 3.5 m | 1.01 / 1.14 / 3.4 / 6.3 m |
| with the fixplanes | 0.08 m / 3.5 m | 0.27 / 0.96 / 3.3 / 6.2 m |

The spring explains most of the typical air; the tail is the undecoded rotation helper, the walls and
collisions.

Track and ramp flights are reproduced to millimetres: gravity, linear drag and the speed compensation are
the whole flight model. The tail is a trick with spin or flip input (the compensation pauses; the replay
does not record the input), collisions the cut misses and falls; one Forest flight shows a mid-air object
hit after which the drag is air_fluid_friction_coeff_fall (fallen). The halfpipe pieces miss by decimetres
to a metre without the fixplanes (they run without them here; see the halfpipe table above).

**Straight runs on the snow:** 118 windows of 1 s on the Tracks courses (on the ground throughout, canting
below 0.02, heading change below 2 degrees, speed above 5 m/s), started from the recorded state, the
crouch flag taken from the pose (blend towards canting_squat above 0.5; crouched in nearly all such
windows).

| | Phase 1 (stand-in point, recorded rotation fed in) | Phase 2 (board points, free rotation) |
|---|---|---|
| position after 1 s, median / p75 / p90 / p95 / max | 0.15 / 0.27 / 0.46 / 0.71 / 4.2 m | 0.21 / 0.37 / 0.65 / 0.99 / 7.5 m |
| per tick median / p95 | 0.05 / 0.41 m | 0.13 / 0.65 m |
| speed after 1 s, median / p90 | 0.22 / 0.83 m/s | 0.26 / 0.97 m/s |
| mean signed speed error | +0.11 m/s | +0.02 m/s |
| heading after 1 s, median / p90 | (fed in) | 1.7 / 4.7 degrees |

Phase 2 feeds the board frame from the recorded pose (blend, leg IK with the recorded amounts, mirror,
board from the feet) and steer = 2 * control, and lets the contact build the rotation. The comparison
is not like for like: phase 1 took the recorded rotation every tick and a ride height fitted to the
first frame, phase 2 has to keep the body on the slope itself. The speed bias is gone; the position
median is 6 cm worse, mostly from the body sitting a few centimetres lower than the recording (the
recorded position has display offsets; the windows start with the board points at the recorded height,
not at the skin) [I]. Variants tried: the default board frame instead of the pose: 0.33 m; the pose
without leg IK: 0.23 m (p95 0.83 m, max 2.2 m); the recorded rotation fed in on top of the board
points: 0.58 m (the pose rebuild and a forced rotation fight each other).

**Rotations** (`physics: rotations ...`): 1117 Tracks flights of 0.2 s or more, started 6 ticks after
take-off from the recorded rotation and the spin of the next frame (w from (R_(i+1) - R_i) / dt R_i^T),
no input, to the last airborne frame:

| Model | Error at landing median / p75 / p90 |
|---|---|
| free rigid body (L constant) | 5.5 / 20.3 / 39.9 degrees |
| the game's air step (damping 0.9954, righting) | 4.2 / 14.7 / 29.6 degrees (per tick median 0.55) |

The recorded rotation changes by 7.7 degrees (median, p90 33) over these flights. 364 of 1117 end more
than 10 degrees off: there the air control or the take-off spin and flip must act, which the replay does
not record. On the snow, 330 windows of 0.5 s that turn by 5 degrees or more (median 7.9): heading error
3.4 / 4.6 / 6.8 degrees (median / p75 / p90) with steer = 2 * control, 3.5 / 5.0 / 8.4 without
steering; -1 times or 2 times the steering are both worse, so the sign and size of the turning torque
fit [C, data], but most of a half-second turn is the spin the window starts with.

**Object hits** (`tests/test_collision_data.cpp`): the recorded outline (the board outline through the
pose's board frame, plus the two body points) of every Tracks and ramp replay swept against the
course's shapes finds 13 crossings against a triangle's normal. Each is simulated from 8 ticks before
with the recorded control, with and without the objects, and compared 0.2 s after the crossing:

| Crossing | Recorded speed loss | Error without objects | With objects |
|---|---|---|---|
| Alpine Tracks Easy Replay_3, Rock_3 (in the air) | 10.4 m/s | 5.19 m | 0.24 m (fall) |
| Forest Tracks Hard Replay_0, Workshop | 5.1 m/s | 2.90 m | 0.40 m (fall) |
| Forest Tracks Hard Replay_2, Workshop | 10.4 m/s | 4.67 m | 0.12 m (fall) |
| Forest Tracks Hard Replay_4, Workshop | 8.6 m/s | 2.28 m | 0.12 m (fall) |
| Forest Tracks Hard Replay_2, Tree_Stump_1 | brush | 0.56 m | 0.16 m |
| Village Tracks Medium Replay_2, Valo_Tolppa_Big | brush | 0.83 m | 0.34 m |
| Alpine Tracks Hard Replay_1, Kaatunut_Puu (riding on the fallen tree) | none | 0.22 m | 0.20 m |
| Alpine Tracks Medium Replay_1, Rock_2; Village Hard Replay_0, Truck | none | 0.22, 0.39 m | the same (no hit) |
| Alpine Tracks Medium Replay_2, Rock_1 | none | 0.13 m | 2.5 m (a false fall) |
| Forest Tracks Hard Replay_3, Tree_Fir_Cross | none | 0.24 m | 3.1 m (a false fall) |
| Forest Tracks Hard Replay_4, Tree_Stump_2 | none | 0.05 m | 1.5 m |
| Village Tracks Hard guide, Truck (the head) | none | 0.03 m | 1.2 m |

The four hard hits (median 0.12 m against 2.9 m without the objects) and the brushes are reproduced.
In the last four rows the recorded outline goes 1 to 18 cm into the space model for several frames and
the recording shows no reaction at all, so the game did not see that crossing; see the open questions.
Of 994 ticks within 3 m of a shape where the recorded velocity jumps by more than 3 m/s, 7 are at a
crossing: the rest are the snow's bumps and landings.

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

## Bumps: the game's riders leave the snow over crests too (#78)

Reported in the viewer: a bump almost throws the rider into a jump. Measured on the replays, the game
does the same, and the engine only a little more often.

**The fair comparison** (`tests/test_ground_data.cpp`, "take-offs over crests at the replays' rate"):
every crest a recorded rider rode over on the snow at more than 8 m/s with no jump in the animation
(no push or ollie slot, before or after), graded by the ratio of the normal acceleration it takes to
follow the terrain (v^2 times the curvature along the path, where the slope steepens) to the part of
gravity along the normal. A ratio above 1 means a free body leaves the snow there. The simulated rider
starts 0.3 s before the crest from the recorded state, with the recorded steering and board pose; a
take-off is a flight of more than 5 ticks within 0.3 s after the crest, for both.

| ratio | crests | recorded rider takes off | simulated rider takes off |
|---|---|---|---|
| 0 to 0.5 | 4920 | 12.8 % | 16.7 % |
| 1 to 1.5 | 383 | 53.5 % | 62.1 % |
| 1.5 to 2.5 | 146 | 99.3 % | 99.3 % |
| above 2.5 | 45 | 93.3 % | 100 % |

Where both leave the snow (904 crests) the flights agree: median 0.68 s recorded against 0.74 s
simulated, the body's highest point over the snow median 1.46 against 1.58 m (p90 7.6 against 6.6 m).
The ride shows the same: `--ride` straight down Alpine easy flies 0.86 s from z 113 and 1.22 s (body
up to 6.0 m over the snow) from z 165; every replay of that course flies there too, 1.0 to 1.05 s and
1.27 to 1.80 s up to 5.8 to 7.5 m. The ride log now prints every flight of 0.1 s or more (take-off
point, whether a jump started it, the body's highest point) to compare with the replays.

The earlier measurement (the "ground windows" test: 1 s windows where the recorded rider stays on the
snow, 123 take-offs in 119 of 2809 windows) overstated the difference: over 1 s the simulated rider
drifts off the recorded line (2 to 4 m sideways in the first failing window, Alpine easy Replay_1 frame
5000, after starting 0.3 m above its resting depth) and meets crests the recorded rider never rode.
Its bounds stay, as a guard.

Compared with the game and found equal, so not the cause:

- The surface: the game's B-spline over the height grid with its exact normal (0x1009c3e0,
  0x100ca9f0); the height decoding (binary maps, delta file) fits the replays worse with every
  variant tried (the delta shifted by a cell, scaled, added, left out).
- The push-out (0x1009c250): the clamp to [0, 0.2], the 0.1 m skin, stiffness 10, the in-skin
  correction only for a point moving inwards, the re-projection of the normal, the body velocity for
  all points (0x10099e8a); the airborne flag cleared by any point in the snow.
- The pose step after it (0x10098360): the position target from the average of the corrected points,
  the 0.8 / 0.2 blend, forward from 3 (nose - tail) with the 0.2 / 0.8 blend, down 0.995 / 0.005; the
  board points from the current slot of the double buffer (0.25 new + 0.75 old), in the order nose,
  middle, tail, head; the repose (0x10015dc0) taking v from the displacement and keeping |P|.
- The order in a tick: physics with the board frame of the previous tick's animation, then the
  animation (0x1008d770), whose board frame comes from the feet before the leg IK, so no staleness.
- The material's snow_depth and snow_solidity: not read by the snow contact.

Left: the 4 to 9 points more take-offs over moderate crests. One lead not yet explained: the board
depth the engine's poses give under the recorded pelvis varies with the canting and squat sequence time
(about 0 near the middle, 0.2 to 0.37 m too high at the ends of the canting sweeps), but evaluating the
poses with the sweeps held at the middle changes the take-off rates by less than a point, so it is not
the cause of the remaining difference. Also not compared yet: the nose- and tail-only edge probe near
a wall (0.21 m up, 0.1 m past the end) and the material `player_fall` impulse, which do not apply on
open snow. If the owner still sees bumps throwing the rider where the game does not, the animation
in the air (the morph machine's flight pose) is the next thing to compare, not the physics.

## Open questions

- PRACTICE's guide.dat fits the flight model worse than any other file (best median 0.15 m at landing):
  a different rider config, or a recording from an older build?
- The halfpipe rotation helper (FUN_10080bb0, FUN_100807f0, the angle table at 0x10169bcc) and the
  order of the fixplane points in the game's object list.
- Object crossings the game ignored: in four replays (Rock_1, Tree_Fir_Cross, Tree_Stump_2, a Truck)
  the recorded outline goes up to 18 cm into the space model with no reaction, where the engine sees a
  hit. Candidates: the outline (the engine rebuilds the board frame from the recorded pose), older
  object layouts in those replays (as on the Alpine ramp), or a part of the placement the engine does
  not apply (`normal_offset` moves Tree_Fir_Cross 0.1 m).
- The winding of mirrored space models: 92.7 % of the triangle normals point away from the shape's
  centre (Streetlight_3 and Fountain are the exceptions, both concave or open); the engine keeps the
  mesh's winding as the game does [I].
- The stumble (tumble_impulse_limit) after a medium hit, the fences' space models, and the AI riders'
  no-collision mode.
- The nose-only / tail-only edge corrections; where the ice_* keys are used.
- The trick-state air-control factor (request +0x9c .. +0xa8) and the trick code that sets spin and flip
  in the air.
- The 4 to 6 cm the simulated body sits under the recorded position on the snow.
