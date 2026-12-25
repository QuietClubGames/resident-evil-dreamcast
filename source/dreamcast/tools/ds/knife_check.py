"""A picture check of knife_models.py: one animation of a converted EMD,
drawn the way the game poses it, beside the same frames worked out straight
from the DS files.

    knife_check.py ROM KNIFE_DIR OUT.png NAME ANIM [FRAMES...]

NAME: an output of knife_models.py (KEM0000, KARM0 ...). Each column is a
frame: top row the EMD posed by the game's rules (game_matrix down the
skeleton), bottom row the DS model posed by its NSBCA. They should match.
"""
import os
import struct
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'model'))
from cart import Cart, Pack                                    # noqa: E402
from nsbmd import Model                                        # noqa: E402
import nsbca                                                   # noqa: E402
import costume                                                 # noqa: E402
import emdtool                                                 # noqa: E402
import knife_models                                            # noqa: E402

W, H = 200, 260


def draw(tris, img, x0, y0, light=(0.3, -0.5, -0.8)):
    """tris: [(p0, p1, p2)] in game space (y down); drawn from the front
    (looking down +z... side on), painter's order."""
    d = ImageDraw.Draw(img)
    pts = [p for t in tris for p in t]
    if not pts:
        return
    ys = [p[1] for p in pts]
    sc = (H - 30) / max(1.0, (max(ys) - min(ys)))
    sc = min(sc, 0.1)
    cx = x0 + W / 2
    top = y0 + 10 - min(ys) * sc
    order = sorted(tris, key=lambda t: -(t[0][2] + t[1][2] + t[2][2]))
    for a, b, c in order:
        n = knife_models_cross([b[k] - a[k] for k in range(3)], [c[k] - a[k] for k in range(3)])
        ln = sum(v * v for v in n) ** 0.5 or 1
        shade = abs(sum(n[k] * light[k] for k in range(3)) / ln)
        g = int(60 + 180 * shade)
        d.polygon([(cx + p[0] * sc, top + p[1] * sc) for p in (a, b, c)], fill=(g, g, int(g * 0.9)))


def knife_models_cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def emd_tris(emd, frame):
    f = emd.frames[frame]
    mats, org = {}, {}
    for i in emd.order():
        r = emdtool.game_matrix(f['angles'][i])
        if i in emd.parent:
            p = emd.parent[i]
            off = [sum(mats[p][a][k] * emd.emr['rel'][i][k] for k in range(3)) for a in range(3)]
            org[i] = [org[p][a] + off[a] for a in range(3)]
            mats[i] = emdtool.m3mul(mats[p], r)
        else:
            org[i] = list(f['pos'])
            mats[i] = r
    out = []
    for i, (verts, normals, prims) in enumerate(emd.objects[:emd.emr['count']]):
        w = [[org[i][a] + sum(mats[i][a][k] * v[k] for k in range(3)) for a in range(3)] for v in verts]
        for corners, uv, cba, tsb in prims:
            out.append(tuple(w[vv] for nn, vv in corners))
    return out


def ds_tris(model, anim, frame):
    names = [nm for nm, _ in model.nodes]
    parents = knife_models.node_parents(model)
    objs = {o['index']: o for o in anim.objects}
    world_m, world_t = {}, {}

    def local(node):
        t, r, s = model.nodes[node][1]
        o = objs.get(node)
        t = list(t)
        if o:
            rr = nsbca.Animation.sample(o['r'], frame, True)
            if rr is not None:
                r = rr
            for k in range(3):
                v = nsbca.Animation.sample(o['t'][k], frame)
                if v is not None:
                    t[k] = v
        return t, knife_models.mm(r, [[s[0], 0, 0], [0, s[1], 0], [0, 0, s[2]]])

    def solve(node):
        if node in world_m:
            return
        t, r = local(node)
        p = parents.get(node)
        if p is None:
            world_m[node], world_t[node] = r, t
            return
        solve(p)
        world_t[node] = [world_t[p][a] + sum(world_m[p][a][k] * t[k] for k in range(3)) for a in range(3)]
        world_m[node] = knife_models.mm(world_m[p], r)
    for node in range(len(names)):
        solve(node)
    _, tris = model.triangles(allow_scale=True)
    out = []
    for material, corners in tris:
        tri = []
        for n, pos, normal, st in corners:
            w = [world_t[n][a] + sum(world_m[n][a][k] * pos[k] for k in range(3)) for a in range(3)]
            tri.append(knife_models.to_pc(w))
        out.append(tuple(tri))
    return out


def main():
    rom, kdir, out, name, anim_no = sys.argv[1:6]
    frames = [int(x) for x in sys.argv[6:]] or [0]
    anim_no = int(anim_no)
    pack = Pack(Cart(rom).file('data/cpac_models.bin'))
    index = costume.model_index(pack)
    table = {e[0]: (e[1], e[2]) for e in knife_models.ENEMIES}
    table.update({a[0]: (a[1], a[2]) for a in knife_models.ARMS})
    ds_name, group = table[name]
    emd = emdtool.Emd(open(os.path.join(kdir, name + '.EMD'), 'rb').read())
    model = Model(pack.entry(0, index[ds_name]))
    anims = knife_models.group_animations(pack, group)
    aname, anim = anims[anim_no]
    img = Image.new('RGB', (W * len(frames), H * 2), (32, 32, 40))
    d = ImageDraw.Draw(img)
    for c, f in enumerate(frames):
        draw(emd_tris(emd, emd.anims[anim_no][f] & 0xFFFF), img, c * W, 0)
        draw(ds_tris(model, anim, f), img, c * W, H)
        d.text((c * W + 4, 4), '%s %s f%d' % (name, aname, f), fill=(255, 255, 255))
    d.text((4, H + 4), 'DS', fill=(255, 200, 120))
    img.save(out)
    print(out)


if __name__ == '__main__':
    main()
