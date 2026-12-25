"""REBIRTH MODE's darts (Deadly Silence touch screen 0xE, room 509): the
pictures for the port's one-screen version (the owner's choice, 7 Nov: the
dartboard - the DS's top screen - fills the screen; the touch screen's
darts-left counter, hand button and back arrow sit in its corners), from
melonDS captures (dreamcast/overrides/sources/rebirth_ds/darts: NAME_top /
NAME_bot, each a DS screen at native 256x192), and its voices.

    rebirth_darts.py ROM SOURCES OVERRIDES_USA

- start_top / start_bot: as it opens (no darts in the board, the lamps out,
  x9); before3_top: two bull's-eyes, two lamps lit; cN_bot: N darts left;
  flight/T_t3_*: a dart landing near the middle (alone in BOX).
Writes REBIRTH/DTBG.RAW (256x256: the board), DTSPR.RAW (256x256: a dart in
the board at (0, 0), the box BOX's size, its tip at TIP; a lamp lit at
(32, 0), 16x16, for the box (x - 8, y - 8); "N left" (the dart icon and
xN) at (0, 64 + 32 (N div 4)) + (48 (N mod 4), 0), 48x30, for the box
(4, 128) of the touch screen; the hand button at (0, 192), the back arrow at
(32, 192), 30x30; the port's aim mark (not the DS's) at (200, 200), 21x21)
and the voices DTVC0285-028A.WAV (STRM: throw, out of darts, bull's-eye;
Jill 0x285-0x287, Chris 0x288-0x28a). RebirthPuzzle.cpp has the same layout.
"""
import os
import struct
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cart import Cart                                           # noqa: E402
from knife_sounds import Sdat                                   # noqa: E402
import knife_music as km                                        # noqa: E402

BOX = (124, 80, 20, 26)         # x, y, w, h: the third dart of flight/T_t3
LAMP = (220, 32)                # the first lamp's box (0xe4 - 8, 0x28 - 8)


def load(src, name):
    return np.array(Image.open(os.path.join(src, name + '.png')).convert('RGB'))


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    rom, src, out = sys.argv[1:]
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    board = load(src, 'start_top')
    page = np.zeros((256, 256, 4), np.uint8)
    page[:192, :, :3] = board
    page[:192, :, 3] = 255
    open(os.path.join(folder, 'DTBG.RAW'), 'wb').write(page.tobytes())
    sheet = np.zeros((256, 256, 4), np.uint8)
    names = sorted(os.listdir(os.path.join(src, 'flight')))
    landed = np.array(Image.open(os.path.join(src, 'flight', [n for n in names if n.startswith('T_t3_')][-1])).convert('RGB'))
    x, y, w, h = BOX
    dart = (np.abs(landed[y:y + h, x:x + w].astype(int) - board[y:y + h, x:x + w].astype(int)).sum(2) > 60)
    sheet[0:h, 0:w, :3] = landed[y:y + h, x:x + w]
    sheet[0:h, 0:w, 3] = dart * 255
    ys, xs = np.nonzero(dart)
    tip = (int(xs[ys == ys.min()].mean()), int(ys.min()))
    lit = load(src, 'before3_top')
    lx, ly = LAMP
    sheet[0:16, 32:48, :3] = lit[ly:ly + 16, lx:lx + 16]
    sheet[0:16, 32:48, 3] = 255
    for n in range(10):
        a = load(src, 'c%d_bot' % n)
        sx, sy = 48 * (n % 4), 64 + 32 * (n // 4)
        sheet[sy:sy + 30, sx:sx + 48, :3] = a[128:158, 4:52]
        sheet[sy:sy + 30, sx:sx + 48, 3] = 255
    bot = load(src, 'start_bot')
    sheet[192:222, 0:30, :3] = bot[159:189, 5:35]
    sheet[192:222, 0:30, 3] = 255
    sheet[192:222, 32:62, :3] = bot[159:189, 219:249]
    sheet[192:222, 32:62, 3] = 255
    # the port's aim mark: a yellow ring and cross (not the DS's art)
    yy, xx = np.mgrid[0:21, 0:21]
    r = np.hypot(xx - 10, yy - 10)
    mark = ((r > 5.5) & (r < 7.5)) | (((xx == 10) | (yy == 10)) & (r < 10.5) & (r > 2.5))
    sheet[200:221, 200:221, 0] = 255
    sheet[200:221, 200:221, 1] = 255
    sheet[200:221, 200:221, 3] = mark * 255
    open(os.path.join(folder, 'DTSPR.RAW'), 'wb').write(sheet.tobytes())
    Image.fromarray(sheet).save(os.path.join(src, 'check_sprites.png'))
    sd = Sdat(Cart(rom).file('data/sound_data_evil.sdat'))
    for number in range(0x285, 0x28b):
        rate, pcm, _ = km.decode(sd.fat(struct.unpack_from('<H', sd.I, sd.info(7)[number])[0]))
        km.write(os.path.join(folder, 'DTVC%04X.WAV' % number), rate, km.to_u8(pcm), None)
    print('darts: DTBG.RAW, DTSPR.RAW (dart %dx%d, tip %d,%d), DTVC0285-028A.WAV' % (w, h, tip[0], tip[1]))


if __name__ == '__main__':
    main()
