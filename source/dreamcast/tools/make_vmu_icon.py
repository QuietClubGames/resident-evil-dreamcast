#!/usr/bin/env python3
"""Build a memory card file icon for the Dreamcast port (settings_kos.cpp).

    make_vmu_icon.py --speed N OUT.BIN FRAME.png [FRAME.png ...]

A file icon on a Dreamcast memory card is 32x32 pixels, 4 bits a pixel, with
one 16-colour palette (ARGB4444) shared by all of its frames; the console's
memory card manager plays the frames in order, `speed` (in 1/30 s) each, and
loops. It takes at most three: a file whose header asks for four is shown
as damaged (seen with the console's own BIOS in Flycast). So a loop such as
A B A C has to be cut to three, e.g. A B C.

OUT.BIN is what the game reads (Data/SYSICON.BIN):

    u16 frame count, u16 speed, u16 palette[16], then 512 bytes a frame:
    32 rows of 16 bytes, two pixels a byte, the left one in the high nibble

Pixels with alpha below 128 are transparent. Frames with more than 16
colours between them are reduced to 16 with --reduce: one palette for all
frames together, chosen by median cut and refined by k-means, with no
dithering (it is pixel art). --preview writes the frames before and after,
enlarged, to check by eye. Needs Pillow.

--green-pulse turns the part that pulses green: every pixel that is not the
same in all the frames (the save icons' blue background; the face is the
same in each) has its green and blue swapped, and each frame's background
is made one colour (its average) with a palette entry of its own, so the
reduction to 16 colours cannot merge the frames' shades and stop the pulse.
That makes an Arrange game's save icons (Data/SAVECHRG.BIN,
Data/SAVEJILG.BIN) from Chris's and Jill's frames, leaving Jill's blue beret
blue.
"""
import argparse
import struct

from PIL import Image


def q4(c):
    """An 8-bit channel in the card's 4 bits, rounded to the nearest step
    (cutting the low bits instead darkens every colour)."""
    return min(15, (c + 8) // 17)


def argb4444(r, g, b, a):
    return (q4(a) << 12) | (q4(r) << 8) | (q4(g) << 4) | q4(b)


def reduce_colours(frames, keep=None):
    """The frames' opaque pixels with one shared 16-colour palette (15 if any
    pixel is transparent, which takes an entry of its own). Pixels whose
    index is in `keep` keep their colour, and their colours their entries."""
    keep = keep or set()
    clear = any(p[3] == 0 for frame in frames for p in frame)
    kept = {frame[i] for frame in frames for i in keep}
    count = (15 if clear else 16) - len(kept)
    strip = Image.new('RGB', (32 * len(frames), 32))
    strip.putdata([p[:3] for y in range(32) for frame in frames for p in frame[y * 32:(y + 1) * 32]])
    quantised = strip.quantize(count, method=Image.Quantize.MEDIANCUT, kmeans=4, dither=Image.Dither.NONE)
    palette = quantised.getpalette()
    q = quantised.load()
    out = []
    for i, frame in enumerate(frames):
        pixels = []
        for y in range(32):
            for x in range(32):
                if frame[y * 32 + x][3] == 0:
                    pixels.append((0, 0, 0, 0))
                    continue
                if y * 32 + x in keep:
                    pixels.append(frame[y * 32 + x])
                    continue
                k = q[i * 32 + x, y]
                pixels.append(tuple(q4(c) * 17 for c in palette[k * 3:k * 3 + 3]) + (255,))
        out.append(pixels)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--speed', type=int, default=10, help='1/30 s each frame is shown')
    parser.add_argument('--reduce', action='store_true', help='reduce to 16 colours if there are more')
    parser.add_argument('--preview', help='PNG of the frames before and after, enlarged')
    parser.add_argument('--green-pulse', action='store_true',
                        help='swap green and blue where the frames differ (the pulsing background)')
    parser.add_argument('output')
    parser.add_argument('frames', nargs='+')
    args = parser.parse_args()

    if len(args.frames) > 3:
        raise SystemExit('%d frames given; the memory card manager shows a file with more than 3 as damaged'
                         % len(args.frames))
    images = []
    for path in args.frames:
        image = Image.open(path).convert('RGBA')
        if image.size != (32, 32):
            raise SystemExit('%s is %dx%d; a file icon is 32x32' % (path, image.width, image.height))
        images.append(image)
    if args.green_pulse:
        if len(images) < 2:
            raise SystemExit('--green-pulse needs the frames that pulse (2 or 3)')
        data = [list(image.getdata()) for image in images]
        moving = [len({d[i] for d in data}) > 1 for i in range(1024)]
        for image, d in zip(images, data):
            pulse = [d[i] for i in range(1024) if moving[i]]
            r, g, b = (sum(p[c] for p in pulse) // len(pulse) for c in range(3))
            image.putdata([(r, b, g, 255) if moving[i] else p for i, p in enumerate(d)])
    frames = [[(0, 0, 0, 0) if a < 128 else (q4(r) * 17, q4(g) * 17, q4(b) * 17, 255)
               for r, g, b, a in image.getdata()] for image in images]
    colours = {p for frame in frames for p in frame}
    if len(colours) > 16:
        if not args.reduce:
            raise SystemExit('the frames use %d colours between them; a file icon has 16 (try --reduce)'
                             % len(colours))
        frames = reduce_colours(frames, {i for i in range(1024) if moving[i]} if args.green_pulse else None)
    if args.preview:
        sheet = Image.new('RGB', (len(images) * 200 + 8, 2 * 200 + 8), (40, 40, 40))
        for i, (image, frame) in enumerate(zip(images, frames)):
            after = Image.new('RGBA', (32, 32))
            after.putdata(frame)
            for row, picture in enumerate((image, after)):
                big = picture.resize((192, 192), Image.NEAREST)
                sheet.paste(big, (8 + i * 200, 8 + row * 200), big)
        sheet.save(args.preview)

    # One palette for every frame, in the 4-bit-per-channel colours the card stores.
    palette = []
    for frame in frames:
        for pixel in frame:
            word = argb4444(*pixel)
            if word not in palette:
                palette.append(word)
    if len(palette) > 16:
        raise SystemExit('the frames use %d colours between them; a file icon has 16' % len(palette))
    palette += [0] * (16 - len(palette))

    out = struct.pack('<2H', len(frames), args.speed) + struct.pack('<16H', *palette)
    for frame in frames:
        indices = [palette.index(argb4444(*p)) for p in frame]
        out += bytes((indices[i] << 4) | indices[i + 1] for i in range(0, 1024, 2))
    open(args.output, 'wb').write(out)
    print('%s: %d frames, %d colours, speed %d' % (args.output, len(frames), len([w for w in palette if w]), args.speed))


if __name__ == '__main__':
    main()
