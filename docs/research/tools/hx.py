#!/usr/bin/env python3
"""Reader for Supreme Snowboarding .hx mesh files ("SurRender database file").

Clean-room implementation written from the shipped data and from the loader in
HMG_3DE.dll (srGFInterface: file reader @ 0x10001dc0, tree reader @ 0x10001870,
getModelByName @ 0x100044e0, loadMaterials @ 0x10005a70).

Usage:
  python hx.py GAME_DIR                 # parse every .hx under GAME_DIR, print stats
  python hx.py --dump FILE.hx           # print the chunk tree of one file
  python hx.py --obj FILE.hx OUT_DIR [--mesh NAME] [--texroot GAME_DIR]
                                        # export meshes to Wavefront .obj + .mtl

Stdlib only.
"""
import os
import struct
import sys
from collections import Counter, defaultdict

MAGIC = b"SurRender database file\x1a"
HEADER_SIZE = 0x1AC
NODE_SIZE = 28

# Chunk (node) type ids. Names marked (*) come from the RTTI/strings of the
# loader's chunk classes (srMtlChunk "mtl", srTexChunk "tex", srObjectNode
# "object", srMeshChunk "mesh", srPointLightChunk "pointlight"); the others are
# named after what the loader does with them.
T_MESH = 0x00         # (*) "mesh" geometry container
T_FACES = 0x01        # u32[3] per triangle (vertex indices)
T_VERTS = 0x02        # f32[3] per vertex
T_NAME = 0x03         # zero-terminated string
T_CLASS = 0x04        # zero-terminated class tag: "mesh","mtl","tex","object","pointlight"
T_UVS = 0x05          # f32[2] x 3 corners per triangle
T_XFORM = 0x06        # f32[16] 4x4 matrix, row-major, translation in column 3
T_LIGHT = 0x07        # (*) "pointlight"
T_LIGHT_POS = 0x08    # f32[3]
T_LIGHT_COLOR = 0x09  # f32[3]
T_FACE_MTL = 0x0A     # u32 per triangle: material id (matches T_MTL_PARAMS[0])
T_MATERIAL = 0x0B     # (*) "mtl"
T_MTL_PARAMS = 0x0C   # u32 id + 14 floats (see spec)
T_TEXTURE = 0x0D      # (*) "tex"
T_TEX_PARAMS = 0x0E   # u32 slot (0 = diffuse map, 1 = reflection/env map, 2 = ?) + u32 garbage
T_TEX_FILE = 0x0F     # zero-terminated path as exported (absolute path on the artist's PC)
T_SCENE = 0x10        # scene graph root
T_OBJECT = 0x11       # (*) "object": scene-graph node or top-level object
T_NODE_ID = 0x12      # i32 node id
T_FACE_X = 0x13       # u32 per triangle, never read by the game (see spec)
T_FACE_SMOOTH = 0x15  # u32 per triangle: smoothing-group bit mask

TYPE_NAMES = {
    0x00: "mesh", 0x01: "faces", 0x02: "verts", 0x03: "name", 0x04: "class",
    0x05: "uvs", 0x06: "xform", 0x07: "pointlight", 0x08: "light_pos",
    0x09: "light_color", 0x0A: "face_mtl", 0x0B: "material", 0x0C: "mtl_params",
    0x0D: "texture", 0x0E: "tex_params", 0x0F: "tex_file", 0x10: "scene",
    0x11: "object", 0x12: "node_id", 0x13: "face_x", 0x15: "face_smooth",
}


class HXError(Exception):
    pass


class Node:
    __slots__ = ("type", "data", "children", "offset", "extra")

    def __init__(self, type_, data, offset, extra):
        self.type = type_
        self.data = data          # bytes or None
        self.children = []
        self.offset = offset
        self.extra = extra        # (field+8, field+0x14, field+0x18), always zero in shipped files

    def child(self, t):
        for c in self.children:
            if c.type == t:
                return c
        return None

    def cdata(self, t):
        c = self.child(t)
        return None if c is None else c.data


def cstr(b):
    if b is None:
        return None
    return b.split(b"\0", 1)[0].decode("latin-1")


def mat4(b):
    m = struct.unpack("<16f", b)
    return [list(m[0:4]), list(m[4:8]), list(m[8:12]), list(m[12:16])]


def mat_mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def xform_point(m, v):
    x, y, z = v
    return (m[0][0] * x + m[0][1] * y + m[0][2] * z + m[0][3],
            m[1][0] * x + m[1][1] * y + m[1][2] * z + m[1][3],
            m[2][0] * x + m[2][1] * y + m[2][2] * z + m[2][3])


class Material:
    def __init__(self, node):
        self.node = node
        self.name = cstr(node.cdata(T_NAME))
        p = node.cdata(T_MTL_PARAMS)
        if p is None or len(p) < 4:
            raise HXError("material without params")
        self.id = struct.unpack_from("<I", p, 0)[0]
        n = (len(p) - 4) // 4
        self.params = struct.unpack_from("<%df" % n, p, 4)
        self.textures = []  # (slot, path)
        for c in node.children:
            if c.type == T_TEXTURE:
                tp = c.cdata(T_TEX_PARAMS)
                slot = struct.unpack_from("<I", tp, 0)[0] if tp else 0
                self.textures.append((slot, cstr(c.cdata(T_TEX_FILE))))

    @property
    def lookup_name(self):
        """Name the game matches against `material_name` in the mat list:
        the file name (with extension) of the LAST texture chunk, any slot
        (loadMaterials @ 0x10005a70); "not_defined" if there is no texture."""
        if not self.textures:
            return "not_defined"
        path = self.textures[-1][1] or ""
        return path.replace("\\", "/").rsplit("/", 1)[-1]

    @property
    def diffuse_texture(self):
        for slot, path in self.textures:
            if slot == 0:
                return path
        return None


class Mesh:
    def __init__(self, obj_name, node_id, mesh_node):
        self.name = obj_name
        self.node_id = node_id
        g = mesh_node
        vb = g.cdata(T_VERTS) or b""
        fb = g.cdata(T_FACES) or b""
        if len(vb) % 12 or len(fb) % 12:
            raise HXError("%s: vertex/face block size not a multiple of 12" % obj_name)
        self.verts = [struct.unpack_from("<3f", vb, i) for i in range(0, len(vb), 12)]
        self.faces = [struct.unpack_from("<3I", fb, i) for i in range(0, len(fb), 12)]
        nf = len(self.faces)
        nv = len(self.verts)
        for f in self.faces:
            if max(f) >= nv:
                raise HXError("%s: face index out of range" % obj_name)
        ub = g.cdata(T_UVS)
        self.uvs = None
        if ub is not None:
            if len(ub) != nf * 24:
                raise HXError("%s: uv block %d != faces*24 (%d)" % (obj_name, len(ub), nf * 24))
            self.uvs = [struct.unpack_from("<6f", ub, i) for i in range(0, len(ub), 24)]

        def per_face(t, fmt="I"):
            b = g.cdata(t)
            if b is None:
                return None
            if len(b) != nf * 4:
                raise HXError("%s: per-face chunk 0x%x size %d != %d" % (obj_name, t, len(b), nf * 4))
            return list(struct.unpack("<%d%s" % (nf, fmt), b))

        self.face_mtl = per_face(T_FACE_MTL)
        self.face_x = per_face(T_FACE_X)
        self.face_smooth = per_face(T_FACE_SMOOTH)
        xb = g.cdata(T_XFORM)
        self.xform = mat4(xb) if xb else None
        self.unknown_children = [c.type for c in g.children
                                 if c.type not in (T_VERTS, T_FACES, T_UVS, T_FACE_MTL, T_FACE_X,
                                                   T_FACE_SMOOTH, T_XFORM, T_CLASS)]

    def world_verts(self):
        """Vertices with the mesh's own matrix applied (what the loader does
        unless Trimesh_Import_Skip_Transform_Hack is set; HMG_3DE 0x1001af50)."""
        if self.xform is None:
            return list(self.verts)
        return [xform_point(self.xform, v) for v in self.verts]


class Light:
    def __init__(self, obj_name, node_id, lnode):
        self.name = obj_name
        self.node_id = node_id
        p = lnode.cdata(T_LIGHT_POS)
        c = lnode.cdata(T_LIGHT_COLOR)
        self.position = struct.unpack("<3f", p) if p else None
        self.color = struct.unpack("<3f", c) if c else None


class SceneNode:
    def __init__(self, node, parent):
        self.id = struct.unpack("<i", node.cdata(T_NODE_ID))[0]
        self.local = mat4(node.cdata(T_XFORM))
        self.parent = parent
        self.children = []
        self.world = self.local if parent is None else mat_mul(parent.world, self.local)


class HXFile:
    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            d = f.read()
        self.size = len(d)
        if d[:24] != MAGIC:
            raise HXError("bad magic")
        if d[0x40:0x48] != b"\xde\xad\xba\xbe\xc0\x01\xbe\xef":
            raise HXError("bad deadbabe/c001beef signature")
        self.version, = struct.unpack_from("<I", d, 0x48)
        hsize, = struct.unpack_from("<I", d, 0x5C)
        if hsize != HEADER_SIZE:
            raise HXError("unexpected header size %d" % hsize)
        node_count, table_off, block_count = struct.unpack_from("<3I", d, 0x60)
        self.app_name = cstr(d[0x6C:0x8C + 64])     # 32-byte fields; strcpy may overrun
        self.file_desc = cstr(d[0x8C:0xAC + 32])
        self.db_name = cstr(d[0xAC:0xCC])
        if table_off != HEADER_SIZE + node_count * NODE_SIZE:
            raise HXError("block table offset mismatch")
        if table_off + block_count * 8 > len(d):
            raise HXError("block table past EOF")
        blocks = [struct.unpack_from("<2I", d, table_off + i * 8) for i in range(block_count)]
        for o, s in blocks:
            if o + s > len(d):
                raise HXError("block past EOF")
        self.blocks = blocks
        self.node_count = node_count
        # The node table is a depth-first pre-order dump; "next" and "child"
        # are absolute file offsets of other node records (0 = none).
        seen = [0]

        def read_list(off, depth):
            out = []
            while off:
                if not (HEADER_SIZE <= off < table_off) or (off - HEADER_SIZE) % NODE_SIZE:
                    raise HXError("bad node offset 0x%x" % off)
                t, di, a, nxt, ch, b, c = struct.unpack_from("<7i", d, off)
                data = None
                if di >= 0:
                    if di >= block_count:
                        raise HXError("bad block index")
                    o, s = blocks[di]
                    data = d[o:o + s]
                n = Node(t, data, off, (a, b, c))
                seen[0] += 1
                if ch:
                    n.children = read_list(ch, depth + 1)
                out.append(n)
                off = nxt
            return out

        self.roots = read_list(HEADER_SIZE, 0)
        if seen[0] != node_count:
            raise HXError("node count mismatch %d != %d" % (seen[0], node_count))

        self.materials = []
        self.scene_nodes = {}
        self.meshes = []
        self.lights = []
        self.other_objects = []
        for r in self.roots:
            if r.type == T_MATERIAL:
                self.materials.append(Material(r))
            elif r.type == T_SCENE:
                def walk(n, parent):
                    for c in n.children:
                        if c.type == T_OBJECT:
                            sn = SceneNode(c, parent)
                            if sn.id in self.scene_nodes:
                                raise HXError("duplicate scene node id")
                            self.scene_nodes[sn.id] = sn
                            if parent:
                                parent.children.append(sn)
                            walk(c, sn)
                walk(r, None)
            elif r.type == T_OBJECT:
                name = cstr(r.cdata(T_NAME))
                nid = struct.unpack("<i", r.cdata(T_NODE_ID))[0]
                g = r.child(T_MESH)
                lt = r.child(T_LIGHT)
                if g is not None:
                    self.meshes.append(Mesh(name, nid, g))
                elif lt is not None:
                    self.lights.append(Light(name, nid, lt))
                else:
                    self.other_objects.append(name)
            else:
                raise HXError("unexpected top-level chunk 0x%x" % r.type)
        for o in self.meshes + self.lights:
            if o.node_id not in self.scene_nodes:
                raise HXError("object %s refers to missing scene node %d" % (o.name, o.node_id))

    def mesh(self, name):
        """Case-insensitive lookup, like FUN_10004480 (_stricmp on the name)."""
        for m in self.meshes:
            if m.name and m.name.lower() == name.lower():
                return m
        return None

    def material_by_id(self, mid):
        for m in self.materials:
            if m.id == mid:
                return m
        return None


def dump(path):
    hx = HXFile(path)
    print("%s: version 0x%x, %d nodes, %d blocks" % (path, hx.version, hx.node_count, len(hx.blocks)))
    print("  app=%r desc=%r db=%r" % (hx.app_name, hx.file_desc, hx.db_name))

    def show(n, depth):
        s = "  " * depth + "%02x %s" % (n.type, TYPE_NAMES.get(n.type, "?"))
        if n.data is not None:
            if n.type in (T_NAME, T_CLASS, T_TEX_FILE):
                s += " %r" % cstr(n.data)
            elif len(n.data) <= 64 and len(n.data) % 4 == 0:
                s += " " + " ".join("%g" % x for x in struct.unpack("<%df" % (len(n.data) // 4), n.data)) \
                    if n.type in (T_XFORM, T_LIGHT_POS, T_LIGHT_COLOR) else \
                    " " + " ".join(str(x) for x in struct.unpack("<%di" % (len(n.data) // 4), n.data))
            else:
                s += " [%d bytes]" % len(n.data)
        print(s)
        for c in n.children:
            show(c, depth + 1)

    for r in hx.roots:
        show(r, 1)


def export_obj(path, out_dir, mesh_name=None, texroot=None):
    hx = HXFile(path)
    os.makedirs(out_dir, exist_ok=True)
    base = os.path.splitext(os.path.basename(path))[0]
    objp = os.path.join(out_dir, base + ".obj")
    mtlp = os.path.join(out_dir, base + ".mtl")
    with open(mtlp, "w") as mf:
        for m in hx.materials:
            mf.write("newmtl mtl_%d\n" % m.id)
            if len(m.params) >= 9:
                mf.write("Ka %g %g %g\nKd %g %g %g\nKs %g %g %g\n" % tuple(m.params[0:9]))
            tex = m.diffuse_texture
            if tex:
                fn = tex.replace("\\", "/").rsplit("/", 1)[-1]
                mf.write("map_Kd %s\n" % fn)
            mf.write("\n")
    with open(objp, "w") as of:
        of.write("# exported from %s by hx.py\nmtllib %s\n" % (os.path.basename(path), os.path.basename(mtlp)))
        vbase = 1
        tbase = 1
        for m in hx.meshes:
            if mesh_name and m.name.lower() != mesh_name.lower():
                continue
            of.write("o %s\n" % m.name)
            for v in m.world_verts():
                of.write("v %.6f %.6f %.6f\n" % v)
            if m.uvs:
                for uv in m.uvs:
                    # stored as Max UVs; the game negates V (getModelByName),
                    # which for OBJ (origin bottom-left) means using V as-is
                    for k in range(3):
                        of.write("vt %.6f %.6f\n" % (uv[2 * k], uv[2 * k + 1]))
            cur = None
            for i, f in enumerate(m.faces):
                mid = m.face_mtl[i] if m.face_mtl else (hx.materials[0].id if hx.materials else None)
                if mid != cur and mid is not None:
                    of.write("usemtl mtl_%d\n" % mid)
                    cur = mid
                if m.uvs:
                    t = tbase + 3 * i
                    of.write("f %d/%d %d/%d %d/%d\n" % (f[0] + vbase, t, f[1] + vbase, t + 1, f[2] + vbase, t + 2))
                else:
                    of.write("f %d %d %d\n" % (f[0] + vbase, f[1] + vbase, f[2] + vbase))
            vbase += len(m.verts)
            if m.uvs:
                tbase += 3 * len(m.faces)
    return objp


def find_files(root, ext=".hx"):
    out = []
    for dp, dn, fn in os.walk(root):
        for f in fn:
            if f.lower().endswith(ext):
                out.append(os.path.join(dp, f))
    return sorted(out)


def survey(root):
    files = find_files(root)
    ok = 0
    fails = []
    st = Counter()
    vcounts = []
    fcounts = []
    lod_names = Counter()
    tex_slots = Counter()
    xform_vs_world = Counter()
    mtl_hit = Counter()
    mtl_param_len = Counter()
    for p in files:
        try:
            hx = HXFile(p)
        except Exception as e:  # noqa
            fails.append((p, repr(e)))
            continue
        ok += 1
        st["materials"] += len(hx.materials)
        st["meshes"] += len(hx.meshes)
        st["lights"] += len(hx.lights)
        st["scene_nodes"] += len(hx.scene_nodes)
        st["other_objects"] += len(hx.other_objects)
        for m in hx.materials:
            mtl_param_len[len(m.params)] += 1
            for slot, _ in m.textures:
                tex_slots[slot] += 1
        for m in hx.meshes:
            vcounts.append(len(m.verts))
            fcounts.append(len(m.faces))
            st["meshes_with_uv"] += m.uvs is not None
            st["meshes_with_face_mtl"] += m.face_mtl is not None
            st["meshes_with_face_x"] += m.face_x is not None
            st["meshes_with_smooth"] += m.face_smooth is not None
            st["empty_meshes"] += len(m.faces) == 0
            if m.unknown_children:
                st["meshes_with_unknown_chunks"] += 1
            low = (m.name or "").lower()
            if "_lod" in low:
                lod_names["lod" + low.rsplit("_lod", 1)[1][:1]] += 1
            # Is the mesh matrix the world matrix of its scene node?
            sn = hx.scene_nodes[m.node_id]
            diff = max(abs(sn.world[i][j] - m.xform[i][j]) for i in range(4) for j in range(4)) if m.xform else None
            xform_vs_world["equal" if diff is not None and diff < 1e-2 else "differs"] += 1
            if m.face_mtl:
                for mid in set(m.face_mtl):
                    mtl_hit["face mtl id found" if hx.material_by_id(mid) else "face mtl id missing"] += 1
    print("hx files: %d, parsed OK: %d, failed: %d" % (len(files), ok, len(fails)))
    for p, e in fails:
        print("  FAIL", p, e)
    print("totals:", dict(st))
    if vcounts:
        vs = sorted(vcounts)
        fs = sorted(fcounts)
        print("vertices per mesh: min %d median %d max %d, total %d" % (vs[0], vs[len(vs) // 2], vs[-1], sum(vs)))
        print("triangles per mesh: min %d median %d max %d, total %d" % (fs[0], fs[len(fs) // 2], fs[-1], sum(fs)))
    print("mesh names by LOD suffix:", dict(sorted(lod_names.items())))
    print("texture slots:", dict(tex_slots))
    print("material param float counts:", dict(mtl_param_len))
    print("mesh xform vs scene-node world matrix:", dict(xform_vs_world))
    print("face material ids:", dict(mtl_hit))
    return len(fails) == 0


def main(argv):
    if len(argv) >= 3 and argv[1] == "--dump":
        dump(argv[2])
        return 0
    if len(argv) >= 4 and argv[1] == "--obj":
        name = None
        if "--mesh" in argv:
            name = argv[argv.index("--mesh") + 1]
        print(export_obj(argv[2], argv[3], name))
        return 0
    if len(argv) == 2:
        return 0 if survey(argv[1]) else 1
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
