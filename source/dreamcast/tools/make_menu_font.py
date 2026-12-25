#!/usr/bin/env python3
"""Build Data/MENUFONT.TIM, the Dreamcast title menu's font (TitleScreen.cpp).

Input: a PNG of the 26 capitals in two rows of 13 on a transparent
background, in its lit colours - a face colour and, if the letters have one,
a shadow colour. Each letter sits in an 18x13 cell of the 320x240 screen; a
picture drawn at twice that size (36x26 cells, every 2x2 block one colour)
is reduced first.

The output is a 4-bit 256x32 TIM: palette entry 0 transparent, 1 the face,
2 the shadow. The game draws the letters as they are for the selected entry
and darkens them itself for the others, and it reads each letter's width
off the sheet, so the letters may be any width inside their cells.

Needs Pillow. Example (WSL):

    make_menu_font.py --alphabet alphabet.png \
        --output dreamcast/overrides/USA/Data/MENUFONT.TIM
"""
import argparse
import collections
import struct
import sys

from PIL import Image

WIDTH, HEIGHT = 256, 32
CELL_W, CELL_H = 18, 13


def rgb555(colour):
    r, g, b = colour[:3]
    value = (r * 31 + 127) // 255 | ((g * 31 + 127) // 255) << 5 | ((b * 31 + 127) // 255) << 10
    return value or 0x0421            # 0 is the transparent key


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--alphabet", required=True, help="PNG of the letters, 13 to a row")
    parser.add_argument("--output", required=True, help="TIM to write")
    args = parser.parse_args()

    image = Image.open(args.alphabet).convert("RGBA")
    if image.size == (13 * CELL_W * 2, 2 * CELL_H * 2):
        pixels = image.load()
        for y in range(0, image.height, 2):
            for x in range(0, image.width, 2):
                if not (pixels[x, y] == pixels[x + 1, y] == pixels[x, y + 1] == pixels[x + 1, y + 1]):
                    raise SystemExit(f"{args.alphabet}: double-size picture whose 2x2 blocks are not uniform")
        image = image.resize((image.width // 2, image.height // 2), Image.NEAREST)
    if image.size != (13 * CELL_W, 2 * CELL_H):
        raise SystemExit(f"{args.alphabet}: expected {13 * CELL_W}x{2 * CELL_H} "
                         f"(or twice that), found {image.width}x{image.height}")

    pixels = image.load()
    opaque = collections.Counter(pixels[x, y][:3] for y in range(image.height)
                                 for x in range(image.width) if pixels[x, y][3] >= 128)
    if not 1 <= len(opaque) <= 2:
        raise SystemExit(f"{args.alphabet}: {len(opaque)} opaque colours; a face and at most a shadow are expected")
    colours = [colour for colour, _ in opaque.most_common()]      # the face covers more
    index = {colour: i + 1 for i, colour in enumerate(colours)}

    rows = [[index[pixels[x, y][:3]] if (x < image.width and y < image.height and pixels[x, y][3] >= 128) else 0
             for x in range(WIDTH)] for y in range(HEIGHT)]
    packed = bytearray()
    for row in rows:
        for x in range(0, WIDTH, 2):
            packed.append(row[x] | (row[x + 1] << 4))

    clut = [0x0000] + [rgb555(colour) for colour in colours] + [0x0000] * (15 - len(colours))
    out = struct.pack("<II", 0x10, 8)
    out += struct.pack("<IHHHH", 12 + 32, 0, 480, 16, 1) + struct.pack("<16H", *clut)
    out += struct.pack("<IHHHH", 12 + len(packed), 0, 0, WIDTH // 4, HEIGHT) + bytes(packed)
    open(args.output, "wb").write(out)

    widths = []
    for glyph in range(26):
        x0, y0 = (glyph % 13) * CELL_W, (glyph // 13) * CELL_H
        used = [x for x in range(CELL_W) if any(rows[y0 + y][x0 + x] for y in range(CELL_H))]
        widths.append(used[-1] - used[0] + 1 if used else 0)
    print(f"{args.output}: face {colours[0]}" + (f", shadow {colours[1]}" if len(colours) > 1 else "") +
          f", letter widths {widths}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
