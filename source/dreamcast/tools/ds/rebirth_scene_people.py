"""REBIRTH MODE's scenes: the DS poses the PEOPLE of each room play (Barry,
Wesker, Jill, Chris, Rebecca ... as partners), packed per room.

    rebirth_scene_people.py OVERRIDES_USA [GAME_USA_DIR] [--measure]

Deadly Silence poses the people in a scene with the PLAYER moves - the men's
list or the women's by table 0x211d560 (Research/DS_Rebirth/DS_SCENES.md).
The game keeps one side's whole list in memory, for the player; the Dreamcast
has no room for the other. So each room gets a small file of just the moves
its people's paired pose commands play: REBIRTH/SNsrrp.BIN (s the stage from
0, rr the room in hex, p the player file), read into the room's data buffer
(RebirthScene.cpp).

Input: REBIRTH/RBSCNPC.TXT (rebirth_scenes.py's listing of the people's
paired poses: who, and the DS scene number), REBIRTH/RBEVNPC.TXT
(rebirth_events.py: the moves the people play in the DS's own events the
room runs in Rebirth), REBIRTH/RBMEN.ANM / RBWOMEN.ANM
(rebirth_players.py), and the DS tables as the game has them
(src/game/RebirthScene.cpp, RebirthPlayer.cpp's pair table).

Besides the poses, a room's file carries, for each side it has people of,
the moves the DS's own routines for the people play (0x2054000-0x2055390 the
scene behaviours, 0x20baf58-0x20bb498 the following partner;
entities/RebirthPeople.inc): the shared moves 0x8000 (stand), 0x8001, 0x8002
(walk), 0x8003 / 0x8004 (the walks back), 0x8005 (run), 0x8017, and the pose
a scripted turn ends on (men 0x95, women 0x7f) - about 23 KB a side. The
game plays a person the DS way only when its side has them all.

With GAME_USA_DIR (the PC game, read as rebirth_scenes.py reads it) every
room that sets up a person (enemy ids 0x20-0x2f) gets a file, poses or not;
without it only the rooms RBSCNPC.TXT lists. --measure writes nothing.

File: 'RBSN', u16 moves, u16 frame size; for the men then the women: u32
EMR offset, u32 EDD offset (0, 0: none of that side); then per move 4 bytes:
u8 side, u8 its number in that side's EDD here, u16 the move's number in
the side's full list. Each side's EMR is that side's skeleton header and the
frames; its EDD lists the moves in the order of the table.
"""
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', '..', '..', 'src', 'game')
KIND = [0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0]       # 0x211d560: ids 0x20.., 1 = the women's list
WALK = [0, 1, 2, 3, 4, 5, 0x17]                               # shared numbers (0x8000 + n) the people's routines play
TURNED = [0x95, 0x7f]                                         # 0x20bb670: the pose after a scripted turn, men / women
# Moves the DS's code plays on a person in one room, not named by any pose command:
# (stage from 0, room) -> [(side, move)]. Lab room 513: Wesker run through by the Tyrant plays
# the men's 0x67 (0x20bba24, entities/RebirthPeople.inc dsp_idle_03).
CODE_MOVES = {(4, 0x13): [(0, 0x67)]}


def people_rooms(game, overrides):
    """{(stage, room, player file): {side}} for every room of ours that sets up a person."""
    import rebirth_scenes as RS
    arr = RS.arrange_list(overrides)
    out = {}
    for stage in range(7):
        for room in range(0x20):
            for pl in (0, 1):
                try:
                    data, _ = RS.our_room(game, overrides, arr, stage, room, pl)
                except ValueError:
                    continue
                if data is None:
                    continue
                sides = set()
                for ids in RS.enemy_slots(data, False).values():
                    sides |= {KIND[i - 0x20] for i in ids if 0x20 <= i < 0x30}
                if sides:
                    out[(stage, room, pl)] = sides
    return out


def c_array(text, name):
    body = text[text.index(name):]
    body = body[body.index('{') + 1:body.index('};')]
    return [int(x, 16) for x in re.findall(r'0x[0-9a-fA-F]+', body)]


def tables():
    scene = open(os.path.join(SRC, 'RebirthScene.cpp'), encoding='utf-8').read()
    player = open(os.path.join(SRC, 'RebirthPlayer.cpp'), encoding='utf-8').read()
    men = c_array(scene, 's_sceneMen[0x4e]')
    women = c_array(scene, 's_sceneWomen[0x39]')
    shared = c_array(scene, 's_sceneShared[0x7c]')
    body = player[player.index('s_movePairs[][2] = {'):player.index('#define MOVE_PAIRS')]
    pairs = [(int(a), int(b)) for a, b in re.findall(r'\{(-?\d+),(-?\d+)\}', body)]
    return men, women, shared, pairs


def move_of(number, side, men, women, shared, pairs):
    """0x2059bcc then the pair table: the move in the side's list, or None."""
    v = 0x7fff
    if number & 0x80:
        if (number & 0x7f) < len(shared):
            v = shared[number & 0x7f]
    elif side:
        if number < len(women):
            v = women[number]
    elif number < len(men):
        v = men[number]
    if v == 0x7fff:
        v = 0x8000
    if v >= 0x8000:
        k = v - 0x8000
        if k >= len(pairs) or pairs[k][side] < 0:
            return None
        return pairs[k][side]
    return v


class Anm:
    def __init__(self, path):
        self.d = open(path, 'rb').read()
        assert self.d[:4] == b'RBAN'
        self.count, self.size = struct.unpack_from('<HH', self.d, 4)
        self.emr, self.edd = struct.unpack_from('<II', self.d, 8)
        self.fo = struct.unpack_from('<H', self.d, self.emr + 2)[0]
        self.head = self.d[self.emr:self.emr + ((self.fo + 3) & ~3)]

    def frames(self, move):
        n, off = struct.unpack_from('<HH', self.d, self.edd + move * 4)
        out = []
        for f in range(n):
            entry = struct.unpack_from('<H', self.d, self.edd + (off & 0xFFFC) + f * 4)[0]
            at = self.emr + ((self.fo + 3) & ~3) + entry * self.size
            out.append(self.d[at:at + self.size])
        return out


def edd_bytes(counts):
    table, lists, start, n = bytearray(), bytearray(), len(counts) * 4, 0
    for c in counts:
        table += struct.pack('<2H', c, start + len(lists))
        lists += b''.join(struct.pack('<I', (1 << 16) | (n + k)) for k in range(c))
        n += c
    return bytes(table + lists)


def main():
    args = [a for a in sys.argv[1:] if a != '--measure']
    measure = '--measure' in sys.argv[1:]
    if len(args) not in (1, 2):
        raise SystemExit(__doc__)
    folder = os.path.join(args[0], 'REBIRTH')
    men, women, shared, pairs = tables()
    anm = [Anm(os.path.join(folder, 'RBMEN.ANM')), Anm(os.path.join(folder, 'RBWOMEN.ANM'))]
    rooms, room = {}, None
    for line in open(os.path.join(folder, 'RBSCNPC.TXT'), encoding='utf-8'):
        m = re.match(r'stage (\d+) room ([0-9a-fA-F]+) file (\d)', line)
        if m:
            room = (int(m.group(1)), int(m.group(2), 16), int(m.group(3)))
            rooms[room] = set()
            continue
        m = re.match(r'\s+event\s+\d+ slot \S+ id (\S+) .*scene ([0-9a-fA-F]{2}) ', line)
        if not m or room is None:
            continue
        ids = [int(x, 16) for x in m.group(1).split('/') if re.fullmatch(r'[0-9a-fA-F]{2}', x)]
        sides = {KIND[i - 0x20] for i in ids if 0x20 <= i < 0x30} or {0, 1}
        for side in sides:
            mv = move_of(int(m.group(2), 16), side, men, women, shared, pairs)
            if mv is not None and mv < anm[side].count:
                rooms[room].add((side, mv))
    # the DS's own events the room runs in Rebirth (rebirth_events.py): the
    # people's poses in them, added after the rest while the room has room
    extra = {}
    ev_list = os.path.join(folder, 'RBEVNPC.TXT')
    if os.path.exists(ev_list):
        room = None
        for line in open(ev_list, encoding='utf-8'):
            m = re.match(r'stage (\d+) room ([0-9a-fA-F]+) file (\d)', line)
            if m:
                room = (int(m.group(1)), int(m.group(2), 16), int(m.group(3)))
                continue
            m = re.match(r'\s+event\s+\d+ side (\d) move (\d+)', line)
            if m and room is not None:
                side, mv = int(m.group(1)), int(m.group(2))
                if mv < anm[side].count:
                    extra.setdefault(room, set()).add((side, mv))
    for k, v in extra.items():
        rooms.setdefault(k, set())
    # the people's own routines' moves, for every side a room has people of
    sides_of = {k: {s for s, _ in v} for k, v in rooms.items() if v}
    for k, v in extra.items():
        sides_of.setdefault(k, set()).update(sd for sd, _ in v)
    if len(args) == 2:
        for k, sides in people_rooms(args[1], args[0]).items():
            sides_of.setdefault(k, set()).update(sides)
            rooms.setdefault(k, set())
    for k, sides in sides_of.items():
        for side in sides:
            for n in WALK:
                if n < len(pairs) and 0 <= pairs[n][side] < anm[side].count:
                    rooms[k].add((side, pairs[n][side]))
            if TURNED[side] < anm[side].count:
                rooms[k].add((side, TURNED[side]))
        for side, mv in CODE_MOVES.get((k[0], k[1]), []):
            if side in sides and mv < anm[side].count:
                rooms[k].add((side, mv))
    for k, v in extra.items():
        left = sorted(v - rooms[k])
        if len(rooms[k]) + len(left) > 127:
            print('SN%X%02X%d: %d of the DS events\' moves left out (the game then keeps the room\'s own events)' % (
                k[0], k[1], k[2], len(rooms[k]) + len(left) - 127))
            left = left[:max(0, 127 - len(rooms[k]))]
        rooms[k].update(left)
    for f in os.listdir(folder):
        if re.fullmatch(r'SN[0-9A-F]{4}\.BIN', f) and not measure:
            os.remove(os.path.join(folder, f))
    total = biggest = 0
    for (stage, rm, player), moves in sorted(rooms.items()):
        if not moves:
            continue
        moves = sorted(moves)
        size = anm[0].size
        assert anm[1].size == size
        header = 8 + 16 + 4 * len(moves)
        body, offs, table = bytearray(), [], []
        for side in (0, 1):
            mine = [mv for s, mv in moves if s == side]
            if not mine:
                offs += [0, 0]
                continue
            emr_at = header + len(body)
            counts = []
            body += anm[side].head
            for k, mv in enumerate(mine):
                fr = anm[side].frames(mv)
                counts.append(len(fr))
                body += b''.join(fr)
                table.append((side, k, mv))
            body += b'\0' * (-len(body) % 4)
            edd_at = header + len(body)
            body += edd_bytes(counts)
            body += b'\0' * (-len(body) % 4)
            offs += [emr_at, edd_at]
        data = struct.pack('<4sHH4I', b'RBSN', len(moves), size, *offs)
        data += b''.join(struct.pack('<BBH', *t) for t in table) + bytes(body)
        name = 'SN%X%02X%d.BIN' % (stage, rm, player)
        if len(moves) > 127:
            raise SystemExit('%s: %d moves - the game counts them in a signed byte' % (name, len(moves)))
        if not measure:
            open(os.path.join(folder, name), 'wb').write(data)
        total += 1
        biggest = max(biggest, len(data))
    print('%d room files with people\'s poses; the biggest %d bytes' % (total, biggest))


if __name__ == '__main__':
    main()
