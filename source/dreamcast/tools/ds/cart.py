"""Read files out of the Deadly Silence cartridge image (.nds).

    cart.py ROM list
    cart.py ROM packs PACK                 (the entries of a data/cpac_*.bin)

A cartridge's files are a NitroFS: a name table (FNT) and an allocation table
(FAT) whose offsets are in the header at 0x40. Deadly Silence keeps almost
everything in a few data/cpac_*.bin packs. A pack starts with a u32 header
size and offsets; each block in it is a "BKEY" tag and a "BDAT" table of
(offset, size) pairs - bit 31 of the size marks an entry compressed with the
BIOS's LZ77 (type 0x10) - and its data follows the table. Entries of size 0
are empty.
"""
import struct
import sys


class Cart:
    def __init__(self, path):
        self.rom = open(path, 'rb').read()
        fnt, fnt_len, fat, fat_len = struct.unpack_from('<4I', self.rom, 0x40)
        self.files = {}
        self._walk(fnt, fat, 0xF000, '')

    def _walk(self, fnt, fat, dir_id, path):
        rom = self.rom
        off, first, _ = struct.unpack_from('<IHH', rom, fnt + (dir_id & 0xFFF) * 8)
        at = fnt + off
        fid = first
        while rom[at]:
            t = rom[at]
            at += 1
            name = rom[at:at + (t & 0x7F)].decode('latin-1')
            at += t & 0x7F
            if t & 0x80:
                sub = struct.unpack_from('<H', rom, at)[0]
                at += 2
                self._walk(fnt, fat, sub, path + name + '/')
            else:
                start, end = struct.unpack_from('<2I', rom, fat + fid * 8)
                self.files[path + name] = (start, end - start)
                fid += 1

    def file(self, name):
        start, size = self.files[name]
        return self.rom[start:start + size]


def lz77(data):
    """The DS BIOS's LZ77 (type 0x10)."""
    if data[0] != 0x10:
        raise ValueError('not LZ77 type 0x10')
    size = struct.unpack_from('<I', data, 0)[0] >> 8
    out = bytearray()
    at = 4
    while len(out) < size:
        flags = data[at]
        at += 1
        for bit in range(8):
            if len(out) >= size:
                break
            if flags & (0x80 >> bit):
                a, b = data[at], data[at + 1]
                at += 2
                back = ((a & 15) << 8 | b) + 1
                for _ in range((a >> 4) + 3):
                    out.append(out[-back])
            else:
                out.append(data[at])
                at += 1
    return bytes(out)


class Pack:
    """A data/cpac_*.bin: blocks of entries, read (and decompressed) on demand."""

    def __init__(self, data):
        self.data = data
        header = struct.unpack_from('<I', data, 0)[0]
        words = struct.unpack_from('<%dI' % (header // 4), data, 0)
        starts = [header] + [w for w in words[1:]
                             if w + 12 <= len(data) and data[w + 8:w + 12] in (b'YEKB', b'YEKP')]
        self.blocks = []
        for start in starts:
            table = start + 16                      # "BKEY" at +8, "BDAT" at +16
            assert data[table:table + 4] in (b'TADB', b'TADP'), hex(table)
            length = struct.unpack_from('<I', data, table + 4)[0]
            base = start + length
            entries = []
            for at in range(table + 8, base - 7, 8):       # the table ends where the data starts
                offset, size = struct.unpack_from('<2I', data, at)
                entries.append((base + offset, size & 0x7FFFFFFF, size >> 31))
            self.blocks.append(entries)

    def entry(self, block, index):
        start, size, packed = self.blocks[block][index]
        raw = self.data[start:start + size]
        return lz77(raw) if packed and size else raw


def main():
    cart = Cart(sys.argv[1])
    if sys.argv[2] == 'list':
        for name, (start, size) in sorted(cart.files.items(), key=lambda kv: kv[1][0]):
            print('%10d  %s' % (size, name))
    elif sys.argv[2] == 'packs':
        pack = Pack(cart.file(sys.argv[3]))
        for b, entries in enumerate(pack.blocks):
            for i, (start, size, packed) in enumerate(entries):
                if size:
                    print('block %d entry %3d  %8d bytes%s' % (b, i, size, ' LZ77' if packed else ''))


if __name__ == '__main__':
    main()
