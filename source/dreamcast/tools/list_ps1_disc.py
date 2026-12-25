#!/usr/bin/env python3
"""List ISO9660 entries inside a 2352-byte/sector PS1 MODE2 disc image.

Read-only: useful for checking whether a licensed source disc contains assets
that the PC installation lacks. No extraction or format assumptions beyond the
ISO directory structure are made here.
"""

import argparse
import struct
from pathlib import Path


SECTOR = 2352
PAYLOAD = 24
BLOCK = 2048


def read_blocks(stream, extent, length):
    output = bytearray()
    for block in range((length + BLOCK - 1) // BLOCK):
        stream.seek((extent + block) * SECTOR + PAYLOAD)
        payload = stream.read(BLOCK)
        if len(payload) != BLOCK:
            raise ValueError('truncated disc image')
        output.extend(payload)
    return output[:length]


def records(data):
    offset = 0
    while offset < len(data):
        size = data[offset]
        if size == 0:
            offset = (offset // BLOCK + 1) * BLOCK
            continue
        record = data[offset:offset + size]
        if len(record) != size or size < 34:
            raise ValueError('invalid ISO directory record')
        name = bytes(record[33:33 + record[32]]).decode('ascii', 'replace')
        if name not in ('\x00', '\x01'):
            yield (name, struct.unpack_from('<I', record, 2)[0],
                   struct.unpack_from('<I', record, 10)[0],
                   bool(record[25] & 2))
        offset += size


def list_dir(stream, extent, length, prefix='', remaining_depth=2):
    for name, child_extent, size, directory in records(
            read_blocks(stream, extent, length)):
        path = f'{prefix}/{name}'
        print(f'{"DIR " if directory else "FILE"} {size:>9} {path}')
        if directory and remaining_depth:
            list_dir(stream, child_extent, size, path, remaining_depth - 1)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('--depth', type=int, default=2)
    args = parser.parse_args()
    with args.image.open('rb') as source:
        volume = read_blocks(source, 16, BLOCK)
        if volume[:6] != b'\x01CD001':
            raise ValueError('not a MODE2 ISO9660 disc image')
        root = volume[156:190]
        list_dir(source, struct.unpack_from('<I', root, 2)[0],
                 struct.unpack_from('<I', root, 10)[0],
                 remaining_depth=args.depth)
