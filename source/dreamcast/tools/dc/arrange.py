"""Make Arrange mode's rooms from the owner's Director's Cut disc.

    arrange.py [--dc-backgrounds] [--no-room-aliases] [--whole-rooms]
               DC_DISC_BIN GAME_USA_DIR OVERRIDES_USA_DIR

DC_DISC_BIN is the Director's Cut (USA) disc image (2352-byte sectors).
GAME_USA_DIR is the PC game's USA folder (read only), OVERRIDES_USA_DIR is
dreamcast/overrides/USA. The Director's Cut's character models the PC does
not have are copied to ARRANGE/ENEMY, renamed DCxxxx.EMD: the disc's
ENEMY/EM1016.EMD is already the Saturn's Tick, and Arrange keeps Ticks.

The Director's Cut keeps Arrange mode's rooms in STAGE8..STAGEE, one folder
per stage of the game: STAGE8 is stage 1 (the mansion's ground floor),
STAGE9 stage 2 and so on to STAGEE, stage 7 (the first floor revisited).
Only the rooms whose pictures Arrange changes are there; for the rest it
plays its normal STAGE1..7 rooms - and 170 of those are not the PC's: they
hold Arrange's other changes (items, enemies, events) behind the Arrange bit
(bank 5 selector 0x2E). Room files (ROOMxxxx.RDT) are the PC's own format,
so each is used as it is, under the name of the PC room it replaces
(ROOM8RRP.RDT -> STAGE1/ROOM1RRP.RDT), less the PlayStation sound bank at its
end (trim_rdt): the Arrange rooms, and every normal room that differs from
the PC's. The normal rooms' cameras are the PC's, so the PC's pictures serve
them. Two things the PC keeps outside an Arrange room file are made from the
disc too:

- the backgrounds, one picture per camera: ROOMLRR.BSS holds one MDEC frame
  per camera, 32 KB apart (mdec.py decodes them), written as the PC's
  STAGEn/RCnRRc.pak - a 16-bit 320x240 TIM, LZW-compressed as
  unpack_pakfile_ expects. Stages 6 and 7 have none of their own: like the
  PC's, their rooms show stages 1 and 2's pictures (load_room_bg), and the
  Director's Cut keeps those Arrange pictures in STAGE8 and STAGE9;
- the foreground masks' pictures: the PC reads them from OBJSPR/OSP0sRRc.pak
  (s the stage counted from 0, stages 6 and 7 sharing 1 and 2's, RR the room
  in decimal, c the camera), the same picture the room file carries at its
  camera's second offset, made 256x256, with every texel the PlayStation
  leaves out (colour 0x0000) at palette index 0, the one the PC leaves out.

Everything goes under ARRANGE/ in the overrides with the PC's names, and
ARRANGE/FILES.TXT lists it: in Arrange mode the game reads a file from there
in place of the game's own when the list names it (FileLoader.cpp).
ARRANGE/SOUNDS.TXT names the enemy sounds a room needs that its PC room
does not load (arrange_sounds.py).

To save disc space, three things are left out or packed (each option puts
it back as it was):

- a camera whose Arrange picture is the PC's own, only the PlayStation's
  softer copy of it, shows the PC's picture and masks, unless a room using
  that picture places its masks differently (same_picture; option
  --dc-backgrounds keeps every Director's Cut picture);
- a room file the same as another one already written is listed as an alias
  of it (--no-room-aliases writes every copy);
- a room file is kept as its differences from the PC's room of the same name
  (ROOMxxxx.RDP, make_patch), which the game rebuilds as it loads it - the
  bytes the PC's room already holds are read from there (--whole-rooms keeps
  whole room files).
"""
import shutil
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import mdec
import arrange_sounds
from list_ps1_disc import read_blocks, records, BLOCK

FRAME = 32768


def disc_files(image, wanted):
    """{name: bytes} for the disc files named in `wanted` (upper case, no ;1)."""
    out = {}
    with open(image, 'rb') as s:
        volume = read_blocks(s, 16, BLOCK)
        root = volume[156:190]

        def walk(extent, length):
            for name, child, size, directory in records(read_blocks(s, extent, length)):
                plain = name.split(';')[0].upper()
                if directory:
                    walk(child, size)
                elif plain in wanted:
                    out[plain] = bytes(read_blocks(s, child, size))
        walk(struct.unpack_from('<I', root, 2)[0], struct.unpack_from('<I', root, 10)[0])
    return out


def lzw(data):
    """Compress as unpack_pakfile_ (0x00425ab0) reads: 9-bit codes to start,
    0x100 the end, 0x101 one bit wider, 0x102 a fresh dictionary, the first
    code after a fresh one a byte; codes written most significant bit first."""
    out = bytearray()
    acc = [0, 0]                       # pending byte, bits in it

    def put(code, size):
        for i in range(size - 1, -1, -1):
            acc[0] = (acc[0] << 1) | ((code >> i) & 1)
            acc[1] += 1
            if acc[1] == 8:
                out.append(acc[0])
                acc[0] = acc[1] = 0

    size = 9
    table = {}
    next_code = 0x103
    w = b''
    first = True
    for byte in data:
        c = bytes([byte])
        if w and (w + c) in table:
            w = w + c
            continue
        if w:
            code = w[0] if len(w) == 1 else table[w]
            while code >= (1 << size):
                put(0x101, size)
                size += 1
            put(code, size)
            if not first:
                pass
            first = False
            table[w + c] = next_code
            next_code += 1
            if next_code >= 0x1FFF:
                # A fresh dictionary before the codes outgrow the reader's.
                put(0x102, size)
                size = 9
                table = {}
                next_code = 0x103
                first = True
        w = c
    if w:
        code = w[0] if len(w) == 1 else table[w]
        while code >= (1 << size):
            put(0x101, size)
            size += 1
        put(code, size)
    put(0x100, size)
    if acc[1]:
        out.append(acc[0] << (8 - acc[1]))
    return bytes(out)


def background_tim(pixels):
    """A PC room background: the header the game's own carries, then 320x240
    16-bit pixels (5:5:5, red lowest)."""
    out = bytearray(struct.pack('<2I', 0x10, 2))
    out += struct.pack('<IHHHH', 0x258, 0, 0, 320, 240)
    for r, g, b in pixels:
        out += struct.pack('<H', (r * 31 + 127) // 255 | ((g * 31 + 127) // 255) << 5 |
                           ((b * 31 + 127) // 255) << 10)
    return bytes(out)


def mask_tim(rdt, at):
    """The camera's mask picture from the room file at `at`, made 256x256 as
    the PC's are (its 8-bit pixels padded with index 0)."""
    flags = struct.unpack_from('<I', rdt, at + 4)[0]
    clen = struct.unpack_from('<I', rdt, at + 8)[0]
    clut = rdt[at + 8:at + 8 + clen]
    ilen, x, y, w, h = struct.unpack_from('<IHHHH', rdt, at + 8 + clen)
    if flags & 7 != 1:
        raise SystemExit('mask picture at %d is not 8-bit' % at)
    pixels = rdt[at + 8 + clen + 12:at + 8 + clen + 12 + w * 2 * h]
    # The PlayStation leaves out every texel whose colour is 0x0000, whatever
    # its palette index; the PC (and this port, LoadEffectTextureSheet) leaves
    # out palette index 0. Point every 0x0000 texel at index 0, and if index 0
    # holds a real colour, give that one an index nothing uses first.
    entries = list(struct.unpack_from('<%dH' % ((clen - 12) // 2), clut, 12))
    used = set(pixels)
    remap = list(range(256))
    if entries[0] != 0 and 0 in used:
        # An index nothing uses, or one holding 0x0000 (its texels are about
        # to move to index 0), else one already holding the same colour, else
        # (a full palette) the nearest colour.
        spare = next((i for i in range(1, len(entries)) if i not in used or entries[i] == 0), None)
        freed = None
        if spare is not None:
            if entries[spare] == 0:
                freed = spare           # its own texels go to index 0 below
            entries[spare] = entries[0]
        else:
            same = [i for i in range(1, len(entries)) if entries[i] == entries[0]]
            if same:
                spare = same[0]
            else:
                def rgb(c):
                    return (c & 31, (c >> 5) & 31, (c >> 10) & 31)
                spare = min((i for i in range(1, len(entries)) if entries[i] != 0),
                            key=lambda i: sum((x - y) ** 2 for x, y in zip(rgb(entries[i]), rgb(entries[0]))))
                print('note: mask at %d has a full palette; colour %04x drawn as %04x'
                      % (at, entries[0], entries[spare]))
        remap[0] = spare
    else:
        freed = None
    entries[0] = 0
    for i in range(1, len(entries)):
        if entries[i] == 0:
            remap[i] = 0
    if freed is not None:
        remap[freed] = 0
    pixels = bytes(remap[p] for p in pixels)
    clut = clut[:12] + struct.pack('<%dH' % len(entries), *entries)
    # Out to 256x256 with index 0, which is left out.
    pixels = b''.join(pixels[r * w * 2:(r + 1) * w * 2] + bytes(256 - w * 2) for r in range(h)) +         bytes(256 * (256 - h))
    return (struct.pack('<2I', 0x10, flags) + clut +
            struct.pack('<IHHHH', 12 + len(pixels), x, y, 128, 256) + pixels)


def check(packed, plain):
    """Decompress `packed` as the game does and compare."""
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools'))
    from pak_view import PakDecoder
    if PakDecoder(packed).run() != plain:
        raise SystemExit('LZW round trip failed')


def arrange_files(image, game):
    """{name: bytes} of every file in STAGE8..STAGEE, and the character
    models in ENEMY that the PC's game does not have (Forest's zombie,
    em1016/em1116, and the actors of the Director's Cut's added scenes)."""
    pc_models = {f.upper() for f in os.listdir(os.path.join(game, 'ENEMY'))}
    out = {}
    with open(image, 'rb') as s:
        volume = read_blocks(s, 16, BLOCK)
        root = volume[156:190]

        def walk(extent, length, folder):
            for name, child, size, directory in records(read_blocks(s, extent, length)):
                plain = name.split(';')[0].upper()
                if directory:
                    walk(child, size, plain)
                elif folder in ('STAGE8', 'STAGE9', 'STAGEA', 'STAGEB', 'STAGEC', 'STAGED', 'STAGEE'):
                    out[plain] = bytes(read_blocks(s, child, size))
                elif folder in ('STAGE1', 'STAGE2', 'STAGE3', 'STAGE4', 'STAGE5', 'STAGE6', 'STAGE7')                         and plain.startswith('ROOM') and plain.endswith('.RDT'):
                    out['NORMAL/' + plain] = bytes(read_blocks(s, child, size))
                elif folder == 'ENEMY' and plain.endswith('.EMD') and plain not in pc_models:
                    out['ENEMY/' + plain] = bytes(read_blocks(s, child, size))
                elif folder == 'ENEMY' and plain in ('CHAR10.EMD', 'CHAR11.EMD'):
                    out['SHEET/' + plain] = bytes(read_blocks(s, child, size))
                elif folder == 'PLAYERS' and plain in ('W0F.EMW', 'W1F.EMW'):
                    out['PLAYERS/' + plain] = bytes(read_blocks(s, child, size))
                elif (folder, plain) in (('DATA', 'ITEM_ALL.PIX'), ('ITEM_M2', 'I00V_S1.IVM'),
                                         ('ITEM_M2', 'I60V_L.IVM'), ('ITEM_M2', 'I60V_R.IVM')):
                    out[folder + '/' + plain] = bytes(read_blocks(s, child, size))
        walk(struct.unpack_from('<I', root, 2)[0], struct.unpack_from('<I', root, 10)[0], '')
    return out


STAGE_OF = {c: str(i + 1) for i, c in enumerate('89ABCDE')}    # Arrange letter -> PC stage
# Normal Director's Cut rooms Arrange takes though they never test its bit:
# the lesson room (70C: the music stops at a scripted moment, and Jill's
# scene's look-at and idle are reworked with the PC's own event commands)
# and the lab entrance (500, one file for both characters: Jill's no longer
# clears flag 1-4E).
ARRANGE_ALSO = {'ROOM70C0.RDT', 'ROOM70C1.RDT', 'ROOM5000.RDT'}


def trim_rdt(rdt):
    """The room file without the PlayStation sound bank at its end (header
    +0x8C/+0x90), which the PC never reads - room_set only uses the sound
    bank's address as the start of free memory. Unchanged if anything the
    header points at lies past it."""
    if len(rdt) < 0x94:
        return rdt
    bank = [struct.unpack_from('<I', rdt, at)[0] for at in (0x8C, 0x90)]
    bank = [b for b in bank if b]
    if not bank:
        return rdt
    cut = min(bank)
    others = [struct.unpack_from('<I', rdt, at)[0] for at in range(0x48, 0x8C, 4)]
    # Second-level pointers too: each object model's and item model's TMD
    # and TIM (header +0x50 and +0x54 tables, counts at +2 and +3) and each
    # camera's mask tables (its first two words). The Director's Cut puts some item models' TIMs
    # after the sound bank (room 2031's acid rounds): cutting there left the
    # item without a texture and the next model in the room - Barry - drawn
    # from the wrong one.
    for table_at, count in ((0x50, rdt[2]), (0x54, rdt[3])):
        table = struct.unpack_from('<I', rdt, table_at)[0]
        for i in range(count):
            if table and table + i * 8 + 8 <= len(rdt):
                others += struct.unpack_from('<2I', rdt, table + i * 8)
    for c in range(rdt[1]):
        if 0x94 + c * 0x2C + 8 <= len(rdt):
            others += struct.unpack_from('<2I', rdt, 0x94 + c * 0x2C)
    if cut >= len(rdt) or any(o >= cut for o in others):
        return rdt
    return rdt[:cut]


def tmd_primitives(rdt, at):
    """Offsets of every primitive's mode byte in the TMD at `at`, or None."""
    if not at or at + 12 > len(rdt):
        return None
    ident, _, count = struct.unpack_from('<3I', rdt, at)
    if ident != 0x41 or count > 64:
        return None
    base, out = at + 12, []
    for o in range(count):
        if base + o * 28 + 28 > len(rdt):
            return None
        prims, n = struct.unpack_from('<2I', rdt, base + o * 28 + 16)
        p = base + prims
        for _ in range(n):
            if p + 4 > len(rdt):
                return None
            out.append(p + 3)
            p += 4 + rdt[p + 1] * 4
    return out


def opaque_like_pc(rdt, pc):
    """The room objects the PC draws solid, solid here too. The Director's
    Cut marks some objects' faces semi-transparent (mode bit 2) - room 107's
    chest of drawers - where the PlayStation blends only the texels whose
    palette entry has its top bit set, almost none; the PC blends a marked
    object whole, so it showed through. Where the PC's own model in the same
    slot has no marked face, the marks are cleared."""
    if pc is None or len(rdt) < 0x94 or len(pc) < 0x94:
        return rdt, 0
    out = bytearray(rdt)
    mine = struct.unpack_from('<I', rdt, 0x50)[0]
    theirs = struct.unpack_from('<I', pc, 0x50)[0]
    cleared = 0
    for i in range(min(rdt[2], pc[2])):
        a = tmd_primitives(rdt, struct.unpack_from('<I', rdt, mine + i * 8)[0])
        b = tmd_primitives(pc, struct.unpack_from('<I', pc, theirs + i * 8)[0])
        if a is None or b is None or any(pc[m] & 2 for m in b):
            continue
        for m in a:
            if out[m] & 2:
                out[m] &= ~2 & 0xFF
                cleared += 1
    return bytes(out), cleared


# Item numbers the Director's Cut uses differently from the PC (its item
# table, SLUS_005.51): its Lockpick is item 13 (the PC's Dum-dum Rounds,
# which the Director's Cut drops), and items 49 and 50 are the two halves of
# the Moon Crest that Arrange places in rooms 20A and 210 (the attic, after
# Yawn), named MOON CREST and combined into the Moon Crest (44) - item 49
# is the PC's Lockpick. Its rooms' items are renumbered for the PC's table:
# the Lockpick to 49, the first half to 13, made a half by the game in an
# Arrange game (Re1DcApplyArrangeItems, MenuData.cpp); 50 is free on the PC.
DC_ITEMS = {0x0D: 0x31, 0x31: 0x0D}


def pc_item_numbers(rdt):
    """The room file with its placed items (item_model_set, opcode 0x18,
    byte 10) renumbered by DC_ITEMS. Returns (data, count changed)."""
    if len(rdt) < 0x94:
        return rdt, 0
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools'))
    from mine_room_scd import CMDS
    out = bytearray(rdt)
    changed = 0
    for ptr in (0x60, 0x64):
        rel = struct.unpack_from('<I', rdt, ptr)[0]
        if rel == 0 or rel >= len(rdt):
            continue
        limit = len(rdt)
        for h in range(0x08, 0x94, 4):
            q = struct.unpack_from('<I', rdt, h)[0]
            if rel < q < limit:
                limit = q
        off = rel
        while off + 2 <= limit:
            size = struct.unpack_from('<H', rdt, off)[0]
            if size == 0 or off + size > limit:
                break
            at, end = off + 2, off + size
            while at < end:
                op = rdt[at]
                if op not in CMDS or CMDS[op][1] is None:
                    break
                if op == 0x18 and at + 10 < end and rdt[at + 10] in DC_ITEMS:
                    out[at + 10] = DC_ITEMS[rdt[at + 10]]
                    changed += 1
                at += 1 + CMDS[op][1]
            off += size
    return bytes(out), changed


def mask_records(rdt, cam):
    """The bytes of camera `cam`'s mask placement table (the camera's first
    offset): a group count, 8 bytes a group, then 8 bytes a sprite, 12 for
    one with its own size - the layout DrawRoomSpr reads."""
    at = struct.unpack_from('<I', rdt, 0x94 + cam * 0x2C)[0]
    if not at or at + 4 > len(rdt):
        return b''
    groups = struct.unpack_from('<I', rdt, at)[0]
    if not 0 < groups < 64:
        return rdt[at:at + 4]
    g = at + 4
    sprites = 0
    for _ in range(groups):
        sprites += struct.unpack_from('<H', rdt, g)[0]
        g += 8
    end = g
    for _ in range(sprites):
        flags = struct.unpack_from('<H', rdt, end + 6)[0]
        end += 8 if flags & 0xF000 else 12
    return rdt[at:end]


def same_picture(mine, pc):
    """Is Arrange's background `mine` the PC's `pc` (both 320x240 16-bit
    TIMs)? The Director's Cut's pictures are the PC's at the PlayStation's
    quality, so they never match exactly: compare the average colour of each
    8x8 block, and call them the same when no more than 1 block in 200
    differs by more than 4 (of 31) in red, green or blue."""
    a = struct.unpack_from('<76800H', mine, 20)
    b = struct.unpack_from('<76800H', pc, 20)
    bad = 0
    for by in range(0, 240, 8):
        for bx in range(0, 320, 8):
            sa = [0, 0, 0]
            sb = [0, 0, 0]
            for y in range(by, by + 8, 2):
                for x in range(bx, bx + 8, 2):
                    i = y * 320 + x
                    for c, shift in enumerate((0, 5, 10)):
                        sa[c] += (a[i] >> shift) & 31
                        sb[c] += (b[i] >> shift) & 31
            if max(abs(sa[c] - sb[c]) for c in range(3)) > 4 * 16:
                bad += 1
    return bad <= 1200 // 200


ROOM_BUFFER = 832728    # g_DataBuffer, where room_set loads a room file
ARRANGE_LIST_BYTES = 32768      # FileLoader.cpp's buffer for FILES.TXT


def fnv(data):
    h = 0x811C9DC5
    for byte in data:
        h = ((h ^ byte) * 0x01000193) & 0xFFFFFFFF
    return h


def make_patch(target, base, base_name, least=64):
    """`target` as its differences from `base`: a header ('RDP1', the room
    file's size and FNV-1a hash, `base`'s size and its name below the data
    root, 32 bytes), then pieces - a word n, with its top bit set n & 0x7FFFFFFF
    bytes copied from `base` at the offset in the next word, else n bytes
    that follow (padded to a word). FileLoader.cpp's ArrangeRebuild undoes
    it. A copy is at least `least` bytes, so a room is a few hundred pieces,
    read from the PC's file in about its own order."""
    key = 16
    index = {}
    for j in range(len(base) - key + 1):
        index.setdefault(base[j:j + key], []).append(j)

    def length(i, j):
        most = min(len(target) - i, len(base) - j)
        lo, step = 0, 64
        while lo < most:
            n = min(step, most - lo)
            if target[i + lo:i + lo + n] == base[j + lo:j + lo + n]:
                lo += n
                step *= 2
            elif n == 1:
                break
            else:
                step = max(1, n // 2)
        return lo

    out = bytearray(b'RDP1' + struct.pack('<III', len(target), fnv(target), len(base)))
    out += base_name.encode().ljust(32, b'\0')[:32]
    pieces = 0
    i = 0
    literal = 0
    follow = None        # where the last copy left off in `base`

    def flush(end):
        if end > literal:
            data = target[literal:end]
            out.extend(struct.pack('<I', len(data)) + data + bytes(-len(data) % 4))

    while i + key <= len(target):
        best = 0
        at = 0
        candidates = index.get(target[i:i + key], [])
        if follow is not None:
            candidates = [follow + (i - literal)] + candidates[:16]
        for j in candidates:
            if j + key > len(base) or target[i:i + key] != base[j:j + key]:
                continue
            n = length(i, j)
            if n > best:
                best, at = n, j
        if best >= least:
            flush(i)
            out += struct.pack('<II', 0x80000000 | best, at)
            pieces += 1
            i += best
            literal = i
            follow = at + best
        else:
            i += 1
    flush(len(target))
    return bytes(out), pieces


def apply_patch(patch, base):
    """make_patch undone, as ArrangeRebuild does it."""
    size = struct.unpack_from('<I', patch, 4)[0]
    out = bytearray()
    at = 48
    while len(out) < size:
        n = struct.unpack_from('<I', patch, at)[0]
        if n & 0x80000000:
            src = struct.unpack_from('<I', patch, at + 4)[0]
            out += base[src:src + (n & 0x7FFFFFFF)]
            at += 8
        else:
            out += patch[at + 4:at + 4 + n]
            at += 4 + n + (-n % 4)
    return bytes(out)


def find_pc(game, folder, name):
    """The PC game's `folder`/`name`, whatever their case."""
    for f in os.listdir(game):
        if f.upper() == folder.upper():
            for g in os.listdir(os.path.join(game, f)):
                if g.upper() == name.upper():
                    return os.path.join(game, f, g)
    raise SystemExit('%s/%s is not in %s' % (folder, name, game))


def pc_room(game, stage, name):
    folder = os.path.join(game, 'STAGE%s' % stage)
    for f in os.listdir(folder):
        if f.upper() == name:
            return open(os.path.join(folder, f), 'rb').read()
    return None


def main():
    options = {a for a in sys.argv[1:] if a.startswith('--')}
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    if len(args) != 3 or options - {'--dc-backgrounds', '--no-room-aliases', '--whole-rooms'}:
        raise SystemExit(__doc__)
    image, game, overrides = args
    files = arrange_files(image, game)
    root = os.path.join(overrides, 'ARRANGE')
    # Everything in it is made here, and the disc takes all of it: start
    # afresh, so a file an earlier run wrote and this one does not is gone.
    if os.path.isdir(root):
        shutil.rmtree(root)
    os.makedirs(os.path.join(root, 'OBJSPR'), exist_ok=True)
    listed = []
    masks = {}          # OSP name -> picture, to check what stages 6 and 7 share
    notes = []

    def write(rel, data):
        path = os.path.join(root, *rel.upper().split('/'))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        open(path, 'wb').write(data)
        listed.append(rel.lower())

    def write_masks(name, stage, rr, rdt, cams):
        """Masks, under the name the PC reads: stages 6 and 7 use 1 and 2's."""
        mask_stage = int(stage) - 1 if int(stage) <= 5 else int(stage) - 6
        for cam in cams:
            at = struct.unpack_from('<I', rdt, 0x94 + cam * 0x2C + 4)[0]
            if not at:
                continue
            plain = mask_tim(rdt, at)
            osp = 'objspr/osp0%d%02d%d.pak' % (mask_stage, int(rr, 16), cam)
            if osp in masks:
                if masks[osp] != plain:
                    notes.append('%s: camera %d mask differs from the one %s already has' % (name, cam, osp))
                continue
            masks[osp] = plain
            packed = lzw(plain)
            check(packed, plain)
            write(osp, packed)

    # The backgrounds: the BSS's MDEC frames, one per camera, keyed by the
    # PC's stage (1..5), room and camera.
    pictures = {}
    for name in sorted(n for n in files if n.endswith('.BSS') and n[4] in STAGE_OF):
        letter, rr = name[4], name[5:7]
        stage = STAGE_OF[letter]
        bss = files[name]
        for cam in range(len(bss) // FRAME):
            frame = bss[cam * FRAME:(cam + 1) * FRAME]
            if struct.unpack_from('<H', frame, 2)[0] != 0x3800:
                break
            pictures[(int(stage), rr, cam)] = background_tim(mdec.decode(frame))
    # Those that are the PC's own pictures (same_picture) show the PC's,
    # which are sharper.
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools'))
    from pak_view import PakDecoder
    same = set()
    if '--dc-backgrounds' not in options:
        for (stage, rr, cam), plain in pictures.items():
            try:
                pc = find_pc(game, 'STAGE%d' % stage, 'RC%d%s%d.PAK' % (stage, rr, cam))
            except SystemExit:
                continue
            if same_picture(plain, PakDecoder(open(pc, 'rb').read()).run()):
                same.add((stage, rr, cam))

    def picture(stage, rr, cam):
        """The background a camera of a stage's room shows: stages 6 and 7
        show stages 1 and 2's."""
        return (int(stage) if int(stage) <= 5 else int(stage) - 5, rr, cam)

    def own_masks(rdt, pc, cam):
        """Does the room place camera `cam`'s masks differently from the PC's
        room, so that the PC's mask picture would not fit?"""
        return pc is None or cam >= pc[1] or mask_records(rdt, cam) != mask_records(pc, cam)

    rooms = sorted(n for n in files if n.startswith('ROOM') and n.endswith('.RDT') and n[4] in STAGE_OF)
    # The Director's Cut's own rooms where they are not the PC's: they carry
    # Arrange's changes behind its Arrange bit too (items, enemies, events).
    # An Arrange game plays these wherever STAGE8..E has no room of its own.
    # Their cameras are the PC's, so the PC's backgrounds and masks serve.
    arranged = {('room%s%s%s.rdt' % (STAGE_OF[n[4]], n[5:7], n[7])).lower() for n in rooms}
    normals = []
    for key in sorted(n for n in files if n.startswith('NORMAL/')):
        name = key[len('NORMAL/'):]
        rdt = files[key]
        stage = name[4]
        if name.lower() in arranged or len(rdt) < 0x94:
            continue
        pc = pc_room(game, stage, name)
        if pc is None or len(pc) < 0x94:
            continue
        bank = struct.unpack_from('<I', pc, 0x8C)[0] or len(pc)
        if rdt[:bank] == pc[:bank]:
            continue
        # Only a room that holds Arrange's changes (a test of the Arrange bit,
        # bank 5 selector 0x2E) is taken. The others differ for the Director's
        # Cut's own reasons - reworked cutscenes and models that its program
        # handles and the PC's does not (the trap room's ceiling and Barry).
        # Taken all the same: rooms whose own changes were checked against the
        # PC's command by command and need nothing its program lacks
        # (ARRANGE_ALSO).
        if b'\x04\x05\x2e' not in rdt and name not in ARRANGE_ALSO:
            continue
        normals.append((name, stage, rdt, pc))
    # A picture the PC's equals still keeps the Director's Cut's where a room
    # showing it places its masks differently: the mask pictures are cut
    # from the background, and the PC's would not fit.
    for name in rooms:
        stage, rr = STAGE_OF[name[4]], name[5:7]
        rdt = files[name]
        pc = pc_room(game, stage, 'ROOM%s%s%s.RDT' % (stage, rr, name[7]))
        for cam in range(rdt[1]):
            if picture(stage, rr, cam) in same and own_masks(rdt, pc, cam):
                same.discard(picture(stage, rr, cam))
    for name, stage, rdt, pc in normals:
        for cam in range(rdt[1]):
            if picture(stage, name[5:7], cam) in same and own_masks(rdt, pc, cam):
                same.discard(picture(stage, name[5:7], cam))

    for name in rooms:
        letter, rr, player = name[4], name[5:7], name[7]
        stage = STAGE_OF[letter]
        rdt = files[name]
        pc = pc_room(game, stage, 'ROOM%s%s%s.RDT' % (stage, rr, player)) or pc_room(game, stage, 'ROOM%s%s0.RDT' % (stage, rr))
        solid, n = opaque_like_pc(rdt, pc)
        if n:
            notes.append('%s: %d object faces drawn solid, as the PC draws them' % (name, n))
        solid, n = pc_item_numbers(solid)
        if n:
            notes.append('%s: %d items renumbered for the PC item table' % (name, n))
        write('stage%s/room%s%s%s.rdt' % (stage, stage, rr, player), trim_rdt(solid))
        if '--dc-backgrounds' in options:
            cams = range(rdt[1])
        else:
            # The Director's Cut's mask pictures go with its own backgrounds,
            # and wherever the room places its masks differently; elsewhere
            # the PC's, cut from its own sharper pictures, serve.
            pc = pc_room(game, stage, 'ROOM%s%s%s.RDT' % (stage, rr, player))
            cams = [c for c in range(rdt[1]) if own_masks(rdt, pc, c) or
                    (picture(stage, rr, c) in pictures and picture(stage, rr, c) not in same)]
        write_masks(name, stage, rr, rdt, cams)
    remasked = 0
    for name, stage, rdt, pc in normals:
        solid, n = opaque_like_pc(rdt, pc)
        if n:
            notes.append('%s: %d object faces drawn solid, as the PC draws them' % (name, n))
        solid, n = pc_item_numbers(solid)
        if n:
            notes.append('%s: %d items renumbered for the PC item table' % (name, n))
        write('stage%s/%s' % (stage, name.lower()), trim_rdt(solid))
        # The PC drew its own mask pictures (OSP files) and placement tables
        # to match; where the Director's Cut's table differs, its own
        # picture goes with it.
        cams = [c for c in range(rdt[1]) if own_masks(rdt, pc, c)]
        write_masks(name, stage, name[5:7], rdt, cams)
        remasked += len(cams)
    print("%d normal Director's Cut rooms that differ from the PC's, %d of their cameras with their own masks" % (len(normals), remasked))
    for (stage, rr, cam), plain in sorted(pictures.items()):
        if (stage, rr, cam) in same:
            continue
        packed = lzw(plain)
        check(packed, plain)
        write('stage%d/rc%d%s%d.pak' % (stage, stage, rr, cam), packed)
    print('%d backgrounds, %d of them the PC\'s own pictures, which are shown instead' % (len(pictures), len(same)))
    for name in sorted(n for n in files if n.startswith('ENEMY/')):
        write('enemy/dc' + name[len('ENEMY/EM'):].lower(), files[name])
    # Where the PC has a Jill room file (ROOMsrr1) and the Director's Cut has
    # none, its one file serves both characters: when Arrange plays the
    # Director's Cut's copy of that file, it does so for Jill too.
    # A room with an Arrange file of its own (STAGE8..E) is judged by those
    # files alone: the Director's Cut's normal room 112 has a Jill file, but
    # its Arrange room 112 is one file for both (three cameras to the
    # normal room's two - Jill got the PC's room under Arrange pictures).
    arranged_files = {('room%s%s%s.rdt' % (STAGE_OF[n[4]], n[5:7], n[7])).lower() for n in rooms}
    arranged_rooms = {f[:7] for f in arranged_files}
    dc_rooms = {k[len('NORMAL/'):].lower() for k in files if k.startswith('NORMAL/')}
    dc_rooms = {f for f in dc_rooms if f[:7] not in arranged_rooms} | arranged_files
    aliases = {}
    for stage in '1234567':
        for f in sorted(os.listdir(os.path.join(game, 'STAGE%s' % stage))):
            name = f.lower()
            if len(name) != 12 or not name.startswith('room') or not name.endswith('1.rdt') or name in dc_rooms:
                continue
            shared = name[:7] + '0.rdt'
            if pc_room(game, stage, shared.upper()) is None:
                continue
            rel = 'stage%s/%s' % (stage, shared)
            if rel not in listed:
                continue        # the PC's own pair: its Jill file stays
            aliases['stage%s/%s' % (stage, name)] = 'arrange/' + rel
    print('%d Jill rooms read from the shared file' % len(aliases))
    # Arrange's handgun: Chris's and Jill's Beretta with the Director's Cut's
    # own paint (W0F, W1F - the PC's format, the Beretta's mesh with a dozen
    # triangles repointed). They go in Players/ beside the PC's weapons; the
    # Director's Cut's Chris and Jill, whose sheets they were painted for,
    # go to overrides/sources/dc/ for make_weapon_sheets.py (not the disc).
    sources = os.path.join(os.path.dirname(os.path.abspath(overrides)), 'sources', 'dc')
    os.makedirs(sources, exist_ok=True)
    for key, data in sorted(files.items()):
        if key.startswith('PLAYERS/'):
            os.makedirs(os.path.join(overrides, 'Players'), exist_ok=True)
            open(os.path.join(overrides, 'Players', key[len('PLAYERS/'):]), 'wb').write(data)
        elif key.startswith('SHEET/'):
            open(os.path.join(sources, key[len('SHEET/'):]), 'wb').write(data)
    # Rebecca's: the Director's Cut gives the custom handgun's look to Chris
    # and Jill only. Her handgun (W32) is Jill's Beretta mesh with her own
    # animations and paint, so W3F is W32 with each triangle textured as
    # Jill's W1F's - its paint is laid out on Rebecca's weapon sheet too.
    w1f = os.path.join(overrides, 'Players', 'W1F.EMW')
    if os.path.exists(w1f):
        sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
        import make_weapon_sheets as sheets
        w32 = sheets.find(os.path.join(overrides, 'Players'), 'W32.EMW') or             sheets.find(os.path.join(game, 'Players'), 'W32.EMW')
        _, rebecca, rebecca_bytes = sheets.weapon(w32)
        _, jill, _ = sheets.weapon(w1f)
        if len(rebecca) == len(jill):
            out = bytearray(rebecca_bytes)
            for mine, theirs in zip(rebecca, jill):
                at = mine[5]
                (u0, v0), (u1, v1), (u2, v2) = theirs[1]
                struct.pack_into('<BBHBBHBB', out, at + 4, u0, v0, theirs[2], u1, v1, theirs[3], u2, v2)
            open(os.path.join(overrides, 'Players', 'W3F.EMW'), 'wb').write(bytes(out))
        else:
            notes.append('W32 and W1F are not the same mesh: no handgun for Rebecca')
    # Arrange's handgun as an item (item 4 in an Arrange game, MenuData.cpp):
    # its icon is the Director's Cut's 76th (0x4B) - the PC's item_all.pix
    # holds 72 icons of 1200 bytes, the Director's Cut's the same 72 and 4
    # more, which are added to the PC's - and its examine model I00V_S1.IVM.
    if 'DATA/ITEM_ALL.PIX' in files:
        pc_icons = open(find_pc(game, 'Data', 'ITEM_ALL.PIX'), 'rb').read()
        dc_icons = files['DATA/ITEM_ALL.PIX']
        if len(dc_icons) > len(pc_icons):
            os.makedirs(os.path.join(overrides, 'Data'), exist_ok=True)
            # Then the Moon Crest's halves (DC_ITEMS), the Director's Cut's
            # icons 45 and 46, as the 77th and 78th.
            halves = dc_icons[45 * 1200:47 * 1200]
            open(os.path.join(overrides, 'Data', 'ITEM_ALL.PIX'), 'wb').write(pc_icons + dc_icons[len(pc_icons):] + halves)
    # Examine models: the custom handgun's, and the Moon Crest halves' - its
    # model table (SLUS_005.51, u16 file numbers) gives the first half
    # (image type 0x2E) I60V_L and the second (0x2F) I60V_R.
    for name in ('I00V_S1.IVM', 'I60V_L.IVM', 'I60V_R.IVM'):
        if 'ITEM_M2/' + name in files:
            os.makedirs(os.path.join(overrides, 'Item_m2'), exist_ok=True)
            open(os.path.join(overrides, 'Item_m2', name), 'wb').write(files['ITEM_M2/' + name])
    sounds = arrange_sounds.sound_lines(game, root, notes)
    # The sound lines follow the room file: a Jill room read from the shared
    # file needs the shared file's.
    for k in sorted(aliases):
        stage, rr = k[5], k[12:14]
        index = (int(stage) - 1) * 29 + int(rr, 16)
        sounds += ['%d 1 %s' % (index, l.split(' ', 2)[2]) for l in sounds
                   if l.startswith('%d 0 ' % index)]
    open(os.path.join(root, 'SOUNDS.TXT'), 'w', newline=chr(10)).write(chr(10).join(sounds) + chr(10))
    print('%d enemy sound slots' % len(sounds))
    # Last, with arrange_sounds.py done reading them, the room files are
    # packed: one the same as another is read from that one, and the rest
    # are kept as their differences from the PC's room of the same name.
    stored = {}     # listed room file -> where the game reads it, below the data root
    seen = {}
    packed_rooms = 0
    same_rooms = 0
    before = after = 0
    twice = sorted({r for r in listed if listed.count(r) > 1})
    if twice:
        raise SystemExit('written twice: %s' % ', '.join(twice))
    for rel in [r for r in listed if r.endswith('.rdt')]:
        path = os.path.join(root, *rel.upper().split('/'))
        data = open(path, 'rb').read()
        before += len(data)
        if '--no-room-aliases' not in options and data in seen:
            os.remove(path)
            stored[rel] = seen[data]
            same_rooms += 1
            continue
        stored[rel] = seen[data] = 'arrange/' + rel
        stage, name = rel.split('/')
        base = pc_room(game, stage[-1], name.upper())
        if '--whole-rooms' in options or base is None:
            after += len(data)
            continue
        patch, pieces = make_patch(data, base, rel)
        # The game rebuilds it in the room's own buffer, with the patch read
        # into its far end (ArrangeRebuild): both must fit.
        if len(patch) >= len(data) or len(data) + len(patch) + 4 > ROOM_BUFFER:
            after += len(data)
            continue
        if apply_patch(patch, base) != data:
            raise SystemExit('%s: patch does not rebuild the room' % rel)
        os.remove(path)
        open(path[:-1] + 'P', 'wb').write(patch)
        stored[rel] = seen[data] = 'arrange/' + rel[:-1] + 'p'
        packed_rooms += 1
        after += len(patch)
    print('room files: %.1f MB as %.1f MB (%d kept as their differences from the PC\'s, %d the same as another)'
          % (before / 1e6, after / 1e6, packed_rooms, same_rooms))
    # Jill's rooms read from the shared file read it where it is now.
    for k, v in aliases.items():
        aliases[k] = stored.get(v[len('arrange/'):], v)
    lines = []
    for rel in listed:
        where = stored.get(rel)
        lines.append(rel if where is None or where == 'arrange/' + rel else '%s>%s' % (rel, where))
    lines += ['%s>%s' % (k, v) for k, v in sorted(aliases.items())]
    text = chr(10).join(lines) + chr(10)
    if len(text) >= ARRANGE_LIST_BYTES:
        raise SystemExit('FILES.TXT is %d bytes; FileLoader.cpp reads %d' % (len(text), ARRANGE_LIST_BYTES - 1))
    open(os.path.join(root, 'FILES.TXT'), 'w', newline=chr(10)).write(text)
    print('%d rooms, %d files' % (len(rooms), len(listed)))
    for note in notes:
        print('note:', note)


if __name__ == '__main__':
    main()
