"""Make the Saturn Battle Game's files from the owner's Saturn disc.

    battle.py SATURN_TRACK1_BIN GAME_USA_DIR OVERRIDES_USA_DIR

SATURN_TRACK1_BIN is the Saturn release's data track (the USA disc's
"Track 1" .bin), GAME_USA_DIR the PC game's USA folder (read only),
OVERRIDES_USA_DIR dreamcast/overrides/USA. Everything goes to BATTLE/ there.

The Battle Game is fifteen rooms, STAGE8/ROOM8010..80F0.RDT on the disc,
compressed with the Saturn's LZ (unpack.py). Unpacked, each is the PC's
room format and almost byte for byte the PC room it was made from - the
same cameras, masks and collision, with its own enemies - so it is kept as
its differences from that room (ROOM8nn0.RDP, dc/arrange.py's make_patch),
which LoadFile rebuilds as it reads it. BATTLE_ROOMS is the room each one
copies; the game plays a battle room as that room (its backgrounds, masks
and sounds), reading the battle file in its place (BattleMode.cpp).

Where a battle room's Saturn backgrounds are not the PC's (OWN_PICTURES: the
Tyrant's lab), they and mask pictures cut from them are written in the PC's
forms under BATTLE/ with the PC's names, and BATTLE/FILES.TXT lists them:
the game reads a listed file from there while the Battle Game is played.

The Battle Game's zombie Wesker (ENEMY/EM1017.EMD and EM1117.EMD) is written
as PC-format models by convert.py, and the Saturn's battle screens' pictures
(BATTLE.BIN, WAPON3.BIN, SAVE2.BIN: the results and ranking screens' fonts,
backdrop and supply names) are copied as they are. SOUNDS.TXT names the
enemy sounds a battle room needs that its PC room does not load.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'dc'))
from disc import Disc
from unpack import unpack
import arrange

# Battle room n (1..15) -> the PC room (stage 1..7, room) whose cameras it
# has. Found by matching each room's camera table with every PC room's.
BATTLE_ROOMS = {
    0x1: (1, 0x00), 0x2: (1, 0x03), 0x3: (3, 0x02), 0x4: (1, 0x17), 0x5: (2, 0x10),
    0x6: (1, 0x00), 0x7: (4, 0x04), 0x8: (4, 0x0C), 0x9: (3, 0x09), 0xA: (3, 0x0C),
    0xB: (3, 0x0E), 0xC: (5, 0x09), 0xD: (5, 0x0F), 0xE: (5, 0x10), 0xF: (5, 0x13),
}

# Battle rooms shown with the Saturn's own backgrounds. Every battle room's
# Saturn pictures (STAGEn/ROOMsrr.BSS, its only copy, shared with the story)
# match the PC's but the Tyrant's lab, room 513: there the Saturn has the
# glass tubes smashed - only their bases full of green liquid left - the
# Tyrant's capsule painted in where the PC places it as a model, and the
# lab door (DOOR13's) at the back where the PC has blue double doors. The
# battle room puts out no capsule model either.
OWN_PICTURES = (0xF,)

# Models a battle room's script puts out that the Saturn does not show: the
# lab's glass tubes (objects 1-3, one see-through model), which the Saturn
# has painted smashed. The recording of its battle game shows no tube in
# that room; they are taken out of the room's script (without_objects).
HIDDEN_OBJECTS = {0xF: (1, 2, 3)}

# Models moved: object 0, the same glass tube, the Saturn stands in the tank
# by the entrance door (GAME4 0x6055B46, every frame in the lab: x 7350,
# y -4096, z 29580, facing 0x238), its glass until the second Tyrant breaks
# out of it (BattleMode/Tyrant.cpp hide it then).
MOVED_OBJECTS = {0xF: {0: (7350, -4096, 29580, 0x238)}}

# Enemies added to a battle room's script. Room 15 is the port's two-Tyrant
# fight (Tyrant.cpp): its own Tyrant (slot 0) is an ordinary one, and a
# second, the gold one, goes in slot 1 - out of sight until it breaks out of
# the tank, where the Saturn's story puts its second Tyrant (0x1C00, 0x6600,
# facing 0x400). enemy_set: id 0x0C, behaviour 0, enemy flag 0x71, an SCA
# block of 2, angle, x, y, z, slot 1, animation 0.
ADDED_ENEMIES = {0xF: [bytes([0x1B, 0x0C, 0x00, 0x71, 0x01, 0x02, 0x00, 0x00]) +
                       struct.pack('<4H', 0x400, 0, 0x1C00, 0) +
                       struct.pack('<H', 0x6600) + bytes([0x01, 0x00, 0x00, 0x00])]}


def moved_objects(rdt, places):
    """The room file with the initialisation script's omodel_set commands
    for the objects in `places` ({object: (x, y, z, angle)}) placed there."""
    import arrange_sounds
    out = bytearray(rdt)
    at = struct.unpack_from('<I', rdt, 0x60)[0]
    done = set()
    while True:
        size = struct.unpack_from('<H', rdt, at)[0]
        if size == 0:
            break
        for off, op, args in arrange_sounds.commands(rdt[at + 2:at + size]):
            if op == 0x1F and args[0] in places:
                # after the opcode: slot, flags, parent, x, y, z, angle
                struct.pack_into('<4h', out, at + 2 + off + 4, *places[args[0]])
                done.add(args[0])
        at += size
    if done != set(places):
        raise SystemExit('omodel_set for %s not found' % sorted(set(places) - done))
    return bytes(out)


def without_objects(rdt, objects, added=()):
    """The room file with its initialisation script's omodel_set commands
    for `objects` taken out and the commands `added` put at the end of its
    first block: each block resized, the script's end padded with zeros
    (block ends), so nothing after it moves."""
    import arrange_sounds
    start = struct.unpack_from('<I', rdt, 0x60)[0]
    out = bytearray(rdt)
    at = start
    script = bytearray()
    removed = 0
    while True:
        size = struct.unpack_from('<H', rdt, at)[0]
        if size == 0:
            break
        body = rdt[at + 2:at + size]
        kept = bytearray()
        pending = list(added) if at == start else []
        for off, op, args in arrange_sounds.commands(body):
            if op == 0x1F and args[0] in objects:
                removed += 1
                continue
            if op == 0x00:              # the block's end: the new commands go before it
                for command in pending:
                    kept += command
                pending = []
            kept += body[off:off + 1 + len(args)]
        if pending:
            raise SystemExit('no block end for the added commands')
        # anything the command walk did not reach (it stops at an unknown
        # opcode) is kept as it was
        walked = sum(1 + len(a) for _, _, a in arrange_sounds.commands(body))
        kept += body[walked:]
        script += struct.pack('<H', len(kept) + 2) + kept
        at += size
    if removed != len(objects):
        raise SystemExit('took out %d omodel_set commands, not %d' % (removed, len(objects)))
    if len(script) > at - start:
        raise SystemExit('the script grew by %d bytes' % (len(script) - (at - start)))
    out[start:at] = script + bytes(at - start - len(script))
    return bytes(out)


def mask_sprites(rdt, cam):
    """Camera `cam`'s mask sprites as Room_LoadCameraSprites reads them:
    (u, v, screen x, screen y, width, height, page, clut) each."""
    at = struct.unpack_from('<I', rdt, 0x94 + cam * 0x2C)[0]
    groups = struct.unpack_from('<I', rdt, at)[0] if at else 0
    if not 0 < groups < 64:
        return []
    headers = [struct.unpack_from('<4H', rdt, at + 4 + g * 8) for g in range(groups)]
    p = at + 4 + groups * 8
    out = []
    for count, clut, ox, oy in headers:
        for _ in range(count):
            u, v, x, y = rdt[p:p + 4]
            flags = struct.unpack_from('<H', rdt, p + 6)[0]
            if flags & 0xF000:
                w = h = (flags & 0xF1FF) >> 9
                p += 8
            else:
                w, h = struct.unpack_from('<HH', rdt, p + 8)
                p += 12
            sx = (x + ox) & 0xFFFF
            sy = (y + oy) & 0xFFFF
            out.append((u, v, sx - 0x10000 * (sx > 0x7FFF), sy - 0x10000 * (sy > 0x7FFF),
                        w, h, flags & 0x1F, clut & 0x3F))
    return out


def own_pictures(disc, game, rdt, stage, room, root):
    """The Saturn's backgrounds for a battle room, in the PC's form
    (STAGEn/RCsrrc.PAK, as arrange.py makes them), and its mask pictures
    (OBJSPR/OSP0srrc.PAK) to go with them: the room file's mask pictures
    give each sprite's shape - the texels the PlayStation draws - and the
    Saturn picture under the sprite its colours, as the Saturn draws them
    (its masks show its smashed tubes, never the PlayStation's whole ones).
    A texel whose Saturn pixel is far from the PC's picture there is left
    out: the shape was drawn round something the Saturn's picture no longer
    has (a glass tube), and kept it would hide whatever passes behind thin
    air. Returns the paths written, below the data root."""
    import bss
    sys.path.insert(0, os.path.join(HERE, '..', '..', '..', 'tools'))
    from pak_view import PakDecoder
    written = []
    for cam, (palette, pixels) in enumerate(bss.palettes_and_pixels(
            disc.file('STAGE%d/ROOM%d%02X.BSS' % (stage, stage, room)))):
        picture = [bss.rgb(palette[p]) for p in pixels]
        rel = 'stage%d/rc%d%02x%d.pak' % (stage, stage, room, cam)
        plain = arrange.background_tim(picture)
        packed = arrange.lzw(plain)
        arrange.check(packed, plain)
        written.append((rel, packed))
        at = struct.unpack_from('<I', rdt, 0x94 + cam * 0x2C + 4)[0]
        if not at:
            continue
        shape = arrange.mask_tim(rdt, at)
        clen = struct.unpack_from('<I', shape, 8)[0]
        image = 8 + clen + 12
        pc = PakDecoder(open(arrange.find_pc(game, 'STAGE%d' % stage,
                                             'RC%d%02X%d.PAK' % (stage, room, cam)), 'rb').read()).run()
        pc_pixels = struct.unpack_from('<%dH' % (bss.WIDTH * bss.HEIGHT), pc, 20)

        def changed(x, y, colour):
            a = pc_pixels[y * bss.WIDTH + x]
            b = palette[colour]
            return sum(abs(((a >> s) & 31) - ((b >> s) & 31)) for s in (0, 5, 10)) > 12

        texels = {}                     # (u, v) -> Saturn palette index
        clashes = 0
        dropped = 0
        for u, v, x, y, w, h, page, clut in mask_sprites(rdt, cam):
            if page or clut:
                raise SystemExit('room %d%02X camera %d: a mask on page %d, palette %d'
                                 % (stage, room, cam, page, clut))
            for j in range(h):
                for i in range(w):
                    if not (0 <= x + i < bss.WIDTH and 0 <= y + j < bss.HEIGHT):
                        continue
                    if shape[image + (v + j) * 256 + u + i] == 0:
                        continue        # left out: the PlayStation draws nothing there
                    colour = pixels[(y + j) * bss.WIDTH + x + i]
                    if changed(x + i, y + j, colour):
                        dropped += 1
                        continue
                    if texels.setdefault((u + i, v + j), colour) != colour:
                        clashes += 1
        if clashes:
            print('note: room %d%02X camera %d: %d mask texels used at two places'
                  % (stage, room, cam, clashes))
        print('room %d%02X camera %d: %d mask texels kept, %d left out where the pictures differ'
              % (stage, room, cam, len(texels), dropped))
        # Index 0 is left out; the Saturn colours the masks use go at 1...
        used = sorted(set(texels.values()))
        if len(used) > 255:
            raise SystemExit('room %d%02X camera %d: masks use %d colours' % (stage, room, cam, len(used)))
        index = {c: n + 1 for n, c in enumerate(used)}
        entries = [0] + [palette[c] & 0x7FFF for c in used] + [0] * (255 - len(used))
        out = bytearray(shape)
        struct.pack_into('<256H', out, 8 + 12, *entries)
        out[image:image + 256 * 256] = bytes(256 * 256)
        for (u, v), c in texels.items():
            out[image + v * 256 + u] = index[c]
        plain = bytes(out)
        packed = arrange.lzw(plain)
        arrange.check(packed, plain)
        written.append(('objspr/osp0%d%02d%d.pak' % (stage - 1, room, cam), packed))
    for rel, data in written:
        path = os.path.join(root, *rel.upper().split('/'))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        open(path, 'wb').write(data)
    return [rel for rel, _ in written]


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    image, game, overrides = sys.argv[1:4]
    disc = Disc(image)
    root = os.path.join(overrides, 'BATTLE')
    os.makedirs(root, exist_ok=True)
    total = 0
    rooms = {}
    for n, (stage, room) in sorted(BATTLE_ROOMS.items()):
        packed = disc.file('STAGE8/ROOM80%X0.RDT' % n)
        rdt = unpack(packed, 0)[0]
        if n in MOVED_OBJECTS:
            rdt = moved_objects(rdt, MOVED_OBJECTS[n])
        if n in HIDDEN_OBJECTS:
            rdt = without_objects(rdt, HIDDEN_OBJECTS[n], ADDED_ENEMIES.get(n, ()))
        rooms[n] = rdt
        name = 'ROOM%d%02X0.RDT' % (stage, room)
        base = arrange.pc_room(game, str(stage), name)
        if base is None:
            raise SystemExit('%s is not in the game' % name)
        cams = rdt[1]
        if cams != base[1] or any(arrange.mask_records(rdt, c) != arrange.mask_records(base, c)
                                  for c in range(cams)):
            raise SystemExit('battle room %d does not place its masks as %s does' % (n, name))
        patch, pieces = arrange.make_patch(rdt, base, 'stage%d/%s' % (stage, name.lower()))
        if arrange.apply_patch(patch, base) != rdt:
            raise SystemExit('battle room %d: patch does not rebuild it' % n)
        if len(rdt) + len(patch) + 4 > arrange.ROOM_BUFFER:
            raise SystemExit('battle room %d does not fit the room buffer with its patch' % n)
        open(os.path.join(root, 'ROOM80%X0.RDP' % n), 'wb').write(patch)
        total += len(patch)
        print('battle room %2d: %s, %d bytes as %d (%d pieces)' % (n, name, len(rdt), len(patch), pieces))
    print('%d battle rooms in %d bytes' % (len(BATTLE_ROOMS), total))
    # The Saturn's own pictures where they are not the PC's, and the list of
    # files the game reads from BATTLE/ in place of its own (FileLoader.cpp).
    listed = []
    for n in OWN_PICTURES:
        stage, room = BATTLE_ROOMS[n]
        names = own_pictures(disc, game, rooms[n], stage, room, root)
        print('battle room %d: the Saturn backgrounds and masks, %d files' % (n, len(names)))
        listed += names
    open(os.path.join(root, 'FILES.TXT'), 'w', newline=chr(10)).write(''.join(r + chr(10) for r in listed))
    # The enemy sounds each battle room needs that its PC room does not load
    # (as Arrange's, dc/arrange_sounds.py), for both characters' games.
    import arrange_sounds
    notes = []
    files = []
    for n, (stage, room) in sorted(BATTLE_ROOMS.items()):
        index = (stage - 1) * 29 + room
        if any(f[0] == index for f in files):
            continue                # rooms 1 and 6 are the same PC room, with no enemies
        for player in (0, 1):
            files.append((index, player, rooms[n], 'battle room %d' % n))
    sounds = arrange_sounds.room_sound_lines(game, files, notes, arrange=False)
    open(os.path.join(root, 'SOUNDS.TXT'), 'w', newline=chr(10)).write(chr(10).join(sounds) + chr(10))
    print('%d enemy sound slots' % len(sounds))
    for note in notes:
        print('note:', note)
    import convert
    for model in ('EM1017', 'EM1117'):
        out, info, _ = convert.convert(disc.file('ENEMY/%s.EMD' % model))
        open(os.path.join(root, model + '.EMD'), 'wb').write(out)
        print('%s: %d parts, %d triangles' % (model, info['parts'], info['triangles']))
    for name in ('BATTLE.BIN', 'WAPON3.BIN', 'SAVE2.BIN'):
        open(os.path.join(root, name), 'wb').write(disc.file(name))
    screens(disc.file('BATTLE.BIN'), disc.file('WAPON3.BIN'), disc.file('SAVE2.BIN'), root)


def ssconv(data, at=0):
    """An "X68 SSCONV" block of the Saturn's battle pictures: its depth and
    the offsets of its parts (big-endian, from +0x20)."""
    if data[at:at + 10] != b'X68 SSCONV':
        raise SystemExit('not an SSCONV block at %#x' % at)
    depth = struct.unpack_from('<I', data, at + 0x10)[0]
    return depth, struct.unpack_from('>4I', data, at + 0x20)


def cells(data, at, count):
    """`count` 8x8 4-bit cells (32 bytes each) from `at`: lists of 64 indices."""
    out = []
    for c in range(count):
        px = []
        for b in data[at + c * 32:at + c * 32 + 32]:
            px += [b >> 4, b & 15]
        out.append(px)
    return out


def screens(battle, wapon, save2, root):
    """The results and ranking screens' pictures, in the forms the game
    draws (BattleResults.cpp):

    RESULTBG.PIX - the backdrop, 320x240 16-bit: a blue lit from the top
        left falling to the screen's grey. The Saturn draws it as a sprite
        mesh over the VDP2 back colour; this is that look, measured.
    BATFONT.TIM  - one 4-bit 256x160 sheet in the Saturn's grey ramp (its
        palette 0, BATTLE.BIN +0x1430; the game tints it): rows 0-47 the
        16x16 font (A-Z 0-9, ':' at 37, "pts" at 39, sixteen a row), rows
        48-79 the 8x16 font (A-Z 0-9, ':' '.' '-' at 37-39, thirty-two a
        row), rows 80-143 the seven supply names of WAPON3.BIN (14
        characters, 112x16 each, two a row), at 0,144 a solid 16x16
        block for bars, and rows 160-239 SAVE2.BIN's 128x80 picture of the
        closing questions: "Do you want to save?" (its rows 0-15), "Do you
        want to" (16-31), YES (33-46), NO (49-62) and "continue this game?"
        (64-79), the questions in its palette 2, YES and NO in palette 0."""
    from PIL import Image
    bg = Image.new('RGB', (320, 240))
    px = bg.load()
    blue, base = (16, 74, 170), (22, 22, 22)
    for y in range(240):
        for x in range(320):
            t = min(1.0, max(0.0, (y + 0.55 * x - 4) / 205.0)) ** 0.9
            grain = (3 if (x // 2) % 2 == 0 else -2) * (1 - t)
            px[x, y] = tuple(max(0, min(255, int(b + (k - b) * t + grain))) for b, k in zip(blue, base))
    out = bytearray()
    for r, g, b in bg.getdata():
        out += struct.pack('<H', ((r * 31 + 127) // 255 | ((g * 31 + 127) // 255) << 5 |
                                  ((b * 31 + 127) // 255) << 10) or 0x0421)
    open(os.path.join(root, 'RESULTBG.PIX'), 'wb').write(out)

    sheet = [[0] * 256 for _ in range(240)]
    _, (font, pal, small, end) = ssconv(battle, 0)
    big = cells(battle, font, (pal - font) // 32)
    for g in range(len(big) // 4):
        gx, gy = (g % 16) * 16, (g // 16) * 16
        for k, (dx, dy) in enumerate(((0, 0), (8, 0), (0, 8), (8, 8))):
            for i, v in enumerate(big[g * 4 + k]):
                sheet[gy + dy + i // 8][gx + dx + i % 8] = v
    narrow = cells(battle, small, (end - small) // 32)
    for g in range(len(narrow) // 2):
        gx, gy = (g % 32) * 8, 48 + (g // 32) * 16
        for half in (0, 1):
            for i, v in enumerate(narrow[g * 2 + half]):
                sheet[gy + half * 8 + i // 8][gx + i % 8] = v
    # WAPON3.BIN's own palette: map its colours to the grey ramp by brightness.
    _, (wfont, wpal, _, _) = ssconv(wapon, 0)
    wcolours = [struct.unpack_from('>H', wapon, wpal + i * 2)[0] for i in range(16)]
    def ramp(index):
        c = wcolours[index]
        if index == 0 or c & 0x7FFF == 0:
            return 0
        light = ((c & 31) + ((c >> 5) & 31) + ((c >> 10) & 31)) / 93.0
        return max(1, min(15, int(round(light * 15))))
    names = cells(wapon, wfont, (wpal - wfont) // 32)
    for item in range(7):
        nx, ny = (item % 2) * 112, 80 + (item // 2) * 16
        for k in range(14):
            for half in (0, 1):
                for i, v in enumerate(names[(item * 14 + k) * 2 + half]):
                    sheet[ny + half * 8 + i // 8][nx + k * 8 + i % 8] = ramp(v)
    for y in range(144, 160):
        for x in range(16):
            sheet[y][x] = 15
    # SAVE2.BIN: a 4-bit 128x80 picture at +0x28, sixteen palettes at
    # +0x1428; mapped to the grey ramp by brightness as WAPON3's names are.
    _, (spix, spal, _, _) = ssconv(save2, 0)
    def save2_ramp(palette, index):
        if index == 0:
            return 0
        c = struct.unpack_from('>H', save2, spal + palette * 32 + index * 2)[0]
        light = ((c & 31) + ((c >> 5) & 31) + ((c >> 10) & 31)) / 93.0
        return max(1, min(15, int(round(light * 15))))
    for y in range(80):
        palette = 0 if 32 <= y < 64 else 2
        for x in range(128):
            b = save2[spix + (y * 128 + x) // 2]
            sheet[160 + y][x] = save2_ramp(palette, (b >> 4) if x % 2 == 0 else (b & 15))
    clut = [struct.unpack_from('>H', battle, pal + i * 2)[0] & 0x7FFF for i in range(16)]
    clut[0] = 0
    packed = bytearray()
    for row in sheet:
        for x in range(0, 256, 2):
            packed.append(row[x] | (row[x + 1] << 4))
    tim = struct.pack('<II', 0x10, 8)
    tim += struct.pack('<IHHHH', 12 + 32, 0, 480, 16, 1) + struct.pack('<16H', *clut)
    tim += struct.pack('<IHHHH', 12 + len(packed), 0, 0, 256 // 4, 240) + bytes(packed)
    open(os.path.join(root, 'BATFONT.TIM'), 'wb').write(tim)
    print('results screens: RESULTBG.PIX, BATFONT.TIM')


if __name__ == '__main__':
    main()
