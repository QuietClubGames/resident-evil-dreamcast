#!/usr/bin/env python3
"""Build the VMU screen's pictures for the Dreamcast port (vmu_screen_kos.cpp).

    make_vmu_screen.py ART_DIR OUT.BIN [--plain-title]

ART_DIR is the owner's `VMU Art` folder: 48x32 black-and-white PNGs, black a
lit dot. The port shows, on the screen of every VMU plugged into a
controller, as Resident Evil 3 does on its own:

     0  the title         04_title_RE1.png (04_title_RE1_plain_alternative.png
                          with --plain-title)
     1  Chris             NEW_portrait_chris.png
     2  Jill              NEW_portrait_jill.png
     3  Rebecca           NEW_portrait_rebecca.png
     4  Barry             NEW_portrait_barry.png
     5  ACCESS            00_access.png   while a file is written to the card
     6  Ok                02_ok.png       after it
     7  Error             03_error.png    after a write that failed
     8  CONNECT           01_connect.png  (not used yet)
  9-20  the heartbeat     09..20: FINE, CAUTION, DANGER, four frames each
 21-32  poisoned          21..32: the same three, four frames each

OUT.BIN (Data/VMUSCR.BIN on the disc): "RE1V", u16 picture count, u16 0, then
192 bytes a picture in the layout the VMU screen is written in (KOS's
vmu_draw_lcd): 32 rows of 6 bytes, the high bit first, turned half round -
the screen sits upside down in the controller, so its first row is the
picture's last and its first dot the picture's last.
"""
import os
import struct
import sys

from PIL import Image

W, H = 48, 32
NAMES = [
    '04_title_RE1.png',
    'NEW_portrait_chris.png', 'NEW_portrait_jill.png',
    'NEW_portrait_rebecca.png', 'NEW_portrait_barry.png',
    '00_access.png', '02_ok.png', '03_error.png', '01_connect.png',
    '09_fine_frame1.png', '10_fine_frame2.png', '11_fine_frame3.png', '12_fine_frame4.png',
    '13_caution_frame1.png', '14_caution_frame2.png', '15_caution_frame3.png', '16_caution_frame4.png',
    '17_danger_frame1.png', '18_danger_frame2.png', '19_danger_frame3.png', '20_danger_frame4.png',
    '21_poison_fine_frame1.png', '22_poison_fine_frame2.png',
    '23_poison_fine_frame3.png', '24_poison_fine_frame4.png',
    '25_poison_caution_frame1.png', '26_poison_caution_frame2.png',
    '27_poison_caution_frame3.png', '28_poison_caution_frame4.png',
    '29_poison_danger_frame1.png', '30_poison_danger_frame2.png',
    '31_poison_danger_frame3.png', '32_poison_danger_frame4.png',
]


def lcd(path):
    image = Image.open(path).convert('L')
    if image.size != (W, H):
        raise SystemExit('%s is %dx%d, not %dx%d' % (path, image.size[0], image.size[1], W, H))
    px = image.load()
    out = bytearray(W * H // 8)
    for y in range(H):
        for x in range(W):
            if px[W - 1 - x, H - 1 - y] < 128:
                out[y * (W // 8) + x // 8] |= 0x80 >> (x % 8)
    return bytes(out)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    if len(args) != 2:
        raise SystemExit(__doc__)
    art, out = args
    names = list(NAMES)
    if '--plain-title' in sys.argv:
        names[0] = '04_title_RE1_plain_alternative.png'
    data = bytearray(b'RE1V' + struct.pack('<HH', len(names), 0))
    for name in names:
        data += lcd(os.path.join(art, name))
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    open(out, 'wb').write(data)
    print('%d pictures to %s (%d bytes)' % (len(names), out, len(data)))


if __name__ == '__main__':
    main()
