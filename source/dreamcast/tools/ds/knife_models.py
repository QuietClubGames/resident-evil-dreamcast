"""Master of Knifing's models, taken from Deadly Silence: the enemies and the
first-person arm and knife, with their knife-fight animations, as PC-format
EMD files the Dreamcast port reads like any enemy model.

    knife_models.py ROM GAME_USA_DIR OUT_DIR [--only NAME]

ROM           the Deadly Silence (USA) cartridge image (.nds)
GAME_USA_DIR  the PC game's USA folder (the enemy models' skeletons come from it)
OUT_DIR       dreamcast/overrides/USA/KNIFE

data/cpac_models.bin holds the models (block 0, NSBMD) and the animations
(block 1, NSBCA, one animation a file, named emTTSSNN: enemy type TT, set SS,
animation NN). A knife-fight enemy plays animation number k of its type's
list, counted in file order (Research/DS_Master_of_Knife/FINDINGS.md: the
behaviour code's animation lists use those numbers).

The DS enemy models are the PC models' skeletons at a hundredth of the size
with Y and Z the other way up (DS (x, y, z) is PC (100x, -100y, -100z)), and
their nodes objK are the PC parts K-1 (the root node above them is the
model's own). So each enemy is written on its PC model's skeleton, as
dreamcast/tools/ds/costume.py does the DS costumes, with the DS mesh and
texture, and its animations converted from the NSBCAs: each part's rotation
S R S (S = diag(1, -1, -1)) as the game's angles, the hip part's translation
as the frame's position and the root node's movement as its speed.

The arm (em6400 for the men, em6500 for the women, animations em6000NN) has
no PC model: its seven nodes become a new skeleton.

Writes:
    KEM0000.EMD  zombie            KEM0600.EMD  Hunter
    KEM0100.EMD  naked zombie      KEM0200.EMD  dog
    KEM1100.EMD  green-coat zombie KEM0500.EMD  crow
    KEM1600.EMD  Forest            KEM0D00.EMD  Yawn
    KARM0.EMD    the men's arm     KARM1.EMD    the women's arm
and beside each a .NOD: for each DS node of the model the part it is (0xfe
the model's root, 0xff none), for the fight's hit spheres at DS nodes.

Needs Pillow.
"""
import os
import struct
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'model'))
from cart import Cart, Pack                                    # noqa: E402
from nsbmd import Model                                        # noqa: E402
import nsbca                                                   # noqa: E402
import costume                                                 # noqa: E402
import emdtool                                                 # noqa: E402

# (output, DS model, animation group, PC model lending the skeleton)
ENEMIES = [
    ('KEM0000', 'em0000', 'em0000', 'Enemy/Em1000.emd'),
    ('KEM0100', 'em0100', 'em0000', 'Enemy/Em1001.emd'),
    ('KEM1100', 'em1100', 'em0000', 'Enemy/Em1011.emd'),
    ('KEM1600', 'em1600', 'em0000', 'Enemy/Em1000.emd'),
    ('KEM0600', 'em0600', 'em0600', 'Enemy/Em1006.emd'),
    ('KEM0200', 'em0200', 'em0200', 'Enemy/EM1002.EMD'),
    ('KEM0500', 'em0500', 'em0500', 'Enemy/EM1005.EMD'),
    ('KEM0D00', 'em0d00', 'em0d00', 'Enemy/EM100D.EMD'),
    ('KEM0A00', 'em0a00', 'em0a00', 'Enemy/EM100A.EMD'),
]
ARMS = [('KARM0', 'em6400', 'em6000'), ('KARM1', 'em6500', 'em6000')]

# The animations each group's knife-fight behaviour plays: the numbers in
# its animation list (Deadly Silence's slot +0x34 table, 8 bytes an entry,
# byte 0 the animation; FINDINGS.md "Enemy states"). The others are left as
# one-frame stand-ins so the numbering stays, which keeps the files inside
# the room data buffer (Stage 5's Yawn, Hunter and crows together).
USED = {
    'em0000': [0, 3, 8, 15, 19, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35],
    'em0600': [0, 1, 2, 11, 12, 13, 18] + list(range(22, 45)),
    'em0200': [2, 3, 9, 10, 12, 13, 14, 17, 18, 19, 20, 21, 22, 24, 26, 27],
    'em0500': [5, 6, 9, 13, 14, 15, 16, 17, 18, 19, 20],
    'em0d00': [6] + list(range(21, 30)) + list(range(31, 36)) + list(range(37, 49)),
    'em0a00': [0, 1, 2],
}

S = [[1, 0, 0], [0, -1, 0], [0, 0, -1]]
IDENT = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]


def mm(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]


def mv(a, v):
    return [sum(a[i][k] * v[k] for k in range(3)) for i in range(3)]


def to_pc(v):
    return [v[0] * 100.0, -v[1] * 100.0, -v[2] * 100.0]


def node_parents(model):
    """{node: parent node} from the SBC's NODEDESC commands."""
    parents = {}
    sbc, i = model.sbc, 0
    while i < len(sbc):
        op = sbc[i]
        cmd = op & 0x1F
        if cmd == 0x06:
            node, parent = sbc[i + 1], sbc[i + 2]
            if parent != node:
                parents[node] = parent
            i += 4 + (1 if op & 0x20 else 0) + (1 if op & 0x40 else 0)
        elif cmd == 0x01:
            break
        elif cmd in (0x00, 0x0B):
            i += 1
        elif cmd == 0x02:
            i += 3
        elif cmd in (0x03, 0x04, 0x05):
            i += 2
        elif cmd in (0x07, 0x08):
            i += 2 + (1 if op & 0x20 else 0) + (1 if op & 0x40 else 0)
        elif cmd == 0x0A:
            i += 9
        elif cmd in (0x0C, 0x0D):
            i += 3
        else:
            raise ValueError('SBC command %#x' % op)
    return parents


def rest_pose(model, parents):
    """-> ({node: accumulated rest scale}, {node: rest position with the
    scales applied}): a node's offset is in its parent's scaled space."""
    scale, world = {}, {}

    def solve(node):
        if node in world:
            return
        t, r, s = model.nodes[node][1]
        p = parents.get(node)
        if p is None:
            scale[node] = tuple(s)
            world[node] = tuple(t)
            return
        solve(p)
        scale[node] = tuple(scale[p][k] * s[k] for k in range(3))
        world[node] = tuple(world[p][k] + scale[p][k] * t[k] for k in range(3))
    for node in range(len(model.nodes)):
        solve(node)
    return scale, world


# ----------------------------------------------------------------------------
# texture: the DS sheet(s) as the PC's two 128x256 pages
# ----------------------------------------------------------------------------
def sheet_layout(model):
    """-> (two 128x256 RGBA pages, a function (material, (s, t)) -> (page, (u, v)))."""
    texs = {}
    for k, mat in enumerate(model.materials):
        tex = model.texture(k)
        if tex is None:
            continue
        w, h, px = tex
        img = Image.new('RGBA', (w, h))
        img.putdata(px)
        texs[mat['tex']] = (img, k)
    names = sorted(texs)
    pages = [Image.new('RGBA', (128, 256), (0, 0, 0, 0)) for _ in range(2)]
    place = {}                       # texture name -> (page, x offset) or 'split'
    if len(names) == 1 and texs[names[0]][0].width == 256:
        img = texs[names[0]][0]
        pages[0].paste(img.crop((0, 0, 128, min(256, img.height))), (0, 0))
        pages[1].paste(img.crop((128, 0, 256, min(256, img.height))), (0, 0))
        place[names[0]] = 'split'
    else:
        if len(names) > 2:
            raise SystemExit('%s: %d textures, at most two pages' % (model.name, len(names)))
        for page, name in enumerate(names):
            img = texs[name][0]
            pages[page].paste(img.crop((0, 0, 128, min(256, img.height))), (0, 0))
            place[name] = page

    def where(material, st):
        u, v = costume.texel(model, material, st)
        p = place.get(model.materials[material]['tex'], 0)
        if p == 'split':
            return (1, (u - 128, v)) if u >= 128 else (0, (u, v))
        return p, (min(u, 127), v)
    return pages, where


def build_objects(model, triangles, world, part_of, flip, count, where, scale=None):
    """DS triangles -> PC objects, one per part, each corner in its part's
    space (costume.build_objects, with the page taken per corner). scale:
    each node's accumulated rest scale (RE1 parts cannot scale, so it goes
    into the points)."""
    objects = [([], [], []) for _ in range(count)]
    keys = [({}, {}) for _ in range(count)]
    for material, corners in triangles:
        nodes = [c[0] for c in corners]
        node = max(set(nodes), key=nodes.count)
        part = part_of(node)
        verts, normals, prims = objects[part]
        vkeys, nkeys = keys[part]
        out = []
        pages = []
        for n, pos, normal, st in corners:
            if scale:
                pos = tuple(pos[k] * scale[n][k] for k in range(3))
            if n != node:
                pos = tuple(pos[k] + world.get(n, (0, 0, 0))[k] - world.get(node, (0, 0, 0))[k] for k in range(3))
            p = tuple(costume.clamp16(c) for c in costume.to_pc(pos))
            q = (costume.clamp16(normal[0] * 4096), costume.clamp16(-normal[1] * 4096),
                 costume.clamp16(-normal[2] * 4096))
            if p not in vkeys:
                vkeys[p] = len(verts)
                verts.append(p)
            if q not in nkeys:
                nkeys[q] = len(normals)
                normals.append(q)
            page, uv = where(material, st)
            pages.append(page)
            out.append(((nkeys[q], vkeys[p]), uv))
        page = max(set(pages), key=pages.count)
        out = [(c, (uv if pg == page else (max(0, min(127, uv[0] + (128 if pg > page else -128))), uv[1])))
               for (c, uv), pg in zip(out, pages)]
        if flip:
            out = [out[0], out[2], out[1]]
        prims.append((tuple(c for c, uv in out), tuple(uv for c, uv in out), costume.CBA[page], costume.TSB[page]))
    return objects


# ----------------------------------------------------------------------------
# animations
# ----------------------------------------------------------------------------
def group_animations(pack, group):
    """The animation files of a group (emTTSS), in file order."""
    out = []
    for e in range(1, len(pack.blocks[1])):
        try:
            b = pack.entry(1, e)
        except Exception:
            continue
        if b[:4] != b'BCA0':
            continue
        for name, anim in nsbca.read(b):
            if name.startswith(group):
                out.append((name, anim))
    return out


# DS models whose moves hold every part (below the hip) at ONE place that is
# NOT the model file's rest place: the part offsets must be the moves', as the
# DS draws and measures a part where its move puts it. Found on the sharks, 25
# Nov 2026: the bite's reach test (node 2 within 300 of the player) passed an
# update late on ours because the rest pose has obj2 44 world units further
# back (em0b00: every part differs, obj7 by 137). The same holds for the crow
# em0500 (11 parts, to 32 units), the wasp em0700 (8, to 115), the adder em0a00
# (10, to 50) and the tentacle plant em0f00 (14, to 61). The zombie, spider,
# Hunter, Black Tiger and Yawn agree with their rest pose. The dog, chimera,
# Plant 42 and Tyrant have moves that hold parts somewhere else again for the
# whole move (16 dog moves, to 48 units; chimera moves 20 and 22, to 129;
# Plant 42 moves 3-8 and 12, obj10 by 54) and one move whose parts slide
# frame by frame (the Tyrant's 15, blown apart by the rocket): place_sets
# below writes those beside the moves, and the game puts them on the parts
# with every pose (RebirthEnemy.cpp rbe_places).
MOVE_PLACES = {'em0b00', 'em0b01', 'em0500', 'em0700', 'em0a00', 'em0f00'}


def move_places(model, anims):
    """{node: (x, y, z)} - the local place the animations in `anims`
    (group_animations' list) hold each node at: the one most of their frames
    agree on (to a thousandth of a model unit). A node no animation places is
    left out (the caller keeps the rest pose for it). The moves that hold a
    part somewhere else are place_sets' business."""
    from collections import Counter
    out = {}
    for node, (nm, (t, r, s)) in enumerate(model.nodes):
        seen = Counter()
        for name, a in anims:
            o = {x['index']: x for x in a.objects}.get(node)
            if o is None:
                continue
            for f in range(a.frames):
                v = [nsbca.Animation.sample(o['t'][k], f) for k in range(3)]
                seen[tuple(round(v[k], 3) if v[k] is not None else round(t[k], 3) for k in range(3))] += 1
        if seen:
            out[node] = seen.most_common(1)[0][0]
    return out


def place_sets(model, parents, scale, node_of_part, n, anims, head):
    """The parts' places move by move, for a model whose moves do not all hold
    them where the skeleton's head (`head`, n x [x, y, z] in PC units) has them.
    -> None when they do, else (per_move, sets): per_move[k] is the set move k
    uses, with 0x8000 added when the move has a set for every frame (the first
    is the number, frame f uses number + f); a set is n x (x, y, z) shorts.
    Part 0, the hip, is in every frame already: its row is the head's."""
    def at(a, o, f):
        row = [tuple(head[0])]
        for i in range(1, n):
            node = node_of_part[i]
            t = list(model.nodes[node][1][0])
            ob = o.get(node)
            if ob:
                for k in range(3):
                    v = nsbca.Animation.sample(ob['t'][k], f)
                    if v is not None:
                        t[k] = v
            p = parents.get(node)
            ps = scale[p] if p is not None else (1.0, 1.0, 1.0)
            row.append(tuple(max(-32768, min(32767, int(round(c)))) for c in to_pc([ps[k] * t[k] for k in range(3)])))
        return tuple(row)
    sets, index, per_move, any_other = [], {}, [], False
    base = tuple(tuple(r) for r in head)

    def number(row):
        # within 2 world units of the skeleton's own places on every part: the
        # skeleton's (rounding between the model file and its moves - the
        # zombie's parts are a unit off in every move)
        if all(abs(row[i][k] - base[i][k]) <= 2 for i in range(n) for k in range(3)):
            row = base
        if row not in index:
            index[row] = len(sets)
            sets.append(row)
        return index[row]
    number(base)                                        # set 0: the skeleton's own
    for name, a in anims:
        o = {x['index']: x for x in a.objects}
        rows = [at(a, o, f) for f in range(a.frames)]
        if all(r == rows[0] for r in rows):
            per_move.append(number(rows[0]))
        elif all(abs(r[i][k] - base[i][k]) <= 2 for r in rows for i in range(n) for k in range(3)):
            per_move.append(0)
        else:                                           # a set a frame, in a row
            first = len(sets)
            sets.extend(rows)
            per_move.append(0x8000 | first)
        if per_move[-1] != 0:
            any_other = True
    return (per_move, sets) if any_other else None


def part_offsets(model, parents, scale, world, node_of_part, n, places=None):
    """The n parts' offsets from their parents in PC units: the rest pose's,
    or for the nodes in `places` (move_places) the moves' own - a node's place
    is in its parent's scaled space, as rest_pose has it. Part 0 (the hip)
    keeps the rest pose: its place is in every frame."""
    rel = []
    for i in range(n):
        node = node_of_part[i]
        p = parents.get(node)
        if places and i != 0 and node in places and p is not None:
            off = [scale[p][k] * places[node][k] for k in range(3)]
        else:
            off = [world[node][k] - (world[p][k] if p is not None else 0.0) for k in range(3)]
        rel.append([int(round(c)) for c in to_pc(off)])
    return rel


def convert_frames(anim, node_of_part, root_node, n, size, rest_t, hip_scale=(1.0, 1.0, 1.0)):
    """One DS animation -> [frame bytes] on a skeleton of n parts.
    node_of_part[i] is part i's DS node; the root node (above part 0) folds
    into part 0."""
    objs = {o['index']: o for o in anim.objects}

    def rot(node, f):
        o = objs.get(node)
        r = nsbca.Animation.sample(o['r'], f, True) if o else None
        return r if r is not None else IDENT

    def trans(node, f):
        o = objs.get(node)
        t = list(rest_t[node])
        if o:
            for k in range(3):
                v = nsbca.Animation.sample(o['t'][k], f)
                if v is not None:
                    t[k] = v
        return t

    frames = []
    prev = None
    # root steps too big for the frame's 16 bits (8 model units a frame): the
    # caller's to keep (rebirth_players.py writes them beside the moves)
    convert_frames.overflow = []
    root_prev = trans(root_node, 0) if root_node is not None else [0.0, 0.0, 0.0]
    for f in range(anim.frames):
        angles = []
        for i in range(n):
            r = rot(node_of_part[i], f)
            if i == 0 and root_node is not None:
                r = mm(rot(root_node, f), r)
            local = mm(mm(S, r), S)
            angles.append(emdtool.game_angles(local, prev[i] if prev else None))
        prev = angles
        hip = [c * hip_scale[k] for k, c in enumerate(trans(node_of_part[0], f))]
        if root_node is not None:
            hip = mv(rot(root_node, f), hip)
        pos = to_pc(hip)
        # The root's move into this frame as the DS keeps it, 20.12 fixed
        # point in model units (KnifeMode.cpp turns it into world units the
        # DS way, 0x2090c30); frame 0 holds where the root starts, for the
        # loop back to frame 1.
        root_now = trans(root_node, f) if root_node is not None else [0.0, 0.0, 0.0]
        if f == 0:
            speed = [int(round(root_now[k] * 4096)) for k in range(3)]
        else:
            speed = [int(round(root_now[k] * 4096)) - int(round(root_prev[k] * 4096)) for k in range(3)]
        root_prev = root_now
        if f > 0 and any(not -32768 <= c <= 32767 for c in speed):
            convert_frames.overflow.append((f, speed[0], speed[1], speed[2]))
        data = struct.pack('<6h', *[costume.clamp16(c) for c in pos], *[costume.clamp16(c) for c in speed])
        data += b''.join(struct.pack('<3h', *[x if x < 2048 else x - 4096 for x in a]) for a in angles)
        data += b'\0' * (size - len(data))
        frames.append(data)
    return frames


def write_emd(prefix, extra, emr_head, frames_per_anim, objects, pages):
    """An enemy-format EMD: [prefix] EMR (skeleton + frames), EDD, TMD, TIM
    and the five-word directory."""
    pool, order, anims = {}, [], []
    for frames in frames_per_anim:
        entries = []
        for data in frames:
            if data not in pool:
                pool[data] = len(order)
                order.append(data)
            entries.append((1 << 16) | pool[data])
        anims.append(entries)
    if len(order) > 0xFFFF:
        raise SystemExit('too many animation frames')
    out = bytearray(prefix)
    emr_at = len(out)
    out += emr_head + b''.join(order)
    out += b'\0' * (-len(out) % 4)
    edd_at = len(out)
    out += emdtool.write_edd(anims)
    out += b'\0' * (-len(out) % 4)
    tmd_at = len(out)
    out += costume.write_tmd(objects)
    out += b'\0' * (-len(out) % 4)
    tim_at = len(out)
    out += costume.write_tim(pages)
    out += b'\0' * (-len(out) % 4)
    out += struct.pack('<5I', extra, emr_at, edd_at, tmd_at, tim_at)
    return bytes(out), len(order)


def make_enemy(pack, index, game, out_name, ds_name, group, pc_path):
    model = Model(pack.entry(0, index[ds_name]))
    base = emdtool.Emd(open(os.path.join(game, pc_path), 'rb').read())
    n = base.emr['count']
    names = [nm for nm, _ in model.nodes]
    node_of_part = {}
    for node, nm in enumerate(names):
        if nm.lower().startswith('obj'):
            node_of_part[int(nm[3:]) - 1] = node
    if sorted(node_of_part) != list(range(n)):
        raise SystemExit('%s: nodes %s do not match the PC model\'s %d parts' % (ds_name, names, n))
    root_node = next((node for node, nm in enumerate(names) if not nm.lower().startswith('obj')), None)
    part_of_node = {node: part for part, node in node_of_part.items()}
    parents = node_parents(model)
    scale, world = rest_pose(model, parents)
    _, triangles = model.triangles(allow_scale=True)
    pages, where = sheet_layout(model)
    want = costume.winding_sign(costume.pc_tmd(base.b, base.tmd_at))
    probe = build_objects(model, triangles, world, lambda nd: part_of_node.get(nd, 0), False, n, where, scale)
    flip = costume.winding_sign(probe) != want
    objects = build_objects(model, triangles, world, lambda nd: part_of_node.get(nd, 0), flip, n, where, scale)
    rest_t = {node: list(t) for node, (nm, (t, r, s)) in enumerate(model.nodes)}

    def offset(node):
        p = parents.get(node)
        return [world[node][k] - (world[p][k] if p is not None else 0.0) for k in range(3)]
    rel = [[int(round(c)) for c in to_pc(offset(node_of_part[i]))] for i in range(n)]
    head = emdtool.write_emr_head(base.emr, rel)
    anims = group_animations(pack, group)
    hip_parent = parents.get(node_of_part[0])
    hip_scale = scale[hip_parent] if hip_parent is not None else (1.0, 1.0, 1.0)
    used = USED.get(group)
    frames = []
    for k, (_, a) in enumerate(anims):
        f = convert_frames(a, node_of_part, root_node, n, base.emr['size'], rest_t, hip_scale)
        frames.append(f if used is None or k in used else f[:1])
    # No second animation set (the PC model's moves for what it does to the
    # player, the "extra" section): knife-fight enemies are not given it,
    # which keeps about 27 KB of each out of the room data buffer.
    data, unique = write_emd(b'', 0, head, frames, objects, pages)
    node_map = bytes([part_of_node.get(nd, 0xfe if nd == root_node else 0xff) for nd in range(len(names))])
    data = (data, node_map)
    return data, '%d triangles, %d animations (%d frames, %d distinct), wound %s' % (
        sum(len(o[2]) for o in objects), len(anims), sum(len(f) for f in frames), unique,
        'reversed' if flip else 'as given')


def make_arm(pack, index, game, out_name, ds_name, group):
    model = Model(pack.entry(0, index[ds_name]))
    names = [nm for nm, _ in model.nodes]
    parents = node_parents(model)
    root = next(node for node in range(len(names)) if node not in parents)
    # every node below the model's root is a part, parents first
    order, todo = [], [c for c in range(len(names)) if parents.get(c) == root]
    while todo:
        node = todo.pop(0)
        order.append(node)
        todo += [c for c in range(len(names)) if parents.get(c) == node]
    part_of_node = {node: i for i, node in enumerate(order)}
    n = len(order)
    world, triangles = model.triangles()
    pages, where = sheet_layout(model)
    probe = build_objects(model, triangles, world, lambda nd: part_of_node.get(nd, 0), False, n, where)
    # wound as the PC's own models are (the zombie's stands for them all):
    # the other way, the game culls the arm's outside and shows its inside
    base = emdtool.Emd(open(os.path.join(game, ENEMIES[0][3]), 'rb').read())
    want = costume.winding_sign(costume.pc_tmd(base.b, base.tmd_at))
    flip = costume.winding_sign(probe) != want
    objects = build_objects(model, triangles, world, lambda nd: part_of_node.get(nd, 0), flip, n, where)
    # A part with nothing drawn (the shoulder's root, the knife tip's marker)
    # still needs a triangle (dreamcast/MODELS.md): one of no size.
    for i, (verts, normals, prims) in enumerate(objects):
        if not prims:
            verts.append((0, 0, 0))
            normals.append((0, 0, 4096))
            prims.append((((0, 0), (0, 0), (0, 0)), ((0, 0), (0, 0), (0, 0)), costume.CBA[0], costume.TSB[0]))
    rest_t = {node: list(t) for node, (nm, (t, r, s)) in enumerate(model.nodes)}
    rel = [[int(round(c)) for c in to_pc(rest_t[order[i]])] for i in range(n)]
    emr = {'count': n, 'size': (12 + 6 * n + 3) & ~3,
           'children': [[part_of_node[c] for c in range(len(names)) if parents.get(c) == order[i]]
                        for i in range(n)]}
    head = emdtool.write_emr_head(emr, rel)
    anims = group_animations(pack, group)
    frames = [convert_frames(a, order, root, n, emr['size'], rest_t) for _, a in anims]
    data, unique = write_emd(b'', 0, head, frames, objects, pages)
    node_map = bytes([part_of_node.get(nd, 0xfe if nd == root else 0xff) for nd in range(len(names))])
    data = (data, node_map)
    return data, '%d parts (%s), %d triangles, %d animations (%d distinct frames)' % (
        n, ' '.join(names[o] for o in order), sum(len(o[2]) for o in objects), len(anims), unique)


def main():
    args = sys.argv[1:]
    only = None
    if '--only' in args:
        k = args.index('--only')
        only = args[k + 1]
        del args[k:k + 2]
    if len(args) != 3:
        raise SystemExit(__doc__)
    rom, game, out = args
    pack = Pack(Cart(rom).file('data/cpac_models.bin'))
    index = costume.model_index(pack)
    os.makedirs(out, exist_ok=True)
    for out_name, ds_name, group, pc_path in ENEMIES:
        if only and only not in (out_name, ds_name):
            continue
        (data, node_map), note = make_enemy(pack, index, game, out_name, ds_name, group, pc_path)
        with open(os.path.join(out, out_name + '.EMD'), 'wb') as f:
            f.write(data)
        with open(os.path.join(out, out_name + '.NOD'), 'wb') as f:
            f.write(node_map)
        print('%s.EMD (%s, %d bytes): %s' % (out_name, ds_name, len(data), note))
    for out_name, ds_name, group in ARMS:
        if only and only not in (out_name, ds_name):
            continue
        (data, node_map), note = make_arm(pack, index, game, out_name, ds_name, group)
        with open(os.path.join(out, out_name + '.EMD'), 'wb') as f:
            f.write(data)
        with open(os.path.join(out, out_name + '.NOD'), 'wb') as f:
            f.write(node_map)
        print('%s.EMD (%s, %d bytes): %s' % (out_name, ds_name, len(data), note))


if __name__ == '__main__':
    main()
