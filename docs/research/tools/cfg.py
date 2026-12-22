#!/usr/bin/env python3
"""Mesh/material config reader and cross-checker for Supreme Snowboarding.

Parses the engine's text config syntax (key = value; name { ... };) and checks,
for every trimesh config (tricnf.txt, board_tri.txt, ...), that the .hx file and
every named mesh exist, and for every (trimesh, material list) pair that the
game will use, how each face material binds to a `material { }` entry and
whether the texture file resolves with the engine's search order.

Usage: python cfg.py GAME_DIR [--res "Very high"] [--bits "24 Bit"] [-v]
Stdlib only.
"""
import os
import re
import sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hx  # noqa: E402

TOKEN = re.compile(r'\s*(?:(//[^\n]*)|(/\*.*?\*/)|("(?:[^"\\]|\\.)*")|([{};=,])|([^\s{};=,"]+))', re.S)


class CfgError(Exception):
    pass


class Seg(list):
    """A `name { ... }` segment: list of (key, value) pairs."""


def tokenize(text):
    pos = 0
    out = []
    while pos < len(text):
        m = TOKEN.match(text, pos)
        if not m or m.end() == pos:
            if text[pos:].strip() == "":
                break
            raise CfgError("bad char %r at %d" % (text[pos], pos))
        pos = m.end()
        if m.group(1) or m.group(2):
            continue
        if m.group(3) is not None:
            out.append(("str", m.group(3)[1:-1]))
        elif m.group(4):
            out.append((m.group(4), m.group(4)))
        elif m.group(5):
            out.append(("word", m.group(5)))
    return out


def parse(text):
    """Returns a list of (key, value) where value is str/number/list or a nested list (segment)."""
    toks = tokenize(text)
    i = 0

    def value():
        nonlocal i
        t, v = toks[i]
        if t == "{":
            i += 1
            items = []
            while toks[i][0] != "}":
                items.append(value())
                if toks[i][0] == ",":
                    i += 1
            i += 1
            return items
        i += 1
        if t == "word":
            try:
                return float(v) if re.search(r"[.eE]", v) else int(v)
            except ValueError:
                return v
        return v

    def block(top):
        nonlocal i
        items = Seg()
        while i < len(toks):
            t, v = toks[i]
            if t == "}":
                if top:
                    raise CfgError("unbalanced }")
                i += 1
                return items
            if t in (";", ","):
                i += 1
                continue
            if t == "{":
                # unnamed segment: the engine's Legacy::Segment reader gives it an
                # empty name, so e.g. Import_Material_List skips it
                i += 1
                items.append(("", block(False)))
                continue
            if t not in ("word", "str"):
                raise CfgError("unexpected %r" % v)
            i += 1
            nt = toks[i][0] if i < len(toks) else None
            if nt == "=":
                i += 1
                items.append((v, value()))
                if i < len(toks) and toks[i][0] == ";":
                    i += 1
            elif nt == "{":
                i += 1
                items.append((v, block(False)))
            else:
                items.append((v, None))  # bare word (e.g. "Charasteristics" style text)
        if not top:
            raise CfgError("missing }")
        return items

    return block(True)


def first(items, key, default=None):
    if not isinstance(items, Seg):
        return default
    for k, v in items:
        if k.lower() == key.lower():
            return v
    return default


def all_of(items, key):
    return [v for k, v in items if k.lower() == key.lower()]


class Game:
    def __init__(self, root, res="Very high", bits="24 Bit"):
        self.root = root
        self._dircache = {}
        self.search = self.texture_dirs(res, bits)
        self._hx = {}

    @staticmethod
    def texture_dirs(res, bits):
        """Detail_Control::Initialise_Texture_Directories (Supreme_Game 0x100cf2d0), see issue #3."""
        r = {"Low": "vlores", "Normal": "lores", "High": "medres", "Very high": "hires"}.get(res, "medres")
        if bits == "24 Bit":
            first_dirs = [r + "/24bit/", ""] + (["lores/24bit/"] if res == "Low" else [])
        elif bits == "Compressed":
            first_dirs = [r + "/compressed/", ""]
        else:
            first_dirs = [r + "/256/", "", r + "/24bit/", "medres/256/"]
        tail = ["medres/24bit/", "lores/24bit/", "hires/24bit/", "vlores/24bit/",
                "medres/256/", "lores/256/", "hires/256/", "vlores/256/"]
        return first_dirs + tail

    def find(self, rel):
        """Case-insensitive path lookup relative to the game folder (Windows semantics)."""
        rel = rel.replace("\\", "/").strip("/")
        cur = self.root
        for part in rel.split("/"):
            if part in ("", "."):
                continue
            key = cur
            if key not in self._dircache:
                try:
                    self._dircache[key] = {e.lower(): e for e in os.listdir(cur)}
                except OSError:
                    self._dircache[key] = {}
            e = self._dircache[key].get(part.lower())
            if e is None:
                return None
            cur = os.path.join(cur, e)
        return cur

    def resolve_texture(self, path):
        """HMG_3DE 0x1000c6f0: <folder of path>/<entry><file name>; for entries whose last
        folder is '256', .JPG becomes .TGA. First existing candidate wins."""
        path = path.replace("\\", "/")
        folder, _, name = path.rpartition("/")
        for e in self.search:
            n = name
            if e.rstrip("/").endswith("256") and n.lower().endswith(".jpg"):
                n = n[:-4] + ".TGA"
            cand = (folder + "/" if folder else "") + e + n
            p = self.find(cand)
            if p:
                return p, e
        return None, None

    def hxfile(self, rel):
        p = self.find(rel)
        if p is None:
            return None
        if p not in self._hx:
            self._hx[p] = hx.HXFile(p)
        return self._hx[p]


def trimesh_names(items):
    names = {}
    for k, v in items:
        kl = k.lower()
        if kl.startswith("hx_mesh_name_lod") or kl == "hx_mesh_name_space_model":
            names[kl] = v
    return names


def material_entries(items):
    """material { } segments, either at top level or inside mat_list { }."""
    out = []
    for k, v in items:
        if k.lower() == "material" and isinstance(v, Seg):
            out.append(v)
        elif k.lower() in ("mat_list", "material_list") and isinstance(v, Seg):
            out += material_entries(v)
    return out


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    root = argv[1]
    res = argv[argv.index("--res") + 1] if "--res" in argv else "Very high"
    bits = argv[argv.index("--bits") + 1] if "--bits" in argv else "24 Bit"
    verbose = "-v" in argv
    g = Game(root, res, bits)

    # 1. parse every .txt under Data (syntax check of the config language)
    txts = hx.find_files(os.path.join(root, "Data"), ".txt")
    parsed = {}
    perr = []
    for p in txts:
        try:
            parsed[p] = parse(open(p, "rb").read().decode("latin-1"))
        except Exception as e:  # noqa
            perr.append((os.path.relpath(p, root), repr(e)))
    print("config .txt files under Data: %d, parsed: %d, not parseable: %d" % (len(txts), len(parsed), len(perr)))
    for x in perr[:40]:
        print("   ", *x)

    # 2. every trimesh config
    st = Counter()
    probs = []
    tri_cfgs = {p: it for p, it in parsed.items() if first(it, "hx_file") is not None}
    for p, it in tri_cfgs.items():
        st["trimesh configs"] += 1
        hxp = first(it, "hx_file")
        try:
            h = g.hxfile(hxp)
        except Exception as e:  # noqa
            st["hx parse error"] += 1
            probs.append((p, hxp, repr(e)))
            continue
        if h is None:
            st["hx_file missing"] += 1
            probs.append((os.path.relpath(p, root), hxp, "hx_file missing"))
            continue
        for k, name in trimesh_names(it).items():
            if name in (None, "", "not_defined"):
                continue
            st["mesh names"] += 1
            if h.mesh(str(name)) is None:
                st["mesh name not in hx"] += 1
                probs.append((os.path.relpath(p, root), k, name, "not found"))
    print("trimesh configs:", dict(st))
    for x in probs[:15]:
        print("   ", *x)

    # 3. (trimesh, material list) pairs the game uses
    pairs = set()
    for p, it in parsed.items():
        base = os.path.basename(p).lower()

        def add(tri, mat, src=p):
            if isinstance(tri, str) and isinstance(mat, str) and tri and mat:
                pairs.add((tri, mat, os.path.relpath(src, root)))

        for k, v in it:  # Object_Classes.txt: Xxx_Mesh { trimesh_file; material_file; }
            if isinstance(v, Seg) and first(v, "trimesh_file"):
                add(first(v, "trimesh_file"), first(v, "material_file"))
        add(first(it, "tri_file"), first(it, "mat_file"))                # boardcnf / menu_board_cnf
        if base in ("tricnf.txt",):
            d = os.path.dirname(p)
            for cand in ("matlist.txt", "plrmshcnf.txt"):
                if os.path.exists(os.path.join(d, cand)):
                    add(os.path.relpath(p, root), os.path.relpath(os.path.join(d, cand), root))
                    break
    bind = Counter()
    tex = Counter()
    missing_tex = set()
    unbound = []
    for tri, mat, src in sorted(pairs):
        tp, mp = g.find(tri), g.find(mat)
        if not tp or not mp:
            bind["pair with missing config file"] += 1
            unbound.append((src, tri, mat, "missing config"))
            continue
        ti = parsed.get(tp) or parse(open(tp, "rb").read().decode("latin-1"))
        mi = parsed.get(mp) or parse(open(mp, "rb").read().decode("latin-1"))
        mats = material_entries(mi)
        names = {str(first(m, "material_name", "not_defined")).lower(): m for m in mats}
        try:
            h = g.hxfile(first(ti, "hx_file", ""))
        except Exception:  # noqa
            h = None
        if h is None:
            bind["pair with missing hx"] += 1
            continue
        bind["pairs"] += 1
        for k, name in trimesh_names(ti).items():
            m = h.mesh(str(name)) if name not in (None, "not_defined") else None
            if m is None:
                continue
            ids = set(m.face_mtl) if m.face_mtl else {None}
            for mid in ids:
                hm = h.material_by_id(mid) if mid is not None else (h.materials[0] if h.materials else None)
                ln = hm.lookup_name.lower() if hm else "not_defined"
                if ln in names:
                    bind["face material -> matched by texture file name"] += 1
                elif mats:
                    bind["face material -> no match, falls back to first entry"] += 1
                    unbound.append((src, name, mid, ln))
                else:
                    bind["empty material list"] += 1
        for m in mats:
            for key in ("texture", "envmap_texture", "additive_texture"):
                t = first(m, key)
                if not isinstance(t, str) or t in ("", "not_defined"):
                    continue
                rp, e = g.resolve_texture(t)
                if rp:
                    tex["resolved via '%s'" % e] += 1
                else:
                    tex["missing"] += 1
                    missing_tex.add(t)
    print("material binding:", dict(bind))
    if verbose:
        for x in unbound[:40]:
            print("   ", *x)
    print("texture resolution (%s / %s), counted per material entry:" % (res, bits), dict(tex))
    for t in sorted(missing_tex)[:20]:
        print("    missing:", t)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
