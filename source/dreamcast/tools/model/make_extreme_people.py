"""Make Barry and Wesker playable models for Extreme Battle.

    make_extreme_people.py GAME_USA_DIR OVERRIDES_USA_DIR

GAME_USA_DIR is the game's own USA folder (read only); OVERRIDES_USA_DIR is
dreamcast/overrides/USA. Run make_weapon_sheets.py after it: it gives both
their weapon sheets and weapon files fitted to their skeletons.

A playable model has sixteen mesh objects where a partner model has fifteen:
the sixteenth is the ejected magazine (the player's spare joint 15, drawn
when the handgun is reloaded - PlayerAnimations.cpp, "The ejected
magazine"). Loading a fifteen-object model as the player reads past its
object table.

- Barry: the game's own Enemy/CHAR12.EMD is his playable model - his body,
  skeleton and the playable moves - but with fifteen objects. Written to
  Enemy/CHAR12.EMD with Chris's magazine added.
- Wesker: the game has only his partner model, EM1024. Chris's playable
  model (his moves) on Wesker's skeleton, mesh and texture, with Chris's
  magazine: Costume/XWESKER/CHAR10.EMD, which Extreme Battle dresses Chris
  in for a run as Wesker (EntityModelLoader.cpp, "Extreme Battle's Wesker").

The magazine's pixels are copied from Chris's sheet into free room on the
new one and its triangles repointed there, as ds/costume.py does for the
extra meshes of the DS outfits. Every partner model's skeleton is its
playable model's (EM1020 is Chris's exactly), so Wesker's partner skeleton
is his own.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'ds'))
import costume  # noqa: E402  (ds/costume.py: the PC model helpers)

BONES = 15


def find(folder, name):
    if not os.path.isdir(folder):
        return None
    for f in os.listdir(folder):
        if f.upper() == name.upper():
            return os.path.join(folder, f)
    return None


def directory(b):
    """-> (EMR, EDD, TMD, TIM) offsets: a model's last four words."""
    return struct.unpack_from('<4I', b, len(b) - 16)


def with_magazine(objects, pages, chris, notes):
    """`objects` (fifteen, with `pages`, the sheet as two RGBA pages) and
    Chris's extra objects past the fifteenth, their pixels copied in."""
    d = directory(chris)
    chris_objects = costume.pc_tmd(chris, d[2])
    chris_pages = costume.pc_sheet(chris, d[3])
    out = list(objects)
    for verts, normals, prims in chris_objects[BONES:]:
        moved = list(prims)
        for page in range(2):
            mine = [i for i, p in enumerate(prims) if p[3] == costume.TSB[page]]
            # Each patch it samples on its own (its triangles' boxes merged
            # where they touch), on its own page if that has room, else the
            # other (the triangles' page bit follows).
            for x0, y0, x1, y1, members in costume.texel_blocks([prims[i] for i in mine]):
                for to in (page, 1 - page):
                    taken = costume.used_texels(out + [(verts, normals, [moved[i] for i in range(len(prims))
                                                                        if moved[i] is not prims[i]])], to)
                    spot = costume.free_spot(taken, x1 - x0 + 1, y1 - y0 + 1)
                    if spot is not None:
                        break
                if spot is None:
                    raise SystemExit('no room on either page for the magazine')
                pages[to].paste(chris_pages[page].crop((x0, y0, x1 + 1, y1 + 1)), spot)
                dx, dy = spot[0] - x0, spot[1] - y0
                for k in members:
                    c, uv, cba, tsb = prims[mine[k]]
                    moved[mine[k]] = (c, tuple((u + dx, v + dy) for u, v in uv), cba, costume.TSB[to])
                notes.append('magazine patch %dx%d from page %d to page %d (%d, %d)'
                             % (x1 - x0 + 1, y1 - y0 + 1, page, to, spot[0], spot[1]))
        out.append((verts, normals, moved))
    return out


def playable(moves, body, chris, notes):
    """A playable model: the moves (and everything else) of `moves`, the
    skeleton, mesh and texture of `body`, Chris's magazine added."""
    md = directory(moves)
    bd = directory(body)
    objects = costume.pc_tmd(body, bd[2])[:BONES]
    pages = costume.pc_sheet(body, bd[3])
    for page in range(2):
        if not costume.used_texels(objects, page):
            notes.append('page %d unused by the body' % page)
    objects = with_magazine(objects, pages, chris, notes)
    rel, parent = costume.skeleton(body)
    out = costume.with_skeleton(moves, rel[:BONES])
    tmd_at, tim_at = md[2], md[3]
    mesh = costume.write_tmd(objects)
    tim = costume.write_tim(pages)
    clen = struct.unpack_from('<I', out, tim_at + 8)[0]
    ilen = struct.unpack_from('<I', out, tim_at + 8 + clen)[0]
    trailer = out[tim_at + 8 + clen + ilen:len(out) - 16]
    result = out[:tmd_at] + mesh + tim + trailer
    result += struct.pack('<4I', md[0], md[1], tmd_at, tmd_at + len(mesh))
    resident = tmd_at + len(mesh)
    if resident + costume.JOINT_ROOM > costume.MODEL_BUFFER or len(result) > costume.MODEL_REGION:
        raise SystemExit('too big for the player model buffer (%d bytes before the texture)' % resident)
    notes.append('%d objects, %d bytes before the texture (room for %d)'
                 % (len(objects), resident, costume.MODEL_BUFFER - costume.JOINT_ROOM))
    return result


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    game, overrides = sys.argv[1:]
    enemy = os.path.join(game, 'Enemy')
    read = lambda name: open(find(enemy, name), 'rb').read()
    chris = read('CHAR10.EMD')

    notes = []
    barry = playable(read('CHAR12.EMD'), read('CHAR12.EMD'), chris, notes)
    os.makedirs(os.path.join(overrides, 'Enemy'), exist_ok=True)
    open(os.path.join(overrides, 'Enemy', 'CHAR12.EMD'), 'wb').write(barry)
    print('Enemy/CHAR12.EMD (Barry): ' + '; '.join(notes))

    notes = []
    wesker = playable(chris, read('EM1024.EMD'), chris, notes)
    folder = os.path.join(overrides, 'Costume', 'XWESKER')
    os.makedirs(folder, exist_ok=True)
    open(os.path.join(folder, 'CHAR10.EMD'), 'wb').write(wesker)
    print('Costume/XWESKER/CHAR10.EMD (Wesker): ' + '; '.join(notes))


if __name__ == '__main__':
    main()
