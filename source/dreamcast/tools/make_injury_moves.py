#!/usr/bin/env python3
"""Make the Injury Movement animations (Game Options' INJURY MOVEMENT) from
Resident Evil 3's player files.

    make_injury_moves.py GAME_USA RE3_PLD OUT_PLAYERS

GAME_USA     the PC game's USA folder (read only: the characters' own
             weapon files give the skeleton header and standing height)
RE3_PLD      RE3's BIO19/DATA/PLD folder ("Get RE2 and RE3 files.bat")
OUT_PLAYERS  dreamcast/overrides/USA/Players

RE3 gives every weapon the same injured moves, so one set per body does
for every gun: Carlos's (PL08) for the men - Chris and Barry, who moves
with Chris's files - and Jill's (PL00) for the women - Jill and Rebecca,
whose files are Jill's. Each becomes Players/INJURYn.EMR, laid out as the
animation half of a weapon file, so Joint_move plays it as it is:

    the EMR: Chris's or Jill's header from W01/W11 (the game uses only
             its frame offset and size), then the frames - 6 shorts
             (root position, speed), 3 shorts of angles per joint
    the EDD: {u16 frame count, u16 offset} per move, then u32 entries
             (frame | 1 << 16: each shown for one game frame)
    u32 the EDD's offset, u32 0 - the two words a weapon file ends with

The moves, in this order (RE3's numbers):
    0 caution walk (3)  1 caution run (4)  2 caution standing (5)
    3 danger walk (6)   4 danger run (7)   5 danger standing (8)
    6 danger walk back (10)
RE3's joints are RE1's fifteen in another order (classic.RE3_TO_RE1),
with the same parents and the same turn numbers, so the angles copy
straight across. The root's height is scaled to the RE1 body (by the
two walks' average height). Each frame's speed x is RE3's own distance
for that frame - RE3 moves its characters by the animation, and the
port's walk and run use it as their speed, so they match RE3.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, 'model'))
import classic  # noqa: E402
import emdtool  # noqa: E402

MOVES = [3, 4, 5, 6, 7, 8, 10]
# (output, RE3 weapon file, its skeleton, the RE1 weapon file for the header and height)
BODIES = [('INJURY0.EMR', 'PL08W01.PLW', 'PL08.PLD', 'W01.EMW'),
          ('INJURY1.EMR', 'PL00W01.PLW', 'PL00.PLD', 'W11.EMW')]


def find(folder, name):
    for f in os.listdir(folder):
        if f.upper() == name.upper():
            return os.path.join(folder, f)
    raise SystemExit('%s is missing from %s' % (name, folder))


def signed12(v):
    v &= 0xFFF
    return v - 4096 if v >= 2048 else v


def make(game, pld, out_dir, out_name, re3_name, skel_name, re1_name):
    m = classic.Model(find(pld, re3_name), 0, find(pld, skel_name))
    if m.names != classic.RE3_TO_RE1:
        raise SystemExit('%s: not the RE3 player skeleton' % re3_name)
    order = [int(n[:2]) for n in m.names]          # RE3 joint -> RE1 joint
    b = open(find(os.path.join(game, 'Players'), re1_name), 'rb').read()
    emr = emdtool.read_emr(b, 0)
    if emr['count'] != 15:
        raise SystemExit('%s: %d joints' % (re1_name, emr['count']))
    edd_at = struct.unpack_from('<I', b, (len(b) & ~3) - 8)[0]
    walk = [emdtool.read_frame(b, 0, emr, e & 0xFFFF) for e in emdtool.read_edd(b, edd_at)[2]]
    re3_walk = [m.frames[i] for i in m.anims[0]]
    ratio = (sum(f['pos'][1] for f in walk) / len(walk)) / (sum(f['pos'][1] for f in re3_walk) / len(re3_walk))

    frames, anims = [], []
    for move in MOVES:
        entries, prev = [], None
        for i in m.anims[move]:
            f = m.frames[i]
            cum = f['speed'][0]
            step = abs(cum - prev) if prev is not None else abs(cum)
            prev = cum
            angles = [None] * 15
            for j in range(15):
                angles[order[j]] = [signed12(a) for a in f['angles'][j]]
            y = int(round(f['pos'][1] * ratio))
            data = struct.pack('<6h', 0, y, 0, min(step, 0x7FFF), 0, 0)
            data += b''.join(struct.pack('<3h', *a) for a in angles)
            data += b'\0' * (emr['size'] - len(data))
            entries.append((1 << 16) | len(frames))
            frames.append(data)
        anims.append(entries)

    head = b[:emr['fo']]
    out = bytearray(head) + b''.join(frames)
    out += b'\0' * (-len(out) & 3)
    edd = len(out)
    out += emdtool.write_edd(anims)
    out += struct.pack('<2I', edd, 0)
    path = os.path.join(out_dir, out_name)
    open(path, 'wb').write(out)
    speeds = []
    for k, a in enumerate(anims):
        d = [struct.unpack_from('<h', frames[e & 0xFFFF], 6)[0] for e in a]
        speeds.append('%d:%d frames %.0f/frame' % (k, len(a), sum(d) / len(d)))
    print('%s: %d bytes, height x%.3f; %s' % (out_name, len(out), ratio, ', '.join(speeds)))


def main():
    game, pld, out_dir = sys.argv[1:4]
    os.makedirs(out_dir, exist_ok=True)
    for body in BODIES:
        make(game, pld, out_dir, *body)


if __name__ == '__main__':
    main()
