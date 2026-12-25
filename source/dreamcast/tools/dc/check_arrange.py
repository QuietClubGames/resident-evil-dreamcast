"""Check the Arrange rooms arrange.py made.

    check_arrange.py GAME_USA_DIR OVERRIDES_USA_DIR

Rebuilds every room file under OVERRIDES_USA_DIR/ARRANGE (an .RDP from the
PC's room, its hash checked) and reports, for each:

- a header offset past the end of the file;
- an object or item model (header +0x50 / +0x54 tables) whose TMD or TIM
  lies past the end or is not one - the fault trim_rdt once made by cutting
  room 2031's acid rounds' TIM, which left the next model in the room
  (Barry) drawn from the wrong texture bank;
- a camera whose mask tables lie past the end;
- an enemy the room's initialisation script sets in an Arrange game whose
  model file is on neither the PC's Enemy folder nor ARRANGE/ENEMY.
  Characters (ids 0x20 and up) are read from em10xx in both games.

Prints nothing but the totals when all is well.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import arrange
import arrange_sounds


def rooms(game, arrange_dir):
    """(stage, name, room file) for each Arrange room, rebuilt."""
    for stage in '1234567':
        folder = os.path.join(arrange_dir, 'STAGE' + stage)
        if not os.path.isdir(folder):
            continue
        for f in sorted(os.listdir(folder)):
            if not f.upper().startswith('ROOM'):
                continue
            data = open(os.path.join(folder, f), 'rb').read()
            if data[:4] == b'RDP1':
                base_name = os.path.basename(data[16:48].rstrip(b'\0').decode())
                base = open(arrange.find_pc(game, 'STAGE' + stage, base_name), 'rb').read()
                rdt = arrange.apply_patch(data, base)
                if arrange.fnv(rdt) != struct.unpack_from('<I', data, 8)[0]:
                    yield stage, f, None
                    continue
            else:
                rdt = data
            yield stage, f, rdt


def faults(rdt):
    n = len(rdt)
    out = []
    for at in range(0x48, 0x8C, 4):
        p = struct.unpack_from('<I', rdt, at)[0]
        if p >= n:
            out.append('header +%X points at %X' % (at, p))
    for kind, table_at, count in (('object', 0x50, rdt[2]), ('item', 0x54, rdt[3])):
        table = struct.unpack_from('<I', rdt, table_at)[0]
        for i in range(count):
            tmd, tim = struct.unpack_from('<2I', rdt, table + i * 8)
            if tmd >= n or tim >= n:
                out.append('%s model %d: TMD %X, TIM %X, file %X' % (kind, i, tmd, tim, n))
                continue
            if tim and struct.unpack_from('<I', rdt, tim)[0] != 0x10:
                out.append('%s model %d: no TIM at %X' % (kind, i, tim))
            if tmd and struct.unpack_from('<I', rdt, tmd)[0] != 0x41:
                out.append('%s model %d: no TMD at %X' % (kind, i, tmd))
    for c in range(rdt[1]):
        masks, picture = struct.unpack_from('<2I', rdt, 0x94 + c * 0x2C)
        if masks >= n or picture >= n:
            out.append('camera %d: masks %X, picture %X' % (c, masks, picture))
    return out


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    game, overrides = sys.argv[1:]
    arrange_dir = os.path.join(overrides, 'ARRANGE')
    enemy_pc = {f.lower() for f in os.listdir(os.path.join(game, 'Enemy'))}
    enemy_dc = {f.lower() for f in os.listdir(os.path.join(arrange_dir, 'ENEMY'))}
    own = os.path.join(overrides, 'Enemy')
    enemy_own = {f.lower() for f in os.listdir(own)} if os.path.isdir(own) else set()
    count = bad = 0
    for stage, name, rdt in rooms(game, arrange_dir):
        count += 1
        if rdt is None:
            print('STAGE%s/%s: rebuilt file does not match its hash' % (stage, name))
            bad += 1
            continue
        found = faults(rdt)
        # A Chris file (ROOMsrr0) serves Jill too where FILES.TXT sends her to it.
        players = '1' if name[7] == '1' else '01'
        for kind, _ in sorted(arrange_sounds.enemies(rdt, True)):
            for p in ('0' if kind >= 0x20 else players):
                model = 'em1%s%02x.emd' % (p, kind)
                if model in enemy_pc or model in enemy_own:
                    continue
                if 0x16 <= kind < 0x20 and 'dc1%s%02x.emd' % (p, kind) in enemy_dc:
                    continue
                found.append('enemy %02X: no %s' % (kind, model))
        if found:
            bad += 1
            print('STAGE%s/%s: %s' % (stage, name, '; '.join(found)))
    print('%d room files checked, %d with faults' % (count, bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
