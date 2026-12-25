#!/usr/bin/env python3
"""The 1995 prototype's enemies, for GAME OPTIONS' 1995 PROTOTYPE (EntityModelLoader.cpp).

    make_prototype_enemies.py PROTO_BIN GAME_USA OUT_USA [--spots FILE]

PROTO_BIN  the owner's "BioHazard - 1995 - 08 - 04 - Sample.bin" (read only)
GAME_USA   the PC game's USA folder (read only)
OUT_USA    dreamcast/overrides/USA

The 1995-08-04 sample has early looks of five of the final game's enemies
in PSX/STAGE1/ENEMY, each with the final one's skeleton or body:

    EM100  white-coat zombie  another head, dark curly hair     -> em1000 / em1100
    EM102  Cerberus           a clean black-and-tan Doberman    -> em1002 / em1102
    EM104  Black Tiger        orange and brown                  -> em1004 / em1104
    EM106  Hunter             yellow-brown skin                 -> em1006 / em1106
    EM101  Yawn (the first)   plain reddish scales              -> em100d / em110d

Its files are the early layout - skeleton at the start, then animations,
mesh and texture, three offsets at the end. Each prototype mesh (TMD) and
texture (TIM) is put in the PC's file in place of its own: the PC's
skeleton and moves, the prototype's look. A mesh whose skeleton differs
from the PC's is taken only when every part is the PC's own shape (Yawn:
the same body, its rest pose laid out otherwise). Written as
enemy/proto/em1<c><id>.emd, c 0 for Chris's table and 1 for Jill's.

--spots writes, for the game, every white-coat zombie, Cerberus and Hunter
the rooms' start-up scripts place: kind, stage, room, player file and enemy
slot. The room where the first zombie eats Kenneth is left out for the
zombies, so that one stays the zombie everyone remembers.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, 'model'))
sys.path.insert(0, os.path.join(HERE, 'dc'))
import emdtool  # noqa: E402
from list_ps1_disc import read_blocks, records, BLOCK  # noqa: E402

ENEMIES = [('EM100', 0x00), ('EM102', 0x02), ('EM104', 0x04), ('EM106', 0x06), ('EM101', 0x0D)]
SPOT_KINDS = (0x00, 0x02, 0x06)     # the kinds the game picks one or two of
KENNETH = (0x30, 0x34)              # his corpse, and its devoured state


def proto_files(image):
    out = {}
    with open(image, 'rb') as s:
        root = read_blocks(s, 16, BLOCK)[156:190]

        def walk(extent, length, path):
            for name, child, size, directory in records(read_blocks(s, extent, length)):
                full = path + '/' + name.split(';')[0]
                if directory:
                    walk(child, size, full)
                elif full.upper().startswith('/PSX/STAGE1/ENEMY/'):
                    out[full.upper().rsplit('/', 1)[1][:-4]] = bytes(read_blocks(s, child, size))
        walk(struct.unpack_from('<I', root, 2)[0], struct.unpack_from('<I', root, 10)[0], '')
    if 'EM100' not in out:
        raise SystemExit('%s: no PSX/STAGE1/ENEMY/EM100.EMD (is it the 1995-08-04 sample?)' % image)
    return out


def find(folder, name):
    for f in os.listdir(folder):
        if f.upper() == name.upper():
            return os.path.join(folder, f)
    raise SystemExit('%s is missing from %s' % (name, folder))


def build(pc, proto, what):
    edd1, emr, edd2, tmd, tim = emdtool.emd_sections(pc)
    p_edd, p_tmd, p_tim = struct.unpack_from('<3I', proto, (len(proto) & ~3) - 12)
    p_emr = emdtool.read_emr(proto, 0)
    q_emr = emdtool.read_emr(pc, emr)
    p_parts = emdtool.read_tmd(proto, p_tmd)
    q_parts = emdtool.read_tmd(pc, tmd)
    if p_emr['count'] != q_emr['count'] or len(p_parts) != len(q_parts):
        raise SystemExit('%s: the prototype has another number of joints or parts' % what)
    same_skeleton = p_emr['rel'] == q_emr['rel'] and p_emr['children'] == q_emr['children']
    if not same_skeleton and any(a[0] != b[0] for a, b in zip(p_parts, q_parts)):
        raise SystemExit('%s: another skeleton and another body - it would not fit' % what)
    tim_end = emdtool.read_tim(proto, p_tim)['end']
    out = bytearray(pc[:tmd])
    out += proto[p_tmd:p_tim]
    new_tim = len(out)
    out += proto[p_tim:tim_end]
    out += b'\0' * (-len(out) & 3)
    out += struct.pack('<5I', edd1, emr, edd2, tmd, new_tim)
    return bytes(out)


def spots(game):
    import arrange_sounds
    out = []
    for stage in range(1, 8):
        folder = os.path.join(game, 'STAGE%d' % stage)
        if not os.path.isdir(folder):
            continue
        for f in sorted(os.listdir(folder)):
            u = f.upper()
            if not (u.startswith('ROOM') and u.endswith('.RDT') and len(u) == 12):
                continue
            data = open(os.path.join(folder, f), 'rb').read()
            sets = []
            for body in arrange_sounds.init_blocks(data):
                for off, op, args in arrange_sounds.commands(body):
                    if op == 0x1B and len(args) > 0x14:
                        sets.append((args[0], args[0x11]))
            kenneth = any(kind in KENNETH for kind, slot in sets)
            room, player = int(u[5:7], 16), int(u[7])
            for kind in SPOT_KINDS:
                if kind == 0x00 and kenneth:
                    continue
                for slot in sorted({s for k, s in sets if k == kind}):
                    out.append((kind, stage - 1, room, player, slot))
    return out


def main():
    argv = sys.argv[1:]
    spots_path = None
    if '--spots' in argv:
        i = argv.index('--spots')
        spots_path = argv[i + 1]
        del argv[i:i + 2]
    if len(argv) != 3:
        raise SystemExit(__doc__)
    image, game, out_dir = argv
    protos = proto_files(image)
    folder = os.path.join(out_dir, 'enemy', 'proto')
    os.makedirs(folder, exist_ok=True)
    for name, kind in ENEMIES:
        for player in (0, 1):
            pc_name = 'EM1%d%02X.EMD' % (player, kind)
            data = build(open(find(os.path.join(game, 'ENEMY'), pc_name), 'rb').read(), protos[name],
                         '%s -> %s' % (name, pc_name))
            out_name = 'em1%d%02x.emd' % (player, kind)
            open(os.path.join(folder, out_name), 'wb').write(data)
            print('wrote enemy/proto/%s (%d bytes)' % (out_name, len(data)))
    if spots_path:
        found = spots(game)
        with open(spots_path, 'w', newline='\n') as f:
            for kind, stage, room, player, slot in found:
                f.write('    { 0x%02X, %d, 0x%02X, %d, %d },\n' % (kind, stage, room, player, slot))
        print('%d spots to %s' % (len(found), spots_path))


if __name__ == '__main__':
    main()
