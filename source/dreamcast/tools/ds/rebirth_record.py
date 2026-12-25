"""REBIRTH MODE's gramophone (Deadly Silence touch screen 0xF, room 70C): its
pictures, from melonDS captures of the DS screen (dreamcast/overrides/
sources/rebirth_ds/record, each the lower screen at native 256x192), its
music and its two voices, from the cartridge.

    rebirth_record.py ROM SOURCES OVERRIDES_USA

On the DS the gramophone and the record are 3D (cpac 0x1ac, 0x1ad), the
record turned by +0x24; the gauge is sprites (0x20d393c: its dial, the
needle turned by meter * 0x1a + 0xccc0, the light green from 800). The
record's grooves look the same at every angle, so here only its label
turns (the captured label, unsquashed to a circle) and the rest is the
picture; the arm is laid over the label where it crosses it.
- start.png: as it opens (the gauge at 0, the light red);
- g_1_25.png, L06.png, L09.png: the needle risen (L09 at the top, 1000,
  the light green).
Writes REBIRTH/RCBG.RAW (256x256: start without the needle), RCSPR.RAW
(256x256: the label at (0, 0), 64x64, a circle of radius 30 for the
ellipse LABEL; the arm over the label at (64, 0), the box ARM; the needle
at 1000 at (0, 64), 64x64, for the box (8, 0), turning round HUB; the
light green at (64, 64), 16x16, for (32, 24); the pointer at (200, 200),
26x24, from CHSPR); and the sounds RCPART0-4.WAV (the sequences
BGM_TIKUONKI, _B, _C, _D and BGM_REB, the record's song from its start,
a quarter in, half, three quarters, and backwards) and RCVC0B00/01,
RCVC0701/04.WAV (STRM_VC0B_00/01 solved, STRM_VC07_01/04 too slow).
RebirthPuzzle.cpp has the same layout.
"""
import os
import struct
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cart import Cart                                           # noqa: E402
from knife_sounds import Sdat                                   # noqa: E402
import knife_music as km                                        # noqa: E402

LABEL = (126.5, 81.0, 28.5, 24.0)       # the label: centre, x and y radius
ARM = (98, 56, 62, 52)                  # x, y, w, h
HUB = (40, 31.5)                        # the gauge's needle turns round here
STRMS = {0x296: 'RCVC0B00', 0x297: 'RCVC0B01', 0x286: 'RCVC0701', 0x289: 'RCVC0704'}


def load(src, name):
    return np.array(Image.open(os.path.join(src, name + '.png')).convert('RGB'))


def strm_names(raw):
    symb, _ = struct.unpack_from('<II', raw, 0x10)
    s = raw[symb:]
    lo = struct.unpack_from('<I', s, 8 + 4 * 7)[0]
    return lo, s


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    rom, src, out = sys.argv[1:]
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    start = load(src, 'start')
    caps = [start, load(src, 'g_1_25'), load(src, 'L06'), load(src, 'L09')]
    bg = start.copy()
    # the gauge without its needle: each pixel as most of the captures have it
    g = np.median(np.stack([c[0:64, 0:80] for c in caps]), axis=0).astype(np.uint8)
    lamp = (slice(24, 40), slice(32, 48))
    keep = bg[lamp].copy()
    bg[0:64, 0:80] = g
    bg[lamp] = keep
    sheet = np.zeros((256, 256, 4), np.uint8)
    # the label, unsquashed to a circle of radius 30 in a 64x64 cell
    cx, cy, rx, ry = LABEL
    for v in range(64):
        for u in range(64):
            dx, dy = (u - 32) / 30.0, (v - 32) / 30.0
            if dx * dx + dy * dy <= 1.0:
                sx, sy = int(round(cx + dx * rx)), int(round(cy + dy * ry))
                sheet[v, u, :3] = start[sy, sx]
                sheet[v, u, 3] = 255
    # the arm over it: the brass pixels in the box
    x, y, w, h = ARM
    a = start[y:y + h, x:x + w].astype(int)
    brass = (a[:, :, 0] > a[:, :, 2] + 40) & (a[:, :, 1] > a[:, :, 2] + 20) & (a[:, :, 0] > 90)
    sheet[0:h, 64:64 + w, :3] = start[y:y + h, x:x + w]
    sheet[0:h, 64:64 + w, 3] = brass * 255
    # the needle at 1000 and the green light
    top = load(src, 'L09')
    n = (np.abs(top[0:64, 8:72].astype(int) - bg[0:64, 8:72].astype(int)).sum(2) > 60)
    n[24:40, 24:40] = False
    sheet[64:128, 0:64, :3] = top[0:64, 8:72]
    sheet[64:128, 0:64, 3] = n * 255
    sheet[64:80, 64:80, :3] = top[24:40, 32:48]
    sheet[64:80, 64:80, 3] = 255
    chspr = os.path.join(out, 'REBIRTH', 'CHSPR.RAW')
    if os.path.exists(chspr):
        ch = np.frombuffer(open(chspr, 'rb').read(), np.uint8).reshape(128, 256, 4)
        sheet[200:224, 200:226] = ch[48:72, 200:226]
    page = np.zeros((256, 256, 4), np.uint8)
    page[:192, :, :3] = bg
    page[:192, :, 3] = 255
    open(os.path.join(folder, 'RCBG.RAW'), 'wb').write(page.tobytes())
    open(os.path.join(folder, 'RCSPR.RAW'), 'wb').write(sheet.tobytes())
    Image.fromarray(bg).save(os.path.join(src, 'check_bg.png'))
    Image.fromarray(sheet).save(os.path.join(src, 'check_sprites.png'))
    # the music and the voices
    raw = Cart(rom).file('data/sound_data_evil.sdat')
    sd = Sdat(raw)
    for part in range(5):
        pcm, _ = km.render_sequence(sd, part + 1)
        km.write(os.path.join(folder, 'RCPART%d.WAV' % part), km.RATE, km.to_u8(pcm), None)
    for number, name in STRMS.items():
        rate, pcm, _ = km.decode(sd.fat(struct.unpack_from('<H', sd.I, sd.info(7)[number])[0]))
        km.write(os.path.join(folder, name + '.WAV'), rate, km.to_u8(pcm), None)
    print('record: RCBG.RAW, RCSPR.RAW (needle %d pixels, arm %d), RCPART0-4.WAV, %d voices'
          % (n.sum(), brass.sum(), len(STRMS)))


if __name__ == '__main__':
    main()
