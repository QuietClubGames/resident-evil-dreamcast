"""REBIRTH MODE's players, taken from Deadly Silence: the playable models and
every one of the DS's own player moves.

    rebirth_players.py ROM GAME_USA_DIR OVERRIDES_USA [--test N] [--blood]

ROM            the Deadly Silence (USA) cartridge image (.nds)
GAME_USA_DIR   the PC game's USA folder (the player models' files)
OVERRIDES_USA  dreamcast/overrides/USA

The DS player is its own code with its own move lists
(Research/DS_Rebirth/DS_PLAYER.md): data/cpac_models.bin block 1 holds the
moves as animation groups - group 22 the men's (em2000_*, 220 moves), group
23 the women's (em2100_*, 176) - and the game plays move n of a group, n
counted in file order. Writes:

    Costume/rebirth/     REBIRTH MODE's hidden outfit, made as costume.py
                         makes the DS outfits: Chris (DS em2000) as CHAR10.EMD
                         and EM1020.EMD, Jill (em2100) as CHAR11.EMD and
                         EM1021.EMD, Rebecca (em2300) as CHAR13.EMD, EM1023
                         and EM102C, on the PC files with the DS joints, and
                         their DS weapon models as Wxx.EMW
    Costume/rbcloset/    the DS's closet outfits (Chris em3000, Jill em3100),
                         worn in Rebirth in place of CLOSET ONE
    Costume/<folder>/CHAR1xR.TIM, CHAR1xG.TIM
                         the playable model's texture from the DS's
                         blood-streaked copy of the same model (red, and
                         green for the Blood Color option): the DS puts it on
                         the player who dies (0x2072dc8, tables 0x211da7c /
                         0x211daac). Also for the DS outfits (DSNINJA,
                         DSPOLICE, DSCHEER), which Rebirth keeps.
    REBIRTH/RBMEN.ANM    group 22's moves, on CHAR10.EMD's skeleton
    REBIRTH/RBWOMEN.ANM  group 23's moves, on CHAR11.EMD's

An .ANM is ready for Joint_move: "RBAN", u16 move count, u16 frame size,
u32 offset of an EMR (the model's skeleton header followed by every move's
frames), u32 offset of an EDD (one animation per move, in the DS's order,
each frame shown once). A frame is an RE1 skeleton frame: s16 x, y, z of the
hip, s16 the root's move into this frame in the DS's 20.12 model units (as
Master of Knifing's KEM files keep it), then s16 x, y, z angles per part.
The moves stay out of the model: all of Chris's are ~800 KB.

--blood: only the blood-streaked textures (the outfits already made).

--test N: also write REBIRTH/RBTEST10.EMD, Chris with his first N moves
inside, for the Extras model viewer.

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
import emdtool                                                 # noqa: E402
import knife_models as km                                      # noqa: E402

# The hidden outfit's entries, as costume.py's COSTUMES.
OUTFIT = [
    ('rebirth', 'em2000', ['Enemy/Char10.emd', 'Enemy/EM1020.EMD'], '0',
     ['W00', 'W01', 'W02', 'W03', 'W04', 'W05', 'W06', 'W07', 'W0B']),
    ('rebirth', 'em2100', ['Enemy/CHAR11.EMD', 'Enemy/EM1021.EMD'], '1',
     ['W10', 'W11', 'W12', 'W13', 'W14', 'W15', 'W16', 'W17', 'W1B']),
    ('rebirth', 'em2300', ['Enemy/CHAR13.EMD', 'Enemy/EM1023.EMD', 'Enemy/EM102C.EMD'], '3',
     ['W30', 'W11', 'W32', 'W13', 'W14', 'W15', 'W16', 'W17', 'W1B']),
    # The DS's versions of the closet's first outfits (its outfit row 1,
    # table 0x2122024): worn in Rebirth when CLOSET ONE is chosen.
    ('rbcloset', 'em3000', ['Enemy/Char10.emd', 'Enemy/EM1020.EMD'], '0',
     ['W00', 'W01', 'W02', 'W03', 'W04', 'W05', 'W06', 'W07', 'W0B']),
    ('rbcloset', 'em3100', ['Enemy/CHAR11.EMD', 'Enemy/EM1021.EMD'], '1',
     ['W10', 'W11', 'W12', 'W13', 'W14', 'W15', 'W16', 'W17', 'W1B']),
]
# (the outfit's model the moves are on, DS model, move group, .ANM)
PLAYERS = [
    ('CHAR10.EMD', 'em2000', 'em2000', 'RBMEN'),
    ('CHAR11.EMD', 'em2100', 'em2100', 'RBWOMEN'),
]


def bloody(ds_name, colour):
    """The DS's blood-streaked copy of a person: em2000 -> em2020 (red) and
    em2030 (green)."""
    return ds_name[:4] + ('2' if colour == 'R' else '3') + ds_name[5]


def blood_textures(pack, index, game, weapons, costumes, entry):
    """CHAR1xR.TIM / CHAR1xG.TIM for an outfit entry's playable model: the
    bloody DS model made exactly as the outfit was (costume.body), so its
    pages carry the same moved pieces; only the TIM is kept."""
    folder, ds_name, pc_models, _, _ = entry
    pc = open(os.path.join(game, pc_models[0]), 'rb').read()
    extras = [(name, costume.pc_weapon_file(game, weapons, name)) for name in costume.EXTRA_WEAPONS]
    extras = [(name, b) for name, b in extras if b is not None]
    base = os.path.splitext(os.path.basename(pc_models[0]))[0].upper()
    # the outfit's model as it is on the disc: the bloody one must match it
    # up to its texture
    shipped = [f for f in os.listdir(os.path.join(costumes, folder)) if f.upper() == base + '.EMD']
    if not shipped:
        return
    plain = open(os.path.join(costumes, folder, shipped[0]), 'rb').read()
    tim_at = struct.unpack_from('<I', plain, len(plain) - 4)[0]
    for colour in 'RG':
        name = bloody(ds_name, colour)
        if name not in index:
            print('  %s: no %s on the cartridge' % (folder, name))
            continue
        emd = costume.body(Model(pack.entry(0, index[name])), pc, True, extras)[0]
        if emd[:tim_at] != plain[:tim_at] or struct.unpack_from('<I', emd, len(emd) - 4)[0] != tim_at:
            print('  %s: %s is not the same mesh as %s; left out' % (folder, name, ds_name))
            continue
        clen = struct.unpack_from('<I', emd, tim_at + 8)[0]
        ilen = struct.unpack_from('<I', emd, tim_at + 8 + clen)[0]
        out = os.path.join(costumes, folder, '%s%s.TIM' % (base, colour))
        open(out, 'wb').write(emd[tim_at:tim_at + 8 + clen + ilen])
        print('%s/%s%s.TIM from %s' % (folder, base, colour, name))


def group_moves(pack, name):
    """The group's moves in file order (block 1), as nsbca animations."""
    out = []
    for e in range(1, len(pack.blocks[1])):
        b = pack.entry(1, e)
        if b[:4] != b'BCA0':
            continue
        for nm, anim in km.nsbca.read(b):
            if nm.startswith(name + '_'):
                out.append((nm, anim))
    return out


def player(pack, index, emd, ds_name, group):
    """The group's moves as frames on the outfit model `emd`'s skeleton."""
    model = Model(pack.entry(0, index[ds_name]))
    base = emdtool.Emd(emd)
    names = [nm for nm, _ in model.nodes]
    node_of_part = {}
    for node, nm in enumerate(names):
        part = costume.part_of(nm)
        if part is not None:
            node_of_part[part] = node
    if sorted(node_of_part) != list(range(15)):
        raise SystemExit('%s: nodes %s are not the 15 player parts' % (ds_name, names))
    root_node = next(node for node, nm in enumerate(names) if costume.part_of(nm) is None)
    parents = km.node_parents(model)
    scale, world = km.rest_pose(model, parents)
    rest_t = {node: list(t) for node, (nm, (t, r, s)) in enumerate(model.nodes)}
    hip_parent = parents.get(node_of_part[0])
    hip_scale = scale[hip_parent] if hip_parent is not None else (1.0, 1.0, 1.0)
    size = base.emr['size']
    moves = []
    for nm, anim in group_moves(pack, group):
        moves.append((nm, km.convert_frames(anim, node_of_part, root_node, 15, size, rest_t, hip_scale)))
        for f, x, y, z in km.convert_frames.overflow:
            OVERFLOW.setdefault(group, []).append((len(moves) - 1, f, x, y, z))
    return moves, size, base


OVERFLOW = {}       # group -> [(move, frame, x, y, z)]: root steps over 8 model units a frame


def write_anm(moves, size, base, emd, over=()):
    """The moves as an EMR (the model's skeleton header, then the frames)
    and an EDD, behind a 20-byte header; last, the root steps a frame's 16
    bits cannot hold (the jump down off a ledge drops 9 model units a frame:
    cut to 8 it landed 297 short, found against the DS running, 16 Nov):
    u32 count, then u16 move, u16 frame, s32 x, y, z each (20.12 as the
    frames'). RebirthPlayer.cpp rbp_frame_speed reads them."""
    emr = bytearray(emd[base.emr_at:base.emr_at + base.emr['fo']])
    anims, n = [], 0
    for nm, frames in moves:
        anims.append([(1 << 16) | (n + k) for k in range(len(frames))])
        emr += b''.join(frames)
        n += len(frames)
    if n > 0xFFFF:
        raise SystemExit('too many frames')
    emr += b'\0' * (-len(emr) % 4)
    edd = emdtool.write_edd(anims)
    if len(edd) > 0xFFFF:
        raise SystemExit('the move table is too big for Joint_move')
    edd += b'\0' * (-len(edd) % 4)
    table = struct.pack('<I', len(over)) + b''.join(struct.pack('<HHiii', *o) for o in over)
    return (struct.pack('<4sHHIII', b'RBAN', len(moves), size, 20, 20 + len(emr), 20 + len(emr) + len(edd))
            + bytes(emr) + edd + table)


def with_moves(emd, frames_per_move):
    """The model with these moves as its EDD/EMR frames (viewer test)."""
    e = emdtool.Emd(emd)
    head = emd[e.emr_at:e.emr_at + e.emr['fo']]
    objects = costume.pc_tmd(emd, e.tmd_at)
    pages = costume.pc_sheet(emd, e.tim_at)
    data, _ = km.write_emd(emd[:e.emr_at], e.extra, head, frames_per_move, objects, pages)
    return data


def main():
    args = sys.argv[1:]
    test = None
    if '--test' in args:
        k = args.index('--test')
        test = int(args[k + 1])
        del args[k:k + 2]
    blood_only = '--blood' in args
    if blood_only:
        args.remove('--blood')
    if len(args) != 3:
        raise SystemExit(__doc__)
    rom, game, out = args
    pack = Pack(Cart(rom).file('data/cpac_models.bin'))
    index = costume.model_index(pack)
    costumes = os.path.join(out, 'Costume')
    if blood_only:
        for entry in OUTFIT + costume.COSTUMES:
            if os.path.isdir(os.path.join(costumes, entry[0])):
                blood_textures(pack, index, game, os.path.join(out, 'Players'), costumes, entry)
        return
    for entry in OUTFIT:
        costume.make(pack, index, game, os.path.join(out, 'Players'), costumes, entry)
    for entry in OUTFIT + costume.COSTUMES:
        if os.path.isdir(os.path.join(costumes, entry[0])):
            blood_textures(pack, index, game, os.path.join(out, 'Players'), costumes, entry)
    moves_dir = os.path.join(out, 'REBIRTH')
    os.makedirs(moves_dir, exist_ok=True)
    for model_file, ds_name, group, anm in PLAYERS:
        emd = open(os.path.join(costumes, 'rebirth', model_file), 'rb').read()
        moves, size, base = player(pack, index, emd, ds_name, group)
        data = write_anm(moves, size, base, emd, OVERFLOW.get(group, ()))
        open(os.path.join(moves_dir, anm + '.ANM'), 'wb').write(data)
        print('%s.ANM: %d moves, %d frames, %d bytes' % (anm, len(moves), sum(len(f) for _, f in moves), len(data)))
        for o in OVERFLOW.get(group, ()):
            print('  move %d frame %d: root step %d %d %d kept beside the frames' % o)
        if test and model_file == 'CHAR10.EMD':
            t = with_moves(emd, [f for _, f in moves[:test]])
            open(os.path.join(moves_dir, 'RBTEST10.EMD'), 'wb').write(t)
            print('RBTEST10.EMD: %d moves inside, %d bytes' % (test, len(t)))


if __name__ == '__main__':
    main()
