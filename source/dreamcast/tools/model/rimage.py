"""The little of image handling emdtool.py needs, in plain Python, so that it
runs inside Blender (whose Python has no Pillow): an RGBA picture, PNG in and
out, and reduction to a palette.
"""
import struct
import zlib


class Picture:
    """w x h RGBA, rows top to bottom, pixels as (r, g, b, a) tuples."""

    def __init__(self, w, h, pixels=None):
        self.w, self.h = w, h
        self.px = pixels if pixels is not None else [(0, 0, 0, 0)] * (w * h)

    @property
    def size(self):
        return self.w, self.h

    def get(self, x, y):
        return self.px[y * self.w + x]

    def crop(self, x0, y0, x1, y1):
        out = Picture(x1 - x0, y1 - y0)
        out.px = [self.px[y * self.w + x] if 0 <= x < self.w and 0 <= y < self.h else (0, 0, 0, 0)
                  for y in range(y0, y1) for x in range(x0, x1)]
        return out

    def paste(self, other, x0, y0):
        for y in range(other.h):
            if 0 <= y0 + y < self.h:
                for x in range(other.w):
                    if 0 <= x0 + x < self.w:
                        self.px[(y0 + y) * self.w + x0 + x] = other.px[y * other.w + x]

    def resized(self, w, h):
        return Picture(w, h, [self.px[(y * self.h // h) * self.w + x * self.w // w]
                              for y in range(h) for x in range(w)])


def png_encode(pic):
    raw = bytearray()
    for y in range(pic.h):
        raw.append(0)
        for r, g, b, a in pic.px[y * pic.w:(y + 1) * pic.w]:
            raw += bytes((r, g, b, a))

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xFFFFFFFF)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', pic.w, pic.h, 8, 6, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(bytes(raw), 9)) + chunk(b'IEND', b''))


def png_decode(data):
    """8-bit (or 1/2/4-bit palette and grey) non-interlaced PNG -> Picture."""
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError('not a PNG')
    o = 8
    idat = bytearray()
    palette, trns = [], b''
    while o < len(data):
        n = struct.unpack_from('>I', data, o)[0]
        kind = data[o + 4:o + 8]
        body = data[o + 8:o + 8 + n]
        if kind == b'IHDR':
            w, h, depth, ctype, _, _, interlace = struct.unpack('>IIBBBBB', body)
        elif kind == b'PLTE':
            palette = [tuple(body[i:i + 3]) for i in range(0, len(body), 3)]
        elif kind == b'tRNS':
            trns = body
        elif kind == b'IDAT':
            idat += body
        o += 12 + n
    if interlace:
        raise ValueError('interlaced PNGs are not read; save it without interlacing')
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    if depth == 16:
        raise ValueError('16-bit PNGs are not read; save it as 8-bit')
    bpp = max(1, channels * depth // 8)
    stride = (w * channels * depth + 7) // 8
    raw = zlib.decompress(bytes(idat))
    rows, prev = [], bytearray(stride)
    p = 0
    for y in range(h):
        f = raw[p]
        line = bytearray(raw[p + 1:p + 1 + stride])
        p += 1 + stride
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + b) & 255
            elif f == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(line)
        prev = line
    px = []
    for line in rows:
        if depth < 8:
            vals = []
            for byte in line:
                for k in range(8 // depth):
                    vals.append((byte >> (8 - depth * (k + 1))) & ((1 << depth) - 1))
            vals = vals[:w]
        for x in range(w):
            if ctype == 6:
                px.append(tuple(line[x * 4:x * 4 + 4]))
            elif ctype == 2:
                px.append(tuple(line[x * 3:x * 3 + 3]) + (255,))
            elif ctype == 4:
                g, a = line[x * 2], line[x * 2 + 1]
                px.append((g, g, g, a))
            elif ctype == 0:
                g = line[x] if depth == 8 else vals[x] * 255 // ((1 << depth) - 1)
                px.append((g, g, g, 255))
            else:
                k = line[x] if depth == 8 else vals[x]
                r, g, b = palette[k]
                px.append((r, g, b, trns[k] if k < len(trns) else 255))
    return Picture(w, h, px)


def reduce_colours(colours, count):
    """A palette of at most `count` colours for `colours` ((r, g, b) with
    repeats): the colours themselves when there are few enough, otherwise
    median cut - the box with the widest channel split at its median, the
    biggest boxes first - then each box's average."""
    distinct = {}
    for c in colours:
        distinct[c] = distinct.get(c, 0) + 1
    if len(distinct) <= count:
        return list(distinct)
    boxes = [list(distinct.items())]
    while len(boxes) < count:
        best, axis, span = None, 0, -1
        for i, box in enumerate(boxes):
            if len(box) < 2:
                continue
            for a in range(3):
                vals = [c[a] for c, n in box]
                s = max(vals) - min(vals)
                if s > span:
                    best, axis, span = i, a, s
        if best is None:
            break
        box = sorted(boxes.pop(best), key=lambda cn: cn[0][axis])
        total = sum(n for c, n in box)
        acc, cut = 0, 1
        for k, (c, n) in enumerate(box):
            acc += n
            if acc * 2 >= total:
                cut = max(1, min(len(box) - 1, k + 1))
                break
        boxes += [box[:cut], box[cut:]]
    pal = []
    for box in boxes:
        total = sum(n for c, n in box)
        pal.append(tuple((sum(c[a] * n for c, n in box) + total // 2) // total for a in range(3)))
    return pal


def nearest(pal):
    """-> a function giving the index of the palette colour nearest an (r, g, b)."""
    cache = {}

    def find(c):
        k = cache.get(c)
        if k is None:
            k = min(range(len(pal)), key=lambda i: (pal[i][0] - c[0]) ** 2 * 3 + (pal[i][1] - c[1]) ** 2 * 4
                    + (pal[i][2] - c[2]) ** 2 * 2)
            cache[c] = k
        return k
    return find
