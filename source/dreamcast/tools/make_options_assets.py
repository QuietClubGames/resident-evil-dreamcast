#!/usr/bin/env python3
"""Build the Game Options screen's files (src/game/GameOptions.cpp).

    OPTIONBG.PIX   the fixed part of the screen as one 320x240 picture: the
                   Game Config background turned red, the heading in the title
                   menu's alphabet, the option names, every choice box in its
                   unlit state, the portrait preview's frame and the footer
    BATTLEBG.PIX   the same for BATTLE OPTIONS (BATTLE MODE's choice): blue,
                   with the rows that matter to the Battle Game and Extreme
                   Battle (BATTLE_ROWS)
    STATFACB.TIM   the PC's own status-screen portraits (Data/Statface.tim as
                   the game ships it), for the PORTRAITS option's Type B; the
                   disc's Data/Statface.tim is the port's (make_statface.py).
                   The disc's STATFACB.TIM is now the owner's revised type B
                   (make_statface.py over this copy): leave --statface off to
                   keep it, or re-run make_statface.py after
    SELCARDB.TIM   the PC's own character select cards (Data/Select_b.tim),
                   for Type B too; the disc's Select_b.tim is the port's
                   (make_select_cards.py)

The screen is Game Config's (make_config_assets.py) in red, without the
controller. The game draws over the picture only what changes - the lit
choices, the cursor, the line explaining the highlighted option and the
portrait - with Game Config's small font (CONFFONT.TIM). The positions below
are shared with GameOptions.cpp; change them in both places.

Needs Pillow. Example (WSL):

    make_options_assets.py --background dreamcast/overrides/sources/config/background.png \\
        --alphabet dreamcast/overrides/sources/menu_alphabet.png \\
        --statface "$RE1_GOG_USA/DATA/Statface.tim" \
        --select "$RE1_GOG_USA/DATA/Select_b.tim" \\
        --output dreamcast/overrides/USA/Data
"""
import argparse
import os
import shutil
import sys

from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_config_assets import small_font, write_pix   # noqa: E402

# Each screen's colours: Game Options red, Battle Options blue (the lit
# choices' colours are GameOptions.cpp's kLit*).
THEMES = {
    "OPTIONBG.PIX": {
        "heading": "GAME OPTIONS", "footer": "APPLIES TO THE NEXT NEW GAME",
        "tint": (1.15, 0.42, 0.38), "ink": (240, 222, 216), "dim": (170, 128, 122),
        "box": ((44, 12, 12), (96, 40, 36), (150, 104, 98)), "frame": (220, 120, 110),
        "frame_fill": (20, 4, 4), "letter": ((245, 228, 222), (50, 10, 10)),
    },
    "BATTLEBG.PIX": {
        "heading": "BATTLE OPTIONS", "footer": "APPLIES TO THE NEXT BATTLE",
        "tint": (0.36, 0.58, 1.15), "ink": (216, 228, 240), "dim": (122, 142, 172),
        "box": ((10, 20, 46), (36, 56, 100), (98, 122, 156)), "frame": (110, 150, 222),
        "frame_fill": (4, 8, 22), "letter": ((222, 234, 248), (8, 18, 52)),
    },
}

# Shared with GameOptions.cpp.
ROW0, PITCH = 28, 14                  # first option row's text, distance between rows
BOX_X0, BOX_W, BOX_GAP = 146, 52, 4   # choice boxes, 12 high
ROWS = [
    ("DIFFICULTY", ("EASY", "NORMAL", "HARD")),
    ("ENEMY VARIETY", ("OFF", "SOME", "ALL")),
    ("1995 PROTOTYPE", ("OFF", "RARE", "ALL")),
    ("ARRANGE HANDGUN", ("CUSTOM", "BERETTA")),
    ("DOORS", ("NORMAL", "FAST")),
    ("SAVING", ("RIBBONS", "FREE")),
    ("DISCARD TYPE", ("ORIGINAL", "ASK", "AUTO")),
    ("INJURY MOVEMENT", ("ON", "OFF")),
    ("GRAB ESCAPE", ("ON", "OFF")),
    ("BLOOD COLOR", ("RED", "GREEN")),
    ("PORTRAITS", ("TYPE A", "TYPE B")),
]
# Battle Options' rows: ROWS' DIFFICULTY, ENEMY VARIETY, 1995 PROTOTYPE, DOORS,
# INJURY MOVEMENT, GRAB ESCAPE, BLOOD COLOR and PORTRAITS (GameOptions.cpp, kBattleRows).
BATTLE_ROWS = [ROWS[i] for i in (0, 1, 2, 4, 7, 8, 9, 10)]
PORTRAIT = (256, 148, 49, 49)         # the preview's frame: x, y, w, h (picture at +2, +2, 45x45)
NOTE_Y = 201                          # the explanation's two lines, 11 apart, in a box 200..224


def tinted(background, tint):
    grey = background.convert("L")
    return Image.merge("RGB", tuple(grey.point(lambda v, k=k: min(255, int(v * k))) for k in tint))


def screen(background, alphabet, rows, theme):
    shade = Image.new("RGBA", background.size, (0, 0, 0, 0))
    sd = ImageDraw.Draw(shade)
    sd.rectangle((0, 0, 319, 20), fill=(0, 0, 0, 120))
    for i in range(len(rows)):
        y = ROW0 + i * PITCH
        sd.rectangle((8, y - 2, 311, y + 11), fill=(0, 0, 0, 105))
    sd.rectangle((8, NOTE_Y - 1, 311, NOTE_Y + 23), fill=(0, 0, 0, 120))
    img = Image.alpha_composite(tinted(background, theme["tint"]).convert("RGBA"), shade).convert("RGB")
    draw = ImageDraw.Draw(img)
    font = small_font()

    def text(s, x, y, colour, centre=None):
        w = draw.textlength(s, font=font)
        if centre is not None:
            x = centre - w / 2
        draw.text((x + 1, y + 1), s, font=font, fill=(0, 0, 0))
        draw.text((x, y), s, font=font, fill=colour)

    # the heading, in the title menu's alphabet: light on the screen's dark colour
    x = 12
    for ch in theme["heading"]:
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
                    img.putpixel((x + gx, 4 + gy), theme["letter"][0] if p[:3] == faces[-1] else theme["letter"][1])
        x += glyph.width + 1

    # the options, every choice unlit
    box_off, box_edge, box_ink = theme["box"]
    for i, (label, choices) in enumerate(rows):
        y = ROW0 + i * PITCH
        text(label, 24, y, theme["ink"])
        for c, word in enumerate(choices):
            bx = BOX_X0 + c * (BOX_W + BOX_GAP)
            draw.rectangle((bx, y - 1, bx + BOX_W - 1, y + 10), fill=box_off, outline=box_edge)
            text(word, 0, y, box_ink, centre=bx + BOX_W // 2)
    text(theme["footer"], 24, ROW0 + len(rows) * PITCH + 3, theme["dim"])   # under the last row
    px, py, pw, ph = PORTRAIT
    draw.rectangle((px, py, px + pw - 1, py + ph - 1), fill=theme["frame_fill"], outline=theme["frame"])
    text("UP/DOWN SELECT  LEFT/RIGHT CHANGE  B BACK", 0, 228, theme["dim"], centre=160)
    return img


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--background", required=True, help="320x240 PNG (Game Config's)")
    parser.add_argument("--alphabet", required=True, help="the title menu alphabet, for the heading")
    parser.add_argument("--statface", help="the PC game's Data/Statface.tim, copied as STATFACB.TIM")
    parser.add_argument("--select", help="the PC game's Data/Select_b.tim, copied as SELCARDB.TIM")
    parser.add_argument("--output", required=True, help="folder for OPTIONBG.PIX, BATTLEBG.PIX, STATFACB.TIM and SELCARDB.TIM")
    parser.add_argument("--preview", help="also write the baked picture here as a PNG")
    args = parser.parse_args()

    background = Image.open(args.background).convert("RGB")
    if background.size != (320, 240):
        raise SystemExit(f"{args.background}: needs 320x240")
    alphabet = Image.open(args.alphabet).convert("RGBA")
    if alphabet.size == (468, 52):
        alphabet = alphabet.resize((234, 26), Image.NEAREST)
    os.makedirs(args.output, exist_ok=True)
    pictures = {}
    for name, rows in (("OPTIONBG.PIX", ROWS), ("BATTLEBG.PIX", BATTLE_ROWS)):
        pictures[name] = screen(background, alphabet, rows, THEMES[name])
        write_pix(pictures[name], os.path.join(args.output, name))
        print("wrote", name, "to", args.output)
    if args.statface:
        shutil.copyfile(args.statface, os.path.join(args.output, "STATFACB.TIM"))
        print("wrote STATFACB.TIM (the PC's portraits) to", args.output)
    if args.select:
        shutil.copyfile(args.select, os.path.join(args.output, "SELCARDB.TIM"))
        print("wrote SELCARDB.TIM (the PC's select cards) to", args.output)
    if args.preview:
        root, ext = os.path.splitext(args.preview)
        pictures["OPTIONBG.PIX"].resize((640, 480), Image.NEAREST).save(args.preview)
        pictures["BATTLEBG.PIX"].resize((640, 480), Image.NEAREST).save(root + "_battle" + ext)
    return 0


if __name__ == "__main__":
    sys.exit(main())
