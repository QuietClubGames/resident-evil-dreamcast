#!/usr/bin/env python3
"""The pictures make_extreme_assets.py reads, from the player's own games.

    extreme_pictures.py RE2_DISC1 GAME_USA OUT_DIR

RE2_DISC1 is Resident Evil 2's Dreamcast disc 1 (.cdi or .gdi track 3) and
GAME_USA the PC game's USA folder, both read only. Writes to OUT_DIR, as in
dreamcast/overrides/sources/extreme:

    re2_logo.png        COMMON/DATU/EXTITLE1.ADT (an ADT-packed TIM), the
                        "Extreme Battle" logo
    re2_letters.png     COMMON/DATU/RES_MOJI.TIM, the results lettering
    re2_select.png      COMMON/DATU/SELECT_W.TIM, the player select's parts
    select_backdrop.png the PC's Tyrant room picture, STAGE5/RC5132.PAK

The TIMs are turned into PNGs as Research/RE2_Extreme_Battle/scripts/
pictures.py did for the owner's copies (colour 0 see-through, each 5-bit
channel shifted up by 3); the room picture with each channel spread over
0-255 (c << 3 | c >> 2). Checked identical to the owner's on 3 Dec 2026.
"""
import os
import struct
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, 'saturn'))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
from adt import depack          # noqa: E402
from disc import Disc           # noqa: E402


def c15(v):
    return ((v & 31) << 3, ((v >> 5) & 31) << 3, ((v >> 10) & 31) << 3, 0 if v == 0 else 255)


def tim_png(d):
    flag = struct.unpack_from('<I', d, 4)[0]
    bpp = flag & 7
    p = 8
    clut = None
    if flag & 8:
        ln, cx, cy, cw, ch = struct.unpack_from('<IHHHH', d, p)
        clut = struct.unpack_from('<%dH' % cw, d, p + 12)
        p += ln
    ln, ix, iy, iw, ih = struct.unpack_from('<IHHHH', d, p)
    data = d[p + 12:p + ln]
    w = iw * 4 if bpp == 0 else iw * 2 if bpp == 1 else iw
    im = Image.new('RGBA', (w, ih))
    px = im.load()
    for y in range(ih):
        for x in range(w):
            if bpp == 0:
                px[x, y] = c15(clut[(data[y * iw * 2 + x // 2] >> (4 * (x & 1))) & 15])
            elif bpp == 1:
                px[x, y] = c15(clut[data[y * iw * 2 + x]])
            else:
                px[x, y] = c15(struct.unpack_from('<H', data, (y * iw + x) * 2)[0])
    return im


def room_png(path):
    from pak_view import PakDecoder
    t = PakDecoder(open(path, 'rb').read()).run()
    bl, x, y, w, h = struct.unpack_from('<IHHHH', t, 8)
    vals = struct.unpack_from('<%dH' % (w * h), t, 20)
    im = Image.new('RGB', (w, h))
    spread = [(c << 3) | (c >> 2) for c in range(32)]
    im.putdata([(spread[v & 31], spread[(v >> 5) & 31], spread[(v >> 10) & 31]) for v in vals])
    return im


def find(folder, *parts):
    path = folder
    for part in parts:
        hit = [n for n in os.listdir(path) if n.lower() == part.lower()]
        if not hit:
            raise SystemExit('No %s in %s' % ('/'.join(parts), folder))
        path = os.path.join(path, hit[0])
    return path


def main():
    image, game, out = sys.argv[1:4]
    d = Disc(image)
    files = {name.upper(): (lba, size) for name, lba, size in d.walk()}

    def read(name):
        if name not in files:
            raise SystemExit('No %s on %s - is it RE2 disc 1?' % (name, image))
        return d.read(*files[name])

    os.makedirs(out, exist_ok=True)
    tim_png(depack(read('COMMON/DATU/EXTITLE1.ADT'))).save(os.path.join(out, 're2_logo.png'))
    tim_png(read('COMMON/DATU/RES_MOJI.TIM')).save(os.path.join(out, 're2_letters.png'))
    tim_png(read('COMMON/DATU/SELECT_W.TIM')).save(os.path.join(out, 're2_select.png'))
    room_png(find(game, 'Stage5', 'RC5132.PAK')).save(os.path.join(out, 'select_backdrop.png'))
    print('4 pictures written to', out)


if __name__ == '__main__':
    main()
