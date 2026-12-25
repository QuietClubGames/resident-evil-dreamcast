"""REBIRTH MODE's chest lock (Deadly Silence touch screen 8): its pictures,
from melonDS captures of the DS screen (dreamcast/overrides/sources/
rebirth_ds/chest, each the lower screen at native 256x192; how they were
taken is in Research/DS_Rebirth/PUZZLES.md).

    rebirth_chest.py SOURCES OVERRIDES_USA

SOURCES        dreamcast/overrides/sources/rebirth_ds/chest
OVERRIDES_USA  dreamcast/overrides/USA

On the DS the dial is a 2D picture, the gems are sprites and the hands with
their hub are a 3D model (s0801, one hand set per layout) turned about the
middle. So the hands are cut out of the captures and turned by the game:
- the dial for 5, 6 and 8 places with no hands on it: each pixel from a
  capture whose hands are not there (the hands' places are known);
- the seven hand sets, each as it stands at the start (hand A at place 0, the
  others at -gap, and for the 8-place gap 4 set at +4, -1 and +1), the pixels
  that differ from the clean dial along each hand;
- the hub (it turns with the hands) and its orb, the eight gems (a circle of
  radius 7 round each place: gem and its black rim), the move counter's disc
  with 0..6 in it.
Places are counted anticlockwise from the top on a circle of radius 64.5
about (127.5, 96); the hands turn about the hub's middle (128, 94.5).

Writes REBIRTH/CHBG5.RAW, CHBG6.RAW, CHBG8.RAW (256x256 RGBA, the screen at
0,0), CHH0..CHH6.RAW (128x128 RGBA, the pivot at 64,64; set n = the layout's
picture part 1,4,7,10,13,18,21) and CHSPR.RAW (256x128 RGBA: the hub at
0,0 (48x48, pivot 24,24), gem colour c at (48 + 16c, 0) (16x16), digit d at
(28d, 48) (28x28), the pointer at (200, 48) (26x24): the DS's touch-hand
icon). RebirthPuzzle.cpp has the same layout.
"""
import math
import os
import sys

from PIL import Image

CX, CY, R = 127.5, 96.0, 64.5
PX, PY = 128.0, 94.5
GEM_R = 7.2
HUB_R = 22.0
COUNTER = (214, 11)             # the counter's 28x28 box


def place_xy(k, n):
    a = 2 * math.pi * k / n
    return CX - R * math.sin(a), CY - R * math.cos(a)


def on_hand(x, y, k, n):
    """Is (x, y) on a hand pointing at place k (from the pivot out to the ring)?"""
    tx, ty = place_xy(k, n)
    dx, dy = tx - PX, ty - PY
    length = math.hypot(dx, dy)
    ux, uy = dx / length, dy / length
    along = (x - PX) * ux + (y - PY) * uy
    across = abs(-(x - PX) * uy + (y - PY) * ux)
    return -2 <= along <= length - 4 and across <= 6.5


def load(src, name):
    return Image.open(os.path.join(src, name + '.png')).convert('RGB')


def clean_dial(src, shots, n):
    """shots: [(capture, {hand places})]; the first is the frame's own."""
    ims = [(load(src, name).load(), places) for name, places in shots]
    out = Image.new('RGBA', (256, 256), (0, 0, 0, 255))
    o = out.load()
    for y in range(192):
        for x in range(256):
            pick = ims[0][0][x, y]
            if math.hypot(x - CX, y - CY) < 80:
                for px, places in ims:
                    if not any(on_hand(x, y, k, n) for k in places):
                        pick = px[x, y]
                        break
            o[x, y] = pick + (255,)
    return out


def hand_set(src, name, places, n, dial):
    im = load(src, name).load()
    d = dial.load()
    out = Image.new('RGBA', (128, 128), (0, 0, 0, 0))
    o = out.load()
    for y in range(192):
        for x in range(256):
            if math.hypot(x - PX, y - PY) <= HUB_R:
                continue                                    # the hub is its own
            if not any(on_hand(x, y, k, n) for k in places):
                continue
            if any(math.hypot(x - gx, y - gy) <= GEM_R + 0.8 for gx, gy in (place_xy(k, n) for k in range(n))):
                continue                                    # a gem, not the hand's tip
            a, b = im[x, y], d[x, y][:3]
            if sum(abs(a[i] - b[i]) for i in range(3)) > 30:
                ox, oy = int(x - PX + 64), int(y - PY + 64)
                if 0 <= ox < 128 and 0 <= oy < 128:
                    o[ox, oy] = a + (255,)
    return out


def circle(im, cx, cy, r, size):
    px = im.load()
    out = Image.new('RGBA', (size, size), (0, 0, 0, 0))
    o = out.load()
    h = size / 2.0
    for y in range(size):
        for x in range(size):
            sx, sy = cx - h + x + 0.5, cy - h + y + 0.5
            if math.hypot(sx - cx, sy - cy) <= r:
                o[x, y] = px[int(sx), int(sy)] + (255,)
    return out


def raw(img, path):
    with open(path, 'wb') as f:
        f.write(img.tobytes())


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, out = sys.argv[1:]
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    dials = {
        5: clean_dial(src, [('p0_h1', {4, 2}), ('p0_h0', {0, 3}), ('p0_h2', {3, 1}), ('p0_h3', {0, 2})], 5),
        6: clean_dial(src, [('p1_h0', {0, 5}), ('p1_h1', {3, 2})], 6),
        8: clean_dial(src, [('p5_h0', {0, 1, 7, 4}), ('p5_h1', {2, 3, 4, 7}), ('p3_h0', {0, 6})], 8),
    }
    for n, img in dials.items():
        raw(img, os.path.join(folder, 'CHBG%d.RAW' % n))
        img.crop((0, 0, 256, 192)).save(os.path.join(src, 'preview_dial%d.png' % n))
    # the hand sets, in picture-part order 1,4,7,10,13,18,21
    sets = [('p7_h0', 5, {0, 4}), ('p0_h0', 5, {0, 3}), ('p1_h0', 6, {0, 5}), ('p8_h0', 6, {0, 4}),
            ('p5_h0', 8, {0, 4, 7, 1}), ('p3_h0', 8, {0, 6}), ('p4_h0', 8, {0, 5})]
    sheet = Image.new('RGBA', (128 * 7, 128), (40, 40, 40, 255))
    for i, (name, n, places) in enumerate(sets):
        img = hand_set(src, name, places, n, dials[n])
        raw(img, os.path.join(folder, 'CHH%d.RAW' % i))
        sheet.paste(img, (128 * i, 0), img)
    sheet.save(os.path.join(src, 'preview_hands.png'))
    spr = Image.new('RGBA', (256, 128), (0, 0, 0, 0))
    spr.paste(circle(load(src, 'p0_h1'), PX, PY, HUB_R, 48), (0, 0))
    # gems: layout 8 (capture p5_h0) has every colour - 0x2126044 [7,0,3,2,4,6,1,5]
    shot = load(src, 'p5_h0')
    for k, colour in enumerate([7, 0, 3, 2, 4, 6, 1, 5]):
        x, y = place_xy(k, 8)
        spr.paste(circle(shot, x, y, GEM_R, 16), (48 + 16 * colour, 0))
    for d, name in enumerate(['d0', 'd1', 'd2', 'd3', 'd4', 'd5', 'p4_h0']):
        box = load(src, name).crop((COUNTER[0], COUNTER[1], COUNTER[0] + 28, COUNTER[1] + 28)).convert('RGBA')
        spr.paste(box, (28 * d, 48))
    # the pointer: the DS's touch-hand icon (bottom left of the screen)
    spr.paste(load(src, 'p0_h1').crop((6, 165, 32, 189)).convert('RGBA'), (200, 48))
    raw(spr, os.path.join(folder, 'CHSPR.RAW'))
    spr.save(os.path.join(src, 'preview_sprites.png'))
    print('chest: 3 dials, 7 hand sets, hub, 8 gems, 7 digits')


if __name__ == '__main__':
    main()
