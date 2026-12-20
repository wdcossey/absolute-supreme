# Supreme Snowboarding: 3D models, materials, textures and fonts

Research for issue #14 (clean-room reimplementation). Scope: `.hx` meshes, `.skn` skins, the mesh and
material text configs, textures, fonts, and identification of `.mat` / `.phy` / `.max`.
Everything here comes from the shipped binaries (decompiled/disassembled) and the shipped data. All paths
are relative to `<GAME_DIR>` (stock 1.035 install).

Labels: **[C]** = confirmed in code (address given) or exactly verified against all data;
**[I]** = inferred (plausible from data, not traced in code or not used by the game).

Addresses are image VAs of the stock DLLs (HMG_3DE.dll base 0x10000000, HMG_BNI.dll, SR_UIT.dll,
Supreme_Game.dll base 0x10000000).

## 0. Summary

| Format | Status | Parser | Result over all shipped files |
|---|---|---|---|
| `.hx` mesh database | fully decoded (every chunk the game reads; 2 chunks are unread by the game) | `tools/hx.py` | **350/350** |
| `.skn` skin weights | fully decoded, verified numerically against the bind pose | `tools/skn.py` | **19/19**, 155 mesh/skin pairs cross-checked |
| Text configs (tricnf, matlist, plrmshcnf, ...) | syntax + every key the loaders read | `tools/cfg.py` | **1106/1107** `.txt` under `Data` parse (the miss is a sound file with a stray `}`) |
| `.tga` | standard Truevision TGA, types 1/2/9/10 | `tools/tex.py` | **3270/3270** fully decoded (pixel data length / RLE verified) |
| `.jpg` | baseline JFIF, 3 components | `tools/tex.py` | **446/446** |
| `.chs` + font `.dat` | decoded (per-glyph width table + one TGA per glyph) | `tools/cfg.py` (generic syntax) | 3/3 fonts |
| `.mat` | Material_Config text (fonts only) | `tools/cfg.py` | 3/3 |
| `.phy`, `.max` | identified as 3ds Max artefacts, unused by the game | - | - |

The mesh pipeline is the **SurRender 3D** "database file" format written by the SRMAX 3ds Max exporter.
It is read by HMG_3DE.dll's own `srGFInterface` (source name `file_import/srGFInterface.cpp`).
`srHXImporter.dll` ships too and implements a different chunked HX reader, but HMG_3DE does not import it,
so it is dead code for this game [C: import table].

---

## 1. `.hx`: SurRender database file

Reader: HMG_3DE `FUN_10001dc0` (header + tables), `FUN_10001870` (node tree), `FUN_10001960` (data blocks).
A writer also exists at `FUN_10001c00`, which explains the garbage bytes noted below. Lookup by name:
`srGFInterface::getModelByName` @ 0x100044e0. Material hash: `srGFInterface::loadMaterials` @ 0x10005a70. [C]

All values are little-endian.

### 1.1 Header (0x1AC bytes)

| Offset | Size | Field | Notes |
|---|---|---|---|
| 0x00 | 24 | magic `"SurRender database file\x1a"` | checked [C] |
| 0x18 | 40 | padding / garbage | |
| 0x40 | 8 | `DE AD BA BE C0 01 BE EF` | checked [C] |
| 0x48 | 4 | u32 version = 0x100 | |
| 0x4C | 16 | garbage | |
| 0x5C | 4 | u32 header size = 0x1AC | |
| 0x60 | 4 | u32 node count N | |
| 0x64 | 4 | u32 block-table offset = 0x1AC + 28·N | |
| 0x68 | 4 | u32 block count B | |
| 0x6C | 32 | app name, NUL-terminated (`"default appname"` default) | written with strcpy, may overrun |
| 0x8C | 32 | file description (e.g. `"SRMAX export"`) | |
| 0xAC | 32 | database name (e.g. `"3dsmax export test"`) | |
| 0xCC | 0xE0 | uninitialised exporter stack memory | ignore |

### 1.2 Node table (N × 28 bytes, at 0x1AC)

The nodes form a tree stored in **depth-first pre-order**.

| Offset | Type | Field |
|---|---|---|
| +0x00 | i32 | chunk type (table 1.4) |
| +0x04 | i32 | data block index, −1 = no data |
| +0x08 | u32 | 0 |
| +0x0C | u32 | file offset of next sibling's record, 0 = none |
| +0x10 | u32 | file offset of first child's record, 0 = none |
| +0x14 | u32 | 0 |
| +0x18 | u32 | 0 |

The reader walks the table sequentially and treats next/child only as "has sibling" / "has child" flags [C].
A reimplementation can rebuild the tree with a stack.

### 1.3 Block table (B × 8 bytes, at header+0x64)

`(u32 file offset, u32 size)` per block. In every shipped file the blocks are contiguous, follow the
table and end exactly at EOF [C: parser check].

### 1.4 Chunk types

| Id | Meaning | Data block | Read by game |
|---|---|---|---|
| 0x00 | mesh (container) | - | yes |
| 0x01 | triangle indices | u32 a,b,c per face (12 B) | yes (`FUN_10002dc0`) |
| 0x02 | vertex positions | f32 x,y,z (12 B) | yes (`FUN_10002e10`) |
| 0x03 | name | C string | yes (object lookup, case-insensitive) |
| 0x04 | class tag | C string: `mesh`, `mtl`, `tex`, `object`, `pointlight` | no |
| 0x05 | texture coordinates | 6 × f32 per face: u0 v0 u1 v1 u2 v2 (24 B) | yes (`FUN_10002e60`); **V is negated** at import |
| 0x06 | transform | 16 × f32, row-major 4×4, translation in elements 3, 7, 11 | yes (`FUN_10002ed0`) |
| 0x07 | point light (container) | - | no (not used by the game) |
| 0x08 | light position | f32 × 3 | no |
| 0x09 | light colour | f32 × 3 | no |
| 0x0A | per-face material id | u32 per face | yes (`FUN_10002f10`) |
| 0x0B | material (container) | - | yes (`loadMaterials`) |
| 0x0C | material parameters | u32 material id + 13 f32 (one file has 12) | only the id [C] |
| 0x0D | texture (container) | - | yes |
| 0x0E | texture parameters | u32 slot + u32 garbage | no |
| 0x0F | texture path | C string, the artist's absolute path | yes, basename only |
| 0x10 | scene graph root | - | no |
| 0x11 | object / scene node | - | yes (name lookup recurses into these) |
| 0x12 | node id | i32 | no |
| 0x13 | per-face u32 | looks like the raw 3ds Max material id [I] | no |
| 0x15 | per-face smoothing groups | u32 bitmask per face | yes (`FUN_10002ff0`) |

Chunk 0x0C floats, from the data [I]: ambient rgb (typically 0.5), diffuse rgb (always 1.0),
specular rgb (0.9 or 0), a value repeated 3 times (0.05 or 0), then 0.25 or 0 (shininess?), then opacity 1.0.
The game ignores all of them. Real material properties come from the text configs (section 3).

Chunk 0x0E slot values: 0 = diffuse (985 textures), 1 = reflection/env (49), 2 = other (2) [I: Max map slots].

### 1.5 File layout

```
root
├── 0x0B material            × M   (0x04 "mtl", 0x0C params, 0x0D texture × k {0x04 "tex", 0x0E, 0x0F path})
├── 0x10 scene graph               (nested 0x11 nodes: 0x06 local matrix, 0x12 DFS id, 0x04 "object"; no names)
└── 0x11 object              × K   (0x03 name, 0x12 node id, 0x04 tag, and one of:)
        ├── 0x00 mesh: 0x02 verts, 0x01 faces, 0x05 uv, 0x06 xform, 0x0A face mtl, 0x13, 0x15 smoothing
        └── 0x07 pointlight: 0x08 pos, 0x09 colour
```

The scene graph mirrors the Max hierarchy (for characters: Bip01, Bip01 Footsteps, Pelvis, Spine, ...).
World matrix = parent.world · local. It has no names and the game never reads it [C]. It is still
useful: §2.3 uses it to verify the skins.

Objects with no data and class `Direct01` (51 of them) are directional lights with no payload [I].

### 1.6 How the game builds a mesh (`getModelByName` @ 0x100044e0) [C]

1. Find the 0x11 node whose 0x03 name matches (`_stricmp`), then its 0x00 child.
2. Unindex: for each triangle, positions come from 0x02 via 0x01, and the UVs come per corner from 0x05
   with `v = -v`.
3. Smoothing group = 0x15 value, or −1 (flat/none) if the chunk is missing or the mesh is imported as a
   space model (collision).
4. Bind materials (see 3.4).
5. Bake the transform into the vertices (`FUN_1001ae40` / `FUN_1001af50`; translation from
   `FUN_10005770`, 3×3 from `FUN_100058f0`):
   `v' = (Base3x3 · (R·v + t)) * scale + offset`. Here R,t = chunk 0x06, Base3x3 = the Resource_Handler
   base matrix, scale = tricnf `scale` (default 0.01), offset = 0. The bake is skipped when the exported
   flag `Trimesh_Import_Skip_Transform_Hack` is set (Main_Menu imports it).
   The base matrix passed by Supreme_Game.dll is `M3x3_S_Rot_X(0)`, i.e. identity, with scale argument 1.0
   (disassembly at 0x100daa60). Main_Menu.dll builds its own `M3x3_S_Rot_X(angle)`; the angle is not traced.
6. Skinned meshes go through `reOrderData` (vertex order must match the `.skn` vertex indices; positions
   must not be duplicated).

Mesh xform vs scene graph: for 827 meshes chunk 0x06 equals the scene node's world matrix. For 126 it
differs, because 0x06 also contains the Max object offset. **0x06 is authoritative** [C: the loader uses it].

### 1.7 Statistics (stock install)

| | |
|---|---|
| files | 350 (all parse; the play copy gives the same) |
| materials | 1074 |
| meshes | 953 (1 empty) |
| point lights / Direct01 objects | 52 / 51 |
| scene-graph nodes | 3088 |
| vertices per mesh | min 0, median 26, max 2135, total 64 911 |
| triangles per mesh | min 0, median 40, max 3993, total 98 267 |
| meshes with UV / face-mtl / smoothing | 822 / 823 / 952 |
| mesh LOD name suffixes | lod0 303, lod1 44, lod2 23, lod3 14, lod4 2 |

Typical mesh roles by presence: 807 render meshes have face-mtl + UV. 117 `*space*` collision meshes have
neither. The rest are oddities.

Data quirks a loader must tolerate:
- 7 face-material ids are `0xFDFDFDFD` (MSVC debug-heap fill). They match no material, so the game falls back
  to the first material-list entry.
- One material has 12 floats instead of 13 (`testdata/ball.hx`).
- Morph targets: in `Data/Objects/banner/checkpoint.hx` the 10 frames (`checkpoint01..10`) share topology
  and UVs. In `banner_flag.HX` they don't (frames differ in face data), so morph code must not assume it.

### 1.8 Proof

`hx.py --obj <GAME_DIR>/Data/Boards/Board_1/rossignol_stylus162.hx OUT` writes a 76-triangle OBJ+MTL that
maps correctly onto `hires/24bit/Rossignol_Stylus162.tga`. With OBJ's bottom-up V convention the stored
(pre-negation) V is used directly. `cottage.HX` / `cottage_lod0` and `Akiko_lod.hx` / `akiko_lod0` were
exported too. Preview: `img/models-preview.png` (board top/base textured through the UVs, cottage,
Akiko bind pose).

---

## 2. `.skn`: skin weights

Readers: HMG_BNI `Skin_File::Skin_File` @ 0x10005d50, `Skin_File::Get_Skin` @ 0x10005970,
`Skin::Import` @ 0x100055d0. HMG_3DE `Skin_Mesh::Skin::Import_Skin` @ 0x1001a3c0 and
`Skin_Mesh::Set_Frame` @ 0x1001a600. [C]

### 2.1 Layout

| Item | Encoding |
|---|---|
| magic | `"SKIN\0"` (5 bytes) |
| skin count S | u32 |
| bone count B | u32 |
| bones | B × { u32 index, C string name } |
| separator | `"SIGN\0"` |
| skins | S × skin |
| trailer | one more `"SIGN\0"` (present in all files, not read) |

Skin:

| Item | Encoding |
|---|---|
| name | C string (matches an `.hx` mesh name) |
| count n | u32 |
| influences | n × 24 bytes: u32 bone, f32 x, f32 y, f32 z (offset in bone space), f32 weight, u32 vertex |
| end | `"SIGN\0"` |

### 2.2 Semantics [C]

This is the Physique offset-vector model: for each vertex, `v = Σ weight · (BoneWorld[bone] · offset)`.
Offsets are multiplied by the skin scale at import. Vertex indices refer to the mesh after `reOrderData`.

Bones are Character Studio Biped names: 34 per rider (Bip01, Bip01 Pelvis, Spine, ... plus Dummy01-07),
38 in `ride3` / `helpskin`. `helpskin*.skn` holds 17 single-point "skins" (`point_head`, `point_lhand`, ...).
These are attachment / effect points, not geometry.

### 2.3 Verification

`skn.py` resolves every rider through `plrmshcnf.txt` / `menu_character_cnf.txt` (per LOD,
`mesh_file_lodN` / `skin_file_lodN` override `mesh_file` / `skin_file`). For each (mesh, skin) pair:
- Every vertex has weights. The weights sum to 1. Max influences per vertex are 3-6.
- Recomputing `Σ w·(SceneNodeWorld[map(b)]·offset)` from the `.hx` scene graph reproduces the mesh's
  world vertices to 0.0002. The mapping is `map(b) = b` for b = 0, else b+1: the hx scene graph has
  "Bip01 Footsteps" at node 1 and the skn bone list does not.

19/19 files, 155 pairs, all pass. One referenced pair is missing from the shipped data
(`Ghost_1` → `p_bear.hx/.skn`).

Bone animation (`.hms` / `.skl`) is out of scope here (see the animation write-up). Skinning only needs the
per-frame bone world matrices it produces.

---

## 3. Text configs

### 3.1 Syntax (Housemarque `Config_Base` / `Legacy::Segment`)

```
key = value;            // value: number, "string", or { a, b, c } list
name { ... };           // segment; trailing ';' optional
/* comments */ // comments
```

Keys are matched case-insensitively. Unknown keys are ignored. An **unnamed segment** `{ ... }` gets an
empty name, so loops that test for `material` skip it. One shipped matlist relies on this
(`Levels/Village/OBJECTS/skyscraper/matlist.txt`: `basement_concrete.tga` is never loaded)
[C: `Import_Material_List` @ 0x10013130 compares the segment name with `"material"`].
`cfg.py` implements this grammar.

### 3.2 Trimesh config (`tricnf.txt`, `board_tri.txt`, `*_trimesh.txt`)

`Trimesh_Config` ctor @ HMG_3DE 0x1000d720, LOD keys `FUN_1000daa0`. Used by `Resource_Handler::Import_Trimesh` @ 0x100139a0. [C]

| Key | Type | Default | Meaning |
|---|---|---|---|
| `hx_file` | string | required | `.hx` path. Missing → "3de: Import error, hx_file not defined!!" |
| `hx_mesh_name_lod0` … `lod7` | string | `not_defined` | object names per LOD (max 8) |
| `hx_mesh_name_space_model` | string | - | collision mesh; imported with smoothing off |
| `lod_<i>_size_in_pixels` | float | | LOD switch by projected size |
| `lod_<i>_ambient_coeff`, `lod_<i>_sun_coeff` | float | | per-LOD lighting coefficients |
| `lod_<i>_face_to_sun` | bool | | per-LOD lighting mode |
| `lod_<i>_base_color` | vec3 | | per-LOD base colour |
| `minimum_visible_size_in_pixels` | float | | cull threshold (+0xEC) |
| `align_to_camera` | bool | | billboard (+0xF0) |
| `scale` | vec3 | 0.01, 0.01, 0.01 | applied in the bake (§1.6) |

Check over all 270 shipped trimesh configs (471 mesh names): 3 point at missing `.hx` files
(Alpine Zeppelin points at the Village path, `hud/tricnf.txt` has `data/objects/hud/.hx`, the menu cube
points at the unshipped `trackside_hotels`). One (`hmg_banner`) names a mesh that isn't in its file.
These are shipped data bugs; the original game tolerates or never loads them.

### 3.3 Material list (`matlist.txt`, `board_mat.txt`, `mat_list { }` in `plrmshcnf.txt`, `.mat`)

A list of `material { ... }` segments. Each is read by `Material_Config` @ HMG_3DE 0x1000f190 and turned
into a `Material_Node` by `Resource_Handler::Import_Material` @ 0x10013280. [C]

| Key | Offset | Type | Default | Meaning |
|---|---|---|---|---|
| `material_name` | +0x0C | string | `not_defined` | **binding key** (texture file name, see 3.4) |
| `material_type` | +0x38 | string | `normal` | `normal` / `transparent` / `additive` |
| `texture` | +0x48 | string | | base texture |
| `tex_format` | +0x1C | string | `not_defined` | `565`, `4444`, `1555`, `8888` |
| `tex_width`, `tex_height` | +0x2C/+0x30 | int | 0 | non-zero → resample (B-spline) to this size |
| `tex_size_critical` | +0x34 | bool | | |
| `material_mipmap` | +0x35 | bool | true [I] | mipmaps (only if the renderer allows) |
| `envmap_texture` | +0x58 | string | | second pass, sphere env map |
| `envmap_tex_format`, `envmap_tex_width`, `envmap_tex_height`, `envmap_tex_size_critical` | +0x68…+0x80 | | | as above, for the env map |
| `overlay` | +0x81 | bool | 0 | shader flags \|= 7 (draw on top / no depth) |
| `alpha_test` | +0x82 | bool | 0 | flags \|= 0x800008 |
| `additive_texture` | +0x84 | string | | texture for `additive` |
| `additive_envmap` | +0x94 | bool | | additive pass uses an env mapper |
| `transparent_texture` | | | | registered but never used |

Not material keys, even though they appear in data: `ambient_coeff`, `diffuse_coeff`, `specular_coeff`,
`emissive_coeff`, `shininess`, `diffuse_illumination` are **Memory_Texture_Config** keys. The engine sets
all srMaterial colours to 0, so lighting is not per material [C]. `tex_type` (2 matlists) and `aterial_name`
(typo) are ignored [C: no such key].

`Import_Material` behaviour [C]:

| material_type | passes | texture | shader flags |
|---|---|---|---|
| `normal` | 1, or 2 if `envmap_texture` | `texture` | \|0x8000; env pass: srEnvironmentMapper, 0xA020 |
| `transparent` | 1 | `texture` | 0xC0A0, opacity 1.0, alpha blend |
| `additive` | 1 | `additive_texture` | 0xA020 (+ env mapper if `additive_envmap`) |

Then `overlay` → \|7, `alpha_test` → \|0x800008, and texturing disabled in detail settings → clear 0x8000.
Pass count is clamped to 1..4. A mesh whose materials need different pass counts logs
"SR doesnt support objects with variable pass count".

Usage across shipped data: material_type transparent 484, normal 308, additive 5. tex_format 4444: 207,
8888: 194, 565: 12. alpha_test 72, overlay 3. material_mipmap = 0: 108 (all in the menu cube).

### 3.4 Material binding rule (important) [C]

The `.hx` material is **not** bound by its name. It is bound by the basename of its **last texture chunk**:
`loadMaterials` hashes `id (0x0C[0]) → splitPath(last 0x0F path) = "file.ext"`.
For each face, `getModelByName` looks up the face's 0x0A id in that hash, then `_stricmp`s the name against
each `material_name` in the config list.
- If found, that `Material_Node` is used.
- If not found, the **first** entry of the list is used.
- If the mesh uses one material, the whole mesh gets it. With several, the mesh is split per face.
- An empty or missing list gives the default material.

Cross-check over 434 (trimesh, material list) pairs: 1178 face materials bind by name, 166 fall back to the
first entry. Fallback causes: no texture in Max (`not_defined`), debug-heap ids, and material lists that
lack the name (e.g. `akiko_lod0` id 1 `a_hir_body.tga`). A reimplementation must copy the fallback to look
the same.

### 3.5 Texture path resolution [C]

`Resource_Handler::Get_Texture` @ HMG_3DE 0x100121f0 resolves the configured path through 0x1000c6f0. That
function tries `<folder>/<entry><file>` for each entry of the search list built by
`Detail_Control::Initialise_Texture_Directories` @ Supreme_Game 0x100cf2d0 (analysed in issue #3).
The first existing file wins. For `…/256/` entries a `.jpg` name is swapped to `.TGA` (the 8-bit sets
have no JPEGs).

| Detail setting | Res folder |
|---|---|
| Low | vlores |
| Normal | lores |
| High | medres |
| Very high | hires |

Search order for "24 Bit": `<res>/24bit/`, `""` (the folder itself), [`lores/24bit/` for Low], then the
fixed tail `medres/24bit, lores/24bit, hires/24bit, vlores/24bit, medres/256, lores/256, hires/256, vlores/256`.
"256 colours" starts `<res>/256/, "", <res>/24bit/, medres/256/` then the same tail. `cfg.py` implements this.

At Very high / 24 Bit, the 839 texture references in material lists resolve as: hires 244, folder itself
121, medres fallback 465, **missing 9** (5 distinct; railroad textures and a `skilft_chair` typo).
hires sets exist only for some objects, so the medres fallback is normal.

Texture load [C]:
- The cache key is path + format + w + h + "mipmap" + handler (srRegistry).
- Errors: "Texture size is very huono!" (sizes must be powers of two) and "Error while opening".
- `tex_format` mapping to SurRender pixel formats: `565`→7, `4444`→0xB, `1555`→9, `8888`→0xE. Anything
  else logs "Invalid texture mode … Converting to RGB565", but the code then uses 0xE (8888).
- `not_defined` with w = h = 0: if `Textures_To_16Bit` is set and the file is palettised → 565, or 4444 if it
  has alpha. Otherwise the native format.

### 3.6 Character mesh config (`Characters/*/plrmshcnf.txt`, `menu_character_cnf.txt`) [C]

`skin { }` keys:
- `mesh_file`, `skin_file`, with per-LOD overrides `mesh_file_lod0..3` and `skin_file_lod0..3`. The generic
  low LODs live in shared files, e.g. `vincent/gen_lods.skn`.
- `skin_mesh_name_lod0..3` (or `skin_mesh_name`) and `skin_name_lod0..3` (or `skin_name`).
- `visible_pixel_radius_lod0..3`.

`mat_list { material { ... } … }` uses the Material_Config keys above.
Load path: Supreme_Game builds `Skin_Mesh`, then `Skin::Import_Skin(scale, Hierarchy, Skin_File, name, …)`
and `Add_Skin_Lod` per LOD.

### 3.7 Boards (`Boards/Board_N/boardcnf.txt`, `menu_board_cnf.txt`, `board_tri.txt`, `board_mat.txt`)

`boardcnf` points at a trimesh and a material list via `tri_file` / `mat_file`. The strings are in
Supreme_Game 0x101c00a8 / 0x101c00b4 and Main_Menu 0x1006a8a0 / 0x1006a894; a missing key raises
"(AH) SHIT! No 'mat_file' defined in '…'" [C]. `board_offset` is a board placement key (Supreme_Game 0x101c172c).
The two sub-files are a normal trimesh config and material list.

### 3.8 Level object classes (`Levels/*/Object_Classes.txt`): mesh class [C]

Ctor at Supreme_Game `FUN_100d3ba0`; the other key users are `FUN_100d4170` and `FUN_100d4610`.

| Key | Offset | Default | Meaning |
|---|---|---|---|
| `trimesh_file` | +0x00 | required (`trimesh_file.c_str()!=""` assert) | trimesh config |
| `material_file` | +0x10 | required | material list |
| `texture_animation_file_list` | +0x20 | | comma-separated TGA frame list (e.g. forest fire `fire0001..0009.tga`) |
| `texture_animation_frame_delta` | +0x30 | | seconds per frame (0.1 in data) [I: unit] |
| `transparent` | +0x34 | | |
| `two_sided` | +0x35 | | |
| `enable_melt` | +0x36 | 1 | |
| `normal_offset` | +0x38 | | |
| `angle_random`, `location_offset`, `location_offset_random`, `scale_random` | +0x44 … +0x68 | | per-instance randomisation |

Texture animation playback (swapping the texture of the material over time) was not traced past the config
[I]. 4 of the 64 shipped classes use it.

### 3.9 Morph meshes (`*_morph.txt`, `morph.txt`; HMG_3DE `Morph_Data`, `3DE_Morph.cpp`) [C]

- `settings { <part> { material_list { material {…} }; mesh { hx_name; default_mesh_name; scale }; } }`
- `sequence { settings { name; hx_name; }; frame { <part> { mesh_name = "…"; }; general { weight = 20.0; }; } … }`
- Other keys: `material_path`, `mesh_file`, `default_model`.

Frames are whole `.hx` meshes (vertex animation). `weight` is the relative frame duration [I].
Supreme_Game reads them through `Morph_Data::Get_Vertex_Locations / Get_Polygon_Indices /
Get_Texture_Coordinates / Get_Shader`. Users: banners (start, finish, checkpoint), Forest banner flags,
intro.

---

## 4. Textures

`tools/tex.py` decodes all 3270 TGAs (raw and RLE, pixel count checked) and reads the SOF of all 446 JPEGs.
**0 failures.**

| TGA kind | Count |
|---|---|
| type 9, RLE 8-bit palettised (256 × 24-bit palette) | 1061 |
| type 2, 32-bit BGRA (8 alpha bits) | 860 |
| type 10, RLE 24-bit | 634 |
| type 2, 24-bit | 415 |
| type 10, RLE 32-bit | 157 |
| type 1, 8-bit palettised | 83 |
| type 1, 8-bit palettised, descriptor alpha 8 | 60 |

Folder variants: `*/256/` folders are exclusively RLE palettised. `lores/24bit` and `vlores/24bit` are RLE
24/32-bit. `hires` and `medres` 24bit are mostly uncompressed. JPEGs appear only in `*/24bit/`.
No `compressed/` folders ship (the "Compressed" detail option finds nothing and falls through the tail).
3174 TGAs have the TGA 2.0 footer.

Sizes: powers of two from 4×4 to 512×512 (64×64 958, 32×32 867, 128×128 766, 256×256 709, 512×512 116).
**35 are not powers of two:**
- the `banner_start` set (64×21 …)
- Forest `Forest_D.tga` 256×608 and `Forest_M.TGA` 32×76
- 12 zero-size `Illegal_Map.tga`

These are level/terrain data or would hit the "very huono" error. They are not mesh textures [I].

Pixel conventions a renderer needs [C: TGA spec, all files bottom-up unless descriptor bit 5 set]:
- Engine formats per §3.5. 4444 is the usual alpha format, so expect banding if you emulate it; a modern
  renderer can simply keep 8888.
- Alpha comes from the 32-bit TGA alpha channel or the palette's 4th byte.

---

## 5. Fonts (SR_UIT.dll)

- `Data/Fonts/Font_List.txt`: `frnk { dir_name = "frnk"; };` …
  Graphics config keys: `font_list`, `font_directory`, `mesh_list`, `mesh_directory`, `camera_vue`,
  `dimensions`, `default_font`.
- `<dir>/<Name>.dat` (text):
  - `default_ascent`, `descent`, `max_ascent`, `max_descent`
  - `width` (64), `height` (64), `depth`
  - `base_x/y/z`
  - `default_texture`
  - `default_object_file`: a trimesh config for the glyph quad, e.g. `chil.txt` → `chil.hx`
  - `default_material_file`: a `.mat`
- `<dir>/<Name>.chs` (text): `<code> { width = N; };` for codes 32-254.
  Character_Config keys: `ascent`, `descent`, `max_ascent`, `max_descent`, `width`, `height`, `depth`,
  `base_x/y/z`.
- Glyph images: `Create_Textures` @ SR_UIT 0x1000d820 loops codes 0..255 and loads
  `<dir><Name><4-digit decimal code>.tga` (e.g. `CHIL0032.TGA`) with format `4444`. A missing file uses the
  default texture [C].

| Font | .chs entries | glyph TGAs present |
|---|---|---|
| Chil | 222 | 189 |
| Frnk | 223 | 215 |
| inci | 223 | 214 |

Text is rendered as one textured quad per glyph, advanced by the `.chs` width.

---

## 6. Other extensions

| Ext | Count | What it is |
|---|---|---|
| `.mat` | 3 | Material_Config text for the fonts (`tex_width 64, tex_height 128, tex_format "4444", material_type "transparent", overlay 1, material_mipmap 0`, plus Memory_Texture coeffs) [C] |
| `.phy` | 1 (`keith_lod1.phy`) | binary 3ds Max Character Studio **Physique** export (contains "Bip01 Pelvis" …). No binary references `.phy` → artist leftover [I] |
| `.max` | 1 (`test_object_exported.max`) | OLE compound file, 3ds Max scene (streams `Scene`, `ClassData`, `Config`, …). Unused [I] |

---

## 7. Open points

- Texture-animation playback timing (config fields decoded; the update code was not traced).
- Default of `material_mipmap` (looks true) and units of `texture_animation_frame_delta` (looks like seconds).
- Main_Menu's base rotation angle for `Resource_Handler` (Supreme_Game passes identity).
- Exact meaning of the unread `.hx` floats (0x0C) and chunk 0x13. The game never reads them.
- The Trimesh LOD lighting coefficients (`lod_<i>_ambient_coeff` …) are parsed, but how the renderer
  applies them was not followed.

## 8. Tools

All take the game folder as an argument. Python 3 stdlib; numpy/matplotlib only for the preview.

| Script | Use |
|---|---|
| `tools/hx.py GAME_DIR` | survey all `.hx`; `--dump FILE`; `--obj FILE OUT_DIR [--mesh NAME]` |
| `tools/skn.py GAME_DIR` | survey all `.skn` + rider mesh/skin cross-check |
| `tools/cfg.py GAME_DIR [--res "Very high"] [--bits "24 Bit"] [-v]` | config grammar check, trimesh/material binding check, texture resolution |
| `tools/tex.py GAME_DIR` | TGA/JPEG survey; `--png FILE.tga OUT.png` converts one TGA |
