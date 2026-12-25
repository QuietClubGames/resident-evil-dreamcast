"""REBIRTH MODE: close the rooms' messages when Deadly Silence closes them.

    rebirth_message_times.py ROM GAME_USA OVERRIDES_USA

A scene's 0xF7 waits for the voice line AND the message to be done, so a
message's close time is part of the scene's timing. Our rooms' messages close
on the PC's own count (the `01 N` that ends them: N updates after the text,
or a press for `01 00`); the DS's on its own text codes (data/msgdat.en,
read by the DS's message machine, Research/DS_Rebirth/DS_EVENTS.md
"Message close times"):

- 0x2092c04 (SCD 0x0B through 0x20b3084 / 0x2092dd4, 4th argument 0) clears
  the work at 0x213e394, character time +0xA = 2, state +1 = 0;
- 0x2092b2c runs every update (from 0x2072550, after the events of the
  gameplay state 0x2071844), with the update's step +5 = 0x2120224[frame
  mode 0x213b2b4+1] (0x18 at 30 updates a second, 0x0C at 60);
- state 0 (0x2092968) sets the box up: nothing is read that update;
- state 1 (0x20927b0) takes the step off the character clock +0xC and reads
  while it is not above 0: a letter sets the clock to +0xA * 0x18; 01 a new
  line (no time), 02 a new page (ends the update), 03 N the letter time
  +0xA = N, 04 N a colour, 05 N an item's name, 06 N a wait (+0xE = N * 0x18,
  state 2; N = 0 a press: state 2 waits for it, or state 3 with the arrow
  when 02 follows), 07 a question, 00 / FF the end: the message closes that
  update (0x2092ab0 restores the flags and clears bit 0x80 of 0x213ad98+5,
  which the event's 0xF7 waits on);
- state 2 (0x2092744) takes the step off +0xE and goes back to state 1 when
  it is not above 0 (state 1 reads on the next update); state 3 (0x2092698)
  waits for the press, then state 1 and a cleared page.

So `03 0 text 03 1 06 N 00` - the DS's subtitle of a voice line - closes N + 2
updates after the 0x0B; a page more adds its 06 and 2 (the 02 update and the
update it is typed in). This simulates that machine for every message and
writes what ours must do instead, per room file and our message number.

Our message N <-> the DS's: as rebirth_events.py maps the DS's 0x0B (the
same letters - moved where unique -, the same number where ours is a blank
timed one (a guess the numbers support), or the same number reworded).

Rules (what the game does with an entry, Rendering.cpp):
- ours closes on its own and so does the DS's: closed at the DS's update
  (counted from the update it is set, 0) - our own count is not used;
- the DS's waits for a press, ours too: closed K updates after the press that
  ends ours (K the DS's updates from its last press to its close, 1 for
  `06 00 00`); several presses on the DS are its pages, ours have their own;
- the DS's waits for a press, ours closes on its own: when the letters are the
  same, ours waits for the press too (then K); a blank one of ours is left;
- ours waits for a press, the DS's closes on its own: left as ours (all of
  these are blank on our side: the number is a guess there);
- a question (07 / our 08) on either side, or no DS message: ours.

Writes REBIRTH/MTsrrp.BIN (s the stage from 0, rr the room in hex, p the
player file) for each room file with an entry other than 0:
  'RBMT', u8 our room's message count, u8 0, u16 0, u32 FNV-1a of our room's
  message offset table (count u16s, as bytes); per message a u16: 0 ours,
  1..0x7FFF the update (from the set, 0) the DS closes it at, 0x8000 | K:
  wait for a press, close K updates after it.
Research/DS_Rebirth/DS_MESSAGES_list.txt: every message and what was taken.
"""
import difflib
import os
import re
import struct
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import rebirth_events as rev                                   # noqa: E402
import rebirth_scenes as RS                                    # noqa: E402
from cart import Cart                                          # noqa: E402

RESEARCH = os.path.join(HERE, '..', '..', '..', '..', 'Research')
STEP = 0x18             # 0x2120224[1]: the step at 30 updates a second (frame mode 1, the game's)
LIMIT = 0x7FFF


def ds_message_at(a9, msgdat, stage, room, character, index):
    group = a9[rev.MSG_GROUPS - rev.ARM9_BASE + character * 0xe0 + stage * 0x20 + room]
    goff = struct.unpack_from('<I', msgdat, 4 * group)[0]
    return struct.unpack_from('<I', msgdat, goff + 4 * index)[0]


def ds_close(m, at):
    """The DS's message machine from the update the message is set (0).
    (presses, updates from the set - or from the last press - to the close,
    'question' / None)"""
    state, clock, wait, speed = 0, 0, 0, 2
    u, presses = 0, 0
    while u < 20000:
        if state == 0:                          # 0x2092968: the box
            state = 1
        elif state == 1:                        # 0x20927b0
            clock -= STEP
            while clock <= 0:
                b = m[at]
                at += 1
                if b in (0x00, 0xFF):
                    return presses, u, None
                if b == 0x01:                   # a new line
                    continue
                if b == 0x02:                   # a new page: the update ends
                    break
                if b == 0x03:
                    speed = m[at]
                    at += 1
                    continue
                if b == 0x04:
                    at += 1
                    continue
                if b == 0x05:                   # an item's name: its letters (GUESS one letter's time; never in a timed message)
                    at += 1
                    clock = speed * STEP
                    continue
                if b == 0x06:
                    n = m[at]
                    at += 1
                    wait = n * STEP
                    state = 2
                    if n == 0 and m[at] == 0x02:
                        state = 3               # 0x02092e9c peeks the 02: the press with the arrow
                    break
                if b == 0x07:
                    return presses, u, 'question'
                if b in (0x08, 0x09):           # 0x2092ec4 reads an operand; state 1 draws them as letters
                    at += 1
                elif 0x11 <= b <= 0x17:         # a two-byte letter
                    at += 1
                clock = speed * STEP
        elif state == 2:                        # 0x2092744
            if wait == 0:                       # 06 00: the press; state 1 reads on the next update
                presses += 1
                u = 0
                state = 1
            else:
                wait -= STEP
                if wait <= 0:
                    state = 1
        elif state == 3:                        # 0x2092698: the press, state 1, the page cleared
            presses += 1
            u = 0
            state = 1
        u += 1
    raise ValueError('a message that does not end')


def pc_end(d, at):
    """Our message's end: ('timed', N) / ('press',) / ('question',), as
    UpdateMessageDisplay reads it."""
    while at < len(d):
        c = d[at]
        if c == 0x01:
            return ('press',) if d[at + 1] == 0 else ('timed', d[at + 1])
        if c == 0x08:
            return ('question',)
        if c == 0x04 and d[at + 1] == 0:        # a hidden part up to the next 04, then the letter time
            at += 2
            while d[at] != 0x04:
                if d[at] in (0x05, 0x06, 0xF8, 0xF9, 0xFA):
                    at += 1
                at += 1
            at += 2
            continue
        if c in (0x03, 0x04, 0x05, 0x06, 0xF8, 0xF9, 0xFA):
            at += 2
            continue
        at += 1
    return ('question',)


def offsets_hash(d):
    m = struct.unpack_from('<I', d, 0x74)[0]
    count = struct.unpack_from('<H', d, m)[0] // 2
    h = 0x811C9DC5
    for b in d[m:m + 2 * count]:
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return count, h


def ds_for_ours(ours_letters, ds_letters):
    """{our number: the DS's number} - rebirth_events.py's 0x0B mapping, turned round."""
    to_ours = {}
    for n, d in ds_letters.items():
        if n >= len(ours_letters) or d is None:
            continue
        o = ours_letters[n]
        if d == o:
            to_ours[n] = n
            continue
        found = [j for j, t in enumerate(ours_letters) if d and t == d]
        if len(found) == 1:
            to_ours[n] = found[0]
        elif o == '':
            to_ours[n] = n                      # a timed blank: the same number (guess)
        elif d and difflib.SequenceMatcher(None, d, o, autojunk=False).ratio() >= rev.REWORDED:
            to_ours[n] = n
    out = {}
    for k in range(len(ours_letters)):
        js = [n for n, t in to_ours.items() if t == k]
        if k in js:
            out[k] = k
        elif len(js) == 1:
            out[k] = js[0]
    return out


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    rom, game, overrides = sys.argv[1:]
    a9 = rev.arm9(rom)
    msgdat = Cart(rom).file('data/msgdat.en')
    recs = RS.ds_records(rom)
    arr = RS.arrange_list(overrides)
    folder = os.path.join(overrides, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    for f in os.listdir(folder):
        if re.fullmatch(r'MT[0-9A-F]{4}\.BIN', f):
            os.remove(os.path.join(folder, f))
    listing, totals = [], Counter()
    files = 0
    for (s, r), lst in sorted(recs.items()):
        if s in (1, 2) and (s + 7, r) in recs:
            continue                                # the stage 8 / 9 copy stands for it (rebirth_events.py)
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
            if ours is None or len(ours) < 0x78 or struct.unpack_from('<I', ours, 0x74)[0] == 0:
                continue
            letters = rev.pc_messages(ours)
            if not letters:
                continue
            count, h = offsets_hash(ours)
            if count != len(letters) or count > 64:
                continue
            ds_letters = {}
            for i in range(count):
                try:
                    ds_letters[i] = rev.ds_message_letters(a9, msgdat, stage, r, pl, i)
                except Exception:
                    ds_letters[i] = None
            pair = ds_for_ours(letters, ds_letters)
            mbase = struct.unpack_from('<I', ours, 0x74)[0]
            values = []
            listing.append('stage %d room %02X file %d (%s): %d messages' % (stage, r, pl, kind, count))
            for k in range(count):
                at = mbase + struct.unpack_from('<H', ours, mbase + 2 * k)[0]
                end = pc_end(ours, at)
                ours_txt = ('timed %d' % end[1]) if end[0] == 'timed' else end[0]
                v, why = 0, None
                j = pair.get(k)
                if j is None:
                    why = 'no DS message of it'
                else:
                    try:
                        presses, upd, q = ds_close(msgdat, ds_message_at(a9, msgdat, stage, r, pl, j))
                    except (IndexError, ValueError) as e:
                        presses, upd, q = None, None, str(e)
                    if q is not None or presses is None:
                        why = 'the DS\'s is a question' if q == 'question' else 'the DS\'s does not read (%s)' % q
                    elif end[0] == 'question':
                        why = 'ours is a question'
                    elif presses == 0 and end[0] == 'timed':
                        v = upd
                        why = 'the DS closes it at update %d' % upd
                    elif presses == 0:
                        why = 'ours waits for a press, the DS\'s closes at %d (left: blank on ours)' % upd if not letters[k] \
                            else 'ours waits for a press, the DS\'s closes at %d (left)' % upd
                    elif end[0] == 'press':
                        v = 0x8000 | upd
                        why = 'a press, then %d (the DS\'s %d press%s)' % (upd, presses, 'es' if presses > 1 else '')
                    elif letters[k]:
                        v = 0x8000 | upd
                        why = 'the DS waits for a press: so does ours, then %d' % upd
                    else:
                        why = 'the DS\'s waits for a press, ours closes on its own (left: blank on ours)'
                    if j != k:
                        why += ' [the DS\'s message %d]' % j
                if v > LIMIT and not (v & 0x8000):
                    v, why = 0, why + ' - past the limit, left'
                values.append(v)
                totals['timed (the DS\'s update)' if 0 < v < 0x8000 else 'press then K' if v else 'ours'] += 1
                listing.append('  %2d %-9s %-6s %s' % (k, ours_txt, '%04X' % v if v else '-', why))
            if any(values):
                data = struct.pack('<4sBBHI', b'RBMT', count, 0, 0, h) + b''.join(struct.pack('<H', x) for x in values)
                open(os.path.join(folder, 'MT%X%02X%d.BIN' % (stage, r, pl)), 'wb').write(data)
                files += 1
    head = ['%d room files (MTsrrp.BIN); messages: %s' % (files, ', '.join('%s %d' % kv for kv in sorted(totals.items()))),
            'per message: our number, our end (timed N = 01 N), the entry, why', '']
    out = os.path.join(RESEARCH, 'DS_Rebirth', 'DS_MESSAGES_list.txt')
    if os.path.isdir(os.path.dirname(out)):
        open(out, 'w', encoding='utf-8', newline='').write('\n'.join(head + listing) + '\n')
    print(head[0])


if __name__ == '__main__':
    main()
