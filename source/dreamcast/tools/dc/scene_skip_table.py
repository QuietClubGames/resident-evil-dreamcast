"""Turn scene recordings into src/game/SceneSkipData.inc.

    scene_skip_table.py OUT.inc SPEC...

SPEC is one part of a scene, played once in the emulator:

    arrange:root:FILE:FROM:TO[:ANSWERED:ANSWER]

FILE is a recording, one line per moment. FROM and TO are frames in it: where
the part starts (control going, or the question before it being answered) and
where it ends. If the line at TO is a question (ASK), the part stops there; if
it is the door out (ROOMxxxx) or control coming back, the part ends the scene.
ANSWERED and ANSWER: this part follows that many questions, the last answered
ANSWER (0 yes, 1 no).

Only what a scene decides is kept: the character, flags, item slots and room
music state of g_BioCard. Timers, random numbers, the room and camera (the door
sets those), and everything the room code rebuilds are left out.
SKIP_ENDS, if set, names a JSON file of "FILE:TO" -> {ent, main}: when that
part's scene gave control back, played through, the enemies (the recorder's
ent= field: slot:the Entity's 0x18C bytes[:its body parts' flags], comma
separated), g_main_state_flags, the save block at the scene's start and end
(start, end: a second play-through for the script check below) and the
room's objects (obj: o|i index : localMatrix and position bytes). The skip
puts them back.
"""
import json
import os
import re
import sys

# Scenes that go one of two ways on a story flag: (room file, root): flags tested,
# as (bank, selector), and optionally only when an earlier one in the list is
# (index, 0 clear or 1 set). Each recording of the scene is that way's entry.
BANKS = {0: 0x2a0, 1: 0x234, 7: 0x27c}
BRANCHES = {
    ('ROOM1000', 49): [(1, 0x22)],
    ('ROOM20E0', 0): [(1, 0x24), (1, 0x63, 0, 0), (1, 0x22, 0, 1)],
    ('ROOM20E1', 0): [(1, 0x07)],
    ('ROOM30A1', 0): [(1, 0x58)],
    ('ROOM50C0', 0): [(1, 0x6d)],
    ('ROOM50C1', 0): [(1, 0x25)],
    ('ROOM5120', 0): [(0, 0x65)],
    ('ROOM5121', 0): [(0, 0x65)],
    ('ROOM5140', 0): [(1, 0xc0)],
    ('ROOM5141', 0): [(1, 0x5b)],
}

# Scenes that take an item from the bag: which one. Where it sits is the player's
# business, so the recording's bag is left out and the skip looks for the item.
TAKES = {('ROOM10F0', 1): 0x23, ('ROOM10F0', 2): 0x23, ('ROOM60F0', 1): 0x23, ('ROOM60F0', 2): 0x23,
         ('ROOM10F1', 0): 0x23, ('ROOM60F1', 0): 0x23}
BAG = (0x324, 0x33c)

# Changes the recordings cannot show because the flag was on already, and no
# play-through confirms: (room file, root): [(offset, set, clear)], each with
# the script that makes it.
FORCE = {}
for _room in ('ROOM2050', 'ROOM2051', 'ROOM7050', 'ROOM7051'):
    for _root in (1, 6):    # script 1 sets ScenarioFlags 0x3A, no condition (room sprite, camera 2)
        FORCE[(_room, _root)] = [(0x2a4, 0x20, 0)]
# 11A, second visit: Chris picks the radio up off the floor. Script 1 clears its
# room-items flag (bank 7 0x3B) and the pick-up raises SCENARIO_FLAG_HAS_RADIO
# (room_event_take_item); both come after Start, so a skip must make them.
FORCE[('ROOM61A0', 1)] = [(0x2ac, 0x01, 0), (0x280, 0, 0x10)]

# Recordings that end too early: where the scene really leaves the player
# (x, y, z, yaw, camera), from a play-through. Arrange 11A's part stops when
# control comes back after the door in, before the radio scene plays.
DOOR_AT = {'chris_arrange_ROOM61A0_1.txt': (4109, 0, 9486, 435, 1)}

KEEP = [(0x209, 0x20a), (0x234, 0x254), (0x254, 0x25c), (0x25c, 0x27c), (0x27c, 0x29c), (0x29c, 0x2a0),
        (0x2a0, 0x2b0), (0x2b0, 0x2c4), (0x2c4, 0x33c), (0x33c, 0x41c)]


WHY = {}      # (file, frame): the recorder's why line after a card line


def read(path):
    lines = {}
    for line in open(path):
        if ' card=' in line:
            lines[int(line.split()[0])] = line
        elif ' why ' in line and int(line.split()[0]) in lines:
            WHY[(path, int(line.split()[0]))] = line
    return lines


def main_flags(path, at):
    """Bit 0 the cinema bars (MSF_INTENSITY_RAMP), bit 1 the held camera
    (MSF_CAMERA_LOCK) as the part left them; from the recorder's why line,
    which older recordings lack (then neither)."""
    why = re.search(r'main=([0-9a-f]+)', WHY.get((path, at), ''))
    if why is None:
        return 0
    main = int(why.group(1), 16)
    return (1 if main & 0x00010000 else 0) | (2 if main & 0x00100000 else 0)


def field(line, name):
    return re.search(r'\b%s=(\S+)' % name, line).group(1)


def card(line):
    return bytes.fromhex(field(line, 'card'))


def stop_door(lines, a, b, first, last):
    """A question in another room than the scene starts in (20E's Richard, asked
    in 20D): the door the scene goes through, made from where it brings the
    player into that room. All zero when the question is in the same room."""
    door = bytearray(0x18)
    c0, c1 = card(first), card(last)
    if c0[:2] == c1[:2]:
        return door
    arrive = next((lines[f] for f in sorted(lines) if a < f <= b and card(lines[f])[:2] == c1[:2] and ' ON ' in lines[f]), last)
    ca = card(arrive)
    door[0x0B] = ca[2] & 0x3f
    door[0x0D] = ca[1] | ((ca[0] + 1) << 5 if ca[0] != c0[0] else 0)
    for at, k in ((0x0E, 'x'), (0x10, 'y'), (0x12, 'z')):
        door[at:at + 2] = (int(field(arrive, k)) & 0xffff).to_bytes(2, 'little')
    door[0x14:0x16] = (int(field(arrive, 'yaw')) & 0xffff).to_bytes(2, 'little')
    door[0x16] = 0xff
    return door


def stop_data(n, line, door=None):
    """The stop at a question, from the recorder's ASK line."""
    # who is in each enemy slot then, and whether in play: the skip checks the
    # same people are there before it hands them the scene's scripts
    ids = [int(x.split(':')[1], 16) if int(x.split(':')[0], 16) & 1 else 0 for x in field(line, 'en').split(',')]
    slots = []
    for text in field(line, 'slots').split(';'):
        v = [int(x) for x in text.split(',')]
        # active state depth kind index script r0-3 c0-3 n0-3, then the enemy's id
        v.append(ids[v[4]] if v[0] and v[3] == 1 and v[4] < len(ids) else 0)
        slots.append('{ %d, %d, %d, %d, %d, %d, { %d, %d, %d, %d }, { %d, %d, %d, %d }, { %d, %d, %d, %d }, 0x%x }' % tuple(v))
    actors = []
    for t in field(line, 'actors').split(';'):
        if t:
            index = int(t.split(',')[0], 0)
            actors.append('{ %s, 0x%x }' % (t.replace(',', ', '), ids[index] if index != 0xff and index < len(ids) else 0))
    ask = [int(x) for x in field(line, 'ask').split(',')]     # camera cut message pause flags
    if ask[2] == 0xffff:
        ask[4] = 0xfeff             # the item screen's stop: a scene's flags, so its scripts run
    head = 'static const SkipActor s_actors%d[] = { %s };\n' % (n, ', '.join(actors))
    ask = (ask + [0])[:6]           # older recordings have no sixth: not an item stop
    door = door or bytearray(0x18)
    head += 'static const SkipStop s_stop%d = { { %s }, %d, %d, %d, %d, %d, %d, s_actors%d, %d, { %s } };' % (
        n, ', '.join(slots), ask[0], ask[1], ask[2], ask[3], ask[4], len(actors), n, ask[5],
        ', '.join('0x%x' % x for x in door))
    return head


def tests(path, root, card_at_start):
    """testOffset, testMask, testValue of a row: how its scene's flags stood."""
    room = re.search(r'(ROOM\w{4})', path).group(1)
    got = []
    for flag in BRANCHES.get((room, int(root)), []):
        bank, sel = flag[:2]
        raw = sel & 0x1f
        offset = BANKS[bank] + ((sel & 0xe0) >> 3) + (3 - (raw >> 3))
        mask = 0x80 >> (raw & 7)
        value = card_at_start[offset - 0x200] & mask
        if len(flag) > 2 and (got[flag[2]][2] != 0) != (flag[3] != 0):
            offset, mask, value = 0, 0, 0
        got.append((offset, mask, value))
    got = (got + [(0, 0, 0)] * 3)[:3]
    return '{ %s }, { %s }, { %s }' % tuple(', '.join('0x%x' % g[i] for g in got) for i in range(3))


# Story flags (banks 0 and 1) by the scene's own scripts. A recording also
# catches what else happened while it ran, and misses what was set already;
# SKIP_RDT (the PC game's folder) and SKIP_ARRANGE_RDT (the Arrange rooms)
# let the scripts say which way a flag goes, and drop what no script and no
# second play-through made. Only for a scene in one part: a question's
# branches set different things.
STORY = {0: 0x2a0, 1: 0x234}
STORY_SIZE = {0: 0x10, 1: 0x20}
EVT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'evt_disasm.py')


def room_file(path, arrange):
    room = re.search(r'(ROOM\w{4})', path).group(1)
    stage = 'Stage%s' % room[4]
    if arrange == '1' and os.environ.get('SKIP_ARRANGE_RDT'):
        f = os.path.join(os.environ['SKIP_ARRANGE_RDT'], stage.upper(), room + '.RDT')
        if os.path.exists(f):
            return f
    return os.path.join(os.environ['SKIP_RDT'], stage, room + '.RDT') if os.environ.get('SKIP_RDT') else None


def script_flags(rdt, root):
    """{(card offset, mask): {'set', 'clear', 'flip', 'if'}} over the root
    script and every script it starts; 'if' when one is inside a condition."""
    import subprocess
    ops, seen, todo = {}, set(), [root]
    while todo:
        n = todo.pop()
        if n in seen:
            continue
        seen.add(n)
        text = subprocess.run([sys.executable, EVT, rdt, '-s', str(n)], capture_output=True, text=True).stdout
        todo += [int(m, 16) for m in re.findall(r'event_create\s+slot 0x[0-9a-f]+ <- script 0x([0-9a-f]+)', text)]
        todo += [int(m, 16) for m in re.findall(r'scd_event_create\[[0-9A-F]{2} [0-9A-F]{2} ([0-9A-F]{2})\]', text)]
        for line in text.splitlines():
            depth = 0
            for cmd in re.findall(r'(\w+) ?\[([0-9A-F ]*)\]', line):
                name, args = cmd[0], cmd[1].split()
                if name == 'if':
                    depth += 1
                elif name == 'end_if':
                    depth -= 1
                elif name == 'bit_op' and len(args) == 3 and int(args[0], 16) in STORY:
                    bank, sel = int(args[0], 16), int(args[1], 16)
                    raw = sel & 0x1f
                    key = (STORY[bank] + ((sel & 0xe0) >> 3) + (3 - (raw >> 3)), 0x80 >> (raw & 7))
                    got = ops.setdefault(key, set())
                    got.add({'00': 'set', '01': 'clear'}.get(args[2], 'flip'))
                    if depth > 0:
                        got.add('if')
    return ops


def story_fix(changes, ops, name, played):
    """changes as the scripts have them: (offset, set, clear) list. played:
    the scene played through again (SKIP_ENDS start and end blocks), or None;
    a change no script makes is dropped only if that run did not make it either
    (the room's own code sets story flags during a scene too)."""
    out = {o: [s, c] for o, s, c in changes}
    notes = []
    for o in list(out):
        if not any(STORY[b] <= o < STORY[b] + STORY_SIZE[b] for b in STORY):
            continue
        for bit in [1 << k for k in range(8)]:
            s, c = out[o][0] & bit, out[o][1] & bit
            if not (s or c):
                continue
            got = ops.get((o, bit), set())
            if not got:
                if played is None:
                    continue
                a, z = played[0][o - 0x200] & bit, played[1][o - 0x200] & bit
                if (s and z and not a) or (c and a and not z):
                    continue            # it did: something besides the scene's scripts
                notes.append('drop %x:%02x' % (o, bit))
                out[o][0] &= ~bit; out[o][1] &= ~bit
            elif got <= {'set', 'if'} and c and 'if' not in got:
                notes.append('set %x:%02x' % (o, bit))
                out[o][0] |= bit; out[o][1] &= ~bit
            elif got <= {'clear', 'if'} and s and 'if' not in got:
                notes.append('clear %x:%02x' % (o, bit))
                out[o][1] |= bit; out[o][0] &= ~bit
    # A set the recording missed (it was set already) is added only when the
    # play-through ends with it set as well: the scripts' flow - branches and
    # loops in the event scripts themselves - is more than this reads, and
    # adding on the scripts' word alone gave scenes flags their play-throughs
    # never had. The skip's reload needs it: coming into the room can clear
    # what the scene then sets (410).
    if played is not None:
        for (o, bit), got in ops.items():
            if got == {'set'} and not (out.get(o, [0, 0])[0] & bit) and played[1][o - 0x200] & bit:
                notes.append('add %x:%02x' % (o, bit))
                out.setdefault(o, [0, 0])[0] |= bit
                out[o][1] &= ~bit
    if notes:
        print('scripts for %s: %s' % (name, ', '.join(notes)))
    return sorted((o, s, c) for o, (s, c) in out.items() if s or c)


# The Entity bytes kept (SKIP_ENEMY_KEEP in SceneSkip.cpp): no pointers.
ENEMY_KEEP = [(0x00, 0x04), (0x20, 0x20), (0x6C, 0x24), (0xBC, 0x30), (0x163, 0x01), (0x166, 0x26)]


def enemy_data(n, ent):
    """s_enemiesN from an ent= field, or None."""
    rows = []
    for item in ent.split(','):
        if ':' not in item:
            continue
        slot, raw = item.split(':')[:2]         # (then the body parts' flags)
        b = bytes.fromhex(raw)
        if not b[0] & 1:
            # not in play at the end: in the recorded run maybe one killed or
            # never met, which in another game may be standing there alive
            continue
        kept = b''.join(b[at:at + length] for at, length in ENEMY_KEEP)
        rows.append('{ %d, 0x%x, { %s } }' % (int(slot), b[1], ', '.join('0x%x' % x for x in kept)))
    if not rows:
        return None, 0
    return 'static const SkipEnemy s_enemies%d[] = { %s };' % (n, ', '.join(rows)), len(rows)


def object_data(n, obj, obj_start):
    """s_objectsN: the objects the scene moves (obj= at its end, o|i index :
    44 bytes hex, where obj_start, at its start, differs), or None."""
    def real(raw):
        # a rotation matrix (nine shorts within one unit, 4096) and a place
        # inside a room: the table's slots past the room's own count hold junk
        b = bytes.fromhex(raw)
        rot = [int.from_bytes(b[k:k + 2], 'little', signed=True) for k in range(0, 18, 2)]
        place = [int.from_bytes(b[k:k + 4], 'little', signed=True) for k in (20, 24, 28)]
        return all(abs(r) <= 4096 for r in rot) and all(abs(p) < 0x10000 for p in place)

    def parse(text):
        return {item.split(':')[0]: item.split(':')[1] for item in (text or '').split(',')
                if ':' in item and len(item.split(':')[1]) == 88 and real(item.split(':')[1])}
    end, start = parse(obj), parse(obj_start)
    rows = ['{ %d, %d, { %s } }' % (0 if key[0] == 'o' else 1, int(key[1:]),
                                   ', '.join('0x%x' % x for x in bytes.fromhex(raw)))
            for key, raw in end.items() if key in start and start[key] != raw]
    if not rows:
        return None, 0
    return 'static const SkipObject s_objects%d[] = { %s };' % (n, ', '.join(rows)), len(rows)


def door_note(landed, last):
    return 'room %02x%02x camera %d at %s,%s,%s yaw %s' % (landed[0], landed[1], landed[2] & 0x3f, field(last, 'x'),
                                                        field(last, 'y'), field(last, 'z'), field(last, 'yaw'))


def main():
    out, specs = sys.argv[1], sys.argv[2:]
    ends = json.load(open(os.environ['SKIP_ENDS'])) if os.environ.get('SKIP_ENDS') else {}
    # scenes in more than one part (a question, an item screen between)
    parted = {(s.split(':')[0], re.search(r'(ROOM\w{4})', s).group(1), s.split(':')[1])
              for s in specs if s.split(':')[5:6] not in ([], ['0'])}
    rows, data = [], []
    for n, spec in enumerate(specs):
        arrange, root, path, a, b, *asked = spec.split(':')
        answered, answer = (asked + ['0', '0'])[:2]
        lines = read(path)
        first, last = lines[int(a)], lines[int(b)]
        before, after = card(first), card(last)
        at_question = ' ASK ' in last
        if at_question and [int(x) for x in field(last, 'ask').split(',')][2:6:3] == [0xffff, 0]:
            at_question = False     # the status screen, no script opening it: the scene is over
        if ' ROOM' in last:
            # leaving a room writes its enemies' flags: take them from the arrival
            frames = sorted(f for f in lines if f > int(b) and ' ON ' in lines[f])
            landed = card(lines[frames[0]])
            after = after[:0x5c] + landed[0x5c:0x7c] + after[0x7c:]
        if at_question and card(first)[:2] != card(last)[:2]:
            # the question is in the next room, whose own scene asks it once the
            # player is through the door: only what came before the door
            after = card(next((lines[f] for f in sorted(lines) if int(a) < f <= int(b) and
                               card(lines[f])[:2] == card(last)[:2]), last))
        changes = []
        takes = TAKES.get((re.search(r'(ROOM\w{4})', path).group(1), int(root)), 0)
        for lo, hi in KEEP:
            for o in range(lo, hi):
                x, y = before[o - 0x200], after[o - 0x200]
                # never the bag: a recording's slots are its own run's, and a
                # mask written over another game's bag garbles its items. A
                # scene's gifts come through its item screen (stops), its
                # takings through TAKES; what else a long recording shows there
                # is the run picking things up (6010) or using them (5141).
                if x != y and not BAG[0] <= o < BAG[1]:
                    changes.append((o, y & ~x & 0xff, x & ~y & 0xff))
        rdt = room_file(path, arrange)
        if rdt and os.path.exists(rdt) and not at_question and \
                (arrange, re.search(r'(ROOM\w{4})', path).group(1), root) not in parted:
            again = ends.get('%s:%s' % (path, b), {})
            played = (bytes.fromhex(again['start']), bytes.fromhex(again['end'])) if again.get('start') else None
            changes = story_fix(changes, script_flags(rdt, int(root)), '%s %s' % (path, root), played)
        forced = FORCE.get((re.search(r'(ROOM\w{4})', path).group(1), int(root)), [])
        if forced and not at_question:
            have = {c[0]: [c[1], c[2]] for c in changes}
            for o, s, c in forced:
                v = have.setdefault(o, [0, 0])
                v[0] = (v[0] | s) & ~c
                v[1] = (v[1] | c) & ~s
            changes = sorted((o, s, c) for o, (s, c) in have.items() if s or c)
        stage, room = before[0], before[1]
        door = bytearray(0x18)
        same_place = all(field(first, k) == field(last, k) for k in ('x', 'z', 'yaw'))
        stay = int(same_place and ' ROOM' not in last and not at_question and after[:2] == before[:2] and answered == '0')
        made = not at_question
        if ' ROOM' in last:
            door = bytearray(bytes.fromhex(field(last, 'door')))
            # a script's room change goes through no door record: the field holds
            # whatever was there, so the door is made to where the player arrived
            to = (int(field(last, 'x')) & 0xffff, int(field(last, 'z')) & 0xffff)
            made = (door[0x0D] & 0x1f != landed[1] or
                    (int.from_bytes(door[0x0E:0x10], 'little'), int.from_bytes(door[0x12:0x14], 'little')) != to)
            if made:
                door = bytearray(0x18)
                after = landed[:3] + after[3:]
                print('made a door for %s: %s' % (path, door_note(landed, last)))
        if made:
            # a scene ending where control comes back: a door to there, where it left the player
            door[0x0B] = after[2] & 0x3f
            door[0x0D] = after[1] | ((after[0] + 1) << 5 if after[0] != before[0] else 0)
            door[0x0E:0x10] = (int(field(last, 'x')) & 0xffff).to_bytes(2, 'little')
            door[0x10:0x12] = (int(field(last, 'y')) & 0xffff).to_bytes(2, 'little')
            door[0x12:0x14] = (int(field(last, 'z')) & 0xffff).to_bytes(2, 'little')
            door[0x14:0x16] = int(field(last, 'yaw')).to_bytes(2, 'little')
            door[0x16] = 0xff
        fix = DOOR_AT.get(os.path.basename(path))
        if fix and not at_question:
            door[0x0B] = (door[0x0B] & 0xc0) | fix[4]
            for at, v in ((0x0E, fix[0]), (0x10, fix[1]), (0x12, fix[2]), (0x14, fix[3])):
                door[at:at + 2] = (v & 0xffff).to_bytes(2, 'little')
            stay = 0
        data.append('static const SkipChange s_changes%d[] = { %s };' % (
            n, ', '.join('{ 0x%x, 0x%x, 0x%x }' % c for c in changes) or '{ 0, 0, 0 }'))
        if at_question:
            data.append(stop_data(n, last, stop_door(lines, int(a), int(b), first, last)))
        end = ends.get('%s:%s' % (path, b), {})
        enemies, enemy_count = (None, 0) if at_question else enemy_data(n, end.get('ent', ''))
        flags = main_flags(path, int(b))
        if end.get('main') is not None:     # played through: the flags as it gave control back
            flags = (1 if end['main'] & 0x00010000 else 0) | (2 if end['main'] & 0x00100000 else 0)
        if enemies:
            data.append(enemies)
        objects, object_count = (None, 0) if at_question else object_data(n, end.get('obj'), end.get('obj_start'))
        if objects:
            data.append(objects)
        rows.append('    { %s, 0x%x, 0x%x, %s, %s, %s, %s, { %s }, %d, s_changes%d, %s, %d, %s, 0x%x, %d, %s, %d, %d, %s },' % (
            arrange, stage, room, before[9], root, answered, answer, ', '.join('0x%x' % x for x in door),
            len(changes), n, '&s_stop%d' % n if at_question else 'NULL', stay, tests(path, root, before), takes,
            enemy_count, 's_enemies%d' % n if enemies else 'NULL', 0 if at_question else flags,
            object_count, 's_objects%d' % n if objects else 'NULL'))
    with open(out, 'w', newline='\n') as f:
        f.write('// Made by dreamcast/tools/dc/scene_skip_table.py from emulator recordings.\n')
        f.write('#define SKIP_SCENE_COUNT %d\n' % len(rows))
        f.write('\n'.join(data) + '\n')
        f.write('static const SkipScene s_skipScenes[SKIP_SCENE_COUNT] = {\n' + '\n'.join(rows) + '\n};\n')
    print('%d scenes' % len(rows))


if __name__ == '__main__':
    main()
