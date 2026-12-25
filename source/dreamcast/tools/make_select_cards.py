#!/usr/bin/env python3
"""The character select screen's cards (Data/Select_b.tim).

The sheet is a 256x256 16-bit TIM. Each character's card is 192x128 on
screen, drawn as two pieces (CharacterSelectionScreen.cpp):

    left   80x128 at (0, 0)      shared by both cards
    right 112x128 at (80, 0)     Chris
    right 112x128 at (0, 128)    Jill

The rest of the sheet (the cursor arrows and what lies around them) is
copied through untouched. Black texels are transparent (the game ignores
the top bit, and this sheet stores them as 0x8000), so a picture's own black
is written as the darkest grey instead; transparent PNG pixels become the
key.

    make_select_cards.py export Select_b.tim OUT_DIR
        writes sheet.png, left.png, chris_right.png, jill_right.png and,
        for looking at, chris_card.png and jill_card.png (192x128 each)

    make_select_cards.py build Select_b.tim PICTURES_DIR OUT.tim
        replaces whichever of left.png, chris_right.png, jill_right.png
        are in PICTURES_DIR (at exactly their sizes above). A full card,
        chris_card.png or jill_card.png (192x128), may be given instead of
        a right piece: its right 112 columns are used, and its left 80
        columns become the shared left piece if no left.png is given - so
        the two cards must then agree there.

        To change only a face, give chris_photo.png or jill_photo.png: the
        photograph on a card is 40x48 at (85, 72). A 40x46 picture - the
        size of the status screen portraits (make_statface.py) - is accepted
        too and has its top and bottom rows repeated to fill the frame.

Needs Pillow.
"""
import os
import struct
import sys

from PIL import Image

LEFT = (0, 0, 80, 128)
RIGHT = {"chris": (80, 0, 192, 128), "jill": (0, 128, 112, 256)}
PHOTO = (85, 72, 40, 48)        # on the 192x128 card: x, y, width, height
HEADER = 20


def read_sheet(path):
    data = bytearray(open(path, "rb").read())
    if struct.unpack_from("<II", data, 0) != (0x10, 2):
        raise SystemExit(f"{path}: not a 16-bit TIM")
    width, height = struct.unpack_from("<HH", data, 16)
    if (width, height) != (256, 256):
        raise SystemExit(f"{path}: expected a 256x256 sheet, found {width}x{height}")
    return data


def to_image(data):
    image = Image.new("RGBA", (256, 256))
    pixels = image.load()
    for y in range(256):
        for x in range(256):
            v = struct.unpack_from("<H", data, HEADER + (y * 256 + x) * 2)[0]
            r, g, b = v & 31, (v >> 5) & 31, (v >> 10) & 31
            pixels[x, y] = (r * 255 // 31, g * 255 // 31, b * 255 // 31, 0 if (v & 0x7FFF) == 0 else 255)
    return image


def put(data, box, image):
    size = (box[2] - box[0], box[3] - box[1])
    if image.size != size:
        raise SystemExit(f"picture is {image.size[0]}x{image.size[1]}, needs {size[0]}x{size[1]}")
    image = image.convert("RGBA")
    pixels = image.load()
    for y in range(size[1]):
        for x in range(size[0]):
            r, g, b, a = pixels[x, y]
            if a < 128:
                value = 0x8000
            else:
                value = (r * 31 + 127) // 255 | ((g * 31 + 127) // 255) << 5 | ((b * 31 + 127) // 255) << 10
                if value == 0:
                    value = 0x0421          # opaque black, not the key
            struct.pack_into("<H", data, HEADER + ((box[1] + y) * 256 + box[0] + x) * 2, value)


def main():
    if len(sys.argv) >= 4 and sys.argv[1] == "export":
        sheet = to_image(read_sheet(sys.argv[2]))
        out = sys.argv[3]
        os.makedirs(out, exist_ok=True)
        sheet.save(os.path.join(out, "sheet.png"))
        left = sheet.crop(LEFT)
        left.save(os.path.join(out, "left.png"))
        for name, box in RIGHT.items():
            right = sheet.crop(box)
            right.save(os.path.join(out, f"{name}_right.png"))
            card = Image.new("RGBA", (192, 128))
            card.paste(left, (0, 0))
            card.paste(right, (80, 0))
            card.save(os.path.join(out, f"{name}_card.png"))
        print("exported to", out)
    elif len(sys.argv) >= 5 and sys.argv[1] == "build":
        data = read_sheet(sys.argv[2])
        pictures = sys.argv[3]
        used = []
        left_from_card = None
        for name, box in RIGHT.items():
            piece = os.path.join(pictures, f"{name}_right.png")
            card = os.path.join(pictures, f"{name}_card.png")
            if os.path.exists(piece):
                put(data, box, Image.open(piece))
                used.append(os.path.basename(piece))
            elif os.path.exists(card):
                image = Image.open(card).convert("RGBA")
                if image.size != (192, 128):
                    raise SystemExit(f"{card}: needs 192x128")
                put(data, box, image.crop((80, 0, 192, 128)))
                if left_from_card is None:
                    left_from_card = image.crop((0, 0, 80, 128))
                used.append(os.path.basename(card))
        for name, box in RIGHT.items():
            photo = os.path.join(pictures, f"{name}_photo.png")
            if not os.path.exists(photo):
                continue
            image = Image.open(photo).convert("RGBA")
            if image.size == (PHOTO[2], PHOTO[3] - 2):
                padded = Image.new("RGBA", (PHOTO[2], PHOTO[3]))
                padded.paste(image, (0, 1))
                padded.paste(image.crop((0, 0, PHOTO[2], 1)), (0, 0))
                padded.paste(image.crop((0, PHOTO[3] - 3, PHOTO[2], PHOTO[3] - 2)), (0, PHOTO[3] - 1))
                image = padded
            if image.size != (PHOTO[2], PHOTO[3]):
                raise SystemExit(f"{photo}: needs {PHOTO[2]}x{PHOTO[3]} (or {PHOTO[2]}x{PHOTO[3] - 2})")
            x = box[0] + PHOTO[0] - 80
            y = box[1] + PHOTO[1]
            put(data, (x, y, x + PHOTO[2], y + PHOTO[3]), image)
            used.append(os.path.basename(photo))
        left = os.path.join(pictures, "left.png")
        if os.path.exists(left):
            put(data, LEFT, Image.open(left))
            used.append("left.png")
        elif left_from_card is not None:
            put(data, LEFT, left_from_card)
            used.append("left piece from a card")
        if not used:
            raise SystemExit(f"no card pictures found in {pictures}")
        open(sys.argv[4], "wb").write(data)
        print("wrote", sys.argv[4], "from", ", ".join(used))
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
