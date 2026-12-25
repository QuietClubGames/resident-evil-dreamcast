#!/usr/bin/env python3
"""The purple Hunter's view up out of room 309's pit (PitView.cpp).

    make_pit_view.py PICTURE.png OUT_DATA

PICTURE  the owner's 640x480 painting of the pit seen from its bottom
         (overrides/sources/purple_hunter/room 309/pit view (hunter).png)
OUT_DATA dreamcast/overrides/USA/Data

Writes PITVIEW.TIM, the background (320x240, 16-bit, as a room camera's),
and PITMASK.TIM, what stands in front of the player: the pit's walls below
the rim and the rope along it (320x128, 8-bit, colour 0 see-through). A
player beside the pit is seen from the bottom of it, so the rim hides their
feet; only the top 128 rows are needed, as the player never comes lower.

The see-through part is the dark cave above the rim, between the two side
walls (OPEN, in the painting's 640x480), less the rope and posts crossing it
(their reddish texels grown by ROPE_GROW pixels, so their dark edges stay).
A "PICTURE foreground.png" beside the painting overrides that: the painting
with magenta where the player shows through, painted by hand.
"""
import struct
import sys

from PIL import Image, ImageDraw, ImageFilter

OPEN = [(95, 0), (122, 130), (505, 188), (540, 80), (590, 0)]
MASK_ROWS = 128
ROPE_GROW = 1                 # pixels kept round the rope, in the 640x480 painting


def rgb555(r, g, b):
    return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)


def background(img):
    small = img.resize((320, 240), Image.LANCZOS)
    pixels = b''.join(struct.pack('<H', rgb555(*small.getpixel((x, y))))
                      for y in range(240) for x in range(320))
    return (struct.pack('<II', 0x10, 0x02) +
            struct.pack('<I4H', 12 + len(pixels), 0, 0, 320, 240) + pixels)


def found(img):
    """The cut-out worked out from the painting: solid but for OPEN."""
    hole = Image.new('L', img.size, 0)
    ImageDraw.Draw(hole).polygon(OPEN, fill=255)
    src, h = img.load(), hole.load()
    # The rope and posts: their lit, reddish texels, grown by a few pixels so
    # their dark edges and bindings come too.
    rope = Image.new('L', img.size, 0)
    rp = rope.load()
    for y in range(img.size[1]):
        for x in range(img.size[0]):
            r, g, b = src[x, y]
            if h[x, y] and r > g + 6 and r > 45:
                rp[x, y] = 255
    rope = rope.filter(ImageFilter.MaxFilter(ROPE_GROW * 2 + 1))
    rp = rope.load()
    keep = Image.new('L', img.size, 255)
    k = keep.load()
    for y in range(img.size[1]):
        for x in range(img.size[0]):
            if h[x, y] and not rp[x, y]:
                k[x, y] = 0
    return keep


def painted(path):
    """The owner's own cut-out: the painting with magenta (255, 0, 255) where
    the player shows through."""
    img = Image.open(path).convert('RGB')
    keep = Image.new('L', img.size, 255)
    src, k = img.load(), keep.load()
    for y in range(img.size[1]):
        for x in range(img.size[0]):
            r, g, b = src[x, y]
            if r > 200 and g < 60 and b > 200:
                k[x, y] = 0
    return keep


def mask(img, keep):
    small = img.resize((320, 240), Image.LANCZOS).crop((0, 0, 320, MASK_ROWS))
    # a 2x2 block stays solid if half of it is
    solid = keep.resize((320, 240), Image.BOX).crop((0, 0, 320, MASK_ROWS))
    # in the background's own 15-bit colours, so the two match where they meet
    small = small.point(lambda v: v & 0xF8)
    pal = small.quantize(255, kmeans=4)
    colours = (pal.getpalette() + [0] * 765)[:255 * 3]
    # 0 is see-through; the game keys only that index when the CLUT's first
    # entry is 0 (LoadTexturePage), so black elsewhere stays black
    clut = [0]
    for i in range(255):
        clut.append(rgb555(*colours[i * 3:i * 3 + 3]))
    idx = pal.load()
    s = solid.load()
    data = bytes(idx[x, y] + 1 if s[x, y] >= 128 else 0
                 for y in range(MASK_ROWS) for x in range(320))
    clut_bytes = b''.join(struct.pack('<H', c) for c in clut)
    return (struct.pack('<II', 0x10, 0x09) +
            struct.pack('<I4H', 12 + len(clut_bytes), 0, 480, 256, 1) + clut_bytes +
            struct.pack('<I4H', 12 + len(data), 0, 0, 160, MASK_ROWS) + data)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    img = Image.open(sys.argv[1]).convert('RGB')
    if img.size != (640, 480):
        raise SystemExit('%s is %dx%d, not 640x480' % (sys.argv[1], img.size[0], img.size[1]))
    import os
    own = os.path.splitext(sys.argv[1])[0] + ' foreground.png'
    keep = painted(own) if os.path.isfile(own) else found(img)
    print('cut-out:', own if os.path.isfile(own) else 'worked out from the painting')
    for name, data in (('PITVIEW.TIM', background(img)), ('PITMASK.TIM', mask(img, keep))):
        path = os.path.join(sys.argv[2], name)
        with open(path, 'wb') as f:
            f.write(data)
        print('wrote %s (%d bytes)' % (path, len(data)))


if __name__ == '__main__':
    main()
