"""REBIRTH MODE's number pad (Deadly Silence touch screen 1, room 408): its
pictures, from melonDS captures of the DS screen (dreamcast/overrides/
sources/rebirth_ds/pad, each the lower screen at native 256x192; how they
were taken is in Research/DS_Rebirth/PUZZLES.md).

    rebirth_pad.py SOURCES OVERRIDES_USA

The DS draws the panel as a picture, a lit lamp as a 16x16 sprite at its
place (0x21257ac) and a button held down as a 32x32 sprite at its place
(0x21257f0) for ten updates after a touch.
- start.png: the panel as it opens (lamps 0, 3, 4, 6 and 8 lit);
- pressed_N.png: just after button N was touched.
Writes REBIRTH/PDBG.RAW (256x256 RGBA: the panel with every lamp out, a lit
lamp's place taken from lamp 1's, which is out) and PDSPR.RAW (256x128 RGBA:
a lit lamp at (0,0), 16x16; button N held down at (32 ((N-1) mod 8),
32 + 32 ((N-1) div 8)), 32x32; the pointer at (200, 96), 26x24, from CHSPR).
RebirthPuzzle.cpp has the same layout.
"""
import os
import sys

import numpy as np
from PIL import Image

LAMPS = [(91, 2), (120, 2), (149, 2), (91, 26), (120, 26), (149, 26), (91, 50), (120, 50), (149, 50)]
LIT_AT_START = (0, 3, 4, 6, 8)
BUTTONS = [(70, 81), (116, 81), (162, 81), (70, 120), (116, 120), (162, 120), (70, 159), (116, 159), (162, 159)]


def load(src, name):
    return np.array(Image.open(os.path.join(src, name + '.png')).convert('RGB'))


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, out = sys.argv[1:]
    start = load(src, 'start')
    bg = start.copy()
    ox, oy = LAMPS[1]
    off = start[oy:oy + 16, ox:ox + 16]
    for k in LIT_AT_START:
        x, y = LAMPS[k]
        bg[y:y + 16, x:x + 16] = off
    sheet = np.zeros((128, 256, 4), np.uint8)
    x, y = LAMPS[0]
    sheet[0:16, 0:16, :3] = start[y:y + 16, x:x + 16]
    sheet[0:16, 0:16, 3] = 255
    for n in range(1, 10):
        img = load(src, 'pressed_%d' % n)
        x, y = BUTTONS[n - 1]
        sx, sy = 32 * ((n - 1) % 8), 32 + 32 * ((n - 1) // 8)
        sheet[sy:sy + 32, sx:sx + 32, :3] = img[y:y + 32, x:x + 32]
        sheet[sy:sy + 32, sx:sx + 32, 3] = 255
    chspr = os.path.join(out, 'REBIRTH', 'CHSPR.RAW')
    if os.path.exists(chspr):
        ch = np.frombuffer(open(chspr, 'rb').read(), np.uint8).reshape(128, 256, 4)
        sheet[96:120, 200:226] = ch[48:72, 200:226]
    page = np.zeros((256, 256, 4), np.uint8)
    page[:192, :, :3] = bg
    page[:192, :, 3] = 255
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    open(os.path.join(folder, 'PDBG.RAW'), 'wb').write(page.tobytes())
    open(os.path.join(folder, 'PDSPR.RAW'), 'wb').write(sheet.tobytes())
    Image.fromarray(bg).save(os.path.join(src, 'check_bg.png'))
    Image.fromarray(sheet).save(os.path.join(src, 'check_sprites.png'))
    print('pad: PDBG.RAW, PDSPR.RAW')


if __name__ == '__main__':
    main()
