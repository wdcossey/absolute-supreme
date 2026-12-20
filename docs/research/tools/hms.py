#!/usr/bin/env python3
"""Supreme Snowboarding (1999) .hms ("HMGM") video streams: data/anims/*.hms.

.hms files are NOT rider animations: they are Housemarque's own low-bit-rate video format, decoded by
hmsDecod.dll (class Hms) and played in the menus by Main_Menu.dll (Main_Menu::Anim_Player).
Clean-room reader written from hmsDecod.dll:
  Hms::init @ 0x10001aa0 (header), Hms::decodeStream @ 0x10001470 (block loop),
  Hms::VP_MB88_handler @ 0x100023a0 (video packet), decode_MB_R6B/6BD/MONO/MV, decodeLzssBlock,
  getRGBRect @ 0x100032b0 (6-bit YUV -> RGB565).

Usage:
  python hms.py GAME_DIR                        # parse + fully decode every .hms below GAME_DIR, print stats
  python hms.py GAME_DIR --frames FILE OUT_PREFIX N1 [N2 ...]   # write decoded frames as PNG (stdlib only)
"""
import os
import struct
import sys
import zlib

MAGIC = b"HMGM"
HEADER_SIZE = 0xB9  # bytes read by Hms::init


def lzss_block(buf, p):
    """decodeLzssBlock @ 0x10001d70: u32 raw_size, u32 packed_size, then packed_size bytes.
    Returns (bytes, next_pos)."""
    raw, packed = struct.unpack_from("<II", buf, p)
    src = p + 8
    if packed >= raw:  # stored
        return bytes(buf[src:src + raw]), src + packed
    # Okumura LZSS (0x10001e10): N=4096, F=18, THRESHOLD=2, ring zero-filled, r=0xFEE,
    # flag bits LSB first, 1 = literal, 0 = (pos 12 bits, len 4 bits + 3).
    # The packed stream repeats the output length as its own u32 prefix (0x10001e18).
    raw = struct.unpack_from("<I", buf, src)[0]
    ring = bytearray(4096)
    r = 0xFEE
    out = bytearray()
    i = src + 4
    flags = 0
    while len(out) < raw:
        flags >>= 1
        if not flags & 0x100:
            flags = buf[i] | 0xFF00
            i += 1
        if flags & 1:
            c = buf[i]
            i += 1
            out.append(c)
            ring[r] = c
            r = (r + 1) & 0xFFF
        else:
            b0, b1 = buf[i], buf[i + 1]
            i += 2
            pos = b0 | ((b1 & 0xF0) << 4)
            for k in range((b1 & 0x0F) + 3):
                c = ring[(pos + k) & 0xFFF]
                out.append(c)
                ring[r] = c
                r = (r + 1) & 0xFFF
                if len(out) >= raw:
                    break
    return bytes(out), src + packed


class Header:
    pass


def read_header(d):
    if d[:4] != MAGIC:
        raise ValueError("not an HMS file")
    h = Header()
    h.version = struct.unpack_from("<I", d, 4)[0]  # must be 0x8000 (format 128.0)
    h.description = d[8:0x28].split(b"\0")[0].decode("latin-1")
    h.frames, h.field_2c, h.field_30 = struct.unpack_from("<III", d, 0x28)
    h.width, h.height = struct.unpack_from("<HH", d, 0x34)
    h.image_type = d[0x38]
    if h.version != 0x8000:
        raise ValueError("unsupported HMS version 0x%x" % h.version)
    return h


class Decoder:
    """Keeps the three 6-bit planes (Y full size, U and V at 1/4 x 1/4) across frames."""

    def __init__(self, data):
        self.d = data
        self.h = read_header(data)
        w, hh = self.h.width, self.h.height
        self.planes = [bytearray(w * hh), bytearray((w // 4) * (hh // 4)), bytearray((w // 4) * (hh // 4))]
        self.dims = [(w, hh), (w // 4, hh // 4), (w // 4, hh // 4)]
        self.p = HEADER_SIZE
        self.frame = 0
        self.stats = {"frames": 0, "video": 0, "sound": 0, "mb": {}, "frame_ms": set()}

    def blocks(self, comp):
        w, h = self.dims[comp]
        bw, bh = w // 8, (h + 7) // 8
        return bw, bh, w

    def addr(self, comp, n):
        bw, _, stride = self.blocks(comp)
        return (n // bw) * 8 * stride + (n % bw) * 8

    def video_packet(self, p, size):
        d = self.d
        comp = d[p + 6]
        nrec = struct.unpack_from("<H", d, p + 7)[0]
        if comp > 2:
            raise ValueError("bad component %d" % comp)
        plane = self.planes[comp]
        bw, bh, stride = self.blocks(comp)
        total = bw * bh
        q = p + 9
        for _ in range(nrec):
            t = d[q]
            q += 1
            # mbBuildBlockList @ 0x10002300: presence bitmap, MSB first, ceil(total/8) bytes
            nbytes = (total + 7) // 8
            lst = [n for n in range(total) if d[q + (n >> 3)] & (0x80 >> (n & 7))]
            q += nbytes
            payload, q = lzss_block(d, q)
            self.stats["mb"][t] = self.stats["mb"].get(t, 0) + len(lst)
            per = {0x10: 64, 0x50: 64, 0x40: 1, 0x30: 2}.get(t, 0)
            if len(payload) != per * len(lst):
                self.stats["len_mismatch"] = self.stats.get("len_mismatch", 0) + 1
            if t == 0x40:  # MONO: one byte per block fills 8x8
                for k, n in enumerate(lst):
                    a = self.addr(comp, n)
                    v = payload[k]
                    for y in range(8):
                        plane[a + y * stride:a + y * stride + 8] = bytes((v,)) * 8
            elif t == 0x10:  # R6B: 64 raw bytes per block, rows top-down
                for k, n in enumerate(lst):
                    a = self.addr(comp, n)
                    for y in range(8):
                        plane[a + y * stride:a + y * stride + 8] = payload[k * 64 + y * 8:k * 64 + y * 8 + 8]
            elif t == 0x50:  # 6BD: 64 deltas per block, pixel = (old + delta) & 63
                for k, n in enumerate(lst):
                    a = self.addr(comp, n)
                    for y in range(8):
                        o = a + y * stride
                        for x in range(8):
                            plane[o + x] = (plane[o + x] + payload[k * 64 + y * 8 + x]) & 0x3F
            elif t == 0x30:  # MV: (dx, dy) signed bytes per block; copy 8x8 from same plane, gather then scatter
                tmp = []
                for k, n in enumerate(lst):
                    dx = struct.unpack_from("b", payload, 2 * k)[0]
                    dy = struct.unpack_from("b", payload, 2 * k + 1)[0]
                    a = self.addr(comp, n) + dy * stride + dx
                    tmp.append(b"".join(bytes(plane[a + y * stride:a + y * stride + 8]) for y in range(8)))
                for k, n in enumerate(lst):
                    a = self.addr(comp, n)
                    for y in range(8):
                        plane[a + y * stride:a + y * stride + 8] = tmp[k][y * 8:y * 8 + 8]
            else:
                raise ValueError("unknown macroblock type 0x%x at 0x%x" % (t, q))
        if q != p + 6 + size:
            raise ValueError("video packet length mismatch at 0x%x (%d vs %d)" % (p, q - p - 6, size))

    def next_frame(self):
        """Decode one frame: a 0x10 frame block followed by its packets, up to the next 0x10 or 0xFF.
        Returns False when the stream has ended (no frame decoded)."""
        d = self.d
        started = False
        while self.p < len(d):
            t = d[self.p]
            if t == 0x10:  # frame block: u32 frame data size, u32 frame duration (ms)
                if started:
                    return True
                a, ms = struct.unpack_from("<II", d, self.p + 1)
                self.stats["frame_ms"].add(ms)
                self.stats.setdefault("frame_bytes", []).append(a)
                self.p += 9
                self.frame += 1
                self.stats["frames"] += 1
                started = True
                continue
            if t == 0x20:  # video packet: u32 size (after 6-byte header), u8 0x10
                size = struct.unpack_from("<I", d, self.p + 1)[0]
                if d[self.p + 5] != 0x10:
                    raise ValueError("bad video packet magic")
                self.video_packet(self.p, size)
                self.stats["video"] += 1
                self.p += 6 + size
            elif t == 0x30:  # sound block (none in shipped files)
                size = struct.unpack_from("<I", d, self.p + 1)[0]
                self.stats["sound"] += 1
                self.p += 6 + size
            elif t == 0xFF:  # end of stream (5 bytes)
                if started:
                    return True
                self.p += 5
                return False
            else:
                raise ValueError("bad block magic 0x%x at 0x%x" % (t, self.p))
        return started

    def rgb(self):
        """6-bit YUV -> 8-bit RGB as in getRGBRect's MMX path (bilinear chroma, BT.601-like)."""
        w, h = self.h.width, self.h.height
        Y, U, V = self.planes
        cw = w // 4
        out = bytearray(w * h * 3)

        def chroma(pl, x, y):
            fx, fy = x / 4.0, y / 4.0
            x0, y0 = int(fx), int(fy)
            x1, y1 = min(x0 + 1, cw - 1), min(y0 + 1, h // 4 - 1)
            ax, ay = fx - x0, fy - y0
            a = pl[y0 * cw + x0] * (1 - ax) + pl[y0 * cw + x1] * ax
            b = pl[y1 * cw + x0] * (1 - ax) + pl[y1 * cw + x1] * ax
            return a * (1 - ay) + b * ay - 32.0

        for y in range(h):
            for x in range(w):
                yy = Y[y * w + x]
                cb = chroma(U, x, y)
                cr = chroma(V, x, y)
                r = yy + 1.402 * cr
                g = yy - 0.6876 * cb - 1.4297 * cr
                b = yy + 1.7715 * cb
                o = (y * w + x) * 3
                out[o] = max(0, min(255, int(r * 4)))
                out[o + 1] = max(0, min(255, int(g * 4)))
                out[o + 2] = max(0, min(255, int(b * 4)))
        return out


def write_png(path, w, h, rgb):
    raw = b"".join(b"\0" + bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h))

    def chunk(t, b):
        return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def survey(root):
    ok = fail = 0
    for dp, dn, fn in os.walk(root):
        dn[:] = sorted(x for x in dn if not x.startswith("_"))
        for f in sorted(fn):
            if not f.lower().endswith(".hms"):
                continue
            p = os.path.join(dp, f)
            try:
                dec = Decoder(open(p, "rb").read())
                while dec.next_frame():
                    pass
                h, s = dec.h, dec.stats
                if s["frames"] != h.frames:
                    raise ValueError("frame count %d != header %d" % (s["frames"], h.frames))
                if dec.p != len(dec.d):
                    raise ValueError("%d trailing bytes" % (len(dec.d) - dec.p))
                ok += 1
                mb = ", ".join("%s=%d" % ({0x10: "R6B", 0x30: "MV", 0x40: "MONO", 0x50: "6BD"}[k], v)
                               for k, v in sorted(s["mb"].items()))
                if s.get("len_mismatch"):
                    raise ValueError("%d macroblock payloads with unexpected length" % s["len_mismatch"])
                print("%-28s %dx%d type=%d frames=%d (%.1f s at %s ms) video pkts=%d sound=%d  blocks: %s" % (
                    os.path.relpath(p, root), h.width, h.height, h.image_type, h.frames,
                    h.frames * max(s["frame_ms"]) / 1000.0, sorted(s["frame_ms"]), s["video"], s["sound"], mb))
            except Exception as e:  # noqa
                fail += 1
                print("FAIL", os.path.relpath(p, root), e)
    print(".hms: %d ok, %d failed" % (ok, fail))


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    root = argv[1]
    if len(argv) >= 5 and argv[2] == "--frames":
        p = argv[3] if os.path.isabs(argv[3]) else os.path.join(root, argv[3])
        want = sorted(int(x) for x in argv[5:])
        dec = Decoder(open(p, "rb").read())
        while want and dec.next_frame():
            if dec.frame == want[0]:
                out = "%s_%04d.png" % (argv[4], dec.frame)
                write_png(out, dec.h.width, dec.h.height, dec.rgb())
                print("wrote", out)
                want.pop(0)
        return 0
    survey(root)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
