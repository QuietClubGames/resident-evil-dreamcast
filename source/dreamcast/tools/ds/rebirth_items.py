"""REBIRTH MODE's knife-fight rewards: the PC game's own models of the items
a won door fight can leave (Deadly Silence 0x2088be4: a Green Herb, or
handgun clips, shotgun shells or magnum rounds), taken out of rooms that
place them, so the reward shows in any room.

    rebirth_items.py GAME_USA_DIR OVERRIDES_USA

The PC keeps an item's model only in the rooms that place it: each RDT's
item_models (header +0x54, item_count {TMD, TIM} pairs) is what that room's
item_model_set commands (0x18: +10 the item, +0xc the model slot, +0xd 0xff
no parent) draw. This finds a room placing each item and copies its pair.

Writes OVERRIDES_USA/REBIRTH/RBITEMS.BIN: "RBIT", u32 count, then per item
u32 item id, u32 TMD offset, u32 TMD size, u32 TIM offset, u32 TIM size;
then the files.
"""
import glob
import os
import struct
import sys

ITEMS = [(0x44, 'green herb'), (0x0B, 'clip'), (0x0C, 'shells'), (0x0E, 'magnum rounds')]


def tmd_size(b, at):
    """A TMD's length from its object table: the furthest array end."""
    count = struct.unpack_from('<I', b, at + 8)[0]
    base = at + 12
    end = base + count * 28
    for i in range(count):
        vt, nv, nt, nn, pt, npr, _ = struct.unpack_from('<7I', b, base + i * 28)
        end = max(end, base + vt + nv * 8, base + nt + nn * 8)
        o = base + pt
        for _ in range(npr):
            ilen = b[o + 1]
            o += 4 + ilen * 4
        end = max(end, o)
    return end - at


def tim_size(b, at):
    flags = struct.unpack_from('<I', b, at + 4)[0]
    o = at + 8
    if flags & 8:
        o += struct.unpack_from('<I', b, o)[0]
    o += struct.unpack_from('<I', b, o)[0]
    return o - at


def find(game, item):
    for f in sorted(glob.glob(os.path.join(game, 'STAGE*', 'ROOM*.RDT'))):
        b = open(f, 'rb').read()
        count = b[3]
        if count == 0:
            continue
        table = struct.unpack_from('<I', b, 0x54)[0]
        for p in range(0x60, len(b) - 0x1a):
            if b[p] != 0x18 or b[p + 10] != item or b[p + 0xd] != 0xff or b[p + 0xc] >= count:
                continue
            tmd, tim = struct.unpack_from('<2I', b, table + b[p + 0xc] * 8)
            if tmd == 0 or tim == 0 or tmd >= len(b) or tim >= len(b):
                continue
            if struct.unpack_from('<I', b, tim)[0] != 0x10:
                continue
            try:
                return f, b[tmd:tmd + tmd_size(b, tmd)], b[tim:tim + tim_size(b, tim)]
            except struct.error:
                continue
    return None


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    game, out = sys.argv[1:]
    found = []
    for item, name in ITEMS:
        hit = find(game, item)
        if hit is None:
            print('%s: no room places it' % name)
            continue
        room, tmd, tim = hit
        print('%s from %s: model %d bytes, texture %d bytes' % (name, os.path.basename(room), len(tmd), len(tim)))
        found.append((item, tmd, tim))
    head = struct.pack('<4sI', b'RBIT', len(found))
    at = len(head) + len(found) * 20
    table, body = bytearray(), bytearray()
    for item, tmd, tim in found:
        body += b'\0' * (-(at + len(body)) % 4)
        t = at + len(body)
        body += tmd
        body += b'\0' * (-(at + len(body)) % 4)
        x = at + len(body)
        body += tim
        table += struct.pack('<5I', item, t, len(tmd), x, len(tim))
    os.makedirs(os.path.join(out, 'REBIRTH'), exist_ok=True)
    open(os.path.join(out, 'REBIRTH', 'RBITEMS.BIN'), 'wb').write(head + bytes(table) + bytes(body))


if __name__ == '__main__':
    main()
