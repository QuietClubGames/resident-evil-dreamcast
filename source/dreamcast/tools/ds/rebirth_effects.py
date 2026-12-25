"""REBIRTH MODE: the effect pictures the DS's added enemies need in rooms of ours that lack them.

    rebirth_effects.py GAME_DIR OVERRIDES_USA

A room's effects (blood, a spider's spit, crow feathers...) are declared by its RDT: up to 8
effect types, each a description block and a TIM (RDT +0x7c index, +0x80 / +0x84 offset
tables read backwards; EffectSprites.cpp InitRoomEffSprite). The engine only draws the types
the room declares - any other is skipped (Effect_CreateBillboard), damage and all where the
effect carries it (the spider's spit glob, effect 0x1E, is what hits the player). Deadly
Silence draws every effect in every room; Rebirth puts its enemies (REBIRTH.BIN) in rooms
whose PC files never had them, so e.g. a dog shot in the main hall bled nothing and 406's
spider spat nothing.

This finds, for every room record of REBIRTH.BIN, the effect types its enemies' code uses
that the room's RDT does not declare and the core set (core00.esp) does not hold, and writes
REBIRTH/FXsrrw.BIN (s our stage, rr room, w 0 Chris / 1 Jill) with those types' blocks and
TIMs, copied from the first PC room that declares each. In order of need: blood (3, 4) first,
then the enemy's own, the zombies' vomit (0x20) last - the game adds them while the room has
free entries (8 in all).

FXsrrw.BIN: 'RBFX', u8 count, 3 x 0; count x {u8 type, 3 x 0, u32 block offset, u32 TIM
offset}; the blocks and TIMs (4-aligned).
"""
import glob
import os
import struct
import sys

# the effect types each enemy's code uses (Effect_CreateBillboard calls in entities/*.cpp
# and Rebirth*.inc), by enemy id
NEED = {0: [3, 4, 0x20], 1: [3, 4, 0x20], 0x11: [3, 4, 0x20], 0x16: [3, 4, 0x20],
        2: [3, 4], 3: [3, 4, 0x1e], 4: [3, 4, 0x1e], 5: [0x1c], 6: [3], 7: [], 8: [0x1e],
        9: [3, 4, 0x1d], 0x0a: [3, 4], 0x0b: [0x17], 0x19: [0x17], 0x0c: [0x15, 1],
        0x10: [0x15, 1], 0x0d: [], 0x12: [], 0x0f: [], 0x13: [3, 4, 0x1e]}
ORDER = [3, 4, 0x1e, 0x1c, 0x1d, 0x17, 0x15, 1, 0x20]


def rdt_effects(d):
    """[(type, block bytes, TIM bytes)] a PC RDT declares."""
    if len(d) < 0x200:
        return []
    ia, da, sa = struct.unpack_from('<3I', d, 0x7c)
    if not 0 < ia < len(d):
        return []
    offs = set(struct.unpack_from('<38I', d, 0))
    entries = []
    for i in range(8):
        t = d[ia + i]
        if t == 0xff:
            break
        entries.append((t, struct.unpack_from('<I', d, da - i * 4)[0], struct.unpack_from('<I', d, sa - i * 4)[0]))
    offs |= {e[1] for e in entries} | {e[2] for e in entries}
    out = []
    for t, info, tim in entries:
        end = min([o for o in offs if o > info] + [len(d)])
        flags = struct.unpack_from('<I', d, tim + 4)[0]
        at = tim + 8
        if flags & 8:
            at += struct.unpack_from('<I', d, at)[0]
        at += struct.unpack_from('<I', d, at)[0]
        out.append((t, d[info:end], d[tim:at]))
    return out


def room_file(game, overrides, stage, room, who):
    """The room file a Rebirth game loads (rebirth_scenes.our_room). Until 1 Dec 2026 this looked
    only for a whole room file in ARRANGE/ and else took the PC's, so an Arrange room kept as a
    patch (.RDP) was read as the PC's room."""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import rebirth_scenes as RS
    data, _ = RS.our_room(game, overrides, RS.arrange_list(overrides), stage, room, who)
    return data


def rebirth_rooms(overrides):
    d = open(os.path.join(overrides, 'Data', 'REBIRTH.BIN'), 'rb').read()
    out = []
    for i in range(struct.unpack_from('<I', d, 4)[0]):
        st, rm, who, _, off, size = struct.unpack_from('<BBBBII', d, 8 + i * 12)
        s = d[off:off + size]
        kinds, j = set(), 0
        while True:                         # enemy_set (0x1B) lines: kind byte 1, 22 bytes
            j = s.find(b'\x1b', j)
            if j < 0:
                break
            if j + 22 <= len(s) and s[j + 1] < 0x20:
                kinds.add(s[j + 1])
            j += 1
        out.append((st, rm, who, kinds))
    return out


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    game, overrides = sys.argv[1:]
    core = set(open(os.path.join(game, 'Data', 'CORE00.ESP'), 'rb').read()[:8]) - {0xff}
    donors = {}
    for p in sorted(glob.glob(os.path.join(game, 'Stage*', 'ROOM*.RDT'))):
        for t, block, tim in rdt_effects(open(p, 'rb').read()):
            donors.setdefault(t, (block, tim, os.path.basename(p)))
    folder = os.path.join(overrides, 'REBIRTH')
    for old in glob.glob(os.path.join(folder, 'FX*.BIN')):
        os.remove(old)
    written, total = 0, 0
    for st, rm, who, kinds in rebirth_rooms(overrides):
        for w in ((0, 1) if who == 2 else (who,)):
            d = room_file(game, overrides, st, rm, w)
            if d is None:
                continue
            have = {t for t, _, _ in rdt_effects(d)}
            need = set()
            for k in kinds:
                need |= set(NEED.get(k, []))
            missing = [t for t in ORDER if t in need and t not in have and t not in core and t in donors]
            if not missing:
                continue
            head = bytearray(b'RBFX' + bytes([len(missing), 0, 0, 0]))
            body = bytearray()
            base = 8 + 12 * len(missing)
            for t in missing:
                block, tim, _ = donors[t]
                bo = base + len(body)
                body += block + b'\0' * (-len(block) % 4)
                to = base + len(body)
                body += tim + b'\0' * (-len(tim) % 4)
                head += struct.pack('<B3xII', t, bo, to)
            data = bytes(head + body)
            open(os.path.join(folder, 'FX%X%02X%d.BIN' % (st, rm, w)), 'wb').write(data)
            written += 1
            total += len(data)
    print('%d room files, %d KB; donors: %s' % (written, total // 1024,
          ', '.join('%02x %s' % (t, donors[t][2]) for t in ORDER if t in donors)))


if __name__ == '__main__':
    main()
