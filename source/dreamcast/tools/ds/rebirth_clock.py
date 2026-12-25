"""REBIRTH MODE's grandfather clock (Deadly Silence touch screen 6): its
pictures, from melonDS captures of the DS screen (dreamcast/overrides/sources/
rebirth_ds/clock, each the lower screen at native 256x192; how they were
taken is in Research/DS_Rebirth/PUZZLES.md).

    rebirth_clock.py SOURCES OVERRIDES_USA

SOURCES        dreamcast/overrides/sources/rebirth_ds/clock
OVERRIDES_USA  dreamcast/overrides/USA

On the DS the face, the case and the two buttons are a 2D picture and the
hands are two 3D models turned about the middle: clock_min (cpac model
0x19a, with the gold knob, in front, drawn bigger while it is held) and
clock_hour (0x19b, behind). So:
- the face with no hands: each pixel from a capture whose hands are not there
  (the times of the captures are in their names, the hands' angles follow);
- the minute hand with its knob at 3:00, as it is and as it is while held,
  and the hour hand at 3:00 (its foot, under the knob, carried on to the
  middle), the pixels that differ from the clean face;
- the bottom strip of the first capture, "The clock chimed 3 times..." in
  the DS's lettering (the buttons are hidden while it shows).
The hands turn about (127.5, 95.5).

Writes REBIRTH/CLBG.RAW (256x256 RGBA, the screen at 0,0) and CLSPR.RAW
(512x256 RGBA: the minute hand at (0,0) and held at (177,0), 177x177, the
hour hand at (354,0), 121x121, each with the pivot in its middle; the strip
256x32 at (0,192), rows 160-191 of the screen). RebirthPuzzle.cpp has the
same layout.
"""
import math
import os
import sys

import numpy as np
from PIL import Image

PX, PY = 127.5, 95.5
MIN_SIZE, HOUR_SIZE = 177, 121
# capture -> (minute angle, hour angle), degrees clockwise from 12
CAPTURES = {
    't0400': (0, 120), 't0350_held': (300, 115), 't0231_held': (186, 75.5),
    't0216_held': (96, 68), 't0301': (6, 90.5),
}


def load(src, name):
    return np.array(Image.open(os.path.join(src, name + '.png')).convert('RGB')).astype(int)


def clean_face(src):
    yy, xx = np.mgrid[0:192, 0:256]

    def away(ang, length):
        a = math.radians(ang)
        dx, dy = math.sin(a), -math.cos(a)
        px, py = xx + 0.5 - PX, yy + 0.5 - PY
        t = np.clip(px * dx + py * dy, -8, length)
        return np.hypot(px - t * dx, py - t * dy)
    stack = np.stack([load(src, n) for n in CAPTURES])
    score = np.stack([np.minimum(away(m, 84), away(h, 60)) for m, h in CAPTURES.values()])
    face = np.take_along_axis(stack, score.argmax(0)[None, :, :, None], 0)[0]
    # a few pixels right of the knob are under a hand in every capture: the
    # pixels mirrored about the middle (the speckled disc)
    for y in range(92, 100):
        for x in range(132, 137):
            face[y, x] = face[y, 2 * 128 - x - 1]
    return face


def cut(img, mask, size):
    """A size x size RGBA square of the pixels in mask, PX/PY in its middle."""
    x0, y0 = int(PX - size / 2 + 0.5), int(PY - size / 2 + 0.5)
    out = np.zeros((size, size, 4), np.uint8)
    for y in range(size):
        for x in range(size):
            sx, sy = x0 + x, y0 + y
            if 0 <= sx < 256 and 0 <= sy < 192 and mask[sy, sx]:
                out[y, x, :3] = img[sy, sx]
                out[y, x, 3] = 255
    return out


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, out = sys.argv[1:]
    face = clean_face(src)
    yy, xx = np.mgrid[0:192, 0:256]
    hour_area = (xx >= 134) & (yy >= 86) & (yy < 106)
    minute_area = (xx >= 112) & (xx < 144) & (yy >= 8) & ((yy < 90) | ((yy < 106) & (xx < 132)))
    sheet = np.zeros((256, 512, 4), np.uint8)
    for k, (name, radius) in enumerate((('t0300', 4.6), ('t0300_held', 5.2))):
        img = load(src, name)
        d = np.abs(img - face).sum(2) > 24
        # the knob: its dark facets match the face, so all of its disc (it
        # is in every capture, so the clean face has one too, covered by it)
        knob = (np.hypot(xx + 0.5 - PX, yy + 0.5 - PY) <= radius) & ~((xx >= 132) & (yy >= 95))
        sheet[0:MIN_SIZE, k * MIN_SIZE:(k + 1) * MIN_SIZE] = cut(img, (d & minute_area) | knob, MIN_SIZE)
    img = load(src, 't0300').copy()
    d = (np.abs(img - face).sum(2) > 24) & hour_area
    for y in range(86, 106):                    # the foot under the knob
        if d[y, 134]:
            for x in range(126, 134):
                img[y, x] = img[y, 134]
                d[y, x] = True
    sheet[0:HOUR_SIZE, 2 * MIN_SIZE:2 * MIN_SIZE + HOUR_SIZE] = cut(img, d, HOUR_SIZE)
    msg = load(src, 'msg_0400')
    sheet[192:224, 0:256, :3] = msg[160:192]
    sheet[192:224, 0:256, 3] = 255
    bg = np.zeros((256, 256, 4), np.uint8)
    bg[:192, :, :3] = face
    bg[:192, :, 3] = 255
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    open(os.path.join(folder, 'CLBG.RAW'), 'wb').write(bg.tobytes())
    open(os.path.join(folder, 'CLSPR.RAW'), 'wb').write(sheet.tobytes())
    Image.fromarray(sheet).save(os.path.join(src, 'check_sprites.png'))
    Image.fromarray(bg).save(os.path.join(src, 'check_face.png'))
    print('clock: CLBG.RAW, CLSPR.RAW')


if __name__ == '__main__':
    main()
