# Rider animation, skeletons and the `.hms` / `.vue` / `.lst` files

Research for issue #14 (clean-room reimplementation). Scope: rider animation and skeletons (`.skl`),
how skins bind to bones (`.skn`, as far as bones go), how `Supreme_Game.dll` drives the animation
(states, blending, tricks), plus identification of `.hms`, `.vue` and `.lst`.

Everything here comes from the shipped binaries (disassembled with capstone, or decompiled read-only
through the owner's Ghidra project for `Supreme_Game.dll`) and the shipped data. Paths are relative to
`<GAME_DIR>`. Tags: **[C]** confirmed from code or by numerical check, **[I]** inferred.

## 0. Summary

| Format | What it is | Status | Parser | Pass rate |
|---|---|---|---|---|
| `.skl` (`"BONE"`) | **The rider animations.** One sequence (or one parametric pose sweep) per file: per-bone keyframes, Euler XYZ rotation + translation, 25 fps | fully decoded, sampling and hierarchy maths verified against the skins | `tools/skl.py` | **182/182** |
| `.skn` (`"SKIN"`) | per-vertex bone influences with the vertex position in bone space (no bind matrices needed) | fully decoded (also documented by the mesh topic, `formats-models.md` §2) | `tools/skl.py` (`read_skn`) | **19/19** |
| `.hms` (`"HMGM"`) | **Not animation.** Housemarque's own video format (256×256, 25 fps) for menu backgrounds and the podium trophies | header, stream, LZSS, all 4 macroblock codecs and YUV→RGB decoded; frames render correctly | `tools/hms.py` | **5/5** decoded to the last byte |
| `.vue` | 3ds Max "VUE" text export: per-frame object transforms, camera, lights. Menu page templates and menu camera paths | fully decoded (text) | `tools/vue.py` | **19/19** |
| `Summary.lst` | AI path statistics for the in-game editor / AI (text: index, float, int) | identified (owned by the levels/AI topic) | - | 16 files, 7 empty |

There are no other `.lst` files: all 16 are `AI_Paths/Summary.lst`.

The brief assumed `snow.hms` held all rider animations. It does not: `snow.hms` is a 61-second live-action
snowboarding video shown behind the menus. All rider motion is in the 182 `.skl` files that ship in the
stock install, so a no-CD install has every rider animation.

Run the tools with the game folder as argument (Python 3, stdlib; matplotlib only for `--plot`):

```
python tools/skl.py <GAME_DIR>                       # survey all .skl + .skn
python tools/skl.py <GAME_DIR> --dump Data/Characters/Bone_Player_2/indy.skl
python tools/skl.py <GAME_DIR> --plot out.png Data/Characters/Bone_Player_2/indy.skl 0 0.4 \
       --hier Data/Characters/Bone_Player_2/turn_base.skl --skin Data/Characters/Karl/karl_lod.skn
python tools/hms.py <GAME_DIR>                       # decode every .hms completely
python tools/hms.py <GAME_DIR> --frames Data/Anims/gold.hms out 1 40
python tools/vue.py <GAME_DIR>
```

---

## 1. `.skl`: bone sequences ("BONE" files)

Loader: `HMG_BNI.dll` ("Bone_Import", source path `E:\work\ht\bones\impl\bone_import\bones.cpp`):
`Sequence::Import` @ 0x10001120, `Hierarchy::Import` @ 0x10003e60 [C]. The file is read through an
`std::ifstream` with small helpers: C string up to NUL (0x100067a0), u32 (0x10006760), f32 (0x10006780).
All values little-endian.

### 1.1 Layout [C]

| Item | Encoding | Notes |
|---|---|---|
| magic | C string `"BONE"` (5 bytes incl. NUL) | error "Invalid sequence file (wrong header string)" |
| bone count | u32 | must equal the hierarchy's bone count (`bone_count == hier.Bone_Count()`) |
| length | f32 seconds | `Sequence::Lenght()` returns it; = last key time (2 unused files differ, see 1.5) |
| separator | C string `"SIGN"` | |
| bones | *bone count* × bone record | |
| end | C string `"SIGN"` | the last bone's trailing `SIGN` is followed by this one, so files end in `SIGN\0SIGN\0` |

Bone record:

| Item | Encoding | Notes |
|---|---|---|
| name | C string | Character Studio Biped names: `Bip01`, `Bip01 Pelvis`, `Bip01 L Thigh`, `Dummy21`, ... Looked up by name (`Hierarchy::Bone_Index`), so the order inside a file does not matter |
| parent | C string | read and **discarded** by `Sequence::Import`; only `Hierarchy::Import` uses it |
| key count N | u32 | must be > 1 ("There must be atleast 2 frames in sequence") |
| flag | u32 | 1 on the first bone (`Bip01`), 0 elsewhere (the 76-bone test file has a second root with 1). Not used by the sampler [I] |
| keys | N × 28 bytes | see below |
| separator | C string `"SIGN"` | |

Key (28 bytes):

| Offset | Type | Meaning |
|---|---|---|
| 0 | f32 | time, seconds (always a multiple of 0.04 s = 25 fps) |
| 4 | f32 ×3 | rotation rx, ry, rz in radians (Euler) |
| 16 | f32 ×3 | translation tx, ty, tz: bone origin in the parent's frame, file units ≈ cm |

On import each key's Euler angles go through `HMG_HTL_2!M3x3_S_S_S_Rot_ZYX(m, rz, ry, rx)` and the
matrix is stored as a quaternion (16 bytes, w x y z; matrix→quat @ HMG_BNI 0x10005230). Disassembly of
`Rot_ZYX` gives, with column vectors and row-major storage [C]:

```
R = Rz(rz) · Ry(ry) · Rx(rx)
  = [ cz·cy   cz·sy·sx − sz·cx   cz·sy·cx + sz·sx ]
    [ sz·cy   sz·sy·sx + cz·cx   sz·sy·cx − cz·sx ]
    [ −sy     cy·sx              cy·cx            ]
```

This is 3ds Max's Euler XYZ order. Biped bones point along their local +X; the translation of a child is
the parent's bone length along X (`Bip01 L Calf` = 43.27 from the thigh).

### 1.2 Hierarchy and the "def_skl" [C]

The skeleton (names and parents) is not stored once. `Hierarchy::Import` reads it from one `.skl`, the
`def_skl` of the bone config (`turn_base.skl`, a 2-key pose), skipping the keys. Bones whose parent is not
in the file (`Scene Root`, or `Dummy03` in 31 jump/landing files) are roots; there is one root (index kept
at Hierarchy+4). Every other sequence is matched against that hierarchy by bone name. A reimplementation
should do the same: take parents from `def_skl`, take keys by name from each sequence.

### 1.3 Pose evaluation [C]

`Sequence::Get_Frame(frame, u)` @ 0x10002e10 takes a **normalised** time u ∈ [0,1] and calls
`Get_Frame_Time(frame, u · length)` @ 0x10002e40. Per bone:

1. clamp t to [0, length]; binary-search the key interval [k, k+1] with t_k ≤ t < t_k+1;
2. f = (t − t_k) / (t_k+1 − t_k);
3. rotation: **nlerp** of the two quaternions: if dot(q_k, q_k+1) < 0 use −f for the second, sum, then
   normalise with `Inv_Sqrt` (no slerp);
4. translation: linear.

Bones flagged in the hierarchy's per-bone byte mask (Hierarchy+0xc) are skipped [C]; which bones get
flagged was not traced [I].

World transforms (`Frame` update @ 0x100033e0, recursive over parents, cached by a dirty flag):

```
W_root.R = R_root ;  W_root.t = Frame.drop_root_translation ? 0 : t_root
W_i.R = W_parent.R · R_i                 (M3x3_M3x3_Mul)
W_i.t = W_parent.R · t_i + W_parent.t    (M3x3_V3_Mul_V3_Add)
```

quat→matrix is the standard formula (HMG_BNI 0x100053b0). `Frame(hier, bool)` takes the
"drop root translation" flag. `Interpolate(out, a, b, w)` @ 0x10003610 blends two frames bone by bone
(used for all state blending below). `Frame::Flip_Output_X/Y/Z` mirror a frame (the game uses Z, §4.5).

**Verification [C, numerical].** With this exact maths, the 240 multi-influence vertices of
`karl_lod.skn` land on the same point from every one of their bones in the `turn_base` pose (median
spread 0.00, 90th percentile 0.00 units). Swapping to the transposed or reversed Euler order gives a 1–5
unit spread. `img/skn_karl_on_skeleton.png` shows Karl's mesh, skinned from the `.skn` alone, following
the skeleton in the bind pose and in `indy.skl`.

### 1.4 What the game does after loading [C]

`Supreme_Game.dll` FUN_1007d320 (the `sequence_data` reader, called from the bone-mesh setup
FUN_1008c3e0) does, for every `seq { handle; filename; break_point }`:

```
seq = new Sequence(hierarchy); seq.Import(filename)
seq.Optimize(0.99996, 0.05)                 // drops redundant keys (thresholds' exact meaning [I])
seq.Rotate(M3x3_S_S_Rot_ZY(+π/2, −π/2))     // M = Rz(90°)·Ry(−90°)
```

`Sequence::Rotate` @ 0x10003120 premultiplies only the **root bone's rotation keys** by M
(M = [[0,−1,0],[0,0,−1],[1,0,0]], i.e. Max (x,y,z) → (−y, −z, x)); root translations are untouched. This is
the conversion from Max's Z-up rider space into the engine's model space. A reimplementation can skip
`Optimize` (lossless enough without it) but must apply the root rotation, or its equivalent in its own axes.

Units: the skeleton is ~177 units tall (cm). The per-rider `plrcnf.txt` has `uniform_scale = 0.0098`
plus `board_offset`/`board_scale`; FUN_1007cc80 multiplies bone translations by a per-model scale when it
evaluates skin points [I: that scale is `uniform_scale`].

### 1.5 Parser results (`tools/skl.py`, both installs identical)

- **182/182** files parse; every byte consumed, every file ends `SIGN\0SIGN\0`.
- Keys per bone: 2 to 167; length 0.04 s to 6.64 s; key spacing always 0.04 s (25 fps). All bones in a file
  have the same key count.
- Bone counts: 34 (`Bone_Player_1`, `Bone_Player_2`: 145 files), 38 (`Bone_Player`: 36 files, adds
  `Finger01/11`), one 76-bone file with two bipeds (`Bone_Player/stance_change.skl`), one with renamed
  bones (`Bone_Player/test.skl`, `" 1bip01"`). Some files list the same bones in another order
  (`fly02`, `method1`, `fs_shifty`); harmless because bones are matched by name.
- Two unused files have `length` ≠ last key: `Bone_Player/turn_base.skl` (0.04 vs 0.08) and
  `Bone_Player_1/spin_blah1.skl` (0.805 vs 0.84). The sampler clamps to `length`.

### 1.6 Which files are used

`Data/Characters/player_types.txt` gives each rider a `bone_config_file`:

| Bone config | Skeleton set | Riders |
|---|---|---|
| `plrbnecnf_1.txt` (`version_3.0`) | `bone_player_1/` (34 bones), `helpskin_1.skn` | Akiko, Ulrika, Bulk_1–5, Bulk_21–25 |
| `plrbnecnf_2.txt` (`version_4.0`) | `bone_player_2/` (34 bones), `helpskin_2.skn` | Vincent, Keith, Mike, Karl, Ghost_1, guide, Bulk_6–20, Bulk_26–30 |
| `plrbnecnf.txt` (`version_2.0`) | `bone_player/` (38 bones) | nobody: leftover of an older version |

Menus: `Data/Characters/<rider>/menu_character_cnf.txt` `bone_file` picks a pose for the character
select screen (`menu_b1_pose1/2`, `menu_b2_pose1..4`: 167 keys, 6.64 s idle loops; guide uses `fly01`).

111 distinct `.skl` paths are referenced by the shipped text files; 71 are unused (all of `bone_player/`
plus `*_proto*`, `turn_hispd_*`, `turn_hi1/3`, `landing1..3`, `tailgrab1/2`, `stiffy`, `cool_flip`, ...).

### 1.7 Bone config text format (`plrbnecnf_*.txt`) [C]

Parsed by FUN_100894f0 (strings `bone_config`, `def_skl`, `info_skin`, `sequence_data`, `break_point`):

```
bone_config { config_name = "version_4.0"; def_skl = "<hierarchy .skl>"; info_skin = "<helpskin .skn>"; };
info_skin   { skin_point { handle = "point_head"; }; ... 17 points ... };
sequence_data { seq { handle = "<slot name>"; filename = "<.skl>"; [break_point = <0..1>;] }; ... };
```

`info_skin` points (`point_head`, `point_lhand`, `point_board_triangle`, ...) are single-vertex skins in
`helpskin*.skn`, evaluated every frame by FUN_1007cc80 (`p = Σ w·(R_b·offset + scale·t_b)`) and used for
shadows (`Bone_Shadow_Points_Lod*.txt`), the board and effects [I for the consumers].

---

## 2. `.skn`: binding the mesh to the bones

Fully specified by the mesh topic (`formats-models.md` §2, `tools/skn.py`); summary of the bone side:

| Item | Encoding |
|---|---|
| magic | `"SKIN\0"` |
| skin count, bone count | u32, u32 |
| bone table | bone count × { u32 index, C string name } (Biped names, same as the `.skl`) |
| `"SIGN\0"` | |
| skin | C string name (= `skin_name_lodN` in `plrmshcnf.txt`), u32 record count, records × 24 bytes, `"SIGN\0"` |
| trailer | one more `"SIGN\0"` |

Record: u32 bone index (into the bone table), f32×3 vertex position **in that bone's frame**, f32 weight,
u32 vertex index. Skinning is therefore

```
v = Σ_i  w_i · (W_bone(i).R · p_i + W_bone(i).t)
```

with W from §1.3. No inverse bind matrices exist; the bind pose is implicit (it is the `def_skl` pose).
`Supreme_Game` calls `Threedee_Engine::Skin_Mesh::Set_Frame(frame, distance, ...)` (HMG_3DE @ 0x1001aa40)
each frame with the final blended `Frame` [C]. `read_skn` in `tools/skl.py` parses all **19/19**;
1–8 influences per vertex.

`plrmshcnf.txt` (per rider) names `mesh_file`/`skin_file` and per-LOD `skin_mesh_name_lodN` /
`skin_name_lodN` / `visible_pixel_radius_lodN` (100/60/30/2 pixels), with optional
`mesh_file_lodN`/`skin_file_lodN` overrides (Karl's LOD2/3 use Vincent's generic `gen_lods.skn`), then a
`mat_list` of `material { material_name; texture; ... }`. `Ghost_1/plrmshcnf.txt` points at
`p_bear.hx`/`p_bear.skn`, which are not shipped (the folder has `ride3.hx`/`ride3skin.skn`).

---

## 3. Sequence slots, tricks and the trick → animation mapping

### 3.1 The 44 sequence slots [C]

`Supreme_Game.dll` has a fixed table of 44 handle strings, 50 bytes each, at **0x10169f28**. A sequence
is addressed by slot index → handle → `Sequence_Data` lookup (FUN_1007d4d0 by name; FUN_1007d5c0 returns
its `break_point`). The bone config must define every handle.

| # | handle | `plrbnecnf_2.txt` file (`_1` uses the same names in `bone_player_1/`) | State that uses it |
|---|---|---|---|
| 0 | canting_down0 | turn_hi.skl | Norm |
| 1 | canting_down0_tilt | turn_hi_b.skl | Norm |
| 2 | canting_down1 | turn_low.skl | Norm, Down |
| 3 | canting_down1_tilt | turn_low_b.skl | Norm |
| 4 | canting_squat | turn_squat.skl | Norm |
| 5 | push | jump1.skl | Push |
| 6 | b_flip_push | jump_bflip.skl | Push |
| 7 | f_flip_push | jump_fflip.skl | Push |
| 8 | bs_spin_push | jump_bsspin.skl | Push |
| 9 | fs_spin_push | jump_fsspin.skl | Push |
| 10 | ollie | jump_ollie1.skl | Ollie |
| 11 | landing | landing_center.skl | Landing |
| 12 | landing_left | landing_left.skl | Landing |
| 13 | landing_right | landing_right.skl | Landing |
| 14 | on_air | fly01.skl | On_Air |
| 15 | stance_simple | stance_change_simple.skl | Stance_Simple |
| 16 | start_push | jump_speed1.skl | Simple_State (start push) |
| 17 | fall_roll | fall_roll.skl | Fall |
| 18 | fall_roll_air | air_wobble1.skl | Fall |
| 19 | fall_ground_face | fall_ground_face.skl | Fall |
| 20 | fall_ground_back | fall_ground_back.skl | Fall |
| 21 | fall_falling_face | fall_face.skl | Fall |
| 22 | fall_falling_back | fall_back.skl | Fall |
| 23 | tumble_front | balance1.skl | Tumble |
| 24 | tumble_back | balance3.skl | Tumble |
| 25 | tumble_left | balance4.skl | Tumble |
| 26 | tumble_right | balance2.skl | Tumble |
| 27 | null_trick | trick_dummy.skl | Trick (id 0) |
| 28–43 | trick0 … trick15 | see 3.2 | Trick (id 1–16) |

### 3.2 Tricks [C]

Trick id k (1–16) plays slot 27+k. Display names: 16 × 20-byte strings at **0x1016aac0 + 20·k**
(getter FUN_10095d90, used when the animation request's state is 6 = Trick). Files and `break_point`
from `plrbnecnf_2.txt` (`_1` uses the same tricks, mostly the same file names):

| id | slot | Name (exe) | `bone_player_2` file | length | break_point |
|---|---|---|---|---|---|
| 1 | trick0 | Mute | mute1.skl | 0.72 s | 0.55 |
| 2 | trick1 | Slob | slob.skl | 0.60 s | 0.47 |
| 3 | trick2 | Nosegrab | nosegrab1.skl | 0.60 s | 0.73 |
| 4 | trick3 | Method | method2.skl | 0.68 s | 0.71 |
| 5 | trick4 | Melanchollie | mellon1.skl | 0.80 s | 0.45 |
| 6 | trick5 | Stalefish | stale1.skl | 1.04 s | 0.50 |
| 7 | trick6 | Tailgrab | tailgrab3.skl | 0.56 s | 0.57 |
| 8 | trick7 | Indy | indy.skl | 0.72 s | 0.56 |
| 9 | trick8 | Japan Air | japan.skl | 0.72 s | 0.55 |
| 10 | trick9 | Backside Shifty | bs_shifty.skl | 0.48 s | 0.46 |
| 11 | trick10 | Nosebone | nosebone1.skl | 0.80 s | 0.50 |
| 12 | trick11 | Frontside Shifty | fs_shifty.skl | 0.52 s | 0.46 |
| 13 | trick12 | Lien | lien2.skl | 0.80 s | 0.60 |
| 14 | trick13 | Roast Beef | roast_beef.skl | 0.92 s | 0.69 |
| 15 | trick14 | Stiffy | stiffy1.skl | 1.20 s | 0.57 |
| 16 | trick15 | Candle | candle.skl | 0.60 s | 0.40 |

Spins and flips have no animation of their own: the take-off uses `b_flip_push`, `f_flip_push`,
`bs_spin_push`, `fs_spin_push` (or `push`), and the rotation in the air is physics
(`plrgencnf.txt` `spin_scale`, `flip_scale`) [I for "physics only", consistent with no spin/flip
sequences existing]. The trick-naming code (Trick_Snooper, vtable 0x1016af9c; word table of 15-byte
records at 0x1016ae88: Alley Oop, To Fakie, Switch, Fs, Bs, Frontflip, Backflip, Double, Triple, Mctwist,
Haakon Flip, Misty Flip, Corkscrew, Rodeo, Wetcat, Ninety Roll, Rippey Flip, *Air) builds the scored name
from grab + spin + flip; debug strings `flip_type`, `spin`, `flipped`, `grab_ratio` [C for the strings].

How the player's input picks the trick id (the request struct's +0x6c) was not traced.

**`break_point` [C]** is the normalised time at which a grab reaches its held pose. While the trick is
held, the Trick state advances its time only up to `break_point`; see 4.3.

---

## 4. How the game drives the animation (`Supreme_Game.dll`)

### 4.1 Objects

| What | Where |
|---|---|
| Bone-mesh setup: reads the bone config (`def_skl`, `info_skin`, `mesh_file`, `skin_file`), creates the 11 state objects, logs `BONE_MESH` | FUN_100894f0 |
| Loads skins (`Skin_File`, `Hierarchy::Import`, `Skin::Import_Skin`, `Add_Skin_Lod`) and the sequences | FUN_1008c3e0 |
| `sequence_data` reader (Import, Optimize, Rotate) | FUN_1007d320; `break_point` parsing in FUN_1007cf30 (`Sequence_Data::Snow_Sequence`, vtable 0x10169b14) |
| Sequence by handle / break_point by handle | FUN_1007d4d0 / FUN_1007d5c0 |
| Morph config (`morph_cnf.txt`) loader, global object pointer `DAT_101d5028` | FUN_1008f4d0 (`Morph_Config`, vtable 0x1016a9d4) |
| Per-tick animation state machine | FUN_1008d770 |
| Render-time pose: interpolates two simulation ticks, mirrors, calls `Skin_Mesh::Set_Frame` | FUN_1008dcd0 |
| Sample one blend pair / blend two pairs | FUN_10088a00 / FUN_10088af0 |
| info_skin point evaluation | FUN_1007cc80 |

### 4.2 Morph states [C]

All animation states derive from `Morph_State` (RTTI, vtable 0x1016a950). Eight virtual slots:

| Slot | Role (from the call sites in FUN_1008d770) |
|---|---|
| 0 | destructor |
| 1 | `Can_Switch()`: may the machine leave/restart this state now |
| 2 | `Update(out_pose, ..., sequence_data, flipped, state_changed)`: advance own time, write the blend description |
| 3 | `Exit_Pose(out_pair)`: pose to blend *from* during a transition |
| 4 | `Entry_Pose(out_pair)`: pose to blend *to* |
| 5 | `Enter(...)`: reset when (re)entered |
| 6 | `Transition_Speed()`: per-tick step of the cross-fade into this state |
| 7 | flag queried after update (meaning not traced) |

State objects (slot index = the animation request's state id; array at bone-mesh +0x178 + 4·id; id 0 is
empty and falls back to 1):

| id | Class (vtable) | Sequences | Own time / blend speed (`morph_cnf.txt`) | Transition speed (slot 6) |
|---|---|---|---|---|
| 1 | `Norm` (0x1016a92c) | canting_down0/1, *_tilt, canting_squat | `turn/tilt/updown_morphing_speed`; three speed-dependent smoothers set up with (8.3, 0, 27.8, 0.6), (6, 1, 30, 0.25), (10, 0, 16, 1) | `default_trans_speed` (0x7c) |
| 2 | `Tumble` (0x1016a7c4) | tumble_front/back/left/right | `tumble_morphing_speed` | `tumble_trans_speed` |
| 3 | `Down` (0x1016a908) | canting_down1 | `down_morphing_speed` | `down_trans_speed` (0x90) |
| 4 | `Ollie` (0x1016a80c) | ollie | `ollie_morphing_speed` | `ollie_trans_speed` (0xa0) |
| 5 | `Push` (0x1016a8e4) | push, or b_flip/f_flip/bs_spin/fs_spin_push | `push_morphing_speed` (0x3c), `push_spin_morphing_speed` | `push_trans_speed` (0x80) |
| 6 | `Trick` (0x1016a8c0) | null_trick, trick0–15 | `trick_morphing_speed` (0x34) | `trick_trans_speed` (0x84) |
| 7 | `On_Air` (0x1016a89c) | on_air | `on_air_morphing_speed` (0x38) | `on_air_trans_speed` (0x8c) |
| 8 | `Landing` (0x1016a854) | landing, landing_left, landing_right | `landing_morphing_speed`, `landing_turn_morphing_speed` | `landing_trans_speed` (0x88) |
| 9 | `Stance_Simple` (0x1016a878) | stance_simple | (stance change) | `default_trans_speed` × 1.45 |
| 10 | `Simple_State` (0x1016a7e8) | start_push (slot 16) | `start_push_morphing_speed` | `start_push_trans_speed` |
| 11 | `Fall` (0x1016a830) | fall_* (17–22) | `fall_roll/ground/falling_morphing_speed`, `fall_sub_trans_speed`; air/ground blend between `fall_air_blend_start_height` and `_end_height` | `fall_trans_speed` (0x9c) |

`Morph_Config` field offsets (all f32): 0x34 trick_morphing, 0x38 on_air_morphing, 0x3c push_morphing,
0x40 push_spin_morphing, 0x44 down_morphing, 0x48 turn_morphing, 0x4c tilt_morphing,
0x50 down_turn_morphing, 0x54 landing_morphing, 0x58 updown_morphing, 0x5c start_push_morphing,
0x60 tumble_morphing, 0x64 fall_sub_trans, 0x68 fall_roll_morphing, 0x6c fall_ground_morphing,
0x70 fall_falling_morphing, 0x74 landing_turn_morphing, 0x78 ollie_morphing, 0x7c default_trans,
0x80 push_trans, 0x84 trick_trans, 0x88 landing_trans, 0x8c on_air_trans, 0x90 down_trans,
0x94 start_push_trans, 0x98 tumble_trans, 0x9c fall_trans, 0xa0 ollie_trans,
0xa4 landing_to_norm_direction_factor, 0xa8 fall_air_blend_start_height, 0xac fall_air_blend_end_height,
0xb0 tumble_start_index_temp [C, from the loader's string/offset pairs].

All "speeds" are **per simulation tick** steps, applied with `Approach(&x, target, step)` @ 0x100d2eb0
(moves x toward target by at most step) [C]. E.g. `on_air_morphing_speed = 0.016` takes ~62 ticks to play
`fly01` once.

### 4.3 The blend description [C]

A state writes a *pair*:

```
struct Pair  { int seqA, seqB; float uA, uB; float w; }            // 20 bytes
struct Pose  { Pair p0; Pair p1; float w; vec3 pos; mat3 rot; ...; u8 flipped /* +0x64 */; }
```

`FUN_10088a00` evaluates a Pair: w == 0 → A at uA; w == 1 → B at uB; else
`Interpolate(Get_Frame(A,uA), Get_Frame(B,uB), w)`. `FUN_10088af0` does the same one level up with p0, p1
and the outer w. So every rider pose is at most **four sequence samples blended bilinearly**. The u values
are normalised times (0–1).

Examples, straight from the state code:

- **On_Air**: `u ← Approach(u, 1, on_air_morphing_speed)`; output `{on_air, on_air, u, u, 0}`.
- **Norm** (riding, FUN 0x1008adf0): the `turn_*` files are 1-second *parametric sweeps*: time 0 = full
  lean one way, 0.5 = neutral, 1 = full lean the other way (`img/skl_turn_hi_sweep.png`). The state uses the
  carve value as the time and blends `canting_down0` (turn_hi) with `canting_down1` (turn_low) by
  w = 0.5 − 0.5·x (x = up/down), the same for the `_tilt` pair, and blends the two pairs by the tilt amount;
  at tilt ≥ 1 it switches to `canting_squat`.
- **Trick** (three phases in Trick+0x14, FUN 0x1008b380):
  - phase 0: target = `break_point` of the current trick (fetched once, cached; 1.0 for `null_trick`);
    `u ← Approach(u, target, trick_morphing_speed)`; output `{27+id, 27+id, u, u, 0}`. While the trick button
    is held, the grab freezes at `break_point`.
  - When the requested trick id changes (released or another grab): phase 1. If u had reached the break
    point the animation plays on to 1.0 (release), otherwise it rewinds to 0.
  - At either end (u ≥ 0.996 or ≤ 0.004): phase 2, chain to the next trick: blend from the old trick's
    last frame to the new trick's first frame, `{27+old, 27+new, 1.0, 0.0, u}`, with u stepping by
    2 × `trick_trans_speed`. Then back to phase 0.

### 4.4 State machine and transitions [C]

`FUN_1008d770`, once per simulation tick:

1. The simulation supplies the requested state id (and trick id) [C for the fields being read; producer not
   traced].
2. If no transition is running: `cur.Update(...)`. If `cur.Can_Switch()`: same id → `cur.Enter()` (restart);
   different id → start a transition: from = cur, to = new, t = 0, `new.Enter()`.
3. During a transition: `Pose = { from.Exit_Pose(), to.Entry_Pose(), t }` and
   `t += to.Transition_Speed()`; at t > 1 the new state becomes current. Leaving `Stance_Simple` latches the
   stance flip (bone-mesh +0x284 ← player +0x39).
4. The Pose is evaluated into a Frame (FUN_10088af0); if `flipped`, `Frame::Flip_Output_Z()` mirrors it
   (switch/goofy stance uses the same regular-stance animations, mirrored); then the info_skin points
   are updated (FUN_1007cc80).

At render time `FUN_1008dcd0` takes the poses of the previous and current tick, blends them by the
sub-tick fraction (`Interpolate`), mirrors if needed, sets the model's position/rotation from the
simulation (the skeleton's root translation is not used for placement) and calls
`Skin_Mesh::Set_Frame(frame, distance)` (distance picks the LOD).

No IK was found: no foot/board solver in the bone code, and the board follows `info_skin` points
(`point_board_triangle`, weighted to both feet) [I].

### 4.5 What a reimplementation needs

1. Parse `player_types.txt` → bone config → `def_skl` hierarchy + 44 sequences (+ break points).
2. Apply the root rotation of §1.4.
3. Each tick: pick state id from physics, run the per-state rules of §4.2–4.3 (all constants are in
   `morph_cnf.txt`), cross-fade states with the transition speeds.
4. Evaluate ≤ 4 samples with nlerp/lerp, blend, mirror for switch stance, skin with §2.

---

## 5. `.hms`: video ("HMGM")

Decoder: `hmsDecod.dll`, class `Hms` (exports `Hms::init` @ 0x10001aa0, `decodeStream` @ 0x10001470,
`VP_MB88_handler` @ 0x100023a0, `decode_MB_R6B/6BD/MONO/MV`, `decodeLzssBlock` @ 0x10001d70,
`getRGBRect` @ 0x100032b0). Imported only by `Main_Menu.dll` (`Main_Menu::Anim_Player`) [C].

### 5.1 Header (0xB9 bytes) [C]

| Offset | Type | Meaning |
|---|---|---|
| 0x00 | char[4] | `"HMGM"` |
| 0x04 | u32 | version, must be 0x8000 ("format 128.0") |
| 0x08 | char[32] | description (empty) |
| 0x28 | u32 | frame count (20 / 80 / 1539) |
| 0x2c | u32 | 0 (unknown) |
| 0x30 | u32 | 4 (unknown) |
| 0x34 | u16, u16 | width, height (256 × 256; must be multiples of 4) |
| 0x38 | u8 | image type (1) |
| 0x39–0xB8 | | uninitialised encoder memory (garbage), ignore |

### 5.2 Stream (from 0xB9 to EOF) [C]

| Block | Layout |
|---|---|
| `0x10` frame | u8 0x10, u32 bytes in this frame (incl. this block), u32 frame duration ms (40, or 66/67 in `error.hms`). Starts a frame. |
| `0x20` video packet | u8 0x20, u32 size (after this 6-byte header), u8 0x10, u8 plane (0 = Y w×h, 1 = U, 2 = V at w/4 × h/4), u16 record count, records |
| `0x30` sound | u8 0x30, u32 size, u8, data (not present in shipped files) |
| `0xFF` end | 5 bytes |

Video record: u8 type, block-presence bitmap (one bit per 8×8 block of the plane, MSB first,
⌈blocks/8⌉ bytes), one LZSS block with the data for the present blocks in order. LZSS block:
u32 raw size, u32 packed size; if packed ≥ raw the data is stored, else it is u32 raw size again followed by
classic Okumura LZSS (4096-byte zero-filled ring, start 0xFEE, flag bits LSB-first, 1 = literal,
0 = 12-bit position + 4-bit length + 3).

| Type | Per block | Effect |
|---|---|---|
| 0x10 R6B | 64 bytes | raw 6-bit samples |
| 0x50 6BD | 64 bytes | delta: `p = (p + d) & 63` |
| 0x40 MONO | 1 byte | fill 8×8 |
| 0x30 MV | 2 signed bytes dx, dy | copy 8×8 from (x+dx, y+dy) of the previous picture (gathered first, then written) |

Samples are 6-bit. `getRGBRect` (MMX path) upsamples chroma bilinearly ×4 and converts to RGB565 with
fixed-point constants; in 6-bit units: R = Y + 1.402·Cr', G = Y − 0.688·Cb' − 1.430·Cr',
B = Y + 1.772·Cb' (Cb' = U − 32, Cr' = V − 32), clamped [C]. `hms.py` reproduces correct colours
(`img/hms_gold_frame40.png`, `img/hms_snow_frame300.png`).

### 5.3 Files and use

| File | Frames | Content | Used by |
|---|---|---|---|
| snow.hms (CD) | 1539, 61.6 s | live-action snowboarding clip | `Anim_Snow2_00` quad in `MainMenu_Black`, `Choose_Board_Background`, `Choose_Character_Background` |
| gold.hms / silver.hms | 80, 3.2 s | rotating trophy | `Anim_gold2_00` / `Anim_silver2_00` (`Ceremony_Gold/Silver.vue`) |
| pokaal.hms | 80, 3.2 s | trophy ("pokaali" = cup) | `Anim_pokaali_00` (`Ceremony.vue`) |
| error.hms | 20 | placeholder | fallback |

Name rule (Main_Menu 0x10022386–0x100224ac) [C]: an object called `Anim_<name>_NN` in a `.vue`
template becomes a video quad playing `data/anims/<name minus its last character>.hms`
(`Snow2` → `snow.hms`, `pokaali` → `pokaal.hms`). `snow.hms` is first searched on every drive
(FUN_1001f450, the CD probe) and falls back to `data/anims/error.hms`. `Ceremony_Background.vue` asks for
`Anim_Vase2_00` → `vase.hms`, which does not ship [C]; it presumably shows the error placeholder [I].

`tools/hms.py` decodes all 5 files completely: frame counts match the header, every packet length and
every LZSS output length checks, the stream ends exactly at EOF. Only R6B and MV blocks occur in the
shipped files (MONO and 6BD are implemented from the code but unexercised). Pure Python: snow.hms takes
a few minutes.

---

## 6. `.vue`: menu animation and camera paths (text)

3ds Max "VUE" export, read by `Main_Menu::Page_Template_Importer::Import_Vue` [C for the importer name].

```
VERSION 202
frame <n>
transform "<object>" m00 m01 m02 m10 m11 m12 m20 m21 m22 tx ty tz
light "<name>" x y z r g b
camera ex ey ez tx ty tz roll fov
```

One block per frame; `transform` = 3×3 rotation/scale rows + translation of a named object of the
matching `.hx` scene; `camera` = eye, target, roll, field of view (degrees); `light` = omni light position
and colour. Main_Menu errors if an object's key count differs from the camera's ("No camera in vue
file?"). Files: 12 page templates in `Main_Menu/Templates` (66 frames each, objects such as `Logo_Lod0`,
`Viuhualas` and the `Anim_*` video quads), 3 mountain flythroughs in `mainmenu/Mountain/Camera_Paths`
(101 camera keys each), `INTRO/test_intro.vue` (646 frames, 32 objects, 3 lights; test data), and 2 old
files (`Main_Menu/Old/camera.vue` is a single bare `camera` line). `tools/vue.py`: **19/19**.

## 7. `Summary.lst`

`Data/Levels/<env>/<type>/<diff>/AI_Paths/Summary.lst`: one line per `AI_Path_<n>.dat`:
`index<TAB>float<TAB>int`. Written by the in-game level editor (FUN_10126b10, items
`Editor_Item_Edit_AI_Paths`) and read by FUN_101266d0, which ignores the index (uses the line number),
defaults the float to 600.0 and the int to 0, and logs "Statistics data read failed" on error [C].
The float is presumably the path's run time/rating that AI path selection compares against [I]. 7 of the
16 files are empty (halfpipe/ramp/practice).

---

## 8. Open points

- How input maps to the trick id (request +0x6c) and how physics chooses the state id: in the Player
  update (FUN_10098360 reads them) and its callers; not traced.
- Exact roles of `Morph_State` slot 7, the Norm smoothers' parameters, and `Sequence::Optimize`'s
  thresholds.
- Which bones the hierarchy mask (Hierarchy+0xc) disables.
- Fall/Tumble/Landing/Push sub-state rules (which of their sequences, which weights) beyond the slot list.

## 9. Files

- `tools/skl.py`: `.skl` + `.skn` reader, pose sampler, world transforms, skinning, survey, plots.
- `tools/hms.py`: `.hms` decoder (header, blocks, LZSS, macroblocks, YUV→RGB, PNG writer).
- `tools/vue.py`: `.vue` reader and survey.
- `img/skl_bind_pose_bone_player_2.png`: `turn_base.skl` (hierarchy/bind pose), side and front.
- `img/skl_indy_frames.png`: trick7 "Indy" at t = 0, 0.2, 0.4, 0.72 s.
- `img/skl_turn_hi_sweep.png`: the lean sweep at t = 0, 0.5, 1.0.
- `img/skn_karl_on_skeleton.png`: Karl skinned from the `.skn` onto the bind pose and two Indy frames.
- `img/hms_gold_frame40.png`, `img/hms_snow_frame300.png`: one decoded frame each.
