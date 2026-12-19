"""Top-down preview of one course: ground materials x hillshade x baked shadow map, with object
positions, fences, AI paths and start/checkpoint/finish markers. Axes in world units.

usage: python render_topdown.py <GAME_DIR> <env/type/difficulty/weather> <out.png>
       e.g.  Village/Tracks/Easy/night   Alpine/Tracks/Easy/day
Needs numpy + matplotlib (+ Pillow for the .jpg ground textures; falls back to flat colours).
"""
import sys
import os
import collections
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sslevel as S             # noqa: E402
from gamefs import GameFS       # noqa: E402

import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt  # noqa: E402

# Texture search order of HMG_3DE's resolver at "Very high / 24 Bit" (see issue #3 notes):
TEX_DIRS = ['hires/24bit/', '', 'medres/24bit/', 'lores/24bit/', 'hires/24bit/', 'vlores/24bit/',
            'medres/256/', 'lores/256/', 'hires/256/', 'vlores/256/']


def resolve_texture(fs, path):
    d, _, name = path.replace(chr(92), '/').rpartition('/')
    for sub in TEX_DIRS:
        cand = f"{d}/{sub}{name}"
        if sub.endswith('256/') and name.lower().endswith('.jpg'):
            cand = cand[:-4] + '.tga'
        p = fs.resolve(cand)
        if p:
            return p
    return None


def mean_colour(path):
    try:
        if path.lower().endswith('.tga'):
            px, _ = S.read_tga(path)
            rgb = S.tga_rgb(px)[..., :3]
        else:
            from PIL import Image
            rgb = np.asarray(Image.open(path).convert('RGB'))
        return rgb.reshape(-1, 3).mean(0) / 255.0
    except Exception:
        return None


FALLBACK = {'snow': (.92, .94, .97), 'powder': (.97, .97, 1), 'ice': (.75, .85, .95),
            'rock': (.45, .43, .42), 'asphalt': (.3, .3, .32), 'grass': (.35, .5, .25),
            'concrete': (.6, .6, .6), 'river': (.3, .45, .6), 'void': (0, 0, 0)}


def material_colours(fs, mats):
    cols = []
    for m in mats:
        name = (m.get('material_config') or {}).get('material_name', '') or m.get('material_file', '')
        tf = None
        if m.get('texture_entries'):
            tf = m['texture_entries'][0].get('texture_file')
        if not tf:
            tf = (m.get('material_config') or {}).get('texture_file')
        c = None
        p = resolve_texture(fs, tf) if tf else None
        if p:
            c = mean_colour(p)
        if c is None:
            key = next((k for k in FALLBACK if k in name.lower()), 'snow')
            c = np.array(FALLBACK[key])
        is_void = 'void' in name.lower()
        cols.append((name, np.asarray(c, float), is_void))
    return cols


def hillshade(t, sun):
    """Lambert shading of the ground with light travelling along -sun_direction (y down)."""
    Y = t.world_heights().astype(np.float64)
    Y = np.clip(Y, np.percentile(Y, 0.1) - 50, np.percentile(Y, 99.9) + 50)
    gz, gx = np.gradient(Y, t.ps)
    # surface normal pointing up (= -y in a y-down world): n ~ (gx, -1, gz)
    n = np.stack([gx, -np.ones_like(gx), gz], -1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    s = np.asarray(sun, float)
    s = s / np.linalg.norm(s)
    lam = np.clip((n * s).sum(-1), 0, 1)       # sun_direction points towards the sun
    return 0.45 + 0.55 * lam


CATS = [  # (substring, colour, label)
    ('tree', '#1b7f3a', 'trees'), ('rock', '#7a6a5a', 'rocks'), ('boulder', '#7a6a5a', None),
    ('camera', '#e040fb', 'cameras'), ('light', '#ffd400', 'lights/flares'), ('lamp', '#ffd400', None),
    ('valo', '#ffd400', None), ('streetlight', '#ffd400', None),
    ('house', '#c0392b', 'buildings'), ('hotel', '#c0392b', None), ('barn', '#c0392b', None),
    ('maja', '#c0392b', None), ('cottage', '#c0392b', None), ('station', '#c0392b', None),
]


def cat_of(name):
    n = name.lower()
    for sub, col, _ in CATS:
        if sub in n:
            return sub, col
    return 'other', '#00bcd4'


def main():
    game, lvl, out = sys.argv[1], sys.argv[2], sys.argv[3]
    fs = GameFS(game)
    want = lvl.lower()
    refs = [r for r in S.find_levels(fs) if r.name().lower() == want]
    if not refs:
        sys.exit(f"level {lvl} not found")
    ref = refs[0]
    L = S.load_level(fs, ref)
    t = L['terrain']
    ld = L['level_data']
    light = ld.segments('Light_Class')[0]
    sun = light.get('sun_direction', [-1, -1, 0])
    rc = L['resource_config']
    mscale = rc.get('material_map_scale', [2, 2, 0])

    # ---- ground colour from the material map (level 0) ------------------------------------
    cols = material_colours(fs, L['land_materials'])
    lv0 = L['material_maps'][0][2]
    W, H = int(t.width * mscale[0]), int(t.height * mscale[1])
    if lv0:
        mm = S.read_material_map(lv0)
        pal = np.array([c for _, c, _ in cols] + [np.array([1, 0, 1])] * 16)[:16]
        void = np.array([v for _, _, v in cols] + [False] * 16)[:16]
        w = mm['w0'].astype(np.float64)[..., None] / 255.0
        rgb = w * pal[mm['m0']] + (1 - w) * pal[mm['m1']]
        vmask = (w[..., 0] >= 0.5) & void[mm['m0']] | (w[..., 0] < 0.5) & void[mm['m1']]
    else:
        rgb = np.ones((t.height, t.width, 3)) * 0.93
        vmask = np.zeros(rgb.shape[:2], bool)
    # resample everything to a common grid of 1 world unit per pixel (cap size)
    sx, sz = t.world_size
    res = max(1.0, max(sx, sz) / 3200.0)
    nx, nz = int(sx / res), int(sz / res)
    xs = (np.arange(nx) + 0.5) * res
    zs = (np.arange(nz) + 0.5) * res

    def resample(img, size_x, size_z):
        hh, ww = img.shape[:2]
        jj = np.clip((xs / size_x * ww).astype(int), 0, ww - 1)
        ii = np.clip((zs / size_z * hh).astype(int), 0, hh - 1)
        return img[np.ix_(ii, jj)]
    rgb = resample(rgb, sx, sz)
    vmask = resample(vmask, sx, sz)
    hs = resample(hillshade(t, sun), sx, sz)
    sh = L['shadow']
    exp = S.expected_shadow_size(t)
    shadow_note = 'no shadow map'
    if sh is not None:
        if (sh.shape[1], sh.shape[0]) == exp:
            XX, ZZ = np.meshgrid(xs, zs)
            lightf = S.shadow_light(sh, XX, ZZ)
            shadow_note = f"shadow map {sh.shape[1]}x{sh.shape[0]}"
        else:
            lightf = np.ones((nz, nx))
            shadow_note = f"shadow map {sh.shape[1]}x{sh.shape[0]} wrong size (game ignores it)"
    else:
        lightf = np.ones((nz, nx))
    img = rgb * hs[..., None] * (0.35 + 0.65 * lightf[..., None])
    img[vmask] = img[vmask] * 0.25 + np.array([0.1, 0.0, 0.15]) * 0.75
    img = np.clip(img, 0, 1)
    # display with z horizontal (downhill to the right), x vertical
    img_t = np.transpose(img, (1, 0, 2))

    fig_w = 22
    fig_h = max(5.0, fig_w * sx / sz * 0.92 + 1.5)
    fig, ax = plt.subplots(figsize=(fig_w, fig_h), dpi=110)
    ax.imshow(img_t, extent=(0, sz, sx, 0), interpolation='bilinear')

    # ---- AI paths --------------------------------------------------------------------------
    paths = L['ai_paths']
    for k, p in enumerate(paths):
        ax.plot(p['z'], p['x'], '-', lw=0.6, color='#ff6f00', alpha=0.55,
                label='AI paths (%d)' % len(paths) if k == 0 else None)
        j = p['kind'] != 1
        if j.any():
            ax.scatter(p['z'][j], p['x'][j], s=10, c=np.where(p['kind'][j] == 2, '#d50000', '#2962ff'),
                       zorder=5, label=('AI kind 2 (red) / 3 (blue)' if k == 0 else None))

    # ---- objects ---------------------------------------------------------------------------
    objs = L['objects']
    by = collections.defaultdict(list)
    fences = []
    specials = []
    for o in objs:
        if o.name == 'Fence':
            cp = np.array(o.get('control_points', []), float)
            if len(cp):
                fences.append(cp)
            continue
        loc = o.get('loc')
        if not loc:
            continue
        if o.name in ('Start_Point', 'Finish_Point', 'Check_Point_1', 'Check_Point_2',
                      'Check_Point_3', 'Player_Start_Location'):
            specials.append((o.name, loc))
            continue
        by[cat_of(o.name)].append(loc)
    for k, cp in enumerate(fences):
        ax.plot(cp[:, 2], cp[:, 0], '-', color='#212121', lw=0.9, alpha=0.8,
                label=f'fences/splines ({len(fences)})' if k == 0 else None)
    labels_done = set()
    for (cat, col), locs in sorted(by.items(), key=lambda kv: kv[0][0]):
        a = np.array(locs)
        lab = next((l for s, c, l in CATS if s == cat and l), None) or ('other objects' if cat == 'other' else None)
        if lab in labels_done:
            lab = None
        labels_done.add(lab)
        ax.scatter(a[:, 2], a[:, 0], s=5 if cat == 'tree' else 9, c=col, marker='o' if cat != 'camera' else 'x',
                   lw=0.6 if cat == 'camera' else 0, alpha=0.9, label=lab, zorder=4)
    mk = {'Start_Point': ('#00c853', 'v', 'start'), 'Finish_Point': ('#d50000', 's', 'finish'),
          'Check_Point_1': ('#2962ff', 'D', 'checkpoints'), 'Check_Point_2': ('#2962ff', 'D', None),
          'Check_Point_3': ('#2962ff', 'D', None), 'Player_Start_Location': ('#00e5ff', '.', 'player starts')}
    done = set()
    for n, loc in specials:
        col, m, lab = mk[n]
        ax.scatter([loc[2]], [loc[0]], s=70 if m != '.' else 20, c=col, marker=m, edgecolors='k',
                   lw=0.6, zorder=6, label=lab if lab not in done else None)
        done.add(lab)

    ax.set_xlim(0, sz); ax.set_ylim(sx, 0)
    ax.set_xlabel('world z (downhill ->)')
    ax.set_ylabel('world x')
    yr = t.world_heights()
    ax.set_title(f"{ref.name()}  |  grid {t.width}x{t.height} x {t.ps:g} = {sx:.0f} x {sz:.0f} world units, "
                 f"ground y {np.nanpercentile(yr, 0.5):.0f}..{np.nanpercentile(yr, 99.5):.0f} (y down)  |  "
                 f"{shadow_note}  |  {len(objs)} objects", fontsize=10)
    ax.legend(loc='upper right', fontsize=7, ncol=4, framealpha=0.85, markerscale=1.5)
    ax.set_aspect('equal')
    fig.tight_layout()
    fig.savefig(out)
    print("wrote", out, " materials:", [(n, np.round(c, 2).tolist(), v) for n, c, v in cols])


if __name__ == '__main__':
    main()
