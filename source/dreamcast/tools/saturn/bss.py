"""The Saturn's room backgrounds (STAGEn/ROOMsrr.BSS).

    bss.py SATURN_TRACK1_BIN STAGEn/ROOMsrr.BSS OUT_DIR

A BSS file starts with twenty big-endian offsets: ten palette slots, then ten
picture slots, one of each per camera; a slot the room does not use points
at a one-word filler. A palette is 256 words, the Saturn's 5:5:5 with blue
highest and the top bit set (the PlayStation's layout bar that bit). Each picture is 320x240 8-bit pixels compressed with the
game's LZ (unpack.py), stored in 8x8 cells, forty to a row. pictures() gives
each camera's picture as 320x240 (r, g, b) tuples; the command writes them
as PPMs.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from unpack import unpack

WIDTH, HEIGHT = 320, 240


def palettes_and_pixels(bss):
    """[(palette words, 320x240 palette indices row by row)] per camera."""
    offsets = list(struct.unpack_from('>20I', bss, 0)) + [len(bss)]
    # Ten palette slots, then ten picture slots; a slot the room does not use
    # points at a one-word filler (the value 1).
    palettes = [offsets[i] for i in range(10) if offsets[i + 1] - offsets[i] == 0x200]
    pictures = [(offsets[i], offsets[i + 1]) for i in range(10, 20) if offsets[i + 1] - offsets[i] > 8]
    if len(palettes) != len(pictures):
        raise SystemExit('%d palettes, %d pictures' % (len(palettes), len(pictures)))
    out = []
    for palette_at, (start, end) in zip(palettes, pictures):
        palette = struct.unpack_from('>256H', bss, palette_at)
        cells = unpack(bss[start:end], 0)[0]
        if len(cells) != WIDTH * HEIGHT:
            raise SystemExit('a picture of %d pixels' % len(cells))
        rows = bytearray(WIDTH * HEIGHT)
        for k in range(len(cells) // 64):
            cx, cy = k % (WIDTH // 8), k // (WIDTH // 8)
            for y in range(8):
                at = (cy * 8 + y) * WIDTH + cx * 8
                rows[at:at + 8] = cells[k * 64 + y * 8:k * 64 + y * 8 + 8]
        out.append((palette, bytes(rows)))
    return out


def rgb(word):
    return ((word & 31) << 3 | (word & 31) >> 2, (word >> 5 & 31) << 3 | (word >> 5 & 31) >> 2,
            (word >> 10 & 31) << 3 | (word >> 10 & 31) >> 2)


def pictures(bss):
    return [[rgb(palette[p]) for p in pixels] for palette, pixels in palettes_and_pixels(bss)]


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    from disc import Disc
    image, name, out = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    for c, picture in enumerate(pictures(Disc(image).file(name))):
        path = os.path.join(out, '%s_%d.ppm' % (os.path.splitext(os.path.basename(name))[0], c))
        open(path, 'wb').write(b'P6 %d %d 255\n' % (WIDTH, HEIGHT) +
                               bytes(v for px in picture for v in px))
        print(path)


if __name__ == '__main__':
    main()
