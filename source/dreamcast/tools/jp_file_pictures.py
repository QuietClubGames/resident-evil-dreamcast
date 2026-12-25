#!/usr/bin/env python3
"""Copy the file pictures onto the Dreamcast disc.

    jp_file_pictures.py DISC_IMAGE OUT_DIR

DISC_IMAGE is the owner's Japanese PlayStation Bio Hazard, or the Saturn
Resident Evil's first track (raw 2352-byte sectors or plain 2048-byte ones):
both carry FILEI01..FILEI17.TIM, one picture for each document in the file
book (256x120, 8-bit), byte for byte the same (checked 2026-10-16). The
Japanese release draws them behind the page being read; no English release
does. They are written to OUT_DIR as given (dreamcast/overrides/USA/Item_m2),
where the English file reader finds them (MainMenu.cpp, "File pictures").
The whole disc is searched, so the folder they sit in does not matter.

The pictures are Capcom's; they stay with the owner's files and are not
committed.
"""
import os
import struct
import sys


class Disc:
    """An ISO 9660 image: raw (2352, mode 1 or mode 2) or plain 2048-byte sectors."""
    def __init__(self, path):
        self.f = open(path, 'rb')
        head = self.f.read(16)
        self.raw = head[:12] == b'\x00' + b'\xff' * 10 + b'\x00'

    def sector(self, n):
        if not self.raw:
            self.f.seek(n * 2048)
            return self.f.read(2048)
        self.f.seek(n * 2352)
        d = self.f.read(2352)
        return d[24:24 + 2048] if d[15] == 2 else d[16:16 + 2048]

    def read(self, extent, length):
        out = bytearray()
        for i in range((length + 2047) // 2048):
            out += self.sector(extent + i)
        return bytes(out[:length])

    def files(self):
        pvd = self.sector(16)
        if pvd[1:6] != b'CD001':
            raise SystemExit('not a CD image this tool can read')
        found = {}

        def walk(extent, length, depth):
            data = self.read(extent, length)
            at = 0
            while at < len(data):
                size = data[at]
                if size == 0:                       # the rest of this sector is padding
                    at = (at // 2048 + 1) * 2048
                    continue
                ext, ln, flags, nl = struct.unpack_from('<I', data, at + 2)[0], struct.unpack_from('<I', data, at + 10)[0], data[at + 25], data[at + 32]
                name = data[at + 33:at + 33 + nl]
                if name not in (b'\x00', b'\x01'):
                    plain = name.decode('ascii', 'replace').split(';')[0].upper()
                    if flags & 2:
                        if depth < 8:
                            walk(ext, ln, depth + 1)
                    else:
                        found[plain] = (ext, ln)
                at += size

        walk(struct.unpack_from('<I', pvd, 156 + 2)[0], struct.unpack_from('<I', pvd, 156 + 10)[0], 0)
        return found


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    image, out = sys.argv[1], sys.argv[2]
    disc = Disc(image)
    pictures = {n: disc.read(*at) for n, at in disc.files().items() if n.startswith('FILEI') and n.endswith('.TIM')}
    if not pictures:
        raise SystemExit('no file pictures (FILEI*.TIM) on ' + image)
    os.makedirs(out, exist_ok=True)
    for name, data in sorted(pictures.items()):
        open(os.path.join(out, name), 'wb').write(data)
    print('%d pictures to %s' % (len(pictures), out))


if __name__ == '__main__':
    main()
