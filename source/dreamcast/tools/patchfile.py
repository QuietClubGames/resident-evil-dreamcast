#!/usr/bin/env python3
"""Ship the owner's own part of a file that also holds a game's data.

    patchfile.py make TARGET PATCH BASE [BASE ...]
    patchfile.py apply PATCH OUT BASE [BASE ...]

An RE1 model the owner made in Blender (a costume, the lab's female zombie)
carries the game's own skeleton and moves inside it; those bytes are Capcom's
and cannot ship. `make` writes PATCH: TARGET as runs of bytes copied from the
BASE files (the player's own game files) and runs of the owner's own bytes.
`apply` puts TARGET back together from PATCH and the same BASE files, and
checks the result against the MD5 of TARGET kept in PATCH - a wrong or
different base file stops with a message instead of making a broken model.

PATCH layout (little-endian): b'RE1PATCH', u32 version 1, 16-byte MD5 of
TARGET, u32 TARGET size, u32 base count, per base its size and MD5 (16 bytes),
then operations: u8 0 = own bytes (u32 length, bytes), u8 1 = copy (u8 base,
u32 offset, u32 length); u8 255 ends.

The Disc Builder (installer/recipe.py) runs `apply`; the patches are made on
the owner's computer by installer/make_bundle.py.
"""
import hashlib
import struct
import sys

SEED = 32           # a copied run is at least this long


def index(data):
    """Every 4-aligned SEED-byte block of a base -> its offsets."""
    found = {}
    for at in range(0, len(data) - SEED + 1, 4):
        found.setdefault(data[at:at + SEED], []).append(at)
    return found


def make(target, bases):
    indexes = [index(b) for b in bases]
    ops = []
    own = bytearray()
    at = 0
    while at < len(target):
        best = None
        block = target[at:at + SEED]
        if len(block) == SEED:
            for n, (base, idx) in enumerate(zip(bases, indexes)):
                for start in idx.get(block, ())[:64]:
                    length = SEED
                    while at + length < len(target) and start + length < len(base) and target[at + length] == base[start + length]:
                        length += 1
                    if best is None or length > best[2]:
                        best = (n, start, length)
        if best is None:
            # no aligned match here: try the bases at any alignment for this spot
            own.append(target[at])
            at += 1
            continue
        if own:
            ops.append((0, bytes(own)))
            own = bytearray()
        ops.append((1,) + best)
        at += best[2]
    if own:
        ops.append((0, bytes(own)))
    out = bytearray(b'RE1PATCH' + struct.pack('<I', 1) + hashlib.md5(target).digest())
    out += struct.pack('<II', len(target), len(bases))
    for b in bases:
        out += struct.pack('<I', len(b)) + hashlib.md5(b).digest()
    for op in ops:
        if op[0] == 0:
            out += struct.pack('<BI', 0, len(op[1])) + op[1]
        else:
            out += struct.pack('<BBII', 1, op[1], op[2], op[3])
    out += b'\xff'
    return bytes(out), sum(len(op[1]) for op in ops if op[0] == 0)


def apply(patch, bases):
    if patch[:8] != b'RE1PATCH' or struct.unpack_from('<I', patch, 8)[0] != 1:
        raise SystemExit('not a patch this tool reads')
    md5 = patch[12:28]
    size, count = struct.unpack_from('<II', patch, 28)
    at = 36
    if count != len(bases):
        raise SystemExit('this patch needs %d base files, %d given' % (count, len(bases)))
    for n in range(count):
        want_size = struct.unpack_from('<I', patch, at)[0]
        want_md5 = patch[at + 4:at + 20]
        at += 20
        if len(bases[n]) != want_size or hashlib.md5(bases[n]).digest() != want_md5:
            raise SystemExit('base file %d is not the version this patch was made from' % (n + 1))
    out = bytearray()
    while True:
        kind = patch[at]
        if kind == 255:
            break
        if kind == 0:
            length = struct.unpack_from('<I', patch, at + 1)[0]
            out += patch[at + 5:at + 5 + length]
            at += 5 + length
        else:
            n, start, length = struct.unpack_from('<BII', patch, at + 1)
            out += bases[n][start:start + length]
            at += 10
    if len(out) != size or hashlib.md5(out).digest() != md5:
        raise SystemExit('the rebuilt file is not right (size or MD5 differs)')
    return bytes(out)


def main():
    if len(sys.argv) < 5 or sys.argv[1] not in ('make', 'apply'):
        raise SystemExit(__doc__)
    bases = [open(p, 'rb').read() for p in sys.argv[4:]]
    if sys.argv[1] == 'make':
        patch, own = make(open(sys.argv[2], 'rb').read(), bases)
        open(sys.argv[3], 'wb').write(patch)
        print('%s: %d own bytes, patch %d bytes' % (sys.argv[3], own, len(patch)))
    else:
        open(sys.argv[3], 'wb').write(apply(open(sys.argv[2], 'rb').read(), bases))
        print('rebuilt', sys.argv[3])


if __name__ == '__main__':
    main()
