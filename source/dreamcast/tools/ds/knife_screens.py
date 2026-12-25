"""Master of Knifing's screens for the Dreamcast: Deadly Silence's own, taken
from captures of the game in melonDS (dreamcast/overrides/sources/knife_ds),
each made to fill the one screen; KnifeMode.cpp writes the figures over them.

    knife_screens.py SOURCES KNIFE_DIR GAME_USA_DIR

SOURCES    dreamcast/overrides/sources/knife_ds
KNIFE_DIR  dreamcast/overrides/USA/KNIFE

KMENU0/1.PIX  the logo picture (EDIT_ME_knife_menu_picture.png), GAME START or
              RANKING lit
KCARD0/1.PIX  Chris's and Jill's ID cards
KDIED.PIX     YOU DIED
KSCORE0-3.PIX YOUR SCORE with its figures out, the rank letter C B A S in
KHUD.BIN      the fight screen's Stage tag and ECG pieces
KRANK.PIX     RANKING with its rows taken out
"""
import os
import struct
import sys

from PIL import Image, ImageDraw, ImageEnhance, ImageFont

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from make_config_assets import write_pix                       # noqa: E402

SIZE = (320, 240)


def up(im):
    return im.resize(SIZE, Image.NEAREST)


def hi(im):
    return im.resize(SIZE, Image.LANCZOS)


def rub(img, box):
    """Take the lettering out of a box: each row carries on from its left."""
    x0, y0, x1, y1 = box
    px = img.load()
    for y in range(y0, y1):
        c = px[x0 - 1, y]
        for x in range(x0, x1):
            px[x, y] = c


def status_page(game):
    """data/status.tim's 8-bit sheet, RGB, first palette."""
    b = open(os.path.join(game, 'Data', 'STATUS.TIM'), 'rb').read()
    ln, _, _, cw, ch = struct.unpack_from('<IHHHH', b, 8)
    pal = struct.unpack_from('<%dH' % cw, b, 20)
    at = 8 + ln
    _, _, _, w, h = struct.unpack_from('<IHHHH', b, at)
    d = b[at + 12:]
    im = Image.new('RGB', (w * 2, h))
    for y in range(h):
        for x in range(w * 2):
            v = pal[d[y * w * 2 + x]]
            im.putpixel((x, y), ((v & 31) * 8, (v >> 5 & 31) * 8, (v >> 10 & 31) * 8))
    return im


def hud_page(src, game, path):
    """KHUD.BIN, 128x64 RGBA: the DS's Stage tag with its words out at (0, 0);
    the ECG's words from status.tim (rows 0, 0x20..0x48) in two columns from (0, 32); the ECG's
    screen from status.tim, 48x30, see-through, at (64, 32)."""
    page = Image.new('RGBA', (128, 64), (0, 0, 0, 0))
    tag = Image.open(os.path.join(src, 'hud_top.png')).convert('RGB').crop((0, 168, 124, 192))
    ImageDraw.Draw(tag).rectangle((5, 4, 106, 21), fill=(20, 30, 36))
    page.paste(tag, (0, 0))
    status = status_page(game)
    for i, v in enumerate((0, 0x20, 0x28, 0x30, 0x38, 0x40, 0x48)):
        word = status.crop((0x60, v, 0x80, v + 8)).convert('RGBA')
        word.putdata([(p[0], p[1], p[2], 255 if sum(p[:3]) > 60 else 0) for p in word.getdata()])
        page.paste(word, ((i // 4) * 32, 32 + (i % 4) * 8))
    px = page.load()
    for y in range(30):                     # status.tim's own ECG screen
        for x in range(48):
            px[64 + x, 32 + y] = status.getpixel((76 + x, 190 + y)) + (184,)
    with open(path, 'wb') as f:
        f.write(page.tobytes())


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    src, out, game = sys.argv[1:]
    hud_page(src, game, os.path.join(out, 'KHUD.BIN'))
    op = lambda n: Image.open(os.path.join(src, n)).convert('RGB')

    picture = op('EDIT_ME_knife_menu_picture.png').resize(SIZE, Image.BILINEAR)
    shade = Image.new('RGBA', SIZE, (0, 0, 0, 0))
    ImageDraw.Draw(shade).rectangle((0, 150, 319, 239), fill=(0, 0, 0, 165))
    base = Image.alpha_composite(picture.convert('RGBA'), shade).convert('RGB')
    bottom = hi(op('menu_bottom_hi.png'))
    start = bottom.crop((70, 84, 250, 116))
    ranking = bottom.crop((70, 124, 250, 156))
    mask = lambda c, t: c.convert('L').point(lambda v: 255 if v > t else 0)
    bright = ImageEnhance.Brightness(ranking).enhance(1.7)
    dim = ImageEnhance.Brightness(start).enhance(0.6)
    for n, (a, ta, b, tb) in enumerate(((start, 120, ranking, 90), (dim, 72, bright, 150))):
        m = base.copy()
        m.paste(a, (70, 158), mask(a, ta))
        m.paste(b, (70, 196), mask(b, tb))
        write_pix(m, os.path.join(out, 'KMENU%d.PIX' % n))

    write_pix(up(op('chris_bottom.png')), os.path.join(out, 'KCARD0.PIX'))
    write_pix(up(op('jill_bottom.png')), os.path.join(out, 'KCARD1.PIX'))
    write_pix(up(op('died.png')), os.path.join(out, 'KDIED.PIX'))

    score = hi(op('results_bottom_hi.png'))
    for y, x in ((70, 124), (90, 136), (110, 124), (130, 160)):      # each label's end
        rub(score, (x, y, 306, y + 20))
    rub(score, (240, 170, 306, 190))
    rub(score, (262, 192, 312, 238))
    # the rank letter, standing on RANK's own line
    font = ImageFont.truetype('arial.ttf', 44)
    for n, letter in enumerate('CBAS'):
        page = score.copy()
        d = ImageDraw.Draw(page)
        box = d.textbbox((0, 0), letter, font=font)
        x, y = 288 - (box[0] + box[2]) // 2, 232 - box[3]
        d.text((x + 2, y + 2), letter, font=font, fill=(40, 40, 46))
        d.text((x, y), letter, font=font, fill=(244, 244, 248))
        write_pix(page, os.path.join(out, 'KSCORE%d.PIX' % n))

    rank = hi(op('results_top_hi.png'))
    for y in (70, 110, 150, 190):
        rub(rank, (56, y, 306, y + 22))
    rank.paste(rank.crop((0, 64, 18, 98)), (0, 104))         # the DS's arrow out of the second row
    write_pix(rank, os.path.join(out, 'KRANK.PIX'))
    print('wrote the Master of Knifing screens')


if __name__ == '__main__':
    main()
