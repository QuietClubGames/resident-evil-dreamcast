"""REBIRTH MODE's puzzle rooms: what Deadly Silence adds to a room for a puzzle
- its lines in the room's start-up and per-update scripts, the events they
start, the messages those show and the object models they place - lifted
from the DS's rooms for the game to run after the room's own
(Rebirth_PuzzleRoom, RebirthPuzzle.cpp).

    rebirth_puzzles.py ROM GAME_USA OVERRIDES_USA

What each puzzle takes is in Research/DS_Rebirth/REBIRTH_ADDITIONS.md; what
this takes from each room is in ROOMS. Done so far: the six chests (kind 8)
and the grandfather clock (kind 6). For each room record:
- start-up / per update: the top-level `if`s ROOMS names - REBIRTH ones (the
  chest's 0x56; the chest's "still holds its item" bank 0xE tests) and the
  else-parts of `if CLASSIC` (the DS's Rebirth version of the room's own
  lines, run after the room's so the DS's has the last word);
- events: every event those lines start (0x0D create_room_event, 0x12, 0x14)
  and every event those events start (05, 08 and the same commands inside
  their SCD), in the DS's bytes, except the room's own ones (ROOMS own); the
  DS's event step F5 waits while a touch screen is up (RoomEvents.cpp);
- messages: the room messages they show (0x0B, and zones set to show one,
  0x0D/0x12 handler 2), from data/msgdat.en - the DS keeps its text there in
  groups, one per room and character (table 0x211e45c, 0x2092c04) - put
  into the PC's text code;
- 0x56 (the DS's item_model_set) becomes the PC's 0x18; its model slot is 7
  (the game gives it the PC's model of the item when it is seen, else an
  empty model: the DS draws no item in a chest), and 0x35 01 on its slot
  follows it; its room-items flag becomes ours (ROOMS flags: the PC uses
  the DS's low numbers for its own items);
- 0x0B (a message): the DS's word after the message number is the voice to
  play (0x1ff none); the PC reads a mask of message flags to clear there, so
  it becomes 0, as in the PC's own rooms;
- object models: each omodel_set's slot, through the DS's per-room list
  (0x2122c64) to the DS model, converted to the PC's TMD and TIM.
Event and message numbers are the DS's; the game adds its room's event count
and moves the messages to the top of the room's range (relocation list).

Writes REBIRTH/RBPUZ.BIN, the rooms that have a file ("RBPX", u16 rooms,
u16 0, then u8 stage (ours), u8 room each), and for each room PZsRR.BIN
(s the stage from 0, RR the room in hex), its records and models:
  "RBPZ", u16 room records, u16 models,
  per record 12 bytes: u8 stage (ours), u8 room, u8 who (0 Chris, 1 Jill,
    2 both), u8 the item seen in item slot 7 (0: none, a chest's hidden
    item; else the PC's model of it from RBITEMS.BIN), u32 offset, u32 size;
  per model 16 bytes: u32 TMD offset, u32 TMD size, u32 TIM offset, u32 TIM size;
  a record: u16 init chain size, u16 main chain size, u8 events, u8
    messages, u8 object models, u8 relocations, u8 patches, u8 0, then the init chain, the
    main chain (run_command_functions block chains), events (u16 size +
    bytes each), messages (u16 size + bytes each), object models (u8 slot,
    u8 0, u16 model), relocations (u8 kind 0 event / 1 message, u8 where
    0 init / 1 main / 2+n event n, u16 offset), patches (u8 kind, u8 0,
    u16, u16, u16: kind 1 - offset in the room's own per-update script,
    length, 0: an if block the game makes test CLASSIC in Rebirth; kind 2 -
    our event, the record's event that runs in its place, 0; kind 3 - our
    event, the offset of a voice_play in it, the line it plays instead
    (0x8000 | the DS's stream)), each part 2-aligned.
Every voice_play in the records' copies plays the DS's own recording,
REBIRTH/RVnnn.WAV (nnn its sound archive stream, hex; written here): their
numbers are the DS's, not the PC's. The DS's own versions of our events
that speak a line in another recording (its re-recordings) get kind 3
patches, in a record of the room's own if it has none.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cart import Cart, Pack                                     # noqa: E402
from nsbmd import Model                                         # noqa: E402
import costume                                                  # noqa: E402
import rebirth_rooms as rr                                      # noqa: E402

ARM9_BASE = 0x2000000
MODEL_TABLE = 0x2122c64         # per DS stage (0-based): rooms -> u16 global model per slot
MSG_GROUPS = 0x211e45c          # [character * 0xe0 + stage * 0x20 + room] -> msgdat group
ITEM_SLOT = 7                   # the hidden item's model slot (an empty model)
# DS models drawn see-through on the DS (room 411's sprinkler spray, ro_spr):
# their faces are marked semi-transparent (the PC's ABE bit, as FUN_00473e40
# marks the heliport's and the tiger's jewel's)
SEE_THROUGH = {280}
# The chests' room-items flags: the DS's 1..6 are free in its rooms but taken
# by the PC's items; these are used by no item of the PC's rooms, our Arrange
# rooms or the DS's records (checked over all of them). RebirthPuzzle.cpp has
# the same list.
CHEST_FLAGS = (237, 238, 241, 249, 231, 254)
CLOCK_FLAG = 227                # the clock's shells: the DS's flag 0 is room 116/616's shotgun
# The DS's voice_play (0x1E, 0x20b2a2c) plays sound archive stream
# (its third byte) + this table[its fourth byte]; the records' copies play
# REBIRTH/RVnnn.WAV (nnn the stream, hex) instead: id 0x8000 | stream.
VOICE_GROUPS = 0x21226b8
VOICES = set()                  # the streams the records play


def ds_voice(a9, index, group):
    return index + struct.unpack_from('<h', a9, VOICE_GROUPS - ARM9_BASE + 2 * group)[0]


REBIRTH = b'\x04\x05\x2e\x00'
CLASSIC = b'\x04\x05\x2e\x01'

# What each puzzle room takes (REBIRTH_ADDITIONS.md), by (DS stage, room):
#   init / main: 'reb56' the top-level ifs testing REBIRTH first that hold a
#     0x56; 'rebE' the top-level ifs testing REBIRTH and bank 0xE; 'reb' every
#     top-level if testing REBIRTH first without a 0x55/0x56; 'classic_else'
#     the else-part of each top-level `if CLASSIC` (the DS's Rebirth version of
#     the room's own lines, run after them so that it has the last word);
#   own: per character, the DS's events that are the room's own -> its number
#     in our room (same steps; the DS's copy only adds its voice and message
#     bits); models: place the DS's object models (the clock's lines re-place
#     the room's own clock, slot 2, which our room has); need56: the room
#     has no record without its 0x56; suppress: the room's own per-update
#     lines the DS keeps to Classic (in `if CLASSIC`) are skipped in Rebirth;
#     drop_main: our room's own per-update ifs the DS left out (their tests
#     and first command), skipped in Rebirth too; 'ds_only' takes the DS's
#     top-level ifs that our room does not have; init_extra: commands after
#     the start-up lines (undoing what our room's start-up does that the
#     DS's keeps to Classic); lines: the DS's start-up commands that begin
#     with these bytes, copied as they are; replace: our event -> the DS's
#     event that takes its place in Rebirth;
#   sounds: a DS sfx_3d_play (its own sound numbers) -> the PC's for the same thing;
#   flags: the 0x56's room-items flag -> ours; show: the 0x56's item is seen
#     (the PC's model of it in the item slot), else it is hidden (a chest's).
CHEST = dict(init=('reb56',), main=('rebE',), own=({}, {}), models=True, flags={n: CHEST_FLAGS[n - 1] for n in range(1, 7)}, show=False)
CLOCK = dict(init=('reb56', 'classic_else'), main=('classic_else',), own=({5: 5}, {20: 20}), models=False,
             flags={0: CLOCK_FLAG}, show=True)
SCALE = dict(init=('reb',), main=('reb',), own=({}, {}), models=False, flags={}, show=False,
             need56=False, suppress=True)
CANDLES = dict(init=('reb', 'classic_else'), main=('reb',), own=({3: 3}, {3: 3}), models=True, flags={},
               show=False, need56=False)
# Room 411 also has the number lock (kind 4): its spot (slot 2) runs the
# DS's event 10, which in Rebirth asks (event 16) and opens the lock (17);
# its Classic branch, event 15, is our room's own event 10.
VALVE = dict(init=('reb',), main=('ds_only',), own=({3: 3, 4: 4, 13: 13, 15: 10}, {3: 3, 4: 4, 13: 13, 15: 10}),
             models=True, flags={}, lines=(bytes.fromhex('0d 02'),),
             show=False, need56=False, drop_main=(bytes.fromhex('04 00 23 01 12 01 09 81 09 00 01'),),
             init_extra=bytes.fromhex('05 04 19 01'))      # the DS sets bank 4 0x19 at start-up in Classic only
SWORD = dict(init=('reb', 'classic_else'), main=('reb',), own=({}, {}), models=True, flags={},
             show=False, need56=False, suppress=True)
# The number pad (kind 1): the DS's room is the Director's Cut's, whose pad
# spot (slot 4) runs event 5 (the pad; solved sets bank 0 0x21, which arms
# the door) where ours shows a message: the DS's line for that slot.
# The five switches (kind 5): the DS's event 3 (the switch's prompt; in
# Rebirth it opens the switches, event 10) runs in place of ours, which is
# reached from the room's own events 0 and 2.
SWITCHES = dict(init=(), main=(), own=({4: 4, 5: 5}, {4: 4, 5: 5}), models=False, flags={}, show=False,
                need56=False, replace={3: 3})
# Room 70C: the grave (kind 0xA, Chris) - the DS's Rebirth start-up is the
# else of its CLASSIC test (its grave model in slot 1, the grave's spot ->
# event 14) - and the record (kind 0xF): the piano's spot (slot 2) runs DS
# event 17, Classic -> our event 1 (the piano), Rebirth -> 18 (the record).
GRAVE = dict(init=('classic_else', 'reb'), main=('reb',), own=({1: 1}, {1: 1}), models=True, flags={}, show=False,
             need56=False, lines=(bytes.fromhex('0d 02'),))     # the piano's spot: Chris's event 17 -> the record (18)
# Richard's CPR (kind 0xC), room 20D: the DS's main runs it from the else of
# a CLASSIC test nested in the room's own ifs (Chris event 13 -> 15, Jill
# 10 -> 12) where our room runs its own event (Chris 0, Jill 1).
CPR = dict(init=(), main=(), own=({}, {}), models=False, flags={}, show=False, need56=False,
           replace=({0: 13}, {1: 10}))     # where ours runs Richard's death, the DS runs the CPR
# Darts (kind 0xE), room 509 (Chris): the DS's Rebirth start-up (the iron
# plates, the magnum on them, the board's spot -> event 2 -> the darts);
# the magnum's room-items flag 7 is taken in the PC's rooms: 253 is free.
DARTS = dict(init=('reb56', 'reb'), main=('reb',), own=({}, {}), models=True, flags={7: 253}, show=True,
             need56=False)
PAD = dict(init=(), main=(), own=({}, {}), models=False, flags={}, show=False, need56=False,
           lines=(bytes.fromhex('0d 04'),))
# The power ladder (kind 7), rooms 50F and 511: the DS's event 0 (the
# switch's question; in Rebirth its yes opens the ladder - 50F event 5,
# 511 event 14) runs in place of ours. 50F's ladder solved runs the room's
# own events 1 / 2's steps (DS event 2 = ours); 511's runs the DS's event 1
# (it sets bank 0 0x2D itself, where ours is set by our event 0) and 13. The
# DS's own sound number in that event 1 becomes the PC's for the same switch
# (our event 1's).
POWER_50F = dict(init=(), main=(), own=({1: 1, 2: 2}, {1: 1, 2: 2}), models=False, flags={}, show=False,
                 need56=False, replace={0: 0})
POWER_511 = dict(init=(), main=(), own=({}, {}), models=False, flags={}, show=False, need56=False,
                 replace={0: 0}, sounds={bytes.fromhex('17 06 a0 00 00 01 00 00 00 00'):
                                         bytes.fromhex('17 02 17 00 01 00 00 00 00 00')})
ROOMS = [((1, 0x00), CHEST), ((6, 0x00), CHEST), ((1, 0x18), CHEST), ((6, 0x18), CHEST), ((4, 0x03), CHEST),
         ((3, 0x0e), CHEST), ((5, 0x02), CHEST), ((5, 0x0e), CHEST),
         ((1, 0x05), CLOCK), ((6, 0x05), CLOCK),
         ((2, 0x05), SCALE), ((7, 0x05), SCALE),
         ((7, 0x15), CANDLES),
         ((4, 0x11), VALVE),
         ((7, 0x16), SWORD),
         ((4, 0x08), PAD),
         ((5, 0x04), SWITCHES),
         ((7, 0x0c), GRAVE),
         ((2, 0x0d), CPR),
         ((5, 0x09), DARTS),
         ((5, 0x0f), POWER_50F), ((5, 0x11), POWER_511)]


def arm9(rom):
    """The DS program as loaded at 0x2000000 (the cartridge header's ARM9 offset and size)."""
    with open(rom, 'rb') as f:
        head = f.read(0x40)
        off, size = struct.unpack_from('<I', head, 0x20)[0], struct.unpack_from('<I', head, 0x2C)[0]
        f.seek(off)
        return f.read(size)


def u32(b, at):
    return struct.unpack_from('<I', b, at)[0]


def u16(b, at):
    return struct.unpack_from('<H', b, at)[0]


def scd_commands(data, at, end):
    """(offset, length) of each command from at to end."""
    out = []
    while at < end:
        n = rr.width(data, at)
        out.append((at, n))
        at += n
    return out


def top_ifs(data, at, end):
    """The top-level `if` blocks between at and end: (start, end, else start, else end)
    (the else range empty when there is none). An if's jump lands after its
    end_if, or after an else (02 K), whose part runs K bytes from the else."""
    out = []
    while at < end:
        op = data[at]
        if op == 0x01:
            region = at + data[at + 1] + 2
            if data[region - 2] == 0x02:
                else_end = region - 2 + data[region - 1]
                out.append((at, region, region, else_end))
                at = else_end
            else:
                out.append((at, region, region, region))
                at = region
        elif op == 0x00:
            at += 1
        else:
            at += rr.width(data, at)
    return out


def chain_blocks(data, at):
    """A block chain (u16 size including itself, commands ... , u16 0): (start, end) of each block's commands."""
    out = []
    while True:
        size = struct.unpack_from('<H', data, at)[0]
        if size == 0:
            return out
        out.append((at + 2, at + size))
        at += size


def as_chain(parts):
    body = b''.join(parts)
    if not body:
        return b'\x00\x00'
    body += b'\x00' * (len(body) & 1)
    return struct.pack('<H', len(body) + 2) + body + b'\x00\x00'


def scan_refs(data, start, end):
    """Event and message references in SCD bytes: [(kind, offset)], kind 0 event, 1 message."""
    refs = []
    for at, n in scd_commands(data, start, end):
        op = data[at]
        if op == 0x0D and (data[at + 10] == 9 or (data[at + 10] == 0 and data[at + 12] == 9)):
            # room_action_set, create_room_event (or set off, to be armed as one later)
            refs.append((0, at + 14))
        elif op == 0x12 and data[at + 2] == 9:         # room_action_reset to create_room_event
            refs.append((0, at + 6))
        elif op == 0x14:                               # scd_event_create
            refs.append((0, at + 3))
        elif op == 0x0B and (data[at + 1] & 0x40) == 0:   # a room message
            refs.append((1, at + 1))
        elif op == 0x12 and data[at + 2] == 2 and (data[at + 4] & 0x40) == 0:   # a zone set to show a message
            refs.append((1, at + 4))
        elif op == 0x0D and data[at + 10] == 2 and (data[at + 12] & 0x40) == 0:
            refs.append((1, at + 12))
    return refs


CTRL = {0xF4: 1, 0xF5: 1, 0xF6: 1, 0xF7: 1, 0xF8: 4, 0xF9: 3, 0xFA: 4, 0xFB: 1, 0xFC: 0, 0xFD: 1, 0xFE: 1, 0xFF: 1}
S0 = {0: 1, 1: 1, 2: 1, 3: 1, 4: 3, 5: 4, 6: 0, 7: 0, 8: 2, 9: 2}
S1 = {0: 1, 0x80: 1, 0x81: 10, 0x82: 1, 0x83: 7, 0x84: 4, 0x85: 4, 0x86: 1, 0x87: 4, 0x88: 4, 0x89: 2, 0x8A: 2, 0x8B: 1}
S2 = {0: 1, 1: 1, 2: 1, 3: 1, 4: 1, 5: 4, 6: 4, 7: 8, 8: 3, 9: 2, 0xA: 4, 0xB: 8}


def event_refs(ev, spans=None):
    """References inside an event's bytes (offsets into ev); the SCD runs
    inside it (start, end) are added to spans when given."""
    refs = []
    at, state = 0, 0
    while at < len(ev):
        op = ev[at]
        if op in CTRL:
            n = CTRL[op] or ev[at + 1]
        else:
            tab = (S0, S1, S2)[state]
            if op not in tab:
                raise ValueError('event step %02x (state %d) at %#x' % (op, state, at))
            n = tab[op] or ev[at + 1]
            if state == 1 and op == 0x81 and (ev[at + 1] & 0xF) == 0:
                n = 2
        if state == 0 and op == 5:
            refs.append((0, at + 2))
        elif state == 0 and op == 8:
            refs.append((0, at + 1))
        elif state == 0 and op in (6, 7):
            body = at + (4 if op == 6 else 2)
            # the SCD inside runs to its block_end
            stop = body
            while stop < at + n and ev[stop] != 0:
                stop += rr.width(ev, stop)
            refs += scan_refs(ev, body, stop)
            if spans is not None:
                spans.append((body, stop))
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
    return refs


def events_of(rec):
    t = u32(rec, 0x58 + 8)                              # DS +0x60
    if t + 4 > len(rec):                                # the table would start at the file's end: no events
        return []
    first = u32(rec, t)
    if first == 0 or first % 4 or t + first > len(rec):  # not a table of offsets (Arrange's room 400 has none)
        return []
    offs = [u32(rec, t + 4 * i) for i in range(first // 4)]
    ends = sorted(set(offs + [len(rec) - t]))
    return [rec[t + o:t + min(e for e in ends if e > o)] for o in offs]


# ---------------------------------------------------------------------------
# text
# ---------------------------------------------------------------------------
def pc_char(c):
    if ord('A') <= c <= ord('Z'):
        return c - ord('A') + 0x1D
    if ord('a') <= c <= ord('z'):
        return c - ord('a') + 0x3D
    if ord('0') <= c <= ord('9'):
        return c - ord('0') + 0x0C
    table = {' ': 0x00, '!': 0x1A, '"': 0x19, ',': 0x18, '.': 0x79, ':': 0x16, ';': 0x17, '?': 0x1B,
             "'": 0x3A, '(': 0x37, ')': 0x39, '-': 0x3B, '/': 0x38}
    if chr(c) in table:
        return table[chr(c)]
    raise ValueError('no PC glyph for %r' % chr(c))


def pc_text(ds):
    """DS message bytes -> the PC's: 03 n speed -> 04 n (0 -> 1), 01 line -> 02, 07 yes/no -> 08, 00 end -> 01 00."""
    out = bytearray()
    dismiss = 0
    i = 0
    while i < len(ds):
        c = ds[i]
        if c == 0x00:
            out += bytes([0x01, dismiss])
            return bytes(out)
        if c == 0x06:                   # closes itself after N frames: the PC's byte after its end
            dismiss = ds[i + 1]
            i += 2
            continue
        if c == 0x03:
            # the DS's speed 0 is its fastest; the PC's 04 00 instead shows the
            # text up to the next 04 at once (Rendering.cpp, message state
            # case 4), which a DS message never has: speed 1, the PC's fastest
            out += bytes([0x04, max(1, ds[i + 1])])
            i += 2
        elif c == 0x01:
            out.append(0x02)
            i += 1
        elif c == 0x07:
            out.append(0x08)
            i += 1
        elif c == 0x02:                 # next page: the PC's page break, waiting (operand 0)
            out += b'\x03\x00'
            i += 1
        elif c == 0x12 and i + 1 < len(ds) and ds[i + 1] == 0x36:   # the DS's apostrophe (12 36)
            out.append(pc_char(ord("'")))
            i += 2
        elif c == 0x85:                 # the DS's ellipsis: the PC's own copies of these lines end in its 0x79
            out.append(0x79)
            i += 1
        elif 0x20 <= c < 0x7f:
            try:
                out.append(pc_char(c))
            except ValueError:
                out.append(0x1B)        # '?', as the PC's STR does
            i += 1
        else:
            print('  (DS text code %02x left out of %r)' % (c, ds[:40]))
            i += 1
    raise ValueError('DS text without an end')


def ds_message(a9, msgdat, stage, room, character, index):
    group = a9[MSG_GROUPS - ARM9_BASE + character * 0xe0 + stage * 0x20 + room]
    goff = u32(msgdat, 4 * group)
    off = u32(msgdat, goff + 4 * index)
    end = off
    while msgdat[end] != 0:
        end += 2 if msgdat[end] in (0x03, 0x06) else 1      # codes with an operand
    return msgdat[off:end + 1]


# ---------------------------------------------------------------------------
# models
# ---------------------------------------------------------------------------
def object_model(model):
    """A DS model -> (TMD, TIM) as one PC object, in the model's own space."""
    world, triangles = model.triangles(allow_scale=True, allow_rotate=True)
    verts, normals, prims, vk, nk = [], [], [], {}, {}
    for material, corners in triangles:
        out = []
        for n, pos, normal, st in corners:
            w = world.get(n, (0, 0, 0))
            p = tuple(costume.clamp16(c) for c in costume.to_pc(tuple(pos[k] + w[k] for k in range(3))))
            q = (costume.clamp16(normal[0] * 4096), costume.clamp16(-normal[1] * 4096), costume.clamp16(-normal[2] * 4096))
            if p not in vk:
                vk[p] = len(verts)
                verts.append(p)
            if q not in nk:
                nk[q] = len(normals)
                normals.append(q)
            out.append(((nk[q], vk[p]), costume.texel(model, material, st)))
        page = costume.page_of(model, material)
        prims.append((tuple(c for c, uv in out), tuple(uv for c, uv in out), costume.CBA[page], costume.TSB[page]))
    from PIL import Image
    pages = []
    for img in costume.ds_pages(model):
        page = Image.new('RGBA', (128, 256), (0, 0, 0, 0))
        if img is not None:
            page.paste(img.crop((0, 0, min(128, img.width), min(256, img.height))), (0, 0))
        pages.append(page)
    return costume.write_tmd([(verts, normals, prims)]), costume.write_tim(pages)


def see_through(tmd):
    """Every face of a write_tmd model semi-transparent (code 0x34 -> 0x36)."""
    tmd = bytearray(tmd)
    nobj = struct.unpack_from('<I', tmd, 8)[0]
    for o in range(nobj):
        prims, count = struct.unpack_from('<2I', tmd, 12 + 28 * o + 16)
        for k in range(count):
            at = 12 + prims + 28 * k
            if tmd[at + 3] == 0x34:
                tmd[at + 3] = 0x36
    return bytes(tmd)


def room_models(a9, stage, room, slots):
    table = u32(a9, MODEL_TABLE - ARM9_BASE + 4 * stage)
    rooms = u32(a9, table - ARM9_BASE + 4 * room)
    return {s: struct.unpack_from('<H', a9, rooms - ARM9_BASE + 2 * s)[0] for s in slots}


# ---------------------------------------------------------------------------
def pick(rec, chain_at, kinds, ours_script=None):
    """The (start, end) runs a room script contributes, by kind (ROOMS)."""
    parts = []
    for start, end in chain_blocks(rec, chain_at):
        for s, e, es, ee in top_ifs(rec, start, end):
            conds = rec[s + 2:e]
            body = ops_in(rec, s + 2, ee)
            if 'reb56' in kinds and conds[0:4] == REBIRTH and any(rec[a] == 0x56 for a in body):
                parts.append((s, ee))
            elif 'rebE' in kinds and conds[0:4] == REBIRTH and any(rec[a] == 0x04 and rec[a + 1] == 0x0E for a in body):
                parts.append((s, ee))
            elif 'reb' in kinds and conds[0:4] == REBIRTH and not any(rec[a] in (0x55, 0x56) for a in body):
                parts.append((s, ee))
            elif 'classic_else' in kinds and conds[0:4] == CLASSIC and rec[s + 6] not in rr.COND and es < ee:
                parts.append((es, ee))
            elif ('ds_only' in kinds and ours_script is not None and conds[0:4] not in (REBIRTH, CLASSIC)
                  and rec[s:ee] not in ours_script and not any(rec[a] in (0x55, 0x56) for a in body)):
                parts.append((s, ee))
    return parts


def classic_only(rec, chain_at):
    """The ifs (with their elses) inside the if-part of each top-level `if
    CLASSIC` whose only test that is: the room's own lines the DS keeps out
    of Rebirth."""
    out = []
    for start, end in chain_blocks(rec, chain_at):
        for s, e, es, ee in top_ifs(rec, start, end):
            if rec[s + 2:s + 6] == CLASSIC and rec[s + 6] not in rr.COND:
                for s2, e2, es2, ee2 in top_ifs(rec, s + 6, e - 2):
                    out.append(rec[s2:ee2])
    return out


def our_room(game, overrides, stage, room, who):
    """The room file a Rebirth game loads (rebirth_scenes.our_room: the Arrange
    room the file list names, rebuilt on the room its patch names - or, for the
    rooms REBIRTH/VIEWS.TXT names, the Director's Cut's normal room or the PC's
    own - else the GOG room).
    Until 1 Dec 2026 this read ARRANGE/FILES.TXT by itself and took only its
    "name>other" lines, rebuilding every patch on the room of the SAME name:
    a whole Arrange room file (a plain line) was missed and a Jill room read
    from the shared patch was rebuilt on the wrong room."""
    import rebirth_scenes as RS
    data, _ = RS.our_room(game, overrides, RS.arrange_list(overrides), stage, room, who)
    if data is None:
        raise SystemExit('no room file for stage %d room %02X player %d' % (stage + 1, room, who))
    return data


def ops_in(data, start, end):
    """Every command from start to end, into ifs and elses."""
    out = []
    at = start
    while at < end:
        if data[at] == 0x00:
            at += 1
            continue
        n = rr.width(data, at)
        out.append(at)
        at += n
    return out


def room_record(rec, spec, a9, msgdat, ds_stage, room, character, model_ids, ours=None):
    def script_of(off):
        if ours is None:
            return None
        at = u32(ours, off)
        stop = at
        while u16(ours, stop):
            stop += u16(ours, stop)
        return ours[at:stop]
    replace = spec.get('replace', {})
    if isinstance(replace, tuple):                  # per character
        replace = replace[character]
    init_parts = pick(rec, u32(rec, 0x58), spec['init'], script_of(0x60))
    for prefix in spec.get('lines', ()):
        # one of the DS's own start-up lines, as it is (it has the last word)
        found = [(a, a + rr.width(rec, a)) for st, en in chain_blocks(rec, u32(rec, 0x58))
                 for a in ops_in(rec, st, en) if rec[a:a + len(prefix)] == prefix]
        if len(found) != 1:
            raise ValueError('DS line %s: %d found' % (prefix.hex(' '), len(found)))
        init_parts.append(found[0])
    main_parts = pick(rec, u32(rec, 0x5C), spec['main'], script_of(0x64))
    if spec.get('need56', True) and not any(rec[a] == 0x56 for s, e in init_parts for a in ops_in(rec, s, e)):
        return None
    if not init_parts and not main_parts and not replace:
        return None
    own = spec['own'][character]
    events = events_of(rec)
    # the events reached (the room's own ones stay its own)
    want, todo = [], []
    for kind, off in [r for s, e in init_parts + main_parts for r in scan_refs(rec, s, e)]:
        if kind == 0:
            todo.append(rec[off])
    todo += list(replace.values())
    while todo:
        n = todo.pop()
        if n in want or n in own:
            continue
        want.append(n)
        for kind, off in event_refs(events[n]):
            if kind == 0:
                todo.append(events[n][off])
    want.sort()
    ev_index = {n: i for i, n in enumerate(want)}
    msgs = []

    def message(idx):
        if idx not in msgs:
            msgs.append(idx)
        return msgs.index(idx)
    relocs = []

    def fix(data, refs, where):
        data = bytearray(data)
        for kind, off in refs:
            if kind == 0:
                if data[off] in own:
                    data[off] = own[data[off]]
                    continue
                data[off] = ev_index[data[off]]
            else:
                data[off] = (data[off] & 0xC0) | message(data[off] & 0x3F)
            relocs.append((kind, where, off))
        return bytes(data)
    # the 0x56 (the DS's item_model_set) -> the PC's 0x18 in item slot 7, its
    # flag ours; 0x35 01 (item model shown/hidden) on its slot -> slot 7
    item_slots, item = set(), 0
    for s, e in init_parts:
        for a in ops_in(rec, s, e):
            if rec[a] == 0x56:
                item_slots.add(rec[a + 12])
                item = rec[a + 10]

    def convert(data, spans):
        data = bytearray(data)
        for s, e in spans:
            for at in ops_in(data, s, e):
                if data[at] == 0x56:
                    data[at] = 0x18
                    data[at + 12] = ITEM_SLOT
                    data[at + 0x16] = spec['flags'].get(data[at + 0x16], data[at + 0x16])
                elif data[at] == 0x35 and data[at + 1] == 0x01 and data[at + 2] in item_slots:
                    data[at + 2] = ITEM_SLOT
                elif data[at] == 0x1E:
                    sid = ds_voice(a9, data[at + 2], data[at + 3])
                    VOICES.add(sid)
                    data[at + 2], data[at + 3] = sid & 0xff, 0x80 | (sid >> 8)
                elif data[at] == 0x17 and bytes(data[at:at + 10]) in spec.get('sounds', {}):
                    data[at:at + 10] = spec['sounds'][bytes(data[at:at + 10])]
                elif data[at] == 0x0B:
                    # the DS's word after a message is its voice (0x1ff none);
                    # the PC's is a mask of message flags to clear: none
                    data[at + 2] = data[at + 3] = 0
        return bytes(data)
    init = b''.join(rec[s:e] for s, e in init_parts) + spec.get('init_extra', b'')
    init = convert(init, [(0, len(init))])
    init = fix(init, scan_refs(init, 0, len(init)), 0)
    main = b''.join(rec[s:e] for s, e in main_parts)
    main = convert(main, [(0, len(main))])
    main = fix(main, scan_refs(main, 0, len(main)), 1)
    ev_bytes = []
    for i, n in enumerate(want):
        spans = []
        refs = event_refs(events[n], spans)
        ev_bytes.append(fix(convert(events[n], spans), refs, 2 + i))
    texts = [pc_text(ds_message(a9, msgdat, ds_stage - 1, room, character, idx)) for idx in msgs]
    # chain offsets: the relocations are within the bare commands; the chain adds 2
    init_chain, main_chain = as_chain([init]), as_chain([main] if main else [])
    relocs = [(k, w, o + 2 if w < 2 else o) for k, w, o in relocs]
    # object models the lines place
    slots = sorted({rec[a + 1] & 0x3f for s, e in init_parts for a in ops_in(rec, s, e) if rec[a] == 0x1F})
    models = []
    if slots and spec['models']:
        globals_ = room_models(a9, ds_stage - 1, room, slots)
        for s in slots:
            g = globals_[s]
            if g not in model_ids:
                model_ids.append(g)
            models.append((s, model_ids.index(g)))
    # the room's own lines the DS keeps to Classic: their if made to test
    # CLASSIC (false in Rebirth: the game jumps past the whole block)
    patches = []
    for prefix in spec.get('drop_main', ()) if ours is not None else ():
        main_ours = u32(ours, 0x64)
        stop = main_ours
        while u16(ours, stop):
            stop += u16(ours, stop)
        for st, en in chain_blocks(ours, main_ours):
            for s0, e0, es0, ee0 in top_ifs(ours, st, en):
                if ours[s0 + 2:s0 + 2 + len(prefix)] == prefix:
                    patches.append((1, s0 - main_ours, ee0 - s0))
    # our events that run the DS's instead in Rebirth (its table entry swapped)
    for mine, theirs in replace.items():
        patches.append((2, mine, ev_index[theirs]))
    if spec.get('suppress') and ours is not None:
        main_ours = u32(ours, 0x64)
        stop = main_ours
        while u16(ours, stop):
            stop += u16(ours, stop)
        for blk in classic_only(rec, u32(rec, 0x5C)):
            at = ours.find(blk, main_ours, stop)
            if at < 0:
                print('  (Classic-only lines not in our room: %s)' % blk[:16].hex(' '))
                continue
            if len(blk) - 2 > 255:
                raise ValueError('Classic-only block too long')
            patches.append((1, at - main_ours, len(blk)))
    return init_chain, main_chain, ev_bytes, texts, models, relocs, want, msgs, (item if spec['show'] else 0), patches


def pad2(b):
    return b + b'\x00' * (len(b) & 1)


# ---------------------------------------------------------------------------
# voices
# ---------------------------------------------------------------------------
def strm_names(sdat_raw):
    """The sound archive's stream names, by number."""
    symb = struct.unpack_from('<I', sdat_raw, 0x10)[0]
    s = sdat_raw[symb:]
    lo = struct.unpack_from('<I', s, 8 + 4 * 7)[0]
    out = []
    for i in range(struct.unpack_from('<I', s, lo)[0]):
        o = struct.unpack_from('<I', s, lo + 4 + 4 * i)[0]
        out.append(s[o:s.index(b'\0', o)].decode('latin1')[5:] if o else '')
    return out


def pc_voice_names():
    """The PC's voice file names per voice table (SoundTables.cpp, g_VoiceNameData_StageN)."""
    import re
    src = open(os.path.join(HERE, '..', '..', '..', 'src', 'game', 'SoundTables.cpp'), encoding='utf-8').read()
    return [re.findall(r'"([^"]*)"', re.search(r'g_VoiceNameData_Stage%d\[\]\[9\] = \{(.*?)\};' % k, src, re.S).group(1))
            for k in range(5)]


def voice_lines(ev):
    """(offset, third byte, fourth byte) of each voice_play in an event's SCD; None if the event does not read."""
    spans = []
    try:
        event_refs(ev, spans)
    except (ValueError, IndexError):
        return None
    return [(at, ev[at + 2], ev[at + 3]) for s, e in spans for at, n in scd_commands(ev, s, e) if ev[at] == 0x1E]


def voice_swaps(a9, recs, game, out, names, pc_names):
    """The DS's own versions of our events that speak a line in another
    recording - the same voice lines in the same order, one's name differs
    (the DS's re-recordings, e.g. Jill's own "Barry!" in 513): (stage, room,
    who) -> patches (3, our event, its voice_play's offset, 0x8000 | stream)."""
    swaps = {}
    for (ds_stage, room), lst in sorted(recs.items()):
        stage = rr.SECOND_COPY.get(ds_stage, ds_stage) - 1
        for who, rec in enumerate(lst[:2]):
            if len(rec) < 0x60:
                continue
            try:
                ours = bytearray(our_room(game, out, stage, room, who))
                ds_events = events_of(rec)
            except Exception:                   # no room of ours (or no events) to compare
                continue
            ours[0x60:0x64] = ours[0x68:0x6c]   # our events' table, where events_of reads the DS's
            our_events = events_of(bytes(ours))
            table = pc_names[stage % 5]         # g_StageVoiceNamesTable: stages 5 and 6 use 0 and 1
            for k in range(min(len(ds_events), len(our_events))):
                d, p = voice_lines(ds_events[k]), voice_lines(our_events[k])
                if not d or p is None or len(d) != len(p):
                    continue
                for (_, i, g), (at, lo, hi) in zip(d, p):
                    sid, pid = ds_voice(a9, i, g), lo | (hi << 8)
                    if pid < len(table) and names[sid].upper() != table[pid].upper():
                        VOICES.add(sid)
                        swaps.setdefault((stage, room, who), []).append((3, k, at, 0x8000 | sid))
                        print('DS %d%02X %s event %d: %s -> the DS\'s %s' % (
                            ds_stage, room, ('Chris', 'Jill')[who], k, table[pid], names[sid]))
    return swaps


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    rom, game, out = sys.argv[1:]
    cart = Cart(rom)
    a9 = arm9(rom)
    msgdat = cart.file('data/msgdat.en')
    pack = Pack(cart.file('data/cpac_models.bin'))
    recs = rr.records(rom)
    model_ids = []
    entries = []
    for (ds_stage, room), spec in ROOMS:
        lst = recs.get((ds_stage, room))
        if not lst:
            print('DS %d%02X: no room' % (ds_stage, room))
            continue
        stage = rr.SECOND_COPY.get(ds_stage, ds_stage) - 1
        built = [room_record(rec, spec, a9, msgdat, ds_stage, room, who, model_ids,
                             our_room(game, out, stage, room, who)) for who, rec in enumerate(lst[:2])]
        built = [b for b in built if b is not None]
        stage = rr.SECOND_COPY.get(ds_stage, ds_stage) - 1
        if len(built) == 2 and built[0][:6] == built[1][:6] and built[0][8:] == built[1][8:]:
            built = [built[0]]
        for who, b in enumerate(built):
            entries.append((stage, room, 2 if len(built) == 1 else who, b))
            print('DS %d%02X %s: events %s, messages %s, models %s' % (
                ds_stage, room, ('both', 'Jill')[who] if len(built) == 2 and who else ('both' if len(built) == 1 else 'Chris'),
                b[6], ['%#x' % m for m in b[7]], b[4]) + (', Classic-only blocks %s' % [p[1:] for p in b[9]] if b[9] else ''))
    # the voice lines the DS speaks in another recording: patches on the
    # room's record for that character (a record of their own if it has none)
    sdat_raw = cart.file('data/sound_data_evil.sdat')
    names = strm_names(sdat_raw)
    for (stage, room, who), patches in sorted(voice_swaps(a9, recs, game, out, names, pc_voice_names()).items()):
        mine = [i for i, e in enumerate(entries) if e[0] == stage and e[1] == room and e[2] in (2, who)]
        if mine:
            i = mine[0]
            if entries[i][2] != who:
                raise ValueError('room %d%02X: a voice line for one character in a record for both' % (stage + 1, room))
            st, rm, w, b = entries[i]
            entries[i] = (st, rm, w, b[:9] + (b[9] + patches,))
        else:
            entries.append((stage, room, who, (as_chain([]), as_chain([]), [], [], [], [], [], [], 0, patches)))
    # the models
    model_blobs = []
    for g in model_ids:
        tmd, tim = object_model(Model(pack.entry(0, g)))
        if g in SEE_THROUGH:
            tmd = see_through(tmd)
        model_blobs.append((tmd, tim))
        print('model %d: TMD %d bytes, TIM %d bytes' % (g, len(tmd), len(tim)))
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    rooms = sorted({(stage, room) for stage, room, who, b in entries})
    for stage, room in rooms:
        mine = [e for e in entries if e[0] == stage and e[1] == room]
        used = sorted({m for e in mine for slot, m in e[3][4]})
        data = room_file(mine, [model_blobs[m] for m in used], {m: i for i, m in enumerate(used)})
        name = 'PZ%d%02X.BIN' % (stage, room)
        open(os.path.join(folder, name), 'wb').write(data)
        print('%s: %d records, %d models, %d bytes' % (name, len(mine), len(used), len(data)))
    index = b'RBPX' + struct.pack('<HH', len(rooms), 0) + b''.join(struct.pack('<BB', st, rm) for st, rm in rooms)
    open(os.path.join(folder, 'RBPUZ.BIN'), 'wb').write(index)
    print('RBPUZ.BIN: %d rooms' % len(rooms))
    # the DS's voice lines the records play
    import knife_music as km
    from knife_sounds import Sdat
    sd = Sdat(sdat_raw)
    for sid in sorted(VOICES):
        rate, pcm, _ = km.decode(sd.fat(struct.unpack_from('<H', sd.I, sd.info(7)[sid])[0]))
        km.write(os.path.join(folder, 'RV%03X.WAV' % sid), rate, km.to_u8(pcm), None)
    print('voices: %d (RVnnn.WAV): %s' % (len(VOICES), ' '.join(names[s] for s in sorted(VOICES))))


def room_file(entries, model_blobs, remap):
    """One room's records and the models they use, in the RBPZ form."""
    head = b'RBPZ' + struct.pack('<HH', len(entries), len(model_blobs))
    table_size = 12 * len(entries) + 16 * len(model_blobs)
    body = bytearray()
    base = len(head) + table_size
    rec_table, model_table = b'', b''
    for stage, room, who, (init, main, evs, texts, models, relocs, _, _, item, patches) in entries:
        blob = struct.pack('<HHBBBBBB', len(init), len(main), len(evs), len(texts), len(models), len(relocs), len(patches), 0)
        blob += init + main
        for e in evs:
            blob += struct.pack('<H', len(e)) + pad2(e)
        for t in texts:
            blob += struct.pack('<H', len(t)) + pad2(t)
        for slot, m in models:
            blob += struct.pack('<BBH', slot, 0, remap[m])
        for kind, where, off in relocs:
            blob += struct.pack('<BBH', kind, where, off)
        for p in patches:
            blob += struct.pack('<BBHHH', p[0], 0, p[1], p[2], p[3] if len(p) > 3 else 0)
        blob = pad2(blob) + b'\x00' * (-len(pad2(blob)) & 3)
        rec_table += struct.pack('<BBBBII', stage, room, who, item, base + len(body), len(blob))
        body += blob
    for tmd, tim in model_blobs:
        while len(body) % 4:
            body.append(0)
        to = base + len(body)
        body += tmd
        while len(body) % 4:
            body.append(0)
        io = base + len(body)
        body += tim
        model_table += struct.pack('<4I', to, len(tmd), io, len(tim))
    return head + rec_table + model_table + bytes(body)

if __name__ == '__main__':
    main()
