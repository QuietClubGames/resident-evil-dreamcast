"""Write Resident Evil 3's Dreamcast VMU screen pictures out as PNGs.

    re3_vmu_frames.py RE3_TRACK03_BIN OUT_DIR [--japanese]

RE3_TRACK03_BIN is the data track of the owner's RE3 Dreamcast disc (the
GDI's track03.bin). Its program loads RETENUTO/DC_U/VMS_1.DCL (DC/ for the
Japanese release) beside its VMU screen driver, pdLcd: 45 pictures of the
VMU's 48x32 screen, one byte a pixel (0 clear, 15 set), one after another.
They are written as vmu_00.png .. vmu_44.png (black on white, 48x32) and
vmu_sheet.png:

     0-3   ACCESS, CONNECT, Ok, Error (the memory card messages)
     4     the title (RESIDENT EVIL 3 NEMESIS; BIOHAZARD 3 LAST ESCAPE in
           the Japanese file - the only picture that differs)
     5-8   Jill, Carlos, Mikhail, Nicholai
     9-20  the ECG, four frames each: FINE, CAUTION, DANGER
    21-32  POISON, the same three rhythms
    33-44  VIRUS, the same three rhythms

The pictures are Capcom's; they stay with the owner's files and are not
committed.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, 'saturn'))
from disc import Disc

W, H = 48, 32


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    if len(args) != 2:
        raise SystemExit(__doc__)
    from PIL import Image
    folder = 'DC' if '--japanese' in sys.argv else 'DC_U'
    data = Disc(args[0]).file('RETENUTO/%s/VMS_1.DCL' % folder)
    if len(data) % (W * H):
        raise SystemExit('VMS_1.DCL is %d bytes, not a whole number of 48x32 pictures' % len(data))
    os.makedirs(args[1], exist_ok=True)
    count = len(data) // (W * H)
    sheet = Image.new('L', (9 * (W + 2), ((count + 8) // 9) * (H + 2)), 128)
    for n in range(count):
        frame = data[n * W * H:(n + 1) * W * H]
        image = Image.new('L', (W, H))
        image.putdata([0 if v else 255 for v in frame])
        image.save(os.path.join(args[1], 'vmu_%02d.png' % n))
        sheet.paste(image, ((n % 9) * (W + 2), (n // 9) * (H + 2)))
    sheet.save(os.path.join(args[1], 'vmu_sheet.png'))
    print('%d pictures to %s' % (count, args[1]))


if __name__ == '__main__':
    main()
