"""REBIRTH MODE's enemies moving as Deadly Silence moves them: the DS's own
animations for an enemy kind, for the game's DS enemy code (RebirthEnemy.cpp,
entities/Zombie.cpp).

    rebirth_enemies.py ROM GAME_USA_DIR OVERRIDES_USA

Writes OVERRIDES_USA/REBIRTH/RBZOMBIE.ANM: the 37 animations of the DS's
zombie group em0000 (data/cpac_models.bin block 1, in file order - the DS's
move numbers, 0x205597c), on the PC zombie's 15 parts (DS nodes objNN = PC
part NN-1), in rebirth_players.py's .ANM form: 'RBAN', u16 moves, u16 frame
size, u32 EMR, u32 EDD, u32 table of root steps over 16 bits; the EMR is the
DS model's joints (em0000's - the DS plays the one set on all four zombie
models, whose joints agree to a few units) and every frame: the body's
place, the root node's step into the frame (20.12 model units, 0x2090c30)
and the parts' turns.

Needs Pillow (through the model readers).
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
import emdtool                                                 # noqa: E402
import knife_models as km                                      # noqa: E402

# (output, DS model lending the joints, animation group, PC model lending the part list)
KINDS = [
    ('RBZOMBIE', 'em0000', 'em0000', 'Enemy/Em1000.emd'),
    ('RBCROW', 'em0500', 'em0500', 'Enemy/EM1005.EMD'),
    ('RBSPIDER', 'em0300', 'em0300', 'Enemy/em1003.emd'),
    ('RBDOG', 'em0200', 'em0200', 'Enemy/EM1002.EMD'),
    ('RBHUNTER', 'em0600', 'em0600', 'Enemy/Em1006.emd'),
    ('RBWASP', 'em0700', 'em0700', 'Enemy/EM1007.EMD'),
    ('RBCHIMER', 'em0900', 'em0900', 'Enemy/EM1009.EMD'),
    ('RBPLANT', 'em0800', 'em0800', 'Enemy/EM1008.EMD'),
    ('RBADDER', 'em0a00', 'em0a00', 'Enemy/EM100A.EMD'),
    ('RBSHARK', 'em0b00', 'em0b00', 'Enemy/EM100B.EMD'),
    ('RBSHARK2', 'em0b01', 'em0b01', 'Enemy/EM100B.EMD'),
    ('RBTIGER', 'em0400', 'em0400', 'Enemy/em1004.emd'),
    ('RBMPLANT', 'em0f00', 'em0f00', 'Enemy/EM100F.EMD'),
    # The Tyrants' 16th node, obj16, is the heart: no move turns it (the code
    # beats it by its scale, entities/RebirthTyrant.inc), so the moves are the
    # PC's 15 parts and obj16 is left out.
    ('RBTYRANT', 'em0c00', 'em0c00', 'Enemy/EM100C.EMD', None, True),
    # The DS Yawn plays moves 0-11 of its 49 (entities/RebirthYawn.inc); both
    # Yawns (ids 0x0d and 0x12) take group em0d00 - their kind-table rows agree.
    ('RBYAWN', 'em0d00', 'em0d00', 'Enemy/EM100D.EMD', 12),
]


def find(game, rel):
    folder, name = os.path.split(rel)
    for f in os.listdir(os.path.join(game, folder)):
        if f.lower() == name.lower():
            return os.path.join(game, folder, f)
    raise SystemExit('%s is not in the PC game' % rel)


def make(pack, index, game, ds_name, group, pc_path, keep=None, extra=False):
    """extra: a DS node past the PC's parts (the Tyrants' obj16, the heart,
    which no move of em0c00 turns or moves) is left out of the moves - the
    game draws it as the PC draws its heart, a separate mesh riding part 1."""
    model = Model(pack.entry(0, index[ds_name]))
    base = emdtool.Emd(open(find(game, pc_path), 'rb').read())
    n = base.emr['count']
    names = [nm for nm, _ in model.nodes]
    node_of_part = {}
    for node, nm in enumerate(names):
        if nm.lower().startswith('obj'):
            if extra and int(nm[3:]) - 1 >= n:
                continue
            node_of_part[int(nm[3:]) - 1] = node
    if sorted(node_of_part) != list(range(n)):
        raise SystemExit('%s: nodes %s do not match the PC model\'s %d parts' % (ds_name, names, n))
    root_node = next((node for node, nm in enumerate(names) if not nm.lower().startswith('obj')), None)
    parents = km.node_parents(model)
    scale, world = km.rest_pose(model, parents)
    rest_t = {node: list(t) for node, (nm, (t, r, s)) in enumerate(model.nodes)}

    def offset(node):
        p = parents.get(node)
        return [world[node][k] - (world[p][k] if p is not None else 0.0) for k in range(3)]
    rel = [[int(round(c)) for c in km.to_pc(offset(node_of_part[i]))] for i in range(n)]
    if ds_name in km.MOVE_PLACES:           # parts where the moves hold them, not the rest pose (knife_models.py)
        rel = km.part_offsets(model, parents, scale, world, node_of_part, n,
                              km.move_places(model, km.group_animations(pack, group)))
    head = emdtool.write_emr_head(base.emr, rel)
    hip_parent = parents.get(node_of_part[0])
    hip_scale = scale[hip_parent] if hip_parent is not None else (1.0, 1.0, 1.0)
    size = base.emr['size']
    emr = bytearray(head)
    anims, over, total = [], [], 0
    listing = []
    played = []
    for k, (nm, a) in enumerate(km.group_animations(pack, group)):
        if keep is not None and k >= keep:
            break                                   # moves the game's DS code never plays
        played.append((nm, a))
        frames = km.convert_frames(a, node_of_part, root_node, n, size, rest_t, hip_scale)
        for f, x, y, z in km.convert_frames.overflow:
            over.append((k, f, x, y, z))
        anims.append([(1 << 16) | (total + i) for i in range(len(frames))])
        emr += b''.join(frames)
        total += len(frames)
        listing.append((k, nm, len(frames)))
    if total > 0xFFFF:
        raise SystemExit('too many frames')
    emr += b'\0' * (-len(emr) % 4)
    edd = emdtool.write_edd(anims)
    if len(edd) > 0xFFFF:
        raise SystemExit('the move table is too big for Joint_move')
    edd += b'\0' * (-len(edd) % 4)
    table = struct.pack('<I', len(over)) + b''.join(struct.pack('<HHiii', *o) for o in over)
    # Where each move holds the parts, when the moves do not all hold them at
    # the skeleton's places (km.place_sets): 'PLCS', u16 parts, u16 sets, a u16
    # for each move (padded to 4 bytes), then the sets, 3 shorts a part.
    places = km.place_sets(model, parents, scale, node_of_part, n, played, rel)
    make.places = places
    if places:
        per_move, sets = places
        block = struct.pack('<4sHH', b'PLCS', n, len(sets)) + struct.pack('<%dH' % len(per_move), *per_move)
        block += b'\0' * (-len(block) % 4)
        block += b''.join(struct.pack('<3h', *p) for row in sets for p in row)
        table += block
    data = (struct.pack('<4sHHIII', b'RBAN', len(anims), size, 20, 20 + len(emr), 20 + len(emr) + len(edd))
            + bytes(emr) + edd + table)
    return data, listing, over


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    rom, game, out = sys.argv[1:]
    pack = Pack(Cart(rom).file('data/cpac_models.bin'))
    index = costume.model_index(pack)
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    for name, ds_name, group, pc_path, *keep in KINDS:
        data, listing, over = make(pack, index, game, ds_name, group, pc_path, *keep)
        open(os.path.join(folder, name + '.ANM'), 'wb').write(data)
        print('%s.ANM: %d moves, %d frames, %d bytes' % (name, len(listing), sum(l[2] for l in listing), len(data)))
        if make.places:
            pm, sets = make.places
            print("  part places: %d sets; moves off the skeleton's places: %s" % (
                len(sets), ' '.join('%d%s' % (k, '*' if v & 0x8000 else '') for k, v in enumerate(pm) if v)))
        for o in over:
            print('  move %d frame %d: root step %d %d %d kept beside the frames' % o)


if __name__ == '__main__':
    main()
