#!/usr/bin/env python3
"""Build the Extras menu's pictures (src/game/Extras.cpp).

    EXTRASBG.PIX   the owner's background with a darkened title bar along
                   the top and a help bar along the bottom (320x240)
    EXMENUBG.PIX   the same for the Extras menu, a dark strip behind each
                   entry and the description, as Game Options has
    EXFILMBG.PIX   ...for the Movie Theater: strips behind the films and the
                   length
    EXSOUNDBG.PIX  ...for the Sound Test: behind the tabs, the sounds and
                   what is playing
    EXCOSTBG.PIX   the same with the original Option Mode's metal frame on
                   the left, the owner's room picture inside it, for the
                   Costumes screen (the game draws the character in front),
                   and strips behind the tabs, the outfits and the note
    EXMOVIE.TXT    the Movie Theater's films: "FMV number|seconds|title"
    EXMOVn.TIM     a still from each film, 128x96, four to an 8-bit sheet
                   (film i is sheet i/4, cell i%4: x 128*(cell%2), y 96*(cell/2))
    EXSOUND.TXT    the Sound Test's lists: "#MUSIC", "#EFFECTS" and "#VOICES",
                   then "name|seconds" lines (the game's own sound files)
    EXCREDn.PIX    the credits pages, baked from credits.txt (a page of text is
                   more letters than the game can draw as sprites in a frame),
                   with their number in EXCRED.TXT
    EXVIEWBG.PIX   the Model Viewer's dark stage
    EXARTn.PIX     the Art Gallery's pictures, each fitted whole on black,
    EXARTSn.TIM    their thumbnails (80x60, twelve to an 8-bit sheet: three
                   across, four down) and EXART.TXT their titles, one a line
                   after a '#' comment (only the comment without --gallery)

The films and their titles come from a text file (movies.txt) so they can be
renamed without code; the stills are taken from the owner's movie files with
ffmpeg, halfway into each film.

Needs Pillow and ffmpeg. Example (WSL):

    make_extras_assets.py --background dreamcast/overrides/sources/extras/background.png \\
        --room dreamcast/overrides/sources/extras/office.png \\
        --frame dreamcast/overrides/reference/options_jopt06.png \\
        --movies dreamcast/overrides/sources/extras/movies.txt \\
        --game "/mnt/f/NonSteam/Resident Evil GOG/USA" \\
        --output dreamcast/overrides/USA/Data
"""
import argparse
import math
import os
import struct
import subprocess
import tempfile
import wave

from PIL import Image, ImageDraw

CELL_W, CELL_H = 128, 96

# The frame on the original Option Mode sheet (options_jopt06.png, 320x240)
# and its window; Extras.cpp places the character against the window.
FRAME = (8, 62, 130, 223)
WINDOW = (18, 70, 120, 214)
# The Costumes screen raises them (and the character, Extras.cpp
# COSTUME_RAISE) so the frame's top lines up with the first outfit and its
# foot clears the help bar.
RAISE = 15
# Where the character's feet meet the floor in that window (Extras.cpp,
# model_draw: the Option Mode's place for the player, raised), and the
# half-size of the soft shadow baked under them.
SHADOW = (73, 196 - RAISE)
SHADOW_SIZE = (23, 6)


def write_pix(image, path):
    out = bytearray()
    for r, g, b in image.convert("RGB").getdata():
        value = (r * 31 + 127) // 255 | ((g * 31 + 127) // 255) << 5 | ((b * 31 + 127) // 255) << 10
        out += struct.pack("<H", value or 0x0421)
    open(path, "wb").write(out)


def floor_shadow(image):
    """A soft dark ellipse on the floor where the Costumes character stands,
    darkest under the feet and fading out to its edge."""
    px = image.load()
    cx, cy = SHADOW
    rx, ry = SHADOW_SIZE
    for y in range(cy - ry, cy + ry + 1):
        for x in range(cx - rx, cx + rx + 1):
            d = (((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2) ** 0.5
            if d >= 1.0:
                continue
            keep = 1.0 - 0.72 * (1.0 - d * d) ** 1.2
            r, g, b = px[x, y]
            px[x, y] = (int(r * keep), int(g * keep), int(b * keep))


def bars(image):
    shade = Image.new("RGBA", image.size, (0, 0, 0, 0))
    draw = ImageDraw.Draw(shade)
    draw.rectangle((0, 0, 319, 20), fill=(0, 0, 0, 120))
    draw.rectangle((0, 219, 319, 239), fill=(0, 0, 0, 120))
    return Image.alpha_composite(image.convert("RGBA"), shade).convert("RGB")


# Game Options' strips (make_options_assets.py): black at 105 behind a row,
# 120 behind the description. The rows are Extras.cpp's: the menu's entries
# at y 50 + 24 i, the outfits at 50 + 17 i (up to nine), the tabs at 27, the
# films at 34 + 22 i (FILM_ROWS), the sounds at 46 + 13 i (SOUND_ROWS).
MENU_ROWS, MENU_Y0, MENU_PITCH = 6, 50, 24
OUTFIT_ROWS, OUTFIT_Y0, OUTFIT_PITCH = 9, 50, 17
FILM_ROWS, FILM_Y0, FILM_PITCH = 8, 34, 22
SOUND_ROWS, SOUND_Y0, SOUND_PITCH = 12, 46, 13


def strips(image, kind):
    shade = Image.new("RGBA", image.size, (0, 0, 0, 0))
    draw = ImageDraw.Draw(shade)
    if kind == "menu":
        for i in range(MENU_ROWS):
            y = MENU_Y0 + i * MENU_PITCH
            draw.rectangle((8, y - 4, 311, y + 15), fill=(0, 0, 0, 105))
        draw.rectangle((8, 197, 311, 211), fill=(0, 0, 0, 120))
    elif kind == "films":
        for i in range(FILM_ROWS):
            y = FILM_Y0 + i * FILM_PITCH
            draw.rectangle((4, y - 4, 165, y + 12), fill=(0, 0, 0, 105))
        draw.rectangle((168, 148, 311, 162), fill=(0, 0, 0, 120))
    elif kind == "sounds":
        draw.rectangle((8, 24, 311, 40), fill=(0, 0, 0, 105))
        for i in range(SOUND_ROWS):
            y = SOUND_Y0 + i * SOUND_PITCH
            draw.rectangle((4, y - 2, 129, y + 10), fill=(0, 0, 0, 105))
        draw.rectangle((132, 46, 311, 112), fill=(0, 0, 0, 105))
    else:
        draw.rectangle((130, 23, 315, 39), fill=(0, 0, 0, 105))
        for i in range(OUTFIT_ROWS):
            y = OUTFIT_Y0 + i * OUTFIT_PITCH
            draw.rectangle((130, y - 3, 315, y + 14), fill=(0, 0, 0, 105))
        draw.rectangle((130, 197, 315, 211), fill=(0, 0, 0, 120))
    return Image.alpha_composite(image.convert("RGBA"), shade).convert("RGB")


def find_file(folder, name):
    for f in os.listdir(folder):
        if f.lower() == name.lower():
            return os.path.join(folder, f)
    return None


def write_tim8(image, path):
    """A 256x256 8-bit TIM, palette index 0 kept for black (the colour key)."""
    q = image.convert("RGB").quantize(255, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    palette = q.getpalette()[:255 * 3]
    clut = [0x0000]
    for i in range(255):
        r, g, b = palette[i * 3:i * 3 + 3] if i * 3 + 2 < len(palette) else (0, 0, 0)
        word = (r * 31 + 127) // 255 | ((g * 31 + 127) // 255) << 5 | ((b * 31 + 127) // 255) << 10
        clut.append(word or 0x0421)            # opaque black must not be the key
    pixels = bytes(p + 1 for p in q.getdata())
    out = struct.pack("<II", 0x10, 9)
    out += struct.pack("<IHHHH", 12 + 512, 0, 480, 256, 1) + struct.pack("<256H", *clut)
    out += struct.pack("<IHHHH", 12 + len(pixels), 0, 0, 128, 256) + pixels
    open(path, "wb").write(out)


# Without ffmpeg (the Disc Builder): installer/moviestill, the game's own film
# reader built for full colour. It gives what ffprobe and ffmpeg give here: the
# file's length (the longer of picture and sound) and, for a time, the first
# frame nearest it (worked out against the stills ffmpeg made: 34.2 -> 34,
# 67.5 -> 68, 29.7 -> 30).
def still_info(tool, path):
    frames, rate, scale, sound, per_second = map(int, subprocess.run([tool, path], capture_output=True,
                                                                     text=True, check=True).stdout.split())
    return frames, rate, scale, sound, per_second


def still_seconds(tool, path):
    frames, rate, scale, sound, per_second = still_info(tool, path)
    return max(frames * scale / rate, sound / per_second if per_second else 0)


def still_frame(tool, path, seconds, out):
    frames, rate, scale = still_info(tool, path)[:3]
    frame = min(frames - 1, math.floor(seconds * rate / scale + 0.5))
    subprocess.run([tool, path, str(frame), out], check=True)


def movies(list_path, movie_dir, output, stills=None):
    films = []
    for line in open(list_path, encoding="utf-8"):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        number, name, title = [part.strip() for part in line.split("|", 2)]
        path = find_file(movie_dir, name + ".avi")
        if path is None:
            print("no movie file for", name, "- left out")
            continue
        if stills:
            seconds = still_seconds(stills, path)
        else:
            seconds = float(subprocess.run(["ffprobe", "-v", "error", "-show_entries", "format=duration",
                                            "-of", "csv=p=0", path], capture_output=True, text=True).stdout)
        films.append((int(number), path, seconds, title.upper()))
    sheets = []
    with tempfile.TemporaryDirectory() as work:
        for i, (number, path, seconds, title) in enumerate(films):
            still = os.path.join(work, "%d.png" % i)
            at = "%.2f" % max(0.5, seconds * 0.45)
            if stills:
                still = os.path.join(work, "%d.ppm" % i)
                still_frame(stills, path, float(at), still)
            else:
                subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-ss", at,
                                "-i", path, "-frames:v", "1", still], check=True)
            if i % 4 == 0:
                sheets.append(Image.new("RGB", (256, 256), (0, 0, 0)))
            cell = i % 4
            sheets[-1].paste(Image.open(still).convert("RGB").resize((CELL_W, CELL_H), Image.LANCZOS),
                             ((cell % 2) * CELL_W, (cell // 2) * CELL_H))
    for k, sheet in enumerate(sheets):
        write_tim8(sheet, os.path.join(output, "EXMOV%d.TIM" % k))
    with open(os.path.join(output, "EXMOVIE.TXT"), "w", newline="\n") as f:
        for number, path, seconds, title in films:
            f.write("%d|%d|%s\n" % (number, round(seconds), title))
    return len(films), len(sheets)


def sounds(game, output):
    with open(os.path.join(output, "EXSOUND.TXT"), "w", newline="\n") as f:
        counts = []
        for heading, folder, keep in (("#MUSIC", "Sound", lambda n: n.startswith("bgm_")),
                                      ("#EFFECTS", "Sound", lambda n: not n.startswith("bgm_")),
                                      ("#VOICES", "Voice", lambda n: True)):
            f.write(heading + "\n")
            names = sorted(n for n in os.listdir(os.path.join(game, folder))
                           if n.lower().endswith(".wav") and keep(n.lower()))
            for n in names:
                try:
                    w = wave.open(os.path.join(game, folder, n))
                    seconds = w.getnframes() / float(w.getframerate())
                except Exception:
                    continue
                f.write("%s|%d\n" % (n[:-4].lower(), max(1, round(seconds))))
            counts.append(len(names))
    return counts


def viewer_stage():
    """The Model Viewer's backdrop: black, with a faint warm light behind
    where the model stands, so dark models keep an outline."""
    # So dark, 15-bit colour has only a few steps: an ordered dither between
    # them keeps the light from showing as rings.
    bayer = (0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5)
    image = Image.new("RGB", (320, 240), (0, 0, 0))
    pixels = image.load()
    for y in range(240):
        for x in range(320):
            d = (((x - 160) / 150.0) ** 2 + ((y - 115) / 105.0) ** 2) ** 0.5
            k = max(0.0, 1.0 - d) ** 2
            threshold = (bayer[(y % 4) * 4 + x % 4] + 0.5) / 16.0
            level = []
            for peak in (34, 27, 20):
                steps = peak * k * 31 / 255.0
                whole = int(steps)
                level.append(int((whole + (1 if steps - whole > threshold else 0)) * 255 / 31))
            pixels[x, y] = tuple(level)
    return image


ART_CELL_W, ART_CELL_H = 80, 60     # thumbnails, three across and four down a sheet
# EXART.TXT's first line, so the file is never empty (an empty file on the
# disc reads as a failed load); the game skips lines starting with '#'.
GALLERY_HEADER = "# Art Gallery titles, one a line, in picture order\n"


def gallery(folder, output):
    """The Art Gallery: every picture in `folder` (sorted by file name) fitted
    whole to the screen on black (EXARTn.PIX), as a thumbnail twelve to a sheet
    (EXARTSn.TIM) and its title in EXART.TXT. Titles come from titles.txt
    ("file name|title") when it names the file, otherwise from the file name."""
    titles = {}
    listing = os.path.join(folder, "titles.txt")
    if os.path.exists(listing):
        for line in open(listing, encoding="utf-8"):
            line = line.strip()
            if line and not line.startswith("#") and "|" in line:
                name, title = [part.strip() for part in line.split("|", 1)]
                titles[name.lower()] = title
    names = sorted(n for n in os.listdir(folder)
                   if n.lower().endswith((".png", ".jpg", ".jpeg", ".bmp", ".gif")))
    sheets = []
    with open(os.path.join(output, "EXART.TXT"), "w", newline="\n") as listing_out:
        listing_out.write(GALLERY_HEADER)
        for i, name in enumerate(names):
            picture = Image.open(os.path.join(folder, name)).convert("RGB")
            scale = min(320.0 / picture.width, 240.0 / picture.height)
            size = (max(1, round(picture.width * scale)), max(1, round(picture.height * scale)))
            whole = Image.new("RGB", (320, 240), (0, 0, 0))
            whole.paste(picture.resize(size, Image.LANCZOS), ((320 - size[0]) // 2, (240 - size[1]) // 2))
            write_pix(whole, os.path.join(output, "EXART%d.PIX" % i))
            if i % 12 == 0:
                sheets.append(Image.new("RGB", (256, 256), (0, 0, 0)))
            cell = i % 12
            sheets[-1].paste(whole.resize((ART_CELL_W, ART_CELL_H), Image.LANCZOS),
                             ((cell % 3) * ART_CELL_W, (cell // 3) * ART_CELL_H))
            title = titles.get(name.lower()) or os.path.splitext(name)[0].replace("_", " ")
            listing_out.write(title.upper()[:31] + "\n")
    for k, sheet in enumerate(sheets):
        write_tim8(sheet, os.path.join(output, "EXARTS%d.TIM" % k))
    return len(names)


def option_sheet(path):
    """The Option Mode sheet. Read from the game's own JOPT06.TIM (16-bit), its
    black texels show (70, 40, 90), as in the PNG made of it earlier
    (overrides/reference/options_jopt06.png - the same picture, checked)."""
    if not path.lower().endswith(".tim"):
        return Image.open(path).convert("RGB")
    from make_extreme_assets import rgb555_to
    data = open(path, "rb").read()
    size, x, y, w, h = struct.unpack_from("<IHHHH", data, 8)
    texels = struct.unpack_from("<%dH" % (w * h), data, 20)
    sheet = Image.new("RGB", (w, h))
    sheet.putdata([(70, 40, 90) if v & 0x7FFF == 0 else rgb555_to(v) for v in texels])
    return sheet


def closet_outfits(game, costume_dir):
    """The PC game's own alternate outfits as costume folders, so the Costumes
    screen offers them like the rest: CLOSET (em1030 Chris, em1031 Jill) and
    CLOSET2 (em1032, em1033), under the playable models' names."""
    import shutil
    done = []
    for folder, files in (("CLOSET", (("em1030.emd", "CHAR10.EMD"), ("em1031.emd", "CHAR11.EMD"))),
                          ("CLOSET2", (("em1032.emd", "CHAR10.EMD"), ("em1033.emd", "CHAR11.EMD")))):
        os.makedirs(os.path.join(costume_dir, folder), exist_ok=True)
        for source, name in files:
            path = find_file(os.path.join(game, "Enemy"), source)
            if path:
                shutil.copyfile(path, os.path.join(costume_dir, folder, name))
                done.append(folder + "/" + name)
    return ", ".join(done) or "none found"


def menu_alphabet(path):
    """The title menu alphabet (drawn at twice size), halved: {letter: RGBA glyph}."""
    alpha = Image.open(path).convert("RGBA")
    alpha = alpha.resize((alpha.width // 2, alpha.height // 2), Image.NEAREST)
    glyphs = {}
    for g in range(26):
        cell = alpha.crop(((g % 13) * 18, (g // 13) * 13, (g % 13) * 18 + 18, (g // 13) * 13 + 13))
        box = cell.getbbox()
        if box:
            glyphs[chr(65 + g)] = cell.crop((box[0], 0, box[2], 13))
    return glyphs


def credits(path, plain, alphabet, output):
    """Bake the credits pages: EXCRED0.PIX, EXCRED1.PIX ... (and the count in EXCRED.TXT)."""
    from PIL import ImageFont
    font = ImageFont.load_default_imagefont() if hasattr(ImageFont, "load_default_imagefont") else ImageFont.load_default()
    glyphs = menu_alphabet(alphabet)
    pages, page = [], []
    for line in open(path, encoding="utf-8"):
        line = line.rstrip("\n")
        if line.startswith("#") or not line.strip():
            continue
        if line.strip() == "---":
            pages.append(page)
            page = []
            continue
        page.append(line)
    if page:
        pages.append(page)
    for n, lines in enumerate(pages):
        image = plain.copy()
        draw = ImageDraw.Draw(image)
        y = 30
        for line in lines:
            if line.startswith("= "):
                text = line[2:].upper()
                width = sum(glyphs[c].width + 1 if c in glyphs else 6 for c in text) - 1
                x = 160 - width // 2
                y += 8 if y > 30 else 0
                for c in text:
                    if c not in glyphs:
                        x += 6
                        continue
                    image.paste(glyphs[c], (x, y), glyphs[c])
                    x += glyphs[c].width + 1
                y += 17
            else:
                text = line.upper()
                w = draw.textlength(text, font=font)
                draw.text((160 - w / 2 + 1, y + 1), text, font=font, fill=(0, 0, 0))
                draw.text((160 - w / 2, y), text, font=font, fill=(232, 214, 186))
                y += 12
        if y > 216:
            print("credits page %d runs to y %d - past the help bar; add a \"---\" earlier" % (n, y))
        write_pix(image, os.path.join(output, "EXCRED%d.PIX" % n))
    open(os.path.join(output, "EXCRED.TXT"), "w", newline="\n").write("%d\n" % len(pages))
    return len(pages)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--background", required=True, help="320x240 PNG")
    parser.add_argument("--room", required=True, help="the picture inside the Costumes frame")
    parser.add_argument("--frame", required=True, help="the original Option Mode sheet, 320x240 (a PNG, or the game's Data/JOPT06.TIM)")
    parser.add_argument("--stills", help="moviestill.exe, to take the film stills without ffmpeg")
    parser.add_argument("--movies", help="the films' list (movies.txt)")
    parser.add_argument("--credits", help="the credits text (credits.txt)")
    parser.add_argument("--alphabet", help="the title menu alphabet PNG, for the credits' headings")
    parser.add_argument("--gallery", help="folder of the Art Gallery's pictures (and titles.txt)")
    parser.add_argument("--game", help="the owner's USA folder, for the movies and the sound lists")
    parser.add_argument("--output", required=True)
    parser.add_argument("--preview", help="folder for PNG copies of the pictures")
    args = parser.parse_args()
    if args.movies and args.game:
        count, sheets = movies(args.movies, os.path.join(args.game, "Movie"), args.output, args.stills)
        print("wrote %d films on %d still sheets" % (count, sheets))
    if args.game:
        print("sound lists: %d music, %d effects, %d voices" % tuple(sounds(args.game, args.output)))
        print("closet outfits:", closet_outfits(args.game, os.path.join(args.output, "..", "Costume")))

    background = Image.open(args.background).convert("RGB").resize((320, 240), Image.LANCZOS)
    plain = bars(background)

    costume = plain.copy()
    costume.paste(option_sheet(args.frame).crop(FRAME), (FRAME[0], FRAME[1] - RAISE))
    wx0, wy0, wx1, wy1 = WINDOW
    wy0 -= RAISE
    wy1 -= RAISE
    ww, wh = wx1 - wx0 + 1, wy1 - wy0 + 1
    room = Image.open(args.room).convert("RGB")
    crop_w = round(room.height * ww / wh)
    left = (room.width - crop_w) // 2
    costume.paste(room.crop((left, 0, left + crop_w, room.height)).resize((ww, wh), Image.LANCZOS), (wx0, wy0))
    floor_shadow(costume)
    costume = strips(costume, "costume")
    menu = strips(plain, "menu")
    films = strips(plain, "films")
    sound_page = strips(plain, "sounds")

    if args.credits and args.alphabet:
        print("wrote %d credits pages" % credits(args.credits, plain, args.alphabet, args.output))
    # A gallery smaller than the last one built must not leave pictures behind.
    for name in os.listdir(args.output):
        upper = name.upper()
        if (upper.startswith("EXART") and upper[5:6].isdigit() and upper.endswith(".PIX")) or \
           (upper.startswith("EXARTS") and upper.endswith(".TIM")):
            os.remove(os.path.join(args.output, name))
    if args.gallery and os.path.isdir(args.gallery):
        print("wrote %d gallery pictures" % gallery(args.gallery, args.output))
    else:
        # No pictures: a list with none, so the screen says so.
        open(os.path.join(args.output, "EXART.TXT"), "w", newline="\n").write(GALLERY_HEADER)
    stage = viewer_stage()
    write_pix(plain, os.path.join(args.output, "EXTRASBG.PIX"))
    write_pix(menu, os.path.join(args.output, "EXMENUBG.PIX"))
    write_pix(films, os.path.join(args.output, "EXFILMBG.PIX"))
    write_pix(sound_page, os.path.join(args.output, "EXSOUNDBG.PIX"))
    write_pix(costume, os.path.join(args.output, "EXCOSTBG.PIX"))
    write_pix(stage, os.path.join(args.output, "EXVIEWBG.PIX"))
    if args.preview:
        plain.save(os.path.join(args.preview, "extrasbg.png"))
        menu.save(os.path.join(args.preview, "exmenubg.png"))
        costume.save(os.path.join(args.preview, "excostbg.png"))
        stage.save(os.path.join(args.preview, "exviewbg.png"))
    print("wrote EXTRASBG.PIX, EXMENUBG.PIX, EXFILMBG.PIX, EXSOUNDBG.PIX, EXCOSTBG.PIX and EXVIEWBG.PIX to",
          args.output)


if __name__ == "__main__":
    main()
