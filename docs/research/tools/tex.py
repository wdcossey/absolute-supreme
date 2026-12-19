#!/usr/bin/env python3
"""Texture survey for Supreme Snowboarding: every .tga and .jpg under a game folder.

Decodes every TGA far enough to prove the pixel data is complete (raw and RLE),
reads JPEG frame headers, and prints statistics per folder variant
(<res>/<depth>: hires|medres|lores|vlores x 24bit|256|compressed).

Usage: python tex.py GAME_DIR [--png FILE.tga OUT.png]   (PNG export needs no extra packages)
Stdlib only.
"""
import os
import re
import struct
import sys
import zlib
from collections import Counter, defaultdict


class TexError(Exception):
    pass


def read_tga(path, decode=False):
    with open(path, "rb") as f:
        d = f.read()
    if len(d) < 18:
        raise TexError("short header")
    (idlen, cmtype, itype, cmfirst, cmlen, cmbits, xo, yo, w, h, bpp, desc) = \
        struct.unpack_from("<BBBHHBHHHHBB", d, 0)
    if itype not in (1, 2, 3, 9, 10, 11):
        raise TexError("unsupported image type %d" % itype)
    p = 18 + idlen
    pal = None
    if cmtype:
        esz = (cmbits + 7) // 8
        pal = d[p:p + cmlen * esz]
        if len(pal) != cmlen * esz:
            raise TexError("truncated palette")
        p += cmlen * esz
    pxsz = (bpp + 7) // 8
    npx = w * h
    rle = itype >= 9
    if not rle:
        need = npx * pxsz
        if len(d) - p < need:
            raise TexError("truncated pixel data (%d < %d)" % (len(d) - p, need))
        px = d[p:p + need]
        end = p + need
    else:
        out = bytearray()
        q = p
        while len(out) < npx * pxsz:
            if q >= len(d):
                raise TexError("truncated RLE data")
            c = d[q]
            q += 1
            n = (c & 0x7F) + 1
            if c & 0x80:
                out += d[q:q + pxsz] * n
                q += pxsz
            else:
                out += d[q:q + n * pxsz]
                q += n * pxsz
        px = bytes(out[:npx * pxsz])
        end = q
    info = {
        "type": itype, "w": w, "h": h, "bpp": bpp, "alpha_bits": desc & 0x0F,
        "top_left": bool(desc & 0x20), "cmbits": cmbits if cmtype else 0, "cmlen": cmlen if cmtype else 0,
        "trailing": len(d) - end, "rle": rle,
        "footer": d.endswith(b"TRUEVISION-XFILE.\0"),
    }
    if decode:
        info["rgba"] = to_rgba(info, px, pal, cmfirst)
    return info


def to_rgba(info, px, pal, cmfirst):
    w, h, bpp = info["w"], info["h"], info["bpp"]
    out = bytearray(w * h * 4)
    cmb = info["cmbits"]
    for i in range(w * h):
        if info["type"] in (1, 9):
            idx = px[i] - cmfirst
            e = (cmb + 7) // 8
            c = pal[idx * e:(idx + 1) * e]
            b, g, r = c[0], c[1], c[2]
            a = c[3] if e == 4 else 255
        elif info["type"] in (3, 11):
            r = g = b = px[i]
            a = 255
        elif bpp == 16:
            v = px[2 * i] | px[2 * i + 1] << 8
            r = (v >> 10 & 31) * 255 // 31
            g = (v >> 5 & 31) * 255 // 31
            b = (v & 31) * 255 // 31
            a = 255 if (info["alpha_bits"] == 0 or v & 0x8000) else 0
        else:
            k = (bpp // 8) * i
            b, g, r = px[k], px[k + 1], px[k + 2]
            a = px[k + 3] if bpp == 32 else 255
        out[4 * i:4 * i + 4] = bytes((r, g, b, a))
    if not info["top_left"]:  # flip to top-down
        rows = [out[y * w * 4:(y + 1) * w * 4] for y in range(h)]
        out = bytearray(b"".join(reversed(rows)))
    return bytes(out)


def write_png(path, w, h, rgba):
    raw = b"".join(b"\0" + rgba[y * w * 4:(y + 1) * w * 4] for y in range(h))

    def chunk(t, b):
        return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def read_jpg(path):
    with open(path, "rb") as f:
        d = f.read()
    if d[:2] != b"\xff\xd8":
        raise TexError("not a JPEG")
    p = 2
    while p < len(d):
        if d[p] != 0xFF:
            raise TexError("bad marker at %d" % p)
        m = d[p + 1]
        if m in (0xD8, 0x01) or 0xD0 <= m <= 0xD7:
            p += 2
            continue
        ln, = struct.unpack_from(">H", d, p + 2)
        if m in (0xC0, 0xC1, 0xC2):
            bits, h, w, nc = struct.unpack_from(">BHHB", d, p + 4)
            return {"w": w, "h": h, "components": nc, "progressive": m == 0xC2,
                    "eoi": d.rstrip(b"\0").endswith(b"\xff\xd9")}
        p += 2 + ln
    raise TexError("no SOF")


def variant(rel):
    parts = rel.lower().replace("\\", "/").split("/")
    res = next((x for x in parts if x in ("hires", "medres", "lores", "vlores")), "-")
    dep = next((x for x in parts if x in ("24bit", "256", "compressed")), "-")
    return res + "/" + dep


def pow2(n):
    return n > 0 and n & (n - 1) == 0


def survey(root):
    tga_ok = jpg_ok = 0
    fails = []
    by_var = defaultdict(Counter)
    fmt = Counter()
    sizes = Counter()
    npot = []
    trailing = Counter()
    jfmt = Counter()
    jvar = Counter()
    for dp, dn, fn in os.walk(root):
        for f in fn:
            p = os.path.join(dp, f)
            rel = os.path.relpath(p, root)
            low = f.lower()
            try:
                if low.endswith(".tga"):
                    i = read_tga(p)
                    tga_ok += 1
                    key = "type %d%s %dbpp%s%s" % (
                        i["type"], " (RLE)" if i["rle"] else "", i["bpp"],
                        " pal%dx%d" % (i["cmlen"], i["cmbits"]) if i["cmbits"] else "",
                        " alpha%d" % i["alpha_bits"] if i["alpha_bits"] else "")
                    fmt[key] += 1
                    by_var[variant(rel)][key] += 1
                    sizes["%dx%d" % (i["w"], i["h"])] += 1
                    if not (pow2(i["w"]) and pow2(i["h"])):
                        npot.append((rel, i["w"], i["h"]))
                    trailing["footer" if i["footer"] else ("0" if i["trailing"] == 0 else "other")] += 1
                elif low.endswith(".jpg") or low.endswith(".jpeg"):
                    j = read_jpg(p)
                    jpg_ok += 1
                    jfmt["%d comp%s" % (j["components"], " progressive" if j["progressive"] else "")] += 1
                    jvar[variant(rel)] += 1
                    sizes["%dx%d" % (j["w"], j["h"])] += 1
                    if not (pow2(j["w"]) and pow2(j["h"])):
                        npot.append((rel, j["w"], j["h"]))
            except Exception as e:  # noqa
                fails.append((rel, repr(e)))
    print("TGA parsed: %d, JPEG parsed: %d, failed: %d" % (tga_ok, jpg_ok, len(fails)))
    for x in fails[:20]:
        print("  FAIL", *x)
    print("TGA formats:")
    for k, v in fmt.most_common():
        print("  %5d  %s" % (v, k))
    print("TGA formats per folder variant:")
    for k in sorted(by_var):
        print("  %-18s %s" % (k, dict(by_var[k].most_common())))
    print("JPEG kinds:", dict(jfmt), " by variant:", dict(jvar))
    print("most common sizes:", sizes.most_common(12))
    print("non-power-of-two images: %d" % len(npot))
    for x in npot[:15]:
        print("  ", *x)
    print("TGA tails:", dict(trailing))
    return not fails


def main(argv):
    if len(argv) >= 4 and argv[1] == "--png":
        i = read_tga(argv[2], decode=True)
        write_png(argv[3], i["w"], i["h"], i["rgba"])
        return 0
    if len(argv) == 2:
        return 0 if survey(argv[1]) else 1
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
