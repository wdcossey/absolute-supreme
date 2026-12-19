"""Supreme Snowboarding (Housemarque, 1999) level loader -- clean-room, from the shipped data and
the game's binaries (Supreme_Game.dll). Python 3 + numpy.

Everything here reads the player's own game folder; nothing is bundled.

World coordinate convention (confirmed, see formats-levels.md):
  * x, z horizontal; y is DOWN (larger y = lower). Start gates have the smallest y on a course.
  * The terrain grid is row-major [z][x]; grid cell (i, j) sits at world (x = j*ps, z = i*ps),
    ps = height_map_pixel_size.
  * World height of the ground: y(x, z) = ps * Bspline(F)(x/ps, z/ps), where F is the final grid
    (binary map * binary_map_scale, or TGA profile+detail, minus height_delta) and Bspline is the
    uniform cubic B-spline the game uses (control points floor(p-2) .. floor(p-2)+3).
"""
import os
import struct
import numpy as np

try:
    from . import hmcfg
    from .gamefs import GameFS
except ImportError:  # run as plain scripts
    import hmcfg
    from gamefs import GameFS


# ----------------------------------------------------------------------------------------------
# Level discovery
# ----------------------------------------------------------------------------------------------

class LevelRef:
    """One playable variant: Data/Levels/<env>/<type>/<difficulty>/<weather>/Level_Data.txt."""

    def __init__(self, fs, env, typ, diff, weather):
        self.fs, self.env, self.type, self.diff, self.weather = fs, env, typ, diff, weather

    @property
    def course_dir(self):
        return f"Data/Levels/{self.env}/{self.type}/{self.diff}"

    @property
    def level_data(self):
        return f"{self.course_dir}/{self.weather}/Level_Data.txt"

    @property
    def object_data(self):
        return f"{self.course_dir}/Object_Data.txt"

    def name(self):
        return f"{self.env}/{self.type}/{self.diff}/{self.weather}"

    def __repr__(self):
        return f"LevelRef({self.name()})"


def find_levels(fs):
    """All Level_Data.txt variants under Data/Levels, as LevelRef (real on-disk case kept)."""
    out = []
    base = fs.resolve("Data/Levels")
    if not base:
        return out
    for env in sorted(os.listdir(base)):
        pe = os.path.join(base, env)
        if not os.path.isdir(pe):
            continue
        for typ in sorted(os.listdir(pe)):
            pt = os.path.join(pe, typ)
            if not os.path.isdir(pt):
                continue
            for diff in sorted(os.listdir(pt)):
                pd = os.path.join(pt, diff)
                if not os.path.isdir(pd):
                    continue
                for w in sorted(os.listdir(pd)):
                    pw = os.path.join(pd, w)
                    if os.path.isdir(pw) and any(n.lower() == 'level_data.txt' for n in os.listdir(pw)):
                        out.append(LevelRef(fs, env, typ, diff, w))
    return out


# ----------------------------------------------------------------------------------------------
# Small binary readers
# ----------------------------------------------------------------------------------------------

def read_float_grid(path):
    """height map .bin / height_delta.bin: uint32 width, uint32 height, then width*height
    little-endian float32, row-major (row = z). Returns float32 array [height, width]."""
    with open(path, 'rb') as f:
        b = f.read()
    w, h = struct.unpack_from('<II', b, 0)
    if len(b) != 8 + 4 * w * h:
        raise ValueError(f"{path}: size {len(b)} != 8+4*{w}*{h}")
    return np.frombuffer(b, '<f4', w * h, 8).reshape(h, w).astype(np.float32)


def read_tga(path):
    """Minimal TGA reader (types 1, 2, 3, 9, 10, 11; 8/16/24/32 bpp).
    Returns (pixels uint8 [h, w, c] top-down as displayed, header dict).
    Channel order is the file's (BGR[A]) -- index 0 is blue, as the game reads byte 0.
    NOTE: the game's own loader (Supreme_Game.dll 0x101205c0) ALWAYS flips rows, ignoring the
    descriptor's origin bit. Every shipped heightmap TGA is bottom-up (bit 5 clear), so the result
    is the same as a standards-compliant reader; we follow the standard and record the bit."""
    with open(path, 'rb') as f:
        b = f.read()
    idlen, cmtype, itype = b[0], b[1], b[2]
    cmfirst, cmlen, cmbits = struct.unpack_from('<HHB', b, 3)
    w, h, bpp, desc = struct.unpack_from('<HHBB', b, 12)
    o = 18 + idlen
    pal = None
    if cmtype:
        cb = (cmbits + 7) // 8
        pal = np.frombuffer(b, np.uint8, cmlen * cb, o).reshape(cmlen, cb)
        o += cmlen * cb
    bypp = (bpp + 7) // 8
    n = w * h
    if itype in (1, 2, 3):
        data = np.frombuffer(b, np.uint8, n * bypp, o)
    elif itype in (9, 10, 11):
        out = bytearray()
        need = n * bypp
        while len(out) < need:
            c = b[o]; o += 1
            cnt = (c & 0x7f) + 1
            if c & 0x80:
                out += b[o:o + bypp] * cnt; o += bypp
            else:
                out += b[o:o + cnt * bypp]; o += cnt * bypp
        data = np.frombuffer(bytes(out[:need]), np.uint8)
    else:
        raise ValueError(f"{path}: unsupported TGA type {itype}")
    px = data.reshape(h, w, bypp)
    if itype in (1, 9) and pal is not None:
        px = pal[px[..., 0].astype(int) - cmfirst]
    if not (desc & 0x20):          # bottom-up storage -> flip to top-down
        px = px[::-1]
    if desc & 0x10:                # right-to-left
        px = px[:, ::-1]
    return np.ascontiguousarray(px), dict(type=itype, width=w, height=h, bpp=bpp,
                                          descriptor=desc, top_down=bool(desc & 0x20))


def tga_rgb(px):
    """BGR(A) -> RGB(A) for display."""
    if px.shape[2] >= 3:
        return px[..., [2, 1, 0] + ([3] if px.shape[2] == 4 else [])]
    return np.repeat(px, 3, axis=2)


# ----------------------------------------------------------------------------------------------
# Terrain
# ----------------------------------------------------------------------------------------------

def _bilinear_byte(img, u, v):
    """Supreme_Game.dll 0x10121130: bilinear sample of channel 0 at normalised (u, v) in [0,1)."""
    h, w = img.shape[:2]
    fx = w * u
    fz = h * v
    ix = np.floor(fx).astype(int)
    iz = np.floor(fz).astype(int)
    tx = fx - ix
    tz = fz - iz
    edge_x = ix == w - 1
    ix = np.where(edge_x, ix - 1, ix); tx = np.where(edge_x, 1.0, tx)
    edge_z = iz == h - 1
    iz = np.where(edge_z, iz - 1, iz); tz = np.where(edge_z, 1.0, tz)
    c = img[..., 0].astype(np.float64)
    a = c[iz, ix] + (c[iz, ix + 1] - c[iz, ix]) * tx
    bb = c[iz + 1, ix] + (c[iz + 1, ix + 1] - c[iz + 1, ix]) * tx
    return a + (bb - a) * tz


class Terrain:
    """Final height grid F[z][x] (grid units) plus the parameters to turn it into world space."""

    def __init__(self, F, ps, source, raw=None, delta=None):
        self.F = F                      # float32 [h, w]
        self.ps = float(ps)             # world units per grid cell (height_map_pixel_size)
        self.source = source            # 'binary' or 'tga'
        self.raw = raw
        self.delta = delta

    @property
    def width(self):
        return self.F.shape[1]

    @property
    def height(self):
        return self.F.shape[0]

    @property
    def world_size(self):
        """(size_x, size_z) in world units = grid size * pixel size (Ground_Resource +4/+8)."""
        return self.width * self.ps, self.height * self.ps

    def world_heights(self):
        """Per-vertex world y (down-positive) on the grid, i.e. ps*F, without B-spline smoothing.
        Good enough for previews; use sample() for exact ground contact."""
        return self.F * self.ps

    def sample(self, x, z):
        """Exact game ground height (world y, down-positive) at world (x, z).
        Port of Supreme_Game.dll 0x100c8e30 (uniform cubic B-spline, edge-clamped) times ps
        (the caller multiplies, e.g. 0x1004ab60)."""
        x = np.asarray(x, np.float64); z = np.asarray(z, np.float64)
        px = x / self.ps - 2.0
        pz = z / self.ps - 2.0
        ix = np.floor(px).astype(int); iz = np.floor(pz).astype(int)
        tx = px - ix; tz = pz - iz

        def w(t):
            t2 = t * t; t3 = t2 * t
            return [(1 - t) ** 3 / 6, (3 * t3 - 6 * t2 + 4) / 6, (-3 * t3 + 3 * t2 + 3 * t + 1) / 6, t3 / 6]
        wx = w(tx); wz = w(tz)
        H, W = self.F.shape
        acc = 0.0
        for a in range(4):
            zi = np.clip(iz + a, 0, H - 1)
            row = 0.0
            for c in range(4):
                xi = np.clip(ix + c, 0, W - 1)
                row = row + wx[c] * self.F[zi, xi]
            acc = acc + wz[a] * row
        return acc * self.ps


def load_terrain(fs, rc):
    """Build the terrain from a parsed Resource_Config.txt segment (root).
    Port of Ground_Resource load (Supreme_Game.dll 0x100b9ac0 -> 0x100b9760, 0x100ba650)."""
    ps = float(rc.get('height_map_pixel_size', 1))
    bmf = rc.get('binary_map_file', '')
    if bmf:
        p = fs.resolve(bmf)
        if not p:
            raise FileNotFoundError(bmf)
        raw = read_float_grid(p) * np.float32(rc.get('binary_map_scale', 1))
        source = 'binary'
    else:
        hm = rc.get('height_map_file', '')
        p = fs.resolve(hm)
        if not p:
            raise FileNotFoundError(f"height_map_file {hm!r}")
        detail, hdr = read_tga(p)
        h, w = detail.shape[:2]
        raw = np.zeros((h, w), np.float64)
        pr = rc.get('profile_map_range', [0, -500, 0])
        pm = rc.get('profile_map_file', '')
        if pm:
            pp = fs.resolve(pm)
            if not pp:
                raise FileNotFoundError(f"profile_map_file {pm!r}")
            prof, _ = read_tga(pp)
            jj, ii = np.meshgrid(np.arange(w) / w, np.arange(h) / h)
            raw += _bilinear_byte(prof, jj, ii) * ((pr[1] - pr[0]) / 255.0) + pr[0]
        hr = rc.get('height_map_range', [0, -50, 0])
        raw += detail[..., 0].astype(np.float64) * ((hr[1] - hr[0]) / 255.0) + hr[0]
        raw = raw.astype(np.float32)
        source = 'tga'
    h, w = raw.shape
    if w % 32 or h % 32:
        raise ValueError(f"height map {w}x{h} is not a multiple of 32 (game throws)")
    delta = None
    df = rc.get('height_map_delta_file', 'height_delta.bin')
    dp = fs.resolve(df) if df else None
    F = raw
    if dp:
        delta = read_float_grid(dp)
        if delta.shape != raw.shape:
            raise ValueError(f"delta {delta.shape} != map {raw.shape}")   # game throws too
        F = raw - delta
    return Terrain(F, ps, source, raw, delta)


# ----------------------------------------------------------------------------------------------
# Shadow map
# ----------------------------------------------------------------------------------------------

def read_shadow(path):
    """shadow.qua.bin: uint32 version (=1), uint32 width, uint32 height, width*height bytes,
    row-major (row = z). 0 = lit, 255 = fully shadowed. Returns (version, array[h, w])."""
    with open(path, 'rb') as f:
        b = f.read()
    ver, w, h = struct.unpack_from('<III', b, 0)
    if len(b) != 12 + w * h:
        raise ValueError(f"{path}: size {len(b)} != 12+{w}*{h}")
    return ver, np.frombuffer(b, np.uint8, w * h, 12).reshape(h, w)


def expected_shadow_size(terrain):
    """The game sizes the shadow map as trunc(grid_w*ps*0.5) x trunc(grid_h*ps*0.5)
    (0x10047af0), i.e. 2 world units per texel. A file with other dimensions is ignored
    (all-lit) by the loader."""
    return int(terrain.width * terrain.ps * 0.5), int(terrain.height * terrain.ps * 0.5)


def shadow_light(shadow, x, z):
    """Port of 0x10048010: light factor 1 - (sum of 2x2 texels)/1024 at world (x, z).
    Texel index = round(world * 0.5) (FISTP, round-to-nearest). Outside -> 0 (sic, the constant
    at 0x10163a18 is 0.0)."""
    h, w = shadow.shape
    u = np.rint(np.asarray(x) * 0.5).astype(int)
    v = np.rint(np.asarray(z) * 0.5).astype(int)
    ok = (u >= 0) & (u < w - 1) & (v >= 0) & (v < h - 1)
    uc = np.clip(u, 0, w - 2); vc = np.clip(v, 0, h - 2)
    s = (shadow[vc, uc].astype(int) + shadow[vc, uc + 1] + shadow[vc + 1, uc] + shadow[vc + 1, uc + 1])
    return np.where(ok, 1.0 - s / 1024.0, 0.0)


# ----------------------------------------------------------------------------------------------
# Material map (Material_Map.bin, .bin1, .bin2, .bin3)
# ----------------------------------------------------------------------------------------------

PATCH = 16          # texels per patch side (N_..._Patch<16>)
PATCH_TYPES = {0: 'Material_1_Patch', 1: 'Constant_2_Material_Patch',
               2: 'Constant_2_Material_Inconstant_Blend', 3: 'Unpacked_2_Material_Patch'}


def read_material_map(path):
    """Decode one material map file into per-texel arrays.
    Layout: uint32 patches_x, uint32 patches_z, then patches_x*patches_z patches, row-major.
    Each patch: uint32 type, then
      0: nothing                         -> every texel: material 0, weight 255
      1: u8 w0, u8 w1, u8 m0, u8 m1      -> constant for all 256 texels
      2: u8 mA, u8 mB, u8 t[256]         -> t>0: w0=t, m0=mA, m1=mB; t==0: fully mB
      3: u8 t[256], u8 packed[256]       -> w0=t, m0=packed&15, m1=packed>>4
    Texel colour = (w0*tex[m0] + (255-w0)*tex[m1]) / 255  (w1 is 255-w0 in types 2/3).
    Texel index inside a patch = row*16 + col (row = z).  Returns dict with arrays
    w0, m0, m1 of shape [pz*16, px*16] (uint8) and patch type counts."""
    with open(path, 'rb') as f:
        b = f.read()
    px, pz = struct.unpack_from('<II', b, 0)
    o = 8
    W, H = px * PATCH, pz * PATCH
    w0 = np.empty((H, W), np.uint8); m0 = np.empty((H, W), np.uint8); m1 = np.empty((H, W), np.uint8)
    types = np.empty((pz, px), np.uint8)
    for k in range(px * pz):
        t, = struct.unpack_from('<I', b, o); o += 4
        r, c = divmod(k, px)
        sl = (slice(r * PATCH, (r + 1) * PATCH), slice(c * PATCH, (c + 1) * PATCH))
        if t == 0:
            w0[sl] = 255; m0[sl] = 0; m1[sl] = 0
        elif t == 1:
            a, _w1, ma, mb = b[o:o + 4]; o += 4
            w0[sl] = a; m0[sl] = ma; m1[sl] = mb
        elif t == 2:
            ma, mb = b[o], b[o + 1]
            tt = np.frombuffer(b, np.uint8, 256, o + 2).reshape(16, 16); o += 258
            zero = tt == 0
            w0[sl] = np.where(zero, 255, tt)
            m0[sl] = np.where(zero, mb, ma)
            m1[sl] = np.where(zero, ma, mb)
        elif t == 3:
            tt = np.frombuffer(b, np.uint8, 256, o).reshape(16, 16)
            pk = np.frombuffer(b, np.uint8, 256, o + 256).reshape(16, 16); o += 512
            w0[sl] = tt; m0[sl] = pk & 15; m1[sl] = pk >> 4
        else:
            raise ValueError(f"{path}: illegal patch id {t} at patch {k}")
        types[r, c] = t
    if o != len(b):
        raise ValueError(f"{path}: {len(b) - o} trailing bytes")
    return dict(patches=(px, pz), w0=w0, m0=m0, m1=m1, types=types,
                type_counts={PATCH_TYPES[i]: int((types == i).sum()) for i in range(4)})


def material_map_paths(fs, rc):
    """Level 0 is material_binary_map itself; mip levels append '1', '2', '3' (0x100c5c80 builds
    the name as path + str(level) for level > 0)."""
    base = rc.get('material_binary_map', '')
    out = []
    for lv in range(4):
        rel = base + (str(lv) if lv else '')
        p = fs.resolve(rel) if base else None
        out.append((lv, rel, p))
    return out


def load_land_materials(fs, path_rel):
    """Land_Materials.txt -> list (index = material id used by the material map) of dicts:
    material_file, blend_map, textures, texture_file(s), plus the Material_Config contents."""
    p = fs.resolve(path_rel)
    if not p:
        raise FileNotFoundError(path_rel)
    root = hmcfg.parse_file(p)
    mats = []
    for e in root.segments('Material_Entry'):
        ce = e.segments('Config_Entry')
        d = dict(ce[0].as_dict()) if ce else {}
        d['texture_entries'] = [t.as_dict() for t in e.segments('Texture_Entry')]
        mf = d.get('material_file')
        if mf:
            mp = fs.resolve(mf)
            d['material_config'] = hmcfg.parse_file(mp).as_dict() if mp else None
        mats.append(d)
    return mats


# ----------------------------------------------------------------------------------------------
# AI paths
# ----------------------------------------------------------------------------------------------

AI_REC = np.dtype([('kind', '<u4'), ('x', '<f4'), ('z', '<f4'), ('param', '<f4')])


def read_ai_path(path):
    """AI_Path_<n>.dat: array of 16-byte records {u32 kind, f32 x, f32 z, f32 param}."""
    b = open(path, 'rb').read()
    if len(b) % 16:
        raise ValueError(f"{path}: size {len(b)} not a multiple of 16")
    return np.frombuffer(b, AI_REC)


def read_summary(path):
    """Summary.lst: lines 'index<TAB>time<TAB>runs'. 600 = unrated."""
    rows = []
    for line in open(path, 'r', encoding='latin-1'):
        parts = line.split()
        if len(parts) >= 3:
            rows.append((int(parts[0]), float(parts[1]), int(parts[2])))
    return rows


def load_ai_paths(fs, course_dir):
    """AI_Path_0.dat, AI_Path_1.dat, ... until one is missing (AI_Manager 0x10126010)."""
    paths = []
    n = 0
    while True:
        p = fs.resolve(f"{course_dir}/AI_Paths/AI_Path_{n}.dat")
        if not p:
            break
        paths.append(read_ai_path(p))
        n += 1
    sp = fs.resolve(f"{course_dir}/AI_Paths/Summary.lst")
    return paths, (read_summary(sp) if sp else None)


# ----------------------------------------------------------------------------------------------
# Objects
# ----------------------------------------------------------------------------------------------

def load_objects(fs, rel):
    p = fs.resolve(rel)
    if not p:
        raise FileNotFoundError(rel)
    return hmcfg.parse_file(p).segments()


def quat_to_matrix(q):
    """Object_Data 'quat = {w,{x,y,z}}' -> 3x3 rotation (column vectors, standard Hamilton).
    Inferred convention; see the spec."""
    w, (x, y, z) = q[0], q[1]
    n = (w * w + x * x + y * y + z * z) ** 0.5 or 1.0
    w, x, y, z = w / n, x / n, y / n, z / n
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


# ----------------------------------------------------------------------------------------------
# One-stop loader
# ----------------------------------------------------------------------------------------------

def load_level(fs, ref, want=('terrain', 'shadow', 'materials', 'objects', 'ai')):
    """Load everything a track viewer needs for one LevelRef. Returns a dict."""
    out = {'ref': ref}
    ld = hmcfg.parse_file(fs.resolve(ref.level_data))
    out['level_data'] = ld
    gm = (ld.segments('Ground_Mesh_Resource') or [None])[0]
    rc_rel = gm.get('ground_resource_file') if gm else None
    out['resource_config_path'] = rc_rel
    rcp = fs.resolve(rc_rel) if rc_rel else None
    if rcp:
        rc = hmcfg.parse_file(rcp)
    elif gm is not None and gm.get('height_map_pixel_size') is not None:
        rc = gm                      # SPECIAL: resource keys inline (old format)
    else:
        raise FileNotFoundError(f"ground_resource_file {rc_rel!r}")
    out['resource_config'] = rc
    if 'terrain' in want:
        out['terrain'] = load_terrain(fs, rc)
    if 'shadow' in want:
        lc = (ld.segments('Light_Class') or [None])[0]
        sm = lc.get('shadow_map_file', 'Shadow_Map.qua') if lc else 'Shadow_Map.qua'
        sp = fs.resolve(sm + '.bin')
        out['shadow_path'] = sm + '.bin'
        out['shadow'] = read_shadow(sp)[1] if sp else None
    if 'materials' in want:
        out['material_maps'] = material_map_paths(fs, rc)
        mf = rc.get('materials_file')
        out['land_materials'] = load_land_materials(fs, mf) if mf else []
    if 'objects' in want:
        out['objects'] = load_objects(fs, ref.object_data) if fs.resolve(ref.object_data) else []
    if 'ai' in want:
        out['ai_paths'], out['ai_summary'] = load_ai_paths(fs, ref.course_dir)
    return out
