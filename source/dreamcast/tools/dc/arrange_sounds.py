"""The enemy sounds Arrange mode's rooms need that the PC's rooms do not load.

    arrange_sounds.py GAME_USA_DIR ARRANGE_DIR        (prints what it finds)

arrange.py calls sound_lines() and writes ARRANGE/SOUNDS.TXT from it.

The PC loads a room's enemy sounds by name from a table indexed by room
(g_RoomSoundNameTable, src/game/SoundTables.cpp): 48 slots, and an enemy
plays the ten from slot group*10, its group being the last byte of its
enemy_set record. The Director's Cut keeps its sounds in each room file
instead, so an Arrange room that holds a different enemy from the PC room it
replaces - Forest's zombie on the terrace, where the PC has crows - would
play the PC room's sounds for it. For each such enemy this finds a PC room
where that kind of enemy plays and lends its ten names to the Arrange room.

The enemies are those an Arrange game sets: an Arrange room script chooses
between two sets with the Director's Cut's Arrange bit (bank 5, selector
0x2E, MSF2_ARRANGE), always set in an Arrange game, and only the side it
picks is counted. Other conditions count both sides.

SOUNDS.TXT: one line per slot, "INDEX PLAYER SLOT NAME" - INDEX the table's
(stage from 0) * 29 + room, PLAYER the room file's last digit, NAME the
sound file without ".wav".
"""
import collections
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', '..', 'tools'))
from mine_room_scd import CMDS

SOUND_TABLE = os.path.join(HERE, '..', '..', '..', 'src', 'game', 'SoundTables.cpp')
ARRANGE_SELECTOR = 0x2E
# Enemy kinds that sound alike: the white and green coat zombies, and Forest
# (an Arrange-only id) is a zombie; the web spinner, which no PC room sets,
# has the spider boss's sounds (kuasi_*, sp_*).
SOUNDS_LIKE = {0x01: 0x00, 0x11: 0x00, 0x16: 0x00, 0x03: 0x04}
# Room sounds an Arrange room's own scripts play (sfx_3d_play) where its PC
# room's row has nothing: {table index: {slot: name}}. Found by matching each
# Director's Cut room's PlayStation samples (its sound bank, header +0x8C/
# +0x90) against the PC's sound files: room 101's three dogs crash in through
# the windows with slot 23 (as room 108's do on PC), room 718's crows with
# slot 24, and both rooms' banks hold glass.wav's sample (0.97, 0.95). Room
# 30F's slots 31 and 32 are silent on PC as well (its own script plays them):
# left as they are.
SCRIPT_SOUNDS = {1: {23: 'glass'}, 198: {24: 'glass'}}


def sound_table():
    """{index: [48 names or None]} from SoundTables.cpp."""
    text = open(SOUND_TABLE).read()
    rows = {}
    for m in re.finditer(r'/\*\s*(\d+)\s+stage \d+ room\s+\d+ \*/ \{(.*?)\}', text, re.S):
        names = [None if t == 'NULL' else t.strip('"') for t in re.findall(r'NULL|"[^"]*"', m.group(2))]
        rows[int(m.group(1))] = (names + [None] * 48)[:48]
    return rows


def commands(body):
    """(offset, opcode, argument bytes) for an SCD block's commands."""
    off = 0
    while off < len(body):
        op = body[off]
        if op not in CMDS or CMDS[op][1] is None:
            return
        width = CMDS[op][1]
        yield off, op, body[off + 1:off + 1 + width]
        off += 1 + width


def init_blocks(data):
    if len(data) < 0x94:
        return
    rel = struct.unpack_from('<I', data, 0x60)[0]
    if rel == 0 or rel >= len(data):
        return
    limit = len(data)
    for h in range(0x08, 0x94, 4):
        q = struct.unpack_from('<I', data, h)[0]
        if rel < q < limit:
            limit = q
    off = rel
    while off + 2 <= limit:
        size = struct.unpack_from('<H', data, off)[0]
        if size == 0 or off + size > limit:
            return
        yield data[off + 2:off + size]
        off += size


def enemies(data, arrange):
    """{(type, group)} the room's initialisation script sets. With `arrange`,
    a branch the Arrange bit rules out is skipped."""
    out = set()
    for body in init_blocks(data):
        cmds = list(commands(body))
        skip = []                       # [start, end) offsets an Arrange game never runs
        for k, (off, op, args) in enumerate(cmds):
            if op != 0x01 or not args:
                continue
            end = off + args[0]
            # the conditions run from here to the first command that is not a test
            verdict = None
            for off2, op2, args2 in cmds[k + 1:]:
                if op2 not in (0x04, 0x06, 0x07, 0x08, 0x10, 0x11) or off2 >= end:
                    break
                if op2 == 0x04 and len(args2) >= 3 and args2[0] == 5 and args2[1] == ARRANGE_SELECTOR:
                    # true when the bit equals !args2[2]... cmd_bit_test is bit ^ value
                    verdict = bool(1 ^ args2[2])     # the bit is set in Arrange
            if verdict is None or not arrange:
                continue
            else_at = next((o for o, p, a in cmds if o == end and p == 0x02), None)
            if verdict is False:
                skip.append((off, end))
            elif else_at is not None:
                else_args = next(a for o, p, a in cmds if o == else_at)
                skip.append((else_at, else_at + else_args[0]))
        for off, op, args in cmds:
            if op == 0x1B and len(args) > 0x14 and not any(s <= off < e for s, e in skip):
                out.add((args[0], args[0x14] & 7))
    return out


def rooms(folder):
    """{(index, player): path} for the room files under a stage tree."""
    out = {}
    for root, dirs, files in os.walk(folder):
        for f in files:
            m = re.match(r'ROOM([1-7])([0-9A-F]{2})([01])\.RDT$', f.upper())
            if m:
                out[((int(m.group(1)) - 1) * 29 + int(m.group(2), 16), int(m.group(3)))] = os.path.join(root, f)
    return out


def families(game, table):
    """{enemy kind: Counter of the sets of ten names it plays on PC}."""
    seen = collections.defaultdict(collections.Counter)
    for (index, player), path in rooms(game).items():
        row = table.get(index)
        if row is None:
            continue
        for kind, group in enemies(open(path, 'rb').read(), arrange=False):
            names = tuple(row[group * 10:group * 10 + 10])
            if any(names):
                seen[SOUNDS_LIKE.get(kind, kind)][names] += 1
    return seen


def sound_lines(game, arrange_dir, notes):
    return room_sound_lines(game, [(index, player, open(path, 'rb').read(), path)
                                   for (index, player), path in sorted(rooms(arrange_dir).items())],
                            notes, arrange=True)


def room_sound_lines(game, room_files, notes, arrange):
    """The SOUNDS.TXT lines for `room_files`, (index, player, room file
    bytes, name) each: the enemy sounds each needs that its row of the PC's
    table does not name."""
    table = sound_table()
    family = families(game, table)
    known = {n for variants in family.values() for names in variants for n in names if n}
    lines = []
    for index, player, data, path in room_files:
        row = table.get(index, [None] * 48)
        wants = {}
        for kind, group in sorted(enemies(data, arrange=arrange)):
            if kind >= 0x14 and kind not in SOUNDS_LIKE:
                continue            # characters and the lab's computer arms: no enemy sounds
            variants = family.get(SOUNDS_LIKE.get(kind, kind))
            if not variants:
                notes.append('%s: no PC room has sounds for enemy %#x' % (os.path.basename(path), kind))
                continue
            have = tuple(row[group * 10:group * 10 + 10])
            if have in variants:
                continue
            names = variants.most_common(1)[0][0]
            if wants.get(group, names) != names:
                notes.append('%s: two kinds of enemy share sound group %d' % (os.path.basename(path), group))
                continue
            wants[group] = names
        for group, names in sorted(wants.items()):
            for i, name in enumerate(names):
                slot = group * 10 + i
                if name is None:
                    continue
                if row[slot] is not None and row[slot] not in known:
                    notes.append('%s: slot %d holds %s, not an enemy sound; kept' % (os.path.basename(path), slot, row[slot]))
                    continue
                lines.append('%d %d %d %s' % (index, player, slot, name))
        if arrange:
            for slot, name in sorted(SCRIPT_SOUNDS.get(index, {}).items()):
                if row[slot] is None:
                    lines.append('%d %d %d %s' % (index, player, slot, name))
    return lines


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    notes = []
    for line in sound_lines(sys.argv[1], sys.argv[2], notes):
        print(line)
    for note in notes:
        print('note:', note)
