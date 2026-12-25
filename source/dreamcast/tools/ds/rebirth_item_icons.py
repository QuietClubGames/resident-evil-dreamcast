"""REBIRTH MODE's status screen: Deadly Silence's own item pictures, taken off
the cartridge for the boxes of the DS's lower-screen inventory
(RebirthInventory.cpp draws them in place of the PC's).

    rebirth_item_icons.py ROM SOURCES OVERRIDES_USA

ROM            the Deadly Silence cartridge image (.nds)
SOURCES        dreamcast/overrides/sources/rebirth_ds (the contact sheet goes here)
OVERRIDES_USA  dreamcast/overrides/USA

Where they are, read from the DS program (arm9, Research/DS_Master_of_Knife):
- The inventory's draw, 0x20c1b68 (set up by 0x20c2844), draws each held
  item with 0x20c18b4(slot, item record, x, y) at the 8-slot layout table
  0x2125100 (4 bytes a box: x, y; x 4/52/100/148, y 38/78), and the equipped
  item's slot again at (200, 80) - the round window.
- 0x20c18b4 takes the item's row of table 0x211de34 (8 bytes an item, by the
  item's number): u16 +2 is the picture, an entry of data/cpac_2d.bin block 1
  (0x300 bytes: 24 tiles, 4 bits a texel, loaded at the slot's 24 tiles of
  OBJ bank 12, table 0x2125038), u16 +6 its colours, an entry of block 0
  (one 16-colour palette, loaded as OBJ palette slot+8). +0 and +4 are other
  things (+0 is the item's 3D examine model in data/cpac_models.bin).
- OBJ bank 12's cells are cpac_2d.bin block 3 entry 4 (0x2006598 loads block
  3 entries 1..5 for banks 9..13, 0x200653c sets them; bank 8 takes 1 too):
  one cell, a 32x32 OBJ at (-2, 0) on tiles 0-15 and a 16x32 OBJ at (30, 0)
  on tiles 16-23 (1D tile mapping, 0x2005e44 sets DISPCNT bit 4), so a
  picture is 48x32 drawn 2 texels left of the box's x.
- A block 0 entry is 4 bytes: u8 ?, u8 count of 32-byte palettes, u16 offset
  in 32-byte units from the block's data (0x206fe7c with its 4th argument 0).
The DS's item numbers are the Director's Cut's: 0x0D is the Lockpick and
0x31/0x32 the Moon Crest's two halves (both given the Moon Crest's picture
and colours in 0x211de34); the game swaps 0x0D and 0x31 as arrange.py does.
Items 0x0D, 0x0F, 0x4C and 0x4E up have no picture in the table.

Writes REBIRTH/RBICONS.BIN: "RBIC", u16 items (by the DS's number), u16
pictures, u16 palettes, s8 cell x, s8 cell y (the cell's offset from the
box's x, y: -2, 0), u8 width 48, u8 height 32, u16 0; per item u8 picture, u8
palette (0xFF 0xFF: none); each picture 768 bytes (48x32, 4 bits a texel,
the left texel in the low half of a byte, row by row; 0 is see-through);
each palette 16 u16 (the DS's colours: red bits 0-4, green 5-9, blue
10-14). And SOURCES/item_icons.png, every item's picture with its number and
the DS's name for it, to check.
"""
import os
import struct
import sys

from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cart import Cart, Pack  # noqa: E402

ARM9_BASE = 0x2000000
ITEM_TABLE = 0x211de34          # 8 bytes an item: +2 picture (block 1), +6 palette (block 0)
ITEMS = 0x4F                    # rows 0x00..0x4E (what follows 0x4E is another table)
CELL_ENTRY = 4                  # block 3 entry of OBJ bank 12
NAME_GROUP = 233                # msgdat.en group whose string n is item n's name

# the game's number where it is not the DS's (a Rebirth game is an Arrange one:
# MenuData.cpp Re1DcApplyArrangeHalves, arrange.py DC_ITEMS)
OURS = {0x31: ' = our 0D', 0x32: ' = our 32', 0x04: ' Arrange gun'}

# OBJ sizes by (attr0 shape, attr1 size)
OBJ_SIZE = {(0, 0): (8, 8), (0, 1): (16, 16), (0, 2): (32, 32), (0, 3): (64, 64),
            (1, 0): (16, 8), (1, 1): (32, 8), (1, 2): (32, 16), (1, 3): (64, 32),
            (2, 0): (8, 16), (2, 1): (8, 32), (2, 2): (16, 32), (2, 3): (32, 64)}


def arm9(cart):
    """The ARM9 program, at ARM9_BASE (the header's offset and size)."""
    off, entry, load, size = struct.unpack_from('<4I', cart.rom, 0x20)
    assert load == ARM9_BASE, hex(load)
    return cart.rom[off:off + size]


def palette_block(data, index):
    """Block 0 (PKEY/PDAT) entry: u8 ?, u8 count, u16 offset, in 32 bytes."""
    start = struct.unpack_from('<I', data, 0)[0]
    assert data[start + 8:start + 12] == b'YEKP' and data[start + 16:start + 20] == b'TADP'
    key = start + struct.unpack_from('<I', data, start + 12)[0]
    dat = start + struct.unpack_from('<I', data, start + 20)[0]
    _, count, off = struct.unpack_from('<BBH', data, key + 4 * index)
    return data[dat + off * 32:dat + off * 32 + count * 32]


def cell(pack):
    """OBJ bank 12's cell 0: [(x, y, w, h, first tile)]."""
    d = pack.entry(3, CELL_ENTRY)
    at = struct.unpack_from('<H', d, 0)[0]
    n = struct.unpack_from('<H', d, at)[0]
    objs = []
    for j in range(n):
        a0, a1, a2 = struct.unpack_from('<3H', d, at + 2 + 6 * j)
        y = a0 & 0xff
        y = y - 256 if y >= 128 else y
        x = a1 & 0x1ff
        x = x - 512 if x >= 256 else x
        w, h = OBJ_SIZE[(a0 >> 14, a1 >> 14)]
        objs.append((x, y, w, h, a2 & 0x3ff))
    return objs


def picture(tiles, objs, x0, y0, w, h):
    """The 24 tiles laid out by the cell (1D mapping) as rows of 4-bit texels."""
    px = [[0] * w for _ in range(h)]
    for ox, oy, ow, oh, first in objs:
        for t in range((ow // 8) * (oh // 8)):
            tile = first + t
            tx, ty = ox - x0 + (t % (ow // 8)) * 8, oy - y0 + (t // (ow // 8)) * 8
            for y in range(8):
                for x in range(8):
                    b = tiles[tile * 32 + y * 4 + x // 2]
                    px[ty + y][tx + x] = (b >> 4) if x & 1 else (b & 15)
    return px


def packed(px):
    out = bytearray()
    for row in px:
        for x in range(0, len(row), 2):
            out.append(row[x] | (row[x + 1] << 4))
    return bytes(out)


def rgb(c):
    return ((c & 31) * 255 // 31, ((c >> 5) & 31) * 255 // 31, ((c >> 10) & 31) * 255 // 31)


def names(cart):
    m = cart.file('data/msgdat.en')
    group = struct.unpack_from('<I', m, 4 * NAME_GROUP)[0]
    out = []
    for i in range(ITEMS):
        o = struct.unpack_from('<I', m, group + 4 * i)[0]
        out.append(m[o:m.index(b'\0', o)].decode('latin-1') if i else '')
    return out


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    rom, sources, out = sys.argv[1:]
    cart = Cart(rom)
    a9 = arm9(cart)
    data = cart.file('data/cpac_2d.bin')
    pack = Pack(data)
    objs = cell(pack)
    x0 = min(o[0] for o in objs)
    y0 = min(o[1] for o in objs)
    w = max(o[0] + o[2] for o in objs) - x0
    h = max(o[1] + o[3] for o in objs) - y0
    assert (w, h) == (48, 32), (w, h, objs)

    pictures, palettes = [], []
    pic_of, pal_of = {}, {}
    table = bytearray()
    shown = []
    for item in range(ITEMS):
        _, pic, _, pal = struct.unpack_from('<4H', a9, ITEM_TABLE - ARM9_BASE + 8 * item)
        if item == 0 or pic == 0:
            table += b'\xff\xff'
            continue
        tiles = pack.entry(1, pic)
        colours = palette_block(data, pal)
        assert len(tiles) == 0x300 and len(colours) == 32, (item, len(tiles), len(colours))
        if pic not in pic_of:
            pic_of[pic] = len(pictures)
            pictures.append(packed(picture(tiles, objs, x0, y0, w, h)))
        if pal not in pal_of:
            pal_of[pal] = len(palettes)
            palettes.append(colours)
        table += bytes((pic_of[pic], pal_of[pal]))
        shown.append((item, pic, pal))

    os.makedirs(os.path.join(out, 'REBIRTH'), exist_ok=True)
    blob = (struct.pack('<4sHHHbbBBH', b'RBIC', ITEMS, len(pictures), len(palettes), x0, y0, w, h, 0)
            + bytes(table) + b''.join(pictures) + b''.join(palettes))
    open(os.path.join(out, 'REBIRTH', 'RBICONS.BIN'), 'wb').write(blob)

    # the contact sheet: each picture on the DS box's blue, twice its size
    label = names(cart)
    cols, cw, ch = 8, 48 * 2 + 12, 32 * 2 + 30
    rows = (len(shown) + cols - 1) // cols
    sheet = Image.new('RGB', (cols * cw, rows * ch), (24, 24, 24))
    draw = ImageDraw.Draw(sheet)
    for k, (item, pic, pal) in enumerate(shown):
        px = picture(pack.entry(1, pic), objs, x0, y0, w, h)
        colours = palette_block(data, pal)
        img = Image.new('RGB', (w, h), (40, 48, 140))
        p = img.load()
        for y in range(h):
            for x in range(w):
                if px[y][x]:
                    p[x, y] = rgb(struct.unpack_from('<H', colours, 2 * px[y][x])[0])
        cx, cy = (k % cols) * cw, (k // cols) * ch
        sheet.paste(img.resize((w * 2, h * 2), Image.NEAREST), (cx + 6, cy + 4))
        draw.text((cx + 6, cy + h * 2 + 6), '%02X %s' % (item, label[item][:14]), fill=(230, 230, 200))
        draw.text((cx + 6, cy + h * 2 + 17), 'pic %d pal %d%s' % (pic, pal, OURS.get(item, '')), fill=(140, 140, 140))
    sheet.save(os.path.join(sources, 'item_icons.png'))
    missing = [i for i in range(1, ITEMS) if i not in {s[0] for s in shown}]
    print('RBICONS.BIN: %d items, %d pictures, %d palettes, %d bytes; none for %s'
          % (len(shown), len(pictures), len(palettes), len(blob), ' '.join('%02X' % i for i in missing)))


if __name__ == '__main__':
    main()
