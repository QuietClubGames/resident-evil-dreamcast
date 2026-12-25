"""REBIRTH MODE's knife game on the grave (Deadly Silence touch screen 0xA,
room 70C): its pictures, from melonDS captures of the DS screen
(dreamcast/overrides/sources/rebirth_ds/grave, each the lower screen at
native 256x192; how they were taken is in Research/DS_Rebirth/PUZZLES.md).

    rebirth_grave.py SOURCES OVERRIDES_USA

On the DS the hand and the knife are 3D (cpac 0x1a3/0x141 and the knife);
the holes, the bar and its rounds are sprites (0x20cee90). Here:
- prompt.png: the grave as the screen opens (taken outside room 70C, it
  shows the room's leftover message "The clock chimed 3 times..." where
  the question goes: that strip is smoothed over from the rows above and
  below - the port draws its question there, RebirthPuzzle.cpp gv_*);
- rN.png, fN.png: rounds (holes lit blue), rN_afterH.png: hole H stabbed
  (red); knife/kNNN.png: one stab, about every 33 ms (k003: the knife up
  out of sight, hole 4 red); hand/hsNNN.png: a stab into the hand.
Writes REBIRTH/GVGRV.RAW (256x256: the grave), GVBG.RAW (256x256: the hand,
every hole out, the bar empty, no knife), GVSPR.RAW (256x256: hole i lit
at (20 i, 0), stabbed at (20 i, 20), 20x20, for the box (x - 10, y - 10);
a round in the bar at (0, 64), 8x8; the knife going in at (128, 64),
64x96, for the box (150, 0) when it is in hole 4, its tip at TIP; the
knife resting at (200, 160), 18x28, for (229, 0); the pointer at
(200, 200), 26x24, from CHSPR) and GVHN0-3.RAW (256x256: four pictures
of the knife in the hand, 176x176 at (0, 0), for the box (40, 0); one
loaded at a time, video memory being short). RebirthPuzzle.cpp has the same layout.
"""
import os
import sys

import numpy as np
from PIL import Image

HOLES = [(64, 128), (73, 67), (106, 38), (150, 37), (180, 83), (189, 140)]   # 0x2126238
LIT = ['r2', 'r1', 'r2', 'f2', 'r0', 'r2']
HAND = [8, 12, 18, 26]          # hand/hsNNN: in, jerked up, the blood, settling


def load(src, name):
    return np.array(Image.open(os.path.join(src, name + '.png')).convert('RGB'))


def no_text(img):
    """The capture's leftover message (rows 167-186, x 40-214) blended out
    column by column between the rows just above and below it."""
    img = img.astype(float)
    top, bottom = 166, 187
    for y in range(top + 1, bottom):
        t = (y - top) / float(bottom - top)
        img[y, 40:215] = img[top, 40:215] * (1 - t) + img[bottom, 40:215] * t
    band = img[top + 1:bottom, 34:221].copy()          # softened across (no streaks)
    for _ in range(3):
        band[:, 1:-1] = (band[:, :-2] + band[:, 1:-1] + band[:, 2:]) / 3
    img[top + 1:bottom, 40:215] = band[:, 6:181]
    return img.astype(np.uint8)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, out = sys.argv[1:]
    up = load(src, 'knife/k003')
    bg = up.copy()
    x, y = HOLES[4]
    bg[y - 10:y + 10, x - 10:x + 10] = load(src, 'r2')[y - 10:y + 10, x - 10:x + 10]
    sheet = np.zeros((256, 256, 4), np.uint8)

    def put(img, x0, y0, w, h, sx, sy, mask=None):
        sheet[sy:sy + h, sx:sx + w, :3] = img[y0:y0 + h, x0:x0 + w]
        sheet[sy:sy + h, sx:sx + w, 3] = 255 if mask is None else mask * 255
    # a stabbed hole is the same sprite everywhere: hole 4's in k003, over
    # each hole's own ground (only what differs from the hole put out)
    hx, hy = HOLES[4]
    red = up[hy - 10:hy + 10, hx - 10:hx + 10]
    red_mask = (np.abs(red.astype(int) - bg[hy - 10:hy + 10, hx - 10:hx + 10].astype(int)).sum(2) > 40)
    for i, (x, y) in enumerate(HOLES):
        put(load(src, LIT[i]), x - 10, y - 10, 20, 20, 20 * i, 0)
        cell = bg[y - 10:y + 10, x - 10:x + 10].copy()
        cell[red_mask] = red[red_mask]
        sheet[20:40, 20 * i:20 * i + 20, :3] = cell
        sheet[20:40, 20 * i:20 * i + 20, 3] = 255
    put(load(src, 'f1'), 16, 70, 8, 8, 0, 64)
    down = load(src, 'knife/k007')
    m = (np.abs(down[0:96, 150:214].astype(int) - up[0:96, 150:214].astype(int)).sum(2) > 30)
    m[hy - 12:hy + 12, hx - 12 - 150:hx + 12 - 150] = False        # the hole itself
    m[:, :8] = False
    # only the blade: the band from its top (row 0, x 32..60 in the box, seen
    # in the capture) to its tip (30, 75)
    for r in range(96):
        f = min(1.0, r / 75.0)
        cx, hw = 46 + (30 - 46) * f, 14 * (1 - f) + 1
        keep = np.zeros(64, bool)
        if r <= 75:
            keep[max(0, int(cx - hw - 1)):int(cx + hw + 2)] = True
        m[r] &= keep
    # the blade is solid: fill each row between its outermost pixels
    for r in range(96):
        xs = np.nonzero(m[r])[0]
        if len(xs) >= 2:
            m[r, xs.min():xs.max() + 1] = True
    put(down, 150, 0, 64, 96, 128, 64, m.astype(np.uint8))
    tip = (30, 75)
    rest = load(src, 'knife/k000')
    m = (np.abs(rest[0:28, 229:247].astype(int) - up[0:28, 229:247].astype(int)).sum(2) > 50)
    put(rest, 229, 0, 18, 28, 200, 160, m.astype(np.uint8))
    chspr = os.path.join(out, 'REBIRTH', 'CHSPR.RAW')
    if os.path.exists(chspr):
        ch = np.frombuffer(open(chspr, 'rb').read(), np.uint8).reshape(128, 256, 4)
        sheet[200:224, 200:226] = ch[48:72, 200:226]
    hands = []
    for k, n in enumerate(HAND):                    # one small picture each (video memory is short)
        a = load(src, 'hand/hs%03d' % n)
        hand = np.zeros((256, 256, 4), np.uint8)
        hand[0:176, 0:176, :3] = a[0:176, 40:216]
        hand[0:176, 0:176, 3] = 255
        hands.append(hand)

    def page(a):
        p = np.zeros((256, 256, 4), np.uint8)
        p[:192, :, :3] = a
        p[:192, :, 3] = 255
        return p
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    open(os.path.join(folder, 'GVGRV.RAW'), 'wb').write(page(no_text(load(src, 'prompt'))).tobytes())
    open(os.path.join(folder, 'GVBG.RAW'), 'wb').write(page(bg).tobytes())
    open(os.path.join(folder, 'GVSPR.RAW'), 'wb').write(sheet.tobytes())
    for k, hand in enumerate(hands):
        open(os.path.join(folder, 'GVHN%d.RAW' % k), 'wb').write(hand.tobytes())
    Image.fromarray(bg).save(os.path.join(src, 'check_bg.png'))
    Image.fromarray(sheet).save(os.path.join(src, 'check_sprites.png'))
    print('grave: GVGRV.RAW, GVBG.RAW, GVSPR.RAW, GVHN0-3.RAW (knife tip %d,%d in its box)' % tip)


if __name__ == '__main__':
    main()
