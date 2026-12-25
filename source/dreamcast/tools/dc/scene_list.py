"""List every in-game scene in the room files of both modes.

    scene_list.py GAME_USA_DIR OVERRIDES_USA_DIR OUT_DIR

A scene is what the game itself marks as one: an event script that takes the
player's control away (g_message_flags 0x100, bank 6 selector 0x17, cleared)
together with every event script it starts. The room files are the only
source; an Arrange room is rebuilt the way the game does (check_arrange.py),
and a room Arrange has no copy of is the PC's in both modes.

Writes scenes.json (everything) and scenes.txt (to read), and prints totals.
"""
import glob
import hashlib
import json
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', '..', '..', 'tools'))
import evt_disasm
from mine_room_scd import CMDS
from decode_re1 import FONT_8x14
import check_arrange

WIDTHS = {op: width for op, (name, width, note) in CMDS.items()}
NAMES = {op: name for op, (name, width, note) in CMDS.items()}
WIDTHS[0x2d] = 3                    # got_item is cmd_room_action plus a flag: 4 bytes

UNREAD = []                         # steps the walk could not read
STORY_BANKS = {0: 'story', 1: 'story2', 2: 'locks', 3: 'enemies', 7: 'items', 8: 'room'}
CONTROL = (6, 0x17)                 # g_message_flags 0x100
SCENE_FRAMES = 150                  # below this, with no voice, a prompt or a beat


def u32(d, o):
    return struct.unpack_from('<I', d, o)[0]


def scd_commands(d, off, end):
    """(offset, op, body) of one SCD run; stops where it cannot go on."""
    out = []
    while off < end:
        op = d[off]
        width = WIDTHS.get(op)
        if width is None:
            out.append((off, -1, bytes(d[off:off + 4])))
            break
        out.append((off, op, bytes(d[off + 1:off + 1 + width])))
        off += 1 + width
    return out


def event_table(d):
    t = u32(d, 0x68)
    if t == 0 or t + 4 > len(d):
        return t, []
    offs, p = [], t
    while p + 4 <= len(d):
        v = u32(d, p)
        if v == 0:
            break
        offs.append(v)
        p += 4
    return t, offs


def script_ops(d, table, offs, n):
    """What script n does, in order: a list of (name, data)."""
    start = table + offs[n]
    later = [table + o for o in offs if table + o > start]
    end = min(later) if later else min(start + 0x1000, len(d))
    ops = []
    frames = 0
    raw = bytearray()
    for rel, state, name, hexes, note in evt_disasm.walk(d, table, start, end):
        b = bytes.fromhex(hexes) if hexes and all(len(x) == 2 for x in hexes.split()) else b''
        if name != '...':
            raw += b
        if name.startswith('???'):
            ops.append(('unknown', list(b)))
        elif name == 'exec_scd' and len(b) > 2:
            ops.append(('scd', b[2], list(b[3:])))
        elif name == 'run_scd' and len(b) > 4:
            size = struct.unpack_from('<H', b, 2)[0]
            for at, op, body in scd_commands(b, 4, min(2 + size, len(b))):
                ops.append(('scd', op, list(body)))
        elif name == 'event_create':
            ops.append(('create', b[2]))
        elif name == 'event_reinit':
            ops.append(('create', b[1]))
            break                   # the slot goes on as that script; what follows is another's
        elif name == 'push_count':
            frames += struct.unpack_from('<h', b, 2)[0]
    return ops, frames, bytes(raw)


def room_text(d, n):
    """Room message n as plain text, and whether it asks yes or no. Read as
    the message renderer reads it (Rendering.cpp): 04 00 ... 04 is skipped
    timing, the voiced scenes' hidden pacing."""
    base = u32(d, 0x74)
    if base == 0 or base + n * 2 + 2 > len(d):
        return '', False
    p = base + struct.unpack_from('<H', d, base + n * 2)[0]
    text, choice = '', False
    for _ in range(4000):
        if p + 1 >= len(d):
            break
        c = d[p]
        if c == 1:
            if d[p + 1] == 0:
                break
            text += ' '
            p += 2
        elif c == 2:
            text += ' '
            p += 1
        elif c == 7:
            p += 1
        elif c == 3:
            if d[p + 1] == 0:
                break
            text += ' '
            p += 2
        elif c == 4:
            if d[p + 1] == 0:
                p += 2
                while p < len(d) and d[p] != 4:
                    p += 2 if d[p] in (5, 6, 0xf8, 0xf9, 0xfa) else 1
            p += 2
        elif c in (5, 6):
            p += 2
        elif c == 8:
            choice = True
            p += 1
        elif c in (0xf8, 0xf9, 0xfa):
            p += 2
        else:
            ch = FONT_8x14[c] if c < len(FONT_8x14) else ''
            text += ch if len(ch) == 1 else ''
            p += 1
    text = ' '.join(text.split())
    # a number past the room's real messages reads on into other data
    if sum(ch.isalpha() or ch == ' ' for ch in text) < len(text) * 0.75:
        return '', False
    return text, choice


def triggers(d, table, offs):
    """script -> what starts it from the room's own scripts."""
    found = {}
    self_control = set()
    for label, at in (('on entering', 0x60), ('while in the room', 0x64)):
        p = u32(d, at)
        if p == 0 or p + 2 > len(d):
            continue
        limit = len(d)
        for h in range(0x08, 0x94, 4):
            q = u32(d, h)
            if p < q < limit:
                limit = q
        while p + 2 <= limit:
            size = struct.unpack_from('<H', d, p)[0]
            if size == 0 or p + 2 + size > limit:
                break
            stack, last_tests = [], []
            for off, op, body in scd_commands(d, p + 2, p + 2 + size):
                while stack and off >= stack[-1][0]:
                    stack.pop()
                if op == 1:
                    last_tests = []
                    stack.append((off + 2 + body[0], last_tests))
                elif op == 4 and len(body) == 3:
                    last_tests.append(('flag', body[0], body[1], body[2]))
                elif op == 6 and len(body) == 3:
                    last_tests.append(('byte', body[0], body[1], body[2]))
                elif op == 0x11:
                    last_tests.append(('picked_item',))
                elif op == 0x10:
                    last_tests.append(('used_item',))
                elif op == 0x14 and len(body) == 3:
                    cond = [t for _, ts in stack for t in ts]
                    found.setdefault(body[2], []).append((label, cond))
                elif op == 0x0d and len(body) >= 13 and body[9] == 9:
                    found.setdefault(body[13], []).append(('at a spot', [t for _, ts in stack for t in ts]))
                elif op == 5 and (body[0], body[1], body[2]) == (CONTROL[0], CONTROL[1], 1):
                    self_control.add(label)
            p += 2 + size
    return found, self_control


def read_room(d):
    table, offs = event_table(d)
    scripts = {}
    bad = 0
    for n in range(len(offs)):
        if table + offs[n] >= len(d):
            continue
        ops, frames, raw = script_ops(d, table, offs, n)
        for o in ops:
            if o[0] == 'unknown' or (o[0] == 'scd' and o[1] == -1):
                bad += 1
                UNREAD.append((n, o))
        scripts[n] = (ops, frames, raw)
    return scripts, *triggers(d, table, offs), bad


def children(ops):
    kids = []
    for o in ops:
        if o[0] == 'create':
            kids.append(o[1])
        elif o[0] == 'scd' and o[1] == 0x14 and len(o[2]) == 3:
            kids.append(o[2][2])
    return kids


def reach(scripts, n, seen=None):
    seen = set() if seen is None else seen
    if n in seen or n not in scripts:
        return seen
    seen.add(n)
    for k in children(scripts[n][0]):
        reach(scripts, k, seen)
    return seen


def describe(d, scripts, members):
    s = dict(voices=0, lines=[], choice=False, control_off=False, control_on=False,
             sets=[], clears=[], items=0, room_change=False, door=False, movie=False,
             moves_player=False, enemies=0, character_set=False, wait_frames=0, tests=[])
    print_raw = hashlib.md5()
    s['unread'] = 0
    seen_text = set()
    for n in sorted(members):
        ops, frames, raw = scripts[n]
        s['wait_frames'] += frames
        print_raw.update(raw)
        for o in ops:
            if o[0] == 'unknown' or (o[0] == 'scd' and o[1] == -1):
                s['unread'] += 1
            if o[0] != 'scd':
                continue
            op, b = o[1], o[2]
            if op == 5 and len(b) == 3:
                if (b[0], b[1]) == CONTROL:
                    s['control_off' if b[2] == 1 else 'control_on'] = True
                elif b[0] in STORY_BANKS:
                    (s['clears'] if b[2] == 1 else s['sets']).append('%s %02X' % (STORY_BANKS[b[0]], b[1]))
            elif op == 0x0b and b:
                if len(b) == 3 and (b[1] | b[2] << 8) & 0x100:
                    s['control_off'] = True
                if b[0] & 0x40 == 0 and b[0] & 0x3f not in seen_text:
                    seen_text.add(b[0] & 0x3f)
                    text, choice = room_text(d, b[0] & 0x3f)
                    s['lines'].append(text)
                    s['choice'] = s['choice'] or choice
            elif op == 0x1e:
                s['voices'] += 1
            elif op == 0x29:
                s['movie'] = True
            elif op == 0x08 and b and b[0] in (0, 1):
                s['room_change'] = True
            elif op == 0x24 and len(b) >= 2 and b[1] == 1:
                s['door'] = True
            elif op == 0x20:
                s['moves_player'] = True
            elif op == 0x1b:
                s['enemies'] += 1
            elif op == 0x2d:
                s['items'] += 1
            elif op == 0x08 and b and b[0] == 9:
                s['character_set'] = True
    print_raw.update('\n'.join(s['lines']).encode('utf-8'))
    s['sets'] = sorted(set(s['sets']))
    s['clears'] = sorted(set(s['clears']))
    s['print'] = print_raw.hexdigest()[:12]
    return s


def scenes_of(d):
    scripts, trig, self_control, bad = read_room(d)
    parents = {}
    for n, v in scripts.items():
        for k in children(v[0]):
            if k != n:
                parents.setdefault(k, set()).add(n)
    out = []
    claimed = set()
    roots = [n for n in sorted(scripts) if n in trig or n not in parents]
    for n in roots:
        members = reach(scripts, n)
        s = describe(d, scripts, members)
        if not s['control_off'] and not (self_control and n in trig):
            continue
        if not s['control_off'] and not (s['voices'] or s['lines']):
            continue
        s['root'] = n
        s['scripts'] = sorted(members)
        s['started'] = sorted({t[0] for t in trig.get(n, [])}) or ['by a command we did not trace']
        s['conditions'] = len({str(c) for t in trig.get(n, []) for c in t[1]})
        out.append(s)
        claimed |= members
    return out, len(scripts), bad


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    game, overrides, out_dir = sys.argv[1:]
    pc, arr = {}, {}
    for p in sorted(glob.glob(os.path.join(game, 'Stage*', 'ROOM*.RDT'))):
        d = open(p, 'rb').read()
        if len(d) >= 0x94:
            pc[os.path.basename(p).upper()[:8]] = d
    for stage, name, d in check_arrange.rooms(game, os.path.join(overrides, 'ARRANGE')):
        if d is not None:
            arr[name.upper()[:8]] = d
    rows, total_bad = [], 0
    for mode, rooms in (('original', pc), ('arrange', arr)):
        for name, d in rooms.items():
            scenes, count, bad = scenes_of(d)
            total_bad += bad
            for s in scenes:
                s['mode'] = mode
                s['room'] = name
                rows.append(s)
    key = {(s['room'], s['root'], s['mode']): s for s in rows}
    prints = {(s['room'], s['print']) for s in rows if s['mode'] == 'original'}
    for s in rows:
        if s['mode'] == 'arrange':
            s['arrange_is'] = 'same as original' if (s['room'], s['print']) in prints else 'changed or new'
        else:
            s['arrange_is'] = 'own room, see arrange' if s['room'] in arr else 'shared room'
    for s in rows:
        s['kind'] = 'scene' if s['voices'] or s['wait_frames'] >= SCENE_FRAMES else 'short event'
    rows.sort(key=lambda s: (s['kind'] != 'scene', s['mode'] != 'original', s['room'], s['root']))
    os.makedirs(out_dir, exist_ok=True)
    with open(os.path.join(out_dir, 'scenes.json'), 'w', encoding='utf-8') as f:
        json.dump(rows, f, indent=1)
    with open(os.path.join(out_dir, 'scenes.txt'), 'w', encoding='utf-8') as f:
        for s in rows:
            tags = [t for t, on in (('CHOICE', s['choice']), ('ROOM CHANGE', s['room_change'] or s['door']),
                                    ('MOVIE', s['movie']), ('NO HANDBACK', not s['control_on']),
                                    ('CHECK', s['unread'] > 0)) if on]
            f.write('%-11s %s %s event %d  voices %d, lines %d, flags +%d -%d, about %d frames of waits  %s  [%s]\n' % (
                s['kind'], s['mode'], s['room'], s['root'], s['voices'], len(s['lines']), len(s['sets']), len(s['clears']),
                s['wait_frames'], ' '.join(tags), s['arrange_is']))
            for line in sorted(set(s['lines']), key=s['lines'].index)[:4]:
                f.write('    "%s"\n' % line[:100])
    n = lambda f: sum(1 for s in rows if f(s))
    real = [s for s in rows if s['kind'] == 'scene']
    for mode in ('original', 'arrange'):
        r = [s for s in real if s['mode'] == mode]
        print('%s real scenes %d, in %d rooms; choice %d; room change %d; movie %d; no handback %d; to check %d; one per Chris/Jill pair %d' % (
            mode, len(r), len({x['room'] for x in r}), sum(x['choice'] for x in r),
            sum(x['room_change'] or x['door'] for x in r), sum(x['movie'] for x in r),
            sum(not x['control_on'] for x in r), sum(x['unread'] > 0 for x in r),
            len({(x['room'][:7], x['root']) for x in r})))
    print('arrange real scenes same as original %d, changed or new %d; original real scenes in shared rooms %d' % (
        sum(s['arrange_is'] == 'same as original' for s in real), sum(s['arrange_is'] == 'changed or new' for s in real),
        sum(s['arrange_is'] == 'shared room' for s in real)))
    print('rooms: original %d, arrange %d; unreadable script steps %d' % (len(pc), len(arr), total_bad))
    for mode in ('original', 'arrange'):
        m = lambda f: n(lambda s: s['mode'] == mode and f(s))
        print('%s: %d control-taking scenes; with voice %d; with text %d; choice %d; room change %d; movie %d; no handback %d'
              % (mode, m(lambda s: True), m(lambda s: s['voices'] > 0), m(lambda s: s['lines']),
                 m(lambda s: s['choice']), m(lambda s: s['room_change'] or s['door']), m(lambda s: s['movie']),
                 m(lambda s: not s['control_on'])))
    print('arrange scenes same as original:', n(lambda s: s['arrange_is'] == 'same as original'),
          ' changed or new:', n(lambda s: s['arrange_is'] == 'changed or new'),
          ' original scenes in shared rooms:', n(lambda s: s['arrange_is'] == 'shared room'))


if __name__ == '__main__':
    main()
