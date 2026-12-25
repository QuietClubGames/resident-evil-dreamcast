"""REBIRTH MODE: the Deadly Silence rooms' own event scripts, run in place of
our rooms' where that is safe.

    rebirth_events.py ROM GAME_USA OVERRIDES_USA

Our rooms' events (the room file's event table, +0x68) were written for the
PC's animations: their waits and nudges do not fit the DS's moves, so a DS
scene played with them drifts (Research/DS_Rebirth/DS_SCENES.md, "In the
game"). The DS room (data/cpac_stageN.bin block 2, table at +0x60) has its own
version of each of them, event N for our event N. This lifts the DS's events
that our engine can run with the same meaning, translates what the DS
renumbered, and leaves the rest to our room (Research/DS_Rebirth/DS_EVENTS.md
says what differs and why each rule is so):

- the event machine (0x205963c, its state tables 0x211d1c0) has the PC's
  steps and widths, except: F4 (DS only: refused), F5 (the game has it),
  state-1 0x81 is 2 bytes only for 0x10 on the DS (low nibble 0 on the PC:
  any other such byte is refused), state-2 0x0A 03 (the DS computes the
  health itself) and 0x08 past the four state bytes (another layout) must be
  the PC's own;
- pose commands 0x83 / 0x84 / 0x85 clear their completion flag in bank 0xB
  on the DS (0x2059334 / 04 / 2d4) and the engine sets it there when the
  pose ends; the PC sets bank 4 (g_SysFlags). So bank 0xB in tests and
  bit_ops becomes 4, and the game clears the flag at the command for these
  events (RoomEvents.cpp);
- the pose number is the DS scene number (RebirthScene.cpp plays it for the
  player; for one of the people when its move is in the room's SN file -
  listed in REBIRTH/RBEVNPC.TXT for rebirth_scene_people.py, and checked by
  the game); for an enemy it must be the PC's own (the PC's animation);
- SCD 0x1E (the DS plays stream byte2 + 0x21226b8[byte3]): the PC's voice of
  that name in the stage's table, else the DS's own recording (0x8000 |
  stream, REBIRTH/RVnnn.WAV written here);
- SCD 0x17: the DS's sound numbers are its own and the operands one byte
  further on (vol +4, kind +5, place +6): the PC's command at the same place
  of our event, else the room's DS -> PC sound learnt from the places where
  both play one (only when that is one sound), laid out the PC's way; the
  DS's kind 3 (its own pan) is refused;
- SCD 0x0B: the room message of the same text (letters compared, DS text
  from data/msgdat.en); a blank PC message (a timed one for a voice) is
  taken to be the same number (a guess the numbers support: 1058 of 1069
  aligned messages have the DS's number); the mask word is the PC's meaning;
- cameras: only where the DS room's cameras are ours, else the PC's own;
- people and enemies by slot: our room places the people, the DS the enemies
  (Rebirth.cpp); a slot is used only when its occupant is known and the same;
- event numbers referred to must be events of both rooms, not one a puzzle
  takes over (rebirth_puzzles.ROOMS);
- any other SCD command must be one our room itself has, byte for byte
  (then it means the same here), or of the few with only plain values
  (positions, distances, directions);
- events that start one another or share a completion flag go together:
  all of them the DS's, or all ours; and not when the flags they set differ
  from ours where our room's own start-up / per-update scripts look at them.

Writes REBIRTH/EVsrrp.BIN (s the stage from 0, rr the room in hex, p the
player file) for each room file with events to replace:
  'RBEV', u16 events replaced, u16 our room's event count, u32 FNV-1a of our
  room's event offsets (from the table, u32 each); per event 8 bytes:
  u8 our event number, u8 people's moves, u16 size, u32 offset; at the
  offset: the event's bytes, then (4-aligned) per people's move u8 side
  (0 men, 1 women), u8 0, u16 the move in that side's list.
REBIRTH/RBEVNPC.TXT: those moves for rebirth_scene_people.py.
Research/DS_Rebirth/DS_EVENTS_list.txt: every event, replaced or kept, and why.
"""
import difflib
import os
import re
import struct
import sys
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', '..', '..', 'tools'))
import rebirth_rooms as RR                                     # noqa: E402
import rebirth_scenes as RS                                    # noqa: E402

RESEARCH = os.path.join(HERE, '..', '..', '..', '..', 'Research')
SIMILAR = 0.5           # below this share of commands in common, the DS's event N is another event
REWORDED = 0.7          # a DS message this close in its letters to ours at the same number is that message reworded

CTRL = {0xF4: 1, 0xF5: 1, 0xF6: 1, 0xF7: 1, 0xF8: 4, 0xF9: 3, 0xFA: 4, 0xFB: 1, 0xFC: 0, 0xFD: 1, 0xFE: 1, 0xFF: 1}
S0 = {1: 1, 2: 1, 3: 1, 4: 3, 5: 4, 6: 0, 7: 0, 8: 2, 9: 2}
S1 = {0: 1, 0x80: 1, 0x81: 10, 0x82: 1, 0x83: 7, 0x84: 4, 0x85: 4, 0x86: 1, 0x87: 4, 0x88: 4, 0x89: 2, 0x8A: 2, 0x8B: 1}
S2 = {0: 1, 1: 1, 2: 1, 3: 1, 4: 1, 5: 4, 6: 4, 7: 8, 8: 3, 9: 2, 0xA: 4, 0xB: 8}
CAMERA = {0x09, 0x0A, 0x23, 0x3A}
DS_ONLY = {0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59}
PC_VALUES = {0x17, 0x1C, 0x2F, 0x40, 0x46}                # sound and light values: the PC's at the same place
PLAIN = {0x00, 0x01, 0x02, 0x03, 0x20, 0x3C, 0x3F}          # structure, player place, distance / direction tests
KEPT_BANKS = {0x04, 0x0B, 0x05, 0x06}       # flags not kept past the scene: completion (4 / 0xB), state (5), messages (6)
PLAYER_PROPS = {0, 3, 4, 5, 6, 7, 8, 10}                    # 0x33 subcommands the DS's 0x20b4824 does as the PC
KIND = [0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0]       # 0x211d560: ids 0x20.., 1 = the women's list


class Reject(Exception):
    pass


# ---------------------------------------------------------------------------
# reading
# ---------------------------------------------------------------------------
def scd_width(data, at, ds):
    op = data[at]
    if op == 0x46:
        return 0x2c                                 # 44 on both (0x20b3c84; ours cmd_room_lights_set)
    if ds and op == 0x33 and data[at + 1] in (0x0b, 0x0c):
        return 4                                    # the DS's own subcommands (0x20b4824)
    if op == 0x2D:
        return 4                                    # got_item runs room_action's handler: 4 (0x20b4394; ours the same)
    if ds and op == 0x17:
        return 10                                   # 0x20b2d20 always 10 (the PC's 6 for kind > 3)
    if ds and op in (0x58, 0x59):
        return 4 if op == 0x58 else 2               # the DS's own: 0x20b23b0 (a sound, 4), 0x20b2360 (item in the box test, 2)
    try:
        return RR.width(data, at)
    except (ValueError, IndexError):
        raise Reject('SCD command %02X: no such command (the reading lost its place)' % op)


def scd_one(data, at, ds, ctx):
    """The one SCD command an 07 / FC runs (its own width: it may reach past the
    step, whose length only says where the event goes on)."""
    n = scd_width(data, at, ds)
    return {'at': at, 'key': ('scd', data[at]), 'b': bytes(data[at:at + n]), 'ctx': ctx}


def scd_cmds(data, at, end, ds, ctx):
    """An 06's block: run_command_functions runs to the block's end (block_end stops it)."""
    out = []
    while at < end:
        if data[at] == 0:
            out.append({'at': at, 'key': ('scd', 0), 'b': bytes(data[at:at + 1]), 'ctx': ctx})
            break
        out.append(scd_one(data, at, ds, ctx))
        at += len(out[-1]['b'])
    return out


def parse(data, start, ds):
    """An event's steps in order (dicts: at, key, b the bytes, ctx) to the step
    that ends it, and where its bytes end."""
    try:
        return parse_steps(data, start, ds)
    except (IndexError, struct.error):
        raise Reject('runs off the room file')


def parse_steps(data, start, ds):
    out = []
    at, state = start, 0
    while True:
        if at >= len(data):
            raise Reject('runs off the room file')
        op = data[at]
        if op in CTRL and (ds or op not in (0xF4, 0xF5)):
            n = CTRL[op] or data[at + 1]
            out.append({'at': at, 'key': ('vm', 'c', op), 'b': bytes(data[at:at + n]), 'ctx': None})
            if op == 0xFC:
                out.append(scd_one(data, at + 2, ds, 'fc'))
            if op == 0xFF:
                break                               # in any state (room_events_check / 0x205963c)
            at += max(n, 1)
            continue
        if state == 0 and op == 0:
            out.append({'at': at, 'key': ('vm', 0, 0), 'b': b'\x00', 'ctx': None})
            at += 1
            continue
        if state == 0 and op > 9:
            # both machines end the event at a state-0 step past 9 (the DS:
            # 0x20595d4 clears +2; ours: room_events_check's default)
            out.append({'at': at, 'key': ('vm', 0, 'end'), 'b': bytes(data[at:at + 1]), 'ctx': None})
            break
        tab = (S0, S1, S2)[state]
        if op not in tab:
            raise Reject('step %02X in state %d (neither machine goes on from it)' % (op, state))
        n = tab[op] or data[at + 1]
        if state == 1 and op == 0x81:
            if ds:
                n = 2 if data[at + 1] == 0x10 else 10       # 0x2059220
            elif (data[at + 1] & 0xF) == 0:
                n = 2
        out.append({'at': at, 'key': ('vm', state, op), 'b': bytes(data[at:at + n]), 'ctx': None})
        if state == 0 and op == 6:
            b = at + 2
            while b + 2 <= at + n:
                size = struct.unpack_from('<H', data, b)[0]
                if size == 0:
                    break
                out += scd_cmds(data, b + 2, b + size, ds, 'run')
                b += size
        elif state == 0 and op == 7:
            out.append(scd_one(data, at + 2, ds, 'exec'))
        elif state == 0 and op == 8:
            break                                   # the event goes on as another one
        if state == 0 and op == 1:
            state = 1
        elif state == 0 and op in (2, 3):
            state = 2
        elif state == 1 and op in (0x80, 0x8B):
            state = 0
        elif state == 2 and op == 1:
            state = 0
        at += max(n, 1)
    stop = max(c['at'] + len(c['b']) for c in out)
    return out, stop


def event_table(data, table_at):
    """Where each event starts (an event may run on into the next one's bytes), the table's 0 entry ending it."""
    if len(data) < table_at + 4:
        return []
    t = struct.unpack_from('<I', data, table_at)[0]
    if t == 0 or t + 4 > len(data):
        return []
    first = struct.unpack_from('<I', data, t)[0]
    offs = []
    for i in range(first // 4):
        o = struct.unpack_from('<I', data, t + 4 * i)[0]
        if o == 0:
            break
        offs.append(o)
    return [t + o for o in offs]


def table_hash(data):
    """FNV-1a of our room's event offsets (u32 each, from the table): the game
    checks the room it loaded is the one this was made from."""
    t = struct.unpack_from('<I', data, 0x68)[0]
    h = 0x811C9DC5
    for e in event_table(data, 0x68):
        for byte in struct.pack('<I', e - t):
            h = ((h ^ byte) * 0x01000193) & 0xFFFFFFFF
    return h


def chain_cmds(data, at):
    """Every command of a block chain (init / per-update), PC widths."""
    out = []
    while at + 2 <= len(data):
        size = struct.unpack_from('<H', data, at)[0]
        if size == 0:
            break
        p = at + 2
        while p < at + size:
            if data[p] == 0:
                p += 1
                continue
            try:
                n = RR.width(data, p)
            except ValueError:
                break
            out.append(bytes(data[p:p + n]))
            p += n
        at += size
    return out


# ---------------------------------------------------------------------------
# DS look-ups
# ---------------------------------------------------------------------------
ARM9_BASE = 0x2000000
VOICE_GROUPS = 0x21226b8
MSG_GROUPS = 0x211e45c


def arm9(rom):
    with open(rom, 'rb') as f:
        head = f.read(0x40)
        off, size = struct.unpack_from('<I', head, 0x20)[0], struct.unpack_from('<I', head, 0x2C)[0]
        f.seek(off)
        return f.read(size)


def ds_voice(a9, index, group):
    return index + struct.unpack_from('<h', a9, VOICE_GROUPS - ARM9_BASE + 2 * group)[0]


def strm_names(sdat_raw):
    symb = struct.unpack_from('<I', sdat_raw, 0x10)[0]
    s = sdat_raw[symb:]
    lo = struct.unpack_from('<I', s, 8 + 4 * 7)[0]
    out = []
    for i in range(struct.unpack_from('<I', s, lo)[0]):
        o = struct.unpack_from('<I', s, lo + 4 + 4 * i)[0]
        out.append(s[o:s.index(b'\0', o)].decode('latin1')[5:] if o else '')
    return out


def pc_voice_names():
    src = open(os.path.join(HERE, '..', '..', '..', 'src', 'game', 'SoundTables.cpp'), encoding='utf-8').read()
    return [re.findall(r'"([^"]*)"', re.search(r'g_VoiceNameData_Stage%d\[\]\[9\] = \{(.*?)\};' % k, src, re.S).group(1))
            for k in range(5)]


def ds_message_letters(a9, msgdat, stage, room, character, index):
    group = a9[MSG_GROUPS - ARM9_BASE + character * 0xe0 + stage * 0x20 + room]
    goff = struct.unpack_from('<I', msgdat, 4 * group)[0]
    off = struct.unpack_from('<I', msgdat, goff + 4 * index)[0]
    out, at = [], off
    while msgdat[at] != 0 and len(out) < 4000:
        c = msgdat[at]
        if c in (0x03, 0x06):
            at += 2
            continue
        if c < 0x80 and chr(c).isalnum():
            out.append(chr(c).lower())
        at += 1
    return ''.join(out)


def pc_messages(d):
    """Our room's messages as their letters ('' for a blank, timed one)."""
    m = struct.unpack_from('<I', d, 0x74)[0]
    if m == 0 or m + 2 > len(d):
        return []
    first = struct.unpack_from('<H', d, m)[0]
    out = []
    for i in range(first // 2):
        at = m + struct.unpack_from('<H', d, m + 2 * i)[0]
        s = []
        while at < len(d) and d[at] != 0x01 and len(s) < 4000:
            c = d[at]
            if c in (0x03, 0x04, 0x05, 0x06, 0x07):
                at += 2
                continue
            if 0x1D <= c < 0x1D + 26:
                s.append(chr(ord('a') + c - 0x1D))
            elif 0x3D <= c < 0x3D + 26:
                s.append(chr(ord('a') + c - 0x3D))
            elif 0x0C <= c < 0x16:
                s.append(chr(ord('0') + c - 0x0C))
            at += 1
        out.append(''.join(s))
    return out


def cameras(data, at):
    return [data[at + 0x2c * i + 8:at + 0x2c * i + 0x2c] for i in range(data[1])]


def puzzle_events():
    """{(stage ours, room, file): {our event numbers the puzzles take over or lean on}}"""
    import rebirth_puzzles as P
    out = defaultdict(set)
    for (ds_stage, room), spec in P.ROOMS:
        stage = RR.SECOND_COPY.get(ds_stage, ds_stage) - 1
        for who in (0, 1):
            own = spec['own'][who]
            rep = spec.get('replace', {})
            if isinstance(rep, tuple):
                rep = rep[who]
            for k, v in own.items():
                if k != v:
                    out[(stage, room, who)] |= {k, v}
            out[(stage, room, who)] |= set(rep.keys()) | set(rep.values())
    return out


# ---------------------------------------------------------------------------
# one room file
# ---------------------------------------------------------------------------
class Room:
    def __init__(self, ctx, s, stage, room, pl, ds, ours):
        self.ctx, self.s, self.stage, self.room, self.pl = ctx, s, stage, room, pl
        self.ds, self.ours = ds, ours
        self.de, self.pe = event_table(ds, 0x60), event_table(ours, 0x68)
        self.same_cams = cameras(ds, 0x68) == cameras(ours, 0x94)
        # our room's own commands (byte for byte), init + per update + events
        own = set(chain_cmds(ours, struct.unpack_from('<I', ours, 0x60)[0]))
        own |= set(chain_cmds(ours, struct.unpack_from('<I', ours, 0x64)[0]))
        self.scripts = own.copy()           # init + per update alone
        self.dparse, self.pparse = {}, {}
        self.pstop, self.dstop = {}, {}
        for i, a in enumerate(self.pe):
            try:
                self.pparse[i], self.pstop[i] = parse(ours, a, False)
                own |= {c['b'] for c in self.pparse[i]}
            except Reject:
                pass
        for i, a in enumerate(self.de):
            try:
                self.dparse[i], self.dstop[i] = parse(ds, a, True)
            except Reject as e:
                self.dparse[i] = e
        self.own = own
        # who is in each enemy slot: the people are our room's, the enemies the DS's
        self.slots_ours = RS.enemy_slots(ours, False)
        self.slots_ds = RS.enemy_slots(ds, True)
        self.msg_ours = pc_messages(ours)
        self.msg_ds = {}
        for i in range(len(self.msg_ours)):
            try:
                self.msg_ds[i] = ds_message_letters(ctx.a9, ctx.msgdat, RR.SECOND_COPY.get(s, s) - 1, room, pl, i)
            except Exception:
                self.msg_ds[i] = None
        # aligned commands, and the room's DS -> PC sounds
        self.align = {}
        snd = defaultdict(set)
        for i in range(min(len(self.de), len(self.pe))):
            a, b = self.dparse.get(i), self.pparse.get(i)
            if not isinstance(a, list) or b is None:
                continue
            sm = difflib.SequenceMatcher(None, [x['key'] for x in a], [x['key'] for x in b], autojunk=False)
            pairs = {}
            for tag, i1, i2, j1, j2 in sm.get_opcodes():
                if tag == 'equal':
                    for k in range(i2 - i1):
                        pairs[i1 + k] = b[j1 + k]
                        x, y = a[i1 + k]['b'], b[j1 + k]['b']
                        if x[0] == 0x17 and a[i1 + k]['ctx'] and len(y) >= 3:
                            snd[(x[1], x[2])].add((y[1], y[2]))
            self.align[i] = (pairs, sm.ratio())
        self.sounds = {k: next(iter(v)) for k, v in snd.items() if len(v) == 1}

    # who an entity slot is: ('person', side) / ('enemy',) ; Reject when not known or not the same
    def slot(self, n):
        d, o = self.slots_ds.get(n, set()), self.slots_ours.get(n, set())
        dp = {i for i in d if 0x20 <= i < 0x30}
        op = {i for i in o if 0x20 <= i < 0x30}
        if dp or op:
            if dp != op:
                raise Reject('slot %d: the DS has %s, ours %s' % (n, sorted(dp), sorted(op)))
            sides = {KIND[i - 0x20] for i in dp}
            if len(sides) != 1:
                raise Reject('slot %d: men and women' % n)
            return ('person', sides.pop())
        if d:
            return ('enemy',)
        raise Reject('slot %d: no one the DS room places there' % n)


class Ctx:
    def __init__(self, rom, game, overrides):
        from cart import Cart
        cart = Cart(rom)
        self.a9 = arm9(rom)
        self.msgdat = cart.file('data/msgdat.en')
        self.sdat = cart.file('data/sound_data_evil.sdat')
        self.names = strm_names(self.sdat)
        self.pc_names = pc_voice_names()
        self.voices = set()
        self.men, self.women, self.shared, self.pairs = None, None, None, None
        import rebirth_scene_people as SP
        self.men, self.women, self.shared, self.pairs = SP.tables()
        self.move_of = SP.move_of


def check_event(room, i, excluded):
    """(translated bytes, people's moves, events it refers to, flags it sets, flags it uses) or Reject."""
    ctx = room.ctx
    if i in excluded:
        raise Reject('a puzzle of the room takes it over (rebirth_puzzles.py)')
    cmds = room.dparse.get(i)
    if isinstance(cmds, Exception):
        raise Reject('the DS event does not read: %s' % cmds)
    if cmds is None:
        raise Reject('no DS event of that number')
    if i not in room.align:
        raise Reject('our event does not read')
    pairs, ratio = room.align[i]
    if ratio < SIMILAR:
        raise Reject('another event (%d%% of its commands in common with ours)' % int(ratio * 100))
    start, end = room.de[i], room.dstop[i]
    out = bytearray(room.ds[start:end])
    moves, refs, flags, notes = set(), set(), set(), set()
    from_b, from_4 = set(), set()               # the DS's bank 0xB flags, and its own bank 4 ones
    writes = set()                              # the lasting flags it sets / clears (bank, flag, how)
    entity = ('player',)
    nev = min(len(room.de), len(room.pe))

    def put(c, new):
        out[c['at'] - start:c['at'] - start + len(new)] = new

    def event_ref(n):
        if n >= nev:
            raise Reject('starts event %d, which our room has not' % n)
        if n in excluded:
            raise Reject('starts event %d, a puzzle\'s' % n)
        refs.add(n)

    def pc_of(k):
        return pairs.get(k, {}).get('b')

    for k, c in enumerate(cmds):
        b, key = c['b'], c['key']
        pc = pc_of(k)
        if key[0] == 'vm':
            st, op = key[1], key[2]
            if st == 'c':
                if op == 0xF4:
                    # waits for the touch screen to close and the DS's two-screen
                    # switch (0x2143cc0+0xF) to end: here a puzzle screen (the
                    # game's F4, RoomEvents.cpp); the switch has no likeness
                    notes.add('F4')
                continue
            if st == 0:
                if op == 4:
                    if b[1] == 0:
                        entity = ('player',)
                    elif b[1] == 1:
                        entity = room.slot(b[2])
                    elif b not in room.own:
                        raise Reject('model %d.%d, which our events never use' % (b[1], b[2]))
                    else:
                        entity = ('model',)
                elif op == 5:
                    event_ref(b[2])
                elif op == 8:
                    event_ref(b[1])
                continue
            if st == 1:
                if op == 0x81:
                    if (b[1] & 0xF) == 0 and b[1] != 0x10:
                        raise Reject('0x81 %02X is 10 bytes on the DS, 2 on the PC' % b[1])
                    if b[1] == 0x93:
                        tt, ti = struct.unpack_from('<Hh', b, 2)
                        if tt == 1:
                            room.slot(ti)
                        elif tt in (2, 3) and bytes([4, tt, ti & 0xff]) not in room.own:
                            raise Reject('looks at model %d.%d, which our events never use' % (tt, ti))
                elif op in (0x83, 0x84, 0x85):
                    flag = b[6] if op == 0x83 else (b[2] if op == 0x84 else b[3])
                    flags.add(flag)
                    if op != 0x83:
                        number = b[1] if op == 0x84 else b[2]
                        pose = op == 0x84 or b[1] in (1, 7, 8, 9)
                        if entity[0] == 'player':
                            pass
                        elif entity[0] == 'person' and pose:
                            side = entity[1]
                            mv = ctx.move_of(number, side, ctx.men, ctx.women, ctx.shared, ctx.pairs)
                            if mv is None:
                                raise Reject('a person\'s pose %02X with no move' % number)
                            moves.add((side, mv))
                        else:
                            same = pc is not None and pc[0] == op and (pc[1] if op == 0x84 else pc[2]) == number
                            if not same:
                                raise Reject('%s %s %02X: not the PC\'s number' % (
                                    {'person': 'a person\'s', 'enemy': 'an enemy\'s', 'model': 'a model\'s'}[entity[0]],
                                    'pose' if pose else 'move', number))
                continue
            if st == 2:
                if op == 0x08 and b[1] >= 4 and b != pc:
                    raise Reject('state byte +%d (laid out otherwise on the DS)' % b[1])
                if op == 0x0A and b[1] > 5:
                    raise Reject('0x0A %d' % b[1])
                if op == 0x0A and b[1] == 3 and b != pc:
                    # the DS sets a health of its own (0x2058a0c: FUN_02070f28);
                    # the PC's for the same enemy at the same place
                    if pc is None or pc[0] != 0x0A or pc[1] != 3:
                        raise Reject('0x0A 3 (health: the DS computes its own, ours has none here)')
                    put(c, pc)
            continue
        # SCD
        op = b[0]
        if op in DS_ONLY:
            raise Reject('the DS-only command %02X' % op)
        if op in PLAIN:
            continue
        if op in (0x04, 0x05):
            bank, sel = b[1], b[2]
            if bank == 0x0B:
                put(c, bytes([op, 4]) + b[2:])
                flags.add(sel)
                from_b.add(sel)
            elif bank == 4:
                flags.add(sel)
                from_4.add(sel)
            elif not (bank <= 9 or bank in (0x0C, 0x0E)):
                raise Reject('flag bank %X' % bank)
            if op == 0x05 and bank not in KEPT_BANKS:
                writes.add((bank, sel, b[3]))
            continue
        if op == 0x1E:
            if b[1] != 1:
                raise Reject('voice_play %02X' % b[1])
            sid = ds_voice(ctx.a9, b[2], b[3])
            name = ctx.names[sid].upper() if sid < len(ctx.names) else ''
            table = [n.upper() for n in ctx.pc_names[room.stage % 5]]
            pcid = pc[2] | (pc[3] << 8) if pc is not None and pc[0] == 0x1E and len(pc) >= 4 else -1
            if name and 0 <= pcid < len(table) and table[pcid] == name:
                pid = pcid                                  # the same line at the same place (a name the table has twice)
            elif name and name in table:
                pid = table.index(name)
            else:
                pid = 0x8000 | sid
                ctx.voices.add(sid)
            put(c, bytes([0x1E, 1, pid & 0xff, pid >> 8]))
            continue
        if op in PC_VALUES and pc is not None and pc[0] == op and len(pc) == len(b):
            if pc != b:
                put(c, pc)
                notes.add('PC values %02X' % op)
            continue
        if op == 0x17:
            if b[5] == 3:
                raise Reject('sound with the DS\'s own pan (0x17 kind 3)')
            if b[5] > 3:
                raise Reject('sound kind %d' % b[5])
            if (b[1], b[2]) not in room.sounds:
                raise Reject('DS sound %02X %02X: not known in this room' % (b[1], b[2]))
            t, n = room.sounds[(b[1], b[2])]
            if b[5] == 2:
                room.slot(b[6])
                new = bytes([0x17, t, n, b[4], 2, b[6], 0, 0, 0, 0])
            elif b[5] == 1:
                new = bytes([0x17, t, n, b[4], 1, 0, 0, 0, 0, 0])
            else:
                new = bytes([0x17, t, n, b[4], 0, 0]) + b[6:10]
            put(c, new)
            continue
        if op == 0x0B:
            m = b[1]
            if m & 0x40:
                if pc is None or pc[0] != 0x0B or pc[1] != m:
                    raise Reject('system message %02X' % m)
                continue
            n = m & 0x3F
            if n >= len(room.msg_ours):
                raise Reject('message %d, which our room has not' % n)
            d = room.msg_ds.get(n)
            o = room.msg_ours[n]
            if d is not None and d == o:
                continue
            found = [j for j, t in enumerate(room.msg_ours) if d and t == d]
            if len(found) == 1:
                put(c, bytes([0x0B, (m & 0xC0) | found[0]]) + b[2:])
                continue
            if o == '':
                notes.add('message %d blank in ours' % n)
                continue                                        # a timed blank: the same number (guess)
            if d and difflib.SequenceMatcher(None, d, o, autojunk=False).ratio() >= REWORDED:
                notes.add('message %d reworded' % n)
                continue                                        # the DS's rewording of the same message
            raise Reject('message %d: another text in our room' % n)
        if op in CAMERA:
            if room.same_cams or b in room.own:
                continue
            raise Reject('camera command %s, and the DS room\'s cameras are not ours' % b.hex(' '))
        if op == 0x14:
            event_ref(b[3])
            continue
        if op == 0x21:
            room.slot(b[1])
            continue
        if op == 0x33 and b[1] in PLAYER_PROPS:
            continue
        if b in room.own:
            import rebirth_puzzles as P
            for kind, off in P.scan_refs(b, 0, len(b)):
                if kind == 0:
                    event_ref(b[off])
            continue
        raise Reject('command %s: not one our room has' % b.hex(' '))
    if from_b & from_4:
        raise Reject('flags %s of both bank 0xB and bank 4 (one bank here)' % ' '.join('%02X' % f for f in sorted(from_b & from_4)))
    # the flags our own event sets / waits for
    pflags, pwrites = set(), set()
    for c in room.pparse.get(i, []):
        b, key = c['b'], c['key']
        if key == ('vm', 1, 0x83):
            pflags.add(b[6])
        elif key == ('vm', 1, 0x84):
            pflags.add(b[2])
        elif key == ('vm', 1, 0x85):
            pflags.add(b[3])
        elif key[0] == 'scd' and b[0] in (0x04, 0x05) and b[1] == 4:
            pflags.add(b[2])
        if key[0] == 'scd' and b[0] == 0x05 and b[1] not in KEPT_BANKS:
            pwrites.add((b[1], b[2], b[3]))
    return bytes(out), moves, refs, flags, pflags, notes, from_b, from_4, writes, pwrites


def room_choice(room, excluded):
    """{event: (bytes, moves)} to replace, and {event: why kept}."""
    n = min(len(room.de), len(room.pe))
    ok, why = {}, {}
    for i in range(len(room.pe)):
        if i >= len(room.de):
            why[i] = 'the DS room has no event %d' % i
            continue
        try:
            ok[i] = check_event(room, i, excluded)
        except Reject as e:
            why[i] = str(e)
    # identical events need nothing
    same = {i for i in ok if i in room.pstop and ok[i][0] == room.ours[room.pe[i]:room.pstop[i]]}
    # groups: events that start one another or share a completion flag
    parent = list(range(n))

    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    def union(a, b):
        if a < n and b < n:
            parent[find(a)] = find(b)
    users = defaultdict(set)
    for i in range(n):
        if i in ok:
            for r in ok[i][2]:
                union(i, r)
            for f in ok[i][3] | ok[i][4]:
                users[f].add(i)
        else:
            for c in room.pparse.get(i, []):
                b = c['b']
                if c['key'] == ('vm', 1, 0x84):
                    users[b[2]].add(i)
                elif c['key'] == ('vm', 1, 0x85):
                    users[b[3]].add(i)
                elif c['key'] == ('vm', 1, 0x83):
                    users[b[6]].add(i)
                elif c['key'][0] == 'scd' and b[0] in (0x04, 0x05) and b[1] == 4:
                    users[b[2]].add(i)
                elif c['key'] in (('vm', 0, 5),):
                    union(i, b[2])
                elif c['key'] in (('vm', 0, 8),):
                    union(i, b[1])
            dc = room.dparse.get(i)
            if isinstance(dc, list):
                for c in dc:
                    b = c['b']
                    if c['key'] == ('vm', 1, 0x84):
                        users[b[2]].add(i)
                    elif c['key'] == ('vm', 1, 0x85):
                        users[b[3]].add(i)
                    elif c['key'] == ('vm', 1, 0x83):
                        users[b[6]].add(i)
                    elif c['key'][0] == 'scd' and b[0] in (0x04, 0x05) and b[1] in (4, 0x0B):
                        users[b[2]].add(i)
    for f, evs in users.items():
        evs = sorted(evs)
        for e in evs[1:]:
            union(evs[0], e)
    # the flags our own start-up and per-update scripts look at
    script_flags = {b[2] for b in room.scripts if b[0] in (0x04, 0x05) and len(b) >= 3 and b[1] == 4}
    groups = defaultdict(list)
    for i in range(n):
        groups[find(i)].append(i)
    chosen = {}
    for g in groups.values():
        bad = [i for i in g if i not in ok]
        if bad:
            for i in g:
                if i in ok:
                    why[i] = 'goes with event%s %s, kept' % ('s' if len(bad) > 1 else '', ', '.join(map(str, bad)))
            continue
        both = set().union(*(ok[i][6] for i in g)) & set().union(*(ok[i][7] for i in g))
        if both:
            for i in g:
                why[i] = 'the DS\'s flags %s of both bank 0xB and bank 4 in these events (one bank here)' % (
                    ' '.join('%02X' % f for f in sorted(both)))
            continue
        dw = set().union(*(ok[i][8] for i in g))
        pw = set().union(*(ok[i][9] for i in g))
        if dw != pw:
            for i in g:
                why[i] = 'these events set lasting flags other than ours (%s)' % ', '.join(
                    '%s bank %X %02X' % ('DS' if f in dw else 'ours', f[0], f[1]) for f in sorted(dw ^ pw))
            continue
        ds_flags = set().union(*(ok[i][3] for i in g))
        pc_flags = set().union(*(ok[i][4] for i in g))
        clash = (ds_flags ^ pc_flags) & script_flags
        if clash:
            for i in g:
                why[i] = 'its flags differ from ours where our room\'s scripts test them (%s)' % (
                    ', '.join('%02X' % f for f in sorted(clash)))
            continue
        if all(i in same for i in g):
            for i in g:
                why[i] = 'the same as ours'
            continue
        for i in g:
            chosen[i] = ok[i]
    return chosen, why


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    rom, game, overrides = sys.argv[1:]
    ctx = Ctx(rom, game, overrides)
    recs = RS.ds_records(rom)
    arr = RS.arrange_list(overrides)
    excluded = puzzle_events()
    folder = os.path.join(overrides, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    for f in os.listdir(folder):
        if re.fullmatch(r'EV[0-9A-F]{4}\.BIN', f):
            os.remove(os.path.join(folder, f))
    listing, people = [], []
    reasons = Counter()
    notes = Counter()
    totals = Counter()
    rooms_done = 0
    biggest = 0
    for (s, r), lst in sorted(recs.items()):
        if s in (1, 2) and (s + 7, r) in recs:
            continue                                # the stage 8 / 9 copy stands for it
        stage = RS.SECOND_COPY.get(s, s) - 1
        for pl in (0, 1):
            ds = lst[pl] if pl < len(lst) else lst[0]
            if len(ds) < 0x68:
                continue
            try:
                ours, kind = RS.our_room(game, overrides, arr, stage, r, pl)
            except ValueError as e:
                print('stage %d room %02X file %d: %s' % (stage, r, pl, e))
                continue
            if ours is None:
                continue
            room = Room(ctx, s, stage, r, pl, ds, ours)
            if not room.pe:
                continue
            chosen, why = room_choice(room, excluded.get((stage, r, pl), set()))
            title = 'stage %d room %02X file %d (%s, DS %d%02X): %d events, %d the DS\'s' % (
                stage, r, pl, kind, s, r, len(room.pe), len(chosen))
            listing.append(title)
            for i in range(len(room.pe)):
                if i in chosen:
                    b, mv = chosen[i][0], chosen[i][1]
                    listing.append('  event %2d: the DS\'s (%d bytes%s%s)' % (
                        i, len(b), ', people\'s moves ' + ' '.join('%s%d' % ('mw'[sd], m) for sd, m in sorted(mv)) if mv else '',
                        '; ' + ', '.join(sorted(chosen[i][5])) if chosen[i][5] else ''))
                    for nt in chosen[i][5]:
                        notes[re.sub(r'\d+|\b[0-9A-F]{2}\b', '#', nt)] += 1
                    totals['replaced'] += 1
                else:
                    listing.append('  event %2d: ours - %s' % (i, why[i]))
                    reasons[re.sub(r'\d+|[0-9A-F]{2}( [0-9a-f]{2})*', '#', why[i])] += 1
                    totals['kept'] += 1
            if not chosen:
                continue
            rooms_done += 1
            ents, blobs = [], b''
            base = 12 + 8 * len(chosen)
            for i in sorted(chosen):
                b, mv = chosen[i][0], sorted(chosen[i][1])
                # Our engine runs a room's events once before the room has
                # started (game_loop then sets the message flags afresh), the
                # DS's after; our event opens with a yield (FE 00) to sit that
                # update out where the DS's has none, so the DS's own first
                # steps (the opening's "control off", message flag 0x17) would
                # be undone. The DS's event gets our yield in front.
                ours_at = room.pe[i]
                if room.ours[ours_at:ours_at + 2] == b'\xfe\x00' and b[:1] != b'\xfe':
                    b = b'\xfe\x00' + b
                body = b + b'\0' * (-len(b) % 4) + b''.join(struct.pack('<BBH', sd, 0, m) for sd, m in mv)
                ents.append(struct.pack('<BBHI', i, len(mv), len(b), base + len(blobs)))
                blobs += body
                for sd, m in mv:
                    people.append((stage, r, pl, i, sd, m))
            data = struct.pack('<4sHHI', b'RBEV', len(chosen), len(room.pe), table_hash(room.ours)) + b''.join(ents) + blobs
            biggest = max(biggest, len(data))
            open(os.path.join(folder, 'EV%X%02X%d.BIN' % (stage, r, pl)), 'wb').write(data)
    # the people's moves, for rebirth_scene_people.py
    with open(os.path.join(folder, 'RBEVNPC.TXT'), 'w', encoding='utf-8', newline='') as f:
        room = None
        for stage, r, pl, i, sd, m in people:
            if room != (stage, r, pl):
                room = (stage, r, pl)
                f.write('stage %d room %02X file %d\n' % room)
            f.write('  event %2d side %d move %d\n' % (i, sd, m))
    # the DS's own recordings the events play
    if ctx.voices:
        import knife_music as km
        from knife_sounds import Sdat
        sd = Sdat(ctx.sdat)
        for sid in sorted(ctx.voices):
            rate, pcm, _ = km.decode(sd.fat(struct.unpack_from('<H', sd.I, sd.info(7)[sid])[0]))
            km.write(os.path.join(folder, 'RV%03X.WAV' % sid), rate, km.to_u8(pcm), None)
    head = ['%d events of our rooms the DS\'s, %d ours, in %d room files (EVsrrp.BIN); biggest file %d bytes' % (
        totals['replaced'], totals['kept'], rooms_done, biggest),
        'DS recordings (RVnnn.WAV): %s' % (' '.join(ctx.names[s] for s in sorted(ctx.voices)) or 'none'),
        'taken with (counts of events):'] + ['  %5d  %s' % (n, k) for k, n in notes.most_common()] + [
        'why ours (counts, numbers as #):'] + ['  %5d  %s' % (n, k) for k, n in reasons.most_common()] + ['']
    out = os.path.join(RESEARCH, 'DS_Rebirth', 'DS_EVENTS_list.txt')
    if os.path.isdir(os.path.dirname(out)):
        open(out, 'w', encoding='utf-8', newline='').write('\n'.join(head + listing) + '\n')
    print('\n'.join(head))


if __name__ == '__main__':
    main()
