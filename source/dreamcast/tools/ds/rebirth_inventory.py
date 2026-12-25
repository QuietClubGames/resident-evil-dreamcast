"""REBIRTH MODE's inventory: Deadly Silence's own status screen (the owner's
mock-up D), made from captures of the DS screen in melonDS
(dreamcast/overrides/sources/rebirth_ds, its lower screen at native size)
and scaled by 1.25 to the Dreamcast's 320x240 (the DS screen is the same
4:3 shape).

    rebirth_inventory.py SOURCES OVERRIDES_USA

SOURCES        dreamcast/overrides/sources/rebirth_ds
OVERRIDES_USA  dreamcast/overrides/USA

The captures (each the melonDS window: a 25-row menu bar, the DS's upper
screen, then the lower one):
  inv_top_map / inv_top_file / inv_top_exit  the cursor on MAP / FILE / EXIT
  inv_item_gun / inv_item_gun2 / inv_item_spray  the cursor on an item
  inv_cmd_equip / inv_cmd_equip_off / inv_cmd_use / inv_cmd_combine /
  inv_cmd_check / inv_cmd_back  choosing a command
  inv6_top_map  a six-slot character's (Chris's) screen, the cursor on MAP
  inv_radio_items / inv_top_radio / inv_cmd_use_r  with the radio (its flag,
    0x7f of 0x213be00, set in melonDS): its tab as a word, lit, and greyed
    while a command is chosen
(Jill's, a gun equipped and two sprays held; Chris's, a spray held. Taken
with the screen settled: captures made while it was still changing had a red
glow over its left side that the DS's screen does not keep.)

Writes REBIRTH/RBINV.BIN: "RBIV", u16 piece count, u16 0, then the
background texture (512x256 RGBA, the screen at 0,0), the pieces' texture
(512x256 RGBA), then per piece u16 u, v, w, h (texels) and s16 x, y (where
it goes on the 320x240 screen), in the order of PIECES. The background is
the screen with every item, the ECG trace, the gun in the round window and
the words taken out: the game draws those.

Writes REBIRTH/RBINV6.BIN too: "RBI6", u16 0, u16 0, then the six-slot
background (512x256 RGBA). The DS draws a six-slot character's screen on a
background of its own (0x2124ff0: per layout a background, the boxes' places
- 0x21250bc, three a row at x 28/76/124 - and their neighbours): it is the
eight-slot one but for the boxes' part, which is taken from inv6_top_map.
"""
import os
import struct
import sys

from PIL import Image

SCALE = 1.25
MENU_BAR = 25 + 192             # the lower screen's first row in a capture

# where each piece sits on the DS's lower screen (x0, y0, x1, y1)
TOP = [(1, 1, 61, 29), (62, 1, 122, 29), (122, 1, 182, 29), (183, 1, 242, 29)]       # MAP FILE radio EXIT
CMD = [(6, 116, 70, 142), (75, 116, 139, 142), (143, 116, 209, 142), (210, 116, 245, 142)]
SLOTS = [(2 + 48 * k + (1 if k == 3 else 0), 35 + 40 * r, 47 + 48 * k + (1 if k == 3 else 0), 71 + 40 * r)
         for r in range(2) for k in range(4)]
SLOTS6 = [(26 + 48 * k, 35 + 40 * r, 71 + 48 * k, 71 + 40 * r) for r in range(2) for k in range(3)]
GRID = (0, 35, 194, 112)        # where the six-slot screen differs from the eight-slot one
ECG = (196, 33, 256, 77)
GUN = (196, 77, 256, 119)

# (name, capture, rect) - the order is the game's (RebirthInventory.cpp)
PIECES = [
    ('MAP_HI', 'inv_top_map', TOP[0]), ('FILE_HI', 'inv_top_file', TOP[1]), ('EXIT_HI', 'inv_top_exit', TOP[3]),
    ('MAP_OFF', 'inv_cmd_use', TOP[0]), ('FILE_OFF', 'inv_cmd_use', TOP[1]), ('RADIO_OFF', 'inv_cmd_use', TOP[2]),
    ('EXIT_OFF', 'inv_cmd_use', TOP[3]),
    ('EQUIP_LBL', 'inv_item_gun2', CMD[0]), ('USE_LBL', 'inv_item_spray', CMD[0]),
    ('COMBN_LBL', 'inv_item_gun2', CMD[1]), ('CHECK_LBL', 'inv_item_gun2', CMD[2]), ('BACK_LBL', 'inv_item_gun2', CMD[3]),
    ('EQUIP_ON', 'inv_cmd_equip', CMD[0]), ('EQUIP_OFF', 'inv_cmd_equip_off', CMD[0]),
    ('USE_ON', 'inv_cmd_use', CMD[0]), ('USE_OFF', 'inv_cmd_combine', CMD[0]),
    ('COMBN_ON', 'inv_cmd_combine', CMD[1]), ('COMBN_OFF', 'inv_cmd_use', CMD[1]),
    ('CHECK_ON', 'inv_cmd_check', CMD[2]), ('CHECK_OFF', 'inv_cmd_use', CMD[2]),
    ('BACK_ON', 'inv_cmd_back', CMD[3]), ('BACK_RED', 'inv_cmd_use', CMD[3]),
    ('CURSOR', 'inv_item_spray', SLOTS[1]),
    ('RADIO_LBL', 'inv_radio_items', TOP[2]), ('RADIO_HI', 'inv_top_radio', TOP[2]),
    ('RADIO_OFF_R', 'inv_cmd_use_r', TOP[2]),
]


def lower(sources, name):
    im = Image.open(os.path.join(sources, name + '.png')).convert('RGB')
    return im.crop((0, MENU_BAR, 256, MENU_BAR + 192))


def clean_background(sources):
    bg = lower(sources, 'inv_top_map')
    base = lower(sources, 'inv_item_gun2')
    bg.paste(base.crop(TOP[0]), TOP[0][:2])                         # MAP not lit
    for k in range(4):                                              # the first row's items out
        bg.paste(bg.crop(SLOTS[4 + k]), SLOTS[k][:2])
    # the ECG panel: each row as its left end has it (the grid lines, no
    # trace, no word), the trace taken out across all the captures first
    caps = [lower(sources, n) for n in ('inv_top_map', 'inv_item_gun', 'inv_item_gun2', 'inv_item_spray',
                                        'inv_cmd_use', 'inv_cmd_combine', 'inv_cmd_check', 'inv_cmd_back')]
    x0, y0, x1, y1 = ECG
    px = bg.load()
    for y in range(y0 + 1, y1 - 1):
        left = min((c.getpixel((x0 + 3, y)) for c in caps), key=sum)
        for x in range(x0 + 2, x1):
            if px[x, y] != left and sum(px[x, y]) < 600:
                px[x, y] = left
    # the round window: the gun out, each point filled with the blue its ring has
    gx0, gy0, gx1, gy1 = GUN
    cx, cy = (gx0 + gx1 - 4) / 2.0, (gy0 + gy1) / 2.0
    rings = {}
    for y in range(gy0, gy1):
        for x in range(gx0, gx1):
            r, g, b = px[x, y]
            if b > r + 25 and b > 70:
                rings.setdefault(int(((x - cx) ** 2 + (y - cy) ** 2) ** 0.5), []).append((r, g, b))
    if not rings:
        return bg
    avg = {d: tuple(sum(c[i] for c in ring) // len(ring) for i in range(3)) for d, ring in rings.items()}
    outer = max(avg)

    def ring_colour(d):
        # the nearest radius that kept some of its blue (the centre is all gun)
        for k in range(0, 40):
            for dd in (d + k, d - k):
                if dd in avg:
                    return avg[dd]
        return (0, 0, 0)
    for y in range(gy0 + 3, gy1):           # (its first rows are the ECG panel's last grid line)
        for x in range(gx0, gx1):
            d = int(((x - cx) ** 2 + (y - cy) ** 2) ** 0.5)
            r, g, b = px[x, y]
            blue = b > r + 25 and b > 70 and g < b + 10
            if d <= outer and not blue:
                px[x, y] = ring_colour(d)
            elif d > outer and not blue and d < outer + 6 and max(r, g, b) > 40:
                px[x, y] = (0, 0, 0)                         # the gun and its count past the ring: the panel's black
            elif d >= outer + 6 and g > 120 and r < 110:
                px[x, y] = (0, 0, 0)
    return bg


def clean_background6(sources, bg8):
    """The eight-slot background with the six-slot boxes' part, its item out."""
    six = lower(sources, 'inv6_top_map')
    six.paste(six.crop(SLOTS6[1]), SLOTS6[0][:2])                   # the spray out: box 1's empty look
    bg = bg8.copy()
    bg.paste(six.crop(GRID), GRID[:2])
    return bg


def up(im):
    w, h = im.size
    return im.resize((max(1, round(w * SCALE)), max(1, round(h * SCALE))), Image.LANCZOS)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    sources, out = sys.argv[1:]
    bg8 = clean_background(sources)
    bg = up(bg8).convert('RGBA')
    sheet = Image.new('RGBA', (512, 256), (0, 0, 0, 0))
    sheet.paste(bg.resize((320, 240), Image.LANCZOS), (0, 0))
    sheet6 = Image.new('RGBA', (512, 256), (0, 0, 0, 0))
    sheet6.paste(up(clean_background6(sources, bg8)).convert('RGBA').resize((320, 240), Image.LANCZOS), (0, 0))
    pieces = Image.new('RGBA', (512, 256), (0, 0, 0, 0))
    table = bytearray()
    u = v = row_h = 0
    clean = None
    for name, cap, rect in PIECES:
        img = lower(sources, cap).crop(rect)
        if name == 'CURSOR':
            # only its red frame: the slot under it is the background's
            img = img.convert('RGBA')
            p = img.load()
            for y in range(img.height):
                for x in range(img.width):
                    r, g, b, _ = p[x, y]
                    p[x, y] = (r, g, b, 255) if (r > 120 and g < 90 and b < 90) else (0, 0, 0, 0)
        piece = up(img).convert('RGBA')
        if u + piece.width > 512:
            u, v, row_h = 0, v + row_h + 1, 0
        if v + piece.height > 256:
            raise SystemExit('the pieces do not fit 512x256')
        pieces.paste(piece, (u, v))
        table += struct.pack('<4H2h', u, v, piece.width, piece.height,
                             round(rect[0] * SCALE), round(rect[1] * SCALE))
        u += piece.width + 1
        row_h = max(row_h, piece.height)
    os.makedirs(os.path.join(out, 'REBIRTH'), exist_ok=True)
    data = struct.pack('<4sHH', b'RBIV', len(PIECES), 0) + sheet.tobytes() + pieces.tobytes() + bytes(table)
    open(os.path.join(out, 'REBIRTH', 'RBINV.BIN'), 'wb').write(data)
    data6 = struct.pack('<4sHH', b'RBI6', 0, 0) + sheet6.tobytes()
    open(os.path.join(out, 'REBIRTH', 'RBINV6.BIN'), 'wb').write(data6)
    sheet.crop((0, 0, 320, 240)).save(os.path.join(sources, 'preview_background.png'))
    sheet6.crop((0, 0, 320, 240)).save(os.path.join(sources, 'preview_background6.png'))
    pieces.save(os.path.join(sources, 'preview_pieces.png'))
    print('RBINV.BIN: background and %d pieces, %d bytes; RBINV6.BIN %d bytes' % (len(PIECES), len(data), len(data6)))


if __name__ == '__main__':
    main()
