"""Read a Nintendo DS joint animation (NSBCA, "BCA0").

A BCA0 holds a JNT0 block: an NNS dictionary of animations, each starting
"J\\0AC": u16 frame count, u16 object count, u32 unknown, u32 offsets of the
pivot and basis rotation tables, then a u16 offset per object (one object
per model node, in the model's node order) to its tracks.

An object's tracks: u16 flags, u8 unused, u8 node index, then translation
(x, y, z), rotation and scale, each either absent (the node keeps its rest
value), constant or keyframed.

    flags bit 0       the object is not animated at all
    bits 1-2          no translation track
    bits 3, 4, 5      translation x, y, z is a constant (an fx32)
    bits 6-7          no rotation track
    bit 8             the rotation is a constant
    bits 9-10         no scale track
    bits 11, 12, 13   scale x, y, z is a constant

A keyframed track is an "info" word and a data offset (from the animation's
start). info: bits 0-15 start frame, 16-27 end frame, 28-29 data width (0 =
32-bit fx, else 16-bit fx), 30-31 rate (one sample every 2^rate frames).

A rotation is a u16 reference: bit 15 set = the pivot table (3 u16: select
and signs, a, b - a matrix of one +-1 and a 2x2 rotation block), else the
basis table (5 u16 holding two unit columns at 1.0.12 fixed point, packed
13+13+13+13+13 bits plus their low 3 bits; the third column is their cross
product).

This follows apicula's reader (scurest/apicula, src/nitro/animation.rs and
rotation.rs). Matrices here are row-major, acting on column vectors.
"""
import struct


def fx32(v):
    return (v - (1 << 32) if v & 0x80000000 else v) / 4096.0


def fx16(v):
    return (v - 65536 if v & 0x8000 else v) / 4096.0


def fx13(v):
    v &= 0x1FFF
    return (v - 8192 if v & 0x1000 else v) / 4096.0


def bits(v, lo, hi):
    return (v >> lo) & ((1 << (hi - lo)) - 1)


def cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def from_cols(c0, c1, c2):
    return [[c0[0], c1[0], c2[0]], [c0[1], c1[1], c2[1]], [c0[2], c1[2], c2[2]]]


# the nine pivot layouts as apicula writes them: three columns each
def pivot_mat(sel, neg, a, b):
    o = -1.0 if neg & 1 else 1.0
    c = -b if neg & 2 else b
    d = -a if neg & 4 else a
    cols = {
        0: ([o, 0, 0], [0, a, b], [0, c, d]),
        1: ([0, o, 0], [a, 0, b], [c, 0, d]),
        2: ([0, 0, o], [a, b, 0], [c, d, 0]),
        3: ([0, a, b], [o, 0, 0], [0, c, d]),
        4: ([a, 0, b], [0, o, 0], [c, 0, d]),
        5: ([a, b, 0], [0, 0, o], [c, d, 0]),
        6: ([0, a, b], [0, c, d], [o, 0, 0]),
        7: ([a, 0, b], [c, 0, d], [0, o, 0]),
        8: ([a, b, 0], [c, d, 0], [0, 0, o]),
    }.get(sel)
    if cols is None:
        return [[-a, 0, 0], [0, 0, 0], [0, 0, 0]]
    return from_cols(*cols)


def basis_mat(d):
    inp = [d[4], d[0], d[1], d[2], d[3]]
    out = [0] * 6
    for i in range(5):
        out[i] = bits(inp[i], 3, 16)
        out[5] = (out[5] << 3) | bits(inp[i], 0, 3)
    a = [fx13(out[1]), fx13(out[2]), fx13(out[3])]
    b = [fx13(out[4]), fx13(out[0]), fx13(out[5])]
    return from_cols(a, b, cross(a, b))


class Animation:
    """One animation: .frames, and .objects[i] = per node a dict of tracks
    ('t' -> 3 axes, 'r', 's' -> 3 axes); a track is None (rest value), a
    constant, or (start, end, rate, [values])."""

    def __init__(self, b, at):
        assert b[at:at + 4] == b'J\0AC', 'not a joint animation'
        self.frames, count = struct.unpack_from('<2H', b, at + 4)
        pivot_off, basis_off = struct.unpack_from('<2I', b, at + 12)
        offs = struct.unpack_from('<%dH' % count, b, at + 20)
        self.objects = []

        def matrix(ref):
            idx = ref & 0x7FFF
            if ref & 0x8000:
                selneg, a, bb = struct.unpack_from('<3H', b, at + pivot_off + idx * 6)
                return pivot_mat(bits(selneg, 0, 4), bits(selneg, 4, 8), fx16(a), fx16(bb))
            return basis_mat(struct.unpack_from('<5H', b, at + basis_off + idx * 10))

        for off in offs:
            p = at + off
            flags, _, index = struct.unpack_from('<HBB', b, p)
            p += 4
            obj = {'index': index, 't': [None, None, None], 'r': None, 's': [None, None, None]}
            self.objects.append(obj)
            if flags & 1:
                continue
            if not flags & 6:
                for i in range(3):
                    if flags & (8 << i):
                        obj['t'][i] = fx32(struct.unpack_from('<I', b, p)[0])
                        p += 4
                    else:
                        info, data = struct.unpack_from('<2I', b, p)
                        p += 8
                        obj['t'][i] = self._curve(b, at + data, info, 'f')
            if not flags & 0xC0:
                if flags & 0x100:
                    obj['r'] = matrix(struct.unpack_from('<H', b, p)[0])
                    p += 4
                else:
                    info, data = struct.unpack_from('<2I', b, p)
                    p += 8
                    obj['r'] = self._curve(b, at + data, info, 'r', matrix)
            if not flags & 0x600:
                for i in range(3):
                    if flags & (0x800 << i):
                        obj['s'][i] = fx32(struct.unpack_from('<I', b, p)[0])
                        p += 8
                    else:
                        info, data = struct.unpack_from('<2I', b, p)
                        p += 8
                        obj['s'][i] = self._curve(b, at + data, info, 's')

    def _curve(self, b, at, info, kind, matrix=None):
        # A track sampled every 2^rate frames holds a value for each sampled
        # frame up to `end` (the last frame it can interpolate to, inclusive)
        # and then one for each frame after it (the DS's own reader,
        # NNS_G3d getRotDataEx / getTransDataEx: index (end >> rate) + (frame
        # & (2^rate - 1)) past `end`). Reading only (end - start) >> rate
        # values dropped the value at `end` and the frames after it: the last
        # 2-4 frames of such a move stood still (16 Nov).
        start, end = bits(info, 0, 16), bits(info, 16, 28)
        width, rate = bits(info, 28, 30), bits(info, 30, 32)
        if rate == 0:
            n = end - start
        else:
            n = ((end - start) >> rate) + 1 + max(0, min((1 << rate) - 1, self.frames - 1 - end))
        vals = []
        for k in range(n):
            if kind == 'r':
                vals.append(matrix(struct.unpack_from('<H', b, at + k * 2)[0]))
            elif kind == 'f':
                vals.append(fx32(struct.unpack_from('<I', b, at + k * 4)[0]) if width == 0
                            else fx16(struct.unpack_from('<H', b, at + k * 2)[0]))
            else:   # scale: pairs, the first of each kept
                vals.append(fx32(struct.unpack_from('<I', b, at + k * 8)[0]) if width == 0
                            else fx16(struct.unpack_from('<H', b, at + k * 4)[0]))
        return (start, end, rate, vals)

    @staticmethod
    def sample(track, frame, rotation=False):
        """A track's value at a whole frame (None = rest)."""
        if track is None or not isinstance(track, tuple):
            return track
        start, end, rate, vals = track
        if not vals:
            return None
        if frame <= start:
            return vals[0]
        k = frame - start
        mask = (1 << rate) - 1
        if rate and frame > end and (k & mask):     # past the last sampled frame: its own value
            return vals[min(((end - start) >> rate) + (k & mask), len(vals) - 1)]
        i = k >> rate
        if i >= len(vals) - 1:
            return vals[-1]
        f = (k & mask) / float(1 << rate)
        a, b = vals[i], vals[i + 1]
        if f == 0:
            return a
        if rotation:
            return [[a[r][c] * (1 - f) + b[r][c] * f for c in range(3)] for r in range(3)]
        return a * (1 - f) + b * f


def read(b):
    """A BCA0 file -> [(name, Animation)]."""
    assert b[:4] == b'BCA0', 'not an NSBCA'
    count = struct.unpack_from('<H', b, 14)[0]
    blocks = struct.unpack_from('<%dI' % count, b, 16)
    jnt = next(o for o in blocks if b[o:o + 4] == b'JNT0')
    at = jnt + 8
    n = b[at + 1]
    unit = struct.unpack_from('<H', b, at + 12 + n * 4)[0]
    data = at + 12 + n * 4 + 4
    names = data + unit * n
    out = []
    for i in range(n):
        name = b[names + i * 16:names + i * 16 + 16].split(b'\0')[0].decode('latin-1')
        off = struct.unpack_from('<I', b, data + i * unit)[0]
        out.append((name, Animation(b, jnt + off)))
    return out
