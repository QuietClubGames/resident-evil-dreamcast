"""Make PC-format costume files from Deadly Silence's character models.

    costume.py ROM GAME_USA_DIR OUT_DIR [--only NAME] [--weapons DIR]

--weapons: a folder of replacement PC weapon files (the weapon fixes the
disc carries, dreamcast/overrides/USA/Players), used in place of the game's
own where it has one.

Writes OUT_DIR/<FOLDER>/ for each costume in COSTUMES: the playable model
(CHAR10/CHAR11/CHAR13.EMD), the same character as a partner (EM1020,
EM1021, EM1023 and EM102C.EMD), and the weapon models (Wxx.EMW) that go
with the playable one. Put them under dreamcast/overrides/USA/Costume/.

The DS models (data/cpac_models.bin, block 0) are NSBMDs on the PC's own
skeleton at a hundredth of the size, the DS's Y and Z the other way up: DS
(x, y, z) is PC (100x, -100y, -100z). Their 15 bones carry the PC parts'
Japanese names (mune = chest, atama = head, koshi = hips, ude/hiji/te =
upper arm/forearm/hand, momo/sune/asi = thigh/shin/foot, L_ = the PC's
first side). So a body is made by keeping the PC model's skeleton and
animations and rebuilding its mesh (triangles, wound the way the PC's are,
with the DS normals) and its texture: the DS's two 128x256 textures are the
PC sheet's two 8-bit pages, each reduced to its own 255 colours.

The DS sheets are laid out differently from the PC's, and the PC's weapon
models take their hand and gun pixels from the PC layout. The DS has its own
weapon models (w<weapon><character>, one mesh of hand and gun each, textured
from the character's sheet), so each PC weapon file is copied with its mesh
swapped for the DS one whose shape matches it; its aiming animations stay.
A PC weapon with no DS counterpart is left out, and the game's own is used -
except the MINIMI and the Ingram (EXTRA_WEAPONS), which the DS never had:
on a DS sheet the PC's pixels for them are not where their meshes look, so
those keep the PC mesh and have its hand and gun pixels copied from the PC
sheet into free corners of the DS one.

The PC body's sixteenth mesh (a small box no bone owns) is kept, with its
pixels copied from the PC sheet into a corner of the DS one that nothing
uses.

Needs Pillow.
"""
import os
import struct
import sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cart import Cart, Pack, lz77
from nsbmd import Model, rgb555

# folder, DS model, the PC models it dresses (under the game's USA folder;
# the first is the playable one, the rest the same character as the partner
# the other scenario meets), the DS weapon models' character digit (the
# DS's em2<digit>00 is the character), the PC weapon files the character
# uses (g_weaponPathTable - Rebecca borrows most of Jill's).
COSTUMES = [
    ('DSNINJA', 'em3200', ['Enemy/Char10.emd', 'Enemy/EM1020.EMD'], '0',
     ['W00', 'W01', 'W02', 'W03', 'W04', 'W05', 'W06', 'W07', 'W0B']),
    ('DSPOLICE', 'em3300', ['Enemy/CHAR11.EMD', 'Enemy/EM1021.EMD'], '1',
     ['W10', 'W11', 'W12', 'W13', 'W14', 'W15', 'W16', 'W17', 'W1B']),
    ('DSCHEER', 'em3500', ['Enemy/CHAR13.EMD', 'Enemy/EM1023.EMD', 'Enemy/EM102C.EMD'], '3',
     ['W30', 'W11', 'W32', 'W13', 'W14', 'W15', 'W16', 'W17', 'W1B']),
]

# PC weapons the DS never had - the MINIMI (W08) and the Ingram (W18), every
# character's file for weapon numbers 13 and 12 - kept as the PC meshes with
# their hand and gun pixels copied onto the DS sheet (body()).
EXTRA_WEAPONS = ['W08', 'W18']

PARTS = {'mune': 0, 'atama': 1, 'koshi': 2, 'L_momo': 3, 'L_sune': 4, 'L_asi': 5, 'R_momo': 6,
         'R_sune': 7, 'R_asi': 8, 'L_ude': 9, 'L_hiji': 10, 'L_te': 11, 'R_ude': 12, 'R_hiji': 13,
         'R_te': 14}
MODEL_BUFFER = 52224 + 8192     # g_entityModelBuffer on the Dreamcast (ENTITY_MODEL_BUFFER_SIZE)
MODEL_REGION = MODEL_BUFFER + 56320 + 16384     # with g_entityModelBuffer2 and the spill guard
JOINT_ROOM = 2048               # the joint structures that follow the model
CBA = (0x7800, 0x7840)          # the two pages' CLUTs, rows 480 and 481
TSB = (0x0080, 0x0081)          # 8-bit, pages 0 and 1


def to_pc(p):
    return (p[0] * 100.0, -p[1] * 100.0, -p[2] * 100.0)


def clamp16(v):
    return max(-32768, min(32767, int(round(v))))


# ----------------------------------------------------------------------------
# PC files
# ----------------------------------------------------------------------------
def pc_tmd(b, at):
    """-> [(verts, normals, [(corner (n, v) * 3, uv * 3, cba, tsb)])] per object."""
    count = struct.unpack_from('<I', b, at + 8)[0]
    base = at + 12
    out = []
    for i in range(count):
        vt, nv, nt, nn, pt, npr, _ = struct.unpack_from('<7I', b, base + i * 28)
        verts = [struct.unpack_from('<3h', b, base + vt + k * 8) for k in range(nv)]
        normals = [struct.unpack_from('<3h', b, base + nt + k * 8) for k in range(nn)]
        prims = []
        o = base + pt
        for k in range(npr):
            ilen = b[o + 1]
            u0, v0, cba, u1, v1, tsb, u2, v2 = struct.unpack_from('<BBHBBHBB', b, o + 4)
            idx = struct.unpack_from('<6H', b, o + 16)
            prims.append((((idx[0], idx[1]), (idx[2], idx[3]), (idx[4], idx[5])),
                          ((u0, v0), (u1, v1), (u2, v2)), cba, tsb))
            o += 4 + ilen * 4
        out.append((verts, normals, prims))
    return out


def write_tmd(objects):
    """objects: [(verts, normals, prims)]. Laid out as the PC's models are:
    the object table, every object's triangles, then every object's points,
    then every object's normals. The game relies on it: the mirror's copy of
    the player (SetupEntityJointAnimation, FUN_0048c020) copies the table up
    to the first object's points and expects the triangles inside that copy;
    points first made the copy just the table, and flipping "its" triangles
    wrote over the room's next allocations (the bathroom crash, room 113)."""
    start = len(objects) * 28
    prim_blocks, vert_blocks, norm_blocks = bytearray(), bytearray(), bytearray()
    places = []
    for verts, normals, prims in objects:
        pt = len(prim_blocks)
        for corners, uv, cba, tsb in prims:
            prim_blocks += struct.pack('<4B', 9, 6, 0, 0x34)
            prim_blocks += struct.pack('<BBHBBHBBH', uv[0][0], uv[0][1], cba, uv[1][0], uv[1][1], tsb,
                                       uv[2][0], uv[2][1], 0)
            prim_blocks += struct.pack('<6H', corners[0][0], corners[0][1], corners[1][0], corners[1][1],
                                       corners[2][0], corners[2][1])
        vt = len(vert_blocks)
        vert_blocks += b''.join(struct.pack('<3hH', *[clamp16(c) for c in v], 0) for v in verts)
        nt = len(norm_blocks)
        norm_blocks += b''.join(struct.pack('<3hH', *[clamp16(c) for c in n], 0) for n in normals)
        places.append((vt, len(verts), nt, len(normals), pt, len(prims)))
    vbase = start + len(prim_blocks)
    nbase = vbase + len(vert_blocks)
    table = b''.join(struct.pack('<7I', vbase + vt, nv, nbase + nt, nn, start + pt, npr, 0)
                     for vt, nv, nt, nn, pt, npr in places)
    return struct.pack('<3I', 0x41, 0, len(objects)) + table + bytes(prim_blocks + vert_blocks + norm_blocks)


def pc_sheet(b, tim):
    """A PC model's TIM -> two 128x256 RGBA pages."""
    clen = struct.unpack_from('<I', b, tim + 8)[0]
    cw, ch = struct.unpack_from('<2H', b, tim + 16)
    clut = struct.unpack_from('<%dH' % (cw * ch), b, tim + 20)
    ilen, ix, iy, iw, ih = struct.unpack_from('<IHHHH', b, tim + 8 + clen)
    px = b[tim + 8 + clen + 12:tim + 8 + clen + 12 + iw * 2 * ih]
    pages = []
    for page in range(2):
        img = Image.new('RGBA', (128, ih))
        img.putdata([(rgb555(c) + (255,)) if c & 0x7FFF else (0, 0, 0, 0)
                     for c in (clut[page * cw + px[y * iw * 2 + page * 128 + x]]
                               for y in range(ih) for x in range(128))])
        pages.append(img)
    return pages


def winding_sign(objects):
    """+1 if the model's triangles turn (v1-v0)x(v2-v0) the way their normals point."""
    total = 0
    for verts, normals, prims in objects:
        for corners, uv, cba, tsb in prims:
            a, b, c = (verts[v] for n, v in corners)
            f = cross(sub(b, a), sub(c, a))
            n = [sum(normals[cn][k] for cn, v in corners) for k in range(3)]
            total += 1 if dot(f, n) > 0 else -1 if dot(f, n) < 0 else 0
    return 1 if total >= 0 else -1


def sub(a, b):
    return tuple(a[k] - b[k] for k in range(3))


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def dot(a, b):
    return sum(a[k] * b[k] for k in range(3))


# ----------------------------------------------------------------------------
# DS -> PC
# ----------------------------------------------------------------------------
def page_of(model, material):
    """Which PC page a DS material's texture is: its name ends in 0 or 1."""
    name = model.materials[material]['tex'] or model.materials[material]['name']
    # Two sheets named apart in other ways (Richard's EM2700_r/EM2701_r,
    # Enrico's EM2800_2/EM2801_2, Forest's EM1601_1/EM1601_2): in name order.
    names = sorted({m['tex'] or m['name'] for m in model.materials})
    if len(names) == 2:
        return names.index(name)
    return 1 if name.endswith('1') else 0


def texel(model, material, st):
    mat = model.materials[material]
    w, h = mat['w'] or 128, mat['h'] or 256
    s, t = st
    repeat_s, repeat_t = (mat['teximg'] >> 16) & 1, (mat['teximg'] >> 17) & 1
    if repeat_s:
        s %= w
    if repeat_t:
        t %= h
    return (max(0, min(w - 1, int(s))), max(0, min(h - 1, int(t))))


def build_objects(model, triangles, world, part_of, flip, count):
    """DS triangles -> PC objects (one per part), each corner in its part's space."""
    objects = [([], [], []) for _ in range(count)]
    keys = [({}, {}) for _ in range(count)]
    for material, corners in triangles:
        nodes = [c[0] for c in corners]
        node = max(set(nodes), key=nodes.count)
        part = part_of(node)
        verts, normals, prims = objects[part]
        vkeys, nkeys = keys[part]
        out = []
        for n, pos, normal, st in corners:
            # A corner placed by another bone: express it in this one's space.
            if n != node:
                pos = tuple(pos[k] + world.get(n, (0, 0, 0))[k] - world.get(node, (0, 0, 0))[k] for k in range(3))
            p = tuple(clamp16(c) for c in to_pc(pos))
            q = (clamp16(normal[0] * 4096), clamp16(-normal[1] * 4096), clamp16(-normal[2] * 4096))
            if p not in vkeys:
                vkeys[p] = len(verts)
                verts.append(p)
            if q not in nkeys:
                nkeys[q] = len(normals)
                normals.append(q)
            out.append(((nkeys[q], vkeys[p]), texel(model, material, st)))
        if flip:
            out = [out[0], out[2], out[1]]
        page = page_of(model, material)
        prims.append((tuple(c for c, uv in out), tuple(uv for c, uv in out), CBA[page], TSB[page]))
    return objects


def ds_pages(model):
    pages = [None, None]
    for k, mat in enumerate(model.materials):
        tex = model.texture(k)
        if tex is None:
            continue
        w, h, px = tex
        img = Image.new('RGBA', (w, h))
        img.putdata(px)
        pages[page_of(model, k)] = img
    return pages


def used_texels(objects, page):
    used = set()
    for verts, normals, prims in objects:
        for corners, uv, cba, tsb in prims:
            if tsb != TSB[page]:
                continue
            us, vs = [p[0] for p in uv], [p[1] for p in uv]
            for v in range(min(vs), max(vs) + 1):
                for u in range(min(us), max(us) + 1):
                    used.add((u, v))
    return used


def free_spot(used, w, h):
    """A w x h rectangle of a 128x256 page that no triangle's box touches."""
    # A summed-area table of the used texels, so each candidate is one sum.
    sat = [[0] * 129 for _ in range(257)]
    for y in range(256):
        row = 0
        for x in range(128):
            row += 1 if (x, y) in used else 0
            sat[y + 1][x + 1] = sat[y][x + 1] + row
    for y in range(0, 256 - h + 1, 2):
        for x in range(0, 128 - w + 1, 2):
            if sat[y + h][x + w] - sat[y][x + w] - sat[y + h][x] + sat[y][x] == 0:
                return x, y
    return None


def texel_blocks(prims):
    """The texture areas a mesh samples, as boxes [x0, y0, x1, y1, prim
    indices]: each triangle's box, merged with any it touches."""
    boxes = []
    for i, (corners, uv, cba, tsb) in enumerate(prims):
        us, vs = [p[0] for p in uv], [p[1] for p in uv]
        boxes.append([min(us), min(vs), max(us), max(vs), [i]])
    merged = True
    while merged:
        merged = False
        out = []
        for b in boxes:
            for o in out:
                if b[0] <= o[2] + 1 and o[0] <= b[2] + 1 and b[1] <= o[3] + 1 and o[1] <= b[3] + 1:
                    o[0], o[1] = min(o[0], b[0]), min(o[1], b[1])
                    o[2], o[3] = max(o[2], b[2]), max(o[3], b[3])
                    o[4] += b[4]
                    merged = True
                    break
            else:
                out.append(b)
        boxes = out
    return boxes


def quantise(page):
    """RGBA page -> (256 CLUT words, 128x256 indices); index 0 is clear."""
    rgb = Image.new('RGB', page.size)
    rgb.paste(page.convert('RGB'))
    q = rgb.quantize(255, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = q.getpalette()[:255 * 3]
    alpha = page.getchannel('A').load()
    qp = q.load()
    indices = bytearray(128 * 256)
    for y in range(256):
        for x in range(128):
            indices[y * 128 + x] = (qp[x, y] + 1) if alpha[x, y] >= 128 else 0
    clut = [0]
    for i in range(255):
        r, g, b = pal[i * 3:i * 3 + 3] if i * 3 + 2 < len(pal) else (0, 0, 0)
        word = (r * 31 + 127) // 255 | ((g * 31 + 127) // 255) << 5 | ((b * 31 + 127) // 255) << 10
        clut.append(word or 0x0421)         # opaque black must not read as clear
    return clut, indices


def write_tim(pages):
    cluts, pix = zip(*(quantise(p) for p in pages))
    tim = struct.pack('<II', 0x10, 9)
    tim += struct.pack('<IHHHH', 12 + 1024, 0, 480, 256, 2) + struct.pack('<512H', *(cluts[0] + cluts[1]))
    rows = b''.join(pix[0][y * 128:(y + 1) * 128] + pix[1][y * 128:(y + 1) * 128] for y in range(256))
    tim += struct.pack('<IHHHH', 12 + len(rows), 0, 0, 128, 256) + rows
    return tim


def part_of(name):
    # One DS model spells R_hiji "R_hij".
    return PARTS.get(name, PARTS.get(name + 'i'))


def skeleton(b):
    """A PC model's (or weapon file's) skeleton, at the start of the file:
    -> (offsets [(x, y, z)] per part, parent per part)."""
    table, length, count, size = struct.unpack_from('<4H', b, 0)
    rel = [list(struct.unpack_from('<3h', b, 8 + i * 6)) for i in range(count)]
    parent = {}
    for i in range(count):
        n, at = struct.unpack_from('<2H', b, table + i * 4)
        for child in b[table + at:table + at + n]:
            parent[child] = i
    return rel, parent


def with_skeleton(b, rel):
    return b[:8] + b''.join(struct.pack('<3h', *[clamp16(c) for c in r]) for r in rel) + b[8 + len(rel) * 6:]


def lowest(objects, rel, parent):
    """How far down (+Y) the model reaches at rest."""
    world = {}
    for i in range(len(rel)):
        base = world[parent[i]] if i in parent else (0, 0, 0)
        world[i] = tuple(base[k] + rel[i][k] for k in range(3))
    return max(world[i][1] + v[1] for i, (verts, normals, prims) in enumerate(objects[:len(rel)]) for v in verts)


def ds_skeleton(model, pc_rel):
    """The DS model's joint offsets in place of the PC model's. The DS gives
    every woman one skeleton - Jill's lengths with wider shoulders - so
    Rebecca's outfits are bigger than her PC model, and their meshes only
    fit their own joints. The root keeps the PC's offset; body() sets its
    height so the feet stand where the PC model's do."""
    rel = [list(r) for r in pc_rel]
    for name, (t, r, s) in model.nodes[1:]:
        part = part_of(name)
        if part != 0:
            rel[part] = [int(round(c)) for c in to_pc(t)]
    return rel


def body(model, pc, player, extras=()):
    """-> (EMD bytes, notes, winding flipped, joints, change to the root's
    height, {weapon name: mesh objects}).
    `player`: the playable model, which is read into the player's own
    buffer; partners go into the room data buffer.
    `extras`: [(name, PC weapon file)] with no DS counterpart, whose hand and
    gun pixels are copied from the PC sheet into room on the DS one; their
    meshes come back with the texture places moved there."""
    directory = struct.unpack_from('<4I', pc, len(pc) - 16)
    tmd_at, tim_at = directory[2], directory[3]
    pc_objects = pc_tmd(pc, tmd_at)
    world, triangles = model.triangles(allow_scale=True, allow_rotate=True)   # em3100 scales its chest, em2900 turns an arm
    names = [n for n, t in model.nodes]
    unknown = [n for n in names[1:] if part_of(n) is None]
    if unknown:
        raise SystemExit('%s: bones with no PC part: %s' % (model.name, unknown))
    want = winding_sign(pc_objects)
    probe = build_objects(model, triangles, world, lambda n: part_of(names[n]) or 0, False, 15)
    flip = winding_sign(probe) != want
    objects = build_objects(model, triangles, world, lambda n: part_of(names[n]) or 0, flip, 15)
    pages = ds_pages(model)
    notes = ['%d triangles (wound %s)' % (len(triangles), 'reversed' if flip else 'as given')]
    pc_rel, parent = skeleton(pc)
    rel = ds_skeleton(model, pc_rel)
    drop = lowest(pc_objects, pc_rel, parent) - lowest(objects, rel, parent)
    rel[0][1] += drop
    moved_joints = max(abs(rel[i][k] - pc_rel[i][k]) for i in range(1, len(rel)) for k in range(3))
    notes.append('joints moved up to %d, root %+d' % (moved_joints, drop))
    pc = with_skeleton(pc, rel)
    # The PC's extra meshes, past the 15 bones: kept, their pixels moved.
    if len(pc_objects) > 15:
        pc_pages = pc_sheet(pc, tim_at)
        for verts, normals, prims in pc_objects[15:]:
            moved = []
            for page in range(2):
                mine = [p for p in prims if p[3] == TSB[page]]
                if not mine:
                    continue
                us = [u for p in mine for u, v in p[1]]
                vs = [v for p in mine for u, v in p[1]]
                x0, y0, x1, y1 = min(us), min(vs), max(us), max(vs)
                spot = free_spot(used_texels(objects, page), x1 - x0 + 1, y1 - y0 + 1)
                if spot is None:
                    notes.append('no room on page %d for the extra mesh; it keeps the PC texture place' % page)
                    moved += mine
                    continue
                pages[page].paste(pc_pages[page].crop((x0, y0, x1 + 1, y1 + 1)), spot)
                dx, dy = spot[0] - x0, spot[1] - y0
                moved += [(c, tuple((u + dx, v + dy) for u, v in uv), cba, tsb) for c, uv, cba, tsb in mine]
                notes.append('extra mesh texture moved to page %d (%d, %d)' % (page, spot[0], spot[1]))
            objects.append((verts, normals, moved))
    # Weapons the DS never had (the PC's MINIMI and Ingram): their pixels
    # into free corners of the DS pages, block by block.
    moved_weapons = {}
    if extras:
        pc_pages = pc_sheet(pc, tim_at)
        taken = [used_texels(objects, page) for page in range(2)]
        for name, pcw in extras:
            (verts, normals, prims), = pc_tmd(pcw, struct.unpack_from('<I', pcw, len(pcw) - 4)[0])
            new_prims = list(prims)
            placed = True
            for page in range(2):
                mine = [i for i, p in enumerate(prims) if p[3] == TSB[page]]
                # Largest first; a block with no room is split into its
                # triangles, each placed on its own.
                queue = sorted(texel_blocks([prims[i] for i in mine]),
                               key=lambda b: -(b[2] - b[0] + 1) * (b[3] - b[1] + 1))
                while queue and placed:
                    x0, y0, x1, y1, members = queue.pop(0)
                    w, h = x1 - x0 + 1, y1 - y0 + 1
                    spot = free_spot(taken[page], w, h)
                    if spot is None:
                        if len(members) == 1:
                            placed = False
                            break
                        singles = []
                        for k in members:
                            uv = prims[mine[k]][1]
                            us, vs = [p[0] for p in uv], [p[1] for p in uv]
                            singles.append([min(us), min(vs), max(us), max(vs), [k]])
                        queue = sorted(queue + singles, key=lambda b: -(b[2] - b[0] + 1) * (b[3] - b[1] + 1))
                        continue
                    pages[page].paste(pc_pages[page].crop((x0, y0, x1 + 1, y1 + 1)), spot)
                    for v in range(spot[1], spot[1] + h):
                        for u in range(spot[0], spot[0] + w):
                            taken[page].add((u, v))
                    dx, dy = spot[0] - x0, spot[1] - y0
                    for k in members:
                        c, uv, cba, tsb = prims[mine[k]]
                        new_prims[mine[k]] = (c, tuple((u + dx, v + dy) for u, v in uv), cba, tsb)
                if not placed:
                    break
            if placed:
                moved_weapons[name] = [(verts, normals, new_prims)]
                notes.append('%s pixels copied in' % name)
            else:
                notes.append('no room for %s\'s pixels; the game\'s own is used' % name)
    mesh = write_tmd(objects)
    tim = write_tim(pages)
    clen = struct.unpack_from('<I', pc, tim_at + 8)[0]
    ilen = struct.unpack_from('<I', pc, tim_at + 8 + clen)[0]
    trailer = pc[tim_at + 8 + clen + ilen:len(pc) - 16]
    out = pc[:tmd_at] + mesh + tim + trailer
    out += struct.pack('<4I', directory[0], directory[1], tmd_at, tmd_at + len(mesh))
    # The player model is read whole into g_entityModelBuffer (src/Globals.h):
    # the part before the texture, with the joints after it, has to stay in
    # the first buffer, and the whole file within the pair and its guard.
    resident = tmd_at + len(mesh)
    if not player:
        notes.append('%d bytes before the texture (the game\'s own: %d)' % (resident, tim_at))
        return out, notes, flip, rel, drop, moved_weapons
    if resident + JOINT_ROOM > MODEL_BUFFER or len(out) > MODEL_REGION:
        raise SystemExit('%s: too big for the player model buffer (%d bytes before the texture, %d in all)'
                         % (model.name, resident, len(out)))
    notes.append('%d bytes before the texture (room for %d)' % (resident, MODEL_BUFFER - JOINT_ROOM))
    return out, notes, flip, rel, drop, moved_weapons


def weapon(model, pc, flip, body_rel, drop):
    """A PC weapon file with its mesh taken from a DS weapon model. A weapon
    file starts with its own copy of the skeleton, which the body takes
    while the weapon is out: it gets the body's joints, its root moved as
    the body's was."""
    rel, parent = skeleton(pc)
    rel = [[rel[0][0], rel[0][1] + drop, rel[0][2]]] + [list(r) for r in body_rel[1:]]
    pc = with_skeleton(pc, rel)
    tmd_at = struct.unpack_from('<I', pc, len(pc) - 4)[0]
    world, triangles = model.triangles()
    objects = build_objects(model, triangles, world, lambda n: 0, flip, 1)
    mesh = write_tmd(objects)
    return pc[:tmd_at] + mesh + struct.pack('<2I', struct.unpack_from('<I', pc, len(pc) - 8)[0], tmd_at)


def pc_weapon(pc, objects, body_rel, drop):
    """A PC weapon file kept whole but for its mesh (`objects`, the same
    mesh with its texture places moved) and its skeleton, which takes the
    body's joints as weapon() does."""
    rel, parent = skeleton(pc)
    rel = [[rel[0][0], rel[0][1] + drop, rel[0][2]]] + [list(r) for r in body_rel[1:]]
    pc = with_skeleton(pc, rel)
    tmd_at = struct.unpack_from('<I', pc, len(pc) - 4)[0]
    mesh = write_tmd(objects)
    return pc[:tmd_at] + mesh + struct.pack('<2I', struct.unpack_from('<I', pc, len(pc) - 8)[0], tmd_at)


def corners(model):
    world, triangles = model.triangles()
    return {tuple(round(c) for c in to_pc(c[1])) for m, cs in triangles for c in cs}


def shape_distance(a, b):
    """How far apart two point sets are: the mean distance from each point to
    the other set's nearest, both ways (PC units)."""
    def one(x, y):
        return sum(min(sum((p[k] - q[k]) ** 2 for k in range(3)) ** .5 for q in y) for p in x) / len(x)
    return (one(a, b) + one(b, a)) / 2


def matching_weapon(pc_verts, candidates):
    """The DS weapon model that is this PC one: the nearest in shape, if it
    has as many corners or is clearly nearer than the next. The DS reworked
    a few of them, so they are seldom identical."""
    scored = sorted((shape_distance(pc_verts, c), n) for n, c in candidates.items())
    (best, name), second = scored[0], scored[1][0] if len(scored) > 1 else 1e9
    # One with exactly as many corners is the same model reworked, unless it
    # is much further off than the nearest (unrelated models can share it).
    same = [(d, n) for d, n in scored if len(candidates[n]) == len(set(pc_verts)) and d < 80]
    if same and same[0][0] <= best * 1.5:
        return same[0][1], same[0][0]
    if best < 60 and second > best * 1.4:
        return name, best
    return None, best


# ----------------------------------------------------------------------------
def model_index(pack):
    """{model name: entry} for block 0, read from each entry's first bytes."""
    names = {}
    for i, (start, size, packed) in enumerate(pack.blocks[0]):
        if not size:
            continue
        raw = pack.data[start:start + size]
        head = lz77_head(raw, 256) if packed else raw[:256]
        if head[:4] != b'BMD0':
            continue
        mdl = struct.unpack_from('<I', head, 16)[0]
        if mdl + 0x40 > len(head):
            continue
        count = head[mdl + 9]
        names_at = mdl + 8 + 12 + count * 4 + 4 + struct.unpack_from('<H', head, mdl + 8 + 12 + count * 4)[0] * count
        names[head[names_at:names_at + 16].split(b'\0')[0].decode('latin-1').lower()] = i
    return names


def lz77_head(data, limit):
    limit = min(limit, struct.unpack_from('<I', data, 0)[0] >> 8)
    out = bytearray()
    at = 4
    while len(out) < limit:
        flags = data[at]
        at += 1
        for bit in range(8):
            if len(out) >= limit:
                break
            if flags & (0x80 >> bit):
                a, b = data[at], data[at + 1]
                at += 2
                for _ in range((a >> 4) + 3):
                    out.append(out[-(((a & 15) << 8 | b) + 1)])
            else:
                out.append(data[at])
                at += 1
    return bytes(out)


def pc_weapon_file(game, weapons, name):
    """A PC weapon file's bytes: the replacement in `weapons` (the weapon
    fixes the disc carries) if there is one, else the game's own; None if
    neither exists."""
    for folder in ([weapons] if weapons else []) + [os.path.join(game, 'Players')]:
        if not os.path.isdir(folder):
            continue
        for f in os.listdir(folder):
            if f.upper() == name + '.EMW':
                return open(os.path.join(folder, f), 'rb').read()
    return None


def main():
    args = sys.argv[1:]
    only = None
    weapons = None
    if '--only' in args:
        k = args.index('--only')
        only = args[k + 1].upper()
        del args[k:k + 2]
    if '--weapons' in args:
        k = args.index('--weapons')
        weapons = args[k + 1]
        del args[k:k + 2]
    if len(args) != 3:
        raise SystemExit(__doc__)
    rom, game, out_dir = args
    pack = Pack(Cart(rom).file('data/cpac_models.bin'))
    index = model_index(pack)
    for entry in COSTUMES:
        if only and entry[0] != only:
            continue
        make(pack, index, game, weapons, out_dir, entry)


def make(pack, index, game, weapons, out_dir, entry):
    """One costume folder: the playable model, its partner models and its
    weapon files (an entry of COSTUMES)."""
    folder, ds_name, pc_models, digit, pc_weapons = entry
    if True:
        os.makedirs(os.path.join(out_dir, folder), exist_ok=True)
        model = Model(pack.entry(0, index[ds_name]))
        flip = None
        extras = [(name, pc_weapon_file(game, weapons, name)) for name in EXTRA_WEAPONS]
        extras = [(name, b) for name, b in extras if b is not None]
        for k, pc_path in enumerate(pc_models):
            pc = open(os.path.join(game, pc_path), 'rb').read()
            emd, notes, wound, rel, drop, moved = body(model, pc, k == 0, extras if k == 0 else ())
            if flip is None:
                flip, body_rel, body_drop = wound, rel, drop
            out_name = os.path.basename(pc_path).upper()
            open(os.path.join(out_dir, folder, out_name), 'wb').write(emd)
            print('%s/%s from %s: %s' % (folder, out_name, ds_name, '; '.join(notes)))
            for name, b in extras:
                if name in moved:
                    open(os.path.join(out_dir, folder, name + '.EMW'), 'wb').write(
                        pc_weapon(b, moved[name], body_rel, body_drop))
                    print('  %s.EMW: the PC mesh, its pixels on the DS sheet' % name)
        models = {n: Model(pack.entry(0, i)) for n, i in index.items()
                  if len(n) == 4 and n[0] == 'w' and n[3] == digit}
        candidates = {n: corners(m) for n, m in models.items()}
        for name in pc_weapons:
            path = os.path.join(game, 'Players', name + '.EMW')
            if not os.path.exists(path):
                continue
            pcw = open(path, 'rb').read()
            pc_verts = pc_tmd(pcw, struct.unpack_from('<I', pcw, len(pcw) - 4)[0])[0][0]
            best, distance = matching_weapon(pc_verts, candidates)
            if best is None:
                print('  %s: no DS weapon matches; the game\'s own is used' % name)
                continue
            open(os.path.join(out_dir, folder, name + '.EMW'), 'wb').write(weapon(models[best], pcw, flip, body_rel, body_drop))
            print('  %s.EMW from %s (shapes %.0f units apart)' % (name, best, distance))


if __name__ == '__main__':
    main()
