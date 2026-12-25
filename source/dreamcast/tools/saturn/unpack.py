"""The Saturn Resident Evil decompressor, transcribed from GAME1.PRG (0x3c..0xd2).

Description fields are one byte, read when the first bit is wanted, least
significant bit first:

    1        a literal byte
    0 0 a b  short match: length = (a << 1 | b) + 2, then one offset byte,
             taken as offset - 256 from the write position
    0 1      long match: a 16-bit little-endian word w.
             w == 0 ends the stream.
             offset = (w >> 3) - 0x2000 from the write position
             length = (w & 7) + 2, or if (w & 7) == 0 the next byte + 1
"""
import struct
import sys


def sections(b):
    """A Saturn model file: the PC-format model, then the Saturn mesh, textures and palette."""
    o = struct.unpack_from('>4I', b, 0)
    return [b[o[0]:o[1]], b[o[1]:o[2]], b[o[2]:o[3]], b[o[3]:]]


def unpack(data, start=0):
    """Returns (decoded bytes, position just past the stream)."""
    out = bytearray()
    at = start
    field = 0
    left = 0

    def bit():
        nonlocal at, field, left
        if left == 0:
            field = data[at]
            at += 1
            left = 8
        value = field & 1
        field >>= 1
        left -= 1
        return value

    while True:
        if bit():
            out.append(data[at])
            at += 1
            continue
        if bit():
            w = data[at] | (data[at + 1] << 8)
            at += 2
            if w == 0:
                break
            offset = (w >> 3) - 0x2000
            length = w & 7
            if length == 0:
                length = data[at] + 1
                at += 1
            else:
                length += 2
        else:
            length = ((bit() << 1) | bit()) + 2
            offset = data[at] - 256
            at += 1
        src = len(out) + offset
        if src < 0:
            raise ValueError('match before the start of the output at input %d' % at)
        for _ in range(length):
            out.append(out[src])
            src += 1
    return bytes(out), at
