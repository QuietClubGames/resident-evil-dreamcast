"""Decode PlayStation MDEC bitstream frames ("BS" version 2 and 3).

The Director's Cut keeps each room's backgrounds in ROOMxxx.BSS: one frame per
camera, 32 KB apart, each a BS frame - the MPEG-1-like stream the
PlayStation's MDEC decompresses - of 320x240.

    decode(frame_bytes, width, height) -> [(r, g, b)] * width * height

A frame: a 4-word header (MDEC code count, 0x3800, quantiser scale,
version), then a bitstream read 16 bits at a time, little-endian, most
significant bit first. 16x16 macroblocks run down the columns, each six 8x8
blocks: Cr, Cb, then the four Y blocks (top left, top right, bottom left,
bottom right). A block is its DC coefficient - version 2: 10 signed bits;
version 3: a size VLC and a difference from the previous block of the same
component, as MPEG-1 - then run/level pairs from MPEG-1's AC table (an
escape is 6 bits of run and 10 of level), ended by "10". Levels are
dequantised as the MDEC does, (level * scale * matrix + 4) / 8, the DC by
the matrix's 2, and turned back into pixels by the inverse DCT and the
MDEC's YCbCr conversion.
"""
import math
import struct

# The MDEC's default quantisation matrix, in natural (row) order.
QUANT = [
    2, 16, 19, 22, 26, 27, 29, 34,
    16, 16, 22, 24, 27, 29, 34, 37,
    19, 22, 26, 27, 29, 34, 34, 38,
    22, 22, 26, 27, 29, 34, 37, 40,
    22, 26, 27, 29, 32, 35, 40, 48,
    26, 27, 29, 32, 35, 40, 48, 58,
    26, 27, 29, 34, 38, 46, 56, 69,
    27, 29, 35, 38, 46, 56, 69, 83,
]
ZIGZAG = [
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
]

# MPEG-1 table B.14 (the coefficients after the first): code -> (run, level),
# the sign bit following. "10" ends a block, "000001" escapes.
AC_CODES = {
    '11': (0, 1), '011': (1, 1), '0100': (0, 2), '0101': (2, 1), '00101': (0, 3),
    '00111': (3, 1), '00110': (4, 1), '000110': (1, 2), '000111': (5, 1), '000101': (6, 1),
    '000100': (7, 1), '0000110': (0, 4), '0000100': (2, 2), '0000111': (8, 1), '0000101': (9, 1),
    '00100110': (0, 5), '00100001': (0, 6), '00100101': (1, 3), '00100100': (3, 2),
    '00100111': (10, 1), '00100011': (11, 1), '00100010': (12, 1), '00100000': (13, 1),
    '0000001010': (0, 7), '0000001100': (1, 4), '0000001011': (2, 3), '0000001111': (4, 2),
    '0000001001': (5, 2), '0000001110': (14, 1), '0000001101': (15, 1), '0000001000': (16, 1),
    '000000011101': (0, 8), '000000011000': (0, 9), '000000010011': (0, 10), '000000010000': (0, 11),
    '000000011011': (1, 5), '000000010100': (2, 4), '000000011100': (3, 3), '000000010010': (4, 3),
    '000000011110': (6, 2), '000000010101': (7, 2), '000000010001': (8, 2), '000000011111': (17, 1),
    '000000011010': (18, 1), '000000011001': (19, 1), '000000010111': (20, 1), '000000010110': (21, 1),
    '0000000011010': (0, 12), '0000000011001': (0, 13), '0000000011000': (0, 14), '0000000010111': (0, 15),
    '0000000010110': (1, 6), '0000000010101': (1, 7), '0000000010100': (2, 5), '0000000010011': (3, 4),
    '0000000010010': (5, 3), '0000000010001': (9, 2), '0000000010000': (10, 2), '0000000011111': (22, 1),
    '0000000011110': (23, 1), '0000000011101': (24, 1), '0000000011100': (25, 1), '0000000011011': (26, 1),
    '00000000011111': (0, 16), '00000000011110': (0, 17), '00000000011101': (0, 18), '00000000011100': (0, 19),
    '00000000011011': (0, 20), '00000000011010': (0, 21), '00000000011001': (0, 22), '00000000011000': (0, 23),
    '00000000010111': (0, 24), '00000000010110': (0, 25), '00000000010101': (0, 26), '00000000010100': (0, 27),
    '00000000010011': (0, 28), '00000000010010': (0, 29), '00000000010001': (0, 30), '00000000010000': (0, 31),
    '000000000011000': (0, 32), '000000000010111': (0, 33), '000000000010110': (0, 34), '000000000010101': (0, 35),
    '000000000010100': (0, 36), '000000000010011': (0, 37), '000000000010010': (0, 38), '000000000010001': (0, 39),
    '000000000010000': (0, 40), '000000000011111': (1, 8), '000000000011110': (1, 9), '000000000011101': (1, 10),
    '000000000011100': (1, 11), '000000000011011': (1, 12), '000000000011010': (1, 13), '000000000011001': (1, 14),
    '0000000000010011': (1, 15), '0000000000010010': (1, 16), '0000000000010001': (1, 17), '0000000000010000': (1, 18),
    '0000000000010100': (6, 3), '0000000000011010': (11, 2), '0000000000011001': (12, 2), '0000000000011000': (13, 2),
    '0000000000010111': (14, 2), '0000000000010110': (15, 2), '0000000000010101': (16, 2), '0000000000011111': (27, 1),
    '0000000000011110': (28, 1), '0000000000011101': (29, 1), '0000000000011100': (30, 1), '0000000000011011': (31, 1),
}
# Version 3's DC sizes: MPEG-1's luminance and chrominance tables.
DC_LUMA = {'100': 0, '00': 1, '01': 2, '101': 3, '110': 4, '1110': 5, '11110': 6,
           '111110': 7, '1111110': 8}
DC_CHROMA = {'00': 0, '01': 1, '10': 2, '110': 3, '1110': 4, '11110': 5, '111110': 6,
             '1111110': 7, '11111110': 8}

# The inverse DCT as a matrix: C[x][u] = c(u)/2 cos((2x+1)u pi/16).
IDCT = [[(math.sqrt(0.5) if u == 0 else 1.0) / 2.0 * math.cos((2 * x + 1) * u * math.pi / 16)
         for u in range(8)] for x in range(8)]


class Bits:
    def __init__(self, data, at):
        self.words = struct.unpack_from('<%dH' % ((len(data) - at) // 2), data, at)
        self.word = 0
        self.bit = 0

    def read(self, n):
        v = 0
        for _ in range(n):
            w = self.words[self.word]
            v = (v << 1) | ((w >> (15 - self.bit)) & 1)
            self.bit += 1
            if self.bit == 16:
                self.bit = 0
                self.word += 1
        return v

    def vlc(self, table, longest):
        code = ''
        while len(code) < longest:
            code += '1' if self.read(1) else '0'
            if code in table:
                return table[code], code
        raise ValueError('bad VLC %s at word %d' % (code, self.word))


def signed(v, bits):
    return v - (1 << bits) if v & (1 << (bits - 1)) else v


def dc_difference(bits, size):
    if size == 0:
        return 0
    v = bits.read(size)
    return v if v & (1 << (size - 1)) else v - (1 << size) + 1


def block(bits, version, scale, predictor, component):
    coef = [0] * 64
    if version == 2:
        dc = signed(bits.read(10), 10)
    else:
        table = DC_LUMA if component == 'y' else DC_CHROMA
        size, _ = bits.vlc(table, 8)
        predictor[component] += dc_difference(bits, size)
        dc = predictor[component]
        # Version 3 stores the DC in units of 4 of the MDEC's.
        dc *= 4
    coef[0] = dc * QUANT[0]
    k = 0
    while True:
        rl, code = bits.vlc(dict(AC_CODES, **{'10': 'eob', '000001': 'esc'}), 16)
        if rl == 'eob':
            break
        if rl == 'esc':
            run = bits.read(6)
            level = signed(bits.read(10), 10)
        else:
            run, level = rl
            if bits.read(1):
                level = -level
        k += run + 1
        if k > 63:
            raise ValueError('coefficient past the block')
        n = ZIGZAG[k]
        coef[n] = (level * scale * QUANT[n] + (4 if level > 0 else -4)) // 8 if level > 0 else \
            -((-level * scale * QUANT[n] + 4) // 8)
    # 2D inverse DCT, rows then columns
    tmp = [0.0] * 64
    for y in range(8):
        row = coef[y * 8:y * 8 + 8]
        for x in range(8):
            tmp[y * 8 + x] = sum(IDCT[x][u] * row[u] for u in range(8))
    out = [0.0] * 64
    for x in range(8):
        for y in range(8):
            out[y * 8 + x] = sum(IDCT[y][v] * tmp[v * 8 + x] for v in range(8))
    return out


def clamp(v):
    return 0 if v < 0 else 255 if v > 255 else int(v + 0.5)


def decode(data, width=320, height=240):
    count, magic, scale, version = struct.unpack_from('<4H', data, 0)
    if magic != 0x3800 or version not in (2, 3):
        raise ValueError('not a BS frame (magic %04x version %d)' % (magic, version))
    bits = Bits(data, 8)
    predictor = {'y': 0, 'cr': 0, 'cb': 0}
    pixels = [(0, 0, 0)] * (width * height)
    for mx in range(width // 16):
        for my in range(height // 16):
            cr = block(bits, version, scale, predictor, 'cr')
            cb = block(bits, version, scale, predictor, 'cb')
            ys = [block(bits, version, scale, predictor, 'y') for _ in range(4)]
            for py in range(16):
                for px in range(16):
                    y = ys[(py // 8) * 2 + px // 8][(py % 8) * 8 + px % 8] + 128
                    c = (py // 2) * 8 + px // 2
                    r = y + 1.402 * cr[c]
                    g = y - 0.3437 * cb[c] - 0.7143 * cr[c]
                    b = y + 1.772 * cb[c]
                    pixels[(my * 16 + py) * width + mx * 16 + px] = (clamp(r), clamp(g), clamp(b))
    return pixels
