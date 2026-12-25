"""The rooms REBIRTH MODE shows through the ORIGINAL cameras, as Deadly Silence does.

    rebirth_views.py DC_DISC_BIN DS_ROM GAME_USA_DIR OVERRIDES_USA_DIR [--list]

A Rebirth game is an Arrange game (g_arrangeMode 2), and FileLoader.cpp reads
every file ARRANGE/FILES.TXT names from ARRANGE/ - among them the nineteen
rooms the Director's Cut keeps in STAGE8..STAGEE with cameras and pictures of
their own. Deadly Silence does not have those rooms: its room files are the
Director's Cut's NORMAL rooms (STAGE1..7, the original cameras, Arrange's
changes behind the Arrange bit) with its own additions. 272 of its 278 rooms
have the original room's cameras number for number; the others are lab rooms
505, 507 and 511, and the four rooms it keeps a second, Arrange copy of in
stages 8 and 9 (wardrobe 112, bathroom 113, closet 11C, terrace 212).
Seen running on 1 Dec 2026: a Rebirth game on the DS shows guardhouse
corridor 400 through the original camera 5, where ours showed Arrange's.

So for every room that has an Arrange file of its own (STAGE8..E) whose
cameras are not the PC room's, while the DS's room there has the PC room's
cameras exactly, a Rebirth game is given what the DS plays:
- the room file: the Director's Cut's normal room of that name, treated as
  arrange.py treats its other normal rooms (object faces solid as the PC
  draws them, items renumbered for the PC's table, the PlayStation sound bank
  cut off), kept as its differences from the PC's room
  (REBIRTH/STAGEn/ROOMnRRP.RDP) - or the PC's own room where the two are the
  same, or where the normal room never tests the Arrange bit (arrange.py's
  rule for normal rooms);
- the pictures and mask pictures: the PC's own.
REBIRTH/VIEWS.TXT lists them in ARRANGE/FILES.TXT's form: "name>other" reads
`name` from `other` below the data root, and "name>=" reads the game's own
file. FileLoader.cpp looks there first in a Rebirth game.

Left as Arrange's: the four rooms of the DS's stages 8 and 9, and their twins
in the mansion's return (stages 6 and 7 show stages 1 and 2's pictures, so a
twin cannot show other pictures than its room).

The other Rebirth converters read the room a Rebirth game loads through
rebirth_scenes.room_file, which looks in VIEWS.TXT first: run this before them.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'dc'))
sys.path.insert(0, os.path.join(HERE, '..'))
sys.path.insert(0, os.path.join(HERE, '..', '..', '..', 'tools'))
import arrange                                                 # noqa: E402
import rebirth_rooms                                           # noqa: E402

SECOND_COPY = {(1, 0x12), (1, 0x13), (1, 0x1C), (2, 0x12)}     # the DS's stage 8 / 9 rooms: Arrange's in Rebirth


def cameras(data, base):
    """[(from x y z, to x y z), ...] of a room file (PC: base 0x94; a DS record: 0x68), or None."""
    if len(data) < 2:
        return None
    n = data[1]
    if n == 0 or n > 16 or base + n * 0x2C > len(data):
        return None
    return [struct.unpack_from('<6i', data, base + i * 0x2C + 8) for i in range(n)]


def twin(stage, room):
    """The stage 1 / 2 room whose pictures a stage 6 / 7 room shows (itself for the others)."""
    return (stage - 5, room) if stage >= 6 else (stage, room)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    listing = '--list' in sys.argv
    if len(args) != 4:
        raise SystemExit(__doc__)
    image, rom, game, overrides = args
    files = arrange.arrange_files(image, game)
    ds = rebirth_rooms.records(rom)
    listed = [l.strip() for l in open(os.path.join(overrides, 'ARRANGE', 'FILES.TXT'), encoding='ascii').read().splitlines() if l.strip()]

    rooms = sorted(n for n in files if n.startswith('ROOM') and n.endswith('.RDT') and n[4] in arrange.STAGE_OF)
    chosen = {}                     # (stage, room) -> [player digits with an Arrange file]
    kept = []
    candidates = set()              # rooms whose Arrange file has cameras of its own
    for name in rooms:
        stage, rr, player = int(arrange.STAGE_OF[name[4]]), int(name[5:7], 16), name[7]
        pc = arrange.pc_room(game, str(stage), 'ROOM%d%02X%s.RDT' % (stage, rr, player)) or \
            arrange.pc_room(game, str(stage), 'ROOM%d%02X0.RDT' % (stage, rr))
        if pc is None:
            continue
        mine, theirs = cameras(files[name], 0x94), cameras(pc, 0x94)
        if mine == theirs:
            continue                # Arrange's file, the PC's cameras: nothing to put back
        candidates.add((stage, rr))
        if twin(stage, rr) in SECOND_COPY:
            kept.append('%d%02X: the DS has an Arrange copy of it (stage 8 / 9)%s' % (stage, rr, '' if stage < 6 else ', and this is its twin'))
            continue
        recs = ds.get((stage, rr))
        if not recs:
            kept.append('%d%02X: no DS room to go by' % (stage, rr))
            continue
        rec = recs[int(player)] if int(player) < len(recs) else recs[0]
        if cameras(rec, 0x68) != theirs:
            kept.append('%d%02X_%s: the DS\'s cameras are not the PC room\'s either' % (stage, rr, player))
            continue
        chosen.setdefault((stage, rr), []).append(player)
    # a stage 6 / 7 room shows its stage 1 / 2 room's pictures: both or neither
    for (stage, rr) in sorted(chosen):
        if stage >= 6 and twin(stage, rr) in candidates and twin(stage, rr) not in chosen:
            kept.append('%d%02X: its room %d%02X keeps Arrange\'s pictures' % (stage, rr, stage - 5, rr))
            del chosen[(stage, rr)]
    print('Rooms a Rebirth game shows through the original cameras: %d' % len(chosen))
    print('  ' + ' '.join('%d%02X' % k for k in sorted(chosen)))
    print('Left as Arrange\'s:')
    for k in sorted(set(kept)):
        print('  ' + k)

    lines = []
    written = {}                    # rebirth/... name -> patch
    notes = []
    root = os.path.join(overrides, 'REBIRTH')

    def normal_room(stage, rr, player):
        """The Director's Cut's normal room for a Rebirth game, as (rel of its patch, why not) -
        rel None: the PC's own room serves (why says so when it is worth a note)."""
        pc_name = 'ROOM%d%02X%s.RDT' % (stage, rr, player)
        pc = arrange.pc_room(game, str(stage), pc_name)
        normal = files.get('NORMAL/' + pc_name)
        if pc is None or normal is None or len(normal) < 0x94:
            return None, None
        bank = struct.unpack_from('<I', pc, 0x8C)[0] or len(pc)
        if normal[:bank] == pc[:bank]:
            return None, None
        if bytes([0x04, 0x05, 0x2E]) not in normal:        # bit_test, bank 5, selector 0x2E: the Arrange bit
            return None, "the normal room differs from the PC's without testing the Arrange bit - the PC's (arrange.py's rule)"
        if cameras(normal, 0x94) != cameras(pc, 0x94):
            return None, "the normal room's cameras are not the PC's - the PC's room"
        rel = 'stage%d/room%d%02x%s.rdp' % (stage, stage, rr, player)
        if rel not in written:
            solid, n = arrange.opaque_like_pc(normal, pc)
            solid, m = arrange.pc_item_numbers(solid)
            target = arrange.trim_rdt(solid)
            patch, _ = arrange.make_patch(target, pc, 'stage%d/%s' % (stage, pc_name.lower()))
            assert arrange.apply_patch(patch, pc) == target
            written[rel] = patch
            notes.append("%s: the Director's Cut's normal room (%d bytes as a patch; %d faces made solid, %d items renumbered)" % (
                rel, len(patch), n, m))
            for cam in range(target[1]):
                if arrange.mask_records(target, cam) != arrange.mask_records(pc, cam):
                    notes.append("%s: camera %d places its masks differently from the PC's room - CHECK" % (rel, cam))
        return rel, None

    for (stage, rr), players in sorted(chosen.items()):
        tag = '%d%02x' % (stage, rr)
        # every file ARRANGE/FILES.TXT gives this room: its room files, pictures and mask pictures
        mask_stage = stage - 1 if stage <= 5 else stage - 6
        for line in listed:
            name = line.split('>')[0]
            folder, _, leaf = name.partition('/')
            if folder == 'stage%d' % stage and leaf.startswith('room' + tag) and leaf.endswith('.rdt'):
                player = leaf[7]
                rel, why = normal_room(stage, rr, player)
                has_own = ('NORMAL/ROOM%d%02X%s.RDT' % (stage, rr, player)) in files
                if rel is None and player == '1' and not has_own:
                    # The Director's Cut has no Jill file here: its one file serves both, so a
                    # Rebirth game reads it for Jill too - when it is taken at all (arrange.py's
                    # rule for the Jill rooms: else the PC's own pair stays).
                    rel, _ = normal_room(stage, rr, '0')
                    why = None
                if rel is not None:
                    lines.append('%s>rebirth/%s' % (name, rel))
                else:
                    pc_has = arrange.pc_room(game, str(stage), 'ROOM%d%02X%s.RDT' % (stage, rr, player)) is not None
                    lines.append('%s>%s' % (name, '=' if pc_has else 'stage%d/room%s0.rdt' % (stage, tag)))
                    if why:
                        notes.append('%s: %s' % (name, why))
            elif folder == 'stage%d' % (stage if stage <= 5 else stage - 5) and leaf.startswith('rc%d%02x' % twin(stage, rr)) and leaf.endswith('.pak'):
                if name + '>=' not in lines:
                    lines.append(name + '>=')
            elif folder == 'objspr' and leaf.startswith('osp0%d%02d' % (mask_stage, rr)) and leaf.endswith('.pak') and len(leaf) == 12:
                if name + '>=' not in lines:
                    lines.append(name + '>=')
    for n in notes:
        print('  ' + n)
    text = '\n'.join(lines) + '\n'
    print('VIEWS.TXT: %d lines, %d bytes; %d room files of the Director\'s Cut\'s, %d bytes' % (
        len(lines), len(text), len(written), sum(len(p) for p in written.values())))
    if listing:
        return
    for rel, patch in sorted(written.items()):
        path = os.path.join(root, *rel.upper().split('/'))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        open(path, 'wb').write(patch)
    open(os.path.join(root, 'VIEWS.TXT'), 'w', encoding='ascii', newline='\n').write(text)


if __name__ == '__main__':
    main()
