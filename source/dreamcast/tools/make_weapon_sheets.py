"""Make the weapon sheets: one per playable character, and one per costume.

    make_weapon_sheets.py GAME_USA_DIR OVERRIDES_USA_DIR

GAME_USA_DIR is the game's own USA folder (read only). OVERRIDES_USA_DIR is
dreamcast/overrides/USA: the weapon fixes in its Players/ are read in place
of the game's files, its Costume/<FOLDER>/ are the extra costumes, and the
sheets are written there - Players/CHAR10W.TIM (Chris), CHAR11W.TIM (Jill),
CHAR12W.TIM (Barry) and CHAR13W.TIM (Rebecca) for the game's own outfits, and the same names in
each costume folder that has that character's playable model.

Why. A weapon file (Players/Wxx.EMW) is the hand and the gun in one mesh,
textured from a character's sheet: the gun from pixels painted for it, the
hand from skin- and glove-coloured spots anywhere on the sheet - parts of the
ear and the hair among them. A costume's sheet is painted differently, so
its weapons sampled whatever the costume has in those places: black hands,
skin-coloured guns, the shotgun's black top. The game's own outfits have
the same fault wherever a character draws a weapon painted for someone
else's sheet (NATIVE): Chris's Ingram, Jill's MINIMI and every weapon
Rebecca borrows from Jill come out in skin and face colours.

The same sheet serves the character as the partner the other scenario
meets (EM1020/EM1021/EM1023, on the playable models' sheets), so the
partners' weapon files (Players/WS2xx.TMD) are laid out on it too, and a
costume folder that dresses only the partner gets a sheet from that model.

A weapon sheet is the same size and kind as a character's (256x256, 8-bit,
two 128-wide pages each with its own palette), and the game loads it beside
the player's own (EntityModelLoader.cpp, "Weapon sheets"):

- Page 0 holds the guns: every page-0 texel a weapon's gun samples, in the
  colour the sheet it was painted for has there - exactly, whatever the
  costume.
- Page 1 holds the hands, at the same places on the page as the weapons'
  hand pixels on page 0 - a layout fixed for each character, whatever the
  costume. Where the character holds its own weapon in its own outfit they
  are those pixels. Otherwise they are recoloured (recolour): the painted
  fist keeps its detail, and its colours become the ones the costume's bare
  right hand (mesh object 14, the one a weapon replaces) has where the
  original bare hand has them - gloves, skin and sleeves follow the costume.

Two weapons painted for different sheets can want the same texel with
different colours (Jill's MINIMI, painted for Chris's sheet, against her
own weapons). The character's own weapons keep their places; the other's
triangles there are moved to free room on the page, and that character
gets its own copy of the weapon file with them repointed - Players/W08J.EMW
for Jill's MINIMI, the letter C, J or R for Chris, Jill or Rebecca - which
the game reads in place of the shared file while it has a weapon sheet.

Around every texel a weapon samples, DILATE more are painted the same way,
so filtering at a triangle's edge blends nothing foreign in. Each page's
colours are kept exactly (a page holds well under 256).

Which triangles are the hand: each weapon mesh is made of separate pieces
(triangles joined by shared vertices), and the hand is always the largest -
the same rule the game applies when it loads a weapon (WeaponHandToSheet).
Only page-0 triangles move to page 1; every shipped weapon's are.
"""
import math
import os
import struct
import sys

CHARACTERS = [
    # sheet, playable model, the partner model (the same character met in the
    # other scenario, on the same sheet), the weapon files the character
    # draws - as the player (g_weaponPathTable; its first, W00/W10/W30, is
    # the empty hand's slot, whose mesh is never drawn) and as the partner
    # (g_charWeaponTmdTable, CharacterNpc.cpp) - and the letter of the
    # character's own copies
    ('CHAR10W.TIM', 'CHAR10.EMD', 'EM1020.EMD',
     ['W01', 'W02', 'W03', 'W04', 'W05', 'W06', 'W07', 'W0B', 'W18', 'W08', 'WS202'], 'C'),
    ('CHAR11W.TIM', 'CHAR11.EMD', 'EM1021.EMD',
     ['W11', 'W12', 'W13', 'W14', 'W15', 'W16', 'W17', 'W1B', 'W18', 'W08', 'WS212'], 'J'),
    ('CHAR13W.TIM', 'CHAR13.EMD', 'EM1023.EMD',
     ['W11', 'W32', 'W13', 'W14', 'W15', 'W16', 'W17', 'W1B', 'W18', 'W08', 'WS232', 'WS236'], 'R'),
    # Barry: the partner in Jill's game, and a player block the original
    # never uses (g_weaponPathTable block 2 lists Chris's weapon files) -
    # every gun he could hold either way, so a playable Barry is ready.
    ('CHAR12W.TIM', 'CHAR12.EMD', 'EM1022.EMD',
     ['W01', 'W02', 'W03', 'W04', 'W05', 'W06', 'W07', 'W0B', 'W18', 'W08', 'WS224', 'WS225'], 'B'),
]


def native(weapon_name):
    """The model whose sheet a weapon file was painted for (seen by drawing
    each on every playable sheet): Chris's W0x, the MINIMI and the
    flamethrower, Jill's other W1x and the Ingram, Rebecca's handgun W32; the partners' WS2<n>x, where n
    is the character (Barry's and Wesker's on their own sheets)."""
    # Jill's flamethrower, W15, is Chris's W05 mesh with her animations: it
    # was painted for his sheet (she never gets one in the game).
    # Arrange's handguns (dc/arrange.py puts them in Players/): the Beretta
    # repainted on the Director's Cut's Chris and Jill, kept in
    # overrides/sources/dc/.
    if weapon_name in ('W0F', 'W1F', 'W3F'):      # W3F: Jill's on Rebecca's mesh (arrange.py)
        return DC_SHEET + ('CHAR10.EMD' if weapon_name == 'W0F' else 'CHAR11.EMD')
    if weapon_name in ('W08', 'W15'):
        return 'CHAR10.EMD'
    if weapon_name in ('W18',):
        return 'CHAR11.EMD'
    if weapon_name.startswith('WS2'):
        return {'0': 'CHAR10.EMD', '1': 'CHAR11.EMD', '2': 'CHAR12.EMD', '3': 'CHAR13.EMD',
                '4': 'EM1024.EMD'}[weapon_name[3]]
    return {'0': 'CHAR10.EMD', '1': 'CHAR11.EMD', '3': 'CHAR13.EMD'}[weapon_name[1]]


def extension(weapon_name):
    """A player's weapon is an EMW (the mesh with its aiming animations), a
    partner's a bare TMD."""
    return '.TMD' if weapon_name.startswith('WS') else '.EMW'


DC_SHEET = 'dc:'         # native() prefix: a model in overrides/sources/dc/
ARRANGE_WEAPONS = {'C': ['W0F'], 'J': ['W1F'], 'R': ['W3F']}   # added when Players/ has them
HAND_OBJECT = 14        # the bare right hand, which a weapon's mesh replaces
TEXTURED_TRIANGLE = 0x34000609
DILATE = 2              # texels painted around the hand's, for filtering
DIRECT_HANDS = ('B',)   # characters whose costume fists copy the hand (hand_transfer)
# Skeletons. A player's weapon file (EMW) starts with its own copy of the
# skeleton, which the body takes while the weapon is out. Block 2's files are
# Chris's, so a playable Barry (Extreme Battle) would take Chris's joints with
# a weapon out; his copies - every one, moved or not - get his own (FIT). The
# same for the costume folders that dress Chris in another body (FIT_FOLDERS,
# Extreme Battle's Wesker, model/make_extreme_people.py): Chris's copies, in
# the folder, with the folder's body's joints - which the game reads before
# Players/ (Re1DcWeaponCopyPath). The other characters' own files already
# carry their skeletons; Rebecca's (Jill's joints) are left as they are.
FIT = {'B': 'CHAR12.EMD'}
FIT_FOLDERS = ('XWESKER',)
EMPTY_HAND = 'W00'      # Chris's and Barry's empty hand: no mesh drawn, but the unarmed moves and a skeleton


def skeleton_of(b):
    """A model's or weapon file's joint offsets, at the start of the file."""
    count = struct.unpack_from('<H', b, 4)[0]
    return [struct.unpack_from('<3h', b, 8 + i * 6) for i in range(count)]


def fitted(b, rel):
    """A weapon file with `rel`'s joint offsets in place of its own."""
    count = struct.unpack_from('<H', b, 4)[0]
    n = min(count, len(rel))
    return b[:8] + b''.join(struct.pack('<3h', *rel[i]) for i in range(n)) + b[8 + n * 6:]


def find(folder, name):
    """`name` in `folder`, whatever its case; None if it is not there."""
    if not os.path.isdir(folder):
        return None
    for f in os.listdir(folder):
        if f.upper() == name.upper():
            return os.path.join(folder, f)
    return None


def tmd(b, at):
    """-> [(verts, [(vertex index * 3, uv * 3, cba, tsb, header, offset)])]
    per object; offset is where the primitive starts in `b`."""
    count = struct.unpack_from('<I', b, at + 8)[0]
    base = at + 12
    out = []
    for i in range(count):
        vt, nv, nt, nn, pt, npr, _ = struct.unpack_from('<7I', b, base + i * 28)
        verts = [struct.unpack_from('<3h', b, base + vt + k * 8) for k in range(nv)]
        prims = []
        o = base + pt
        for k in range(npr):
            header = struct.unpack_from('<I', b, o)[0]
            u0, v0, cba, u1, v1, tsb, u2, v2 = struct.unpack_from('<BBHBBHBB', b, o + 4)
            idx = struct.unpack_from('<6H', b, o + 16)
            prims.append(((idx[1], idx[3], idx[5]), ((u0, v0), (u1, v1), (u2, v2)), cba, tsb, header, o))
            o += 4 + b[o + 1] * 4
        out.append((verts, prims))
    return out


class Sheet:
    """A model's TIM: CLUT rows (raw 16-bit colours) and 8-bit pixels."""
    def __init__(self, b, at):
        self.flags = struct.unpack_from('<I', b, at + 4)[0]
        clen, self.cx, self.cy, self.cw, ch = struct.unpack_from('<IHHHH', b, at + 8)
        self.clut = [list(struct.unpack_from('<%dH' % self.cw, b, at + 20 + r * self.cw * 2)) for r in range(ch)]
        ilen, self.px, self.py, iw, self.h = struct.unpack_from('<IHHHH', b, at + 8 + clen)
        self.w = iw * 2
        self.pixels = bytearray(b[at + 8 + clen + 12:at + 8 + clen + 12 + self.w * self.h])
        if self.w != 256 or self.cw != 256 or ch != 2:
            raise SystemExit('unexpected sheet: %dx%d, %d CLUT rows of %d' % (self.w, self.h, ch, self.cw))

    def colour(self, page, row, u, v):
        u = max(0, min(127, u))
        v = max(0, min(self.h - 1, v))
        return self.clut[row][self.pixels[v * self.w + page * 128 + u]]

    def write(self, path):
        clut = b''.join(struct.pack('<%dH' % self.cw, *row) for row in self.clut)
        out = struct.pack('<2I', 0x10, self.flags)
        out += struct.pack('<IHHHH', 12 + len(clut), self.cx, self.cy, self.cw, len(self.clut)) + clut
        out += struct.pack('<IHHHH', 12 + len(self.pixels), self.px, self.py, self.w // 2, self.h) + bytes(self.pixels)
        open(path, 'wb').write(out)


def model(path):
    b = open(path, 'rb').read()
    directory = struct.unpack_from('<4I', b, len(b) - 16)
    return tmd(b, directory[2]), Sheet(b, directory[3])


def weapon(path):
    """-> (verts, prims, bytes) of a weapon file: an EMW, its mesh at the
    offset in its last word, or a TMD, the mesh itself."""
    b = open(path, 'rb').read()
    at = 0 if path.upper().endswith('.TMD') else struct.unpack_from('<I', b, len(b) - 4)[0]
    (verts, prims), = tmd(b, at)
    return verts, prims, b


def hand_piece(prims):
    """The indices of the weapon's hand: the largest set of textured
    triangles joined by shared vertex indices (the first such, on a tie).
    WeaponHandToSheet (EntityModelLoader.cpp) applies the same rule."""
    parent = list(range(len(prims)))

    def root(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i
    owner = {}
    usable = [p[4] == TEXTURED_TRIANGLE for p in prims]
    for i, p in enumerate(prims):
        if not usable[i]:
            continue
        for v in p[0]:
            if v in owner:
                a, b = root(i), root(owner[v])
                if a != b:
                    parent[max(a, b)] = min(a, b)
            else:
                owner[v] = i
    size = {}
    for i in range(len(prims)):
        if usable[i]:
            size[root(i)] = size.get(root(i), 0) + 1
    if not size:
        return set()
    best = max(size, key=lambda r: (size[r], -r))
    return {i for i in range(len(prims)) if usable[i] and root(i) == best}


def inside(uv, x, y):
    """Barycentric coordinates of (x, y) in the UV triangle (None if it is degenerate)."""
    (x0, y0), (x1, y1), (x2, y2) = uv
    den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2)
    if den == 0:
        return None
    a = ((y1 - y2) * (x - x2) + (x2 - x1) * (y - y2)) / den
    b = ((y2 - y0) * (x - x2) + (x0 - x2) * (y - y2)) / den
    return a, b, 1 - a - b


def clamp_bary(w):
    a, b, c = (max(0.0, k) for k in w)
    s = a + b + c
    return (a / s, b / s, c / s) if s > 0 else (1 / 3, 1 / 3, 1 / 3)


def covered(uv):
    """The texels a UV triangle samples: those whose centres it covers, and
    every texel its edges pass through - some weapons' triangles are thin
    slivers, or lines with no area at all, which the game still samples
    along."""
    out = set()
    us = [p[0] for p in uv]
    vs = [p[1] for p in uv]
    for v in range(min(vs), max(vs) + 1):
        for u in range(min(us), max(us) + 1):
            w = inside(uv, u + .5, v + .5)
            if w is not None and min(w) >= 0:
                out.add((min(u, 127), min(v, 255)))
    for k in range(3):
        (u0, v0), (u1, v1) = uv[k], uv[(k + 1) % 3]
        steps = 4 * max(abs(u1 - u0), abs(v1 - v0), 1)
        for s in range(steps + 1):
            t = s / steps
            out.add((min(int(u0 + (u1 - u0) * t), 127), min(int(v0 + (v1 - v0) * t), 255)))
    return out


def blocks(prims, indices):
    """The triangles `indices` grouped into blocks that share texels:
    [(triangle indices, texels)]."""
    groups = []
    for i in indices:
        texels = covered(prims[i][1])
        joined = [g for g in groups if g[1] & texels]
        for g in joined:
            groups.remove(g)
        groups.append(([i] + [k for g in joined for k in g[0]],
                       texels.union(*[g[1] for g in joined])))
    return groups


def free_spot(taken, texels):
    """A shift (du, dv) that puts `texels` and DILATE texels around them on
    the page where nothing is taken; None if there is no room."""
    us = [t[0] for t in texels]
    vs = [t[1] for t in texels]
    x0, y0, x1, y1 = min(us), min(vs), max(us), max(vs)
    w, h = x1 - x0 + 1 + 2 * DILATE, y1 - y0 + 1 + 2 * DILATE
    for top in range(0, 256 - h + 1):
        for left in range(0, 128 - w + 1):
            if all((u, v) not in taken for v in range(top, top + h) for u in range(left, left + w)):
                return left + DILATE - x0, top + DILATE - y0
    return None


class Layout:
    """Where each weapon's pixels go on one character's weapon sheet.

    pages[p] maps a texel of page p (0 guns, 1 hands) to (model, texel): the
    sheet a weapon was painted for and the place on its page 0 the colour
    comes from. Weapons are laid in order, the character's own first; a
    block of triangles whose texels another weapon, painted for a different
    sheet, already holds is moved to free room on the page, and the weapon
    then needs a copy of its own file for this character (moved)."""
    def __init__(self):
        self.pages = [{}, {}]
        self.moved = {}         # weapon name: {primitive offset: new uv}

    def add(self, name, prims, hand, painted_for):
        for page, members in ((0, [i for i in range(len(prims)) if i not in hand]), (1, sorted(hand))):
            members = [i for i in members
                       if prims[i][3] & 0x1F == 0 and prims[i][4] == TEXTURED_TRIANGLE]
            taken = self.pages[page]
            for indices, texels in blocks(prims, members):
                if all(taken.get(t, (painted_for,))[0] == painted_for for t in texels):
                    du = dv = 0
                else:
                    shift = free_spot(self.reserved(page), texels)
                    if shift is None:
                        raise SystemExit('%s: no room on page %d for a block of %d texels' % (name, page, len(texels)))
                    du, dv = shift
                    for i in indices:
                        self.moved.setdefault(name, {})[prims[i][5]] = \
                            tuple((u + du, v + dv) for u, v in prims[i][1])
                for u, v in texels:
                    taken.setdefault((u + du, v + dv), (painted_for, (u, v)))

    def reserved(self, page):
        """The texels taken, and the DILATE rings that will be painted around them."""
        out = set()
        for u, v in self.pages[page]:
            for du in range(-DILATE, DILATE + 1):
                for dv in range(-DILATE, DILATE + 1):
                    out.add((u + du, v + dv))
        return out

    def with_rings(self, page):
        """pages[page] and DILATE rings around its texels, each ring texel
        from beside the place its neighbour's colour comes from."""
        texels = dict(self.pages[page])
        ring = set(texels)
        for _ in range(DILATE):
            grown = set()
            for u, v in ring:
                name, (su, sv) = texels[(u, v)]
                for du in (-1, 0, 1):
                    for dv in (-1, 0, 1):
                        t = (u + du, v + dv)
                        if 0 <= t[0] < 128 and 0 <= t[1] < 256 and t not in texels:
                            texels[t] = (name, (su + du, sv + dv))
                            grown.add(t)
            ring = grown
        return texels


def moved_copy(b, uvs):
    """A weapon file's bytes with the UVs of the primitives at the offsets in
    `uvs` replaced."""
    out = bytearray(b)
    for at, uv in uvs.items():
        for k, (u, v) in enumerate(uv):
            out[at + 4 + k * 4] = u
            out[at + 5 + k * 4] = v
    return bytes(out)


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def closest_on_triangle(p, a, b, c):
    """-> (squared distance, barycentric) of the point of abc nearest p."""
    ab, ac, ap = sub(b, a), sub(c, a), sub(p, a)
    d1, d2 = dot(ab, ap), dot(ac, ap)
    if d1 <= 0 and d2 <= 0:
        w = (1, 0, 0)
    else:
        bp = sub(p, b)
        d3, d4 = dot(ab, bp), dot(ac, bp)
        cp = sub(p, c)
        d5, d6 = dot(ab, cp), dot(ac, cp)
        vc = d1 * d4 - d3 * d2
        vb = d5 * d2 - d1 * d6
        va = d3 * d6 - d5 * d4
        if d3 >= 0 and d4 <= d3:
            w = (0, 1, 0)
        elif vc <= 0 and d1 >= 0 and d3 <= 0:
            t = d1 / (d1 - d3)
            w = (1 - t, t, 0)
        elif d6 >= 0 and d5 <= d6:
            w = (0, 0, 1)
        elif vb <= 0 and d2 >= 0 and d6 <= 0:
            t = d2 / (d2 - d6)
            w = (1 - t, 0, t)
        elif va <= 0 and (d4 - d3) >= 0 and (d5 - d6) >= 0:
            t = (d4 - d3) / ((d4 - d3) + (d5 - d6))
            w = (0, 1 - t, t)
        else:
            s = 1.0 / (va + vb + vc)
            w = (1 - (vb + vc) * s, vb * s, vc * s)
    q = tuple(a[i] * w[0] + b[i] * w[1] + c[i] * w[2] for i in range(3))
    d = sub(p, q)
    return dot(d, d), w


def triangles_of(objects):
    verts, prims = objects
    return [([verts[i] for i in p[0]], p) for p in prims if p[4] == TEXTURED_TRIANGLE]


def sample(sheet, prim, w):
    """The sheet's colour at barycentric `w` of a triangle's UVs."""
    u = sum(prim[1][k][0] * w[k] for k in range(3))
    v = sum(prim[1][k][1] * w[k] for k in range(3))
    row = max(0, min(1, ((prim[2] >> 6) & 0x1FF) - 480))
    return sheet.colour(prim[3] & 1, row, int(math.floor(u)), int(math.floor(v)))


def nearest_point(point, triangles):
    best = None
    for corners, prim in triangles:
        d, w = closest_on_triangle(point, *corners)
        if best is None or d < best[0]:
            best = (d, w, prim)
    return best[1], best[2]


def rgb(c):
    return (c & 31, (c >> 5) & 31, (c >> 10) & 31)


def raw(r, g, b, stp):
    return (max(0, min(31, int(round(r)))) | max(0, min(31, int(round(g)))) << 5 |
            max(0, min(31, int(round(b)))) << 10 | stp)


def colour_map(base_hand, base_sheet, costume_hand, costume_sheet):
    """{game's colour: [costume colours]}: each texel of the game's own bare
    hand, and the colour of the same place on the costume's bare hand (the
    nearest point of it - the two hands are the same open pose). A
    costume's hand is not always where the game's is about the wrist, or
    the same size, so it is first fitted to the game's hand's box."""
    pairs = {}

    def box(triangles):
        points = [p for corners, prim in triangles for p in corners]
        return [(min(p[i] for p in points), max(p[i] for p in points)) for i in range(3)]
    base_triangles = triangles_of(base_hand)
    base_box = box(base_triangles)
    costume_box = box(triangles_of(costume_hand))

    def fit(p):
        return tuple(base_box[i][0] + (p[i] - costume_box[i][0]) *
                     (base_box[i][1] - base_box[i][0]) / max(1, costume_box[i][1] - costume_box[i][0])
                     for i in range(3))
    costume_triangles = [([fit(p) for p in corners], prim) for corners, prim in triangles_of(costume_hand)]
    for corners, prim in base_triangles:
        uv = prim[1]
        us = [p[0] for p in uv]
        vs = [p[1] for p in uv]
        for v in range(min(vs), max(vs) + 1):
            for u in range(min(us), max(us) + 1):
                w = inside(uv, u + .5, v + .5)
                if w is None or min(w) < 0:
                    continue
                point = tuple(sum(corners[k][i] * w[k] for k in range(3)) for i in range(3))
                w2, prim2 = nearest_point(point, costume_triangles)
                pairs.setdefault(sample(base_sheet, prim, w), []).append(sample(costume_sheet, prim2, w2))
    return pairs


def hand_transfer(base_hand, costume_hand, costume_sheet):
    """A function from a texel of the game's own sheet (page 0, u, v) to the
    costume's colour at the same place on the hand: the texel's place on the
    game's bare hand (the triangle whose UVs cover it, and where in it), the
    nearest point of the costume's hand there (fitted to the game's hand's
    box, as colour_map does), and the costume sheet's colour at that point.
    So a fist the weapon borrows from the hand's pixels shows the costume's
    hand as it is painted - glove, skin, knuckles where they are - rather
    than colours matched by likeness. None where the texel is not on the
    bare hand (the weapon's own painting); recolour serves those."""
    base_triangles = triangles_of(base_hand)

    def box(triangles):
        points = [p for corners, prim in triangles for p in corners]
        return [(min(p[i] for p in points), max(p[i] for p in points)) for i in range(3)]
    base_box = box(base_triangles)
    costume_box = box(triangles_of(costume_hand))

    def fit(p):
        return tuple(base_box[i][0] + (p[i] - costume_box[i][0]) *
                     (base_box[i][1] - base_box[i][0]) / max(1, costume_box[i][1] - costume_box[i][0])
                     for i in range(3))
    costume_triangles = [([fit(p) for p in corners], prim) for corners, prim in triangles_of(costume_hand)]
    cache = {}

    def at(u, v):
        if (u, v) not in cache:
            found = None
            for corners, prim in base_triangles:
                if prim[3] & 1:
                    continue                # page 1 of the game's sheet
                w = inside(prim[1], u + .5, v + .5)
                if w is None or min(w) < -0.02:
                    continue
                w = clamp_bary(w)
                point = tuple(sum(corners[k][i] * w[k] for k in range(3)) for i in range(3))
                w2, prim2 = nearest_point(point, costume_triangles)
                found = sample(costume_sheet, prim2, w2)
                break
            cache[(u, v)] = found
        return cache[(u, v)]
    return at


def recolour(pairs):
    """A function from a pixel colour of the game's own hand to the costume's:
    the colour is matched to the nearest colours of the game's bare hand,
    which become what the costume's bare hand has in the same places,
    keeping the pixel's own light and shade - so a fist keeps its painted
    knuckles and folds, in the costume's skin or gloves."""
    keys = list(pairs)
    # The typical colour each one becomes: the median by brightness. Where
    # the hands do not quite line up (a seam, a thumb) a few samples land on
    # the wrong material, and a mean would mix glove and skin into brown.
    typical = {}
    for k in keys:
        ranked = sorted((sum(rgb(c)), c) for c in pairs[k])
        typical[k] = rgb(ranked[len(ranked) // 2][1])
    weight = {k: len(pairs[k]) for k in keys}
    cache = {}

    def apply(c):
        if c not in cache:
            here = rgb(c)
            near = sorted(keys, key=lambda k: sum((a - b) ** 2 for a, b in zip(here, rgb(k))))[:4]
            total = 0.0
            mapped = [0.0, 0.0, 0.0]
            for k in near:
                d = math.sqrt(sum((a - b) ** 2 for a, b in zip(here, rgb(k))))
                f = weight[k] / (1.0 + d) ** 2
                total += f
                shade = (sum(here) + 1.0) / (sum(rgb(k)) + 1.0)
                for i in range(3):
                    mapped[i] += f * typical[k][i] * shade
            cache[c] = raw(mapped[0] / total, mapped[1] / total, mapped[2] / total, c & 0x8000) \
                if c & 0x7FFF else c
        return cache[c]
    return apply


def palette(colours):
    """A 256-entry palette holding `colours`, and each colour's index. More
    than 256 are reduced to the most used, the rest to their nearest."""
    count = {}
    for c in colours:
        count[c] = count.get(c, 0) + 1
    kept = sorted(count, key=lambda c: (-count[c], c))[:256]
    index = {c: i for i, c in enumerate(kept)}
    for c in count:
        if c not in index:
            r = rgb(c)
            index[c] = min(range(len(kept)), key=lambda i: sum((x - y) ** 2 for x, y in zip(r, rgb(kept[i]))))
    return kept + [0] * (256 - len(kept)), index, max(0, len(count) - 256)


def make_sheet(template, pages):
    """A sheet shaped like `template`, page p holding pages[p] ({(u, v): raw
    colour}) on a palette of its own (row p); everything else index 0."""
    sheet = Sheet.__new__(Sheet)
    sheet.__dict__.update(template.__dict__)
    sheet.pixels = bytearray(sheet.w * sheet.h)
    sheet.clut = []
    reduced = 0
    for p, colours in enumerate(pages):
        row, index, merged = palette(colours.values())
        sheet.clut.append(row)
        reduced += merged
        for (u, v), c in colours.items():
            sheet.pixels[v * sheet.w + p * 128 + u] = index[c]
    return sheet, reduced


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    game, overrides = sys.argv[1:]
    costume_root = os.path.join(overrides, 'Costume')
    players = os.path.join(overrides, 'Players')
    models = {}

    dc_sources = os.path.join(os.path.dirname(os.path.abspath(overrides)), 'sources', 'dc')

    def default_model(name):
        if name not in models:
            if name.startswith(DC_SHEET):
                models[name] = model(find(dc_sources, name[len(DC_SHEET):]))
            else:
                models[name] = model(find(os.path.join(game, 'Enemy'), name))
        return models[name]
    for sheet_name, model_name, partner_name, weapon_names, letter in CHARACTERS:
        weapon_names = weapon_names + [
            n for n in ARRANGE_WEAPONS.get(letter, [])
            if find(players, n + '.EMW') and find(dc_sources, native(n)[len(DC_SHEET):])]
        layout = Layout()
        files = {}
        for name in sorted(weapon_names, key=lambda n: native(n) != model_name):
            path = find(players, name + extension(name)) or find(os.path.join(game, 'Players'), name + extension(name))
            verts, prims, b = weapon(path)
            files[name] = b
            layout.add(name, prims, hand_piece(prims), native(name))
        os.makedirs(players, exist_ok=True)
        fit = None
        if letter in FIT:
            fit = skeleton_of(open(find(players, FIT[letter]) or find(os.path.join(game, 'Enemy'), FIT[letter]) or
                                   find(os.path.join(overrides, 'Enemy'), FIT[letter]), 'rb').read())

        def own_copy(name):
            """The character's copy of a weapon file, or None if it needs none."""
            data = moved_copy(files[name], layout.moved[name]) if name in layout.moved else None
            if extension(name) == '.EMW' and fit is not None:
                data = fitted(data or files[name], fit)
            return data
        if fit is not None:
            path = find(players, EMPTY_HAND + '.EMW') or find(os.path.join(game, 'Players'), EMPTY_HAND + '.EMW')
            open(os.path.join(players, EMPTY_HAND + letter + '.EMW'), 'wb').write(fitted(open(path, 'rb').read(), fit))
        for name in weapon_names:
            copy = find(players, name + letter + extension(name))
            data = own_copy(name)
            if data is not None:
                open(copy or os.path.join(players, name + letter + extension(name)), 'wb').write(data)
            elif copy:
                os.remove(copy)
        guns, hands = layout.with_rings(0), layout.with_rings(1)

        def build(target):
            """The sheet for the character drawn as `target` (objects, sheet)."""
            pages = [{}, {}]
            for t, (n, source) in guns.items():
                pages[0][t] = default_model(n)[1].colour(0, 0, *source)
            maps = {}
            for t, (n, source) in hands.items():
                colour = default_model(n)[1].colour(0, 0, *source)
                if target is default_model(n):
                    pages[1][t] = colour
                    continue
                if n not in maps:
                    objects, sheet = default_model(n)
                    maps[n] = (hand_transfer(objects[HAND_OBJECT], target[0][HAND_OBJECT], target[1]),
                               recolour(colour_map(objects[HAND_OBJECT], sheet,
                                                   target[0][HAND_OBJECT], target[1])))
                # The direct copy for Barry's sheets (his AGENT outfit's fists came
                # out smeared by the likeness match); the others keep the
                # likeness match they were checked with.
                direct = maps[n][0](*source[-2:]) if letter in DIRECT_HANDS else None
                pages[1][t] = direct if direct is not None else maps[n][1](colour)
            return make_sheet(default_model(model_name)[1], pages)

        sheet, reduced = build(default_model(model_name))
        sheet.write(os.path.join(players, sheet_name))
        print('Players/%s: guns %d texels, hands %d%s%s' % (
            sheet_name, len(layout.pages[0]), len(layout.pages[1]),
            ''.join('; %s%s%s with %d triangles moved' % (n, letter, extension(n), len(m))
                    for n, m in sorted(layout.moved.items())),
            '; %d colours reduced' % reduced if reduced else ''))
        if not os.path.isdir(costume_root):
            continue
        for folder in sorted(os.listdir(costume_root)):
            # The hands come from the costume's playable model, or from its
            # partner model where the folder dresses only the partner.
            path = find(os.path.join(costume_root, folder), model_name) or                 find(os.path.join(costume_root, folder), partner_name)
            if path is None:
                continue
            sheet, reduced = build(model(path))
            sheet.write(os.path.join(costume_root, folder, sheet_name))
            print('Costume/%s/%s%s' % (folder, sheet_name, ': %d colours reduced' % reduced if reduced else ''))
            if folder.upper() in FIT_FOLDERS and find(os.path.join(costume_root, folder), model_name):
                body = skeleton_of(open(find(os.path.join(costume_root, folder), model_name), 'rb').read())
                path = find(players, EMPTY_HAND + '.EMW') or find(os.path.join(game, 'Players'), EMPTY_HAND + '.EMW')
                open(os.path.join(costume_root, folder, EMPTY_HAND + letter + '.EMW'), 'wb').write(
                    fitted(open(path, 'rb').read(), body))
                written = [EMPTY_HAND + letter]
                for name in weapon_names:
                    if extension(name) != '.EMW':
                        continue
                    data = moved_copy(files[name], layout.moved[name]) if name in layout.moved else files[name]
                    open(os.path.join(costume_root, folder, name + letter + '.EMW'), 'wb').write(fitted(data, body))
                    written.append(name + letter)
                print('Costume/%s: %s fitted to its skeleton' % (folder, ', '.join(written)))


if __name__ == '__main__':
    main()
