#!/usr/bin/env python3
"""Supreme Snowboarding (1999) bone formats: .skl sequences ("BONE") and .skn skins ("SKIN").

Clean-room reader written from the game's own loader, HMG_BNI.dll ("Bone_Import"):
  Sequence::Import @ 0x10001120, Hierarchy::Import @ 0x10003e60, Skin_File::Skin_File @ 0x10005d50.

Usage:
  python skl.py GAME_DIR                 # parse every .skl/.skn below GAME_DIR, print stats
  python skl.py GAME_DIR --dump FILE     # dump one file (path relative to GAME_DIR or absolute)
  python skl.py GAME_DIR --plot OUT.png SKL [TIME ...] [--skin SKN] [--hier DEF_SKL]
                                         # stick figure + optional skinned vertices (needs matplotlib)

Library use:  seq = read_skl(path); pose = seq.sample(t); world = seq.world(pose)
Stdlib only for parsing; numpy/matplotlib only for --plot.
"""
import math
import os
import struct
import sys

END_SIGN = b"SIGN"


class Reader:
    def __init__(self, data, name=""):
        self.d, self.p, self.name = data, 0, name

    def cstr(self):
        e = self.d.index(b"\0", self.p)
        s = self.d[self.p:e]
        self.p = e + 1
        return s.decode("latin-1")

    def u32(self):
        v = struct.unpack_from("<I", self.d, self.p)[0]
        self.p += 4
        return v

    def f32(self, n=1):
        v = struct.unpack_from("<%df" % n, self.d, self.p)
        self.p += 4 * n
        return v if n > 1 else v[0]

    def expect(self, tag):
        s = self.cstr()
        if s != tag:
            raise ValueError("%s: expected %r at 0x%x, got %r" % (self.name, tag, self.p, s))


# ---------------------------------------------------------------- math (column vectors, row-major 3x3)
def rot_zyx(rz, ry, rx):
    """HMG_HTL_2!M3x3_S_S_S_Rot_ZYX(m, rz, ry, rx) = Rz(rz) * Ry(ry) * Rx(rx)."""
    ca, sa = math.cos(rz), math.sin(rz)
    cb, sb = math.cos(ry), math.sin(ry)
    cc, sc = math.cos(rx), math.sin(rx)
    return [ca * cb, ca * sb * sc - sa * cc, ca * sb * cc + sa * sc,
            sa * cb, sa * sb * sc + ca * cc, sa * sb * cc - ca * sc,
            -sb, cb * sc, cb * cc]


def mat_to_quat(m):
    """HMG_BNI 0x10005230 (w,x,y,z). The game only uses the w>0 branch; we add the others for safety."""
    tr = m[0] + m[4] + m[8]
    if tr > 0:
        s = math.sqrt(tr + 1.0)
        w = 0.5 * s
        k = 0.5 / s
        return (w, (m[7] - m[5]) * k, (m[2] - m[6]) * k, (m[3] - m[1]) * k)
    i = max(range(3), key=lambda j: m[4 * j])
    j, k_ = (i + 1) % 3, (i + 2) % 3
    s = math.sqrt(m[4 * i] - m[4 * j] - m[4 * k_] + 1.0)
    q = [0.0] * 4
    q[1 + i] = 0.5 * s
    s = 0.5 / s
    q[0] = (m[3 * k_ + j] - m[3 * j + k_]) * s
    q[1 + j] = (m[3 * j + i] + m[3 * i + j]) * s
    q[1 + k_] = (m[3 * k_ + i] + m[3 * i + k_]) * s
    return tuple(q)


def quat_to_mat(q):
    """HMG_BNI 0x100053b0."""
    w, x, y, z = q
    return [1 - 2 * y * y - 2 * z * z, 2 * x * y - 2 * w * z, 2 * x * z + 2 * w * y,
            2 * x * y + 2 * w * z, 1 - 2 * x * x - 2 * z * z, 2 * y * z - 2 * w * x,
            2 * x * z - 2 * w * y, 2 * y * z + 2 * w * x, 1 - 2 * x * x - 2 * y * y]


def mm(a, b):
    return [sum(a[3 * r + k] * b[3 * k + c] for k in range(3)) for r in range(3) for c in range(3)]


def mv(a, v):
    return [a[3 * r] * v[0] + a[3 * r + 1] * v[1] + a[3 * r + 2] * v[2] for r in range(3)]


def nlerp(q0, q1, t):
    """Sequence::Get_Frame_Time @ 0x10002e40: hemisphere fix, lerp, renormalise."""
    if sum(a * b for a, b in zip(q0, q1)) < 0:
        t1 = -t
    else:
        t1 = t
    q = [a * (1 - t) + b * t1 for a, b in zip(q0, q1)]
    n = math.sqrt(sum(c * c for c in q)) or 1.0
    return tuple(c / n for c in q)


# ---------------------------------------------------------------- .skl
class Bone:
    __slots__ = ("name", "parent", "flag", "times", "rot", "pos")


class Sequence:
    def __init__(self):
        self.length = 0.0
        self.bones = []

    @property
    def names(self):
        return [b.name for b in self.bones]

    hierarchy = None  # optional {bone name: parent name} from the def_skl file (what the game uses)

    def parent_index(self, i):
        p = self.bones[i].parent
        if self.hierarchy is not None:
            p = self.hierarchy.get(self.bones[i].name, "")
        for j, b in enumerate(self.bones):
            if b.name == p:
                return j
        return -1

    def sample(self, t):
        """Local pose at time t (clamped to [0, length]): list of (quat, offset)."""
        t = min(max(t, 0.0), self.length)
        pose = []
        for b in self.bones:
            ts = b.times
            i = 0
            while i < len(ts) - 2 and ts[i + 1] < t:
                i += 1
            span = ts[i + 1] - ts[i]
            u = (t - ts[i]) / span if span > 0 else 0.0
            u = min(max(u, 0.0), 1.0)
            q = nlerp(mat_to_quat(rot_zyx(*b.rot[i][::-1])), mat_to_quat(rot_zyx(*b.rot[i + 1][::-1])), u)
            p = [a + (c - a) * u for a, c in zip(b.pos[i], b.pos[i + 1])]
            pose.append((q, p))
        return pose

    def world(self, pose, drop_root_translation=False):
        """Frame update @ 0x100033e0: W_i = W_parent * [R_i | t_i]; returns [(R, t)]."""
        out = [None] * len(self.bones)
        par = [self.parent_index(i) for i in range(len(self.bones))]

        def get(i):
            if out[i] is None:
                R = quat_to_mat(pose[i][0])
                t = list(pose[i][1])
                if par[i] < 0:
                    if drop_root_translation:
                        t = [0.0, 0.0, 0.0]
                    out[i] = (R, t)
                else:
                    PR, Pt = get(par[i])
                    out[i] = (mm(PR, R), [a + b for a, b in zip(mv(PR, t), Pt)])
            return out[i]

        for i in range(len(self.bones)):
            get(i)
        return out


def read_skl(path):
    data = open(path, "rb").read()
    r = Reader(data, path)
    r.expect("BONE")
    count = r.u32()
    seq = Sequence()
    seq.length = r.f32()
    r.expect("SIGN")
    for _ in range(count):
        b = Bone()
        b.name = r.cstr()
        b.parent = r.cstr()
        n = r.u32()
        b.flag = r.u32()
        if n < 2:
            raise ValueError("%s: bone %r has %d keys (loader requires >1)" % (path, b.name, n))
        b.times, b.rot, b.pos = [], [], []
        for _k in range(n):
            t, rx, ry, rz, px, py, pz = r.f32(7)
            b.times.append(t)
            b.rot.append((rx, ry, rz))
            b.pos.append((px, py, pz))
        r.expect("SIGN")
        seq.bones.append(b)
    r.expect("SIGN")
    seq.trailing = len(data) - r.p
    return seq


# ---------------------------------------------------------------- .skn
class Skin:
    __slots__ = ("name", "influences")  # influences: (bone, (x,y,z) in bone space, weight, vertex)


def read_skn(path):
    data = open(path, "rb").read()
    r = Reader(data, path)
    r.expect("SKIN")
    nskins = r.u32()
    nbones = r.u32()
    bones = []
    for _ in range(nbones):
        idx = r.u32()
        bones.append((idx, r.cstr()))
    r.expect("SIGN")
    skins = []
    for _ in range(nskins):
        s = Skin()
        s.name = r.cstr()
        n = r.u32()
        s.influences = []
        for _k in range(n):
            bone, x, y, z, w, vtx = struct.unpack_from("<I4fI", data, r.p)
            r.p += 24
            s.influences.append((bone, (x, y, z), w, vtx))
        r.expect("SIGN")
        skins.append(s)
    if r.p < len(data):
        r.expect("SIGN")  # every shipped file ends with one more SIGN marker (not read by the game)
    return {"bones": bones, "skins": skins, "trailing": len(data) - r.p}


# ---------------------------------------------------------------- CLI
def walk(root, ext):
    for dp, dn, fn in os.walk(root):
        dn[:] = sorted(d for d in dn if not d.startswith("_"))
        for f in sorted(fn):
            if f.lower().endswith(ext):
                yield os.path.join(dp, f)


def survey(root):
    ok = fail = 0
    skel = {}
    keys = []
    lengths = []
    flags = {}
    dts = set()
    for p in walk(root, ".skl"):
        try:
            s = read_skl(p)
        except Exception as e:  # noqa
            fail += 1
            print("FAIL", os.path.relpath(p, root), e)
            continue
        ok += 1
        sig = tuple((b.name, b.parent) for b in s.bones)
        skel.setdefault(sig, []).append(os.path.relpath(p, root))
        nk = {len(b.times) for b in s.bones}
        keys.append(max(nk))
        lengths.append(s.length)
        for b in s.bones:
            k = ("first bone" if b is s.bones[0] else "other bones", b.flag)
            flags[k] = flags.get(k, 0) + 1
            if len(b.times) > 1:
                dts.add(round(b.times[1] - b.times[0], 4))
        if len(nk) != 1:
            print("  note: per-bone key counts differ in", os.path.relpath(p, root), sorted(nk))
        if abs(s.bones[0].times[-1] - s.length) > 1e-3:
            print("  note: last key %.3f != length %.3f in %s" % (s.bones[0].times[-1], s.length, p))
        if s.trailing:
            print("  note: %d trailing bytes in %s" % (s.trailing, p))
    print(".skl: %d ok, %d failed" % (ok, fail))
    print("  keys/bone: min %d max %d; length s: min %.2f max %.2f; key spacing(s): %s"
          % (min(keys), max(keys), min(lengths), max(lengths), sorted(dts)))
    print("  per-bone u32 flag (bone, value): count =", flags)
    for i, (sig, files) in enumerate(skel.items()):
        dirs = sorted({os.path.dirname(f) for f in files})
        print("  bone-list variant #%d: %d bones, %d files, dirs %s%s" % (
            i, len(sig), len(files), dirs, "  " + ", ".join(files) if len(files) < 3 else ""))
    ok = fail = 0
    for p in walk(root, ".skn"):
        try:
            k = read_skn(p)
        except Exception as e:  # noqa
            fail += 1
            print("FAIL", os.path.relpath(p, root), e)
            continue
        ok += 1
        desc = []
        for s in k["skins"]:
            nv = len({v for _, _, _, v in s.influences})
            wsum = {}
            for b, _, w, v in s.influences:
                wsum[v] = wsum.get(v, 0) + w
            bad = sum(1 for v in wsum.values() if abs(v - 1) > 0.02)
            maxinf = max(list({v: 0 for v in wsum}.values()) or [0])
            cnt = {}
            for _, _, _, v in s.influences:
                cnt[v] = cnt.get(v, 0) + 1
            desc.append("%s(%d infl, %d verts, max %d/vert%s)" % (
                s.name, len(s.influences), nv, max(cnt.values()), ", %d w!=1" % bad if bad else ""))
        print("  %-36s bones=%d %s%s" % (os.path.relpath(p, root), len(k["bones"]), " ".join(desc),
                                         " trailing=%d" % k["trailing"] if k["trailing"] else ""))
    print(".skn: %d ok, %d failed" % (ok, fail))


def dump(path):
    if path.lower().endswith(".skn"):
        k = read_skn(path)
        print("bones:", k["bones"])
        for s in k["skins"]:
            print("skin", s.name, len(s.influences))
            for x in s.influences[:12]:
                print("   ", x)
        return
    s = read_skl(path)
    print("length %.3f s, %d bones" % (s.length, len(s.bones)))
    for i, b in enumerate(s.bones):
        print("%2d %-18s parent=%-18s keys=%3d flag=%d rot0=(%s) pos0=(%s)" % (
            i, b.name, b.parent, len(b.times), b.flag,
            ", ".join("%.3f" % v for v in b.rot[0]), ", ".join("%.2f" % v for v in b.pos[0])))


def skin_vertices(seq, world, skn, skin_index=0):
    """v = sum_i w_i * (R_bone_i * p_i + t_bone_i); bones matched by name (.skn bone table)."""
    names = [n for _, n in skn["bones"]]
    idx = {b.name: i for i, b in enumerate(seq.bones)}
    verts = {}
    for bone, p, w, v in skn["skins"][skin_index].influences:
        R, t = world[idx[names[bone]]]
        q = mv(R, p)
        acc = verts.setdefault(v, [0.0, 0.0, 0.0])
        for j in range(3):
            acc[j] += w * (q[j] + t[j])
    return verts


def plot(out, path, times, skin=None, hier=None):
    """Side (x/z) and front (y/z) stick figures; optional skinned vertex cloud from a .skn."""
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    s = read_skl(path)
    if hier:
        h = read_skl(hier)
        s.hierarchy = {b.name: b.parent for b in h.bones}
    times = times or [0.0]
    skn = read_skn(skin) if skin else None
    fig, axs = plt.subplots(2, len(times), figsize=(3.6 * len(times), 7.2), squeeze=False)
    par = [s.parent_index(i) for i in range(len(s.bones))]
    for k, t in enumerate(times):
        W = s.world(s.sample(t))
        verts = skin_vertices(s, W, skn) if skn else {}
        for row, (i0, i1, lab) in enumerate([(0, 2, "x/z"), (1, 2, "y/z")]):
            ax = axs[row][k]
            if verts:
                ax.scatter([v[i0] for v in verts.values()], [v[i1] for v in verts.values()], s=2, c="#aaaaaa")
            for i, p in enumerate(par):
                if p < 0 or s.bones[p].name == "Bip01":
                    continue
                a, b = W[p][1], W[i][1]
                n = s.bones[i].name
                col = "#c0392b" if " L " in n else "#2471a3" if " R " in n else "#222222"
                ax.plot([a[i0], b[i0]], [a[i1], b[i1]], color=col, lw=1.8)
            ax.set_aspect("equal")
            ax.set_title("%s t=%.2fs [%s]" % (os.path.basename(path), t, lab), fontsize=8)
    fig.tight_layout()
    fig.savefig(out, dpi=80)
    print("wrote", out)


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    root = argv[1]
    if len(argv) >= 4 and argv[2] == "--dump":
        p = argv[3] if os.path.isabs(argv[3]) else os.path.join(root, argv[3])
        dump(p)
    elif len(argv) >= 5 and argv[2] == "--plot":
        rest = argv[5:]
        opts = {}
        for key in ("--skin", "--hier"):
            if key in rest:
                j = rest.index(key)
                v = rest[j + 1]
                opts[key[2:]] = v if os.path.isabs(v) else os.path.join(root, v)
                del rest[j:j + 2]
        p = argv[4] if os.path.isabs(argv[4]) else os.path.join(root, argv[4])
        plot(argv[3], p, [float(x) for x in rest], **opts)
    else:
        survey(root)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
