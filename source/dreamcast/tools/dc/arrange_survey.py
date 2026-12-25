"""What Arrange mode's rooms ask of the game that the PC's rooms never do.

    arrange_survey.py GAME_USA_DIR ARRANGE_DIR

GAME_USA_DIR is the game's USA folder; ARRANGE_DIR is overrides/USA/ARRANGE
(arrange.py's output). Every room script of every PC room is walked - the
initialisation and per-frame SCD (RDT +0x60, +0x64) and the event scripts
(+0x68) - and what each command asks for is collected: the command itself,
and for the commands that name something the program supplies (an enemy
type, a room action handler, a film, a sound, an effect, a model, a
behaviour or animation for an event) that name too. The same is collected
for each Arrange room, and anything the PC rooms never use is listed under
the room: those are what the Director's Cut's program has and the PC's
may not.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools'))
import evt_disasm
from mine_room_scd import CMDS

# SCD commands whose arguments name something the game supplies:
# opcode -> [(argument byte, what it names)]  (byte 0 = first after the opcode)
NAMED = {
    0x0D: [(9, 'room action handler')],
    0x15: [(0, 'bgm')],
    0x17: [(0, 'sound')],
    0x1B: [(0, 'enemy type'), (1, 'enemy behaviour')],
    0x1E: [(0, 'voice')],
    0x1F: [(0, 'object model')],
    0x24: [(0, 'room action')],
    0x29: [(0, 'film')],
    0x2A: [(0, 'effect')],
    0x33: [(0, 'player property')],
    0x3D: [(0, 'bullet effect')],
    0x4F: [(0, 'costume variant')],
}


def scd_commands(body):
    """(opcode, argument bytes) for each command of an SCD stream; stops at
    an opcode the PC does not have (reported as (op, None))."""
    off = 0
    while off < len(body):
        op = body[off]
        if op not in CMDS or CMDS[op][1] is None:
            yield op, None
            return
        width = CMDS[op][1]
        yield op, body[off + 1:off + 1 + width]
        if op == 0x00 and width == 0:
            off += 1
            continue
        off += 1 + width


def section_end(data, rel):
    limit = len(data)
    for h in range(0x08, 0x94, 4):
        q = struct.unpack_from('<I', data, h)[0]
        if rel < q < limit:
            limit = q
    return limit


def scd_blocks(data, ptr):
    """The blocks of an SCD section: [u16 size][commands], ended by size 0."""
    rel = struct.unpack_from('<I', data, ptr)[0]
    if rel == 0 or rel >= len(data):
        return
    limit = section_end(data, rel)
    off = rel
    while off + 2 <= limit:
        size = struct.unpack_from('<H', data, off)[0]
        if size == 0 or off + size > limit:
            return
        yield data[off + 2:off + size]
        off += size


def features(data):
    """{feature: where} for one room file."""
    out = {}
    if len(data) < 0x94:
        return out

    def add_scd(op, args, where):
        if args is None:
            out.setdefault(('unknown SCD command', op), where)
            return
        out.setdefault(('SCD command', op), where)
        for at, what in NAMED.get(op, []):
            if at < len(args):
                out.setdefault((what, args[at]), where)

    for ptr, label in ((0x60, 'init'), (0x64, 'main')):
        for block in scd_blocks(data, ptr):
            for op, args in scd_commands(block):
                add_scd(op, args, label)
    # Event scripts
    table = struct.unpack_from('<I', data, evt_disasm.EVT_TABLE_OFF)[0]
    if 0 < table < len(data):
        offs = []
        p = table
        while p + 4 <= len(data):
            v = struct.unpack_from('<I', data, p)[0]
            if v == 0 or len(offs) > 64:
                break
            offs.append(v)
            p += 4
        for i, rel in enumerate(offs):
            start = table + rel
            end = table + (offs[i + 1] if i + 1 < len(offs) else rel + 0x400)
            for r, state, name, raw, note in evt_disasm.walk(data, table, start, min(end + 0x200, len(data))):
                where = 'event %d' % i
                if name.startswith('???'):
                    out.setdefault(('unknown event op', state, raw[:2]), where)
                    continue
                if raw == '...':
                    continue
                b = bytes.fromhex(raw.replace(' ', '')) if raw else b''
                if not b:
                    continue
                out.setdefault(('event op', state, b[0]), where)
                if state == 0 and b[0] == 0x06 and len(b) > 4:
                    for op, args in scd_commands(b[4:]):
                        add_scd(op, args, where)
                elif state == 0 and b[0] == 0x07 and len(b) > 2:
                    for op, args in scd_commands(b[2:]):
                        add_scd(op, args, where)
                        break
                elif state == 1 and b[0] == 0x84 and len(b) > 1:
                    out.setdefault(('event animation', b[1]), where)
                elif state == 1 and b[0] == 0x85 and len(b) > 2:
                    out.setdefault(('event behaviour', b[1]), where)
                    out.setdefault(('event animation', b[2]), where)
                elif state == 3 and len(b) > 1:
                    out.setdefault(('event action behaviour', b[1]), where)
    return out


def room_files(folder):
    for root, dirs, files in os.walk(folder):
        for f in sorted(files):
            if f.upper().startswith('ROOM') and f.upper().endswith('.RDT'):
                yield os.path.join(root, f)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    game, arrange = sys.argv[1:]
    known = set()
    for path in room_files(game):
        known |= set(features(open(path, 'rb').read()))
    print('%d things the PC rooms use' % len(known))
    totals = {}
    # The Arrange folder keeps most rooms as their differences from the PC's
    # (ROOMxxxx.RDP): rebuild them the way the game does (check_arrange).
    import check_arrange
    for stage, name, data in check_arrange.rooms(game, arrange):
        if data is None:
            continue
        new = {k: v for k, v in features(data).items() if k not in known}
        name = name.upper()
        if not new:
            print('%s: nothing new' % name)
            continue
        print('%s:' % name)
        for k, where in sorted(new.items(), key=lambda kv: str(kv[0])):
            print('    %-60s (%s)' % (' '.join(str(x) if not isinstance(x, int) else '%#04x' % x for x in k), where))
            totals[k] = totals.get(k, 0) + 1
    print('\nAcross all Arrange rooms:')
    for k, n in sorted(totals.items(), key=lambda kv: -kv[1]):
        print('    %-60s %d rooms' % (' '.join(str(x) if not isinstance(x, int) else '%#04x' % x for x in k), n))


if __name__ == '__main__':
    main()
