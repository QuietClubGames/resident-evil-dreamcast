#!/usr/bin/env python3
"""Build the graded results screen's files (EndingScreen.cpp, g_optGradedResults).

From eight 320x240 pictures named <chris|jill>_<s|a|b|c>.png it writes
RANK<C|J><S|A|B|C>.PIX, the raw 16-bit format of the game's own results
stills. From the game's EN07.TIM and fontus.tim it writes EN07R.TIM: the
results text sheet extended from 168 to 256 rows, with "RANK" at (0, 183) and
the letters S A B C doubled in size in 16x28 cells from (64, 176).

Needs Pillow. Example (WSL):

    make_results_assets.py --data "/mnt/f/.../USA/Data" \
        --pictures dreamcast/overrides/sources/results \
        --output dreamcast/overrides/USA/Data
"""
import argparse
import os
import struct
import sys

from PIL import Image

BAYER = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5))


def find(directory, name):
    for entry in os.listdir(directory):
        if entry.upper() == name.upper():
            return os.path.join(directory, entry)
    raise SystemExit(f"{name} not found in {directory}")


def write_pix(source, destination):
    image = Image.open(source).convert("RGB")
    if image.size != (320, 240):
        image = image.resize((320, 240), Image.LANCZOS)
    pixels = image.load()
    out = bytearray()
    for y in range(240):
        for x in range(320):
            # Ordered dither down to five bits a channel: 8 steps of error.
            bias = (BAYER[y & 3][x & 3] + 0.5) / 16.0 * 8.0 - 4.0
            r, g, b = (min(31, max(0, int((c + bias) * 31 / 255 + 0.5))) for c in pixels[x, y])
            value = r | (g << 5) | (b << 10)
            # The game's own stills contain no 0x0000, the colour-key value.
            out += struct.pack("<H", value if value else 0x0421)
    open(destination, "wb").write(out)


def read_tim4(path):
    data = open(path, "rb").read()
    if struct.unpack_from("<II", data, 0) != (0x10, 8):
        raise SystemExit(f"{path}: not a 4-bit TIM with a palette")
    clut_bytes = struct.unpack_from("<I", data, 8)[0]
    clut = struct.unpack_from("<16H", data, 20)
    image_at = 8 + clut_bytes
    _, _, _, words, height = struct.unpack_from("<IHHHH", data, image_at)
    width = words * 4
    raw = data[image_at + 12:image_at + 12 + (width // 2) * height]
    rows = [[(raw[y * (width // 2) + x // 2] >> 4) if x & 1 else (raw[y * (width // 2) + x // 2] & 15)
             for x in range(width)] for y in range(height)]
    return data, image_at, clut, rows


def luminance(colour):
    return (colour & 31) + ((colour >> 5) & 31) + ((colour >> 10) & 31)


def write_en07r(data_dir, destination):
    sheet, image_at, sheet_clut, rows = read_tim4(find(data_dir, "EN07.TIM"))
    _, _, font_clut, font = read_tim4(find(data_dir, "fontus.tim"))
    if len(rows[0]) != 256 or len(rows) > 176:
        raise SystemExit("EN07.TIM is not the 256-wide sheet this expects")

    # Font palette index -> sheet palette index. 0 stays transparent; the
    # font's black entries are its outline and take the sheet's darkest
    # opaque entry; the rest take the nearest brightness.
    opaque = [i for i in range(1, 16) if sheet_clut[i] & 0x7FFF]
    darkest = min(opaque, key=lambda i: luminance(sheet_clut[i]))
    remap = [0] * 16
    for i in range(1, 16):
        if font_clut[i] & 0x7FFF == 0:
            remap[i] = darkest
        else:
            remap[i] = min(opaque, key=lambda j: abs(luminance(sheet_clut[j]) - luminance(font_clut[i])))

    rows = [row[:] for row in rows] + [[0] * 256 for _ in range(256 - len(rows))]

    def glyph(char, left, top, scale):
        code = ord(char)
        u, v = (code % 18) * 8, (code // 18) * 14
        for y in range(14 * scale):
            for x in range(8 * scale):
                rows[top + y][left + x] = remap[font[v + y // scale][u + x // scale]]

    for i, char in enumerate("RANK"):
        glyph(char, i * 8, 183, 1)
    for i, char in enumerate("SABC"):
        glyph(char, 64 + i * 16, 176, 2)

    packed = bytearray()
    for row in rows:
        for x in range(0, 256, 2):
            packed.append(row[x] | (row[x + 1] << 4))
    out = bytearray(sheet[:image_at])
    out += struct.pack("<IHHHH", 12 + len(packed), *struct.unpack_from("<HH", sheet, image_at + 4), 64, 256)
    out += packed
    open(destination, "wb").write(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--data", required=True, help="the game's own Data folder")
    parser.add_argument("--pictures", required=True, help="folder with <chris|jill>_<s|a|b|c>.png")
    parser.add_argument("--output", required=True, help="folder to write the files into")
    args = parser.parse_args()

    os.makedirs(args.output, exist_ok=True)
    written = []
    for who in ("chris", "jill"):
        for grade in "sabc":
            source = os.path.join(args.pictures, f"{who}_{grade}.png")
            if not os.path.exists(source):
                print(f"skipped (no picture): {source}")
                continue
            name = f"RANK{who[0].upper()}{grade.upper()}.PIX"
            write_pix(source, os.path.join(args.output, name))
            written.append(name)
    write_en07r(args.data, os.path.join(args.output, "EN07R.TIM"))
    written.append("EN07R.TIM")
    print("wrote", ", ".join(written))
    return 0


if __name__ == "__main__":
    sys.exit(main())
