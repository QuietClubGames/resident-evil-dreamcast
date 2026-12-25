"""Make a costume's dress file: the skirt of a playable model bends with the legs.

    make_dress.py COSTUME_FOLDER [MODEL]

MODEL is the playable model in COSTUME_FOLDER (default CHAR11.EMD, Jill's).
Writes DRESS.DAT beside it, which the game reads with the costume
(DressDeform.cpp). Without the file the costume works as before.

A playable model puts every point on exactly one bone, so a skirt on the hips
stays still while the legs go through it. The game instead bends the skirt
each frame: each of its points follows the hips at the waist and, further
down, more and more of the thigh on its side (both thighs in the middle of
the back, so the cloth stretches between them rather than tearing), and any
point that ends up inside a leg is pushed back out to the leg's surface.

The skirt is found in the hips part (body part 2): the piece of it, joined by
its triangles, that reaches down past the middle of the thigh. Each of its
points is written with its position (the model's own numbers, hips space,
y down) and how much it follows each thigh (4096 = all of it):

    'DRS1', u8 hips, l_thigh, l_shin, r_thigh, r_shin, 0, 0, 0,
    u16 thigh radius, u16 shin radius, u16 count,
    count x (s16 x, y, z, u16 left, u16 right)

The legs' radii are measured from the model's own thighs and shins.
"""
import os
import struct
import sys

HIPS, L_THIGH, L_SHIN, R_THIGH, R_SHIN = 2, 3, 4, 6, 7
# How much of a thigh's swing the hem takes. All of it made the skirt fly out
# behind a leg swung back like a flag; cloth mostly hangs, and the legs push
# it where they reach it (the game's push-out).
FOLLOW = 0.4


def find(folder, name):
    for f in os.listdir(folder):
        if f.upper() == name.upper():
            return os.path.join(folder, f)
    raise SystemExit('%s: no %s' % (folder, name))


def objects(b):
    """-> [(points, [triangle point indices])] per body part (the PC TMD)."""
    at = struct.unpack_from('<4I', b, len(b) - 16)[2]
    count = struct.unpack_from('<I', b, at + 8)[0]
    base = at + 12
    out = []
    for i in range(count):
        vt, nv, nt, nn, pt, npr, _ = struct.unpack_from('<7I', b, base + i * 28)
        pts = [struct.unpack_from('<3h', b, base + vt + k * 8) for k in range(nv)]
        tris = []
        o = base + pt
        for k in range(npr):
            ilen = b[o + 1]
            idx = struct.unpack_from('<6H', b, o + 16)
            tris.append((idx[1], idx[3], idx[5]))
            o += 4 + ilen * 4
        out.append((pts, tris))
    return out


def offsets(b):
    """-> each joint's offset from its parent (the EMR's rest positions)."""
    emr = struct.unpack_from('<4I', b, len(b) - 16)[0]
    count = struct.unpack_from('<H', b, emr + 4)[0]
    return [struct.unpack_from('<3h', b, emr + 8 + 6 * j) for j in range(count)]


def radius(points, tip):
    """How thick a limb is: the median distance of its points from
    the line joint -> tip (its own space)."""
    tx, ty, tz = tip
    length2 = tx * tx + ty * ty + tz * tz
    ds = []
    for x, y, z in points:
        t = max(0.0, min(1.0, (x * tx + y * ty + z * tz) / length2))
        dx, dy, dz = x - tx * t, y - ty * t, z - tz * t
        ds.append((dx * dx + dy * dy + dz * dz) ** 0.5)
    ds.sort()
    return int(ds[len(ds) // 2])


def smooth(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


def main():
    if len(sys.argv) not in (2, 3):
        raise SystemExit(__doc__)
    folder = sys.argv[1]
    path = find(folder, sys.argv[2] if len(sys.argv) == 3 else 'CHAR11.EMD')
    b = open(path, 'rb').read()
    parts = objects(b)
    off = offsets(b)
    pts, tris = parts[HIPS]

    # The hips part's pieces, joined by triangles.
    link = {i: set() for i in range(len(pts))}
    for t in tris:
        for a in t:
            link[a].update(t)
    seen, pieces = set(), []
    for start in range(len(pts)):
        if start in seen:
            continue
        piece, stack = [], [start]
        while stack:
            v = stack.pop()
            if v in seen:
                continue
            seen.add(v)
            piece.append(v)
            stack += link[v] - seen
        pieces.append(piece)
    knee = off[L_SHIN][1]                       # the thigh's length, y down
    crotch = off[L_THIGH][1]                    # the thighs' joints below the hips' origin
    skirt = [p for p in pieces if max(pts[i][1] for i in p) > crotch + knee // 2]
    if not skirt:
        raise SystemExit('%s: no skirt in the hips part (nothing there reaches past mid-thigh)' % path)
    skirt = sorted(i for p in skirt for i in p)
    hem = max(pts[i][1] for i in skirt)
    z_left, z_right = off[L_THIGH][2], off[R_THIGH][2]

    entries = []
    for i in skirt:
        x, y, z = pts[i]
        down = FOLLOW * smooth((y - crotch) / float(max(1, hem - crotch)))     # 0 at the crotch, FOLLOW at the hem
        side = smooth((z - z_right) / float(z_left - z_right))         # 0 right leg's line, 1 left's
        entries.append((x, y, z, int(round(4096 * down * side)), int(round(4096 * down * (1 - side)))))

    thigh_r = radius(parts[L_THIGH][0] + parts[R_THIGH][0], off[L_SHIN])
    shin_r = radius(parts[L_SHIN][0] + parts[R_SHIN][0], off[L_SHIN + 1])
    out = bytearray(b'DRS1')
    out += struct.pack('<8B', HIPS, L_THIGH, L_SHIN, R_THIGH, R_SHIN, 0, 0, 0)
    out += struct.pack('<3H', thigh_r, shin_r, len(entries))
    for e in entries:
        out += struct.pack('<3h2H', *e)
    dest = os.path.join(folder, 'DRESS.DAT')
    open(dest, 'wb').write(out)
    print('%s: %d skirt points of %d in the hips part, thigh radius %d, shin radius %d, hem %d below the hips'
          % (dest, len(entries), len(pts), thigh_r, shin_r, hem))


if __name__ == '__main__':
    main()
