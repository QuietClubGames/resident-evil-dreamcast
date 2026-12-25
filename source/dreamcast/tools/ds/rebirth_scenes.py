"""REBIRTH MODE's scene poses: which Deadly Silence scene animation each pose
command of a room's events plays.

    rebirth_scenes.py ROM GAME_USA OVERRIDES_USA

The DS has no room animations: the animation byte of its event commands
0x84 (`84 aa ff 00`) and 0x85 (`85 bb aa ff`) is a scene number its program
turns into a player move (0x2059bcc; Research/DS_Rebirth/DS_SCENES.md). The
DS renumbered every script, so the number for one of OUR pose commands has
to come from the DS room's event at the same place. This pairs them:

- our room file is the one a Rebirth game loads: the Arrange room when
  ARRANGE/FILES.TXT names one for it ("stageN/roomNRRP.rdt>arrange/.../
  roomNRRP.rdp", rebuilt from the PC's file as FileLoader.cpp ArrangeRebuild
  does), else the PC's own GAME_USA/STAGEn/ROOMnrrp.RDT;
- the DS room is data/cpac_stageN.bin block 2 (rebirth_rooms.py records:
  DS stage N is our N-1, record 0 Chris's, 1 Jill's, one record serves
  both; stages 8 / 9 hold the DS's Arrange copies of four rooms);
- events pair by number. Their pose commands pair in order when both have
  the same sequence of (entity, command, completion flag); failing that:
  - the poses every longest alignment of the two events' whole step
    streams (entity selects, poses with their flag / behaviour, message
    numbers, every other step by its kind) puts against the same DS pose -
    "forced" pairs: where the DS added or dropped a step, the poses round it
    still pair, but not inside a run of alike poses where the DS's extra or
    missing one could sit in more than one place. Done three times, each
    for the poses still unpaired: with the waits' counts (F8) in the keys as
    well, as said, and without the poses' flags (the DS changed a few);
  - then entity by entity, for each entity whose own list has the same
    length and the same (command, flag) on both sides, when that agrees
    with every forced pair of the entity.
  The flag byte of 0x84 is compared without its 0x80 bit: 0x2059058 only
  restarts the move with it (+4 = 0x7fff), which the DS adds where a scene
  plays the same move twice (the PC's room animation restarts anyway).
  The rest stays unpaired (the game plays the PC's animation there, as
  before): Research/DS_Rebirth/DS_SCENES_unpaired.txt says why, event by
  event.

Writes REBIRTH/RBSCENE.BIN: 'RBSC', u16 rooms, u16 0; per room 8 bytes: u8
stage (0-based), u8 room, u8 player file (0 Chris's, 1 Jill's), u8 0, u32
offset of its list; a list: u16 count, u16 0, then count u32, ascending:
(the pose command's offset in the room file << 8) | the DS scene number.
Also REBIRTH/RBSCNPC.TXT (a listing, not read by the game): the people's
paired poses with the DS move each one is, and
Research/DS_Rebirth/DS_SCENES_unpaired.txt.
"""
import contextlib
import io
import os
import re
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', '..', '..', 'tools'))
from cart import Cart, Pack                                    # noqa: E402
import mine_room_scd as M                                      # noqa: E402

RESEARCH = os.path.join(HERE, '..', '..', '..', '..', 'Research')

# The event bytecode (src/game/RoomEvents.cpp; tools/rdt_event_editor.html)
CTRL = {0xF6: 1, 0xF7: 1, 0xF8: 4, 0xF9: 3, 0xFA: 4, 0xFB: 1, 0xFC: 0, 0xFD: 1, 0xFE: 1, 0xFF: 1}
S0 = {0: 1, 1: 1, 2: 1, 3: 1, 4: 3, 5: 4, 6: 0, 7: 0, 8: 2, 9: 2}
S1 = {0: 1, 0x80: 1, 0x81: 10, 0x82: 1, 0x83: 7, 0x84: 4, 0x85: 4, 0x86: 1, 0x87: 4, 0x88: 4, 0x89: 2, 0x8A: 2, 0x8B: 1}
S2 = {0: 1, 1: 1, 2: 1, 3: 1, 4: 1, 5: 4, 6: 4, 7: 8, 8: 3, 9: 2, 0xA: 4, 0xB: 8}
SECOND_COPY = {8: 1, 9: 2}


def events(data, table_at):
    if len(data) < table_at + 4:
        return 0, [], []
    t = struct.unpack_from('<I', data, table_at)[0]
    if t == 0 or t + 4 > len(data):
        return 0, [], []
    first = struct.unpack_from('<I', data, t)[0]
    if first == 0 or first % 4 or t + first > len(data):
        return 0, [], []
    offs = [struct.unpack_from('<I', data, t + 4 * i)[0] for i in range(first // 4)]
    ends = sorted(set(offs + [len(data) - t]))
    return t, offs, ends


def event_poses(data, start, end):
    """[(entity (kind, slot) or None, command, animation byte, flag, offset)]"""
    at, state, ent, out = start, 0, None, []
    while at < end:
        op = data[at]
        if op in CTRL:
            n = CTRL[op] or data[at + 1]
        else:
            tab = (S0, S1, S2)[state]
            if op not in tab:
                break
            n = tab[op] or data[at + 1]
            if state == 1 and op == 0x81 and (data[at + 1] & 0xF) == 0:
                n = 2
        if at + n > len(data):
            break
        if state == 0 and op == 4:
            ent = (data[at + 1], data[at + 2])
        elif state == 1 and op == 0x84:
            out.append((ent, 0x84, data[at + 1], data[at + 3], at))        # shape: the flags byte
        elif state == 1 and op == 0x85:
            out.append((ent, 0x85, data[at + 2], data[at + 1], at))        # shape: the behaviour
        if state == 0 and op == 1:
            state = 1
        elif state == 0 and op in (2, 3):
            state = 2
        elif state == 1 and op in (0x80, 0x8B):
            state = 0
        elif state == 2 and op == 1:
            state = 0
        if op == 0xFF and state == 0:
            break
        at += max(n, 1)
    return out


def room_poses(data, table_at):
    t, offs, ends = events(data, table_at)
    res = []
    for o in offs:
        end = min((e for e in ends if e > o), default=o)
        res.append(event_poses(data, t + o, t + end))
    return res


def ds_records(rom):
    cart = Cart(rom)
    out = {}
    for s in '123456789':
        p = Pack(cart.file('data/cpac_stage%s.bin' % s))
        idx = p.entry(2, 0)
        n = len(p.blocks[2])
        starts = [(r, b) for r, b in enumerate(idx) if b]
        for k, (r, b) in enumerate(starts):
            end = starts[k + 1][1] if k + 1 < len(starts) else n
            out[(int(s), r)] = [p.entry(2, i) for i in range(b, end)]
    return out


def ifind(folder, name):
    if not os.path.isdir(folder):
        return None
    for f in os.listdir(folder):
        if f.lower() == name.lower():
            return os.path.join(folder, f)
    return None


def data_file(root, rel):
    """A file below a data root, whatever the case of its parts."""
    path = root
    for part in rel.replace('\\', '/').split('/'):
        path = ifind(path, part)
        if path is None:
            return None
    return path


def arrange_list(overrides):
    """{name below the data root: where a REBIRTH game reads it from}: ARRANGE/FILES.TXT, with
    REBIRTH/VIEWS.TXT over it (rebirth_views.py: the rooms Rebirth shows through the original
    cameras - "name>=" is the game's own file, so the name is not in the result)."""
    p = data_file(overrides, 'ARRANGE/FILES.TXT')
    out = {}
    if p is None:
        return out
    for line in open(p, encoding='ascii', errors='replace').read().split('\n'):
        line = line.strip().lower()
        if not line:
            continue
        if '>' in line:
            a, b = line.split('>', 1)
            out[a] = b
        else:
            out[line] = 'arrange/' + line
    p = data_file(overrides, 'REBIRTH/VIEWS.TXT')
    if p is not None:
        for line in open(p, encoding='ascii', errors='replace').read().split('\n'):
            line = line.strip().lower()
            if '>' not in line:
                continue
            a, b = line.split('>', 1)
            if b == '=':
                out.pop(a, None)
            else:
                out[a] = b
    return out


def rebuild(patch, game, overrides):
    """FileLoader.cpp ArrangeRebuild."""
    if patch[:4] != b'RDP1':
        raise ValueError('not an RDP1 patch')
    size, fnv, base_size = struct.unpack_from('<3I', patch, 4)
    name = patch[16:48].split(b'\0')[0].decode('ascii')
    bp = data_file(overrides, name) or data_file(game, name)
    if bp is None:
        raise ValueError('needs %s' % name)
    base = open(bp, 'rb').read()
    if len(base) != base_size:
        raise ValueError('%s is not %d bytes' % (name, base_size))
    out = bytearray()
    at = 48
    while len(out) < size and at + 4 <= len(patch):
        n = struct.unpack_from('<I', patch, at)[0]
        length = n & 0x7FFFFFFF
        if n & 0x80000000:
            frm = struct.unpack_from('<I', patch, at + 4)[0]
            out += base[frm:frm + length]
            at += 8
        else:
            out += patch[at + 4:at + 4 + length]
            at += 4 + ((length + 3) & ~3)
    h = 0x811C9DC5
    for b in out:
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    if len(out) != size or h != fnv:
        raise ValueError('did not rebuild')
    return bytes(out)


def our_room(game, overrides, arr, stage, room, pl):
    """(bytes, 'arrange' / 'pc') of the room file a Rebirth game loads."""
    rel = 'stage%x/room%x%02x%d.rdt' % (stage + 1, stage + 1, room, pl)
    to = arr.get(rel)
    if to is not None:
        p = data_file(overrides, to) or data_file(game, to)
        if p is not None:
            b = open(p, 'rb').read()
            if to.endswith('.rdp'):
                b = rebuild(b, game, overrides)
            return b, 'arrange'
    p = data_file(game, rel)
    if p is None:
        return None, None
    return open(p, 'rb').read(), 'pc'


def enemy_slots(data, ds):
    """{entity slot: {enemy_set id}} from the room's scripts (the SCD dump)."""
    out = {}
    fd, path = tempfile.mkstemp(suffix='.rdt')
    os.write(fd, data)
    os.close(fd)
    try:
        for fl in [[], ['--init']] + ([] if ds else [['--scd2']]):
            buf = io.StringIO()
            av = sys.argv
            sys.argv = ['x', path] + (['--ds'] if ds else []) + fl
            try:
                with contextlib.redirect_stdout(buf):
                    M.main()
            except (SystemExit, Exception):
                pass
            finally:
                sys.argv = av
            for l in buf.getvalue().splitlines():
                m = re.search(r': (1B|55) \S+\s+((?:[0-9A-F]{2} )+)', l)
                if m:
                    b = [int(x, 16) for x in m.group(2).split()]
                    if m.group(1) == '1B' and len(b) >= 19:
                        out.setdefault(b[17], set()).add(b[0])
    finally:
        os.remove(path)
    return out


def pose_shape(x):
    """(entity, command, flag) - 0x84's flag without the restart bit 0x80 (0x2059058)."""
    return (x[0], x[1], x[3] & 0x7f if x[1] == 0x84 else x[3])


def step_keys(steps, flags=True, waits=False):
    """An event's steps (rebirth_events.parse) as alignment keys: the kind of
    step, and for an entity select its entity, for a pose its flag (0x84,
    without 0x80) or behaviour (0x85) - unless `flags` is False -, for a
    message its number (the DS kept 1058 of 1069 aligned messages' numbers,
    DS_EVENTS.md), and with `waits` a wait's count (F8)."""
    out = []
    for c in steps:
        k, b = c['key'], c['b']
        if waits and k == ('vm', 'c', 0xF8):
            k = k + (bytes(b),)
        elif k == ('vm', 0, 4):
            k = k + (b[1], b[2])
        elif k == ('vm', 1, 0x84):
            k = k + ((b[3] & 0x7f,) if flags else ())
        elif k == ('vm', 1, 0x85):
            k = k + ((b[1],) if flags else ())
        elif k[0] == 'scd' and b[0] == 0x0B and len(b) > 1:
            k = k + (b[1],)
        out.append(k)
    return out


def forced_matches(a, b):
    """{j: i}: b[j] matched with a[i] in EVERY longest common subsequence of a and b."""
    n, m = len(a), len(b)
    F = [[0] * (m + 1) for _ in range(n + 1)]           # F[i][j]: LCS of a[:i], b[:j]
    for i in range(n):
        Fi, Fn, ai = F[i], F[i + 1], a[i]
        for j in range(m):
            Fn[j + 1] = Fi[j] + 1 if ai == b[j] else max(Fi[j + 1], Fn[j])
    B = [[0] * (m + 1) for _ in range(n + 1)]           # B[i][j]: LCS of a[i:], b[j:]
    for i in range(n - 1, -1, -1):
        Bi, Bn, ai = B[i], B[i + 1], a[i]
        for j in range(m - 1, -1, -1):
            Bi[j] = Bn[j + 1] + 1 if ai == b[j] else max(Bn[j], Bi[j + 1])
    L = F[n][m]
    out = {}
    for j in range(m):
        if any(F[i][j] + B[i][j + 1] == L for i in range(n + 1)):
            continue                                    # some longest alignment leaves b[j] out
        cand = [i for i in range(n) if a[i] == b[j] and F[i][j] + 1 + B[i + 1][j + 1] == L]
        if len(cand) == 1:
            out[j] = cand[0]
    return out


def event_steps(data, at, ds):
    """The event's steps as rebirth_events.py reads them (the DS's widths for a DS room), or None."""
    import rebirth_events as E
    try:
        return E.parse(data, at, ds)[0]
    except E.Reject:
        return None


def pair_event(a, b, da=None, db=None):
    """DS poses a, ours b (and the two events' steps, for the alignment) ->
    ([(ds pose, our pose)], poses of ours left out, why)"""
    if [pose_shape(x) for x in a] == [pose_shape(x) for x in b]:
        return list(zip(a, b)), 0, ''
    if not a:
        return [], len(b), 'the DS event has no pose commands'
    got = {}                                            # our pose's offset -> the DS pose
    if da and db:
        da_at = {x[4]: x for x in a}
        db_at = {y[4]: y for y in b}
        # with the waits' counts too first (where the DS kept them they place
        # a pose inside a run of alike ones: 10F's piano); then the poses'
        # flags alone; then neither (the DS changed some flags - 70C's 21 ->
        # 05 poses are 0x80 there, 03 here - as the steps round them show),
        # each where it gives a pose of ours not yet paired a DS pose not yet
        # taken
        for flags, waits in ((True, True), (True, False), (False, False)):
            used = {x[4] for x in got.values()}
            for j, i in forced_matches(step_keys(da, flags, waits), step_keys(db, flags, waits)).items():
                x, y = da_at.get(da[i]['at']), db_at.get(db[j]['at'])
                if x is not None and y is not None and y[4] not in got and x[4] not in used:
                    got[y[4]] = x
    used = {x[4] for x in got.values()}
    ents = []
    for x in b:
        if x[0] not in ents:
            ents.append(x[0])
    for e in ents:
        la = [x for x in a if x[0] == e]
        lb = [x for x in b if x[0] == e]
        if len(la) != len(lb) or [pose_shape(x) for x in la] != [pose_shape(x) for x in lb]:
            continue
        cand = list(zip(la, lb))
        if any(y[4] in got and got[y[4]][4] != x[4] for x, y in cand):
            continue                                    # the alignment says otherwise
        if any(x[4] in used and (y[4] not in got) for x, y in cand):
            continue                                    # a DS pose the alignment gave another of ours
        for x, y in cand:
            got[y[4]] = x
    pairs = [(got[y[4]], y) for y in b if y[4] in got]
    left = len(b) - len(pairs)
    why = ''
    if left:
        why = 'other steps' if len(a) == len(b) else 'DS %d poses, ours %d' % (len(a), len(b))
    return pairs, left, why


def tables(rom):
    """The program's scene tables, for the listing: the cartridge's ARM9
    program (the same bytes as Research's arm9.bin)."""
    from rebirth_events import arm9
    a = arm9(rom)
    t16 = lambda at, n: list(struct.unpack_from('<%dH' % n, a, at - 0x2000000))
    return {'men': t16(0x211d6f4, 0x4e), 'women': t16(0x211d5fc, 0x39), 'hi': t16(0x211d790, 0x7c),
            'pair': [t16(0x21221a0 + 4 * k, 2) for k in range(0x78)],
            'kind': list(a[0x211d560 - 0x2000000:0x211d560 - 0x2000000 + 16])}


def ds_move(T, num, sex):
    if num & 0x80:
        v = T['hi'][num & 0x7f] if (num & 0x7f) < 0x7c else 0x7fff
    else:
        t = T['women'] if sex else T['men']
        v = t[num] if num < len(t) else 0x7fff
    if v == 0x7fff:
        v = 0x8000
    if v >= 0x8000:
        k = v - 0x8000
        m = T['pair'][k][sex] if k < len(T['pair']) else 0x7fff
        return None if m == 0x7fff else m
    return v


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    rom, game, overrides = sys.argv[1:]
    recs = ds_records(rom)
    arr = arrange_list(overrides)
    T = tables(rom)
    rooms, unpaired, listing = [], [], []
    stats = {'arrange': 0, 'pc': 0}
    total = left = 0
    for (s, r), lst in sorted(recs.items()):
        if s in (1, 2) and (s + 7, r) in recs:
            continue                                # the stage 8 / 9 copy stands for it
        stage = SECOND_COPY.get(s, s) - 1
        for pl in (0, 1):
            ds = lst[pl] if pl < len(lst) else lst[0]
            try:
                ours, kind = our_room(game, overrides, arr, stage, r, pl)
            except ValueError as e:
                print('stage %d room %02X file %d: %s' % (stage, r, pl, e))
                continue
            if ours is None:
                continue
            dpos, ppos = room_poses(ds, 0x60), room_poses(ours, 0x68)
            dt, doffs, _ = events(ds, 0x60)
            pt, poffs, _ = events(ours, 0x68)
            entries = {}
            npc = []
            pslots = None
            for ev in range(len(ppos)):
                b = ppos[ev]
                if not b:
                    continue
                a = dpos[ev] if ev < len(dpos) else []
                da = event_steps(ds, dt + doffs[ev], True) if ev < len(doffs) else None
                db = event_steps(ours, pt + poffs[ev], False)
                pairs, out, why = pair_event(a, b, da, db)
                if ev >= len(dpos):
                    why = 'the DS room has no event %d' % ev
                total += len(b)
                left += out
                if out:
                    unpaired.append((stage, r, pl, ev, out, len(b), why))
                for x, y in pairs:
                    assert ours[y[4]] in (0x84, 0x85)
                    entries[y[4]] = x[2]
                    ent = y[0]
                    if ent is not None and ent[0] != 0:
                        if pslots is None:
                            pslots = enemy_slots(ours, False)
                        ids = sorted(pslots.get(ent[1], []))
                        npc.append((ev, ent[1], ids, x[2]))
            if entries:
                stats[kind] += 1
                rooms.append((stage, r, pl, sorted(entries.items())))
            if npc:
                seen = set()
                lines = []
                moves = set()
                for ev, slot, ids, num in npc:
                    cid = ids[0] if len(ids) == 1 else None
                    sex = T['kind'][cid - 0x20] if (T and cid is not None and 0x20 <= cid < 0x30) else None
                    mv = ds_move(T, num, sex) if sex is not None else None
                    key = (slot, cid, num)
                    if mv is not None:
                        moves.add((sex, mv))
                    if key in seen:
                        continue
                    seen.add(key)
                    lines.append('  event %2d slot %d id %s %s scene %02x move %s' % (
                        ev, slot, '%02x' % cid if cid is not None else '/'.join('%02x' % i for i in ids) or '?',
                        '-' if sex is None else ('women' if sex else 'men'), num, '-' if mv is None else mv))
                listing.append(('stage %d room %02X file %d (%s): %d distinct moves (men %d, women %d)' % (
                    stage, r, pl, kind, len(moves), sum(1 for m in moves if m[0] == 0),
                    sum(1 for m in moves if m[0] == 1)), lines, len(moves)))

    head = struct.pack('<4sHH', b'RBSC', len(rooms), 0)
    at = len(head) + 8 * len(rooms)
    table, lists = b'', b''
    for stage, r, pl, ent in rooms:
        table += struct.pack('<BBBBI', stage, r, pl, 0, at + len(lists))
        lists += struct.pack('<HH', len(ent), 0) + b''.join(struct.pack('<I', (o << 8) | n) for o, n in ent)
    folder = os.path.join(overrides, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    open(os.path.join(folder, 'RBSCENE.BIN'), 'wb').write(head + table + lists)
    with open(os.path.join(folder, 'RBSCNPC.TXT'), 'w', encoding='utf-8') as f:
        for title, lines, _ in listing:
            f.write(title + '\n' + '\n'.join(lines) + '\n')
    text = ['%d of %d pose commands in our rooms not paired with a DS scene number:' % (left, total)]
    text += ['stage %d room %02X file %d event %2d: %d of %d (%s)' % u for u in unpaired]
    out = os.path.join(RESEARCH, 'DS_Rebirth', 'DS_SCENES_unpaired.txt')
    if os.path.isdir(os.path.dirname(out)):
        open(out, 'w', encoding='utf-8').write('\n'.join(text) + '\n')
    print('RBSCENE.BIN: %d room files (%d Arrange, %d the PC\'s), %d pose commands paired, %d bytes' % (
        len(rooms), stats['arrange'], stats['pc'], sum(len(e[3]) for e in rooms), len(head + table + lists)))
    counts = sorted(l[2] for l in listing)
    if counts:
        print('people: %d room files; distinct moves a room: most %d, middle %d' % (
            len(counts), counts[-1], counts[len(counts) // 2]))
    print('\n'.join(text))


if __name__ == '__main__':
    main()
