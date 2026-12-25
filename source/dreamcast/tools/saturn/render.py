"""Draw Saturn models in their rest pose, textured, from three sides.

    render.py DISC.bin OUT.png ENEMY/EM1016.EMD [ENEMY/EM1006.EMD ...]

Needs Pillow. Slow (pure Python): about ten seconds a model.
"""
import os
import struct
import sys

from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from disc import Disc
from model import parse
from unpack import sections, unpack


def colour(word):
    return ((word & 31) * 255 // 31, ((word >> 5) & 31) * 255 // 31, ((word >> 10) & 31) * 255 // 31)


def load(data):
    """data: a whole Saturn model file (ENEMY/EMxxxx.EMD) as read from the disc."""
    packed = sections(data)
    mesh = unpack(packed[1])[0]
    tex = unpack(packed[2])[0]
    pal = packed[3]
    parts, textures, objects = parse(mesh)
    palette = [colour(w) for w in struct.unpack('>%dH' % (len(pal) // 2), pal)]
    cache = {}

    def texture(number, colno):
        key = (number, colno)
        if key not in cache:
            w, h, at = textures[number]
            base = colno * 4                  # lookup table at colno * 8 bytes, 2 bytes a colour
            rows = []
            for y in range(h):
                row = tex[at + y * (w // 2): at + (y + 1) * (w // 2)]
                rows.append([palette[min(len(palette) - 1, base + ((row[x // 2] >> 4) if x % 2 == 0 else (row[x // 2] & 15)))]
                             for x in range(w)])
            cache[key] = (w, h, rows)
        return cache[key]

    world = {}
    for at in objects:              # the walk listed parents before children
        o = objects[at]
        parent = world[o['parent']] if o['parent'] else (0.0, 0.0, 0.0)
        world[at] = tuple(parent[i] + o['pos'][i] / 65536.0 for i in range(3))
    by_part = {o['pat']: at for at, o in objects.items()}
    quads = []
    for p in parts:
        origin = world[by_part[p.address]]
        points = [tuple(origin[i] + v[i] / 65536.0 for i in range(3)) for v in p.points]
        for g in p.polygons:
            quads.append(([points[i] for i in g['verts']], texture(g['texno'], g['colno']), g['dir']))
    return quads


def render(quads, view, size=360):
    """view: (axis across, axis up, axis of depth, sign across, sign depth)."""
    ax, ay, az, sx, sz = view
    pts = [v for q in quads for v in q[0]]
    lo = [min(p[i] for p in pts) for i in range(3)]
    hi = [max(p[i] for p in pts) for i in range(3)]
    span = max(hi[ax] - lo[ax], hi[ay] - lo[ay])
    scale = (size - 24) / span
    cx, cy = (lo[ax] + hi[ax]) / 2, (lo[ay] + hi[ay]) / 2
    image = Image.new('RGB', (size, size), (52, 56, 64))
    put = image.load()
    depth = [[-1e18] * size for _ in range(size)]
    for verts, (w, h, rows), direction in quads:
        uv = [(0, 0), (w, 0), (w, h), (0, h)]
        if direction & 0x10:
            uv = [(w - u, v) for u, v in uv]
        if direction & 0x20:
            uv = [(u, h - v) for u, v in uv]
        p = [((v[ax] - cx) * scale * sx + size / 2, (v[ay] - cy) * scale + size / 2, v[az] * sz) for v in verts]
        for a, b, c in ((0, 1, 2), (0, 2, 3)):
            (x0, y0, z0), (x1, y1, z1), (x2, y2, z2) = p[a], p[b], p[c]
            area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
            if abs(area) < 1e-9:
                continue
            xa, xb = max(0, int(min(x0, x1, x2))), min(size - 1, int(max(x0, x1, x2)) + 1)
            ya, yb = max(0, int(min(y0, y1, y2))), min(size - 1, int(max(y0, y1, y2)) + 1)
            (ua, va), (ub, vb), (uc, vc) = uv[a], uv[b], uv[c]
            for y in range(ya, yb + 1):
                fy = y + 0.5
                line = depth[y]
                for x in range(xa, xb + 1):
                    fx = x + 0.5
                    w0 = ((x1 - fx) * (y2 - fy) - (x2 - fx) * (y1 - fy)) / area
                    w1 = ((x2 - fx) * (y0 - fy) - (x0 - fx) * (y2 - fy)) / area
                    w2 = 1 - w0 - w1
                    if w0 < -1e-6 or w1 < -1e-6 or w2 < -1e-6:
                        continue
                    z = w0 * z0 + w1 * z1 + w2 * z2
                    if z <= line[x]:
                        continue
                    line[x] = z
                    u = min(w - 1, max(0, int(w0 * ua + w1 * ub + w2 * uc)))
                    v = min(h - 1, max(0, int(w0 * va + w1 * vb + w2 * vc)))
                    put[x, y] = rows[v][u]
    return image


VIEWS = [('front', (2, 1, 0, 1, 1)), ('side', (0, 1, 2, 1, 1)), ('back', (2, 1, 0, -1, -1))]

if __name__ == '__main__':
    disc = Disc(sys.argv[1])
    out = sys.argv[2]
    names = sys.argv[3:]
    size = 360
    sheet = Image.new('RGB', (len(VIEWS) * (size + 8) + 8, len(names) * (size + 26) + 8), (20, 20, 20))
    draw = ImageDraw.Draw(sheet)
    for row, name in enumerate(names):
        quads = load(disc.file(name))
        for col, (label, view) in enumerate(VIEWS):
            x, y = 8 + col * (size + 8), 8 + row * (size + 26)
            sheet.paste(render(quads, view, size), (x, y + 18))
            draw.text((x + 4, y + 3), '%s  %s' % (name, label), fill=(255, 255, 0))
    sheet.save(out)
    print('wrote', out)
