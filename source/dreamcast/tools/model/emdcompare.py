#!/usr/bin/env python3
"""Compare two RE1 models part by part (emdtool.py's round-trip check).

    emdcompare.py A.EMD B.EMD
    emdcompare.py A.EMW B.EMW BODY.EMD     two weapon files, each on that body

Prints the largest differences in the skeleton, the animations (angles in
4096ths of a turn, the root's position), the mesh (each part's corners with
their texture places) and the texture's colours.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emdtool import Emd, page_cluts, tim_image, weapon_view   # noqa: E402


def corners(e, i):
    verts, normals, prims = e.objects[i]
    out = []
    for c, uv, cba, tsb in prims:
        tri = sorted((verts[v], (tsb & 0xF) * 128 + u, t) for (n, v), (u, t) in zip(c, uv))
        out.append(tuple(tri))
    return sorted(out)


def main():
    if len(sys.argv) > 3:
        body = Emd(open(sys.argv[3], 'rb').read())
        a, b = (weapon_view(body, open(p, 'rb').read()) for p in sys.argv[1:3])
    else:
        a, b = (Emd(open(p, 'rb').read()) for p in sys.argv[1:3])
    n = a.emr['count']
    print('bones: %d / %d' % (n, b.emr['count']))
    print('joint offsets, worst difference: %d' % max(abs(a.emr['rel'][i][k] - b.emr['rel'][i][k])
                                                    for i in range(n) for k in range(3)))
    worst_angle = worst_pos = 0
    for k, (fa, fb) in enumerate(zip(a.anims, b.anims)):
        if len(fa) != len(fb):
            print('anim %d: %d frames / %d' % (k, len(fa), len(fb)))
            continue
        for x, y in zip(fa, fb):
            p, q = a.frames[x & 0xFFFF], b.frames[y & 0xFFFF]
            for i in range(n):
                for d in range(3):
                    diff = (p['angles'][i][d] - q['angles'][i][d]) % 4096
                    worst_angle = max(worst_angle, min(diff, 4096 - diff))
            worst_pos = max([worst_pos] + [abs(p['pos'][d] - q['pos'][d]) for d in range(3)])
    print('animations: %d / %d, worst angle difference %d/4096, worst root position difference %d' % (
        len(a.anims), len(b.anims), worst_angle, worst_pos))
    print('frames stored: %d / %d' % (len(a.frames), len(b.frames)))
    same = sum(corners(a, i) == corners(b, i) for i in range(n))
    print('mesh parts identical (corners and texture places): %d of %d' % (same, n))
    for i in range(n):
        if corners(a, i) != corners(b, i):
            print('  part %d: %d triangles / %d' % (i, len(a.objects[i][2]), len(b.objects[i][2])))
    ia = tim_image(a.tim, page_cluts(a.tim, a.objects)).px
    ib = tim_image(b.tim, page_cluts(b.tim, b.objects)).px
    worst = max(max(abs(x[k] - y[k]) for k in range(4)) for x, y in zip(ia, ib))
    print('texture: worst colour difference %d/255' % worst)


if __name__ == '__main__':
    main()
