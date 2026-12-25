"""REBIRTH MODE's CPR on Richard (Deadly Silence touch screen 0xC, room 20D):
its pictures, from melonDS captures of the DS screen (dreamcast/overrides/
sources/rebirth_ds/cpr/chris, each the lower screen at native 256x192, about
every 33 ms), and the DS's voice for it from the cartridge.

    rebirth_cpr.py ROM SOURCES OVERRIDES_USA

On the DS the scene is 3D (cpac 0x1a6, Richard 0x1a7, the character 0x30
and 0x2b-0x2e) with its own animations; the heart monitor is drawn over it.
Here pictures stand for the animations (an approximation): the character
at rest, leaning in to breathe, pulling back as Richard coughs, and Richard
coming round (with the DS's words under it).
- i000-i029: at rest, one heartbeat of the monitor;
- oNNN: one long breath (leaning in, then the cough);
- g5_NNN, s_NNN: the last good breath and Richard coming round.
Writes REBIRTH/CPBG.RAW (256x256: at rest), CPMON.RAW (256x256: the
monitor's screen in 15 pictures through a heartbeat, 64x42 each at
(64 (k mod 4), 42 (k div 4)), for the box MON; the words "Fine", "Good!",
"Danger!" at (0, 176), (32, 176), (64, 176), 32x16, for the box WORD; the
pointer at (200, 200), 26x24, from CHSPR), CPMV0-7.RAW (256x256 whole
screens: leaning in twice, the cough twice, Richard coming round three
times and with his words) and CPVC299.WAV (STRM 0x299, on coming round).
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

MON = (178, 16, 64, 42)
WORD = (208, 42, 32, 16)
MOVE_A = ['o037', 'o049', 'o061', 'o069']
MOVE_B = ['g5_062', 'g5_070', 'g5_078', 's_030']
# Jill's (sources .../cpr/jill): her own scene, written as CPBGJ / CPMVJ0-7
JILL = ['o036', 'o048', 'o060', 'o068', 'g3_060', 'g3_066', 'g3_072', 'g4_042']
WORDS = [('o037', 'Fine'), ('o045', 'Good!'), ('o069', 'Danger!')]


def load(src, name):
    return np.array(Image.open(os.path.join(src, name + '.png')).convert('RGB'))


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    rom, src, out = sys.argv[1:]
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    rest = load(src, 'i000')
    page = np.zeros((256, 256, 4), np.uint8)
    page[:192, :, :3] = rest
    page[:192, :, 3] = 255
    if os.path.basename(os.path.normpath(src)).lower() == 'jill':
        open(os.path.join(folder, 'CPBGJ.RAW'), 'wb').write(page.tobytes())
        for k, n in enumerate(JILL):
            pic = np.zeros((256, 256, 4), np.uint8)
            pic[:192, :, :3] = load(src, n)
            pic[:192, :, 3] = 255
            open(os.path.join(folder, 'CPMVJ%d.RAW' % k), 'wb').write(pic.tobytes())
        print('cpr: Jill CPBGJ, CPMVJ0-7 .RAW')
        return
    open(os.path.join(folder, 'CPBG.RAW'), 'wb').write(page.tobytes())
    mon = np.zeros((256, 256, 4), np.uint8)
    x, y, w, h = MON
    for k in range(15):                             # every other capture: 15 pictures a beat
        a = load(src, 'i%03d' % (2 * k))
        mon[42 * (k // 4):42 * (k // 4) + h, 64 * (k % 4):64 * (k % 4) + w, :3] = a[y:y + h, x:x + w]
        mon[42 * (k // 4):42 * (k // 4) + h, 64 * (k % 4):64 * (k % 4) + w, 3] = 255
    wx, wy, ww, wh = WORD
    for i, (name, _) in enumerate(WORDS):
        a = load(src, name)
        lit = (np.abs(a[wy:wy + wh, wx:wx + ww].astype(int) - rest[wy:wy + wh, wx:wx + ww].astype(int)).sum(2) > 80)
        cell = mon[176:176 + wh, 32 * i:32 * i + ww]
        cell[:, :, :3] = a[wy:wy + wh, wx:wx + ww]
        cell[:, :, 3] = lit * 255
    chspr = os.path.join(out, 'REBIRTH', 'CHSPR.RAW')
    if os.path.exists(chspr):
        ch = np.frombuffer(open(chspr, 'rb').read(), np.uint8).reshape(128, 256, 4)
        mon[200:224, 200:226] = ch[48:72, 200:226]
    open(os.path.join(folder, 'CPMON.RAW'), 'wb').write(mon.tobytes())
    # one whole screen a file (video memory is short: one at a time, loaded
    # when the animation reaches it)
    for k, n in enumerate(MOVE_A + MOVE_B):
        pic = np.zeros((256, 256, 4), np.uint8)
        pic[:192, :, :3] = load(src, n)
        pic[:192, :, 3] = 255
        open(os.path.join(folder, 'CPMV%d.RAW' % k), 'wb').write(pic.tobytes())
    Image.fromarray(mon).save(os.path.join(src, 'check_monitor.png'))
    sd = Sdat(Cart(rom).file('data/sound_data_evil.sdat'))
    rate, pcm, _ = km.decode(sd.fat(struct.unpack_from('<H', sd.I, sd.info(7)[0x299])[0]))
    km.write(os.path.join(folder, 'CPVC299.WAV'), rate, km.to_u8(pcm), None)
    print('cpr: CPBG, CPMON, CPMV0-7 .RAW, CPVC299.WAV')


if __name__ == '__main__':
    main()
