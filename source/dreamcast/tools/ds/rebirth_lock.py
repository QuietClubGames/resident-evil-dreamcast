"""REBIRTH MODE's number lock (Deadly Silence touch screen 4, room 411): its
pictures, from melonDS captures of the DS screen (dreamcast/overrides/
sources/rebirth_ds/lock, each the lower screen at native 256x192; how they
were taken is in Research/DS_Rebirth/PUZZLES.md).

    rebirth_lock.py SOURCES OVERRIDES_USA

The DS draws the panel as a picture and on it (0x20ca508): a digit in each
of the nine windows (x 0x2125c44, y 47; green, red once solved), the
window being set (a frame at x - 5, 43), the six sums lit when they hold
(0x2125c6c) and the buttons (0x2125ccc, 24x24) sunk and darkened while
pressed or while their number is in a window.
- start.png: as it opens (the windows empty, the frame on the first);
- eight.png: 8 4 3 5 9 1 2 6 in the first eight windows;
- before.png: _ 4 3 5 9 1 2 6 7;
- solved_on.png / solved_off.png: the solved blink, digits red / out (every
  sum lit, no frame);
- right_down.png / left_down.png: just after an arrow was touched.
Writes REBIRTH/NLBG.RAW (256x256 RGBA: the panel, windows empty, sums out,
no frame) and NLSPR.RAW (256x256 RGBA: digit n green at (16 (n-1), 0) and
red at (16 (n-1), 24), 16x24, for the box (x, 47); the frame at (0, 48),
32x40, for the box (x - 8, 40); sum k lit at (32 + 24 k, 48), 24x16, for
the box at its place; button n down at (24 (n-1), 96) and the arrows down
at (0, 128) and (24, 128), 24x25, for the box (x, y); the pointer at
(200, 200), 26x24, from CHSPR). RebirthPuzzle.cpp has the same layout.
"""
import os
import sys

import numpy as np
from PIL import Image

CELLS = [13, 37, 61, 97, 121, 145, 181, 205, 229]          # 0x2125c44
SUMS = [(118, 9), (34, 93), (118, 93), (202, 93), (80, 21), (163, 21)]   # 0x2125c6c
BUTTONS = [(11 + 26 * i, 118) for i in range(9)] + [(93, 158), (139, 158)]   # 0x2125ccc
EIGHT = [8, 4, 3, 5, 9, 1, 2, 6]
SOLUTION = [8, 4, 3, 5, 9, 1, 2, 6, 7]                       # 0x2125c50


def load(src, name):
    return np.array(Image.open(os.path.join(src, name + '.png')).convert('RGB'))


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, out = sys.argv[1:]
    start, eight, before = load(src, 'start'), load(src, 'eight'), load(src, 'before')
    on, off = load(src, 'solved_on'), load(src, 'solved_off')
    right, left = load(src, 'right_down'), load(src, 'left_down')
    # the panel: the window strip from the blink's dark frame (no digits, no frame)
    bg = start.copy()
    bg[38:90] = off[38:90]
    sheet = np.zeros((256, 256, 4), np.uint8)

    def put(img, x, y, w, h, sx, sy, mask=None):
        sheet[sy:sy + h, sx:sx + w, :3] = img[y:y + h, x:x + w]
        sheet[sy:sy + h, sx:sx + w, 3] = 255 if mask is None else mask * 255
    for n in range(1, 10):
        if n in EIGHT:
            c = EIGHT.index(n)
            put(eight, CELLS[c], 47, 16, 24, 16 * (n - 1), 0)
        else:
            put(before, CELLS[8], 47, 16, 24, 16 * (n - 1), 0)
        put(on, CELLS[SOLUTION.index(n)], 47, 16, 24, 16 * (n - 1), 24)
    # the frame: what start has round the first window that the empty strip has not
    fx, fy = CELLS[0] - 8, 40
    diff = (np.abs(start[fy:fy + 40, fx:fx + 32].astype(int) - off[fy:fy + 40, fx:fx + 32].astype(int)).sum(2) > 40)
    put(start, fx, fy, 32, 40, 0, 48, diff.astype(np.uint8))
    for k, (x, y) in enumerate(SUMS):
        put(off, x, y, 24, 16, 32 + 24 * k, 48)
    for n in range(1, 10):
        x, y = BUTTONS[n - 1]
        put(eight if n == 8 else before, x, y, 24, 25, 24 * (n - 1), 96)
    put(left, BUTTONS[9][0], BUTTONS[9][1], 24, 25, 0, 128)
    put(right, BUTTONS[10][0], BUTTONS[10][1], 24, 25, 24, 128)
    chspr = os.path.join(out, 'REBIRTH', 'CHSPR.RAW')
    if os.path.exists(chspr):
        ch = np.frombuffer(open(chspr, 'rb').read(), np.uint8).reshape(128, 256, 4)
        sheet[200:224, 200:226] = ch[48:72, 200:226]
    page = np.zeros((256, 256, 4), np.uint8)
    page[:192, :, :3] = bg
    page[:192, :, 3] = 255
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    open(os.path.join(folder, 'NLBG.RAW'), 'wb').write(page.tobytes())
    open(os.path.join(folder, 'NLSPR.RAW'), 'wb').write(sheet.tobytes())
    Image.fromarray(bg).save(os.path.join(src, 'check_bg.png'))
    Image.fromarray(sheet).save(os.path.join(src, 'check_sprites.png'))
    print('number lock: NLBG.RAW, NLSPR.RAW (frame %d pixels)' % diff.sum())


if __name__ == '__main__':
    main()
