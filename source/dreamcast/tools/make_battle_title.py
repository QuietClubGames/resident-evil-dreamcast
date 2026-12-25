#!/usr/bin/env python3
"""The Battle Game's title screen, from the owner's art.

    make_battle_title.py SOURCES ALPHABET OUT

SOURCES   dreamcast/overrides/sources/battle_title (art.png, logo.png, both 640x480)
ALPHABET  dreamcast/overrides/sources/menu_alphabet.png
OUT       dreamcast/overrides/USA/BATTLE

BTTITLE0.PIX  the art, the band, no words (the logo's way in)
BTTITLE1.PIX  GAME START lit
BTTITLE2.PIX  RANKING lit
BTLOGO.BIN    512x256 RGBA: the logo's BATTLE at (0, 0), its GAME at (0, 128)
              (BattleResults.cpp slides them in; shares BT_* with it)
"""
import os
import sys

from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_config_assets import write_pix                       # noqa: E402

LIT, DIM = 215, 105
START_Y, RANK_Y, BAND_Y = 193, 213, 186


def word(img, alphabet, text, y, shade):
    glyphs = []
    for ch in text:
        if ch == ' ':
            glyphs.append(None)
            continue
        g = ord(ch) - 65
        cell = alphabet.crop(((g % 13) * 18, (g // 13) * 13, (g % 13) * 18 + 18, (g // 13) * 13 + 13))
        box = cell.getbbox()
        glyphs.append(cell.crop((box[0], 0, box[2], 13)))
    x = 160 - sum(6 if g is None else g.width + 1 for g in glyphs) // 2
    for g in glyphs:
        if g is None:
            x += 6
            continue
        ink = Image.merge('RGBA', (*Image.new('RGB', g.size, (shade, shade, shade)).split(), g.getchannel('A')))
        img.paste((0, 0, 0), (x + 1, y + 1), ink)
        img.paste(ink, (x, y), ink)
        x += g.width + 1


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    src, alphabet_path, out = sys.argv[1:]
    alphabet = Image.open(alphabet_path).convert('RGBA')
    if alphabet.size == (468, 52):
        alphabet = alphabet.resize((234, 26), Image.NEAREST)
    art = Image.open(os.path.join(src, 'art.png')).convert('RGBA').resize((320, 240), Image.LANCZOS)
    band = Image.new('RGBA', art.size, (0, 0, 0, 0))
    ImageDraw.Draw(band).rectangle((0, BAND_Y, 319, 239), fill=(0, 0, 0, 165))
    base = Image.alpha_composite(art, band).convert('RGB')
    write_pix(base, os.path.join(out, 'BTTITLE0.PIX'))
    for n, (a, b) in enumerate(((LIT, DIM), (DIM, LIT)), 1):
        page = base.copy()
        word(page, alphabet, 'GAME START', START_Y, a)
        word(page, alphabet, 'RANKING', RANK_Y, b)
        write_pix(page, os.path.join(out, 'BTTITLE%d.PIX' % n))

    logo = Image.open(os.path.join(src, 'logo.png')).convert('RGBA')
    x0, y0, x1, y1 = logo.getbbox()
    alpha = logo.getchannel('A')
    used = [alpha.crop((x, y0, x + 1, y1)).getbbox() is not None for x in range(logo.width)]
    # the widest gap inside the logo is between its words
    best, at, run = 0, 0, 0
    for x in range(x0, x1):
        run = 0 if used[x] else run + 1
        if run > best:
            best, at = run, x - run + 1
    battle = logo.crop((x0, y0, at, y1))
    game = logo.crop((at + best, y0, x1, y1))
    page = Image.new('RGBA', (512, 256), (0, 0, 0, 0))
    page.paste(battle, (0, 0))
    page.paste(game, (0, 128))
    with open(os.path.join(out, 'BTLOGO.BIN'), 'wb') as f:
        f.write(page.tobytes())
    print('BATTLE x %d, %dx%d; GAME x %d, %dx%d; y %d' % (x0, battle.width, battle.height, at + best, game.width, game.height, y0))


if __name__ == '__main__':
    main()
