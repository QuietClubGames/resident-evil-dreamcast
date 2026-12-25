"""Master of Knifing's little 3D effects, baked from Deadly Silence.

    knife_fx.py ROM KNIFE_DIR

ROM        the Deadly Silence (USA) cartridge image (.nds)
KNIFE_DIR  dreamcast/overrides/USA/KNIFE (KFX.BIN out)

Each effect is a few flat textured triangles moved by its nodes' animation
(cpac_models.bin): the purple strike, the feathers, the teeth, the blood on
the lens, the sword's flash. KFX.BIN holds, for KnifeMode.cpp to draw through
the see-through quads:

    'KFX1', u32 count, count * u32 offset, then for each effect:
    u16 width, height, frames, triangles
    width * height u32 pixels (0xAABBGGRR, what MarniCreateTexture takes)
    triangles * 3 * 2 s16 corners' u, v (4096 = the picture's width, height)
    frames * triangles * 3 * 3 s16 corners, DS axes, world units
    triangles u8 model parts

A DS model unit is 99 of the game's: 5.5 on to the DS's world, which is an
18th of the game's (0x2075e7c, 0x2091934).
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cart import Cart, Pack                                    # noqa: E402
from nsbmd import Model                                        # noqa: E402
import costume                                                 # noqa: E402
import knife_models                                            # noqa: E402
import nsbca                                                   # noqa: E402

EFFECTS = ('ef001', 'ef002', 'ef003', 'ef005', 'ef006')
WORLD = 99.0
IDENT = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]


def mul(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(4)) for c in range(4)] for r in range(4)]


def matrix(r, t, s):
    return [[r[0][0] * s[0], r[0][1] * s[1], r[0][2] * s[2], t[0]],
            [r[1][0] * s[0], r[1][1] * s[1], r[1][2] * s[2], t[1]],
            [r[2][0] * s[0], r[2][1] * s[1], r[2][2] * s[2], t[2]],
            [0.0, 0.0, 0.0, 1.0]]


def bake(model, anim):
    parents = knife_models.node_parents(model)
    _, tris = model.triangles(allow_scale=True, allow_rotate=True)
    objs = {o['index']: o for o in anim.objects}

    def local(node, f):
        _, (t, r, s) = model.nodes[node]
        t, s = list(t), list(s)
        o = objs.get(node)
        if o:
            v = nsbca.Animation.sample(o['r'], f, True)
            if v is not None:
                r = v
            for k in range(3):
                v = nsbca.Animation.sample(o['t'][k], f)
                if v is not None:
                    t[k] = v
                v = nsbca.Animation.sample(o['s'][k], f)
                if v is not None:
                    s[k] = v
        return matrix(r, t, s)

    def world(node, f, cache):
        if node not in cache:
            m = local(node, f)
            if node in parents:
                m = mul(world(parents[node], f, cache), m)
            cache[node] = m
        return cache[node]

    w, h = model.materials[0]['w'], model.materials[0]['h']
    uvs = []
    for _, corners in tris:
        for _, _, _, st in corners:
            uvs += [int(round(st[0] * 4096.0 / w)), int(round(st[1] * 4096.0 / h))]
    frames = []
    for f in range(anim.frames):
        cache = {}
        out = []
        for _, corners in tris:
            for node, pos, _, _ in corners:
                m = world(node if node is not None else 0, f, cache)
                for r in range(3):
                    v = m[r][0] * pos[0] + m[r][1] * pos[1] + m[r][2] * pos[2] + m[r][3]
                    out.append(max(-32000, min(32000, int(round(v * WORLD)))))
        frames.append(out)
    return len(tris), uvs, frames, bytes(corners[0][0] or 0 for _, corners in tris)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    rom, out = sys.argv[1:]
    pack = Pack(Cart(rom).file('data/cpac_models.bin'))
    index = costume.model_index(pack)
    blocks = []
    for name in EFFECTS:
        model = Model(pack.entry(0, index[name]))
        anim = knife_models.group_animations(pack, name)[0][1]
        count, uvs, frames, nodes = bake(model, anim)
        w, h, px = model.texture(0)
        b = struct.pack('<4H', w, h, anim.frames, count)
        b += b''.join(struct.pack('<I', p[3] << 24 | p[2] << 16 | p[1] << 8 | p[0]) for p in px)
        b += struct.pack('<%dh' % len(uvs), *uvs)
        for f in frames:
            b += struct.pack('<%dh' % len(f), *f)
        b += nodes + b'\0' * (-len(nodes) & 3)
        blocks.append(b)
        print('%s: %dx%d, %d frames, %d triangles, %d KB' % (name, w, h, anim.frames, count, len(b) // 1024))
    cart = Cart(rom)
    font = cart.file('data/fontds.cfnt')
    shades = {1: 250, 2: 225, 3: 180, 4: 120, 5: 24}
    page = [0] * (128 * 128)
    for n in range(96):
        for y in range(16):
            for x in range(8):
                v = (font[n * 64 + y * 4 + x // 2] >> (4 * (x & 1))) & 15
                if v in shades:
                    s = shades[v]
                    page[((n // 16) * 16 + y) * 128 + (n % 16) * 8 + x] = 0xFF000000 | s << 16 | s << 8 | s
    blocks.append(struct.pack('<4H', 128, 128, 0, 0) + struct.pack('<%dI' % len(page), *page))
    hits = Model(pack.entry(0, index['ef004_en']))
    w, h, px = hits.texture(0)
    # the figures red, a black edge round them, the rest clear (the DS tints them so)
    lit = [p[3] > 128 and p[0] + p[1] + p[2] > 300 for p in px]
    out_px = []
    for y in range(h):
        for x in range(w):
            near = any(lit[(y + dy) * w + x + dx] for dx in (-1, 0, 1) for dy in (-1, 0, 1)
                       if 0 <= x + dx < w and 0 <= y + dy < h)
            out_px.append(0xFFFFFFFF if lit[y * w + x] else 0xFF000000 if near else 0)
    blocks.append(struct.pack('<4H', w, h, 0, 0) + struct.pack('<%dI' % len(out_px), *out_px))
    offset = 8 + 4 * len(blocks)
    head = b'KFX1' + struct.pack('<I', len(blocks))
    for b in blocks:
        head += struct.pack('<I', offset)
        offset += len(b)
    with open(os.path.join(out, 'KFX.BIN'), 'wb') as f:
        f.write(head + b''.join(blocks))


if __name__ == '__main__':
    main()
