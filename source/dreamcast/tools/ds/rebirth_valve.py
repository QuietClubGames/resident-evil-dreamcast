"""REBIRTH MODE's valve (Deadly Silence touch screen 0xD): its pictures, from
melonDS captures of the DS screen (dreamcast/overrides/sources/rebirth_ds/
valve, each the lower screen at native 256x192; how they were taken is in
Research/DS_Rebirth/PUZZLES.md).

    rebirth_valve.py SOURCES OVERRIDES_USA

On the DS the whole screen is 3D (cpac models 0x1a8 the wheel, turned about
the hub; 0x1aa the four lamps; 0x1a9, 0x1ab the wall and pipes) lit by a
light that pulses white to red (0x2126550) while the alarm runs. The game
draws the pictures below at white and darkens their green and blue by the
light (0.19 + 0.81 x light, measured between the white and the red capture).
- white.png: the white-lit screen, the wheel square to the screen;
- turned45.png: the wheel turned 45 degrees, white-lit: the recess behind the
  spokes where they stand in white.png;
- lamp_lit.png / lamp_unlit.png: the bottom lamp lit, and out, at one light;
- gas_black.png: white.png's screen and pulse with the room's gas light
  poked to 0 (0x214e5c0 + 0x76): only rows 150-191 change - the gas along
  the floor, a see-through strip the DS lights by the gas light alone
  (0x20d1fc0; the alarm's pulse does not reach it: at gas white and gas 0
  the strip differs by the same (50, 55, 65) whatever the pulse).
Writes REBIRTH/VLBG.RAW (256x256 RGBA: the screen without the spokes, the
gas strip at gas 0) and
VLSPR.RAW (256x256 RGBA: the spokes at (0,0) and the rim (drawn over them)
at (128,0), each 128x128 with the hub (158,86) in the middle; a lit lamp
at (0,128), 24x24, its socket in the middle; the pointer at (64,128),
26x24, from CHSPR; the gas strip's own light at (0,160), 256x42 - white.png
less gas_black.png, added over the screen times the gas light).
RebirthPuzzle.cpp has the same layout.
"""
import os
import sys

import numpy as np
from PIL import Image

HUB = (158, 86)
RIM = (160.7, 86.3)         # the rim's middle (the wheel leans a little)
RIM_IN, RIM_OUT = 47.5, 61.0
LAMP_AT = (47, 129)         # the bottom socket


def load(src, name):
    return np.array(Image.open(os.path.join(src, name + '.png')).convert('RGB')).astype(int)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, out = sys.argv[1:]
    white, turned = load(src, 'white'), load(src, 'turned45')
    yy, xx = np.mgrid[0:192, 0:256]
    hub_d = np.hypot(xx - HUB[0], yy - HUB[1])
    rim_d = np.hypot(xx - RIM[0], yy - RIM[1])
    gold = lambda a: (a[:, :, 0] > a[:, :, 2] + 50) & (a[:, :, 0] > 120)
    inner = rim_d < RIM_IN
    # the spokes: the gold inside the rim (and its dark edge), square to the screen
    goldish = (white[:, :, 0] > white[:, :, 2] + 30) & inner
    spokes = goldish.copy()
    g = spokes.copy()
    g[1:] |= spokes[:-1]; g[:-1] |= spokes[1:]; g[:, 1:] |= spokes[:, :-1]; g[:, :-1] |= spokes[:, 1:]
    spokes = g & inner & ((np.abs(white - turned).sum(2) > 45) | goldish)
    bg = white.copy()
    bg[spokes] = turned[spokes]
    # the hub, under the spokes in both captures: the recess round it
    hub = spokes & (gold(turned) | (turned[:, :, 0] > turned[:, :, 2] + 30))
    ring = inner & (hub_d > 30) & (hub_d < 40) & ~gold(turned) & ~goldish
    bg[hub] = np.median(turned[ring], axis=0).astype(int)
    black = load(src, 'gas_black')
    glow = np.clip(white[150:192] - black[150:192], 0, 255)
    bg[150:192] = black[150:192]
    rim = (rim_d >= RIM_IN) & (rim_d <= RIM_OUT)
    sheet = np.zeros((256, 256, 4), np.uint8)
    x0, y0 = HUB[0] - 64, HUB[1] - 64
    for y in range(128):
        for x in range(128):
            sx, sy = x0 + x, y0 + y
            if 0 <= sx < 256 and 0 <= sy < 192:
                if spokes[sy, sx]:
                    sheet[y, x, :3] = white[sy, sx]
                    sheet[y, x, 3] = 255
                if rim[sy, sx]:
                    sheet[y, 128 + x, :3] = white[sy, sx]
                    sheet[y, 128 + x, 3] = 255
    lit, unlit = load(src, 'lamp_lit'), load(src, 'lamp_unlit')
    lm = (np.abs(lit - unlit).sum(2) > 40) & (np.hypot(xx - LAMP_AT[0], yy - LAMP_AT[1]) < 9)
    for y in range(24):
        for x in range(24):
            sx, sy = LAMP_AT[0] - 12 + x, LAMP_AT[1] - 12 + y
            if lm[sy, sx]:
                sheet[128 + y, x, :3] = lit[sy, sx]
                sheet[128 + y, x, 3] = 255
    sheet[160:202, :, :3] = glow
    sheet[160:202, :, 3] = 255
    chspr = os.path.join(out, 'REBIRTH', 'CHSPR.RAW')
    if os.path.exists(chspr):
        ch = np.frombuffer(open(chspr, 'rb').read(), np.uint8).reshape(128, 256, 4)
        sheet[128:152, 64:90] = ch[48:72, 200:226]
    page = np.zeros((256, 256, 4), np.uint8)
    page[:192, :, :3] = bg
    page[:192, :, 3] = 255
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    open(os.path.join(folder, 'VLBG.RAW'), 'wb').write(page.tobytes())
    open(os.path.join(folder, 'VLSPR.RAW'), 'wb').write(sheet.tobytes())
    Image.fromarray(bg.astype(np.uint8)).save(os.path.join(src, 'check_bg.png'))
    Image.fromarray(sheet).save(os.path.join(src, 'check_sprites.png'))
    print('valve: VLBG.RAW, VLSPR.RAW (%d spoke pixels, %d lamp pixels)' % (spokes.sum(), lm.sum()))


if __name__ == '__main__':
    main()
