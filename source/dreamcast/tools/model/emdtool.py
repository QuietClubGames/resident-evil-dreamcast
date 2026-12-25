#!/usr/bin/env python3
"""Take RE1 models out to Blender and back (glTF, .glb).

    emdtool.py export MODEL.EMD OUT.glb
    emdtool.py export-ds ROM DSMODEL BASE.EMD OUT.glb
    emdtool.py list-ds ROM
    emdtool.py import IN.glb BASE.EMD OUT.EMD [--animations] [--player] [--new-skeleton]
    emdtool.py export-weapon CHAR.EMD Wxx.EMW OUT.glb
    emdtool.py import IN.glb CHAR.EMD OUT.EMW --weapon Wxx.EMW [--animations]
    emdtool.py info MODEL.EMD

export writes a PC model (Enemy/*.EMD) as one .glb that Blender opens with
File > Import > glTF 2.0: an armature (one bone per part, named 00_chest,
01_head ...), the mesh with every vertex on exactly one bone, the texture
sheet, and each of the model's animations as an action (anim_00, anim_01 ...,
30 frames a second).

export-ds does the same for a Deadly Silence character model (list-ds names
them): its mesh and texture are put on BASE.EMD's skeleton the way
dreamcast/tools/ds/costume.py makes the DS costumes, so it comes out with
the PC character's bones and animations.

import turns a .glb back into a game model. BASE.EMD is the model it
replaces (the same character's): what the .glb does not carry is taken from
it. The mesh, the texture and the bones' positions always come from the
.glb; the animations only with --animations (an action named anim_NN
replaces the model's animation NN; a higher NN adds one, for new code to
use). --player checks the size limits of a playable model (CHAR10/11/12/13).
export-weapon shows a character holding a weapon: the weapon file's moves
(walking, running, aiming and firing live in Players/Wxx.EMW, one file per
weapon; W00 is the empty-handed one) on the character's body, with the
weapon's hand-and-gun part in place of the right hand. Imported back with
--weapon, it writes the weapon file: those moves (with --animations) and the
right hand's triangles as its hand-and-gun part.
--new-skeleton is for a new creature: the bones are the .glb's own (named
00_..., 01_..., 00 the root), every animation comes from its actions, and
BASE.EMD only lends its texture layout. A new creature needs game code to
behave; the file alone is its body and moves.

The game's rules, which import checks and explains:
  - every vertex follows one bone (the strongest of its weights is used);
  - the bones keep BASE.EMD's names and parents (moving them is fine);
  - one texture sheet, the size of BASE.EMD's, reduced to the game's 255
    colours a page;
  - a playable model must fit the player's model buffer.

Coordinates: the game's units are about a millimetre with Y down; the .glb
is in metres with Y up (Blender shows it standing on the floor, facing -Y).

Plain Python, nothing to install (rimage.py does its pictures): it runs as
python3 dreamcast/tools/model/emdtool.py ... under WSL or Windows, and inside
Blender as the RE1 add-on (blender_re1/). export-ds alone needs Pillow (the
DS reader).
"""
import json
import math
import os
import struct
import sys


HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'ds'))
from rimage import Picture, png_decode, png_encode, reduce_colours, nearest   # noqa: E402

SCALE = 0.001           # game units -> metres
FPS = 30                # the game's animations
PLAYER_PARENTS = [None, 0, 0, 2, 3, 4, 2, 6, 7, 0, 9, 10, 0, 12, 13]     # the playable models' skeleton
HUMAN = ['chest', 'head', 'hips', 'L_thigh', 'L_shin', 'L_foot', 'R_thigh', 'R_shin', 'R_foot',
         'L_upperarm', 'L_forearm', 'L_hand', 'R_upperarm', 'R_forearm', 'R_hand']
MODEL_BUFFER = 52224 + 8192     # g_entityModelBuffer on the Dreamcast (ENTITY_MODEL_BUFFER_SIZE)
MODEL_REGION = MODEL_BUFFER + 56320 + 16384
JOINT_ROOM = 2048


# ----------------------------------------------------------------------------
# small maths
# ----------------------------------------------------------------------------
def mat_mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def mat_vec(m, v, w=1.0):
    return [m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2] + m[i][3] * w for i in range(3)]


def mat_inv(m):
    """Inverse of an affine 4x4 (rotation/scale + translation)."""
    a = [row[:3] for row in m[:3]]
    det = (a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0])
           + a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]))
    inv = [[(a[(j + 1) % 3][(i + 1) % 3] * a[(j + 2) % 3][(i + 2) % 3]
             - a[(j + 1) % 3][(i + 2) % 3] * a[(j + 2) % 3][(i + 1) % 3]) / det for j in range(3)] for i in range(3)]
    t = [-sum(inv[i][k] * m[k][3] for k in range(3)) for i in range(3)]
    return [inv[0] + [t[0]], inv[1] + [t[1]], inv[2] + [t[2]], [0, 0, 0, 1]]


def quat_mat(q):
    x, y, z, w = q
    n = math.sqrt(x * x + y * y + z * z + w * w) or 1.0
    x, y, z, w = x / n, y / n, z / n, w / n
    return [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
            [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
            [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]


def mat_quat(m):
    tr = m[0][0] + m[1][1] + m[2][2]
    if tr > 0:
        s = math.sqrt(tr + 1.0) * 2
        q = ((m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, 0.25 * s)
    elif m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        s = math.sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2
        q = (0.25 * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s, (m[2][1] - m[1][2]) / s)
    elif m[1][1] > m[2][2]:
        s = math.sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2
        q = ((m[0][1] + m[1][0]) / s, 0.25 * s, (m[1][2] + m[2][1]) / s, (m[0][2] - m[2][0]) / s)
    else:
        s = math.sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2
        q = ((m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25 * s, (m[1][0] - m[0][1]) / s)
    return q


def trs(t=(0, 0, 0), q=(0, 0, 0, 1), s=(1, 1, 1)):
    r = quat_mat(q)
    return [[r[0][0] * s[0], r[0][1] * s[1], r[0][2] * s[2], t[0]],
            [r[1][0] * s[0], r[1][1] * s[1], r[1][2] * s[2], t[1]],
            [r[2][0] * s[0], r[2][1] * s[1], r[2][2] * s[2], t[2]],
            [0, 0, 0, 1]]


def rot3(m):
    """The rotation of an affine 4x4, scale removed."""
    cols = [[m[i][j] for i in range(3)] for j in range(3)]
    cols = [[c / (math.sqrt(sum(x * x for x in col)) or 1.0) for c in col] for col in cols]
    return [[cols[j][i] for j in range(3)] for i in range(3)]


def m3mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]


def m3t(a):
    return [[a[j][i] for j in range(3)] for i in range(3)]


# A joint's rotation in the model file's own space (Y down): Rx(x) Ry(y)
# Rz(z), angles in 4096ths of a turn - the PlayStation's RotMatrix. The PC
# game keeps its matrices Y-flipped: RotMatrix (0x00409df0) builds
# Rx(-x) Ry(y) Rz(-z) (GteRotationMatrixCalc on 0x1000-x, y, 0x1000-z), which
# is S Rx(x) Ry(y) Rz(z) S with S = diag(1, -1, 1), and ApplyMatrixLV flips
# Y around every offset it turns; the two cancel. Using the flipped form here
# directly (as this tool first did) bent every joint partly the wrong way.
def game_matrix(a):
    sx, sy, sz = (a[0] * 2 * math.pi / 4096, a[1] * 2 * math.pi / 4096, a[2] * 2 * math.pi / 4096)
    cx, cy, cz, snx, sny, snz = math.cos(sx), math.cos(sy), math.cos(sz), math.sin(sx), math.sin(sy), math.sin(sz)
    return [[cz * cy, -cy * snz, sny],
            [snx * sny * cz + cx * snz, cx * cz - snx * snz * sny, -snx * cy],
            [snx * snz - cx * sny * cz, snz * sny * cx + snx * cz, cx * cy]]


def game_angles(m, near=None):
    """The game's angles for rotation `m`. A rotation has two ways to be
    written (x+180, 180-y, z+180 is the same turn); the one nearest `near`
    (the previous frame's) is taken, so the game's blends between frames
    never spin the long way round."""
    sy = math.asin(max(-1.0, min(1.0, m[0][2])))
    if abs(m[0][2]) < 0.99999:
        sz = math.atan2(-m[0][1], m[0][0])
        sx = math.atan2(-m[1][2], m[2][2])
    else:                                   # gimbal: put it all on x
        sz = 0.0
        sx = math.atan2(m[2][1], m[1][1])
    k = 4096 / (2 * math.pi)
    first = [int(round(sx * k)) & 0xFFF, int(round(sy * k)) & 0xFFF, int(round(sz * k)) & 0xFFF]
    second = [(first[0] + 2048) & 0xFFF, (2048 - first[1]) & 0xFFF, (first[2] + 2048) & 0xFFF]
    if near is None:
        near = [0, 0, 0]

    def far(a):
        return sum(min((a[d] - near[d]) % 4096, (near[d] - a[d]) % 4096) for d in range(3))
    return first if far(first) <= far(second) else second


# Game space (Y down, millimetres) <-> glTF (Y up, metres): a half turn
# about X, which keeps handedness, so triangles keep their winding.
C3 = [[1, 0, 0], [0, -1, 0], [0, 0, -1]]


def to_gl(p):
    return [p[0] * SCALE, -p[1] * SCALE, -p[2] * SCALE]


def from_gl(p):
    return [p[0] / SCALE, -p[1] / SCALE, -p[2] / SCALE]


def rot_to_gl(m):
    return m3mul(m3mul(C3, m), C3)


# ----------------------------------------------------------------------------
# the game's model file
# ----------------------------------------------------------------------------
def emd_sections(b):
    """-> [extra EDD, EMR, EDD, TMD, TIM] offsets: the five words that end
    the file (LoadEntityEMD reads them at size - 0x14)."""
    return list(struct.unpack_from('<5I', b, (len(b) & ~3) - 20))


def read_emr(b, at):
    arm, fo, count, size = struct.unpack_from('<4H', b, at)
    rel = [list(struct.unpack_from('<3h', b, at + 8 + i * 6)) for i in range(count)]
    children = []
    for i in range(count):
        n, off = struct.unpack_from('<2H', b, at + arm + i * 4)
        children.append(list(b[at + arm + off:at + arm + off + n]))
    return {'arm': arm, 'fo': fo, 'count': count, 'size': size, 'rel': rel, 'children': children}


def parents_of(children):
    parent = {}
    for i, kids in enumerate(children):
        for c in kids:
            parent[c] = i
    return parent


def read_frame(b, at, emr, index):
    o = at + emr['fo'] + index * emr['size']
    head = struct.unpack_from('<6h', b, o)
    angles = [list(struct.unpack_from('<3h', b, o + 12 + j * 6)) for j in range(emr['count'])]
    return {'pos': list(head[:3]), 'speed': list(head[3:]), 'angles': angles}


def read_edd(b, at):
    first = struct.unpack_from('<2H', b, at)
    anims = []
    for i in range(first[1] // 4):
        count, off = struct.unpack_from('<2H', b, at + i * 4)
        anims.append([struct.unpack_from('<I', b, at + off + k * 4)[0] for k in range(count)])
    return anims


def read_tmd(b, at):
    """-> [(verts, normals, [(((n, v) * 3), (uv * 3), cba, tsb)])] per object."""
    count = struct.unpack_from('<I', b, at + 8)[0]
    base = at + 12
    out = []
    for i in range(count):
        vt, nv, nt, nn, pt, npr, _ = struct.unpack_from('<7I', b, base + i * 28)
        verts = [struct.unpack_from('<3h', b, base + vt + k * 8) for k in range(nv)]
        normals = [struct.unpack_from('<3h', b, base + nt + k * 8) for k in range(nn)]
        prims = []
        o = base + pt
        for k in range(npr):
            if tuple(b[o:o + 4]) != (9, 6, 0, 0x34):
                raise SystemExit('object %d: a primitive that is not a textured triangle (%s)' % (i, b[o:o + 4].hex()))
            u0, v0, cba, u1, v1, tsb, u2, v2 = struct.unpack_from('<BBHBBHBB', b, o + 4)
            idx = struct.unpack_from('<6H', b, o + 16)
            prims.append((((idx[0], idx[1]), (idx[2], idx[3]), (idx[4], idx[5])),
                          ((u0, v0), (u1, v1), (u2, v2)), cba, tsb))
            o += 4 + b[o + 1] * 4
        out.append((verts, normals, prims))
    return out


def clamp16(v):
    return max(-32768, min(32767, int(round(v))))


def write_tmd(objects):
    """objects: [(verts, normals, prims)]. Laid out as the PC's models are:
    the object table, every object's triangles, then every object's points,
    then every object's normals. The game relies on it: the mirror's copy of
    the player (SetupEntityJointAnimation, FUN_0048c020) copies the table up
    to the first object's points and expects the triangles inside that copy;
    points first made the copy just the table, and flipping "its" triangles
    wrote over the room's next allocations (the bathroom crash, room 113)."""
    start = len(objects) * 28
    prim_blocks, vert_blocks, norm_blocks = bytearray(), bytearray(), bytearray()
    places = []
    for verts, normals, prims in objects:
        pt = len(prim_blocks)
        for corners, uv, cba, tsb in prims:
            prim_blocks += struct.pack('<4B', 9, 6, 0, 0x34)
            prim_blocks += struct.pack('<BBHBBHBBH', uv[0][0], uv[0][1], cba, uv[1][0], uv[1][1], tsb,
                                       uv[2][0], uv[2][1], 0)
            prim_blocks += struct.pack('<6H', corners[0][0], corners[0][1], corners[1][0], corners[1][1],
                                       corners[2][0], corners[2][1])
        vt = len(vert_blocks)
        vert_blocks += b''.join(struct.pack('<3hH', *[clamp16(c) for c in v], 0) for v in verts)
        nt = len(norm_blocks)
        norm_blocks += b''.join(struct.pack('<3hH', *[clamp16(c) for c in n], 0) for n in normals)
        places.append((vt, len(verts), nt, len(normals), pt, len(prims)))
    vbase = start + len(prim_blocks)
    nbase = vbase + len(vert_blocks)
    table = b''.join(struct.pack('<7I', vbase + vt, nv, nbase + nt, nn, start + pt, npr, 0)
                     for vt, nv, nt, nn, pt, npr in places)
    return struct.pack('<3I', 0x41, 0, len(objects)) + table + bytes(prim_blocks + vert_blocks + norm_blocks)


def read_tim(b, at):
    """8-bit TIM with a CLUT -> dict with its header values, CLUT rows and
    pixel indices."""
    magic, flags = struct.unpack_from('<2I', b, at)
    if magic != 0x10 or (flags & 3) != 1 or not flags & 8:
        raise SystemExit('the texture is not an 8-bit TIM with a palette (flags %x)' % flags)
    clen, cx, cy, cw, ch = struct.unpack_from('<I4H', b, at + 8)
    clut = list(struct.unpack_from('<%dH' % (cw * ch), b, at + 20))
    ilen, ix, iy, iw, ih = struct.unpack_from('<I4H', b, at + 8 + clen)
    px = b[at + 8 + clen + 12:at + 8 + clen + 12 + iw * 2 * ih]
    return {'cx': cx, 'cy': cy, 'cw': cw, 'ch': ch, 'clut': clut, 'ix': ix, 'iy': iy, 'iw': iw, 'ih': ih,
            'px': px, 'end': at + 8 + clen + ilen}


def rgb555(c):
    return ((c & 31) * 255 // 31, ((c >> 5) & 31) * 255 // 31, ((c >> 10) & 31) * 255 // 31)


def page_of(tim, tsb):
    return (tsb & 0x0F) - tim['ix'] // 64


def clut_row_of(tim, cba):
    return ((cba >> 6) & 0x1FF) - tim['cy']


def page_cluts(tim, objects):
    """The CLUT row each 128-pixel page is drawn with (the one most of its
    triangles name)."""
    pages = tim['iw'] * 2 // 128 or 1
    votes = [{} for _ in range(pages)]
    for verts, normals, prims in objects:
        for corners, uv, cba, tsb in prims:
            p = page_of(tim, tsb)
            if 0 <= p < pages:
                r = clut_row_of(tim, cba)
                votes[p][r] = votes[p].get(r, 0) + 1
    return [max(v, key=v.get) if v else min(p, tim['ch'] - 1) for p, v in enumerate(votes)]


def tim_image(tim, rows):
    w, h = tim['iw'] * 2, tim['ih']
    data = []
    for y in range(h):
        for x in range(w):
            row = rows[min(x // 128, len(rows) - 1)]
            c = tim['clut'][row * tim['cw'] + tim['px'][y * w + x]]
            data.append((rgb555(c) + (255,)) if c & 0x7FFF or c & 0x8000 else (0, 0, 0, 0))
    return Picture(w, h, data)


def quantise(img):
    """RGBA -> (255 CLUT words after a clear entry 0, indices); fully
    transparent pixels take index 0."""
    # in the CLUT's own 5 bits a channel, so close colours that the game
    # cannot tell apart do not use up entries
    def five(c):
        return tuple(((v * 31 + 127) // 255) * 255 // 31 for v in c[:3])
    solid = [five(p) for p in img.px if p[3] >= 128]
    pal = reduce_colours(solid, 255) if solid else [(0, 0, 0)]
    find = nearest(pal)
    idx = bytearray(len(img.px))
    for i, p in enumerate(img.px):
        idx[i] = find(five(p)) + 1 if p[3] >= 128 else 0
    clut = [0]
    for i in range(255):
        r, g, b = pal[i] if i < len(pal) else (0, 0, 0)
        word = (r * 31 + 127) // 255 | ((g * 31 + 127) // 255) << 5 | ((b * 31 + 127) // 255) << 10
        clut.append(word or 0x0421)         # opaque black must not read as clear
    return clut, idx


def write_tim(base, img, rows):
    """`img` (the whole sheet, base's size) as an 8-bit TIM laid out like
    `base`: pages that share a CLUT row are reduced together."""
    w, h = base['iw'] * 2, base['ih']
    if img.size != (w, h):
        img = img.resized(w, h)
    clut = list(base['clut'])
    px = bytearray(w * h)
    for row in sorted(set(rows)):
        pages = [p for p, r in enumerate(rows) if r == row]
        strip = Picture(128 * len(pages), h)
        for k, p in enumerate(pages):
            strip.paste(img.crop(p * 128, 0, p * 128 + 128, h), k * 128, 0)
        words, idx = quantise(strip)
        clut[row * base['cw']:row * base['cw'] + 256] = words
        for k, p in enumerate(pages):
            for y in range(h):
                px[y * w + p * 128:y * w + p * 128 + 128] = idx[y * 128 * len(pages) + k * 128:
                                                                y * 128 * len(pages) + k * 128 + 128]
    out = struct.pack('<II', 0x10, 9)
    out += struct.pack('<I4H', 12 + len(clut) * 2, base['cx'], base['cy'], base['cw'], base['ch'])
    out += struct.pack('<%dH' % len(clut), *clut)
    out += struct.pack('<I4H', 12 + len(px), base['ix'], base['iy'], base['iw'], base['ih']) + bytes(px)
    return out


class Emd:
    def __init__(self, b):
        self.b = b
        self.extra, self.emr_at, self.edd_at, self.tmd_at, self.tim_at = emd_sections(b)
        self.emr = read_emr(b, self.emr_at)
        self.anims = read_edd(b, self.edd_at)
        nframes = max([(f & 0xFFFF) + 1 for a in self.anims for f in a] or [0])
        self.frames = [read_frame(b, self.emr_at, self.emr, i) for i in range(nframes)]
        self.objects = read_tmd(b, self.tmd_at)
        self.tim = read_tim(b, self.tim_at)
        self.parent = parents_of(self.emr['children'])
        n = self.emr['count']
        human = n == 15 and [self.parent.get(i) for i in range(n)] == PLAYER_PARENTS
        self.names = ['%02d_%s' % (i, HUMAN[i]) for i in range(n)] if human else part_names(self)

    def world_rest(self):
        world = {}
        for i in self.order():
            base = world[self.parent[i]] if i in self.parent else [0, 0, 0]
            world[i] = [base[k] + self.emr['rel'][i][k] for k in range(3)]
        return world

    def order(self):
        """Joints parents first."""
        out, todo = [], [i for i in range(self.emr['count']) if i not in self.parent]
        while todo:
            i = todo.pop(0)
            out.append(i)
            todo += self.emr['children'][i]
        return out


def part_names(e):
    """Bone names for a model whose skeleton is not the playable one's,
    read off its shape: chains of bones that reach the floor are legs, the
    highest middle one the head, the others on a side arms; a side's two
    legs front and back; the bones they hang from body, chest or hips.
    Left is +z in game space. Only names: the conversion goes by number."""
    n = e.emr['count']
    par = [e.parent.get(i) for i in range(n)]
    world = e.world_rest()
    # each part's points in the world, rest pose (game space: x forward, y down, z left)
    pts = {}
    for i in range(n):
        verts = e.objects[i][0] if i < len(e.objects) else []
        pts[i] = [[world[i][k] + v[k] for k in range(3)] for v in verts] or [world[i]]
    allp = [p for i in range(n) for p in pts[i]]
    floor = max(p[1] for p in allp)              # y down: the floor is the largest y
    top = min(p[1] for p in allp)
    height = max(floor - top, 1)
    width = max(max(p[2] for p in allp) - min(p[2] for p in allp), 1)
    kids = {i: e.emr['children'][i] for i in range(n)}

    def centre(ids):
        ps = [p for i in ids for p in pts[i]]
        return [sum(p[k] for p in ps) / len(ps) for k in range(3)]
    chains = []
    for leaf in [i for i in range(n) if not kids[i] and par[i] is not None]:
        chain = [leaf]
        j = par[leaf]
        while j is not None and len(kids[j]) == 1 and par[j] is not None:
            chain.insert(0, j)
            j = par[j]
        chains.append((j, chain))
    names = {}
    groups = {}
    mid_z = centre(range(n))[2]
    highest = min(chains, key=lambda c: min(p[1] for i in c[1] for p in pts[i]))[1] if chains else []
    for base, chain in chains:
        c = centre(chain)
        low = max(p[1] for i in chain for p in pts[i])
        dz = c[2] - mid_z
        side = 'L' if dz > 0.03 * width else 'R' if dz < -0.03 * width else ''
        if len(chain) >= 5:
            role = 'segment'
            side = ''
        elif floor - low < 0.12 * height:
            role = 'leg'
        elif chain is highest and not side:
            role = 'head'
        elif not side:
            role = 'tail' if c[0] < centre(range(n))[0] else 'part'
        else:
            role = 'arm'
        groups.setdefault((role, side), []).append((c, chain))
    # a lone bone beside a whole arm on the same side is a part (a shoulder pad, a fin...)
    for (role, side), items in list(groups.items()):
        if role == 'arm' and len(items) > 1 and any(len(ch) > 1 for _, ch in items):
            for it in [it for it in items if len(it[1]) == 1]:
                items.remove(it)
                groups.setdefault(('part', side), []).append(it)
    for (role, side), items in groups.items():
        items.sort(key=lambda t: -t[0][0])          # front first
        if len(items) == 2 and side and role == 'leg':
            tags = ['front', 'back']
        elif len(items) > 1:
            tags = [str(k + 1) for k in range(len(items))]
        else:
            tags = ['']
        for (c, chain), tag in zip(items, tags):
            seg = {('leg', 3): ['thigh', 'shin', 'foot'], ('leg', 2): ['leg', 'foot'],
                   ('arm', 3): ['upperarm', 'forearm', 'hand'], ('arm', 2): ['arm', 'hand'],
                   ('head', 2): ['neck', 'head'], ('head', 3): ['neck', 'head', 'jaw']}.get((role, len(chain)))
            for j, b in enumerate(chain):
                word = seg[j] if seg else (role if len(chain) == 1 else '%s%d' % (role, j + 1))
                if tag in ('front', 'back'):
                    word = tag + '_' + word
                elif tag:
                    word = word + tag if len(chain) <= 3 else '%s%s_%d' % (role, tag, j + 1)
                names[b] = (side + '_' if side else '') + word
    for i in range(n):
        if i in names:
            continue
        roles = {names.get(c, '').split('_')[-1].rstrip('0123456789') for c in kids[i]}
        if par[i] is None:
            names[i] = 'chest' if roles & {'upperarm', 'arm', 'head', 'neck'} and not roles & {'thigh', 'leg'} else 'body'
        elif roles & {'thigh', 'leg'}:
            names[i] = 'hips'
        elif roles & {'upperarm', 'arm', 'head', 'neck'}:
            names[i] = 'chest'
        else:
            names[i] = 'body'
    seen = {}
    out = []
    for i in range(n):
        nm = names[i]
        seen[nm] = seen.get(nm, 0) + 1
        out.append('%02d_%s' % (i, nm if seen[nm] == 1 else nm + str(seen[nm])))
    return out


HAND = 14          # the bone a weapon file's mesh is drawn on (LoadEquippedWeaponAnimation's 0xE)


def weapon_view(body, emw):
    """The character `body` (an Emd) holding the weapon file `emw` (bytes,
    Players/Wxx.EMW): the weapon file's skeleton and moves, its hand-and-gun
    mesh in place of the right hand, the body's texture. A weapon file is
    the skeleton and frames at 0, then the animation table, then one mesh;
    its last two words are where those two start."""
    import copy
    v = copy.copy(body)
    edd_at, tmd_at = struct.unpack_from('<2I', emw, (len(emw) & ~3) - 8)
    v.b = emw
    v.extra, v.emr_at, v.edd_at, v.tmd_at = 0, 0, edd_at, tmd_at
    v.emr = read_emr(emw, 0)
    v.anims = read_edd(emw, edd_at)
    nframes = max([(f & 0xFFFF) + 1 for a in v.anims for f in a] or [0])
    v.frames = [read_frame(emw, 0, v.emr, i) for i in range(nframes)]
    weapon = read_tmd(emw, tmd_at)
    v.objects = list(body.objects)
    v.objects[HAND] = weapon[0]
    v.weapon = True
    return v


# ----------------------------------------------------------------------------
# glb writing
# ----------------------------------------------------------------------------
class Glb:
    def __init__(self):
        self.j = {'asset': {'version': '2.0', 'generator': 'RE1 Dreamcast emdtool'}, 'buffers': [],
                  'bufferViews': [], 'accessors': [], 'nodes': [], 'meshes': [], 'scenes': [{'nodes': []}],
                  'scene': 0}
        self.bin = bytearray()

    def view(self, data, target=None):
        while len(self.bin) % 4:
            self.bin.append(0)
        v = {'buffer': 0, 'byteOffset': len(self.bin), 'byteLength': len(data)}
        if target:
            v['target'] = target
        self.bin += data
        self.j['bufferViews'].append(v)
        return len(self.j['bufferViews']) - 1

    def accessor(self, fmt, kind, rows, comp, target=None, minmax=False):
        flat = [x for r in rows for x in (r if isinstance(r, (list, tuple)) else [r])]
        data = struct.pack('<%d%s' % (len(flat), fmt), *flat)
        a = {'bufferView': self.view(data, target), 'componentType': comp, 'count': len(rows), 'type': kind}
        if minmax:
            n = len(rows[0])
            a['min'] = [min(r[k] for r in rows) for k in range(n)]
            a['max'] = [max(r[k] for r in rows) for k in range(n)]
        self.j['accessors'].append(a)
        return len(self.j['accessors']) - 1

    def save(self, path):
        self.j['buffers'] = [{'byteLength': len(self.bin)}]
        js = json.dumps(self.j, separators=(',', ':')).encode()
        js += b' ' * (-len(js) % 4)
        bn = bytes(self.bin) + b'\0' * (-len(self.bin) % 4)
        out = struct.pack('<3I', 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(bn))
        out += struct.pack('<2I', len(js), 0x4E4F534A) + js + struct.pack('<2I', len(bn), 0x004E4942) + bn
        with open(path, 'wb') as f:
            f.write(out)


def export(emd, out, title):
    g = Glb()
    n = emd.emr['count']
    world = emd.world_rest()
    # bones
    base_node = 0
    for i in range(n):
        node = {'name': emd.names[i], 'translation': to_gl(emd.emr['rel'][i])}
        if emd.emr['children'][i]:
            node['children'] = [base_node + c for c in emd.emr['children'][i]]
        g.j['nodes'].append(node)
    roots = [i for i in range(n) if i not in emd.parent]
    # texture
    rows = page_cluts(emd.tim, emd.objects)
    sheet = tim_image(emd.tim, rows)
    W, H = sheet.size
    g.j['images'] = [{'name': 'sheet', 'mimeType': 'image/png', 'bufferView': g.view(png_encode(sheet))}]
    g.j['samplers'] = [{'magFilter': 9728, 'minFilter': 9728}]
    g.j['textures'] = [{'source': 0, 'sampler': 0}]
    g.j['materials'] = [{'name': title + '_sheet', 'pbrMetallicRoughness': {
        'baseColorTexture': {'index': 0}, 'metallicFactor': 0.0, 'roughnessFactor': 1.0},
        'alphaMode': 'MASK', 'alphaCutoff': 0.5}]
    # mesh: one vertex per distinct corner
    pos, nor, uvs, jnt, wgt, idx = [], [], [], [], [], []
    keys = {}
    for j, (verts, normals, prims) in enumerate(emd.objects[:n]):
        for corners, uv, cba, tsb in prims:
            page = max(0, page_of(emd.tim, tsb))
            tri = []
            for (ni, vi), (u, v) in zip(corners, uv):
                p = to_gl([world[j][k] + verts[vi][k] for k in range(3)])
                nn = normals[ni]
                ln = math.sqrt(sum(c * c for c in nn)) or 1.0
                q = [nn[0] / ln, -nn[1] / ln, -nn[2] / ln]
                t = [(page * 128 + u + 0.5) / W, (v + 0.5) / H]
                key = (tuple(round(c, 6) for c in p), tuple(round(c, 4) for c in q), tuple(t), j)
                if key not in keys:
                    keys[key] = len(pos)
                    pos.append(p)
                    nor.append(q)
                    uvs.append(t)
                    jnt.append([j, 0, 0, 0])
                    wgt.append([1.0, 0.0, 0.0, 0.0])
                tri.append(keys[key])
            # glTF's front face turns counter-clockwise; keep the face that
            # the stored normals point out of in front.
            a, b, c = (pos[k] for k in tri)
            f = [(b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]),
                 (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]),
                 (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])]
            ns = [sum(nor[k][d] for k in tri) for d in range(3)]
            if sum(f[d] * ns[d] for d in range(3)) < 0:
                tri = [tri[0], tri[2], tri[1]]
            idx += tri
    prim = {'attributes': {
        'POSITION': g.accessor('f', 'VEC3', pos, 5126, 34962, True),
        'NORMAL': g.accessor('f', 'VEC3', nor, 5126, 34962),
        'TEXCOORD_0': g.accessor('f', 'VEC2', uvs, 5126, 34962),
        'JOINTS_0': g.accessor('B', 'VEC4', jnt, 5121, 34962),
        'WEIGHTS_0': g.accessor('f', 'VEC4', wgt, 5126, 34962)},
        'indices': g.accessor('I', 'SCALAR', idx, 5125, 34963), 'material': 0}
    g.j['meshes'].append({'name': title, 'primitives': [prim]})
    ibm = []
    for i in range(n):
        t = to_gl(world[i])
        ibm.append([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -t[0], -t[1], -t[2], 1])
    g.j['skins'] = [{'name': title + '_skeleton', 'joints': list(range(n)), 'skeleton': roots[0],
                     'inverseBindMatrices': g.accessor('f', 'MAT4', ibm, 5126)}]
    mesh_node = len(g.j['nodes'])
    g.j['nodes'].append({'name': title, 'mesh': 0, 'skin': 0})
    arm_node = len(g.j['nodes'])
    g.j['nodes'].append({'name': title + '_armature', 'children': roots + [mesh_node]})
    g.j['scenes'][0]['nodes'] = [arm_node]
    # animations
    g.j['animations'] = []
    for a, frames in enumerate(emd.anims):
        if not frames:
            continue
        times = [k / FPS for k in range(len(frames))]
        tacc = g.accessor('f', 'SCALAR', times, 5126)
        g.j['accessors'][tacc]['min'] = [times[0]]
        g.j['accessors'][tacc]['max'] = [times[-1]]
        samplers, channels = [], []
        fr = [emd.frames[f & 0xFFFF] for f in frames]
        for i in range(n):
            quats = []
            for f in fr:
                q = mat_quat(rot_to_gl(game_matrix(f['angles'][i])))
                if quats and sum(q[k] * quats[-1][k] for k in range(4)) < 0:
                    q = tuple(-c for c in q)
                quats.append(q)
            samplers.append({'input': tacc, 'output': g.accessor('f', 'VEC4', quats, 5126),
                             'interpolation': 'LINEAR'})
            channels.append({'sampler': len(samplers) - 1, 'target': {'node': i, 'path': 'rotation'}})
        for r in roots:
            samplers.append({'input': tacc, 'output': g.accessor('f', 'VEC3', [to_gl(f['pos']) for f in fr], 5126),
                             'interpolation': 'LINEAR'})
            channels.append({'sampler': len(samplers) - 1, 'target': {'node': r, 'path': 'translation'}})
        g.j['animations'].append({'name': 'anim_%02d' % a, 'samplers': samplers, 'channels': channels,
                                  'extras': {'speed': [f['speed'] for f in fr], 'flags': [f >> 16 for f in frames]}})
    g.save(out)
    tris = sum(len(p) for v, nn, p in emd.objects[:n])
    print('%s: %d bones, %d triangles, %dx%d texture, %d animations' % (out, n, tris, W, H, len(g.j['animations'])))


# ----------------------------------------------------------------------------
# glb reading
# ----------------------------------------------------------------------------
class GlbIn:
    COMP = {5120: 'b', 5121: 'B', 5122: 'h', 5123: 'H', 5125: 'I', 5126: 'f'}
    SIZE = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}

    def __init__(self, path):
        b = open(path, 'rb').read()
        self.dir = os.path.dirname(os.path.abspath(path))
        if b[:4] == b'glTF':
            jl = struct.unpack_from('<I', b, 12)[0]
            self.j = json.loads(b[20:20 + jl])
            o = 20 + jl
            self.bin = b[o + 8:o + 8 + struct.unpack_from('<I', b, o)[0]] if o < len(b) else b''
        else:
            self.j = json.loads(b)
            self.bin = b''
        self.buffers = []
        for k, buf in enumerate(self.j.get('buffers', [])):
            if 'uri' in buf:
                uri = buf['uri']
                if uri.startswith('data:'):
                    import base64
                    self.buffers.append(base64.b64decode(uri.split(',', 1)[1]))
                else:
                    self.buffers.append(open(os.path.join(self.dir, uri), 'rb').read())
            else:
                self.buffers.append(self.bin)

    def view(self, k):
        v = self.j['bufferViews'][k]
        o = v.get('byteOffset', 0)
        return self.buffers[v['buffer']][o:o + v['byteLength']], v.get('byteStride')

    def read(self, k):
        a = self.j['accessors'][k]
        n, comp, size = a['count'], self.COMP[a['componentType']], self.SIZE[a['type']]
        csize = struct.calcsize(comp)
        data, stride = self.view(a['bufferView'])
        o = a.get('byteOffset', 0)
        stride = stride or csize * size
        out = []
        for i in range(n):
            vals = list(struct.unpack_from('<%d%s' % (size, comp), data, o + i * stride))
            if a.get('normalized'):
                m = {'B': 255.0, 'H': 65535.0, 'b': 127.0, 'h': 32767.0}.get(comp)
                if m:
                    vals = [max(-1.0, v / m) for v in vals]
            out.append(vals if size > 1 else vals[0])
        return out

    def image(self, k):
        img = self.j['images'][k]
        if 'bufferView' in img:
            return png_decode(self.view(img['bufferView'])[0])
        uri = img['uri']
        if uri.startswith('data:'):
            import base64
            return png_decode(base64.b64decode(uri.split(',', 1)[1]))
        from urllib.parse import unquote
        return png_decode(open(os.path.join(self.dir, unquote(uri)), 'rb').read())

    def local(self, k, override=None):
        node = self.j['nodes'][k]
        if 'matrix' in node:
            m = node['matrix']
            return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
        t = node.get('translation', [0, 0, 0])
        q = node.get('rotation', [0, 0, 0, 1])
        s = node.get('scale', [1, 1, 1])
        if override:
            t = override.get('translation', t)
            q = override.get('rotation', q)
            s = override.get('scale', s)
        return trs(t, q, s)

    def parents(self):
        p = {}
        for i, node in enumerate(self.j['nodes']):
            for c in node.get('children', []):
                p[c] = i
        return p

    def worlds(self, overrides=None):
        overrides = overrides or {}
        par = self.parents()
        cache = {}

        def w(k):
            if k not in cache:
                m = self.local(k, overrides.get(k))
                cache[k] = mat_mul(w(par[k]), m) if k in par else m
            return cache[k]
        return [w(k) for k in range(len(self.j['nodes']))]


def sample(times, values, t, rotation):
    if t <= times[0]:
        return values[0]
    if t >= times[-1]:
        return values[-1]
    for k in range(1, len(times)):
        if t <= times[k]:
            a, b = values[k - 1], values[k]
            f = (t - times[k - 1]) / ((times[k] - times[k - 1]) or 1)
            if rotation and sum(a[i] * b[i] for i in range(4)) < 0:
                b = [-c for c in b]
            v = [a[i] + (b[i] - a[i]) * f for i in range(len(a))]
            if rotation:
                n = math.sqrt(sum(c * c for c in v)) or 1.0
                v = [c / n for c in v]
            return v
    return values[-1]


# ----------------------------------------------------------------------------
# import
# ----------------------------------------------------------------------------
def bone_index(name):
    head = name.split('_', 1)[0]
    return int(head) if head.isdigit() else None


def new_skeleton(base, g, skin):
    """Make `base` describe the .glb's own skeleton (a new monster): its
    bones, numbered by their names' NN_, their parents; no animations or
    extra parts of the old model's. Only the texture's layout stays."""
    names = {}
    for k in skin['joints']:
        name = g.j['nodes'][k].get('name', '')
        b = bone_index(name)
        if b is None:
            raise SystemExit('bone "%s": name every bone NN_something, 00 for the root' % name)
        if b in names:
            raise SystemExit('two bones numbered %02d' % b)
        names[b] = name
    n = len(names)
    if sorted(names) != list(range(n)):
        raise SystemExit('the bones must be numbered 00 to %02d without gaps' % (n - 1))
    if n > 64:
        raise SystemExit('%d bones; keep it under 64' % n)
    node_of = {bone_index(g.j['nodes'][k]['name']): k for k in skin['joints']}
    bone_of = {v: k for k, v in node_of.items()}
    par = g.parents()
    parent = {}
    for i in range(n):
        p = par.get(node_of[i])
        while p is not None and p not in bone_of:
            p = par.get(p)
        if p is not None:
            parent[i] = bone_of[p]
    if [i for i in range(n) if i not in parent] != [0]:
        raise SystemExit('bone 00 must be the only bone without a parent')
    base.emr = {'count': n, 'rel': [[0, 0, 0] for _ in range(n)],
                'children': [[c for c in range(n) if parent.get(c) == i] for i in range(n)],
                'size': (12 + 6 * n + 3) & ~3}
    base.parent = parent
    base.names = [names[i] for i in range(n)]
    base.anims, base.frames, base.objects = [], [], []
    base.extra = base.emr_at = 0


def write_emr_head(emr, rel):
    """The skeleton's header: offsets, joint offsets, the parent table."""
    n = emr['count']
    arm = (8 + n * 6 + 3) & ~3
    table = bytearray()
    kids = bytearray()
    for i in range(n):
        table += struct.pack('<2H', len(emr['children'][i]), n * 4 + len(kids))
        kids += bytes(emr['children'][i])
    fo = (arm + len(table) + len(kids) + 3) & ~3
    out = bytearray(struct.pack('<4H', arm, fo, n, emr['size']))
    out += b''.join(struct.pack('<3h', *[clamp16(c) for c in r]) for r in rel)
    out += b'\0' * (arm - len(out))
    out += table + kids
    out += b'\0' * (fo - len(out))
    return bytes(out)


def do_import(glb_path, base_path, out_path, animations, player, fresh=False, weapon_path=None):
    base = Emd(open(base_path, 'rb').read())
    if weapon_path:
        # a weapon file: its moves and the hand-and-gun part (bone 14); the
        # rest of the body is the character's and is not written
        base = weapon_view(base, open(weapon_path, 'rb').read())
        player = fresh = False
    g = GlbIn(glb_path)
    problems, notes = [], []
    skins = g.j.get('skins', [])
    if not skins:
        raise SystemExit('the .glb has no armature (export with the armature, and the mesh parented to it)')
    skin = max(skins, key=lambda s: len(s['joints']))
    if fresh:
        new_skeleton(base, g, skin)
        animations = True
    n = base.emr['count']
    joint_node = {}
    for k in skin['joints']:
        b = bone_index(g.j['nodes'][k].get('name', ''))
        if b is None or b >= n:
            problems.append('bone "%s" is not one of the model\'s (00_... to %02d_...)' % (g.j['nodes'][k].get('name'), n - 1))
        else:
            joint_node[b] = k
    missing = [base.names[i] for i in range(n) if i not in joint_node]
    if missing:
        problems.append('bones missing: %s' % ', '.join(missing))
    if problems:
        raise SystemExit('\n'.join(problems))
    # the bones' parents must stay the game's
    par = g.parents()
    node_bone = {v: k for k, v in joint_node.items()}
    for i in range(n):
        want = base.parent.get(i)
        k = joint_node[i]
        p = par.get(k)
        while p is not None and p not in node_bone:
            p = par.get(p)
        got = node_bone.get(p) if p is not None else None
        if got != want:
            problems.append('bone %s has parent %s; the game needs %s' % (
                base.names[i], base.names[got] if got is not None else 'none',
                base.names[want] if want is not None else 'none'))
    if problems:
        raise SystemExit('\n'.join(problems))
    # rest pose, in game space
    rest = g.worlds()
    rest_rot = {i: rot3(rest[joint_node[i]]) for i in range(n)}
    P = {i: from_gl(mat_vec(rest[joint_node[i]], [0, 0, 0])) for i in range(n)}
    rel = []
    for i in range(n):
        p = base.parent.get(i)
        rel.append([P[i][k] - (P[p][k] if p is not None else 0) for k in range(3)])
    moved = max(abs(rel[i][k] - base.emr['rel'][i][k]) for i in range(n) for k in range(3))
    if moved > 0.5 and not fresh:
        notes.append('bones moved (up to %d units); the model keeps them' % round(moved))
    # mesh
    ibm = g.read(skin['inverseBindMatrices']) if 'inverseBindMatrices' in skin else None
    ibm = [[[m[c * 4 + r] for c in range(4)] for r in range(4)] for m in ibm] if ibm else None
    skin_index = g.j['skins'].index(skin)
    tex = None
    tris = []           # (bone, [(local pos, local normal, (u, v))] * 3)
    split = 0
    for node in g.j['nodes']:
        if 'mesh' not in node or node.get('skin') != skin_index:
            continue
        for prim in g.j['meshes'][node['mesh']]['primitives']:
            if prim.get('mode', 4) != 4:
                problems.append('mesh "%s": only triangles are allowed' % node.get('name'))
                continue
            at = prim['attributes']
            if 'TEXCOORD_0' not in at:
                problems.append('mesh "%s" has no UV map' % node.get('name'))
                continue
            mat = g.j.get('materials', [{}])[prim['material']] if 'material' in prim else {}
            ti = mat.get('pbrMetallicRoughness', {}).get('baseColorTexture', {}).get('index')
            if ti is not None and tex is None:
                tex = g.image(g.j['textures'][ti]['source'])
            pos = g.read(at['POSITION'])
            nor = g.read(at['NORMAL']) if 'NORMAL' in at else None
            uv = g.read(at['TEXCOORD_0'])
            joints = g.read(at['JOINTS_0'])
            weights = g.read(at['WEIGHTS_0'])
            idx = g.read(prim['indices']) if 'indices' in prim else list(range(len(pos)))
            vbone = []
            for jv, wv in zip(joints, weights):
                k = max(range(4), key=lambda q: wv[q])
                vbone.append(node_bone.get(skin['joints'][jv[k]], 0))
            for t in range(0, len(idx) - 2, 3):
                c = idx[t:t + 3]
                bones = [vbone[k] for k in c]
                bone = max(set(bones), key=bones.count)
                if len(set(bones)) > 1:
                    split += 1
                corners = []
                for k in c:
                    jb = vbone[k]
                    bind = mat_mul(rest[joint_node[jb]], ibm[skin['joints'].index(joint_node[jb])]) if ibm else rest[joint_node[jb]]
                    w = from_gl(mat_vec(bind, pos[k]))
                    local = [w[d] - P[bone][d] for d in range(3)]
                    if nor:
                        nw = mat_vec(bind, nor[k], 0.0)
                        ln = math.sqrt(sum(x * x for x in nw)) or 1.0
                        nl = [nw[0] / ln * 4096, -nw[1] / ln * 4096, -nw[2] / ln * 4096]
                    else:
                        nl = None
                    corners.append((local, nl, uv[k]))
                tris.append((bone, corners))
    if problems:
        raise SystemExit('\n'.join(problems))
    if split:
        notes.append('%d triangles join two bones; each was given to the bone most of its corners follow' % split)
    if tex is None:
        notes.append('no texture in the .glb: the model\'s own sheet is kept')
    # winding as the base model's
    sign = winding_sign(base.objects[:n])
    rows = page_cluts(base.tim, base.objects)
    W, H = base.tim['iw'] * 2, base.tim['ih']
    cba_of = {}
    tsb_of = {}
    for verts, normals, prims in base.objects[:n]:
        for corners, uv, cba, tsb in prims:
            p = page_of(base.tim, tsb)
            cba_of.setdefault(p, cba)
            tsb_of.setdefault(p, tsb)
    objects = [([], [], []) for _ in range(n)]
    keys = [({}, {}) for _ in range(n)]
    for bone, corners in tris:
        verts, normals, prims = objects[bone]
        vk, nk = keys[bone]
        # the face's own normal, for corners with none
        a, b, c = (cc[0] for cc in corners)
        f = cross(sub(b, a), sub(c, a))
        lf = math.sqrt(sum(x * x for x in f)) or 1.0
        face_n = [x / lf * 4096 for x in f]
        us = [cc[2][0] * W for cc in corners]
        page = max(0, min(W // 128 - 1, int(sum(us) / 3 // 128))) if W >= 128 else 0
        out = []
        for local, nl, (u, v) in corners:
            p = tuple(clamp16(x) for x in local)
            q = tuple(clamp16(x) for x in (nl or face_n))
            if p not in vk:
                vk[p] = len(verts)
                verts.append(p)
            if q not in nk:
                nk[q] = len(normals)
                normals.append(q)
            tu = max(0, min(127, int(math.floor(u * W)) - page * 128))
            tv = max(0, min(H - 1, int(math.floor(v * H))))
            out.append(((nk[q], vk[p]), (tu, tv)))
        ns = [sum(normals[o[0][0]][d] for o in out) for d in range(3)]
        pa, pb, pc = (verts[o[0][1]] for o in out)
        turn = dot(cross(sub(pb, pa), sub(pc, pa)), ns)
        if (turn > 0 and sign < 0) or (turn < 0 and sign > 0):
            out = [out[0], out[2], out[1]]
        prims.append((tuple(o[0] for o in out), tuple(o[1] for o in out),
                      cba_of.get(page, (base.tim['cy'] + rows[page]) << 6), tsb_of.get(page, 0x80 + page)))
    objects += base.objects[n:]             # parts no bone owns, as they were
    for i in range(n):
        if not objects[i][2]:
            problems.append('bone %s has no body (no triangles): give it at least one - the game needs every '
                            'part to have some' % base.names[i])
    for i in range(n):
        if len(objects[i][0]) > 1024 or len(objects[i][2]) > 4096:
            problems.append('part %s is too big (%d vertices)' % (base.names[i], len(objects[i][0])))
    # texture
    tim = write_tim(base.tim, tex, rows) if tex is not None else base.b[base.tim_at:base.tim['end']]
    # skeleton and animations
    emr_b = write_emr_head(base.emr, rel)
    frames = [bytes(base.b[base.emr_at + base.emr['fo'] + i * base.emr['size']:
                           base.emr_at + base.emr['fo'] + (i + 1) * base.emr['size']]) for i in range(len(base.frames))]
    anims = [list(a) for a in base.anims]
    if animations:
        replaced = animation_frames(g, base, joint_node, rest, rest_rot, frames, anims, notes)
        if fresh and not replaced:
            raise SystemExit('a new skeleton needs its animations: name the actions anim_00, anim_01 ...')
        if fresh and [a for a in range(len(anims)) if not anims[a]]:
            notes.append('animations with no action: %s (left empty)' % ', '.join(
                'anim_%02d' % a for a in range(len(anims)) if not anims[a]))
        notes.append('animations from the .glb: %s' % (', '.join('anim_%02d' % a for a in replaced) or 'none'))
        # One copy of each distinct frame, in the order the animations use
        # them; frames nothing uses any more are dropped.
        pool, order = {}, []
        for a in anims:
            for k, f in enumerate(a):
                data = frames[f & 0xFFFF]
                if data not in pool:
                    pool[data] = len(order)
                    order.append(data)
                a[k] = (f & ~0xFFFF) | pool[data]
        frames = order
    emr_out = bytes(emr_b) + b''.join(frames)
    edd_out = write_edd(anims)
    if weapon_path:
        if problems:
            raise SystemExit('\n'.join(problems))
        out = bytearray(emr_out)
        out += b'\0' * (-len(out) % 4)
        edd_at = len(out)
        out += edd_out
        out += b'\0' * (-len(out) % 4)
        tmd_at = len(out)
        out += write_tmd([objects[HAND]])
        out += b'\0' * (-len(out) % 4)
        out += struct.pack('<2I', edd_at, tmd_at)
        with open(out_path, 'wb') as f:
            f.write(out)
        print('%s written (%d bytes)' % (out_path, len(out)))
        notes.append('the hand and weapon: %d triangles (the original: %d)' % (
            len(objects[HAND][2]), len(base.objects[HAND][2])))
        for note in notes:
            print('  ' + note)
        return
    # the file: anything before the skeleton (an enemy's second set of
    # animations, for what it does to the player) as it was
    prefix = bytes(base.b[:base.emr_at]) if base.emr_at else b''
    out = bytearray(prefix)
    emr_at = len(out)
    out += emr_out
    out += b'\0' * (-len(out) % 4)
    edd_at = len(out)
    out += edd_out
    out += b'\0' * (-len(out) % 4)
    tmd_at = len(out)
    out += write_tmd(objects)
    out += b'\0' * (-len(out) % 4)
    tim_at = len(out)
    out += tim
    out += b'\0' * (-len(out) % 4)
    out += struct.pack('<5I', base.extra, emr_at, edd_at, tmd_at, tim_at)
    if problems:
        raise SystemExit('\n'.join(problems))
    tri_count = sum(len(o[2]) for o in objects[:n])
    base_tris = sum(len(o[2]) for o in base.objects[:n])
    notes.append('%d triangles' % tri_count + ('' if fresh else ' (the model it replaces: %d)' % base_tris))
    if not fresh and tri_count > base_tris * 2:
        notes.append('warning: more than twice the triangles - it may slow the game where several are on screen')
    resident = tim_at
    if player:
        if resident + JOINT_ROOM > MODEL_BUFFER or len(out) > MODEL_REGION:
            raise SystemExit('too big for a playable model: %d bytes before the texture (room for %d), %d in all '
                             '(room for %d) - fewer triangles or shorter animations' % (
                                 resident, MODEL_BUFFER - JOINT_ROOM, len(out), MODEL_REGION))
        notes.append('%d bytes before the texture (room for %d)' % (resident, MODEL_BUFFER - JOINT_ROOM))
    with open(out_path, 'wb') as f:
        f.write(out)
    print('%s written (%d bytes)' % (out_path, len(out)))
    for note in notes:
        print('  ' + note)


def animation_frames(g, base, joint_node, rest, rest_rot, frames, anims, notes):
    """Each anim_NN action of the .glb sampled at 30 a second into game
    frames (appended to `frames`); anims[NN] is pointed at them."""
    n = base.emr['count']
    replaced = []
    for anim in g.j.get('animations', []):
        name = anim.get('name', '')
        tail = name.split('|')[-1]             # Blender may write "Armature|anim_03"
        if not tail.startswith('anim_') or not tail[5:7].isdigit():
            if not tail.startswith('RE1 '):        # the Blender add-on's own (T-pose, bend test)
                notes.append('action "%s" skipped: name it anim_NN to replace animation NN' % name)
            continue
        a = int(tail[5:7] if not tail[5:8].isdigit() else tail[5:8])
        tracks = {}
        end = 0.0
        for ch in anim['channels']:
            node = ch['target'].get('node')
            s = anim['samplers'][ch['sampler']]
            times = g.read(s['input'])
            vals = g.read(s['output'])
            end = max(end, times[-1])
            tracks[(node, ch['target']['path'])] = (times, vals, s.get('interpolation', 'LINEAR'))
        count = int(round(end * FPS)) + 1
        old = anims[a] if a < len(anims) else []
        new_entries = []
        prev = None
        for k in range(count):
            t = k / FPS
            over = {}
            for (node, path), (times, vals, interp) in tracks.items():
                if path not in ('rotation', 'translation', 'scale'):
                    continue
                if interp == 'CUBICSPLINE':
                    vals = vals[1::3]
                over.setdefault(node, {})[path] = (vals[0] if len(times) == 1 else
                                                   sample(times, vals, t, path == 'rotation') if interp != 'STEP'
                                                   else vals[max(i for i, tt in enumerate(times) if tt <= t + 1e-6)]
                                                   if t >= times[0] else vals[0])
            world = g.worlds(over)
            # the game's bones at this frame: their world turn relative to
            # the rest pose, then each relative to its parent
            wrot = {}
            for i in range(n):
                r = rot3(world[joint_node[i]])
                wrot[i] = m3mul(m3mul(C3, m3mul(r, m3t(rest_rot[i]))), C3)
            angles = []
            for i in range(n):
                p = base.parent.get(i)
                local = m3mul(m3t(wrot[p]), wrot[i]) if p is not None else wrot[i]
                src = (base.frames[old[k] & 0xFFFF]['angles'][i] if len(old) == count else None)
                if src is not None and max(abs(x - y) for r1, r2 in zip(game_matrix(src), local)
                                           for x, y in zip(r1, r2)) < 0.003:
                    angles.append([x & 0xFFF for x in src])     # unchanged: the original's own numbers
                    continue
                if prev is not None:
                    near = prev[i]
                elif old:
                    near = [x & 0xFFF for x in base.frames[old[0] & 0xFFFF]['angles'][i]]
                else:
                    near = None
                angles.append(game_angles(local, near))
            prev = angles
            root = [i for i in range(n) if i not in base.parent][0]
            pos = from_gl(mat_vec(world[joint_node[root]], [0, 0, 0]))
            if len(old) == count:
                src = base.frames[old[k] & 0xFFFF]['pos']
                if max(abs(pos[d] - src[d]) for d in range(3)) < 1.0:
                    pos = src
            if old:
                src = base.frames[old[min(k * len(old) // count, len(old) - 1)] & 0xFFFF]
                speed = src['speed']
                flags = old[min(k * len(old) // count, len(old) - 1)] >> 16
            else:
                speed, flags = [0, 0, 0], 1
            data = struct.pack('<6h', *[clamp16(c) for c in pos], *speed)
            data += b''.join(struct.pack('<3h', *[x if x < 2048 else x - 4096 for x in ang]) for ang in angles)
            data += b'\0' * (base.emr['size'] - len(data))
            new_entries.append((flags << 16) | len(frames))
            frames.append(data)
        while len(anims) <= a:
            anims.append([])
        anims[a] = new_entries
        replaced.append(a)
    if len(frames) > 0xFFFF:
        raise SystemExit('too many animation frames')
    return replaced


def write_edd(anims):
    table = bytearray()
    lists = bytearray()
    start = len(anims) * 4
    for a in anims:
        table += struct.pack('<2H', len(a), start + len(lists))
        lists += b''.join(struct.pack('<I', f) for f in a)
    return bytes(table + lists)


def sub(a, b):
    return [a[k] - b[k] for k in range(3)]


def cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def dot(a, b):
    return sum(a[k] * b[k] for k in range(3))


def winding_sign(objects):
    total = 0
    for verts, normals, prims in objects:
        for corners, uv, cba, tsb in prims:
            a, b, c = (verts[v] for nn, v in corners)
            f = cross(sub(b, a), sub(c, a))
            nsum = [sum(normals[cn][k] for cn, v in corners) for k in range(3)]
            d = dot(f, nsum)
            total += 1 if d > 0 else -1 if d < 0 else 0
    return 1 if total >= 0 else -1


# ----------------------------------------------------------------------------
def ds_models(rom):
    from cart import Cart, Pack
    from costume import model_index
    pack = Pack(Cart(rom).file('data/cpac_models.bin'))
    return pack, model_index(pack)


def main():
    args = sys.argv[1:]
    if not args or args[0] in ('-h', '--help'):
        print(__doc__)
        return 0
    cmd = args[0]
    if cmd == 'export' and len(args) == 3:
        title = os.path.splitext(os.path.basename(args[1]))[0]
        export(Emd(open(args[1], 'rb').read()), args[2], title)
    elif cmd == 'info' and len(args) == 2:
        e = Emd(open(args[1], 'rb').read())
        print('%d bones, %d triangles, %d animations, %d frames, texture %dx%d, %d bytes before the texture' % (
            e.emr['count'], sum(len(o[2]) for o in e.objects[:e.emr['count']]), len(e.anims), len(e.frames),
            e.tim['iw'] * 2, e.tim['ih'], e.tim_at))
    elif cmd == 'list-ds' and len(args) == 2:
        pack, index = ds_models(args[1])
        print(' '.join(sorted(index)))
    elif cmd == 'export-ds' and len(args) == 5:
        from nsbmd import Model
        from costume import body
        pack, index = ds_models(args[1])
        if args[2] not in index:
            raise SystemExit('no DS model %s (list-ds names them)' % args[2])
        model = Model(pack.entry(0, index[args[2]]))
        emd, notes, flip, rel, drop, moved = body(model, open(args[3], 'rb').read(), False)
        for note in notes:
            print('  ' + note)
        export(Emd(emd), args[4], args[2])
    elif cmd == 'export-weapon' and len(args) == 4:
        title = os.path.splitext(os.path.basename(args[2]))[0]
        export(weapon_view(Emd(open(args[1], 'rb').read()), open(args[2], 'rb').read()), args[3], title)
    elif cmd == 'import' and len(args) >= 4:
        rest = args[4:]
        weapon = None
        if '--weapon' in rest:
            k = rest.index('--weapon')
            weapon = rest[k + 1]
            del rest[k:k + 2]
        flags = set(rest)
        unknown = flags - {'--animations', '--player', '--new-skeleton'}
        if unknown:
            raise SystemExit('unknown option %s' % ', '.join(unknown))
        do_import(args[1], args[2], args[3], '--animations' in flags, '--player' in flags, '--new-skeleton' in flags,
                  weapon)
    else:
        print(__doc__)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
