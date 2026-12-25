"""REBIRTH MODE's candles (Deadly Silence touch screen 0xB): its pictures, from
melonDS captures of the DS screen (dreamcast/overrides/sources/rebirth_ds/
candles, each the lower screen at native 256x192, frames of bursts taken
about every 33 ms; how they were taken is in Research/DS_Rebirth/PUZZLES.md).

    rebirth_candles.py SOURCES OVERRIDES_USA

On the DS the wall, the candles and the buttons are a picture whose palette
is blended from a light one to a dark one (0x20cfef4, by 0x213b890+0x1e,
0x20 all lit .. 0 all out) and the flames are sprites. So:
- the light picture (an idle frame) with the flames taken out: the pixels a
  flame covers from the dark picture, brought up by the gain of the pixels
  round it (the middle candle is never out while the room is light);
- the dark picture (all three out, before the fade);
- the flame pictures, each cut from a frame against a frame with that candle
  out at the same light: CELLS below lists which frame shows which of the
  DS's cells (0-2 burning, 3-6 lighting/flickering, 0xB-0xC blown,
  0xD-0x10 the glowing wick).
Each flame picture is 22x28 with the candle's place (0x21262ac) at (11, 30)
(the wick just below its bottom).

Writes REBIRTH/CNLIGHT.RAW, CNDARK.RAW (256x256 RGBA, the picture at 0,0) and
CNSPR.RAW (256x128 RGBA: flame cell c at (22 (c mod 11), 28 (c div 11)) for
the cells in CELLS; the pointer at (200, 64), 26x24, from CHSPR).
RebirthPuzzle.cpp has the same layout.
"""
import os
import sys

import numpy as np
from PIL import Image

PLACES = [(47, 108), (214, 109), (131, 75)]     # 0x21262ac
BOX = (-11, -30, 11, -2)                        # x0, y0, x1, y1 about a place
WALL_LIGHT, WALL_DARK = None, None
# DS cell -> the capture that shows it on the left candle (blow burst frame)
CELLS = {0x0: 'blow_000', 0x1: 'blow_003', 0x2: 'blow_133', 0x3: 'blow_122', 0x4: 'blow_123',
         0x5: 'blow_121', 0x6: 'blow_121', 0xB: 'blow_005', 0xC: 'blow_006',
         0xD: 'blow_078', 0xE: 'blow_083', 0xF: 'blow_086', 0x10: 'blow_095'}
LIGHT, DARK = 'idle_000', 'all_100'


def load(src, name):
    return np.array(Image.open(os.path.join(src, name + '.png')).convert('RGB')).astype(float)


def box(img, k):
    x, y = PLACES[k]
    return img[y + BOX[1]:y + BOX[3], x + BOX[0]:x + BOX[2]]


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, out = sys.argv[1:]
    names = sorted(f[:-4] for f in os.listdir(src) if f.endswith('.png') and not f.startswith('check'))
    frames = {n: load(src, n) for n in names}
    wall = {n: frames[n][0:40].mean() for n in names}
    light, dark = frames[LIGHT].copy(), frames[DARK]
    wl, wd = wall[LIGHT], wall[DARK]

    def lit(n, k):
        return box(frames[n], k).sum(2).max() >= 3 * 150     # a flame or a glowing wick
    # the light picture: behind each flame (only the pixels the flame
    # covers), the dark picture brought up by the gain of the pixels round it
    for k in range(3):
        lb, db = box(light, k), box(dark, k)
        gain = lb.reshape(-1, 3).mean(0) / np.maximum(db.reshape(-1, 3).mean(0), 1)
        flame = (lb - db * gain).sum(2) > 90
        for _ in range(2):                      # its glow round the edge too
            g = flame.copy()
            g[1:] |= flame[:-1]; g[:-1] |= flame[1:]; g[:, 1:] |= flame[:, :-1]; g[:, :-1] |= flame[:, 1:]
            flame = g
        keep = ~flame
        gain = lb[keep].mean(0) / np.maximum(db[keep].mean(0), 1)
        lb[flame] = np.clip(db[flame] * gain, 0, 255)
        print('candle %d: %d flame pixels filled, gain %s' % (k, flame.sum(), np.round(gain, 2)))
    light = np.clip(light, 0, 255)
    # the flames, left candle, against the frame with it out nearest in light
    sheet = np.zeros((128, 256, 4), np.uint8)
    for c, n in CELLS.items():
        outs = [m for m in names if not lit(m, 0)]
        ref = min(outs, key=lambda m: abs(wall[m] - wall[n]))
        f, r = box(frames[n], 0), box(frames[ref], 0)
        m = (f - r).sum(2) > 60
        sx, sy = 22 * (c % 11), 28 * (c // 11)
        cell = sheet[sy:sy + 28, sx:sx + 22]
        cell[m, :3] = f[m].astype(np.uint8)
        cell[m, 3] = 255
    chspr = os.path.join(out, 'REBIRTH', 'CHSPR.RAW')
    if os.path.exists(chspr):
        ch = np.frombuffer(open(chspr, 'rb').read(), np.uint8).reshape(128, 256, 4)
        sheet[64:88, 200:226] = ch[48:72, 200:226]
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    for name, img in (('CNLIGHT.RAW', light), ('CNDARK.RAW', dark)):
        page = np.zeros((256, 256, 4), np.uint8)
        page[:192, :, :3] = img.astype(np.uint8)
        page[:192, :, 3] = 255
        open(os.path.join(folder, name), 'wb').write(page.tobytes())
    open(os.path.join(folder, 'CNSPR.RAW'), 'wb').write(sheet.tobytes())
    Image.fromarray(light.astype(np.uint8)).save(os.path.join(src, 'check_light.png'))
    Image.fromarray(sheet).save(os.path.join(src, 'check_sprites.png'))
    print('candles: CNLIGHT.RAW, CNDARK.RAW, CNSPR.RAW')


if __name__ == '__main__':
    main()
