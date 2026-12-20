# Supreme Snowboarding: level data formats (issue #14, levels part)

Scope: everything needed to load and draw a level (terrain, ground materials, baked shadows, objects,
AI paths, minimap). Meshes (`.hx`/`tricnf`), textures and animation are covered by the other reports.

Sources: the stock 1.035 data (`<GAME_DIR>` = a stock install) and static analysis of
`Supreme_Game.dll` (addresses below are in that DLL unless marked). The game was never launched.

Legend: **[C]** confirmed (decompiled code and/or checked against all shipped data), **[I]** inferred
(consistent with the data but not traced end to end), **[?]** open.

Tools (Python 3, numpy; matplotlib/Pillow for images), all take the game folder as an argument:

| Script | Purpose |
|---|---|
| `tools/hmcfg.py` | tokenizer/parser for the Housemarque text config format |
| `tools/gamefs.py` | case-insensitive path resolver (the data mixes `Data/` and `data/`, `TRACKS`/`Tracks`) |
| `tools/sslevel.py` | all level readers: terrain, B-spline ground sampler, shadow map, material map, AI paths, objects |
| `tools/survey_levels.py <GAME_DIR> [--json f]` | runs every reader over every level variant, reports counts and failures |
| `tools/render_topdown.py <GAME_DIR> <env/type/diff/weather> <out.png>` | top-down preview |

Previews: `img/village_easy_night.jpg`, `img/alpine_easy_day.jpg`.

---

## 1. Coordinate system [C]

- **Y points down.** Start gates have the smallest y, finish gates the largest (Village Easy start
  y ≈ -460, finish y ≈ +739). Heights in all height maps follow this: a larger value is lower.
- The ground is a regular grid in the X/Z plane. Grid arrays are row-major `[z][x]`; cell `(row i,
  col j)` sits at world `(x = j·ps, z = i·ps)`, where `ps = height_map_pixel_size`.
- World extent = `(width·ps, height·ps)` from (0,0) (FUN_100b96b0). Courses run along +z (downhill),
  x is across the slope.
- Handedness/winding as seen by the renderer is for the engine report; nothing in the level data
  depends on it.
- `sun_direction` points **towards** the sun (its y is negative = up). Light travels along
  `-sun_direction` (shadow generator FUN_1004a8c0 steps along it, see §5).

## 2. The config chain

```
Data/Levels/<env>/<type>/<difficulty>/<weather>/Level_Data.txt
   Ground_Mesh_Resource.ground_resource_file -> Resource_Config.txt (per course)
        -> height map (.bin or .tga) + height_delta.bin
        -> Material_Map.bin(+1,2,3) + Land_Materials.txt -> Material_Configs/*.txt + ground textures
        -> Illegal_Map.tga
   Light_Class.shadow_map_file + ".bin" -> shadow.qua.bin (per weather)
   Environment_Cube -> bgr/cube.txt + <weather>/cube_matlist.txt
Data/Levels/<env>/<type>/<difficulty>/Object_Data.txt  (+ Data/General[/<weather>]/Object_Classes.txt)
Data/Levels/<env>/<type>/<difficulty>/AI_Paths/AI_Path_<n>.dat, Summary.lst
Data/Levels/<env>/<type>/<difficulty>/map.tga, Menu_Texture_{Normal,Down}.tga, AI_Times_Config.txt, AI_Ratings.txt, replays/
```

envs: Village, Alpine, Forest, PRACTICE, SPECIAL. types: Tracks, HALFPIPE, RAMP. difficulties: Easy,
Medium, Hard (halfpipe/ramp/practice: Easy only). weathers: day, night, sunset, cloudy.
Stock data: 68 level variants, 17 courses, 17 resource configs.

### 2.1 Text format [C]

`Name { key = value; ... };` Values: int, float, `"string"`, or `{...}` lists (nested, e.g. a
quaternion `{w,{x,y,z}}`). `//` comments. Keys are matched case-insensitively. **Unknown keys are
silently ignored**, so misspelled keys fall back to the defaults below (this matters, see §3.2).
Paths inside configs are relative to the game folder, mixed case, forward or back slashes.

## 3. Level_Data.txt

Each top-level segment is read by its own class; only the parts needed for drawing are listed.

### 3.1 Light_Class (reader FUN_100dd570; applied by FUN_100dda30) [C keys, I meaning]

| Key | Default | Meaning |
|---|---|---|
| ambient_intensity | | scalar applied to ambient_color (FUN_100dda30 multiplies them) |
| ambient_color | | RGB 0..1 |
| attenuation_limit | | point-light cut-off [I] |
| sun_direction | | vector towards the sun, not normalised |
| sun_color, sun_intensity | | directional light |
| sun_shadow_color | | colour in baked shadow [I] |
| shadow_map_file | "Shadow_Map.qua" | the loader appends `.bin` |
| background_color | | clear colour of the race scenes |
| light_config | "Not_defined" | |
| fog_color, fog_start, fog_end | -, 700, 1400 | linear fog (world units) |
| num_of_dazzles, dazzle_*, sun_flare_* | | lens flare / light halos (strings 0x101b8230-0x101b83d8) |

### 3.2 Ground_Mesh_Resource (FUN_100b40a0) [C]

| Key | Default | Meaning |
|---|---|---|
| ground_resource_file | `Data/Levels/Trackside_Hotels/Resource_Config.txt` | the course's Resource_Config |
| `_distance_1__` … `_distance_5__` | 20, 40, 60, 90, 110 | LOD ring distances (grid lines) [I] |
| u_tiling, v_tiling | 8 | |
| los_x_step, los_z_step | 2 | line-of-sight sampling step |
| max_polygons_per_line | 1024 | ground renderer budget |

**Spelling trap:** the reader looks for `_distance_N__` (leading underscore). Only 15 files use that
spelling. The rest write `distance_N__` / `distance_N_`, and some add `distance_6__`; all of those are
ignored, so those levels run on the defaults (e.g. Village Easy asks for 120 for ring 5 and gets 110).

### 3.3 Other segments

| Segment | Keys | Notes |
|---|---|---|
| Environment_Cube | env_cube_file, env_cube_mat, type, persp_scale | sky box, §8 |
| Global_Snowing_Class | num_of_snowflakes, flake/shadow textures, speed, box_size … | falling snow effect |
| Map | right_x_loc, bottom_y_loc, size, item_size, texture_format | minimap placement on screen as fractions [I], §7.3 |

SPECIAL levels use an older Level_Data layout (Resource_Handler, TDE_Scenes, primary_texture*,
secondary_texture*_map, pass*_scale) that this engine version does not read; the terrain keys are
inline. `sslevel.load_level` falls back to that.

## 4. Terrain

### 4.1 Resource_Config.txt (reader FUN_100bbdd0, Ground_Resource ctor FUN_100bc7c0, load FUN_100b9ac0) [C]

| Offset | Key | Default | Meaning |
|---|---|---|---|
| +0x0c | materials_file | | Land_Materials.txt |
| +0x1c | material_map_scale | {2,2,0} | material texels per height cell (x, z) |
| +0x28 | material_binary_map | | Material_Map.bin (mips: same name + `1`/`2`/`3`) |
| +0x38 | illegal_area_file | | Illegal_Map.tga |
| +0x48 | illegal_area_weight_threshold | | |
| +0x4c | height_map_pixel_size | | `ps`, world units per height cell |
| +0x50 | binary_map_file | | float height grid, takes priority when set |
| +0x60 | binary_map_scale | | multiplier for the binary grid |
| +0x64 | profile_map_file | | coarse height TGA (used when no binary map) |
| +0x74 | profile_map_range | {0,-500,0} | `{r0, r1, _}` |
| +0x80 | height_map_file | | detail height TGA, defines the grid size |
| +0x90 | height_map_range | {0,-50,0} | `{r0, r1, _}` |
| +0x9c | height_map_delta_file | "height_delta.bin" | subtracted from the heights |
| – | height_map_delta_range | | not read at load; editor-only [I] |

### 4.2 Binary height map (`*.bin`, FUN_100b9760) [C]

| Offset | Type | Field |
|---|---|---|
| 0 | u32 | width (cells along x) |
| 4 | u32 | height (cells along z) |
| 8 | f32[height][width] | raw heights, row-major, row = z |

`raw_height = value · binary_map_scale`. Width and height must be multiples of 32 ("Width … of height
map is not factor of 32").

### 4.3 TGA height maps (Forest, SPECIAL) [C]

Grid size = size of `height_map_file`. Start from zero, then:
1. profile: channel 0 of `profile_map_file`, **bilinearly** upsampled over the whole grid
   (FUN_100bfa00, sampler 0x10121130): `+= b·(r1-r0)/255 + r0`
2. detail: channel 0 of `height_map_file` per cell (FUN_100bfb30): `+= b·(r1-r0)/255 + r0`

The game's TGA reader (Util_Image, 0x101205c0 / FUN_10120800) handles only types 2 and 10 and always
flips rows, whatever the descriptor says. Every shipped TGA is stored bottom-up, so a standard reader
that honours the descriptor gives the same result: **image top row = z = 0**.

### 4.4 Delta map (`height_delta.bin`, FUN_100ba650) [C]

Same layout as 4.2 (u32 w, u32 h, f32 grid; no scale). Its size must equal the height grid ("Illegal
width/height"). `F = raw_height - delta`.

Data defect: Alpine Easy's delta (shared by every Alpine track) has one garbage value 1.9367712e31 at
row 703, col 318 (the last row). Clamp it when computing ranges.

### 4.5 Ground surface [C]

The height object (FUN_100cb610) stores {F, w, h, 1/ps, ps}. The surface is a **uniform cubic B-spline
over the grid** (FUN_100c8e30), not the bilinear grid:

```
u = x/ps - 2 ; v = z/ps - 2           # note the -2 offset
i0 = floor(u), t = u - i0 (same for v, s)
w(t) = [(1-t)^3/6, (3t^3-6t^2+4)/6, (-3t^3+3t^2+3t+1)/6, t^3/6]
y(x,z) = ps * sum_{a,b=0..3} w_b(s) w_a(t) F[clamp(j0+b)][clamp(i0+a)]   # indices clamped to the grid
```

Check: Village Easy object positions match this surface with median residual 0.0000; the bilinear grid
does not. Port: `sslevel.Terrain.sample`.

Terrain sizes (survey):

| Course | Grid (x·z) | ps | Source | World |
|---|---|---|---|---|
| Village Easy | 224×768 | 4 | bin, scale 0.25 | 896×3072 |
| Village Medium | 352×704 | 4 | bin | 1408×2816 |
| Village Hard | 160×544 | 4 | bin | 640×2176 |
| Alpine Easy/Medium/Hard | 320×704 | 4 | bin (all three share Easy's) | 1280×2816 |
| Forest Easy/Medium/Hard | 256×608 | 4 | TGA | 1024×2432 |
| Practice | 320×768 | 2 | bin | 640×1536 |
| Halfpipes | 256×192 / 416×1056 | 1 / 0.5 | bin | |
| Ramps | 256×352 / 256×384 | 2 | bin | |
| SPECIAL | 256×608 | 4 | TGA | |

Alpine's single terrain holds several routes; the top-down render shows a second, separate corridor
(x ≈ 900–1150) next to the Easy route.

### 4.6 Ground mesh and renderer [I, partly C]

The ground is drawn by a view-dependent line renderer (Ground_2: FUN_100aeec0, FUN_100af1c0; view-cone
projection FUN_100b78d0). It walks grid lines away from the camera in LOD rings (`_distance_N__`,
§3.2), sampling the B-spline surface; `los_*_step` and `max_polygons_per_line` cap the work. A
re-implementation can simply tessellate the B-spline surface at the grid resolution (or finer) and
add LOD later.

### 4.7 Illegal map [C file, ? use]

Every shipped `Illegal_Map.tga` is a 26-byte dummy (an 18-byte TGA header with 0×0 size plus
"cubeConv"-style padding). It is meant to mark areas off-limits to the player
(`illegal_area_weight_threshold` 0.5); no shipped level uses it.

## 5. Baked shadow map (`shadow.qua.bin`) [C]

Loader FUN_10047af0, called once from Light_Class setup (FUN_100dda30). Path =
`Light_Class.shadow_map_file` + `.bin`.

| Offset | Type | Field |
|---|---|---|
| 0 | u32 | version = 1 |
| 4 | u32 | width (texels along x) |
| 8 | u32 | height (texels along z) |
| 12 | u8[height][width] | shadow depth, 0 = lit |

- **Resolution: 2 world units per texel.** Expected size = `(trunc(w·ps·0.5), trunc(h·ps·0.5))`. If the
  file's size differs, the game **zero-fills the map (no shadows)**.
- Texel lookup: `u = fistp(x·0.5)`, `v = fistp(z·0.5)` (FUN_100480b0/d0; 0.5 at 0x10166180).
- Light factor (FUN_10048010) = `1 - (sum of the 2×2 texels at (u,v)) / 1024`; outside the map → 0.0.
  Port: `sslevel.shadow_light`.
- If the file is missing, the game **generates and saves** it (FUN_1004b8a0 → FUN_1004ab60 "Generating
  shadow table", save FUN_1004b5d0). The generator marches 250 steps (0x10166190) along `-sun_direction`
  from each texel and stores `min(255, (terrain - ray)·10)` (0x1016617c), then rasterises object
  polygon edges into the map (FUN_1004ab30 → FUN_1004aa30 → FUN_1004a8c0). Consistent with this, the
  play copy holds 640×1408 maps for the five Alpine Medium/Hard variants that the stock install lacks.

What the shipped maps contain: mostly object shadows (buildings as solid blocks, tree trunks as
streaks, fences), little terrain self-shadow. A terrain-only ray-cast agrees poorly with them
(IoU 0.07–0.13), and the direction of tree shadows does not consistently follow the current
`sun_direction` (e.g. it does on Village Easy night, not on Forest Halfpipe), so some maps were
probably baked with older light settings. Treat them as data to display, not as something to
reproduce. **[?]** exact generator conventions.

Data findings (stock):

| Level | State |
|---|---|
| Village Easy day/cloudy | 320×1088, expected 448×1536 → ignored (no baked shadows). 320×1088 is Village **Hard**'s size, and the content differs from Hard/day by only 0.56 % of texels: these are Hard's maps saved in Easy's folder [I] |
| Village Medium day/cloudy | point to Easy's 320×1088 files → ignored |
| Village Hard | its maps load (320×1088 is right) |
| Alpine Hard (all 4), Alpine Medium sunset/cloudy, Forest Medium day (bad path), SPECIAL (all) | file missing → generated at first run |

Survey totals: 53 load, 4 wrong size, 11 missing (stock); 58 / 4 / 6 on the play copy.

## 6. Ground materials

### 6.1 Land_Materials.txt [C]

A list of `Material_Entry { Config_Entry { material_file, blend_map, textures }; Texture_Entry {
blend_coefficient, texture_file }; }`. Entry order = material id (max 16, "Too large material ID. Max
is 16"). `blend_map` (e.g. `Rock00_Map.tga`) is a per-material painting, probably the editor's source
for the material map; the engine draws from the material map [I]. A material named **"Void material"**
is tracked specially (DAT_101c3160, FUN_100b15b0 / FUN_100b21d0); probably not drawn at all [I]. The
dark purple areas in the previews are void.

### 6.2 Material config (`Data/Levels/Material_Configs/*.txt`, FUN_100c4050) [C keys]

| Offset | Key | Default |
|---|---|---|
| +0xd8 | texture_file | |
| +0xe8 | texture_u | 0.1 |
| +0xec | texture_v | 0.1 |
| +0xf0, +0xf4 | u_offset, v_offset | |
| +0xf8, +0xfc | u_offset_delta, v_offset_delta | scroll per time unit |

Per frame (Ground_2): `u = world·texture_u + fmod(u_offset + u_offset_delta·t, 1)`, likewise v (plus
a renderer v term at +0x3c/+0x40). So 0.1 means the texture repeats every 10 world units [I].
Ground textures live in `Data/General/Ground_Textures/<res>/<depth>/` (hires/medres/lores/vlores,
24bit/256; the texture resolver picks the folder; the medres 24-bit set is the complete one).

### 6.3 Material map (`Material_Map.bin`, `.bin1`–`.bin3`; FUN_100c5c80, patch reader FUN_100c1ca0) [C]

Level 0 file plus three mips (file name + level digit). Layout:

| Offset | Type | Field |
|---|---|---|
| 0 | u32 | patches_x |
| 4 | u32 | patches_z |
| 8 | patch[patches_z][patches_x] | each: u32 type + payload |

Each patch covers 16×16 texels. Patch types:

| Type | Class (vtable) | Payload | Texels |
|---|---|---|---|
| 0 | Material_1_Patch (0x1016b2b8) | none | mat 0, weight 255 |
| 1 | Constant_2_Material_Patch (0x1016b27c) | u8 w0, w1, m0, m1 | constant |
| 2 | Constant_2_Material_Inconstant_Blend (0x1016b204) | u8 mA, u8 mB, u8 t[256] | t==0 → all mB; else w0=t, m0=mA, m1=mB |
| 3 | Unpacked_2_Material_Patch (0x1016b18c) | u8 t[256], u8 packed[256] | w0=t, m0=packed&15, m1=packed>>4 |

(read methods at vtable+0x24: 0x100bfce0, 0x100bfd50, 0x100c2d50, 0x100c2e00). The engine keeps one
dword per texel: `w0 | w1<<8 | m0<<16 | m1<<24`. Colour = `w0/255·mat[m0] + (1-w0/255)·mat[m1]`.

Size: level 0 has `grid·material_map_scale` texels per axis (so `patches = w·scale/16`); level n has
`ceil(p0 / 2^n)` patches. At ps 4 and scale 4 one texel = 1 world unit. Texel row = z, column = x.

Village Easy level 0 patch counts: type0 5852, type1 892, type2 3639, type3 369.

## 7. Objects

### 7.1 Object_Data.txt [C]

A flat list of segments; the segment name is the object type. Placed object (config FUN_100d35d0):

| Offset | Key | Default | Meaning |
|---|---|---|---|
| +0x04 | uniform_scale | 1 | |
| +0x08 | loc | | {x, y, z}; **y is ignored**, see below |
| +0x14 | level_inclusion_mask | -1 | bit mask, which level variants show it [I] |
| +0x24 | offset | {0,0,0} | added after ground snapping |
| +0x30 | quat | {1,{0,0,0}} | `{w,{x,y,z}}` rotation (Hamilton order [I]) |
| +0x40 | melt_height | 0 | sinks the object into the snow [I] |

**Placement (FUN_100d38c0) [C]:**
```
loc += (object_location_offset_x, 0, object_location_offset_z)   # once, from Detail_Config.txt (both 0; FUN_100ceb00)
pos  = (loc.x, ground(loc.x, loc.z), loc.z) + offset              # ground = B-spline of §4.5
```
Objects are snapped to the ground at load. That is why loc.y matches the terrain exactly in Village but
is off by ±100 in Forest/Alpine (stale editor values). Median `offset.y` is negative (raised) for
cameras and banners.

Special types in the same file:
- `Fence { name, material_flags, height/width/depth (+random multipliers), location_offset,
  trimesh_idx_list "41", transparent, safety_spline, control_points {{x,0,z},...} }`: a mesh swept
  along a spline, using `Fence_Mesh idx` entries in Object_Classes.
- `Camera` (replay/TV cameras): camera_type, view_angle, view_distance, view_roll, camera_target,
  camera_shake, camera_speed, camera_range_start/end, timeout, time.
- `Player_Start_Location` (8 per track), `Start_Point`, `Finish_Point`, `Check_Point_1/2`.

### 7.2 Object classes [C keys, I lookup]

Object `X` uses segment `X_Class` from `Data/General/Object_Classes.txt` (2370 lines) and the weather
file `Data/General/<weather>/Object_Classes.txt` (paths built in Supreme::Enter 0x1013ea70 from
"Data/General/" + weather + "/Object_Classes.txt"). Keys: material_file, trimesh_file (tricnf),
transparent, two_sided, enable_melt, normal_offset, angle_random, location_offset(_random),
scale_random. `System_Classes.txt` holds the Resource_Handler texture folders. Meshes: see the .hx report.

### 7.3 Minimap and menu textures [C]

`map.tga`: 256×256, 32-bit, alpha = track shape. Mapping, fitted against all AI paths (mean alpha on
the paths 241–255 vs 33–59 for the image):
```
u = x / world_x * 256            (column)
v = z / world_z * 256            (row in file order, i.e. counted from the bottom of the picture)
```
So when viewed upright, start is at the bottom and finish at the top. The `Map {}` segment places it
on screen. `Menu_Texture_Normal/Down.tga` are the menu buttons.

## 8. Environment cube [C]

`cube.txt` = `{hx_file, hx_mesh_name_lod0, scale {350,350,350}}`. `cube_matlist.txt` = standard
material blocks (material_name, texture, emissive 1) for textures top/bott/righ/left/back/front1-4.
Reader around FUN_100dbb90.

## 9. AI and replays

### 9.1 AI paths (`AI_Paths/AI_Path_<n>.dat`, loaded 0..n until one is missing; AI_Manager 0x10126010)

No header. An array of 16-byte records:

| Offset | Type | Field |
|---|---|---|
| 0 | u32 | kind |
| 4 | f32 | x |
| 8 | f32 | z |
| 12 | f32 | param |

[C] layout (all files divide by 16, all paths start at a start location and end at the finish).
[I] kind 1 = normal waypoint; kind 2 has param 0.7–1.0 and sits at jumps (jump strength?); kind 3 has
param 0 (Village Easy only). y comes from the ground (the AI code samples the terrain at x,z near
0x10126ee0). Village Easy: 33 paths, kinds {1: 8467, 2: 206, 3: 67}.

`Summary.lst`: text lines `index<TAB>time<TAB>runs` (best time in seconds, number of recorded runs;
600 = unrated). The play copy's files have changed since install (the game rewrites them).
`AI_Times_Config.txt`: `ai_minimum_time`, `ai_maximum_time` (seconds). `AI_Ratings.txt`:
`player_0 … player_4` (0..1) per-rival skill.

### 9.2 Replays (`replays/Replay_<n>.dat`, `guide.dat`) [? mostly]

Header begins `05 00 00 00`; contains a player name ("penguy"); frames hold position floats (start
position visible) at a 109-byte (0x6d) stride. Not decoded further; not needed for a track viewer.
Halfpipe/ramp courses only have `guide.dat`.

## 10. Parser results

`survey_levels.py` over the stock install: **68/68 level variants parsed, 0 failures.**

| Check | Result |
|---|---|
| Level_Data | 68/68 |
| terrain (bin + TGA + delta) | 68/68 |
| material maps L0–L3 | 64 ok, 4 missing (SPECIAL has none); every file consumed byte-exact; all patch counts as expected |
| shadow maps | 53 ok, 4 wrong size (ignored by game), 11 missing (generated by game) |
| Object_Data | 17/17 courses |
| AI paths | 9 courses with paths, all parse |

Same result on the play copy (shadow: 58 ok / 4 / 6).

## 11. Viewer recipe

1. Parse Level_Data → Resource_Config.
2. Build F (§4.2–4.4), clamp absurd values, and tessellate `y = ps·Bspline(F)(x/ps, z/ps)` (Y down; flip
   for a Y-up renderer).
3. Per vertex/texel: material map level 0 → two material ids + weight → blend the two ground textures,
   UV = world·texture_u/v.
4. Multiply by the shadow factor (§5) if the map has the expected size.
5. Place objects at `(x, ground(x,z), z) + offset`, rotate by quat, scale by uniform_scale; draw
   meshes from Object_Classes (needs the .hx/tricnf loader) or markers.
6. Sky: env cube; fog from Light_Class.

`render_topdown.py` does steps 1–5 in 2D (materials × hillshade × baked shadows, objects as markers).

## 12. Open questions

- AI record kinds 2 and 3 and `param` (trace the AI_Player consumer).
- Replay frame layout.
- Exact shadow generator conventions (why tree shadows do not follow sun_direction everywhere).
- level_inclusion_mask bit meaning; melt_height effect.
- How the Ground_2 renderer forms triangles and LOD (only needed for a faithful look).
