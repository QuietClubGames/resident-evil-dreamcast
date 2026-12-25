"""REBIRTH MODE's cast and enemies in Deadly Silence's models (the owner,
2026-11-06: the DS models now, moving as our game moves them; the DS's own
enemy moves and behaviour come later, enemy by enemy).

    rebirth_cast.py ROM GAME_USA_DIR OVERRIDES_USA

Writes OVERRIDES_USA/REBIRTH/<file>.EMD for each model below: the PC game's
own file (its skeleton, moves and everything else) with its mesh and
texture taken from the DS model the DS uses for that character or enemy
(Research/DS_Rebirth/DS_MODELS.md: the people from table 0x2122024 and the
bloodied/extra ones, the enemies from kind table 0x211d024). The game loads
them in place of the PC's files while Rebirth is played
(EntityModelLoader.cpp). Chris, Jill and Rebecca themselves come from
rebirth_players.py (Costume/rebirth).

People (15 parts named mune, atama ...) are made as costume.py makes the DS
outfits (the DS joints); enemies (nodes objNN = PC part NN-1) keep the PC's
joints, as the knife fight's enemies show they fit. A model whose parts do
not match the PC file's is left out and reported.

Needs Pillow.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'model'))
from cart import Cart, Pack                                    # noqa: E402
from nsbmd import Model                                        # noqa: E402
import costume                                                 # noqa: E402
from PIL import Image                                          # noqa: E402
import emdtool                                                 # noqa: E402
import knife_models as km                                      # noqa: E402

# (PC files - Chris's game's and Jill's game's copy - , DS model)
PEOPLE = [
    (['EM1022.EMD', 'EM1122.EMD'], 'em2200'),    # Barry
    (['EM1024.EMD', 'EM1124.EMD'], 'em2400'),    # Wesker
    (['EM1025.EMD', 'EM1125.EMD'], 'em2501'),    # Kenneth (0x25)
    (['EM1026.EMD', 'EM1126.EMD'], 'em1601'),    # Forest (0x26)
    (['EM1027.EMD', 'EM1127.EMD'], 'em2701'),    # Richard
    (['EM1028.EMD', 'EM1128.EMD'], 'em2801'),    # Enrico
    # Kenneth eaten (0x29, em2900) is left out: the DS's has no legs, and the
    # game needs every body part to have triangles (check_models.py).
    (['EM102A.EMD', 'EM112A.EMD'], 'em2a00'),    # Barry hurt (0x2A)
    (['EM102B.EMD', 'EM112B.EMD'], 'em2200'),    # Barry (scene moves)
    (['EM102D.EMD', 'EM112D.EMD'], 'em2200'),    # Barry (scene moves)
    (['EM102E.EMD', 'EM112E.EMD'], 'em2400'),    # Wesker (scene moves)
]
ENEMIES = [
    (['Em1000.emd', 'EM1100.EMD'], 'em0000'),    # zombie
    (['Em1001.emd', 'EM1101.EMD'], 'em0100'),    # naked zombie
    (['EM1002.EMD', 'EM1102.EMD'], 'em0200'),    # dog
    (['em1003.emd', 'EM1103.EMD'], 'em0300'),    # web spinner
    (['em1004.emd', 'EM1104.EMD'], 'em0400'),    # Black Tiger
    (['EM1005.EMD', 'EM1105.EMD'], 'em0500'),    # crow
    (['Em1006.emd', 'EM1106.EMD'], 'em0600'),    # Hunter
    (['EM1007.EMD', 'EM1107.EMD'], 'em0700'),    # wasp
    # Plant 42: em0800 is the vine (16 parts) and em0801 the flower (hontai)
    # and root ball (ne), the PC file's objects 17 and 16 (plant_body).
    (['EM1008.EMD', 'EM1108.EMD'], 'em0800'),    # Plant 42
    (['EM1009.EMD', 'EM1109.EMD'], 'em0900'),    # chimera
    (['EM100A.EMD', 'EM110A.EMD'], 'em0a00'),    # adder
    # The tentacle plant has no model in the DS's kind table; its set-up asks
    # for pack entry 20, em0f00, by number (0x20558c0(e, 0x14)).
    (['EM100F.EMD', 'EM110F.EMD'], 'em0f00'),    # tentacle plant
    (['EM100B.EMD', 'EM110B.EMD'], 'em0b00'),    # Neptune
    (['EM100C.EMD', 'EM110C.EMD'], 'em0c00'),    # Tyrant
    (['EM100D.EMD', 'EM110D.EMD'], 'em0d00'),    # Yawn
    (['EM1010.EMD', 'EM1110.EMD'], 'em1000'),    # Tyrant 2
    (['Em1011.emd', 'EM1111.EMD'], 'em1100'),    # green-coat zombie
    (['EM1012.EMD', 'EM1112.EMD'], 'em0d00'),    # Yawn, second time
]


def find(game, name):
    """The PC file under Enemy/, whatever its case."""
    folder = os.path.join(game, 'Enemy')
    for f in os.listdir(folder):
        if f.lower() == name.lower():
            return os.path.join(folder, f)
    return None


# Kinds whose DS code is in the game (entities/Rebirth*.inc) and that move by
# the DS's moves (REBIRTH/RB*.ANM): their files take the DS model's joint
# places too. Our engine builds a pose on the joints of the model FILE
# (Joint_move only turns them), and the DS moves are turns from the DS's rest
# pose: on the PC's joints a Hunter's arms came out where the PC's hang, and
# its swipe's claw fell 130 units short of the DS's at the frame the DS hits
# (17 Nov 2026, compared running). The mesh is built in the DS's places
# already (build_objects); now the skeleton agrees with it.
DS_JOINTS = {'em0000', 'em0100', 'em1100', 'em0200', 'em0300', 'em0500', 'em0600', 'em0700', 'em0900', 'em0d00',
             'em0a00', 'em0b00', 'em0400', 'em0f00', 'em0c00', 'em1000'}


def enemy_body(model, pc, ds_joints=False, places=None):
    """The PC enemy file with its mesh and texture from the DS model (nodes
    objNN on PC part NN-1; the PC's joints kept, or with `ds_joints` the DS
    model's)."""
    base = emdtool.Emd(pc)
    n = base.emr['count']
    names = [nm for nm, _ in model.nodes]
    node_of_part = {}
    extra = []
    for node, nm in enumerate(names):
        if nm.lower().startswith('obj'):
            k = int(nm[3:]) - 1
            if k < n:
                node_of_part[k] = node
            else:
                extra.append(node)
    if sorted(node_of_part) != list(range(n)):
        raise ValueError('nodes %s do not match the PC model parts (%d)' % (names, n))
    part_of_node = {node: part for part, node in node_of_part.items()}
    parents = km.node_parents(model)
    # A DS node past the PC's parts becomes the PC's mesh object of that number
    # when the PC file has one (the Tyrants' obj16 is the heart, the PC's
    # object 15, drawn on its own beside joint 1), in its own node's space;
    # otherwise it rides with the nearest part above it.
    pc_objects = costume.pc_tmd(pc, base.tmd_at)
    count = n
    for node in list(extra):
        k = int(names[node][3:]) - 1
        if k < len(pc_objects):
            part_of_node[node] = k
            count = max(count, k + 1)
            extra.remove(node)
    for node in extra:
        up = parents.get(node)
        while up is not None and up not in part_of_node:
            up = parents.get(up)
        if up is not None:
            part_of_node[node] = part_of_node[up]
    scale, world = km.rest_pose(model, parents)
    _, triangles = model.triangles(allow_scale=True)
    pages, where = km.sheet_layout(model)
    pc_objects = costume.pc_tmd(pc, base.tmd_at)
    want = costume.winding_sign(pc_objects)
    probe = km.build_objects(model, triangles, world, lambda nd: part_of_node.get(nd, 0), False, count, where, scale)
    flip = costume.winding_sign(probe) != want
    objects = km.build_objects(model, triangles, world, lambda nd: part_of_node.get(nd, 0), flip, count, where, scale)
    objects += pc_objects[count:]           # meshes past the skeleton's parts stay the PC's
    mesh = costume.write_tmd(objects)
    tim = costume.write_tim(pages)
    directory = struct.unpack_from('<4I', pc, len(pc) - 16)
    tmd_at, tim_at = directory[2], directory[3]
    clen = struct.unpack_from('<I', pc, tim_at + 8)[0]
    ilen = struct.unpack_from('<I', pc, tim_at + 8 + clen)[0]
    trailer = pc[tim_at + 8 + clen + ilen:len(pc) - 16]
    out = pc[:tmd_at] + mesh + tim + trailer
    if ds_joints:
        def offset(node):
            p = parents.get(node)
            return [world[node][k] - (world[p][k] if p is not None else 0.0) for k in range(3)]
        out = bytearray(out)
        # `places`: the parts where the DS's moves hold them (km.move_places), for
        # the models in km.MOVE_PLACES - the same offsets rebirth_enemies.py writes
        rels = km.part_offsets(model, parents, scale, world, node_of_part, n, places)
        for i in range(n):
            rel = rels[i] if places else [int(round(c)) for c in km.to_pc(offset(node_of_part[i]))]
            struct.pack_into('<3h', out, base.emr_at + 8 + i * 6, *[costume.clamp16(c) for c in rel])
        out = bytes(out)
    out += struct.pack('<4I', directory[0], directory[1], tmd_at, tmd_at + len(mesh))
    return out, '%d triangles (the PC\'s %d bytes before the texture, now %d)' % (
        sum(len(o[2]) for o in objects[:n]), tim_at, tmd_at + len(mesh))


def plant_body(vine, flower, pc):
    """Plant 42 as the DS draws it: the vine from em0800 (obj1..obj16 on PC
    parts 0-15, on the DS's joints - its moves, REBIRTH/RBPLANT.ANM, are turns
    on them; on the PC's joints, 1.15 to 1.7 times shorter, the DS's reach
    never brought the tip down into its grab window, 22 Nov 2026) and the
    flower and root ball from em0801 (hontai, ne: the PC's objects 17 and 16,
    the same shapes to the unit). The flower's texture goes on page 0 and
    the vine's on page 1, as in the PC file (the vine on page 0 drew the root
    ball white)."""
    base = emdtool.Emd(pc)
    n = base.emr['count']
    names = [nm for nm, _ in vine.nodes]
    node_of_part = {int(nm[3:]) - 1: node for node, nm in enumerate(names) if nm.lower().startswith('obj')}
    if sorted(node_of_part) != list(range(n)):
        raise ValueError('nodes %s do not match the PC model parts (%d)' % (names, n))
    part_of_node = {node: part for part, node in node_of_part.items()}
    pc_objects = costume.pc_tmd(pc, base.tmd_at)
    if len(pc_objects) != n + 2:
        raise ValueError('the PC plant has %d objects, not %d' % (len(pc_objects), n + 2))
    fnames = [nm for nm, _ in flower.nodes]
    part_of_fnode = {fnames.index('ne'): n, fnames.index('hontai'): n + 1}
    want = costume.winding_sign(pc_objects)
    pages = [Image.new('RGBA', (128, 256), (0, 0, 0, 0)) for _ in range(2)]
    out_objects = []
    for page, model, part_of, count in ((1, vine, part_of_node, n), (0, flower, part_of_fnode, n + 2)):
        texs = [k for k, mat in enumerate(model.materials) if model.texture(k) is not None]
        if len({model.materials[k]['tex'] for k in texs}) != 1:
            raise ValueError('%s: one texture expected' % model.name)
        w, h, px = model.texture(texs[0])
        img = Image.new('RGBA', (w, h))
        img.putdata(px)
        pages[page].paste(img.crop((0, 0, 128, min(256, h))), (0, 0))

        def where(material, st, model=model, page=page):
            u, v = costume.texel(model, material, st)
            return page, (min(u, 127), v)
        parents = km.node_parents(model)
        scale, world = km.rest_pose(model, parents)
        _, triangles = model.triangles(allow_scale=True)
        probe = km.build_objects(model, triangles, world, lambda nd: part_of.get(nd, 0), False, count, where, scale)
        flip = costume.winding_sign([o for o in probe if o[2]]) != want
        objects = km.build_objects(model, triangles, world, lambda nd: part_of.get(nd, 0), flip, count, where, scale)
        if model is vine:
            out_objects = objects
            vine_parents, vine_world = parents, world
        else:
            out_objects += objects[n:]
    mesh = costume.write_tmd(out_objects)
    tim = costume.write_tim(pages)
    directory = struct.unpack_from('<4I', pc, len(pc) - 16)
    tmd_at, tim_at = directory[2], directory[3]
    clen = struct.unpack_from('<I', pc, tim_at + 8)[0]
    ilen = struct.unpack_from('<I', pc, tim_at + 8 + clen)[0]
    trailer = pc[tim_at + 8 + clen + ilen:len(pc) - 16]
    out = bytearray(pc[:tmd_at] + mesh + tim + trailer)
    for i in range(n):
        node = node_of_part[i]
        p = vine_parents.get(node)
        rel = [int(round(c)) for c in km.to_pc([vine_world[node][k] - (vine_world[p][k] if p is not None else 0.0)
                                                 for k in range(3)])]
        struct.pack_into('<3h', out, base.emr_at + 8 + i * 6, *[costume.clamp16(c) for c in rel])
    out = bytes(out) + struct.pack('<4I', directory[0], directory[1], tmd_at, tmd_at + len(mesh))
    return out, "%d triangles, the DS's joints (vine em0800, flower em0801)" % sum(len(o[2]) for o in out_objects)


# Rebirth's zombies move by the DS's own moves (REBIRTH/RBZOMBIE.ANM,
# rebirth_enemies.py; entities/RebirthZombie*.inc), which the game keeps in
# the room's data buffer beside the models. The PC's moves in these files -
# and the moves they carry for a grabbed player - are never played there, so
# they are cut to one frame each (the numbering kept), which makes the room
# hold less than it did on the PC.
# Kinds whose DS code is in the game (entities/Rebirth*.inc) and plays only the DS moves:
# the zombies, the dog, the web spinner and the Hunter.
NO_PC_MOVES = ('em1000.emd', 'em1100.emd', 'em1001.emd', 'em1101.emd', 'em1011.emd', 'em1111.emd',
               'em1002.emd', 'em1102.emd', 'em1003.emd', 'em1103.emd', 'em1006.emd', 'em1106.emd',
               'em100c.emd', 'em110c.emd', 'em1010.emd', 'em1110.emd')


def strip_moves(emd):
    n = len(emd) & ~3
    extra, emr_at, edd_at, tmd_at, tim_at = struct.unpack_from('<5I', emd, n - 20)
    emr = emdtool.read_emr(emd, emr_at)
    anims = emdtool.read_edd(emd, edd_at)
    head = emd[emr_at:emr_at + emr['fo']]
    frames, table = [], []
    for a in anims:
        k = a[0] & 0xFFFF if a else 0
        at = emr_at + emr['fo'] + k * emr['size']
        table.append([(1 << 16) | len(frames)])
        frames.append(emd[at:at + emr['size']])
    out = bytearray(head + b''.join(frames))
    out += b'\0' * (-len(out) % 4)
    new_edd = len(out)
    out += emdtool.write_edd(table)
    out += b'\0' * (-len(out) % 4)
    new_tmd = len(out)
    out += emd[tmd_at:tim_at]
    out += b'\0' * (-len(out) % 4)
    new_tim = len(out)
    out += emd[tim_at:n - 20]
    out += b'\0' * (-len(out) % 4)
    out += struct.pack('<5I', 0, 0, new_edd, new_tmd, new_tim)
    return bytes(out)


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    rom, game, out = sys.argv[1:]
    pack = Pack(Cart(rom).file('data/cpac_models.bin'))
    index = costume.model_index(pack)
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    for files, ds in PEOPLE + ENEMIES:
        model = Model(pack.entry(0, index[ds]))
        for name in files:
            path = find(game, name)
            if path is None:
                print('%s: not in the PC game, left out' % name)
                continue
            pc = open(path, 'rb').read()
            try:
                if (files, ds) in PEOPLE:
                    data, notes, _, _, _, _ = costume.body(model, pc, False)
                    note = '; '.join(notes)
                elif ds == 'em0800':
                    data, note = plant_body(model, Model(pack.entry(0, index['em0801'])), pc)
                else:
                    places = km.move_places(model, km.group_animations(pack, ds)) if ds in km.MOVE_PLACES else None
                    data, note = enemy_body(model, pc, ds in DS_JOINTS, places)
                    if ds in DS_JOINTS:
                        note += '; the DS\'s joints'
            except (ValueError, SystemExit, KeyError, AttributeError, IndexError) as e:
                print('%s from %s: left out - %s' % (name, ds, e))
                continue
            if name.lower() in NO_PC_MOVES:
                before = len(data)
                data = strip_moves(data)
                note += '; the PC moves cut to a frame each (%d -> %d bytes)' % (before, len(data))
            open(os.path.join(folder, name.upper()), 'wb').write(data)
            print('%s from %s: %s' % (name.upper(), ds, note))


if __name__ == '__main__':
    main()
