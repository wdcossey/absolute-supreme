# Replay format (Replay_N.dat, Guide.dat)

Replays and the Guide rider are recordings of the rider's state, one frame per simulation tick
(100 Hz). Playback (`Ghost_Player`, which derives from `Player_Base` and has no physics) reads the frames
back and draws the rider from them. Loader and sampler: `src/replay`; viewer: `--replay`.

Markers: **[C]** confirmed in the binary (Supreme_Game.dll addresses given) and checked against all 61
shipped files; **[I]** inferred (from data statistics or naming), not proven.

## Files

| Path (under `Data/Levels/<env>/<type>/<difficulty>/replays/`) | What |
|---|---|
| `Replay_0.dat` .. `Replay_4.dat` | the course's ghosts. Loaded in a race as `Ghost_Player` objects on the rider **Vincent**, one per enabled slot [C, FUN_1007ab20] |
| `Guide.dat` | the "Guide rider" (cheat). Loaded as `Guide Rider` on the rider **Guide** [C, FUN_1007ab20] |
| `Replay.dat` | the player's own last run (`Supreme::Save_Replay` @0x10141fa0 → writer FUN_1009fe10); not shipped |

Shipped: 9 race courses with five ghosts and a guide each, a guide for each of the 6 halfpipe / ramp
levels and for PRACTICE: 61 files, 672,196 frames. Most `replays` folders also hold an empty
`Housemarque.txt` [I: unused]. All values are little-endian.

## Layout [C]

Writer FUN_1009fe10, reader FUN_1009f590 (both in `Player_Replay.cpp`).

| Offset | Type | Field |
|---|---|---|
| 0 | i32 | version: 5. The reader refuses 0..4 ("THIS FILEFORMAT IS NOT SUPPORTED") and reads nothing for other values |
| 4 | i32 | frame count N |
| 8 | i32 | name length L in elements, including the terminating zero |
| 12 | i32 | name element size: 1 (any other value: the reader skips the name and keeps a default) |
| 16 | i32 | checkpoint count C |
| 20 | i32 | checkpoint element size: 4 |
| 24 | char[L] | rider's player name, zero-terminated (`psycho sam`, `Zombi`, `Default`, ...) |
| 24 + L | i32[C] | checkpoint ticks (see below) |
| 24 + L + 4C | frame[N + 1] | N frames of 109 bytes, then **one more** |

The writer loops over frame indices 0..N inclusive, so it always writes one record past the end of
its frame vector: memory the recorder pre-filled, never a real frame. The reader reads only N. In
every shipped file that extra record has a zero position (the end marker below); its other bytes are
stale (identity matrices, garbage in the first two ints) [C].

### Frame (109 bytes)

In memory a frame is 0x70 bytes; the file holds its first 0x6d. Recorded every tick by FUN_100849e0
(player cycle) after the morph machine, the foot adapter and the model drop have run (FUN_1008d770),
appended by FUN_1009e8f0 [C].

| Offset | Type | Field | Units, notes |
|---|---|---|---|
| 0x00 | i32, i32, f32, f32, f32 | blend pair 0: slot A, slot B, time A, time B, weight | the morph machine's `BlendPose` (anim/morph.hpp): slots 0..43, normalised times and weight 0..1 [C] |
| 0x14 | same | blend pair 1 | [C] |
| 0x28 | f32 | weight between the pairs | 0 = pair 0, 1 = pair 1 [C] |
| 0x2c | f32[3] | position | game units (metres), Y down: the model origin, i.e. the pelvis (skeleton root with the root translation dropped). Already lowered by the foot adapter's body offset and the model drop [C] |
| 0x38 | f32[9] | rotation, row-major | model → game; columns are the rider's right, down and forward (board nose) axes (player +0x3cc) [C] |
| 0x5c | f32 | left leg IK amount | game units; the renderer divides by `uniform_scale` (anim/leg_ik.hpp) [C] |
| 0x60 | f32 | right leg IK amount | [C] |
| 0x64 | u8 | mirrored | switch stance: the pose is mirrored with `Flip_Output_Z` [C] |
| 0x65 | u8[3] | padding | whatever was in memory |
| 0x68 | f32 | control value | request object +0x28 (FUN_10096cf0). Values -0.5..0.5, mostly 0, ±0.1, ±0.2, ±0.25, ±0.5 [C for the source; I: a steering / lean input]. Not read by playback that we found |
| 0x6c | u8 | airborne | player +0x370 (FUN_1009be20), the flag the morph states read as "airborne" [C for the source]. Ghost_Player returns it from vtable slot 9 [C]. Set while the rider is in the air: per file the pelvis is a median 1.1 to 14.4 units above the snow when it is set and 0.50 to 0.75 when not [I] |

Not stored: animation tick or time (the frame index is the time), velocity, trick ids or scores,
the board, the rider model. The rider and board come from the loader (Vincent / Guide).

### Checkpoints [C]

`checkpoints[k]` is the number of frames recorded when checkpoint k was passed (FUN_1009e780, called
from the checkpoint trigger FUN_10052380; the last entry is set by FUN_1009e790). Race courses have 3:
race start (213 to 761 ticks, i.e. after the countdown), a split, and the finish. Halfpipe and ramp have 1.
The race clock during playback (FUN_1009e6a0) is `(p - checkpoints[0]) * 0.01` seconds, at least 0, and
`(checkpoints[last] - checkpoints[0]) * 0.01` once the finish is passed (if it is not 0). Example:
Alpine/Tracks/Easy Replay_0 ("psycho sam") finishes in 108.02 s; the recording runs 3 s past the finish.

## Playback [C]

Ghost_Player per tick (vtable @0x10169b74, slot 1 @0x10080140) advances the replay (FUN_1009eb60):

- The position is a float tick count p (replay +0x18), advanced by a global playback speed (1.0;
  @0x101c274c, lowered for slow motion). The frame index is i = round(p - 0.5) = floor(p) (+0x10).
- Playback ends when i reaches N - 1 or frame i has an all-zero position.
- Position and leg amounts are interpolated: `(1 - f) * frame[i] + f * frame[i + 1]` with f = p - i
  (FUN_1009ef20 for the position; the renderer for the legs).
- Rotation: the getter FUN_1009f070 lerps the two matrices and orthonormalises the rows in order
  (`M3x3_Gram_Schmidt`). The renderer FUN_1008dcd0 instead turns the model with frame i + 1's matrix.
- Pose (renderer FUN_1008dcd0, called by the paint slot @0x10080290 with frame i, frame i + 1 and f):
  if both frames have the same mirror flag and f != 0, both blend poses are evaluated and blended per bone
  (`Bone_Import::Interpolate`); otherwise frame i + 1's pose is used alone. Then the leg IK with the
  interpolated amounts, then the mirror (frame i + 1's flag), then the board from the foot points, all as
  for a live rider.
- At normal speed p stays a whole number, so f = 0: the drawn pose is frame i + 1's, at frame i's
  position (a one-tick lead of the pose). Interpolation only matters in slow motion.
- After loading, the game sets every ghost object's +0x44 to 0.5 [I: drawn half transparent].

Our sampler (`replay::sample`) does the same with p in ticks; the viewer draws the interpolated
rotation (smoother when slowed down; at most one tick from the game's).

## What the shipped data shows [C unless marked]

- Every file is version 5, N + 1 records, no trailing bytes; no frame before the last has a zero
  position; all floats finite; every rotation orthonormal to 1e-3; slots 0..43, times and weights 0..1.
- Riding speed peaks at about 0.48 units per tick (48 m/s). 16 runs contain one or two single-tick
  jumps of 1.3 to 52 units [I: the rider being put back on the track after leaving it,
  `Return_Active_Player_To_Track`].
- On the snow (airborne flag clear) the pelvis rides 0.26 to 1.45 units above our terrain for 90% of
  the frames (5th to 95th percentile per file), median 0.50 to 0.75, in 60 of 61 files. **Exception:** Alpine/RAMP/Easy guide.dat: after the landing (frame ~1750 on)
  the rider runs out on a flat at y = 144.5, up to 32 units below our terrain, which is flat at 112.8
  there. The game builds the same terrain as our loader; the height map is clipped there, and the
  guide and the objects on that flat were placed on an older, deeper run-out, so in the game too the
  guide rides under the snow there [I] (details in [physics.md](physics.md#the-alpine-ramp-run-out-alpineramp-easy-guide)).

## Open questions

- The meaning of the control value at +0x68 (which request field +0x28 is). The physics reads request
  +0x28 as the canting (edge) angle of the edge grip ([physics.md](physics.md)).
- Whether anything reads +0x68 during playback (the HUD, sound, the trackside replay cameras).
- Replay cameras (`Replay_Controller`, trackside `Camera` objects) are not decoded; the viewer uses a
  simple chase camera.
