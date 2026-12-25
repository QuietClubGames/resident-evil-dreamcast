"""Read a Nintendo DS model (NSBMD, "BMD0"): its nodes, materials, textures
and the triangles its render commands draw.

A BMD0 holds an MDL0 block (the model) and usually a TEX0 block (textures
and palettes). Names are kept in NNS dictionaries. The model's SBC is a short
byte program: NODEDESC computes a node's matrix from its parent's and stores
it in a matrix-stack slot, MAT picks a material and SHP draws a shape, whose
display list is packed GX commands - MTX_RESTORE picks the stack slot its
vertices are placed by, and they are given in that node's own space.

Positions here are model units (the display list's values times the model's
position scale); normals are unit length; texture coordinates are texels.
"""
import struct


def fx(v):
    return v / 4096.0


def s16(v):
    return v - 65536 if v & 0x8000 else v


def s10(v):
    return v - 1024 if v & 512 else v


def read_dict(b, at):
    """An NNS dictionary -> [(name, entry offset)]."""
    count = b[at + 1]
    entries = at + 12 + count * 4
    unit = struct.unpack_from('<H', b, entries)[0]
    data = entries + 4
    names = data + unit * count
    return [(b[names + i * 16:names + i * 16 + 16].split(b'\0')[0].decode('latin-1'), data + i * unit)
            for i in range(count)]


def node_transform(b, at):
    """A node's rest transform -> (translation, 3x3 rotation rows, scale)."""
    flag, m0 = struct.unpack_from('<Hh', b, at)
    p = at + 4
    t, s = (0.0, 0.0, 0.0), (1.0, 1.0, 1.0)
    r = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
    if not flag & 1:
        t = tuple(fx(x) for x in struct.unpack_from('<3i', b, p))
        p += 12
    if not flag & 2:
        if flag & 8:                                    # pivot-compressed
            a, c = (fx(x) for x in struct.unpack_from('<2h', b, p))
            p += 4
            pivot, neg = (flag >> 4) & 15, (flag >> 8) & 15
            r = [[0.0] * 3 for _ in range(3)]
            row, col = pivot // 3, pivot % 3
            r[row][col] = -1.0 if neg & 1 else 1.0
            rows = [i for i in range(3) if i != row]
            cols = [j for j in range(3) if j != col]
            r[rows[0]][cols[0]] = a
            r[rows[0]][cols[1]] = -c if neg & 2 else c
            r[rows[1]][cols[0]] = -a if neg & 4 else a
            r[rows[1]][cols[1]] = -c if neg & 8 else c
        else:
            rest = struct.unpack_from('<8h', b, p)
            p += 16
            v = [fx(m0)] + [fx(x) for x in rest]
            r = [v[0:3], v[3:6], v[6:9]]
    if not flag & 4:
        s = tuple(fx(x) for x in struct.unpack_from('<3i', b, p))
    return t, r, s


class Model:
    def __init__(self, b):
        assert b[:4] == b'BMD0', 'not an NSBMD'
        self.raw = b
        count = struct.unpack_from('<H', b, 14)[0]
        blocks = struct.unpack_from('<%dI' % count, b, 16)
        mdl = next(o for o in blocks if b[o:o + 4] == b'MDL0')
        tex = next((o for o in blocks if b[o:o + 4] == b'TEX0'), None)
        self.name, entry = read_dict(b, mdl + 8)[0]
        M = mdl + struct.unpack_from('<I', b, entry)[0]
        size, sbc, mats, shapes, env = struct.unpack_from('<5I', b, M)
        self.pos_scale = fx(struct.unpack_from('<i', b, M + 0x1C)[0])
        self.nodes = []
        for name, e in read_dict(b, M + 0x40):
            self.nodes.append((name, node_transform(b, M + 0x40 + struct.unpack_from('<I', b, e)[0])))
        MA = M + mats
        tex_dict, pal_dict = struct.unpack_from('<2H', b, MA)
        self.materials = []
        for name, e in read_dict(b, MA + 4):
            p = MA + struct.unpack_from('<I', b, e)[0]
            teximg = struct.unpack_from('<I', b, p + 0x14)[0]
            w, h = struct.unpack_from('<2H', b, p + 0x20)
            self.materials.append({'name': name, 'teximg': teximg, 'w': w, 'h': h, 'tex': None, 'pal': None})
        for key, at in (('tex', tex_dict), ('pal', pal_dict)):
            for name, e in read_dict(b, MA + at):
                o, n = struct.unpack_from('<HB', b, e)
                for k in range(n):
                    self.materials[b[MA + o + k]][key] = name
        SH = M + shapes
        self.shapes = []
        for name, e in read_dict(b, SH):
            p = SH + struct.unpack_from('<I', b, e)[0]
            dl_at, dl_size = struct.unpack_from('<2I', b, p + 8)
            self.shapes.append(b[p + dl_at:p + dl_at + dl_size])
        self.sbc = b[M + sbc:M + mats]
        self.textures, self.palettes = {}, {}
        if tex is not None:
            self._read_textures(tex)

    def _read_textures(self, T):
        b = self.raw
        info = struct.unpack_from('<H', b, T + 0x0E)[0]
        data = struct.unpack_from('<I', b, T + 0x14)[0]
        cdata, cinfo = struct.unpack_from('<2I', b, T + 0x24)
        pinfo, pdata = struct.unpack_from('<2I', b, T + 0x34)
        for name, e in read_dict(b, T + info):
            param = struct.unpack_from('<I', b, e)[0]
            fmt = (param >> 26) & 7
            self.textures[name] = {
                'fmt': fmt, 'w': 8 << ((param >> 20) & 7), 'h': 8 << ((param >> 23) & 7),
                'at': T + (cdata if fmt == 5 else data) + ((param & 0xFFFF) << 3),
                'index_at': T + cinfo + ((param & 0xFFFF) << 2), 'colour0_clear': (param >> 29) & 1}
        for name, e in read_dict(b, T + pinfo):
            self.palettes[name] = T + pdata + (struct.unpack_from('<H', b, e)[0] << 3)

    # ------------------------------------------------------------------
    def texture(self, material):
        """A material's texture as (w, h, [(r, g, b, a)]), or None."""
        mat = self.materials[material]
        t = self.textures.get(mat['tex'])
        if t is None:
            return None
        return decode(self.raw, t, self.palettes.get(mat['pal']))

    def triangles(self, allow_scale=False, allow_rotate=False):
        """Run the SBC in the rest pose.

        -> (nodes' world translations, [(material, [(node, local position,
        normal, (s, t))] * 3)]) - each corner with the node it is placed by.
        allow_scale: accept nodes scaled at rest (the caller applies the
        scales; the world translations here ignore them).
        """
        world = {}
        slot_node = {}
        tris = []
        material = None
        current = None                  # the node whose matrix the GX holds
        sbc = self.sbc
        i = 0
        while i < len(sbc):
            op = sbc[i]
            cmd = op & 0x1F
            if cmd == 0x00:
                i += 1
            elif cmd == 0x01:
                break
            elif cmd == 0x02:
                i += 3
            elif cmd == 0x03:
                current = slot_node.get(sbc[i + 1])
                i += 2
            elif cmd == 0x04:
                material = sbc[i + 1]
                i += 2
            elif cmd == 0x05:
                tris += self._shape(self.shapes[sbc[i + 1]], material, slot_node, current)
                i += 2
            elif cmd == 0x06:
                node, parent = sbc[i + 1], sbc[i + 2]
                p = i + 4
                if op & 0x20:
                    slot_node[sbc[p]] = node
                    p += 1
                if op & 0x40:
                    p += 1
                t = self.nodes[node][1][0]
                base = world.get(parent, (0.0, 0.0, 0.0)) if parent != node else (0.0, 0.0, 0.0)
                world[node] = tuple(base[k] + t[k] for k in range(3))
                current = node
                i = p
            elif cmd in (0x07, 0x08):
                i += 2 + (1 if op & 0x20 else 0) + (1 if op & 0x40 else 0)
            elif cmd == 0x09:
                raise ValueError('skinned (NODEMIX) models are not handled')
            elif cmd == 0x0A:
                i += 9
            elif cmd == 0x0B:
                i += 1
            elif cmd in (0x0C, 0x0D):
                i += 3
            else:
                raise ValueError('SBC command %#x at %d' % (op, i))
        for node, (name, (t, r, s)) in enumerate(self.nodes):
            if (r != [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]] and not allow_rotate) or (s != (1.0, 1.0, 1.0) and not allow_scale):
                raise ValueError('node %s is rotated or scaled at rest; only translations are handled' % name)
        return world, tris

    def _shape(self, dl, material, slot_node, node):
        out = []
        pos = [0.0, 0.0, 0.0]
        normal = (0.0, 1.0, 0.0)
        st = (0.0, 0.0)
        kind = 0
        corners = []
        scale = self.pos_scale

        def vertex():
            corners.append((node, tuple(c * scale for c in pos), normal, st))
            n = len(corners)
            if kind == 0 and n % 3 == 0:
                out.append((material, corners[-3:]))
            elif kind == 1 and n % 4 == 0:
                a, b, c, d = corners[-4:]
                out.append((material, [a, b, c]))
                out.append((material, [a, c, d]))
            elif kind == 2 and n >= 3:
                a, b, c = corners[-3:]
                out.append((material, [a, b, c] if n % 2 else [b, a, c]))
            elif kind == 3 and n >= 4 and n % 2 == 0:
                a, b, c, d = corners[-4:]
                out.append((material, [a, b, d]))
                out.append((material, [a, d, c]))

        i = 0
        while i + 4 <= len(dl):
            ops = dl[i:i + 4]
            i += 4
            for op in ops:
                n = PARAMS.get(op)
                if n is None:
                    raise ValueError('GX command %#x' % op)
                ps = struct.unpack_from('<%dI' % n, dl, i) if n else ()
                i += 4 * n
                if op == 0x14:
                    node = slot_node.get(ps[0] & 31)
                elif op in (0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C):
                    raise ValueError('a display list changes the matrix (GX %#x)' % op)
                elif op == 0x21:
                    v = ps[0]
                    normal = (s10(v & 1023) / 512.0, s10((v >> 10) & 1023) / 512.0, s10((v >> 20) & 1023) / 512.0)
                elif op == 0x22:
                    st = (s16(ps[0] & 0xFFFF) / 16.0, s16(ps[0] >> 16) / 16.0)
                elif op == 0x23:
                    pos = [fx(s16(ps[0] & 0xFFFF)), fx(s16(ps[0] >> 16)), fx(s16(ps[1] & 0xFFFF))]
                    vertex()
                elif op == 0x24:
                    v = ps[0]
                    pos = [s10(v & 1023) / 64.0, s10((v >> 10) & 1023) / 64.0, s10((v >> 20) & 1023) / 64.0]
                    vertex()
                elif op in (0x25, 0x26, 0x27):
                    a, c = fx(s16(ps[0] & 0xFFFF)), fx(s16(ps[0] >> 16))
                    pos = [a, c, pos[2]] if op == 0x25 else [a, pos[1], c] if op == 0x26 else [pos[0], a, c]
                    vertex()
                elif op == 0x28:
                    v = ps[0]
                    pos = [pos[0] + s10(v & 1023) / 4096.0, pos[1] + s10((v >> 10) & 1023) / 4096.0,
                           pos[2] + s10((v >> 20) & 1023) / 4096.0]
                    vertex()
                elif op == 0x40:
                    kind = ps[0] & 3
                    corners = []
        return out


PARAMS = {0x00: 0, 0x10: 1, 0x11: 0, 0x12: 1, 0x13: 1, 0x14: 1, 0x15: 0, 0x16: 16, 0x17: 12, 0x18: 16,
          0x19: 12, 0x1A: 9, 0x1B: 3, 0x1C: 3, 0x20: 1, 0x21: 1, 0x22: 1, 0x23: 2, 0x24: 1, 0x25: 1,
          0x26: 1, 0x27: 1, 0x28: 1, 0x29: 1, 0x2A: 1, 0x2B: 1, 0x30: 1, 0x31: 1, 0x32: 1, 0x33: 1,
          0x34: 32, 0x40: 1, 0x41: 0, 0x50: 1, 0x60: 1, 0x70: 3, 0x71: 2, 0x72: 1}


def rgb555(c):
    return ((c & 31) * 255 // 31, ((c >> 5) & 31) * 255 // 31, ((c >> 10) & 31) * 255 // 31)


def decode(b, t, pal_at):
    """A TEX0 texture -> (w, h, [(r, g, b, a)])."""
    w, h, fmt, at = t['w'], t['h'], t['fmt'], t['at']

    def colour(i):
        return rgb555(struct.unpack_from('<H', b, pal_at + i * 2)[0])

    px = []
    if fmt == 7:                                        # direct colour
        for i in range(w * h):
            c = struct.unpack_from('<H', b, at + i * 2)[0]
            px.append(rgb555(c) + (255 if c & 0x8000 else 0,))
    elif fmt in (2, 3, 4):                              # 4, 16, 256 colours
        bits = {2: 2, 3: 4, 4: 8}[fmt]
        per = 8 // bits
        for i in range(w * h):
            index = (b[at + i // per] >> ((i % per) * bits)) & ((1 << bits) - 1)
            px.append(colour(index) + (0 if t['colour0_clear'] and index == 0 else 255,))
    elif fmt in (1, 6):                                 # A3I5, A5I3
        for i in range(w * h):
            v = b[at + i]
            index, alpha = (v & 31, (v >> 5) * 255 // 7) if fmt == 1 else (v & 7, (v >> 3) * 255 // 31)
            px.append(colour(index) + (alpha,))
    elif fmt == 5:                                      # 4x4 texel blocks
        px = [(0, 0, 0, 0)] * (w * h)
        across = w // 4
        for k in range(across * (h // 4)):
            word = struct.unpack_from('<I', b, at + k * 4)[0]
            info = struct.unpack_from('<H', b, t['index_at'] + k * 2)[0]
            base = pal_at + (info & 0x3FFF) * 4
            mode = info >> 14
            c = [rgb555(struct.unpack_from('<H', b, base + i * 2)[0]) for i in range(4 if mode in (0, 2) else 2)]
            if mode == 0:
                cols = [c[0] + (255,), c[1] + (255,), c[2] + (255,), (0, 0, 0, 0)]
            elif mode == 1:
                cols = [c[0] + (255,), c[1] + (255,),
                        tuple((c[0][i] + c[1][i]) // 2 for i in range(3)) + (255,), (0, 0, 0, 0)]
            elif mode == 2:
                cols = [x + (255,) for x in c]
            else:
                cols = [c[0] + (255,), c[1] + (255,),
                        tuple((c[0][i] * 5 + c[1][i] * 3) // 8 for i in range(3)) + (255,),
                        tuple((c[0][i] * 3 + c[1][i] * 5) // 8 for i in range(3)) + (255,)]
            bx, by = (k % across) * 4, (k // across) * 4
            for y in range(4):
                for x in range(4):
                    px[(by + y) * w + bx + x] = cols[(word >> ((y * 4 + x) * 2)) & 3]
    else:
        raise ValueError('texture format %d' % fmt)
    return w, h, px
