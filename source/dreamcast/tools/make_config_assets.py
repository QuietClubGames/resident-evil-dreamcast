#!/usr/bin/env python3
"""Build the Game Config screen's files (src/game/GameConfig.cpp).

    CONFIGBG.PIX   the whole fixed part of the screen as one 320x240 picture:
                   the background, the heading, the controller with a line
                   from each control, the setting names, and every choice
                   box and volume step in its unlit state
    CONFFONT.TIM   a small fixed-width alphabet (ASCII 32..94 in 8x12 cells,
                   16 to a row, letters 6 wide) and, in the last cell, a
                   solid block the game stretches into boxes and bars

The game draws over the picture only what changes: the label at the end of
each controller line, the lit choice of each setting, the lit volume steps
and the cursor. The positions below are therefore shared with GameConfig.cpp;
change them in both places.

The small alphabet is Pillow's built-in bitmap font, standing in until the
port has one of its own.

Needs Pillow. Example (WSL):

    make_config_assets.py --background green.png --controller pad.png \
        --alphabet dreamcast/overrides/sources/menu_alphabet.png \
        --output dreamcast/overrides/USA/Data
"""
import argparse
import os
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

INK = (215, 232, 220)
DIM = (120, 150, 135)
GOLD = (255, 236, 130)
LINE = (175, 205, 185)
BOX_OFF, BOX_OFF_EDGE, BOX_OFF_INK = (14, 40, 34), (50, 80, 70), (90, 120, 108)
STEP_OFF, STEP_EDGE = (16, 44, 38), (60, 100, 86)

ROW0, PITCH = 118, 13                 # first setting row, distance between rows
ROWS = ["CONTROL TYPE", "AUTO AIM", "QUICK TURN", "RELOAD BUTTON", "SOUND",
        "MUSIC VOLUME", "EFFECTS VOLUME", "MEMORY CARD"]
CHOICES = {1: ("ON", "OFF"), 2: ("ON", "OFF"), 3: ("ON", "OFF"), 4: ("STEREO", "MONO")}
BOX_X = (176, 232)                    # the two choice boxes, 50x12
TYPE_BOX = (190, 268)                 # the control type box, left and right edge
STEP_X, STEP_PITCH = 176, 11          # ten volume steps, 9x8
PAD_TOP, PAD_HEIGHT = 26, 86
# Where each control is on the controller picture as supplied (320x240, the
# controller occupying 52,10 .. 272,228), and the row its label is written on.
LEFT = [("L", (104, 40), 28), ("STICK", (80, 90), 46), ("DPAD", (96, 136), 64), ("START", (161, 173), 98)]
RIGHT = [("R", (220, 40), 28), ("Y", (236, 82), 42), ("B", (258, 103), 56), ("A", (236, 124), 76),
         ("X", (215, 103), 96)]
LABEL_LEFT_X, LABEL_RIGHT_X = 104, 216


def small_font():
    if hasattr(ImageFont, "load_default_imagefont"):
        return ImageFont.load_default_imagefont()
    return ImageFont.load_default()


def write_pix(image, path):
    out = bytearray()
    for r, g, b in image.convert("RGB").getdata():
        value = (r * 31 + 127) // 255 | ((g * 31 + 127) // 255) << 5 | ((b * 31 + 127) // 255) << 10
        out += struct.pack("<H", value or 0x0421)
    open(path, "wb").write(out)


def write_font(path):
    font = small_font()
    sheet = Image.new("L", (128, 48), 0)
    draw = ImageDraw.Draw(sheet)
    for code in range(32, 95):
        cell = code - 32
        draw.text(((cell % 16) * 8, (cell // 16) * 12), chr(code), font=font, fill=255)
    draw.rectangle((15 * 8, 3 * 12, 127, 47), fill=255)          # the solid block
    pixels = sheet.load()
    packed = bytearray()
    for y in range(48):
        for x in range(0, 128, 2):
            packed.append((1 if pixels[x, y] >= 128 else 0) | ((1 if pixels[x + 1, y] >= 128 else 0) << 4))
    clut = [0x0000, 0x7FFF] + [0x0000] * 14
    out = struct.pack("<II", 0x10, 8)
    out += struct.pack("<IHHHH", 12 + 32, 0, 480, 16, 1) + struct.pack("<16H", *clut)
    out += struct.pack("<IHHHH", 12 + len(packed), 0, 0, 128 // 4, 48) + bytes(packed)
    open(path, "wb").write(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--background", required=True, help="320x240 PNG")
    parser.add_argument("--controller", required=True, help="controller PNG on a transparent background")
    parser.add_argument("--alphabet", required=True, help="the title menu alphabet, for the heading")
    parser.add_argument("--output", required=True, help="folder for CONFIGBG.PIX and CONFFONT.TIM")
    parser.add_argument("--preview", help="also write the baked picture here as a PNG")
    args = parser.parse_args()

    background = Image.open(args.background).convert("RGB")
    if background.size != (320, 240):
        raise SystemExit(f"{args.background}: needs 320x240")
    shade = Image.new("RGBA", background.size, (0, 0, 0, 0))
    sd = ImageDraw.Draw(shade)
    sd.rectangle((0, 0, 319, 20), fill=(0, 0, 0, 110))
    sd.rectangle((8, 23, 311, 114), fill=(0, 0, 0, 70))
    for i in range(len(ROWS)):
        sd.rectangle((8, ROW0 + i * PITCH, 311, ROW0 + 12 + i * PITCH), fill=(0, 0, 0, 95))
    img = Image.alpha_composite(background.convert("RGBA"), shade).convert("RGB")
    draw = ImageDraw.Draw(img)
    font = small_font()

    def text(s, x, y, colour, right=False, centre=None):
        w = draw.textlength(s, font=font)
        if right:
            x -= w
        if centre is not None:
            x = centre - w / 2
        draw.text((x + 1, y + 1), s, font=font, fill=(0, 0, 0))
        draw.text((x, y), s, font=font, fill=colour)

    # the heading, in the title menu's alphabet
    alphabet = Image.open(args.alphabet).convert("RGBA")
    if alphabet.size == (468, 52):
        alphabet = alphabet.resize((234, 26), Image.NEAREST)
    x = 12
    for ch in "GAME CONFIG":
        if ch == " ":
            x += 6
            continue
        g = ord(ch) - 65
        cell = alphabet.crop(((g % 13) * 18, (g // 13) * 13, (g % 13) * 18 + 18, (g // 13) * 13 + 13))
        box = cell.getbbox()
        glyph = cell.crop((box[0], 0, box[2], 13))
        faces = sorted({p[:3] for p in glyph.getdata() if p[3] >= 128}, key=sum)
        for gy in range(13):
            for gx in range(glyph.width):
                p = glyph.getpixel((gx, gy))
                if p[3] >= 128:
                    img.putpixel((x + gx, 4 + gy), (225, 238, 228) if p[:3] == faces[-1] else (20, 40, 34))
        x += glyph.width + 1

    # the controller and its lines
    pad = Image.open(args.controller).convert("RGBA")
    box = pad.getbbox()
    pad = pad.crop(box)
    scale = PAD_HEIGHT / pad.height
    pad = pad.resize((round(pad.width * scale), PAD_HEIGHT), Image.LANCZOS)
    ox, oy = 160 - pad.width // 2, PAD_TOP
    img.paste(pad, (ox, oy), pad)
    for side, entries in (("left", LEFT), ("right", RIGHT)):
        for _, (px, py), y in entries:
            bx, by = round(ox + (px - box[0]) * scale), round(oy + (py - box[1]) * scale)
            if side == "left":
                draw.line((LABEL_LEFT_X + 3, y + 5, bx, y + 5), fill=LINE)
            else:
                draw.line((LABEL_RIGHT_X - 3, y + 5, bx, y + 5), fill=LINE)
            draw.line((bx, y + 5, bx, by), fill=LINE)
            draw.rectangle((bx - 1, by - 1, bx + 1, by + 1), fill=GOLD)

    # the settings, every choice unlit
    for i, label in enumerate(ROWS):
        y = ROW0 + 1 + i * PITCH
        text(label, 26, y, INK)
        if i == 0:
            text("<", 178, y, GOLD)
            draw.rectangle((TYPE_BOX[0], y, TYPE_BOX[1], y + 10), fill=(40, 120, 96), outline=(190, 225, 200))
            text(">", 274, y, GOLD)
        elif i in CHOICES:
            for bx, word in zip(BOX_X, CHOICES[i]):
                draw.rectangle((bx, y, bx + 49, y + 11), fill=BOX_OFF, outline=BOX_OFF_EDGE)
                text(word, 0, y + 1, BOX_OFF_INK, centre=bx + 25)
        elif label == "MEMORY CARD":
            text("<", 178, y, GOLD)
            draw.rectangle((TYPE_BOX[0], y, TYPE_BOX[1], y + 10), fill=(40, 120, 96), outline=(190, 225, 200))
            text(">", 274, y, GOLD)
        else:
            for step in range(10):
                draw.rectangle((STEP_X + step * STEP_PITCH, y + 2, STEP_X + 8 + step * STEP_PITCH, y + 9),
                               fill=STEP_OFF, outline=STEP_EDGE)
    text("UP/DOWN SELECT  LEFT/RIGHT CHANGE  B BACK", 0, 226, DIM, centre=160)

    os.makedirs(args.output, exist_ok=True)
    write_pix(img, os.path.join(args.output, "CONFIGBG.PIX"))
    write_font(os.path.join(args.output, "CONFFONT.TIM"))
    if args.preview:
        img.resize((640, 480), Image.NEAREST).save(args.preview)
    print("wrote CONFIGBG.PIX and CONFFONT.TIM to", args.output)
    return 0


if __name__ == "__main__":
    sys.exit(main())
