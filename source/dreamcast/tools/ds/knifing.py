"""Master of Knifing's stage files, taken from Deadly Silence's cartridge.

    knifing.py ROM OUT_DATA_DIR

ROM           the Deadly Silence (USA) cartridge image (.nds)
OUT_DATA_DIR  dreamcast/overrides/USA/KNIFE

Deadly Silence draws a knife fight as a pre-rendered first-person picture
(256x192, one DS screen) with a sheet of cut-outs (pillars, furniture, wall
edges) drawn in front of the 3D enemies, like RE1's room masks. Everything
is in data/cpac_stage_mg.bin:

    block 0, entry fight+1   the cut-out sheet (BTX0, one 4x4-compressed texture)
    block 1, entry fight+1   the background (BTX0, 256x256 texture, 192 rows used)
    block 2                  the fight records: an RE1 RDT (camera at 0x68,
                             mask block at 0x94) followed by the 0x57 script of
                             spawn points and enemy entries. Entry 0 is an
                             index: fight f's records start at index[f].

Master of Knifing is fight 23: one record per stage (35..39), each on the room
of one of Rebirth's knife fights (4, 1, 6, 7, 14). See
Research/DS_Master_of_Knife/FINDINGS.md for what the records hold.

The Dreamcast draws at 320x240, so pictures and mask positions are scaled by
1.25 (the DS screen is the same 4:3 shape). Writes, for stage n = 1..5:

    STAGEn.TIM  the background, 320x240 16-bit
    CUTn.TIM    the cut-out sheet as the DS has it, 8-bit, colour 0 see-through
    CUTn.MSK    the cut-outs: u16 count, then per cut-out s16 x, y, w, h (where
                it goes, Dreamcast pixels), s16 u, v, uw, vh (the sheet's
                texels it shows) and u16 depth (the RE1 mask depth from the
                record: view z / 16)
    FIGHTn.BIN  the stage's fight record, unchanged

and the same for REBIRTH MODE's door fights (fights 0..22, table 0x212e5b4;
a fight's variant v is its record index[f] + v), for fight ff:

    RBff.TIM    its background          RCff.TIM   its cut-out sheet
    RMffv.MSK   variant v's cut-outs    RFffv.BIN  variant v's fight record

Needs Pillow.
"""
import os
import struct
import sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cart import Cart, Pack

MASTER_FIGHT = 23
ROOM_FIGHTS = [4, 1, 6, 7, 14]          # the Rebirth fight whose room each stage uses (checked by matching
                                        # each record's cut-outs against every background)
SCALE = 1.25


def dict_entries(raw, at):
    """The data units of a Nitro dictionary."""
    n = raw[at + 1]
    unit = struct.unpack_from('<H', raw, at + 4 + 8 + n * 4)[0]
    data = at + 4 + 8 + n * 4 + 4
    return [raw[data + i * unit:data + (i + 1) * unit] for i in range(n)]


def btx_texture(raw):
    """A BTX0 holding one 4x4-compressed texture -> RGBA image (only the
    rows the compressed data covers)."""
    T = struct.unpack_from('<I', raw, 0x10)[0]
    csize = struct.unpack_from('<H', raw, T + 0x1C)[0] << 3
    info = struct.unpack_from('<H', raw, T + 0x0E)[0]
    cdata, cinfo = struct.unpack_from('<2I', raw, T + 0x24)
    pinfo, pdata = struct.unpack_from('<2I', raw, T + 0x34)
    param = struct.unpack_from('<I', dict_entries(raw, T + info)[0], 0)[0]
    if (param >> 26) & 7 != 5:
        raise ValueError('not a 4x4-compressed texture')
    w = 8 << ((param >> 20) & 7)
    at = T + cdata + ((param & 0xFFFF) << 3)
    idx = T + cinfo + ((param & 0xFFFF) << 2)
    pal = T + pdata
    blocks = csize // 4
    across = w // 4
    rows = blocks // across * 4

    def c555(c):
        return ((c & 31) * 255 // 31, ((c >> 5) & 31) * 255 // 31, ((c >> 10) & 31) * 255 // 31, 255)

    img = Image.new('RGBA', (w, rows), (0, 0, 0, 0))
    px = img.load()
    for k in range(blocks):
        word = struct.unpack_from('<I', raw, at + k * 4)[0]
        inf = struct.unpack_from('<H', raw, idx + k * 2)[0]
        base = pal + (inf & 0x3FFF) * 4
        mode = inf >> 14

        def pc(i):
            return c555(struct.unpack_from('<H', raw, base + i * 2)[0])

        clear = (0, 0, 0, 0)
        if mode == 0:
            cols = [pc(0), pc(1), pc(2), clear]
        elif mode == 1:
            c0, c1 = pc(0), pc(1)
            cols = [c0, c1, tuple((c0[i] + c1[i]) // 2 for i in range(3)) + (255,), clear]
        elif mode == 2:
            cols = [pc(0), pc(1), pc(2), pc(3)]
        else:
            c0, c1 = pc(0), pc(1)
            cols = [c0, c1, tuple((c0[i] * 5 + c1[i] * 3) // 8 for i in range(3)) + (255,),
                    tuple((c0[i] * 3 + c1[i] * 5) // 8 for i in range(3)) + (255,)]
        bx, by = (k % across) * 4, (k // across) * 4
        for y in range(4):
            for x in range(4):
                px[bx + x, by + y] = cols[(word >> ((y * 4 + x) * 2)) & 3]
    return img


def rgb555(r, g, b):
    return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)


def tim16(img):
    img = img.convert('RGB')
    w, h = img.size
    pixels = b''.join(struct.pack('<H', rgb555(*img.getpixel((x, y))))
                      for y in range(h) for x in range(w))
    return (struct.pack('<II', 0x10, 0x02) +
            struct.pack('<I4H', 12 + len(pixels), 0, 0, w, h) + pixels)


def tim8(img):
    """An RGBA picture -> 8-bit TIM, colour 0 see-through (alpha < 128)."""
    w, h = img.size
    rgb = img.convert('RGB').point(lambda v: v & 0xF8)
    pal = rgb.quantize(255, kmeans=4)
    colours = (pal.getpalette() + [0] * 765)[:255 * 3]
    clut = [0] + [rgb555(*colours[i * 3:i * 3 + 3]) for i in range(255)]
    idx, a = pal.load(), img.getchannel('A').load()
    if w % 2:
        raise ValueError('8-bit TIM width must be even')
    data = bytes(idx[x, y] + 1 if a[x, y] >= 128 else 0 for y in range(h) for x in range(w))
    clut_bytes = b''.join(struct.pack('<H', c) for c in clut)
    return (struct.pack('<II', 0x10, 0x09) +
            struct.pack('<I4H', 12 + len(clut_bytes), 0, 480, 256, 1) + clut_bytes +
            struct.pack('<I4H', 12 + len(data), 0, 0, w // 2, h) + data)


def masks(record):
    """The record's mask block (RDT 0x94 by its camera at 0x68): a list of
    (x, y, u, v, w, h, depth) in DS pixels."""
    mp = struct.unpack_from('<I', record, 0x68)[0]
    if not mp:
        return []
    n_off, _ = struct.unpack_from('<HH', record, mp)
    at = mp + 4 + n_off * 8
    out = []
    for i in range(n_off):
        cnt, _, ox, oy = struct.unpack_from('<HHHH', record, mp + 4 + i * 8)
        for _ in range(cnt):
            u, v, x, y = record[at:at + 4]
            z, size = struct.unpack_from('<HH', record, at + 4)
            if size == 0:
                w, h = struct.unpack_from('<HH', record, at + 8)
                at += 12
            else:
                w = h = size
                at += 8
            out.append((ox + x, oy + y, u, v, w, h, z))
    return out


def sc(v):
    return int(round(v * SCALE))


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    pack = Pack(Cart(sys.argv[1]).file('data/cpac_stage_mg.bin'))
    out = sys.argv[2]
    os.makedirs(out, exist_ok=True)
    index = pack.entry(2, 0)
    first = index[MASTER_FIGHT]
    for n, fight in enumerate(ROOM_FIGHTS, 1):
        record = pack.entry(2, first + n - 1)
        bg = btx_texture(pack.entry(1, fight + 1)).crop((0, 0, 256, 192))
        bg = bg.convert('RGB').resize((320, 240), Image.LANCZOS)
        sheet = btx_texture(pack.entry(0, fight + 1))
        cut = masks(record)
        files = {
            'STAGE%d.TIM' % n: tim16(bg),
            'CUT%d.TIM' % n: tim8(sheet),
            'CUT%d.MSK' % n: struct.pack('<H', len(cut)) + b''.join(
                struct.pack('<8hH', sc(x), sc(y), sc(x + w) - sc(x), sc(y + h) - sc(y), u, v, w, h, z)
                for x, y, u, v, w, h, z in cut),
            'FIGHT%d.BIN' % n: record,
        }
        for name, data in files.items():
            with open(os.path.join(out, name), 'wb') as f:
                f.write(data)
        print('stage %d: room of fight %d, %d cut-outs' % (n, fight, len(cut)))
    for fight in range(MASTER_FIGHT):
        bg = btx_texture(pack.entry(1, fight + 1)).crop((0, 0, 256, 192))
        bg = bg.convert('RGB').resize((320, 240), Image.LANCZOS)
        files = {'RB%02d.TIM' % fight: tim16(bg),
                 'RC%02d.TIM' % fight: tim8(btx_texture(pack.entry(0, fight + 1)))}
        for v in range(index[fight + 1] - index[fight]):
            record = pack.entry(2, index[fight] + v)
            cut = masks(record)
            files['RM%02d%d.MSK' % (fight, v)] = struct.pack('<H', len(cut)) + b''.join(
                struct.pack('<8hH', sc(x), sc(y), sc(x + w) - sc(x), sc(y + h) - sc(y), u, v_, w, h, z)
                for x, y, u, v_, w, h, z in cut)
            # Fight 21's record carries pictures (TIMs after its cut-out
            # block, before its script) the fight code does not read: kept as
            # RTffv.BIN, and the record written as its header and script only
            # (the cut-outs are in RMffv.MSK).
            script = record.find(b'\x57\x00\x01\x00\xff')
            tim = record.find(b'\x10\x00\x00\x00', 0x94, script)
            if len(record) > 4096 and tim > 0:
                files['RT%02d%d.BIN' % (fight, v)] = record[tim:script]
                record = record[:0x94] + record[script:]
            files['RF%02d%d.BIN' % (fight, v)] = record
        for name, data in files.items():
            with open(os.path.join(out, name), 'wb') as f:
                f.write(data)
        print('Rebirth fight %d: %d variant(s)' % (fight, index[fight + 1] - index[fight]))


if __name__ == '__main__':
    main()
