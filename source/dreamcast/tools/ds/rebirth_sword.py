"""REBIRTH MODE's sword in the door (Deadly Silence touch screen 0x13): its
pictures, from melonDS captures of the DS screen (dreamcast/overrides/
sources/rebirth_ds/sword: wig_NNN.png, the lower screen at native 256x192,
frame NNN of a burst taken about every 33 ms while the stylus rubbed the
sword up and down, so NNN is about the screen's movement count +0x60).

    rebirth_sword.py SOURCES OVERRIDES_USA

On the DS the door is 3D (cpac 0x1ae/0x1af) and the sword (0x1b0/0x1b1) comes
further out of the door as it is rubbed (its depth follows the movement
count, 0x20d45c4) and tilts with each stroke (+0x68). Here:
- the door: the first frame (the door itself never changes);
- the sword at ten stages of coming out (counts 0, 16, ... 144), two
  frames each (the strokes tilt it one way, then the other): the whole box
  BOX of the frame, door and sword, laid over the door as it is;
- the door with no sword in BOX (never captured: the same rows of the
  right-hand panel), under the sword as it comes out.
Writes REBIRTH/SWBG.RAW (256x256 RGBA, the door at 0,0) and SWSPR.RAW
(512x256 RGBA: stage k tilt v (0, 1) in cell c = 2k + v at (56 (c mod 9),
66 (c div 9)), 56x66, its top left at BOX's; the door without it in cell
20; the pointer at
(400, 200), 26x24, from CHSPR). RebirthPuzzle.cpp has the same layout.
"""
import glob
import os
import sys

import numpy as np
from PIL import Image

BOX = (70, 78, 126, 144)        # x0, y0, x1, y1: where the sword is drawn
STAGES = 10


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, out = sys.argv[1:]
    names = sorted(glob.glob(os.path.join(src, 'wig_*.png')))
    frames = {int(os.path.basename(n)[4:7]): np.array(Image.open(n).convert('RGB')).astype(int) for n in names}
    keys = sorted(frames)
    door = frames[keys[0]]
    x0, y0, x1, y1 = BOX
    sheet = np.zeros((256, 512, 4), np.uint8)
    for k in range(STAGES):
        n = min(keys[:-1], key=lambda f: abs(f - 16 * k))
        for v, f in enumerate((n, keys[keys.index(n) + 1])):      # the two ways the strokes tilt it
            a = frames[f]
            cell = k * 2 + v
            sx, sy = 56 * (cell % 9), 66 * (cell // 9)
            sheet[sy:sy + 66, sx:sx + 56, :3] = a[y0:y1, x0:x1]
            sheet[sy:sy + 66, sx:sx + 56, 3] = 255
    # the door with no sword (seen as it comes out): the same rows of the
    # right-hand panel
    sheet[132:198, 112:168, :3] = door[y0:y1, x0 + 76:x1 + 76]
    sheet[132:198, 112:168, 3] = 255
    chspr = os.path.join(out, 'REBIRTH', 'CHSPR.RAW')
    if os.path.exists(chspr):
        ch = np.frombuffer(open(chspr, 'rb').read(), np.uint8).reshape(128, 256, 4)
        sheet[200:224, 400:426] = ch[48:72, 200:226]
    page = np.zeros((256, 256, 4), np.uint8)
    page[:192, :, :3] = door.astype(np.uint8)
    page[:192, :, 3] = 255
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    open(os.path.join(folder, 'SWBG.RAW'), 'wb').write(page.tobytes())
    open(os.path.join(folder, 'SWSPR.RAW'), 'wb').write(sheet.tobytes())
    Image.fromarray(door.astype(np.uint8)).save(os.path.join(src, 'check_door.png'))
    Image.fromarray(sheet).save(os.path.join(src, 'check_sprites.png'))
    print('sword: SWBG.RAW, SWSPR.RAW')


if __name__ == '__main__':
    main()
