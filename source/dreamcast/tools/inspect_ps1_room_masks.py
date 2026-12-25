#!/usr/bin/env python3
"""Read-only comparison of the user's PS1 and PC mansion-hall room files."""

import argparse
import struct
from pathlib import Path

from list_ps1_disc import read_blocks, records


def find_file(stream, extent, length, wanted):
    for name, child_extent, child_length, directory in records(
            read_blocks(stream, extent, length)):
        if name == wanted:
            return read_blocks(stream, child_extent, child_length)
        if directory:
            result = find_file(stream, child_extent, child_length, wanted)
            if result is not None:
                return result
    return None


def inspect(image, pc_room, name):
    with image.open('rb') as stream:
        volume = read_blocks(stream, 16, 2048)
        root = volume[156:190]
        ps1 = find_file(stream, struct.unpack_from('<I', root, 2)[0],
                        struct.unpack_from('<I', root, 10)[0], name)
    if ps1 is None:
        raise FileNotFoundError(name)
    pc = pc_room.read_bytes()
    common = next((i for i, (left, right) in enumerate(zip(ps1, pc))
                   if left != right), min(len(ps1), len(pc)))
    tim_magic = b'\x10\x00\x00\x00\x09\x00\x00\x00'
    tim_offsets = [i for i in range(len(ps1)) if ps1.startswith(tim_magic, i)]
    pc_tim_offsets = [i for i in range(len(pc)) if pc.startswith(tim_magic, i)]
    print(name, 'PS1 bytes', len(ps1), 'PC bytes', len(pc),
          'common prefix', common)
    for label, source, offsets in (('PS1', ps1, tim_offsets),
                                   ('PC', pc, pc_tim_offsets)):
        for offset in offsets:
            clut_size, _x, _y, colors, palettes = struct.unpack_from(
                '<I4H', source, offset + 8)
            image = offset + 8 + clut_size
            image_size, _x, _y, words, height = struct.unpack_from(
                '<I4H', source, image)
            print(label, 'TIM', offset, 'palette', colors, palettes,
                  'image', words * 2, height, 'bytes', image_size)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('pc_room', type=Path)
    parser.add_argument('room_name')
    args = parser.parse_args()
    inspect(args.image, args.pc_room, args.room_name)
