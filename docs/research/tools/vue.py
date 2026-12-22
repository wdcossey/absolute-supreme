#!/usr/bin/env python3
"""Supreme Snowboarding (1999) .vue files: per-frame object/camera animation (3ds Max "VUE" text export).

Read by Main_Menu.dll (Page_Template_Importer::Import_Vue) for the menu page templates and camera paths.
Grammar (whitespace separated, CRLF lines):
  VERSION 201|202
  frame <n>
  transform "<object>" m00 m01 m02 m10 m11 m12 m20 m21 m22 tx ty tz   (3x3 rows + translation)
  camera ex ey ez tx ty tz roll fov                                    (eye, target, roll, fov deg)
  light "<name>" x y z r g b                                            (omni light position + colour 0..1)
A file may also be a bare "camera ..." line with no header (Main_Menu/Old/camera.vue).

Usage: python vue.py GAME_DIR      # parse every .vue below GAME_DIR, print stats
"""
import os
import shlex
import sys


def read_vue(path):
    version = None
    frames = []
    cur = None
    with open(path, "r", encoding="latin-1") as f:
        for ln, line in enumerate(f, 1):
            line = line.strip()
            if not line:
                continue
            tok = shlex.split(line)
            k = tok[0].lower()
            if k == "version":
                version = int(tok[1])
            elif k == "frame":
                cur = {"frame": int(tok[1]), "transforms": {}, "camera": None}
                frames.append(cur)
            elif k == "transform":
                vals = [float(x) for x in tok[2:]]
                if len(vals) != 12:
                    raise ValueError("%s:%d transform needs 12 numbers" % (path, ln))
                if cur is None:
                    cur = {"frame": 0, "transforms": {}, "camera": None}
                    frames.append(cur)
                cur["transforms"][tok[1]] = vals
            elif k == "camera":
                vals = [float(x) for x in tok[1:]]
                if len(vals) != 8:
                    raise ValueError("%s:%d camera needs 8 numbers" % (path, ln))
                if cur is None:
                    cur = {"frame": 0, "transforms": {}, "camera": None}
                    frames.append(cur)
                cur["camera"] = vals
            elif k == "light":
                vals = [float(x) for x in tok[2:]]
                if len(vals) != 6:
                    raise ValueError("%s:%d light needs 6 numbers" % (path, ln))
                if cur is None:
                    cur = {"frame": 0, "transforms": {}, "camera": None}
                    frames.append(cur)
                cur.setdefault("lights", {})[tok[1]] = vals
            else:
                raise ValueError("%s:%d unknown keyword %r" % (path, ln, tok[0]))
    return {"version": version, "frames": frames}


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    root = argv[1]
    ok = fail = 0
    for dp, dn, fn in os.walk(root):
        dn[:] = sorted(x for x in dn if not x.startswith("_"))
        for f in sorted(fn):
            if not f.lower().endswith(".vue"):
                continue
            p = os.path.join(dp, f)
            try:
                v = read_vue(p)
            except Exception as e:  # noqa
                fail += 1
                print("FAIL", os.path.relpath(p, root), e)
                continue
            ok += 1
            objs = sorted({o for fr in v["frames"] for o in fr["transforms"]})
            anim = [o for o in objs if o.lower().startswith("anim_")]
            cams = sum(1 for fr in v["frames"] if fr["camera"])
            lights = sorted({o for fr in v["frames"] for o in fr.get("lights", {})})
            nums = [fr["frame"] for fr in v["frames"]]
            print("%-48s v%s frames=%d (%s..%s) objects=%d lights=%d camera_keys=%d%s" % (
                os.path.relpath(p, root), v["version"], len(nums), min(nums) if nums else "-",
                max(nums) if nums else "-", len(objs), len(lights), cams, "  video quads: " + ",".join(anim) if anim else ""))
    print(".vue: %d ok, %d failed" % (ok, fail))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
