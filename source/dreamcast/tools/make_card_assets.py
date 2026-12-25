#!/usr/bin/env python3
"""Make the memory card screen's pictures (CardSelect.cpp).

    make_card_assets.py --background ZOMBIE.png --re3 RE3_TRACK03.bin
                        --alphabet menu_alphabet.png --output OVERRIDES/USA/Data

--background  the owner's picture behind the screen (any size; fitted to 320x240)
--re3         Resident Evil 3's data track (the GDI's track03.bin), read only:
              its card screen's sheet, RETENUTO/DC_U/VM_IMG.PVR, gives the
              VMU picture (a 256x256 ARGB1555 rectangle; the card at 0,2 is
              54x96, drawn at half size on the 320x240 screen)
--alphabet    the title menu alphabet, for the heading (as make_options_assets.py)

Writes CARDBG.PIX (the picture darkened, the heading, the strips and the
ports' and sockets' letters, as RE3's screen lays them out) and CARDVMU.TIM
(the VMU picture, 8-bit, colour 0 left out).
"""
import argparse
import os
import struct
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, 'saturn'))
from make_config_assets import small_font, write_pix   # noqa: E402

# Shared with CardSelect.cpp.
COLS = (80, 133, 186, 239)           # ports A..D, the card's centre
ROWS_Y = (58, 112)                    # sockets 1, 2: the card's top
CARD_W, CARD_H = 27, 48
GRID = (40, 34, 279, 178)             # the strip behind the cards
MESSAGE = (8, 186, 311, 224)          # the strip behind the two message lines
INK = (240, 226, 200)
LETTER = ((240, 226, 200), (30, 20, 16))


def vmu_picture(track):
    import disc
    d = disc.Disc(track)
    for name, lba, size in d.walk():
        if name.upper() == 'RETENUTO/DC_U/VM_IMG.PVR':
            b = d.read(lba, size)
            break
    else:
        raise SystemExit('%s: no RETENUTO/DC_U/VM_IMG.PVR (is it RE3 USA?)' % track)
    at = b.find(b'PVRT')
    w, h = struct.unpack_from('<HH', b, at + 12)
    data = b[at + 16:]
    img = Image.new('RGBA', (w, h))
    px = []
    for i in range(w * h):
        v = struct.unpack_from('<H', data, i * 2)[0]
        px.append(((v >> 10 & 31) * 255 // 31, (v >> 5 & 31) * 255 // 31, (v & 31) * 255 // 31,
                   255 if v & 0x8000 else 0))
    img.putdata(px)
    return img.crop((0, 2, 54, 98))


def write_tim8(img, path):
    """An 8-bit TIM, 64x128, colour 0 transparent (0x0000)."""
    canvas = Image.new('RGBA', (64, 128), (0, 0, 0, 0))
    canvas.paste(img, (0, 0))
    opaque = canvas.convert('RGB').quantize(255, dither=Image.Dither.NONE)
    pal = opaque.getpalette()[:255 * 3]
    clut = [0]
    for i in range(255):
        r, g, b = pal[i * 3:i * 3 + 3]
        v = (r >> 3) | (g >> 3) << 5 | (b >> 3) << 10
        clut.append(v or 0x0421)            # a black that is not "left out"
    index = bytearray()
    alpha = canvas.getchannel('A')
    for y in range(128):
        for x in range(64):
            index.append(0 if alpha.getpixel((x, y)) < 128 else opaque.getpixel((x, y)) + 1)
    out = struct.pack('<II', 0x10, 9)
    out += struct.pack('<IHHHH', 12 + 512, 0, 481, 256, 1) + struct.pack('<256H', *clut)
    out += struct.pack('<IHHHH', 12 + len(index), 320, 256, 64 // 2, 128) + bytes(index)
    open(path, 'wb').write(out)


def fitted(path):
    img = Image.open(path).convert('RGB')
    scale = max(320 / img.width, 240 / img.height)
    img = img.resize((round(img.width * scale), round(img.height * scale)), Image.LANCZOS)
    x, y = (img.width - 320) // 2, (img.height - 240) // 2
    return img.crop((x, y, x + 320, y + 240))


def heading(img, alphabet, text, y):
    def cell(ch):
        g = ord(ch) - 65
        c = alphabet.crop(((g % 13) * 18, (g // 13) * 13, (g % 13) * 18 + 18, (g // 13) * 13 + 13))
        box = c.getbbox()
        return c.crop((box[0], 0, box[2], 13))
    width = sum(6 if ch == ' ' else cell(ch).width + 1 for ch in text)
    x = 160 - width // 2
    for ch in text:
        if ch == ' ':
            x += 6
            continue
        glyph = cell(ch)
        faces = sorted({p[:3] for p in glyph.getdata() if p[3] >= 128}, key=sum)
        for gy in range(13):
            for gx in range(glyph.width):
                p = glyph.getpixel((gx, gy))
                if p[3] >= 128:
                    img.putpixel((x + gx, y + gy), LETTER[0] if p[:3] == faces[-1] else LETTER[1])
        x += glyph.width + 1


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--background', required=True)
    parser.add_argument('--re3', required=True)
    parser.add_argument('--alphabet', required=True)
    parser.add_argument('--output', required=True)
    parser.add_argument('--preview')
    args = parser.parse_args()

    bg = Image.blend(fitted(args.background), Image.new('RGB', (320, 240)), 0.55)
    shade = Image.new('RGBA', bg.size, (0, 0, 0, 0))
    sd = ImageDraw.Draw(shade)
    sd.rectangle((0, 0, 319, 22), fill=(0, 0, 0, 130))
    sd.rectangle(GRID, fill=(0, 0, 0, 120))
    sd.rectangle(MESSAGE, fill=(0, 0, 0, 130))
    img = Image.alpha_composite(bg.convert('RGBA'), shade).convert('RGB')
    alphabet = Image.open(args.alphabet).convert('RGBA')
    if alphabet.size == (468, 52):
        alphabet = alphabet.resize((234, 26), Image.NEAREST)
    heading(img, alphabet, 'SELECT A MEMORY CARD', 5)
    draw = ImageDraw.Draw(img)
    font = small_font()

    def text(s, x, y, centre=None):
        if centre is not None:
            x = centre - draw.textlength(s, font=font) / 2
        draw.text((x + 1, y + 1), s, font=font, fill=(0, 0, 0))
        draw.text((x, y), s, font=font, fill=INK)
    for i, letter in enumerate('ABCD'):
        text(letter, 0, 40, centre=COLS[i])
    for r, n in enumerate('12'):
        text(n, 52, ROWS_Y[r] + 20)

    os.makedirs(args.output, exist_ok=True)
    write_pix(img, os.path.join(args.output, 'CARDBG.PIX'))
    write_tim8(vmu_picture(args.re3), os.path.join(args.output, 'CARDVMU.TIM'))
    print('wrote CARDBG.PIX and CARDVMU.TIM to', args.output)
    if args.preview:
        img.save(args.preview)


if __name__ == '__main__':
    main()
