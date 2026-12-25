"""REBIRTH MODE's five switches (Deadly Silence touch screen 5, room 504):
their pictures, from melonDS captures of the DS screen (dreamcast/overrides/
sources/rebirth_ds/switches, each the lower screen at native 256x192; how
they were taken is in Research/DS_Rebirth/PUZZLES.md).

    rebirth_switches.py SOURCES OVERRIDES_USA

The DS draws the panel as a picture and on it (0x20cadbc): the presses left
as a digit (0x79, 8; green, red when out), five lamps (0x2125d00, y 0x2c)
lit while they flash, and five switches (0x2125d4c, 24x40) drawn 2 lower
and lit when on.
- start.png: as it opens (5, every switch off, no lamp lit);
- dN.png: N presses left, green; d0red.png: none left, red, every lamp lit;
- allon.png: solved, every switch on, no lamp lit.
Writes REBIRTH/FSBG.RAW (256x256 RGBA: start) and FSSPR.RAW (256x128 RGBA:
digit n green at (16 n, 0), red 0 at (96, 0), 16x24, for the box
(121, 8); lamp i lit at (24 i, 24), 24x24, for (x_i, 44); switch i on at
(24 i, 48), 24x44, for (x_i, 88); the pointer at (200, 96), 26x24, from
CHSPR). RebirthPuzzle.cpp has the same layout.
"""
import os
import sys

import numpy as np
from PIL import Image

LAMPS = [0x1a, 0x47, 0x74, 0xa1, 0xce]          # 0x2125d00
SWITCHES = [0x1b, 0x48, 0x75, 0xa2, 0xcf]       # 0x2125d4c


def load(src, name):
    return np.array(Image.open(os.path.join(src, name + '.png')).convert('RGB'))


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, out = sys.argv[1:]
    start = load(src, 'start')
    sheet = np.zeros((128, 256, 4), np.uint8)

    def put(img, x, y, w, h, sx, sy):
        sheet[sy:sy + h, sx:sx + w, :3] = img[y:y + h, x:x + w]
        sheet[sy:sy + h, sx:sx + w, 3] = 255
    for n, name in enumerate(('d0', 'd1', 'd2', 'd3', 'd4', 'start')):
        put(load(src, name), 121, 8, 16, 24, 16 * n, 0)
    red, allon = load(src, 'd0red'), load(src, 'allon')
    put(red, 121, 8, 16, 24, 96, 0)
    for i, x in enumerate(LAMPS):
        put(red, x, 44, 24, 24, 24 * i, 24)
    for i, x in enumerate(SWITCHES):
        put(allon, x, 88, 24, 44, 24 * i, 48)
    chspr = os.path.join(out, 'REBIRTH', 'CHSPR.RAW')
    if os.path.exists(chspr):
        ch = np.frombuffer(open(chspr, 'rb').read(), np.uint8).reshape(128, 256, 4)
        sheet[96:120, 200:226] = ch[48:72, 200:226]
    page = np.zeros((256, 256, 4), np.uint8)
    page[:192, :, :3] = start
    page[:192, :, 3] = 255
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    open(os.path.join(folder, 'FSBG.RAW'), 'wb').write(page.tobytes())
    open(os.path.join(folder, 'FSSPR.RAW'), 'wb').write(sheet.tobytes())
    Image.fromarray(sheet).save(os.path.join(src, 'check_sprites.png'))
    print('five switches: FSBG.RAW, FSSPR.RAW')


if __name__ == '__main__':
    main()
