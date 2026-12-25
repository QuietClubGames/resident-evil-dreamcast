"""Read Resident Evil 2 and 3 model files (the PlayStation-era format the
Dreamcast and PC releases kept) so their animations can come into Blender
and onto RE1 characters.

    classic.py info FILE                       sections, skeletons, animation sets
    classic.py sticks FILE SET OUT.png [SKEL]  every animation of a set as stick figures
    classic.py export FILE SET OUT.glb [SKEL]  a set as a .glb: armature + actions
    classic.py pull IMAGE OUT_DIR              copy the character (and RE3's enemy) files
                                               off a disc image: RE3's GDI track03.bin,
                                               RE2's disc 1 .cdi

FILE is an RE3 EMD (enemy: MOSSO/ROOM/EMD/EMxx.EMD) or PLD/PLW (player:
BIO19/DATA/PLD/PL00.PLD, PL00Wxx.PLW). A file is a list of sections: its
first word is where the section table is, its second how many sections.
An animation SET is an EDD section and the EMR section after it:

  EDD: 8-byte entries {u16 frame count, u16 byte offset of its frame list,
       u32 first frame}, as many as the first offset / 8; each frame list is
       u16s, low 8 bits the frame (counted from the first), 0x100 holds the
       previous frame, the other bits are flags.
  EMR: {u16 parent table offset, u16 frame offset, u16 joint count,
       u16 frame size}; when the frame offset is past 8, the joints' rest
       offsets (3 shorts each) follow, as in RE1. A set without its own
       offsets plays on another skeleton - the player's, for the grabbed
       moves an enemy's file carries; SKEL names a file whose first
       skeleton to use (default: this file's).
  Frame: RE3 4 shorts (the root's speed x/y/z, its height), RE2 6 (its
       position, then speed); then 12-bit angles (4096 a turn), two to every
       three bytes, low first, x y z per joint.
  RE2's EDD entries are 4 bytes {count, offset}, its frame lists u32 with
       the frame (counted from the file's first) in the low 12 bits.

The RE3 player skeleton has RE1's fifteen parts in another order: 0 chest,
1 head, 2-4 right arm, 5-7 left arm, 8 hips, 9-11 right leg, 12-14 left
leg (-z is the right side, as in RE1); RE2's another (RE2_TO_RE1).
Those two name their bones as RE1's, so the add-on copies moves by name.
"""
import math
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import emdtool  # noqa: E402

# RE3 player joint -> RE1 bone name (emdtool.HUMAN order)
RE3_TO_RE1 = ['00_chest', '01_head', '12_R_upperarm', '13_R_forearm', '14_R_hand',
              '09_L_upperarm', '10_L_forearm', '11_L_hand', '02_hips',
              '06_R_thigh', '07_R_shin', '08_R_foot', '03_L_thigh', '04_L_shin', '05_L_foot']
RE3_PLAYER_PARENTS = [None, 0, 0, 2, 3, 0, 5, 6, 0, 8, 9, 10, 8, 12, 13]
# RE2's player skeleton: 0 chest, 1 hips, 2-4 right leg, 5-7 left leg, 8 head,
# 9-11 right arm, 12-14 left arm.
RE2_TO_RE1 = ['00_chest', '02_hips', '06_R_thigh', '07_R_shin', '08_R_foot',
              '03_L_thigh', '04_L_shin', '05_L_foot', '01_head',
              '12_R_upperarm', '13_R_forearm', '14_R_hand', '09_L_upperarm', '10_L_forearm', '11_L_hand']
RE2_PLAYER_PARENTS = [None, 0, 1, 2, 3, 1, 5, 6, 0, 0, 9, 10, 0, 12, 13]


def sections(b):
    table, count = struct.unpack_from('<II', b, 0)
    offs = list(struct.unpack_from('<%dI' % count, b, table))
    return offs + [table]


def is_re3_edd(b, at):
    """RE3's 8-byte entries (count, offset, first frame) or RE2's 4-byte ones
    (count, offset; frames numbered from the file's first). In RE2 the
    second entry's frame list follows the first's straight on."""
    c0, o0 = struct.unpack_from('<HH', b, at)
    c1, o1 = struct.unpack_from('<HH', b, at + 4)
    return not (o1 == o0 + 4 * c0)


def read_edd(b, at):
    anims = []
    if is_re3_edd(b, at):
        first_off = struct.unpack_from('<H', b, at + 2)[0]
        for i in range(first_off // 8):
            count, off, start = struct.unpack_from('<HHI', b, at + i * 8)
            frames = []
            for v in struct.unpack_from('<%dH' % count, b, at + off):
                if v & 0x100 and frames:
                    frames.append(frames[-1])           # a held frame
                else:
                    frames.append(start + (v & 0xFF))
            anims.append(frames)
    else:
        first_off = struct.unpack_from('<H', b, at + 2)[0]
        for i in range(first_off // 4):
            count, off = struct.unpack_from('<HH', b, at + i * 4)
            anims.append([v & 0xFFF for v in struct.unpack_from('<%dI' % count, b, at + off)])
    return anims


def read_emr(b, at, end):
    arm, fo, count, size = struct.unpack_from('<4H', b, at)
    rel = [list(struct.unpack_from('<3h', b, at + 8 + 6 * i)) for i in range(count)] if fo > 8 else None
    children = []
    for i in range(count):
        n, off = struct.unpack_from('<HH', b, at + arm + i * 4)
        children.append(list(b[at + arm + off:at + arm + off + n]))
    frames = []
    nframes = (end - at - fo) // size
    head_size = frame_head(count, size)
    for k in range(nframes):
        o = at + fo + k * size
        raw = b[o + head_size:o + size]
        ang = []
        for a in range(count * 3):
            i = (a // 2) * 3
            v = (raw[i] | (raw[i + 1] & 0xF) << 8) if a % 2 == 0 else ((raw[i + 1] >> 4) | raw[i + 2] << 4)
            ang.append(v)
        if head_size >= 12:         # RE2: the root's position x/y/z, then its speed
            head = struct.unpack_from('<6h', b, o)
            pos, speed = list(head[:3]), list(head[3:])
        else:                       # RE3: the root's speed x/y/z, then its height
            head = struct.unpack_from('<4h', b, o)
            pos, speed = [0, head[3], 0], list(head[:3])
        frames.append({'pos': pos, 'speed': speed,
                       'angles': [ang[3 * j:3 * j + 3] for j in range(count)]})
    return {'count': count, 'size': size, 'rel': rel, 'children': children, 'frames': frames}


def packed_size(count):
    return (count * 3 * 12 + 7) // 8


def frame_head(count, size):
    """The bytes before a frame's angles: RE3 8, RE2 12. A frame is padded to
    4 bytes, so an enemy with another joint count (RE3's Hunters: 20) has
    a size past head + angles."""
    for head in (8, 12):
        if (head + packed_size(count) + 3) & ~3 == size:
            return head
    return None


def animation_sets(b):
    """[(edd section, emr section)] - an EDD followed by an EMR."""
    s = sections(b)
    out = []
    for i in range(len(s) - 2):
        a, nxt = s[i], s[i + 1]
        if nxt - a < 8:
            continue
        try:
            first_off = struct.unpack_from('<H', b, a + 2)[0]
            arm, fo, count, size = struct.unpack_from('<4H', b, nxt)
        except struct.error:
            continue
        if first_off and first_off % 4 == 0 and first_off < nxt - a and 0 < count <= 40 \
                and frame_head(count, size):
            out.append((i, i + 1))
    return out


class Model:
    """An animation set read as emdtool's exporter wants a model."""
    def __init__(self, path, set_index, skel_path=None):
        b = open(path, 'rb').read()
        s = sections(b)
        sets = animation_sets(b)
        edd, emr = sets[set_index]
        self.anims = read_edd(b, s[edd])
        m = read_emr(b, s[emr], s[emr + 1])
        rel = m['rel']
        if rel is None or skel_path:
            sb = open(skel_path or path, 'rb').read()
            ss = sections(sb)
            for e2, r2 in animation_sets(sb):
                mm = read_emr(sb, ss[r2], ss[r2 + 1])
                if mm['rel'] is not None:
                    rel, m['children'] = mm['rel'], mm['children']
                    break
        self.emr = {'count': m['count'], 'rel': rel, 'children': m['children']}
        self.frames = m['frames']
        self.parent = emdtool.parents_of(m['children'])
        n = m['count']
        parents = [self.parent.get(i) for i in range(n)]
        if n == 15 and parents == RE3_PLAYER_PARENTS:
            self.names = list(RE3_TO_RE1)
        elif n == 15 and parents == RE2_PLAYER_PARENTS:
            self.names = list(RE2_TO_RE1)
        else:
            self.names = ['%02d_part' % i for i in range(n)]

    def order(self):
        out, todo = [], [i for i in range(self.emr['count']) if i not in self.parent]
        while todo:
            i = todo.pop(0)
            out.append(i)
            todo += self.emr['children'][i]
        return out

    def world_rest(self):
        world = {}
        for i in self.order():
            base = world[self.parent[i]] if i in self.parent else [0, 0, 0]
            world[i] = [base[k] + self.emr['rel'][i][k] for k in range(3)]
        return world

    def pose(self, frame):
        """World joint positions of a frame (file space, y down)."""
        f = self.frames[frame]
        mats, pts = {}, {}
        for i in self.order():
            r = emdtool.game_matrix(f['angles'][i])
            if i in self.parent:
                p = self.parent[i]
                off = [sum(mats[p][a][k] * self.emr['rel'][i][k] for k in range(3)) for a in range(3)]
                pts[i] = [pts[p][a] + off[a] for a in range(3)]
                mats[i] = emdtool.m3mul(mats[p], r)
            else:
                pts[i] = [f['pos'][a] + self.emr['rel'][i][a] * 0 for a in range(3)]
                pts[i][1] = f['pos'][1] if f['pos'][1] else self.emr['rel'][i][1]
                mats[i] = r
        return pts


def sticks(model, out, cols=8):
    """A sheet: one stick figure (side view, x across, y down) per animation,
    from its middle frame, numbered."""
    from PIL import Image, ImageDraw
    n = len(model.anims)
    W, H = 160, 220
    rows = (n + cols - 1) // cols
    img = Image.new('RGB', (cols * W, rows * H), (30, 30, 34))
    d = ImageDraw.Draw(img)
    for a, frames in enumerate(model.anims):
        if not frames:
            continue
        x0, y0 = (a % cols) * W, (a // cols) * H
        for k, f in enumerate((frames[0], frames[len(frames) // 2], frames[-1])):
            pts = model.pose(f)
            sc = 0.08
            cx, cy = x0 + W // 2, y0 + 30
            col = [(90, 90, 110), (230, 230, 120), (120, 200, 240)][k]
            for i, p in model.parent.items():
                a1, b1 = pts[p], pts[i]
                d.line([(cx + a1[0] * sc + a1[2] * sc * 0.35, cy + (a1[1] + 1900) * sc),
                        (cx + b1[0] * sc + b1[2] * sc * 0.35, cy + (b1[1] + 1900) * sc)], fill=col, width=2)
        d.text((x0 + 4, y0 + 4), '%d (%d frames)' % (a, len(frames)), fill=(255, 255, 255))
    img.save(out)


def export(model, out, title):
    """The set as a .glb the add-on opens like a game model: an armature
    with RE1's bone names (when the skeleton is the player's), a block body
    (a box along each bone - RE2/RE3 meshes are another format), and each
    animation as an action anim_NN."""
    E = emdtool
    g = E.Glb()
    n = model.emr['count']
    world = model.world_rest()
    for i in range(n):
        node = {'name': model.names[i], 'translation': E.to_gl(model.emr['rel'][i])}
        if model.emr['children'][i]:
            node['children'] = list(model.emr['children'][i])
        g.j['nodes'].append(node)
    roots = [i for i in range(n) if i not in model.parent]
    g.j['materials'] = [{'name': title + '_blocks', 'pbrMetallicRoughness': {
        'baseColorFactor': [0.62, 0.6, 0.55, 1.0], 'metallicFactor': 0.0, 'roughnessFactor': 1.0}}]
    pos, nor, jnt, wgt, idx = [], [], [], [], []
    for i in range(n):
        kids = model.emr['children'][i]
        a = world[i]
        if kids:
            b = [sum(world[c][k] for c in kids) / len(kids) for k in range(3)]
        else:
            b = [a[0], a[1] + (120 if a[1] > world[roots[0]][1] else -120), a[2]]
        lo = [min(a[k], b[k]) for k in range(3)]
        hi = [max(a[k], b[k]) for k in range(3)]
        th = 45
        lo = [lo[k] - th for k in range(3)]
        hi = [hi[k] + th for k in range(3)]
        # corner bit k picks hi for axis k: x = bit0, y = bit1, z = bit2
        corners = [[(lo, hi)[(c >> 0) & 1][0], (lo, hi)[(c >> 1) & 1][1], (lo, hi)[(c >> 2) & 1][2]] for c in range(8)]
        faces = [(0, 2, 6, 4, (-1, 0, 0)), (1, 5, 7, 3, (1, 0, 0)), (0, 4, 5, 1, (0, -1, 0)),
                 (2, 3, 7, 6, (0, 1, 0)), (0, 1, 3, 2, (0, 0, -1)), (4, 6, 7, 5, (0, 0, 1))]
        for q0, q1, q2, q3, nn in faces:
            base = len(pos)
            for c in (q0, q1, q2, q3):
                pos.append(E.to_gl(corners[c]))
                nor.append(E.to_gl(list(nn)))
                jnt.append([i, 0, 0, 0])
                wgt.append([1.0, 0.0, 0.0, 0.0])
            idx += [base, base + 1, base + 2, base, base + 2, base + 3, base, base + 2, base + 1, base, base + 3, base + 2]
    prim = {'attributes': {
        'POSITION': g.accessor('f', 'VEC3', pos, 5126, 34962, True),
        'NORMAL': g.accessor('f', 'VEC3', nor, 5126, 34962),
        'JOINTS_0': g.accessor('B', 'VEC4', jnt, 5121, 34962),
        'WEIGHTS_0': g.accessor('f', 'VEC4', wgt, 5126, 34962)},
        'indices': g.accessor('I', 'SCALAR', idx, 5125, 34963), 'material': 0}
    g.j['meshes'].append({'name': title, 'primitives': [prim]})
    ibm = []
    for i in range(n):
        tt = E.to_gl(world[i])
        ibm.append([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -tt[0], -tt[1], -tt[2], 1])
    g.j['skins'] = [{'name': title + '_skeleton', 'joints': list(range(n)), 'skeleton': roots[0],
                     'inverseBindMatrices': g.accessor('f', 'MAT4', ibm, 5126)}]
    mesh_node = len(g.j['nodes'])
    g.j['nodes'].append({'name': title, 'mesh': 0, 'skin': 0})
    arm_node = len(g.j['nodes'])
    g.j['nodes'].append({'name': title + '_armature', 'children': roots + [mesh_node]})
    g.j['scenes'][0]['nodes'] = [arm_node]
    g.j['animations'] = []
    rest_y = model.emr['rel'][roots[0]][1]
    for a, frames in enumerate(model.anims):
        if not frames:
            continue
        times = [k / E.FPS for k in range(len(frames))]
        tacc = g.accessor('f', 'SCALAR', times, 5126)
        g.j['accessors'][tacc]['min'] = [times[0]]
        g.j['accessors'][tacc]['max'] = [times[-1]]
        samplers, channels = [], []
        fr = [model.frames[f] for f in frames]
        for i in range(n):
            quats = []
            for f in fr:
                q = E.mat_quat(E.rot_to_gl(E.game_matrix(f['angles'][i])))
                if quats and sum(q[k] * quats[-1][k] for k in range(4)) < 0:
                    q = tuple(-c for c in q)
                quats.append(q)
            samplers.append({'input': tacc, 'output': g.accessor('f', 'VEC4', quats, 5126), 'interpolation': 'LINEAR'})
            channels.append({'sampler': len(samplers) - 1, 'target': {'node': i, 'path': 'rotation'}})
        # The root walks by its speed, frame by frame, at its own height.
        walk, x, z = [], 0.0, 0.0
        for f in fr:
            walk.append(E.to_gl([x + f['pos'][0], f['pos'][1] or rest_y, z + f['pos'][2]]))
            x += f['speed'][0]
            z += f['speed'][2]
        for r in roots:
            samplers.append({'input': tacc, 'output': g.accessor('f', 'VEC3', walk, 5126), 'interpolation': 'LINEAR'})
            channels.append({'sampler': len(samplers) - 1, 'target': {'node': r, 'path': 'translation'}})
        g.j['animations'].append({'name': 'anim_%02d' % a, 'samplers': samplers, 'channels': channels})
    g.save(out)
    print('%s: %d bones, %d animations' % (out, n, len(g.j['animations'])))


# What `pull` copies: the players' files (RE3 BIO19/DATA/PLD, RE2 PL0/PLD)
# and RE3's enemies (MOSSO/ROOM/EMD). RE2's Dreamcast disc has no enemy
# model files of its own - they are inside its room files, not read yet.
PULL = ('BIO19/DATA/PLD/', 'MOSSO/ROOM/EMD/', 'MOSSO/ROOM/EMD08/', 'PL0/PLD/')


def pull(image, out):
    sys.path.insert(0, os.path.join(HERE, '..', 'saturn'))
    import disc
    d = disc.Disc(image)
    n = 0
    for name, lba, size in d.walk():
        up = name.upper()
        if any(up.startswith(p) for p in PULL) and up.endswith(('.EMD', '.PLD', '.PLW')):
            dst = os.path.join(out, *name.split('/'))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with open(dst, 'wb') as f:
                f.write(d.read(lba, size))
            n += 1
    print('%d files copied to %s' % (n, out))


def find_player_skeleton(path):
    """The player's own skeleton file for a set that has none (an enemy's
    grabbed moves): PL00.PLD in the folders around the file."""
    here = os.path.dirname(os.path.abspath(path))
    for _ in range(5):
        for root, dirs, files in os.walk(here):
            for f in files:
                if f.upper() == 'PL00.PLD':
                    return os.path.join(root, f)
        here = os.path.dirname(here)
    return None


def main():
    cmd, path = sys.argv[1], sys.argv[2]
    if cmd == 'pull':
        pull(path, sys.argv[3])
        return
    b = open(path, 'rb').read()
    if cmd == 'info':
        s = sections(b)
        print('%d sections' % (len(s) - 1))
        for k, (e, r) in enumerate(animation_sets(b)):
            m = read_emr(b, s[r], s[r + 1])
            print('set %d: sections %d/%d, %d animations, %d joints, %d frames, %s' % (
                k, e, r, len(read_edd(b, s[e])), m['count'], len(m['frames']),
                'own skeleton' if m['rel'] else 'no skeleton of its own'))
        return
    set_index = int(sys.argv[3])
    skel = sys.argv[5] if len(sys.argv) > 5 else None
    model = Model(path, set_index, skel)
    if cmd == 'sticks':
        sticks(model, sys.argv[4])
    elif cmd == 'export':
        export(model, sys.argv[4], os.path.splitext(os.path.basename(path))[0])


if __name__ == '__main__':
    main()
