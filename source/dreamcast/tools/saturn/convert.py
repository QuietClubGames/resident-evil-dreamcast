"""Turn a Saturn model into a PC-format one the game can load.

    convert.py DISC.bin ENEMY/EM1016.EMD OUT.EMD [--preview PREVIEW.png]

A Saturn model file is the PC-format model followed by the Saturn's own mesh
(see model.py). For the enemies the Saturn release added, the PC-format part
is another enemy's - the Tick carries the Hunter's - so its skeleton and
animations are right and its mesh and texture are not. This writes a PC
model with:

  * everything before the mesh (skeleton, animations) copied as it is;
  * a mesh built from the Saturn one. Part n is the part whose OBJECT id is
    n, coordinates are the Saturn's 16.16 values divided by 16384 (the PC
    model is four times the Saturn's size), every four-sided polygon becomes
    two triangles wound the way the PC models are, lit by its polygon's own
    normal: the Saturn's models are flat-shaded (no Gouraud table), and the
    XPDATA's vertex-normal pointer points at unrelated data;
  * one 256x256 8-bit texture, its colours brightened to the PC's level
    (BRIGHTEN). The Saturn gives each polygon its own small
    16-colour picture - several times more texels in all than a PC model's
    sheet holds - so the pictures are reduced by the largest factor that
    lets them all be packed into the sheet, and the sheet is then reduced to
    255 colours.

Needs Pillow.
"""
import os
import struct
import sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from disc import Disc
from model import parse
from unpack import sections, unpack

SHEET = 256
CBA = 0x7800            # CLUT at (0, 480), as the PC models have it
TSB = 0x0080            # texture page 0, 8-bit


def colour(word):
    return ((word & 31) * 255 // 31, ((word >> 5) & 31) * 255 // 31, ((word >> 10) & 31) * 255 // 31)


# The Saturn paints its model textures darker than the PC's and brightens
# them as it shades the polygons; the PC's lighting does not, so a texture
# taken from the Saturn as it is looks dark beside the PC's own models (the
# owner saw it on the Tick and zombie Wesker). Measured on the zombie, the one
# enemy both releases texture with the same art (EM1010/EM1011: the PC's
# texels average 1.2-1.5 times the Saturn's, about 1.35 over both), the
# pictures are brightened by this much.
BRIGHTEN = 1.35


def brighten(rgb):
    return tuple(min(255, round(c * BRIGHTEN)) for c in rgb)


def pictures(parts, textures, tex, pal):
    """One RGB picture per (texture number, lookup table) pair in use, as the
    PC would light them (BRIGHTEN)."""
    palette = [brighten(colour(w)) for w in struct.unpack('>%dH' % (len(pal) // 2), pal)]
    out = {}
    for part in parts:
        for g in part.polygons:
            key = (g['texno'], g['colno'])
            if key in out:
                continue
            w, h, at = textures[g['texno']]
            base = g['colno'] * 4           # the table is at colno * 8 bytes, two bytes a colour
            image = Image.new('RGB', (w, h))
            px = image.load()
            for y in range(h):
                row = tex[at + y * (w // 2): at + (y + 1) * (w // 2)]
                for x in range(w):
                    index = (row[x // 2] >> 4) if x % 2 == 0 else (row[x // 2] & 15)
                    px[x, y] = palette[min(len(palette) - 1, base + index)]
            out[key] = image
    return out


def pack(sizes):
    """Shelf packing into the sheet. sizes: {key: (w, h)}. Returns {key: (x, y)} or None."""
    order = sorted(sizes, key=lambda k: (-sizes[k][1], -sizes[k][0]))
    x = y = shelf = 0
    places = {}
    for key in order:
        w, h = sizes[key]
        if x + w > SHEET:
            x = 0
            y += shelf
            shelf = 0
        if y + h > SHEET:
            return None
        places[key] = (x, y)
        x += w
        shelf = max(shelf, h)
    return places


def build_sheet(images):
    scale = 1.0
    while True:
        sizes = {k: (max(2, round(im.width * scale)), max(2, round(im.height * scale))) for k, im in images.items()}
        places = pack(sizes)
        if places is not None:
            break
        scale -= 0.01
        if scale < 0.1:
            raise SystemExit('the textures do not fit the sheet at any size')
    sheet = Image.new('RGB', (SHEET, SHEET), (0, 0, 0))
    used = Image.new('L', (SHEET, SHEET), 0)
    for key, image in images.items():
        size = sizes[key]
        small = image if size == image.size else image.resize(size, Image.LANCZOS)
        sheet.paste(small, places[key])
        used.paste(255, places[key] + (places[key][0] + size[0], places[key][1] + size[1]))
    # 255 colours for the pictures; index 0 stays black and marks nothing.
    quantised = sheet.quantize(255, method=Image.MEDIANCUT, dither=Image.NONE)
    palette = quantised.getpalette()[:255 * 3]
    indices = bytearray(SHEET * SHEET)
    q = quantised.load()
    u = used.load()
    for y in range(SHEET):
        for x in range(SHEET):
            indices[y * SHEET + x] = (q[x, y] + 1) if u[x, y] else 0
    clut = [0]
    for i in range(255):
        r, g, b = palette[i * 3:i * 3 + 3] if i * 3 + 2 < len(palette) else (0, 0, 0)
        word = (r * 31 + 127) // 255 | ((g * 31 + 127) // 255) << 5 | ((b * 31 + 127) // 255) << 10
        clut.append(word or 0x0421)         # black would be read as the colour key
    rects = {k: places[k] + sizes[k] for k in images}
    return indices, clut, rects, scale


def build_mesh(parts, objects, rects):
    by_part = {o['pat']: o['id'] for o in objects.values()}
    ordered = sorted(parts, key=lambda p: by_part[p.address])
    table = bytearray()
    blocks = bytearray()
    data_start = len(ordered) * 28
    triangles = 0
    laid = []
    for part in ordered:
        verts = b''.join(struct.pack('<3hH', *[max(-32768, min(32767, int(round(c / 16384.0)))) for c in v], 0)
                         for v in part.points)
        normals = [g['normal'] for g in part.polygons]
        norms = b''.join(struct.pack('<3hH', *[max(-32768, min(32767, int(round(c / 16.0)))) for c in n], 0)
                         for n in normals)
        prims = bytearray()
        count = 0
        for n, g in enumerate(part.polygons):
            x, y, w, h = rects[(g['texno'], g['colno'])]
            x0, x1, y0, y1 = x, x + w - 1, y, y + h - 1
            if g['dir'] & 0x10:
                x0, x1 = x1, x0
            if g['dir'] & 0x20:
                y0, y1 = y1, y0
            uv = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
            a, b, c, d = g['verts']
            # The PC models wind the other way from the Saturn's: A C B, A D C.
            for i, j, k in ((0, 2, 1), (0, 3, 2)):
                tri = (g['verts'][i], g['verts'][j], g['verts'][k])
                if len(set(tri)) < 3:
                    continue                # a Saturn triangle: two corners the same point
                prims += struct.pack('<4B', 9, 6, 0, 0x34)
                prims += struct.pack('<BBHBBHBBH', uv[i][0], uv[i][1], CBA, uv[j][0], uv[j][1], TSB,
                                     uv[k][0], uv[k][1], 0)
                prims += struct.pack('<6H', n, tri[0], n, tri[1], n, tri[2])
                count += 1
        triangles += count
        laid.append((verts, len(part.points), norms, len(normals), prims, count))
    # The PC's layout: every object's triangles, then points, then normals
    # (see ds/costume.py's write_tmd: the mirror's copy of a model depends on it).
    prim_all = b''.join(x[4] for x in laid)
    vert_all = b''.join(x[0] for x in laid)
    vbase = data_start + len(prim_all)
    nbase = vbase + len(vert_all)
    pt = vt = nt = 0
    for verts, nv, norms, nn, prims, count in laid:
        table += struct.pack('<7I', vbase + vt, nv, nbase + nt, nn, data_start + pt, count, 0)
        pt += len(prims)
        vt += len(verts)
        nt += len(norms)
    blocks = prim_all + vert_all + b''.join(x[2] for x in laid)
    body = bytes(table) + bytes(blocks)
    return struct.pack('<3I', 12 + len(body), 0, len(ordered)) + body, triangles


def convert(data):
    packed = sections(data)
    pc = packed[0]
    parts, textures, objects = parse(unpack(packed[1])[0])
    tex = unpack(packed[2])[0]
    directory = struct.unpack_from('<4I', pc, len(pc) - 16)
    tim_at = directory[3]
    clut_len = struct.unpack_from('<I', pc, tim_at + 8)[0]
    image_len = struct.unpack_from('<I', pc, tim_at + 8 + clut_len)[0]
    trailer = pc[tim_at + 8 + clut_len + image_len:len(pc) - 16]

    images = pictures(parts, textures, tex, packed[3])
    indices, clut, rects, scale = build_sheet(images)
    mesh, triangles = build_mesh(parts, objects, rects)
    tim = struct.pack('<II', 0x10, 9)
    tim += struct.pack('<IHHHH', 12 + 512, 0, 480, 256, 1) + struct.pack('<256H', *clut)
    tim += struct.pack('<IHHHH', 12 + SHEET * SHEET, 0, 0, SHEET // 2, SHEET) + bytes(indices)
    head = pc[:directory[2]]
    out = head + mesh + tim + trailer
    out += struct.pack('<4I', directory[0], directory[1], directory[2], directory[2] + len(mesh))
    info = dict(parts=len(parts), triangles=triangles, pictures=len(images), scale=scale,
                texels=sum(im.width * im.height for im in images.values()))
    return out, info, (indices, clut)


def main():
    args = sys.argv[1:]
    preview = None
    if '--preview' in args:
        at = args.index('--preview')
        preview = args[at + 1]
        del args[at:at + 2]
    if len(args) != 3:
        raise SystemExit(__doc__)
    out, info, (indices, clut) = convert(Disc(args[0]).file(args[1]))
    open(args[2], 'wb').write(out)
    print('%s: %d parts, %d triangles, %d pictures of %d texels reduced to %.0f%% a side, %d bytes' % (
        args[2], info['parts'], info['triangles'], info['pictures'], info['texels'], info['scale'] * 100, len(out)))
    if preview:
        path = preview
        sheet = Image.new('RGB', (SHEET, SHEET))
        sheet.putdata([colour(clut[i]) for i in indices])
        sheet.resize((SHEET * 2, SHEET * 2), Image.NEAREST).save(path)
        print('texture sheet drawn to', path)


if __name__ == '__main__':
    main()
