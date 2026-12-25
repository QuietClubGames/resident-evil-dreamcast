"""Read files out of a disc image: a raw .bin track or a DiscJuggler .cdi.

    disc.py IMAGE list
    disc.py IMAGE extract OUT_DIR PATTERN [PATTERN...]   (case-insensitive substrings of the path)
    disc.py IMAGE head PATH [BYTES]

The data track is found by its volume descriptors; sector size and the
session's starting block are worked out from the image itself.
"""
import mmap
import os
import struct
import sys


class Disc:
    def __init__(self, path):
        self.handle = open(path, "rb")
        self.map = mmap.mmap(self.handle.fileno(), 0, access=mmap.ACCESS_READ)
        # The last primary volume descriptor in the image is the data session's.
        pvd = self.map.rfind(b"\x01CD001\x01")
        if pvd < 0:
            raise SystemExit("no ISO9660 volume descriptor found")
        nxt = self.map.find(b"CD001\x01", pvd + 8)
        self.sector = nxt - (pvd + 1)
        if self.sector not in (2048, 2336, 2352):
            raise SystemExit(f"unexpected sector size {self.sector}")
        self.pvd = pvd
        root = self.map[pvd + 156:pvd + 190]
        self.root_lba, self.root_size = struct.unpack_from("<I4xI", root, 2)
        # Find the root directory physically, to learn the session's first block.
        self.first = None
        for index in range(17, 4000):
            at = pvd + (index - 16) * self.sector
            record = self.map[at:at + 34]
            if len(record) == 34 and record[0] == 34 and record[32] == 1 and record[33] == 0 \
               and struct.unpack_from("<I", record, 2)[0] == self.root_lba:
                self.first = self.root_lba - index
                break
        if self.first is None:
            raise SystemExit("could not locate the root directory")

    def read(self, lba, size):
        out = bytearray()
        while size > 0:
            at = self.pvd + (lba - self.first - 16) * self.sector
            take = min(2048, size)
            out += self.map[at:at + take]
            size -= take
            lba += 1
        return bytes(out)

    def walk(self, lba=None, size=None, prefix=""):
        if lba is None:
            lba, size = self.root_lba, self.root_size
        data = self.read(lba, size)
        at = 0
        while at < len(data):
            length = data[at]
            if length == 0:
                at = (at // 2048 + 1) * 2048
                continue
            extent, extent_size = struct.unpack_from("<I4xI", data, at + 2)
            flags = data[at + 25]
            name = data[at + 33:at + 33 + data[at + 32]]
            at += length
            if name in (b"\x00", b"\x01"):
                continue
            text = name.decode("latin-1").split(";")[0]
            if flags & 2:
                yield from self.walk(extent, extent_size, prefix + text + "/")
            else:
                yield prefix + text, extent, extent_size

    def file(self, path):
        for name, lba, size in self.walk():
            if name.lower() == path.lower():
                return self.read(lba, size)
        raise KeyError(path)


def main():
    image = Disc(sys.argv[1])
    command = sys.argv[2]
    if command == "list":
        print(f"# sector {image.sector}, session starts at block {image.first}")
        for path, lba, size in image.walk():
            print(f"{size:10d} {lba:7d} {path}")
    elif command == "extract":
        out = sys.argv[3]
        patterns = [p.lower() for p in sys.argv[4:]]
        for path, lba, size in image.walk():
            if any(p in path.lower() for p in patterns):
                target = os.path.join(out, path.replace("/", os.sep))
                os.makedirs(os.path.dirname(target) or out, exist_ok=True)
                open(target, "wb").write(image.read(lba, size))
                print("extracted", path, size)
    elif command == "head":
        for path, lba, size in image.walk():
            if path.lower() == sys.argv[3].lower():
                data = image.read(lba, min(size, int(sys.argv[4]) if len(sys.argv) > 4 else 256))
                for i in range(0, len(data), 16):
                    row = data[i:i + 16]
                    print(f"{i:06x}  {row.hex(' '):<47}  {''.join(chr(c) if 32 <= c < 127 else '.' for c in row)}")


if __name__ == '__main__':
    main()
