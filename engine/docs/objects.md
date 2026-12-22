# Level objects: what a race draws

How the placed objects of `Object_Data.txt` turn into what a race shows. Code: `src/model/objects.*`,
`src/model/morph_mesh.*`, `src/viewer/objects_view.cpp`; tests: `tests/test_model.cpp`,
`tests/test_model_data.cpp`. Markers as in [physics.md](physics.md): **[C]** confirmed in the binary
(Supreme_Game.dll unless named), **[I]** inferred.

## Types and their classes [C]

Every segment of `Object_Data.txt` except `Fence` is a placed object whose type is the segment name.
Its look comes from the segments named after it in `Data/General/Object_Classes.txt` (plus the
weather file): `X_Class` (with an optional `_2` part), `X_Mesh`, `X_2D_Mesh`, `X_Animated_Mesh`,
`X_Light`, `X_Editor_Mesh`. The object builder (0x100d6d10) creates the parts in this order: trimesh
parts (0x100d5420), 2D meshes (0x100d61b0), animated meshes (0x100d65c0), lights (0x100d68d0).
`drawKind()` sorts every type into one of four cases:

| Kind | What | Examples |
|---|---|---|
| Mesh | a trimesh part outside `data/general/objects/editor_*` | trees, rocks, buildings |
| Mesh (2D) | an `X_2D_Mesh` part: built like any trimesh (a "Basic mesh", 0x1000cf20) | `Plane_Audience_*` (cardboard crowds) |
| Animated | an `X_Animated_Mesh` part: a morphing mesh | `Banner_Wide`, `Banner_Flag`, `Banner_Flap`, `Banner_Slow` |
| Editor-only | a class with nothing a race draws | `Start_Point`, `Check_Point_1/2`, `Finish_Point`, `Camera`, `Player_Start_Location`, `Fixplane_Point` |

Over the 17 shipped courses every placed type falls in one of these (98 types; 7 editor-only).

## Start, checkpoints and finish [C]

`Start_Point_Class`, `Check_Point_1_Class`, `Check_Point_2_Class` and `Finish_Point_Class` exist in
`Object_Classes.txt` but are empty. The four types are registered in code (the factory table built by
0x100d9da0; `Start_Point_Class` at 0x100e0260); the point initialiser (0x100df990) creates a
`Start_Point` (0x10052180, with the countdown sound `data/snd/beep.au`), `Check_Point_1` (0x10052600),
`Check_Point_2` (0x10052a10), `Finish_Point` (0x10052e20), `Safe_Plane` and `Collision_Plane`: the
race's triggers, with no mesh. The base `Point_Class` has only an editor mesh (the editor cross).
`Camera_Class` has only `editor_trimesh_file` (the TV cameras of replays).

What the player sees at a gate is a **`Banner_Wide`** placed over it: a separate object, near the
trigger point, lifted by its `offset` (8 to 14 m up), with a texture chosen per object (below). On
Alpine easy: id 0 (START) over the start, 1 (CHECKPOINT) at checkpoint 1, 2 (FINISH) at the finish, and
3 (CANYON RUN) at the canyon.

## Animated meshes (banners) [C]

`X_Animated_Mesh { morph_data_file; object_name; sequence_name; scale; speed; tex_idx; }` (read at
0x100d4ca0; defaults scale 0.01, speed 0.01, tex_idx 0). The morph data file (HMG_3DE.dll
`Morph_Data`, 0x10017950) names, per object, a material list and a mesh (`hx_name`,
`default_mesh_name`, `scale`), and sequences of frames; each frame is another mesh of the same .hx with a
weight (`banner_wide`: hexa02 .. hexa21, then hexa02 with weight 3). The game morphs between the frames
(a "Complex_Animated_Mesh", 0x100095a0) with the class's speed.

The **texture** does not come from the morph file's material list (that names a test texture). Each
placed banner reads `animated_mesh_texture_id` (default 0; the `MD_<type>` initialisers, e.g.
0x10024ad0 for Banner_Wide), and the model takes texture `idx` of the `Animated_Mesh_Texture { filename;
idx; }` table in `Object_Classes.txt` (0x1000a480; an id with no entry gets no texture). Ids: 0 w_Start,
1 w_Checkpoint, 2 w_Finish, 3 Canyon Run, 4 Cliff Slalom, 5 The Ice Cave, 6 .. 21 sponsor banners.
The class's own `animated_texture_id` (Banner_Wide_Class: 2) is read but not used on this path [I].
Over the shipped courses 76 banners: 26 start, 25 checkpoint, 15 finish, 10 others.

**In the engine:** `MorphData` reads the morph file, `ModelLoader::loadAnimated` builds the default
mesh (or any frame) baked like a level object (Resource_Handler base matrix, the morph file's scale), and
the viewer draws each banner with its table texture. The morph animation itself is not played yet (the
banner shows its default frame).

## Fences [C]

A `Fence` segment of Object_Data.txt is not a placed object but a spline of control points (only x and
z are used) with `height`, `width`, `depth`, their `*_random_multiplier`s, `location_offset`,
`trimesh_idx_list` and `safety_spline`. With `safety_spline = 1` it builds nothing visible: it is a
line the fall recovery uses (physics.md, "Falls and the recovery"). Otherwise the fence handler
(0x1003f580, from the reader 0x100e27b0) builds a "Fence2" (0x1001d2b0): a row of `Fence_Mesh` pieces
bent along the spline.

- **The spline**: a uniform cubic B-spline over the control points (0x1003fc80), parameter p from 0 to
  n - 1; point trunc(p) and the three after it, clamped to the ends. Arc lengths (0x100400d0) are walked in
  steps of 0.005 in p, summing the chords in x and z.
- **The pieces**: `trimesh_idx_list` ("19,17,17") names `Fence_Mesh { trimesh_file; material_file;
  transparent; two_sided; spline_length_offset; gradient_blend_height; idx; }` entries of
  Object_Classes.txt, used in turn. An idx that does not load takes the lowest idx that does. Each piece
  gets the scale (width, height, depth) plus each random multiplier times (rand() / 65536 - 0.5), so the
  random part only shrinks it (0x1001f6d0). It spans the arc length of its mesh's x extent times the x
  scale, then leaves a gap of `spline_length_offset` times the x scale (negative: the next piece
  overlaps; the cable meshes use -6.5). Pieces are laid while p < n - 1, so a fence with one control
  point has none (14 in the shipped data); a full turn of the list that gets nowhere ends the fence.
- **The bend** (0x1001f840), per vertex in the level-object frame: x across the mesh's x extent gives
  the spline parameter within the piece; the vertex goes to the spline point there, moved sideways by z
  times the depth scale along the flattened direction crossed with (0, 1, 0) (the direction as the
  recovery's); y = y times the height scale plus the ground height there; then + `location_offset`.
  So every piece follows the ground and the curve of its spline.

Over the 17 shipped courses: 356 fences (and 157 safety splines) lay 17545 pieces; 238 of them float
more than 1 m over the ground, nearly all the Village ski-lift and power cables, which hang by design.

**In the engine:** `model/fence.hpp` (the layout and the bend; the game's rand() sequence cannot be matched,
so the random sizes are the engine's own) and the viewer, which draws one merged mesh per Fence_Mesh
idx. Not done: fence collisions (the game builds space models for pieces whose mesh has one,
0x1001d2b0 with 0x1003dab0) and `gradient_blend_height` (a shading ramp, not traced).

## Not drawn yet

- `X_Light` parts (light flares) and texture animation (`texture_animation_file_list`).
