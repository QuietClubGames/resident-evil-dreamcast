#!/usr/bin/env python3
"""Check a costume's dress against every move: how much of the legs shows
through the skirt (DressDeform.cpp's bending, done here the same way).

    dress_check.py COSTUME_FOLDER PLAYERS_FOLDER [--sheet OUT.png] [--moves FILE:MOVE ...]

COSTUME_FOLDER holds the model (CHAR11.EMD) and its DRESS.DAT; PLAYERS_FOLDER
is the game's Players folder (the weapon files W10..W1B, w18 hold Jill's moves).
For every frame of every move the model is posed, the skirt bent, and the
model drawn flat from eight sides (hips space, so only the legs against the
skirt matter). A thigh triangle that sits above the hem at rest is one the
skirt should hide; each of its pixels that shows is a clip. Prints the worst
frames; --sheet draws them (skirt red, hidden-thigh pixels that show yellow).

The defaults are the game's bending (DressDeform.cpp). The options try
others; tried 2026-10-26 and turned down by the owner: --radial 20
--carry 1 --window 200 --angle 25 (cloth carried by the swinging leg and
pushed out over the legs) cut the clipping 2.8x but made the skirt flare out
like a flag, mostly at the slit (flare: mean 11 -> 57). The plan instead is
hand-placed dress frames per move. Needs Pillow for --sheet.

A leg point counts when the level line from the hips' middle out through it
crosses the skirt first - the leg is outside the cloth there. Through the
dress's slit nothing is crossed, so a leg showing there does not count.
"""
import argparse
import math
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import emdtool  # noqa: E402
import make_dress as md  # noqa: E402

JILL_WEAPONS = ['W10.EMW', 'W11.EMW', 'W12.EMW', 'W13.EMW', 'W14.EMW', 'W15.EMW', 'W16.EMW', 'W17.EMW',
                'W1B.EMW', 'w18.emw']


def find(folder, name):
    for f in os.listdir(folder):
        if f.upper() == name.upper():
            return os.path.join(folder, f)
    return None


def read_dress(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'DRS1'
    joints = list(d[4:9])
    thigh, shin, count = struct.unpack_from('<3H', d, 12)
    pts = [struct.unpack_from('<3h2H', d, 18 + i * 10) for i in range(count)]
    return joints, thigh, shin, pts


def mv(m, v):
    return [m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2],
            m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
            m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2]]


def mm(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]


class Xf:
    def __init__(self, r, t):
        self.r, self.t = r, list(t)

    def mul(self, c):
        t = mv(self.r, c.t)
        return Xf(mm(self.r, c.r), [t[i] + self.t[i] for i in range(3)])

    def apply(self, p):
        q = mv(self.r, p)
        return [q[i] + self.t[i] for i in range(3)]


def push_out(v, a, b, r, frm):
    ab = [b[i] - a[i] for i in range(3)]
    av = [v[i] - a[i] for i in range(3)]
    l2 = sum(x * x for x in ab)
    if l2 <= 0:
        return v
    t = sum(av[i] * ab[i] for i in range(3)) / l2
    if t < frm or t > 1:
        return v
    d = [av[i] - ab[i] * t for i in range(3)]
    d2 = sum(x * x for x in d)
    if d2 >= r * r or d2 < 1e-6:
        return v
    k = r / math.sqrt(d2)
    return [a[i] + ab[i] * t + d[i] * k for i in range(3)]


WINDOW = [0.0, 0.0]
FLARE = [0.0, 0.0, 0]


def radial_push(o, legs, margin, rest_y):
    """Move skirt point o out from the hips' middle line (level, x = z = 0)
    until it is outside every leg tube along that line, plus margin: the
    cloth drapes over a leg that comes up to it from inside."""
    r = math.hypot(o[0], o[2])
    if r < 1:
        return o
    d = (o[0] / r, o[2] / r)
    far = 0.0
    for a, b, rad in legs:
        for k in range(17):
            t = k / 16.0
            c = [a[i] + (b[i] - a[i]) * t for i in range(3)]
            dy = max(0.0, abs(c[1] - o[1]) - WINDOW[0])
            if abs(dy) >= rad:
                continue
            rr = math.sqrt(rad * rad - dy * dy)         # the sphere's slice at this height
            along = c[0] * d[0] + c[2] * d[1]
            px, pz = c[0] - along * d[0], c[2] - along * d[1]
            perp = max(0.0, math.sqrt(px * px + pz * pz) - max(0.0, along) * WINDOW[1])
            perp2 = perp * perp
            if perp2 >= rr * rr:
                continue
            far = max(far, along + math.sqrt(rr * rr - perp2))
    if far + margin > r:
        k = (far + margin) / r
        return [o[0] * k, o[1], o[2] * k]
    return o


def bend(pts_rest, weights, thighL, thighR, kneeL, kneeR, ankleL, ankleR, rt, rs, opts):
    """DressDeform.cpp's Re1DcDressApply for one point."""
    out = []
    for idx, ((x, y, z), (wl, wr)) in enumerate(zip(pts_rest, weights)):
        pos = [x, y, z]
        o = list(pos)
        for w, X, rest_t, rest_k, knee in ((wl * opts.follow, thighL, opts.restL, opts.restKL, kneeL),
                                           (wr * opts.follow, thighR, opts.restR, opts.restKR, kneeR)):
            if w <= 0:
                continue
            if opts.carry > 0 and idx not in opts.slit:
                # Cloth on the side the knee swings to is carried by the leg.
                sw = [knee.t[0] - rest_k[0], 0.0, knee.t[2] - rest_k[2]]
                rd = [x - rest_t[0], 0.0, z - rest_t[2]]
                ls, lr = math.hypot(sw[0], sw[2]), math.hypot(rd[0], rd[2])
                if ls > 1 and lr > 1:
                    a = max(0.0, (sw[0] * rd[0] + sw[2] * rd[2]) / (ls * lr))
                    a *= min(1.0, ls / opts.carry_full)
                    w = w + (min(1.0, w / 0.4) - w) * a * opts.carry
            local = [pos[i] - X.t[i] for i in range(3)]
            moved = mv(X.r, local)
            for i in range(3):
                o[i] += w * (moved[i] + X.t[i] - pos[i])
        if opts.radial > 0 and idx not in opts.slit:
            o = radial_push(o, [(thighL.t, kneeL.t, rt), (thighR.t, kneeR.t, rt),
                                (kneeL.t, ankleL, rs), (kneeR.t, ankleR, rs)], opts.radial, y)
        if wl + wr > 0 or opts.push_all:
            m = opts.push_margin
            o = push_out(o, thighL.t, kneeL.t, rt * m, opts.push_from)
            o = push_out(o, thighR.t, kneeR.t, rt * m, opts.push_from)
            o = push_out(o, kneeL.t, ankleL, rs * m, 0.0)
            o = push_out(o, kneeR.t, ankleR, rs * m, 0.0)
        out.append(o)
    return out


def moves_of(players, emd_bytes, emd_sections):
    """-> [(name, emr dict, bytes, at, [frame indices])] for every move."""
    out = []
    e = emdtool.read_emr(emd_bytes, emd_sections[1])
    for k, a in enumerate(emdtool.read_edd(emd_bytes, emd_sections[2])):
        if len(a) > 1:
            out.append(('model:%d' % k, e, emd_bytes, emd_sections[1], [x & 0xFFFF for x in a]))
    for name in JILL_WEAPONS:
        p = find(players, name)
        if p is None:
            continue
        b = open(p, 'rb').read()
        emr = emdtool.read_emr(b, 0)
        edd = struct.unpack_from('<I', b, (len(b) & ~3) - 8)[0]
        for k, a in enumerate(emdtool.read_edd(b, edd)):
            if len(a) > 1:
                out.append(('%s:%d' % (name.upper().split('.')[0], k), emr, b, 0, [x & 0xFFFF for x in a]))
    return out


def ray_tri(o, d, a, b, c):
    """Distance along d from o to triangle abc, or None (Moller-Trumbore)."""
    e1 = [b[i] - a[i] for i in range(3)]
    e2 = [c[i] - a[i] for i in range(3)]
    p = [d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]]
    det = sum(e1[i] * p[i] for i in range(3))
    if abs(det) < 1e-9:
        return None
    inv = 1.0 / det
    t0 = [o[i] - a[i] for i in range(3)]
    u = sum(t0[i] * p[i] for i in range(3)) * inv
    if u < 0 or u > 1:
        return None
    q = [t0[1] * e1[2] - t0[2] * e1[1], t0[2] * e1[0] - t0[0] * e1[2], t0[0] * e1[1] - t0[1] * e1[0]]
    v = sum(d[i] * q[i] for i in range(3)) * inv
    if v < 0 or u + v > 1:
        return None
    t = sum(e2[i] * q[i] for i in range(3)) * inv
    return t if t > 0 else None


def poke(v, skirt):
    """How far leg point v is outside the skirt along the level ray from the
    hips' middle line (x = z = 0) out through it; 0 when inside or uncovered."""
    r = math.hypot(v[0], v[2])
    if r < 1:
        return 0.0
    d = [v[0] / r, 0.0, v[2] / r]
    o = [0.0, v[1], 0.0]
    best = 0.0
    for a, b, c in skirt:
        t = ray_tri(o, d, a, b, c)
        if t is not None and t < r:
            best = max(best, r - t)
    return best


def raster(tris, w, h, view):
    """Flat z-buffered drawing: tris [(p0, p1, p2, tag)] in hips space.
    view: angle about y. Returns {tag: pixel count} and the image rows."""
    ca, sa = math.cos(view), math.sin(view)
    S, CX, CY = 0.115 * w / 160, w / 2, h - 8
    zb = [[1e18] * w for _ in range(h)]
    tb = [[None] * w for _ in range(h)]
    for p0, p1, p2, tag in tris:
        q = []
        for p in (p0, p1, p2):
            sx = p[0] * ca - p[2] * sa
            sz = p[0] * sa + p[2] * ca
            q.append((CX + sx * S, CY + p[1] * S, sz))
        xs = [v[0] for v in q]
        ys = [v[1] for v in q]
        x0, x1 = max(0, int(min(xs))), min(w - 1, int(max(xs)) + 1)
        y0, y1 = max(0, int(min(ys))), min(h - 1, int(max(ys)) + 1)
        (ax, ay, az), (bx, by, bz), (cx, cy, cz) = q
        den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(den) < 1e-9:
            continue
        for yy in range(y0, y1 + 1):
            for xx in range(x0, x1 + 1):
                px, py = xx + 0.5, yy + 0.5
                l1 = ((by - cy) * (px - cx) + (cx - bx) * (py - cy)) / den
                l2 = ((cy - ay) * (px - cx) + (ax - cx) * (py - cy)) / den
                l3 = 1 - l1 - l2
                if l1 < 0 or l2 < 0 or l3 < 0:
                    continue
                zz = l1 * az + l2 * bz + l3 * cz
                if zz < zb[yy][xx]:
                    zb[yy][xx] = zz
                    tb[yy][xx] = tag
    counts = {}
    for row in tb:
        for t in row:
            counts[t] = counts.get(t, 0) + 1
    return counts, tb


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('costume')
    ap.add_argument('players')
    ap.add_argument('--sheet')
    ap.add_argument('--push-margin', type=float, default=1.0)
    ap.add_argument('--push-from', type=float, default=0.25)
    ap.add_argument('--carry', type=float, default=0.0)
    ap.add_argument('--push-all', action='store_true')
    ap.add_argument('--radial', type=float, default=0.0, help='radial push margin (0 off)')
    ap.add_argument('--debug', action='store_true')
    ap.add_argument('--keep-slit', action='store_true')
    ap.add_argument('--carry-full', type=float, default=150.0)
    ap.add_argument('--follow', type=float, default=1.0, help='times the follow amounts in the file')
    ap.add_argument('--views', type=int, default=8)
    ap.add_argument('--step', type=int, default=2, help='every Nth frame')
    ap.add_argument('--only', help='moves whose name starts with this')
    ap.add_argument('--top', type=int, default=12)
    ap.add_argument('--rest', action='store_true', help='also the rest pose')
    ap.add_argument('--window', type=float, default=200.0)
    ap.add_argument('--angle', type=float, default=25.0)
    opts = ap.parse_args()
    WINDOW[0] = opts.window
    WINDOW[1] = math.tan(math.radians(opts.angle))

    b = open(find(opts.costume, 'CHAR11.EMD'), 'rb').read()
    sec = emdtool.emd_sections(b)
    parts = md.objects(b)
    rel = emdtool.read_emr(b, sec[1])['rel']
    joints, rt, rs, dpts = read_dress(find(opts.costume, 'DRESS.DAT'))
    hips, lth, lsh, rth, rsh = joints
    hip_pts, hip_tris = parts[hips]
    index = {}
    for i, (x, y, z, wl, wr) in enumerate(dpts):
        index[(x, y, z)] = i
    skirt_of = [index.get(tuple(p)) for p in hip_pts]
    hem = max(p[1] for p in dpts)
    # The slit's edges: points on an edge of the skirt only one triangle has,
    # neither at the hem nor at the waist.
    edges = {}
    for t in hip_tris:
        for a, b2 in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            key = (min(a, b2), max(a, b2))
            edges[key] = edges.get(key, 0) + 1
    top = min(p[1] for p in dpts)
    slit = set()
    for (a, b2), n in edges.items():
        if n != 1:
            continue
        for v in (a, b2):
            i = skirt_of[v]
            if i is not None and top + 100 < dpts[i][1] < hem - 100:
                slit.add(i)
    opts.slit = slit if opts.keep_slit else set()
    print('slit edge points: %d' % len(slit), file=sys.stderr)

    def covered(part, X):
        """Which of a thigh part's triangles the skirt hides at rest (above the hem)."""
        pts = parts[part][0]
        res = []
        for t in parts[part][1]:
            c = [sum(X.apply(pts[i])[a] for i in t) / 3 for a in range(3)]
            res.append(c[1] < hem - 40)
        return res

    rest_L = Xf([[1, 0, 0], [0, 1, 0], [0, 0, 1]], rel[lth])
    rest_R = Xf([[1, 0, 0], [0, 1, 0], [0, 0, 1]], rel[rth])
    covL, covR = covered(lth, rest_L), covered(rth, rest_R)
    opts.restL, opts.restR = rel[lth], rel[rth]
    opts.restKL = [rel[lth][i] + rel[lsh][i] for i in range(3)]
    opts.restKR = [rel[rth][i] + rel[rsh][i] for i in range(3)]

    results = []
    for name, emr, data, at, frames in moves_of(opts.players, b, sec):
        if opts.only and not any(name.startswith(o) for o in opts.only.split(',')):
            continue
        for fi in frames[::opts.step]:
            fr = emdtool.read_frame(data, at, emr, fi)
            ang = fr['angles']
            R = lambda j: emdtool.game_matrix(ang[j])
            tL = Xf(R(lth), rel[lth])
            tR = Xf(R(rth), rel[rth])
            kL = tL.mul(Xf(R(lsh), rel[lsh]))
            kR = tR.mul(Xf(R(rsh), rel[rsh]))
            aL = kL.apply(rel[lsh + 1])
            aR = kR.apply(rel[rsh + 1])
            ws = []
            rest = []
            for (x, y, z, wl, wr) in dpts:
                rest.append((x, y, z))
                ws.append((wl / 4096.0, wr / 4096.0))
            bent = bend(rest, ws, tL, tR, kL, kR, aL, aR, rt, rs, opts)
            # Flare: how far the cloth stands out from the body - each point's
            # distance from the hips' middle line past its rest distance.
            for (x0, y0, z0), q in zip(rest, bent):
                grow = math.hypot(q[0], q[2]) - math.hypot(x0, z0)
                if grow > 0:
                    FLARE[0] += grow
                    FLARE[1] = max(FLARE[1], grow)
            FLARE[2] += len(rest)
            hp = [list(p) if skirt_of[i] is None else bent[skirt_of[i]] for i, p in enumerate(hip_pts)]
            tris = [(hp[a], hp[b2], hp[c], 'skirt') for a, b2, c in hip_tris]
            for part, X, cov in ((lth, tL, covL), (rth, tR, covR)):
                pts = [X.apply(p) for p in parts[part][0]]
                for k, (a, b2, c) in enumerate(parts[part][1]):
                    tris.append((pts[a], pts[b2], pts[c], 'hidden' if cov[k] else 'leg'))
            for part, X in ((lsh, kL), (rsh, kR)):
                pts = [X.apply(p) for p in parts[part][0]]
                for a, b2, c in parts[part][1]:
                    tris.append((pts[a], pts[b2], pts[c], 'leg'))
            # A leg point outside the cloth: the ray from the hips' middle line
            # out through it (level) crosses the skirt before reaching it. Its
            # depth past the cloth, summed; through the slit nothing is crossed.
            skirt = [(hp[a], hp[b2], hp[c]) for a, b2, c in hip_tris
                     if skirt_of[a] is not None or skirt_of[b2] is not None or skirt_of[c] is not None]
            total, worst = 0.0, None
            for part, X in ((lth, tL), (rth, tR), (lsh, kL), (rsh, kR)):
                for p0 in parts[part][0]:
                    v = X.apply(p0)
                    if v[1] > hem:
                        continue
                    d = poke(v, skirt)
                    if d > 0 and opts.debug:
                        print('  %s:%d part %d point %s at %s out %.0f' % (name, fi, part, p0, [int(c) for c in v], d))
                    if d > 0:
                        total += d
                        if worst is None or d > worst[0]:
                            worst = (d, v)
            view = 0
            if worst is not None:
                a = math.atan2(worst[1][2], worst[1][0])
                view = int(round((math.pi / 2 - a) / (2 * math.pi / opts.views))) % opts.views
            # The rest of the body, for the pictures: everything in the root's
            # space (the hips part's own turn applied to what is drawn above).
            par = emdtool.parents_of(emdtool.read_emr(b, sec[1])['children'])
            world = {}
            for j in range(len(rel)):
                X = Xf(R(j), rel[j])
                world[j] = world[par[j]].mul(X) if j in par else X
            H = world[hips]
            tris = [(H.apply(a), H.apply(b2), H.apply(c), tag) for a, b2, c, tag in tris]
            for j in range(len(rel)):
                if j in (hips, lth, rth, lsh, rsh) or j >= len(parts):
                    continue
                pts = [world[j].apply(p) for p in parts[j][0]]
                for a, b2, c in parts[j][1]:
                    tris.append((pts[a], pts[b2], pts[c], 'body'))
            results.append((int(total), name, fi, view, tris))
        print('%-10s done' % name, file=sys.stderr)
    results.sort(key=lambda r: -r[0])
    print('clip pixels (all views) - move - frame - worst view')
    for total, name, fi, v, _ in results[:opts.top]:
        print('%6d  %-10s %4d  %d' % (total, name, fi, v))
    print('sum %d over %d frames' % (sum(r[0] for r in results), len(results)))
    print('flare: mean %.0f, most %.0f' % (FLARE[0] / max(1, FLARE[2]), FLARE[1]))
    per = {}
    for r in results:
        k = r[1].split(':')[1] if ':' in r[1] else r[1]
        per.setdefault(k, [0, 0])
        per[k][0] += r[0]
        per[k][1] += 1
    print('by move number: ' + '  '.join('%s:%d/%d' % (k, v[0] // max(1, v[1]), v[1]) for k, v in sorted(per.items(), key=lambda kv: int(kv[0]))))
    if opts.sheet:
        from PIL import Image
        cols = 6
        W, H = 160, 240
        top = results[:opts.top]
        sheet = Image.new('RGB', (W * cols, H * ((len(top) + cols - 1) // cols)), (30, 30, 30))
        colour = {'skirt': (170, 20, 30), 'leg': (200, 160, 130), 'hidden': (255, 230, 0), 'body': (120, 120, 140), None: (30, 30, 30)}
        for k, (total, name, fi, v, tris) in enumerate(top):
            _, tb = raster(tris, W, H, v * 2 * math.pi / opts.views)
            img = Image.new('RGB', (W, H))
            img.putdata([colour[t] for row in tb for t in row])
            sheet.paste(img, ((k % cols) * W, (k // cols) * H))
        sheet.save(opts.sheet)


if __name__ == '__main__':
    main()
