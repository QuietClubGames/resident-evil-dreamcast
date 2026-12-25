"""sim_zone_walk.py [GAME_USA]: the zone-graph walk behind zone_path_find
(0x0045f970, walkers 0x0045fae0 cw / 0x0045fdb0 ccw), modelled from the
original's code with its shared scratch bytes:

  - step i's zone is the byte at 0xbe0ee0 + i, and its scan bound ("dir") is
    the byte after it - the next step's zone byte;
  - the walk's points are words at 0xbe0efc + 4k: step i's "walk" point is
    step i-1's "previous position", so point k+1 is where step k stands
    (point 1 is the entity).

Runs every room's zone pairs (from each zone's centre and two corners to the
other zone's centre) and reports walks that loop, find no path, or read a
zone past the table. Each line of --dump is "room from to x z result wx wz",
the format of a small C++ harness built from EntityCommon.cpp's
walk_zone_find / walk_zone_shared_edge / zone_walk / zone_path_find (with
shims for g_RdtPointer, ENTITY and SquareRoot0); the two must agree line for
line after a change to the walk (they did on 2026-10-17, 24,252 walks, none
without a path - the port's earlier split arrays found none in 10,520).
"""
import glob
import math
import os
import struct
import sys


def isqrt(v):
    return math.isqrt(v) if v > 0 else 0


class Walk:
    def __init__(self, path):
        d = open(path, 'rb').read()
        off = struct.unpack_from('<I', d, 0x58)[0]
        self.count = d[off]
        self.z = [struct.unpack_from('<6H', d, off + 2 + i * 12) for i in range(self.count)]
        # The scratch persists between walks, as the original's globals do.
        self.idx = [0] * 40
        self.best = [0] * 40
        self.P = [[0, 0] for _ in range(40)]
        self.edge_z = 0
        self.off_table = 0

    def flags(self, zone):
        if zone >= self.count:
            self.off_table += 1
            return 0
        return self.z[zone][5]

    def find(self, x, z):                       # walk_zone_find 0x00460230
        for i in range(self.count - 1, -1, -1):
            x1, z1, x2, z2 = self.z[i][:4]
            if ((x - x1) & 0xffff) < ((x2 - x1) & 0xffff) and ((z - z1) & 0xffff) < ((z2 - z1) & 0xffff):
                return i
        return 0xFF

    def edge(self, a, b):                       # walk_zone_shared_edge 0x004602b0
        A, B = self.z[a], self.z[b]
        if B[2] == A[0] or A[2] == B[0]:
            x = A[0] if B[2] == A[0] else B[0]
            z = (max(A[1], B[1]) + min(A[3], B[3])) >> 1
        else:
            z = A[1] if B[3] == A[1] else (B[1] if A[3] == B[1] else self.edge_z)
            x = (max(A[0], B[0]) + min(A[2], B[2])) >> 1
        self.edge_z = z
        return x, z

    def walk(self, cw, target, tx, tz):
        idx, P = self.idx, self.P
        tbit = 1 << target
        step, best, dist, guard = 0, 0xFFFFFFFF, 0, 0
        D = lambda a, b: isqrt((a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2)
        while True:
            guard += 1
            if guard > 100000:
                return 'LOOP'
            i = step
            fl = self.flags(idx[i])
            if fl & tbit:
                idx[i + 1] = target
                e = self.edge(idx[i], target)
                dist += D(P[i + 1], e) + D(e, (tx, tz))
                if dist < best:
                    best = dist
                    for n in range(step + 1, 0, -1):
                        self.best[n] = idx[n]
                if step != 0:
                    dist -= D(e, (tx, tz)) + D(P[i + 1], e) + D(P[i], P[i + 1])
                step -= 1
            else:
                b = idx[i + 1]
                if cw:
                    dead = (fl & ~((1 << ((b + 1) & 0x1f)) - 1) & 0xffff) == 0
                else:
                    dead = (fl & ((1 << (b & 0x1f)) - 1)) == 0
                if not dead:
                    step += 1
                    n = step
                    while True:
                        c = (idx[n] + (1 if cw else -1)) & 0xff
                        idx[n] = c
                        if fl & (1 << (c & 0x1f)):
                            break
                    if c >= self.count:
                        self.off_table += 1
                        step = n - 1
                        dead = True
                    elif any(idx[k] == c for k in range(n - 2, -1, -1)):
                        step -= 1
                    else:
                        e = self.edge(c, idx[n - 1])
                        dd = D(P[n], e)
                        dist += dd
                        if best <= dist:
                            dist -= dd
                            step -= 1
                        else:
                            P[n + 1] = list(e)
                            idx[n + 1] = 0xFF if cw else self.count
                            continue
                if dead:
                    if step != 0:
                        dist -= D(P[step], P[step + 1])
                    step -= 1
            if step < 0:
                return 0xFF if best == 0xFFFFFFFF else self.best[1]

    def path_find(self, ex, ez, tx, tz):        # zone_path_find 0x0045f970
        start, target = self.find(ex, ez), self.find(tx, tz)
        if target == start:
            return (target | 0x10, tx, tz)
        delta = target - start
        if delta < 0:
            delta += self.count
        cw = ((self.count >> 1) < delta) != (start == 0)
        self.P[1] = [ex, ez]
        self.idx[0] = self.best[0] = start
        self.idx[1] = 0xFF if cw else self.count
        first = self.walk(cw, target, tx, tz)
        if first in ('LOOP', 0xFF):
            return (first, 0, 0)
        x, z = self.edge(start, first)
        return (first, x, z)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    game = args[0] if args else os.path.join('assets', 'USA')
    dump = '--dump' in sys.argv
    walks = loops = none = off = 0
    for f in sorted(glob.glob(os.path.join(game, 'Stage*', 'ROOM*.RDT'))):
        try:
            w = Walk(f)
        except (struct.error, IndexError):
            continue
        if w.count < 2:
            continue
        name = 'X/%s/%s' % (os.path.basename(os.path.dirname(f))[-1], os.path.basename(f))
        for a in range(w.count):
            for b in range(w.count):
                if a == b:
                    continue
                A, B = w.z[a], w.z[b]
                for ex, ez in (((A[0] + A[2]) >> 1, (A[1] + A[3]) >> 1), (A[0] + 1, A[1] + 1), (A[2] - 1, A[3] - 1)):
                    if w.find(ex, ez) != a:
                        continue
                    walks += 1
                    r, x, z = w.path_find(ex, ez, (B[0] + B[2]) >> 1, (B[1] + B[3]) >> 1)
                    if r == 'LOOP':
                        loops += 1
                        print('LOOP', name, a, b)
                        r = 0xFF
                    elif r == 0xFF:
                        none += 1
                    if dump:
                        s = lambda v: v - 65536 if v >= 32768 else v
                        print('%s %d %d %d %d %d %d %d' % (name, a, b, ex, ez, r, s(x), s(z)))
        off += w.off_table
    if not dump:
        print('walks %d, looping %d, without a path %d, zones read past the table %d' % (walks, loops, none, off))


if __name__ == '__main__':
    main()
