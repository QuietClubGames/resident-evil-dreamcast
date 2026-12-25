"""REBIRTH MODE's power ladder (Deadly Silence touch screen 7, rooms 50F and
511): the pictures for the port's one-screen version (the owner's choice,
7 Nov: the DS's top screen - the meters and plugs - squashed into a strip
along the top, its touch screen - the wire ladder - full width below), from
melonDS captures (dreamcast/overrides/sources/rebirth_ds/ladder: NAME_top /
NAME_bot, each a DS screen at native 256x192).

    rebirth_ladder.py SOURCES OVERRIDES_USA

- pN_start: the ladder of param N as it opens (Jill 0 / 1, Chris 2 / 3: the
  rungs and the numbered sources are the same every time, so each param's
  touch screen is one picture); p0_drag: a rung being drawn; p0_one: one rung
  placed (the counter x1); p0_solved: CONNECTED; p1_failed: FAILED (x0).
Writes REBIRTH/LDTOPA.RAW and LDTOPB.RAW (256x256: the top screen with three
meters (params 0, 1) and four (2, 3), the meters' bars taken out),
LDBOT0-3.RAW (256x256: each param's touch screen) and LDSPR.RAW (256x256):
  rungs, each for the box (x - 4, y) of a rung sprite at (x, y): short
  (frame 0) at (0, 0) 24x8, the 34 px one (frame 1) at (0, 8) 40x8, the long
  one (frame 2) at (0, 16) 56x8; a meter's bar, 16x6, at (64 + 16 k, 0) for
  bars 0-3 (k 0), 4-7 (1), 8- (2); the counter's x1 at (128, 0) and x0 at
  (144, 0), 16x12, for (136, 166); CONNECTED at (0, 32) and FAILED at
  (0, 64), 224x32, for (16, 58); white at (160, 0) 4x4 (the line being
  drawn); the pointer at (200, 200), 26x24, from CHSPR.
RebirthPuzzle.cpp has the same layout.
"""
import os
import sys

import numpy as np
from PIL import Image

METER_X = ((48, 120, 192), (36, 92, 148, 204))     # 0x2125e34
BAR = 6                                             # a bar's coloured rows (of 8)


def load(src, name):
    return np.array(Image.open(os.path.join(src, name + '.png')).convert('RGB'))


def page(img):
    out = np.zeros((256, 256, 4), np.uint8)
    out[:img.shape[0], :img.shape[1], :3] = img
    out[:img.shape[0], :img.shape[1], 3] = 255
    return out


def no_bars(top, meters):
    """The top screen with the meters' bars taken out: the panel is striped
    across, so each bar's column takes the row's colour from just left of it."""
    top = top.copy()
    for x in meters:
        for y in range(16, 152):
            top[y, x:x + 16] = top[y, x - 6]
    return top


def sprite(sheet, at, img, ref, box):
    """The pixels of img in box (x, y, w, h) that differ from ref, at `at` in the sheet."""
    x, y, w, h = box
    a, b = img[y:y + h, x:x + w], ref[y:y + h, x:x + w]
    mask = np.abs(a.astype(int) - b.astype(int)).sum(2) > 40
    u, v = at
    sheet[v:v + h, u:u + w, :3] = a
    sheet[v:v + h, u:u + w, 3] = mask * 255


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, out = sys.argv[1:]
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    tops = {'A': no_bars(load(src, 'p0_start_top'), METER_X[0]), 'B': no_bars(load(src, 'p2_start_top'), METER_X[1])}
    for k, img in tops.items():
        open(os.path.join(folder, 'LDTOP%s.RAW' % k), 'wb').write(page(img).tobytes())
    for p in range(4):
        open(os.path.join(folder, 'LDBOT%d.RAW' % p), 'wb').write(page(load(src, 'p%d_start_bot' % p)).tobytes())
    sheet = np.zeros((256, 256, 4), np.uint8)
    # the rungs: a placed short one (at (120, 50)); param 0's long one at
    # (140, 120), not in param 1; param 2's 34 px one at (168, 37), not in 3
    sprite(sheet, (0, 0), load(src, 'p0_one_bot'), load(src, 'p0_drag_bot'), (116, 50, 24, 8))
    sprite(sheet, (0, 16), load(src, 'p0_start_bot'), load(src, 'p1_start_bot'), (136, 120, 56, 8))
    sprite(sheet, (0, 8), load(src, 'p2_start_bot'), load(src, 'p3_start_bot'), (164, 37, 40, 8))
    # the meters' bars: param 3's middle meter (x 92) is 15 high
    t = load(src, 'p3_start_top')
    for k, i in enumerate((0, 4, 8)):
        y = 0x90 - 8 * i
        sheet[0:BAR, 64 + 16 * k:80 + 16 * k, :3] = t[y:y + BAR, 92:108]
        sheet[0:BAR, 64 + 16 * k:80 + 16 * k, 3] = 255
    for u, name in ((128, 'p0_one_bot'), (144, 'p1_failed_bot')):
        sheet[0:12, u:u + 16, :3] = load(src, name)[166:178, 136:152]
        sheet[0:12, u:u + 16, 3] = 255
    for v, name in ((32, 'p0_solved_bot'), (64, 'p1_failed_bot')):
        sheet[v:v + 32, 0:224, :3] = load(src, name)[58:90, 16:240]
        sheet[v:v + 32, 0:224, 3] = 255
    sheet[0:4, 160:164] = 255
    chspr = os.path.join(out, 'REBIRTH', 'CHSPR.RAW')
    if os.path.exists(chspr):
        ch = np.frombuffer(open(chspr, 'rb').read(), np.uint8).reshape(128, 256, 4)
        sheet[200:224, 200:226] = ch[48:72, 200:226]
    open(os.path.join(folder, 'LDSPR.RAW'), 'wb').write(sheet.tobytes())
    Image.fromarray(sheet).save(os.path.join(src, 'check_sprites.png'))
    Image.fromarray(tops['B']).save(os.path.join(src, 'check_top.png'))
    print('power ladder: LDTOPA/B.RAW, LDBOT0-3.RAW, LDSPR.RAW')


if __name__ == '__main__':
    main()
