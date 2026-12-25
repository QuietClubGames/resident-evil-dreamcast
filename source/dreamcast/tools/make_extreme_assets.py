#!/usr/bin/env python3
"""Build the Extreme Battle menu's files (src/game/ExtremeMenu.cpp).

    EXMENU.PIX   the menu's background, 320x240 (the owner's picture)
    EXLOGO.TIM   the "Extreme Battle" logo, from Resident Evil 2's own
                 (COMMON/DATU/EXTITLE1.ADT on the owner's disc, pulled out by
                 the research scripts in Research/RE2_Extreme_Battle): white
                 lettering in a glow, "Extreme" above "Battle" on a 256x256
                 page. RE2's glow is red; here it is green (red and green
                 swapped, so the white stays white). It is drawn added onto
                 the background (display_texture_rect_add), so it is stored
                 over black, each pixel multiplied by its own opacity.

              Below the logo (from row 176) the menu's four words, spelt
              in RE2's own lettering (white serif capitals with a dark
              outline, from its results sheet COMMON/DATU/RES_MOJI: the
              same letters its Extreme Battle menu shows); --letters.
    EXSELBG.PIX  the PLAYER SELECT screen's fixed part: the Tyrant room's
                 picture darkened, RE2's PLAYER SELECT bar and panels
                 (its SELECT_W sheet); --select --backdrop
    EXSELTX.TIM  RE2's select font, the kits' icons (the game's own,
                 ITEM_ALL.PIX in STATUS.TIM's palette) and the arrows;
                 --icons --icon-palette

Needs Pillow. Example (WSL):

    make_extreme_assets.py --background dreamcast/overrides/sources/extreme/menu_background.png \\
        --logo dreamcast/overrides/sources/extreme/re2_logo.png \
        --letters dreamcast/overrides/sources/extreme/re2_letters.png \\
        --output dreamcast/overrides/USA/Data

The logo's layout is printed (the rows each word takes), for ExtremeMenu.cpp.
"""
import argparse
import os
import struct
import sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_config_assets import write_pix   # noqa: E402


def rgb555(r, g, b):
    return (r * 31 + 127) // 255 | ((g * 31 + 127) // 255) << 5 | ((b * 31 + 127) // 255) << 10


def write_tim8(image, path):
    """An 8-bit TIM: the picture reduced to 256 colours, palette entry 0 black
    (transparent to the game, and adding nothing)."""
    w, h = image.size
    quant = image.convert("RGB").quantize(colors=255, method=Image.Quantize.MEDIANCUT)
    palette = (quant.getpalette() + [0] * 765)[:255 * 3]
    clut = [0x0000]
    for i in range(255):
        r, g, b = palette[i * 3:i * 3 + 3]
        value = rgb555(r, g, b)
        clut.append(value if value != 0 else 0x0000)
    indices = bytes(0 if sum(image.getpixel((x, y))[:3]) < 12 else quant.getpixel((x, y)) + 1
                    for y in range(h) for x in range(w))
    out = struct.pack("<II", 0x10, 9)
    out += struct.pack("<IHHHH", 12 + 512, 0, 480, 256, 1) + struct.pack("<256H", *clut)
    out += struct.pack("<IHHHH", 12 + len(indices), 0, 0, w // 2, h) + indices
    open(path, "wb").write(out)


# RE2's letters on its results sheet (x0, x1 inclusive; rows y0..y0+11).
LETTERS = {}
for ch, x0, x1 in zip("ABCDEFGIKLMNOPRSTU",
                      (1, 16, 30, 44, 59, 72, 85, 103, 113, 128, 141, 155, 169, 184, 198, 213, 226, 239),
                      (13, 24, 39, 54, 67, 80, 96, 106, 123, 136, 152, 165, 180, 192, 208, 220, 235, 249)):
    LETTERS[ch] = (x0, x1, 1)
for ch, x0, x1 in zip("VWXY", (2, 15, 29, 43), (12, 26, 40, 54)):
    LETTERS[ch] = (x0, x1, 15)
for ch, x0, x1 in zip("HJQZ", (114, 129, 141, 157), (123, 136, 152, 164)):
    LETTERS[ch] = (x0, x1, 33)
WORDS = ["LOAD GAME", "GAME START", "RESULT", "EXIT"]
WORD_Y0, WORD_PITCH, WORD_H = 176, 14, 12


def spell(letters, word):
    """The word in RE2's letters, one pixel apart, a space 5 wide."""
    width = sum((LETTERS[c][1] - LETTERS[c][0] + 2) if c != " " else 5 for c in word) - 1
    out = Image.new("RGBA", (width, WORD_H), (0, 0, 0, 0))
    x = 0
    for c in word:
        if c == " ":
            x += 5
            continue
        x0, x1, y0 = LETTERS[c]
        out.paste(letters.crop((x0, y0, x1 + 1, y0 + WORD_H)), (x, 0))
        x += x1 - x0 + 2
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--background", required=True, help="320x240 picture")
    parser.add_argument("--logo", required=True, help="RE2's EXTITLE1 logo as a PNG with opacity")
    parser.add_argument("--letters", required=True, help="RE2's RES_MOJI results sheet as a PNG")
    parser.add_argument("--top", help="the player select's top strip (320x22: the bars and its plate)")
    parser.add_argument("--font", help="the game's Data/fontus.tim (RE1's game text)")
    parser.add_argument("--backdrop", help="the player select's backdrop (the Tyrant room, RC5132)")
    parser.add_argument("--icons", help="the game's Data/ITEM_ALL.PIX")
    parser.add_argument("--icon-palette", help="the game's Data/STATUS.TIM (the icons' palette, row 2)")
    parser.add_argument("--output", required=True)
    args = parser.parse_args()
    os.makedirs(args.output, exist_ok=True)

    background = Image.open(args.background).convert("RGB")
    if background.size != (320, 240):
        background = background.resize((320, 240), Image.LANCZOS)
    write_pix(background, os.path.join(args.output, "EXMENU.PIX"))

    logo = Image.open(args.logo).convert("RGBA")
    green = Image.new("RGB", logo.size)
    src = logo.load()
    dst = green.load()
    for y in range(logo.size[1]):
        for x in range(logo.size[0]):
            r, g, b, a = src[x, y]
            dst[x, y] = (g * a // 255, r * a // 255, b * a // 255)
    letters = Image.open(args.letters).convert("RGBA")
    for i, word in enumerate(WORDS):
        strip = spell(letters, word)
        y = WORD_Y0 + i * WORD_PITCH
        lp = strip.load()
        for yy in range(strip.size[1]):
            for xx in range(strip.size[0]):
                r, g, b, a = lp[xx, yy]
                if a > 0:
                    # never pure black: black is the page's "nothing" colour
                    dst[xx, y + yy] = (max(r, 8), max(g, 8), max(b, 8))
        print("word %-10s at 0,%d  %dx%d" % (word, y, strip.size[0], WORD_H))
    write_tim8(green, os.path.join(args.output, "EXLOGO.TIM"))

    # Where each word lies: the emptiest row between them splits them.
    rows = [sum(1 for x in range(logo.size[0]) if src[x, y][3] > 40) for y in range(logo.size[1])]
    lit = [y for y, n in enumerate(rows) if n]
    split = min(range(60, 110), key=lambda y: rows[y])
    def box(y0, y1):
        xs = [x for y in range(y0, y1) for x in range(logo.size[0]) if src[x, y][3] > 40]
        return min(xs), y0, max(xs) + 1, y1
    print("logo rows %d..%d, split at %d" % (lit[0], lit[-1], split))
    print("Extreme", box(lit[0], split), "Battle", box(split, lit[-1] + 1))
    print("wrote EXMENU.PIX and EXLOGO.TIM to", args.output)

    if args.top and args.font and args.backdrop and args.icons and args.icon_palette:
        build_select(args)


# PLAYER SELECT (Extras.cpp's ExtremeSelect_*): RE2's layout, RE1's art (the
# user's design, 2026-10-23). Along the top the status screen's long bars and
# a grey plate saying PLAYER SELECT (--top, the approved strip); the scene
# between; along the bottom one panel in the inventory's own style - its
# bezel (a double metal ridge, drawn line by line at the colours measured off
# the status screen, square at the corners) round its blue (darker towards
# the top, as the inventory's), a divider of the same ridge - with the name
# and kit typed on the left in RE1's own game text (fontus.tim's 8x14 font)
# and the kit's pictures on the right, three by two, each standing straight
# on the blue (its own shaded square keyed out) with its count in the status
# screen's green digits. Red arrows at the screen's edges. Shared with
# Extras.cpp: change both together.
SEL_PANEL_Y, SEL_PANEL_H, SEL_DIV = 148, 92, 176
SEL_RIDGE = [(24, 32, 24), (50, 58, 49), (71, 72, 64), (49, 56, 48), (28, 37, 28), (49, 56, 48),
             (72, 73, 65), (48, 55, 49)]
SEL_DIVIDER = [(48, 55, 49), (72, 73, 65), (49, 56, 48), (28, 37, 28), (49, 56, 48), (72, 73, 65),
               (48, 55, 49)]
SEL_RULE = (90, 90, 170)                  # under the name
# The kits' first six items, as icons, by the select's order (Chris, Jill,
# Barry, Rebecca, Wesker): icon numbers in ITEM_ALL.PIX (the item's record's
# image type less one, g_ItemMaxQty): 0 knife, 1 Beretta, 2 shotgun, 3 Colt
# Python, 4 flamethrower, 5 grenade launcher, 7 clips, 8 shells, 10 magnum
# rounds, 12/13/14 explosive/acid/flame rounds, 43 ink ribbon, 61 first aid
# spray, 64 green herb, 75 Arrange's Beretta (the Director's Cut's icon).
SEL_ICON_KITS = [
    [1, 2, 4, 7, 8, 61],        # Beretta, shotgun, flamethrower, clips, shells, spray
    [1, 5, 12, 13, 14, 61],     # Beretta, grenade launcher, its three rounds, spray
    [3, 1, 10, 7, 61, 43],      # Colt Python, Beretta, magnum rounds, clips, spray, ribbon
    [75, 2, 7, 8, 61, 64],      # Arrange's Beretta, shotgun, clips, shells, spray, green herb
    [0, 1, 7, 61, 61, 61],      # knife, Beretta, clips, three sprays
]
# The text page (EXSELTX.TIM): RE1's 8x14 game text in rows 0..41 (ASCII 32..
# in rows of 32; 127 the typing cursor), the five kits' pictures from row 44
# (40x30 each, black where the panel shows through), the green digits 0..9
# at (0, 196) (8x8), the red arrows at (96, 196) and (112, 196) (16x20, left
# then right).
SEL_FONT_V, SEL_ICONS_V, SEL_DIGITS_V, SEL_ARROWS = 0, 44, 196, (96, 196)
# fontus.tim's 8x14 font from row 28, 18 to a row: which character each cell
# is (PrintText.cpp's table, its first row as the sheet has it; the full stop
# is row 6's 13th).
FONT_ROWS = [' ' * 12 + '012345', '6789:;,"!??ABCDEFG', 'HIJKLMNOPQRSTUVWXY', r"Z(\)'-.abcdefghijk",
             'lmnopqrstuvwxyz']


def rgb555_to(v):
    return ((v & 31) * 255 // 31, ((v >> 5) & 31) * 255 // 31, ((v >> 10) & 31) * 255 // 31)


def read_tim_any(path, row=0):
    """A TIM (4, 8 or 16 bit) as an RGBA picture; colour 0 transparent."""
    b = open(path, "rb").read()
    flags = struct.unpack_from("<I", b, 4)[0]
    bpp = flags & 3
    at = 8
    clut = None
    if flags & 8:
        n, cx, cy, cw, ch = struct.unpack_from("<IHHHH", b, at)
        clut = struct.unpack_from("<%dH" % cw, b, at + 12 + row * cw * 2)
        at += n
    n, ix, iy, iw, ih = struct.unpack_from("<IHHHH", b, at)
    data = b[at + 12:at + n]
    w = iw * (4 if bpp == 0 else 2 if bpp == 1 else 1)
    im = Image.new("RGBA", (w, ih))
    px = im.load()

    def c(v):
        return rgb555_to(v) + ((0 if v == 0 else 255),)
    for y in range(ih):
        for x in range(w):
            if bpp == 0:
                v = data[y * iw * 2 + x // 2]
                px[x, y] = c(clut[(v >> 4) if x & 1 else (v & 15)])
            elif bpp == 1:
                px[x, y] = c(clut[data[y * iw * 2 + x]])
            else:
                px[x, y] = c(struct.unpack_from("<H", data, (y * iw + x) * 2)[0])
    return im


def select_panel():
    """The bottom panel as it is on the screen (320 x SEL_PANEL_H)."""
    from PIL import ImageDraw
    h = SEL_PANEL_H
    panel = Image.new("RGB", (320, h))
    d = ImageDraw.Draw(panel)
    for i, c in enumerate(SEL_RIDGE):
        d.rectangle((i, i, 319 - i, h - 1 - i), outline=c)
    n = len(SEL_RIDGE)
    for y in range(n, h - n):
        k = (y - n) / (h - 2 * n - 1)
        d.line((n, y, 319 - n, y), fill=(8, 0, int(44 + k * 96)))
    for i, c in enumerate(SEL_DIVIDER):
        d.line((SEL_DIV + i, n, SEL_DIV + i, h - 1 - n), fill=c)
    d.line((12, 25, SEL_DIV - 4, 25), fill=SEL_RULE)
    return panel


def build_select(args):
    from PIL import ImageDraw
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "model"))
    import emdtool
    screen = Image.open(args.backdrop).convert("RGB").resize((320, 240), Image.LANCZOS)
    screen = screen.point(lambda v: v * 45 // 100)
    screen.paste(Image.open(args.top).convert("RGB"), (0, 0))
    panel = select_panel()
    screen.paste(panel, (0, SEL_PANEL_Y))
    write_pix(screen, os.path.join(args.output, "EXSELBG.PIX"))
    # The panel again, drawn over the models (they stand behind it): its first
    # 256 columns at the page's top, the last 64 from row 96.
    over = Image.new("RGB", (256, 256))
    over.paste(panel.crop((0, 0, 256, SEL_PANEL_H)), (0, 0))
    over.paste(panel.crop((256, 0, 320, SEL_PANEL_H)), (0, 96))
    write_tim8(over, os.path.join(args.output, "EXSELPN.TIM"))

    page = Image.new("RGB", (256, 256))
    font = read_tim_any(args.font)
    cells = {}
    for r, row in enumerate(FONT_ROWS):
        for col, ch in enumerate(row):
            if ch != " " and ch not in cells:
                cells[ch] = (col, r)
    cells["."] = (13, 6)
    for ch, (col, r) in cells.items():
        glyph = font.crop((col * 8, 28 + r * 14, col * 8 + 8, 42 + r * 14))
        code = ord(ch)
        page.paste(glyph.convert("RGB"), (((code - 32) % 32) * 8, SEL_FONT_V + ((code - 32) // 32) * 14), glyph)
    for y in range(SEL_FONT_V + 28 + 2, SEL_FONT_V + 28 + 12):          # the typing cursor, cell 127
        for x in range(248 + 1, 248 + 7):
            page.putpixel((x, y), (225, 225, 225))
    tim = emdtool.read_tim(open(args.icon_palette, "rb").read(), 0)
    icons = open(args.icons, "rb").read()
    for row, kit in enumerate(SEL_ICON_KITS):
        for col, icon in enumerate(kit):
            data = icons[icon * 1200:(icon + 1) * 1200]
            for y in range(30):
                for x in range(40):
                    r, g, b = emdtool.rgb555(tim["clut"][2 * tim["cw"] + data[y * 40 + x]])[:3]
                    if r < 48 and g < 40 and b > r + 18:
                        continue                    # its own shaded blue square: the panel shows through
                    page.putpixel((col * 40 + x, SEL_ICONS_V + row * 30 + y), (max(r, 8), max(g, 8), max(b, 8)))
    status = read_tim_any(args.icon_palette)
    for digit in range(10):
        cell = status.crop((128, digit * 8, 136, digit * 8 + 8))
        page.paste(cell.convert("RGB"), (digit * 8, SEL_DIGITS_V), cell)
    d = ImageDraw.Draw(page)
    ax, ay = SEL_ARROWS
    d.polygon([(ax, ay + 10), (ax + 14, ay + 1), (ax + 14, ay + 19)], fill=(200, 20, 20))
    d.polygon([(ax + 16 + 14, ay + 10), (ax + 16, ay + 1), (ax + 16, ay + 19)], fill=(200, 20, 20))
    write_tim8(page, os.path.join(args.output, "EXSELTX.TIM"))
    print("wrote EXSELBG.PIX, EXSELPN.TIM and EXSELTX.TIM to", args.output)


if __name__ == "__main__":
    main()
