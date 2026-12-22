#!/usr/bin/env python3
"""Reader for Supreme Snowboarding .skn skin-weight files.

Clean-room, from the shipped data and HMG_BNI.dll
(Bone_Import::Skin_File::Skin_File @ 0x10005d50, Get_Skin @ 0x10005970,
Skin::Import @ 0x100055d0) plus HMG_3DE.dll Skin_Mesh::Skin::Import_Skin
@ 0x1001a3c0 / Set_Frame @ 0x1001a600.

Usage:
  python skn.py GAME_DIR        # parse every .skn, cross-check against the .hx
                                # meshes named in plrmshcnf.txt / menu_character_cnf.txt
  python skn.py --dump FILE.skn
"""
import os
import re
import struct
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hx  # noqa: E402


class SKNError(Exception):
    pass


class Reader:
    def __init__(self, data):
        self.d = data
        self.p = 0

    def u32(self):
        v, = struct.unpack_from("<I", self.d, self.p)
        self.p += 4
        return v

    def cstr(self):
        e = self.d.index(b"\0", self.p)
        s = self.d[self.p:e].decode("latin-1")
        self.p = e + 1
        return s


class SkinFile:
    """
    "SKIN\\0" u32 skin_count u32 bone_count
    bone_count x { u32 bone_index, char name[] \\0 }
    "SIGN\\0"
    skin_count x {
        char skin_name[] \\0
        u32 n
        n x { u32 bone, f32 x, f32 y, f32 z, f32 weight, u32 vertex }   (24 bytes)
        "SIGN\\0"
    }
    """

    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            d = f.read()
        r = Reader(d)
        if r.cstr() != "SKIN":
            raise SKNError("missing SKIN header")
        skin_count = r.u32()
        bone_count = r.u32()
        self.bones = []
        for i in range(bone_count):
            idx = r.u32()
            name = r.cstr()
            if idx != i:
                raise SKNError("bone index %d at position %d" % (idx, i))
            self.bones.append(name)
        if r.cstr() != "SIGN":
            raise SKNError("missing SIGN after bone table")
        self.skins = {}
        for _ in range(skin_count):
            name = r.cstr()
            n = r.u32()
            recs = []
            for k in range(n):
                b, x, y, z, w, v = struct.unpack_from("<I4fI", d, r.p)
                r.p += 24
                if b >= bone_count:
                    raise SKNError("bone index out of range")
                recs.append((b, (x, y, z), w, v))
            if r.cstr() != "SIGN":
                raise SKNError("missing SIGN after skin %s" % name)
            self.skins[name] = recs
        # every shipped file ends with one more "SIGN\0" (file end mark);
        # the game's reader never reads it
        self.end_sign = d[r.p:] == b"SIGN\0"
        if r.p != len(d) and not self.end_sign:
            raise SKNError("%d unexpected trailing bytes" % (len(d) - r.p))

    def vertex_weights(self, skin):
        """{vertex: [(bone, weight, offset)]}"""
        out = {}
        for b, off, w, v in self.skins[skin]:
            out.setdefault(v, []).append((b, w, off))
        return out


def parse_cfg_pairs(text):
    return re.findall(r'^\s*(\w+)\s*=\s*"?([^";\r\n]*)"?\s*;', text, re.M)


def survey(root):
    files = hx.find_files(root, ".skn")
    ok = 0
    fails = []
    for p in files:
        try:
            s = SkinFile(p)
            ok += 1
            nrec = sum(len(v) for v in s.skins.values())
            print("  %-55s bones %2d skins %d records %6d  %s" % (
                os.path.relpath(p, root), len(s.bones), len(s.skins), nrec, ",".join(s.skins)))
        except Exception as e:  # noqa
            fails.append((p, repr(e)))
    print("skn files: %d, parsed OK: %d, failed: %d" % (len(files), ok, len(fails)))
    for f in fails:
        print("  FAIL", *f)

    # Cross-check: every (mesh_file, skin_file, skin_mesh_name_lodN, skin_name_lodN)
    # quadruple from the character configs.
    checks = Counter()
    problems = []
    cfgs = [p for p in hx.find_files(root, ".txt")
            if os.path.basename(p).lower() in ("plrmshcnf.txt", "menu_character_cnf.txt")]

    def resolve(rel):
        p = os.path.join(root, rel.replace("/", os.sep))
        if os.path.exists(p):
            return p
        # case-insensitive walk (game data mixes case)
        cur = root
        for part in rel.replace("\\", "/").split("/"):
            try:
                hit = [e for e in os.listdir(cur) if e.lower() == part.lower()]
            except OSError:
                return None
            if not hit:
                return None
            cur = os.path.join(cur, hit[0])
        return cur

    for c in cfgs:
        txt = open(c, "rb").read().decode("latin-1")
        kv = parse_cfg_pairs(txt)
        d = {}
        for k, v in kv:
            d.setdefault(k.lower(), v)
        groups = []
        # per LOD: mesh_file_lodN / skin_file_lodN override mesh_file / skin_file
        for i in range(4):
            mn = d.get("skin_mesh_name_lod%d" % i)
            sn = d.get("skin_name_lod%d" % i)
            mf = d.get("mesh_file_lod%d" % i, d.get("mesh_file"))
            sf = d.get("skin_file_lod%d" % i, d.get("skin_file"))
            if mn and sn and mf and sf:
                groups.append((mf, sf, mn, sn))
        if d.get("skin_mesh_name") and d.get("skin_name"):
            groups.append((d.get("mesh_file"), d.get("skin_file"), d["skin_mesh_name"], d["skin_name"]))
        for mf, sf, mn, sn in groups:
            mp, sp = resolve(mf), resolve(sf)
            if not mp or not sp:
                checks["missing file"] += 1
                problems.append((c, mf, sf, "missing file"))
                continue
            try:
                h = hx.HXFile(mp)
                s = SkinFile(sp)
            except Exception as e:  # noqa
                checks["parse error"] += 1
                problems.append((c, mf, sf, repr(e)))
                continue
            m = h.mesh(mn)
            if m is None or sn not in s.skins:
                # the game would fail here too, but only if this LOD is used
                checks["mesh or skin name not found"] += 1
                problems.append((c, mf, sf, mn, sn, "name not found"))
                continue
            vw = s.vertex_weights(sn)
            nv = len(m.verts)
            covered = set(vw)
            if max(covered) >= nv:
                checks["vertex index out of range"] += 1
                problems.append((c, mn, sn, "vertex index >= %d" % nv))
                continue
            sums = [sum(w for _, w, _ in lst) for lst in vw.values()]
            checks["pairs checked"] += 1
            checks["all mesh vertices weighted" if len(covered) == nv else "some vertices unweighted"] += 1
            checks["weights sum to 1 (+-0.01)" if all(abs(x - 1) < 0.01 for x in sums) else "weights do not sum to 1"] += 1
            maxinf = max(len(lst) for lst in vw.values())
            checks["max influences %d" % maxinf] += 1
    print("cross-check against .hx meshes:", dict(checks))
    for p in problems[:20]:
        print("  ", p)
    return not fails


def main(argv):
    if len(argv) >= 3 and argv[1] == "--dump":
        s = SkinFile(argv[2])
        print("bones:", s.bones)
        for k, v in s.skins.items():
            print("skin %s: %d records, first %s" % (k, len(v), v[:3]))
        return 0
    if len(argv) == 2:
        return 0 if survey(argv[1]) else 1
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
