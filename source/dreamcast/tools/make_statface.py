#!/usr/bin/env python3
"""Rebuild Data/Statface.tim (the status-screen portraits) from PNG pictures.

The sheet is a 64x64, 8-bit TIM holding four 32x32 cells that share one
256-colour palette; the status screen draws the top-left 30x30 of the cell
picked by the player id (MainMenu.cpp, "Draw character portrait"):

    chris (0,0)   jill (32,0)   id 2 (0,32)   rebecca (32,32)

Cells that are not replaced keep their original pixels and their original
palette entries exactly; replaced cells are matched to the entries left over.
The page's colour key is "any pure-black palette entry" (its index 0 is a real
colour - see LoadTexturePage), so black is nudged to the darkest non-black.

Needs nothing beyond the standard library. Example:

    make_statface.py --original ".../USA/Data/Statface.tim" \
        --chris chris.png --jill jill.png \
        --output dreamcast/overrides/USA/Data/Statface.tim --preview sheet.png
"""
import argparse
import struct
import sys
import zlib

CELL = 32
SHOWN = 30
CELLS = {"chris": (0, 0), "jill": (32, 0), "id2": (0, 32), "rebecca": (32, 32)}


def read_png(path):
    """Return (width, height, rows of (r, g, b) tuples). 8-bit, non-interlaced."""
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit(f"{path}: not a PNG file")
    offset, palette, packed = 8, None, b""
    while offset < len(data):
        length, kind = struct.unpack_from(">I4s", data, offset)
        body = data[offset + 8:offset + 8 + length]
        offset += 12 + length
        if kind == b"IHDR":
            width, height, depth, colour, _, _, interlace = struct.unpack(">IIBBBBB", body)
        elif kind == b"PLTE":
            palette = [tuple(body[i:i + 3]) for i in range(0, len(body), 3)]
        elif kind == b"IDAT":
            packed += body
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(colour)
    if depth != 8 or interlace or channels is None:
        raise SystemExit(f"{path}: only 8-bit non-interlaced PNGs are supported")
    raw = zlib.decompress(packed)
    stride = width * channels
    rows, previous = [], bytearray(stride)
    for y in range(height):
        start = y * (stride + 1)
        mode, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for i in range(stride):
            left = line[i - channels] if i >= channels else 0
            up = previous[i]
            corner = previous[i - channels] if i >= channels else 0
            if mode == 1:
                line[i] = (line[i] + left) & 255
            elif mode == 2:
                line[i] = (line[i] + up) & 255
            elif mode == 3:
                line[i] = (line[i] + ((left + up) >> 1)) & 255
            elif mode == 4:
                estimate = left + up - corner
                dl, du, dc = abs(estimate - left), abs(estimate - up), abs(estimate - corner)
                line[i] = (line[i] + (left if dl <= du and dl <= dc else up if du <= dc else corner)) & 255
        previous = line
        if colour == 3:
            rows.append([palette[v] for v in line])
        elif colour in (0, 4):
            rows.append([(line[x * channels],) * 3 for x in range(width)])
        else:
            rows.append([tuple(line[x * channels:x * channels + 3]) for x in range(width)])
    return width, height, rows


def write_png(path, width, height, rows):
    raw = b"".join(b"\x00" + bytes(c for pixel in row for c in pixel) for row in rows)

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    open(path, "wb").write(b"\x89PNG\r\n\x1a\n"
                           + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def resample(rows, x0, y0, x1, y1, out_w, out_h):
    """Area-average the source rectangle [x0,x1) x [y0,y1) down to out_w x out_h."""
    def spans(lo, hi, count):
        step = (hi - lo) / count
        result = []
        for i in range(count):
            a, b = lo + i * step, lo + (i + 1) * step
            cover = []
            for s in range(int(a), min(int(b - 1e-9) + 1, int(hi + 0.999))):
                weight = min(b, s + 1) - max(a, s)
                if weight > 1e-9:
                    cover.append((s, weight))
            result.append(cover)
        return result

    xs, ys = spans(x0, x1, out_w), spans(y0, y1, out_h)
    out = []
    for cover_y in ys:
        line = []
        for cover_x in xs:
            total, acc = 0.0, [0.0, 0.0, 0.0]
            for sy, wy in cover_y:
                for sx, wx in cover_x:
                    pixel = rows[sy][sx]
                    weight = wx * wy
                    total += weight
                    acc[0] += pixel[0] * weight
                    acc[1] += pixel[1] * weight
                    acc[2] += pixel[2] * weight
            line.append(tuple(c / total for c in acc))
        out.append(line)
    return out


def fit_portrait(path, mode, anchor):
    """Scale a picture into the SHOWN x SHOWN box the status screen draws."""
    width, height, rows = read_png(path)
    if mode == "stretch" or width == height:
        return resample(rows, 0, 0, width, height, SHOWN, SHOWN)
    if mode == "crop":
        # Fill the box, cutting the long axis. anchor 0 keeps the top/left
        # edge, 0.5 the centre, 1 the bottom/right edge.
        side = min(width, height)
        x0 = (width - side) * anchor if width > height else 0
        y0 = (height - side) * anchor if height > width else 0
        return resample(rows, x0, y0, x0 + side, y0 + side, SHOWN, SHOWN)
    # "fit": whole picture, bars taken from the picture's own edge pixels.
    scale = SHOWN / max(width, height)
    out_w, out_h = max(1, round(width * scale)), max(1, round(height * scale))
    small = resample(rows, 0, 0, width, height, out_w, out_h)
    pad_x, pad_y = (SHOWN - out_w) // 2, (SHOWN - out_h) // 2
    return [[small[min(max(y - pad_y, 0), out_h - 1)][min(max(x - pad_x, 0), out_w - 1)]
             for x in range(SHOWN)] for y in range(SHOWN)]


def to555(pixel):
    r, g, b = (min(31, max(0, int(c * 31 / 255 + 0.5))) for c in pixel)
    if r == 0 and g == 0 and b == 0:
        r = g = b = 1                      # pure black is this page's colour key
    return r | (g << 5) | (b << 10)


def channels555(colour):
    return colour & 31, (colour >> 5) & 31, (colour >> 10) & 31


def median_cut(colours, limit):
    """colours: {555 colour: pixel count}. Returns at most `limit` 555 colours."""
    boxes = [list(colours.items())]
    while len(boxes) < limit:
        best, best_span, best_axis = None, 0, 0
        for index, box in enumerate(boxes):
            if len(box) < 2:
                continue
            for axis in range(3):
                values = [channels555(c)[axis] for c, _ in box]
                span = (max(values) - min(values)) * sum(n for _, n in box) ** 0.5
                if span > best_span:
                    best, best_span, best_axis = index, span, axis
        if best is None:
            break
        box = sorted(boxes.pop(best), key=lambda item: channels555(item[0])[best_axis])
        half, running, cut = sum(n for _, n in box) / 2, 0, 1
        for position, (_, count) in enumerate(box[:-1]):
            running += count
            cut = position + 1
            if running >= half:
                break
        boxes += [box[:cut], box[cut:]]
    palette = []
    for box in boxes:
        total = sum(n for _, n in box)
        mean = [sum(channels555(c)[axis] * n for c, n in box) / total for axis in range(3)]
        r, g, b = (int(v + 0.5) for v in mean)
        if r == 0 and g == 0 and b == 0:
            r = g = b = 1
        palette.append(r | (g << 5) | (b << 10))
    return palette


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--original", required=True, help="the game's own Statface.tim")
    parser.add_argument("--output", required=True, help="TIM to write")
    parser.add_argument("--preview", help="optional PNG of the finished sheet, enlarged 8x")
    for name in CELLS:
        parser.add_argument(f"--{name}", help=f"PNG for the {name} cell")
    parser.add_argument("--mode", choices=("crop", "fit", "stretch"), default="crop",
                        help="how a non-square picture meets the square box (default: crop)")
    parser.add_argument("--anchor", type=float, default=0.0,
                        help="crop mode: 0 keeps the top/left, 0.5 the centre, 1 the bottom/right")
    args = parser.parse_args()

    tim = bytearray(open(args.original, "rb").read())
    if struct.unpack_from("<II", tim, 0) != (0x10, 9):
        raise SystemExit("--original is not an 8-bit TIM with a palette")
    clut_bytes, _, _, clut_w, clut_h = struct.unpack_from("<IHHHH", tim, 8)
    image_at = 8 + clut_bytes
    _, _, _, words, height = struct.unpack_from("<IHHHH", tim, image_at)
    if (clut_w, clut_h, words * 2, height) != (256, 1, 64, 64):
        raise SystemExit("--original does not have the Statface layout (256 colours, 64x64)")
    clut = list(struct.unpack_from("<256H", tim, 20))
    pixels = bytearray(tim[image_at + 12:image_at + 12 + 64 * 64])

    replaced = {name: fit_portrait(getattr(args, name), args.mode, args.anchor)
                for name in CELLS if getattr(args, name)}
    if not replaced:
        raise SystemExit("nothing to replace: give at least one of --chris --jill --id2 --rebecca")

    # Entries the untouched cells (and the shared margin colour, index 0) need.
    kept = {0}
    for name, (cx, cy) in CELLS.items():
        if name not in replaced:
            kept.update(pixels[(cy + y) * 64 + cx + x] for y in range(CELL) for x in range(CELL))
    free = [index for index in range(256) if index not in kept]

    wanted = {}
    for portrait in replaced.values():
        for row in portrait:
            for pixel in row:
                wanted[to555(pixel)] = wanted.get(to555(pixel), 0) + 1
    for index, colour in zip(free, median_cut(wanted, len(free))):
        clut[index] = colour
    for index in free[len(wanted):]:
        clut[index] = 0x0421            # unused: anything but the black key

    usable = [(index, channels555(clut[index])) for index in range(1, 256) if clut[index] & 0x7FFF]
    cache, error_sum, error_max, count = {}, 0.0, 0, 0
    for name, portrait in replaced.items():
        cx, cy = CELLS[name]
        for y in range(SHOWN):
            for x in range(SHOWN):
                colour = to555(portrait[y][x])
                if colour not in cache:
                    r, g, b = channels555(colour)
                    cache[colour] = min(usable, key=lambda e: (e[1][0] - r) ** 2 + (e[1][1] - g) ** 2 + (e[1][2] - b) ** 2)
                index, (pr, pg, pb) = cache[colour]
                r, g, b = channels555(colour)
                worst = max(abs(pr - r), abs(pg - g), abs(pb - b))
                error_sum, error_max, count = error_sum + worst, max(error_max, worst), count + 1
                pixels[(cy + y) * 64 + cx + x] = index

    struct.pack_into("<256H", tim, 20, *clut)
    tim[image_at + 12:image_at + 12 + 64 * 64] = pixels
    open(args.output, "wb").write(tim)
    print(f"{args.output}: replaced {', '.join(replaced)}; {len(wanted)} colours into {len(free)} free entries; "
          f"worst channel error {error_max}/31, mean {error_sum / count:.2f}/31")

    if args.preview:
        scale = 8
        rows = []
        for y in range(64):
            line = []
            for x in range(64):
                r, g, b = channels555(clut[pixels[y * 64 + x]])
                line += [(r * 255 // 31, g * 255 // 31, b * 255 // 31)] * scale
            rows += [line] * scale
        write_png(args.preview, 64 * scale, 64 * scale, rows)
    return 0


if __name__ == "__main__":
    sys.exit(main())
