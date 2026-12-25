#!/usr/bin/env python3
"""Make the grab-escape animations (Game Options' GRAB ESCAPE) from
Resident Evil 3's zombie files.

    make_grab_moves.py GAME_USA RE3_FILES OUT_USA

GAME_USA   the PC game's USA folder (read only: the zombie's skeleton from
           enemy/EM1000.EMD, the characters' weapon files for the header
           and standing height)
RE3_FILES  the folder "Get RE2 and RE3 files.bat" fills (Decomp RE1/RE3/files):
           MOSSO/ROOM/EMD/EM10.EMD (Jill's), MOSSO/ROOM/EMD08/EM10.EMD
           (Carlos's), BIO19/DATA/PLD/PL00.PLD and PL08.PLD
OUT_USA    dreamcast/overrides/USA

RE3's zombie carries two animation sets for a grab (RE3 Dreamcast,
checked in Flycast): its own moves (set 1) 12 grab, 13 hold and bite
(looped), 14 pushed off and staggering back; and the player's (set 2) on
the player's skeleton, 0/1/2 grabbed from the front, held, shoving free,
and 3/4/5 the same from behind. EMD08 is the copy RE3 loads for Carlos:
the same zombie moves, his own grabbed ones. RE1 lays its zombie grab out
the same way (zombie_attack: player moves 0-2 the front, 3-5 behind), so
the moves keep their numbers.

    Players/GRAB0.EMR  Carlos's grabbed moves, for Chris and Barry
    Players/GRAB1.EMR  Jill's, for Jill and Rebecca
    enemy/GRABZ.EMR    the zombie's 12/13/14 as moves 0/1/2

Each is laid out as the animation half of a model file: the EMR header
(the RE1 file's own: the player's from W01/W11, the zombie's from EM1000
with its skeleton), the frames - 6 shorts (root position, then the offset
from the grab point, which RE1 and RE3 both keep in the speed field), 3
shorts of angles per joint - then the EDD, then u32 the EDD's offset, u32 0.

The player's joints are RE1's fifteen in another order (as for the injury
moves), so their angles copy straight across. The zombie's do not: RE3's
skeleton hangs from the chest with the arms down, RE1's from the hips with
the arms out to the sides. Each RE3 joint's turn in the world is worked
out, given to the RE1 joint that is the same body part (turned once more
by the difference between the two rest poses, for the arms), and the RE1
joint's own angles are taken back out of it under its RE1 parent. Heights
and offsets are scaled by the bodies' sizes (the legs for the zombie, the
walks' height for the players).
"""
import math
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, 'model'))
import classic  # noqa: E402
import emdtool  # noqa: E402

PLAYER_MOVES = [0, 1, 2, 3, 4, 5]
ZOMBIE_MOVES = [12, 13, 14]
# (output, RE3 zombie file, its player skeleton, the RE1 weapon file for header and height)
PLAYERS = [('GRAB0.EMR', 'MOSSO/ROOM/EMD08/EM10.EMD', 'BIO19/DATA/PLD/PL08.PLD', 'W01.EMW'),
           ('GRAB1.EMR', 'MOSSO/ROOM/EMD/EM10.EMD', 'BIO19/DATA/PLD/PL00.PLD', 'W11.EMW')]
# RE1 zombie joint -> RE3 zombie joint (0 hips, 1 chest, 2 head, 3-5 right
# arm, 6-8 left arm, 9-11 right leg, 12-14 left leg in RE1; 0 chest, 1 head,
# 2-4 right arm, 5-7 left arm, 8 hips, 9-14 the legs in RE3)
ZOMBIE_FROM = [8, 0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 14]


def find(folder, name):
    for f in os.listdir(folder):
        if f.upper() == name.upper():
            return os.path.join(folder, f)
    raise SystemExit('%s is missing from %s' % (name, folder))


def signed12(v):
    v &= 0xFFF
    return v - 4096 if v >= 2048 else v


def frame_bytes(pos, offset, angles, size):
    data = struct.pack('<6h', *[max(-0x8000, min(0x7FFF, int(round(v)))) for v in list(pos) + list(offset)])
    data += b''.join(struct.pack('<3h', *a) for a in angles)
    return data + b'\0' * (size - len(data))


def write(path, head, frames, anims):
    out = bytearray(head) + b''.join(frames)
    out += b'\0' * (-len(out) & 3)
    edd = len(out)
    out += emdtool.write_edd(anims)
    out += struct.pack('<2I', edd, 0)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, 'wb').write(out)
    return len(out)


def make_player(game, re3, out_dir, out_name, zombie_name, skel_name, re1_name):
    m = classic.Model(os.path.join(re3, zombie_name), 2, os.path.join(re3, skel_name))
    if m.names != classic.RE3_TO_RE1:
        raise SystemExit('%s: not the RE3 player skeleton' % zombie_name)
    order = [int(n[:2]) for n in m.names]          # RE3 joint -> RE1 joint
    b = open(find(os.path.join(game, 'Players'), re1_name), 'rb').read()
    emr = emdtool.read_emr(b, 0)
    edd_at = struct.unpack_from('<I', b, (len(b) & ~3) - 8)[0]
    walk = [emdtool.read_frame(b, 0, emr, e & 0xFFFF) for e in emdtool.read_edd(b, edd_at)[2]]
    pl = classic.Model(os.path.join(re3, skel_name.replace('.PLD', 'W01.PLW')), 0, os.path.join(re3, skel_name))
    re3_walk = [pl.frames[i] for i in pl.anims[0]]
    ratio = (sum(f['pos'][1] for f in walk) / len(walk)) / (sum(f['pos'][1] for f in re3_walk) / len(re3_walk))
    frames, anims = [], []
    for move in PLAYER_MOVES:
        entries = []
        for i in m.anims[move]:
            f = m.frames[i]
            angles = [None] * 15
            for j in range(15):
                angles[order[j]] = [signed12(a) for a in f['angles'][j]]
            pos = (0, f['pos'][1] * ratio, 0)
            off = [v * ratio for v in f['speed']]
            entries.append((1 << 16) | len(frames))
            frames.append(frame_bytes(pos, off, angles, emr['size']))
        anims.append(entries)
    n = write(os.path.join(out_dir, 'Players', out_name), b[:emr['fo']], frames, anims)
    print('%s: %d bytes, %s frames, size x%.3f' % (out_name, n, '/'.join(str(len(a)) for a in anims), ratio))


def unit(v):
    n = math.sqrt(sum(x * x for x in v)) or 1.0
    return [x / n for x in v]


def turn_between(a, b):
    """The smallest rotation taking direction a onto direction b."""
    a, b = unit(a), unit(b)
    c = sum(a[i] * b[i] for i in range(3))
    ax = [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
    s = math.sqrt(sum(x * x for x in ax))
    if s < 1e-9:
        return [[1, 0, 0], [0, 1, 0], [0, 0, 1]] if c > 0 else [[1, 0, 0], [0, -1, 0], [0, 0, -1]]
    k = [x / s for x in ax]
    t = 1 - c
    x, y, z = k
    return [[c + x * x * t, x * y * t - z * s, x * z * t + y * s],
            [y * x * t + z * s, c + y * y * t, y * z * t - x * s],
            [z * x * t - y * s, z * y * t + x * s, c + z * z * t]]


def pick_angles(m, rest):
    """Rotation m's angles the way nearest the zombie's own pose (rest): of
    its two ways to be written, the nearer, and each number the value nearest
    rest's (RE1 keeps them about 0: -169, not 3927). The game blends into a
    move and out of it number by number, so 0-4095 turned a few degrees left
    from RE1's pose into most of a full spin, the whole body swinging sideways
    and back. Within a move frames are set, not blended, so a joint changing
    way between two frames (where it points straight up or down) shows
    nothing."""
    a = emdtool.game_angles(m, [v & 0xFFF for v in rest])
    return [rest[d] + ((a[d] - rest[d] + 2048) % 4096 - 2048) for d in range(3)]


def make_zombie(game, re3, out_dir):
    b = open(find(os.path.join(game, 'enemy'), 'EM1000.EMD'), 'rb').read()
    s = emdtool.emd_sections(b)
    emr = emdtool.read_emr(b, s[1])
    if emr['count'] != 15:
        raise SystemExit('EM1000: %d joints' % emr['count'])
    parent1 = emdtool.parents_of(emr['children'])
    m = classic.Model(os.path.join(re3, 'MOSSO/ROOM/EMD/EM10.EMD'), 1)
    parent3 = m.parent
    rel1, rel3 = emr['rel'], m.emr['rel']

    # The rest poses' difference, per RE1 joint: RE1's bone direction (to its
    # child) turned onto RE3's. Only the arms differ; a hand takes its forearm's.
    def child(children, j):
        return children[j][0] if children[j] else None
    fix = []
    for j1 in range(15):
        j3 = ZOMBIE_FROM[j1]
        a, c3 = j1, j3
        if child(emr['children'], a) is None:
            a, c3 = parent1[j1], parent3[j3]
        k1, k3 = child(emr['children'], a), child(m.emr['children'], c3)
        if j1 in (3, 4, 5, 6, 7, 8) and k1 is not None and k3 is not None:
            fix.append(turn_between(rel1[k1], rel3[k3]))
        else:
            fix.append([[1, 0, 0], [0, 1, 0], [0, 0, 1]])

    legs1 = abs(rel1[10][1]) + abs(rel1[11][1])
    legs3 = abs(rel3[10][1]) + abs(rel3[11][1])
    ratio = legs1 / legs3
    order1 = []
    todo = [j for j in range(15) if j not in parent1]
    while todo:
        j = todo.pop(0)
        order1.append(j)
        todo += emr['children'][j]
    order3 = m.order()

    frames, anims = [], []
    # The zombie's own pose, that each frame's angles are written nearest (pick_angles).
    rest = emdtool.read_frame(b, s[1], emr, emdtool.read_edd(b, s[0])[3][0] & 0xFFFF)['angles']
    for move in ZOMBIE_MOVES:
        entries = []
        for i in m.anims[move]:
            f = m.frames[i]
            world3 = {}
            for j in order3:
                r = emdtool.game_matrix(f['angles'][j])
                world3[j] = emdtool.m3mul(world3[parent3[j]], r) if j in parent3 else r
            world1, angles = {}, [None] * 15
            for j in order1:
                world1[j] = emdtool.m3mul(world3[ZOMBIE_FROM[j]], fix[j])
                local = emdtool.m3mul(emdtool.m3t(world1[parent1[j]]), world1[j]) if j in parent1 else world1[j]
                angles[j] = pick_angles(local, rest[j])
            pos = (0, f['pos'][1] * ratio, 0)
            off = [v * ratio for v in f['speed']]
            entries.append((1 << 16) | len(frames))
            frames.append(frame_bytes(pos, off, angles, emr['size']))
        anims.append(entries)
    n = write(os.path.join(out_dir, 'enemy', 'GRABZ.EMR'), b[s[1]:s[1] + emr['fo']], frames, anims)
    print('GRABZ.EMR: %d bytes, %s frames, size x%.3f' % (n, '/'.join(str(len(a)) for a in anims), ratio))


def main():
    game, re3, out_dir = sys.argv[1:4]
    for p in PLAYERS:
        make_player(game, re3, out_dir, *p)
    make_zombie(game, re3, out_dir)


if __name__ == '__main__':
    main()
