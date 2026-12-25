#!/usr/bin/env python3
"""Check every model and weapon file going on the disc before it is built.

    check_models.py FOLDER [FOLDER ...]

build_live.sh runs it on dreamcast/overrides/USA and stops the build if a
file breaks a rule the game relies on - each found the hard way:

  * the mesh laid out as the PC's are: every object's triangles before any
    object's points. Rooms with a mirror copy the player's mesh up to the
    first object's points and flip the triangles in the copy; a file laid
    out the other way crashed the bathroom (room 113) in a costume;
  * every primitive a textured triangle (the only kind the game draws), and
    every corner's point and normal inside its object;
  * no body part without triangles (the mirror's flip counts down from the
    part's triangle count and cannot start at zero);
  * an 8-bit texture with a palette;
  * a playable model (CHAR10..13, in Enemy/ or a costume folder) small
    enough for the player's model buffer.

Plain Python; prints one line per problem, with the file and what to do.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from emdtool import MODEL_BUFFER, MODEL_REGION, JOINT_ROOM   # noqa: E402


def tmd_problems(b, at, parts):
    """Problems of the mesh at `at`; `parts` objects are body parts (each
    must have triangles)."""
    out = []
    if at + 12 > len(b):
        return ['the mesh starts past the end of the file']
    count = struct.unpack_from('<I', b, at + 8)[0]
    base = at + 12
    if count == 0 or count > 64 or base + count * 28 > len(b):
        return ['the mesh has %d objects' % count]
    rows = [struct.unpack_from('<7I', b, base + i * 28) for i in range(count)]
    first_points = rows[0][0]
    tri_end = max(r[4] + r[5] * 28 for r in rows)
    if first_points < tri_end:
        out.append('the mesh puts points before triangles (the PC models put every triangle first) - '
                   'a mirror room would crash; rebuild it with the current tools')
    for i, (vt, nv, nt, nn, pt, npr, _) in enumerate(rows):
        if base + vt + nv * 8 > len(b) or base + nt + nn * 8 > len(b) or base + pt + npr * 28 > len(b):
            out.append('object %d runs past the end of the file' % i)
            continue
        if npr == 0 and i < parts:
            out.append('body part %d has no triangles - give it at least one' % i)
        o = base + pt
        for k in range(npr):
            if tuple(b[o:o + 4]) != (9, 6, 0, 0x34):
                out.append('object %d has a primitive that is not a textured triangle' % i)
                break
            idx = struct.unpack_from('<6H', b, o + 16)
            if any(idx[j] >= nn for j in (0, 2, 4)) or any(idx[j] >= nv for j in (1, 3, 5)):
                out.append('object %d has a triangle corner outside its points or normals' % i)
                break
            o += 28
    return out


def tim_problems(b, at):
    if at + 20 > len(b):
        return ['the texture starts past the end of the file']
    magic, flags = struct.unpack_from('<2I', b, at)
    if magic != 0x10 or (flags & 3) != 1 or not flags & 8:
        return ['the texture is not an 8-bit picture with a palette']
    return []


def check_file(path):
    b = open(path, 'rb').read()
    name = os.path.basename(path).upper()
    if len(b) < 64:
        return ['the file is too small to be a model']
    try:
        if name.endswith('.EMW'):
            tmd = struct.unpack_from('<I', b, (len(b) & ~3) - 4)[0]
            return tmd_problems(b, tmd, 1)
        extra, emr, edd, tmd, tim = struct.unpack_from('<5I', b, (len(b) & ~3) - 20)
        joints = struct.unpack_from('<H', b, emr + 4)[0]
        out = tmd_problems(b, tmd, joints) + tim_problems(b, tim)
        if name.startswith(('CHAR10', 'CHAR11', 'CHAR12', 'CHAR13')):
            if tim + JOINT_ROOM > MODEL_BUFFER or len(b) > MODEL_REGION:
                out.append('too big for a playable model: %d bytes before the texture (room for %d) - '
                           'fewer triangles or shorter animations' % (tim, MODEL_BUFFER - JOINT_ROOM))
        return out
    except struct.error:
        return ['the file ends early - it is damaged or not a model']


def main():
    folders = sys.argv[1:]
    if not folders:
        print(__doc__)
        return 1
    checked, bad = 0, 0
    for folder in folders:
        for root, dirs, files in os.walk(folder):
            for f in sorted(files):
                if not f.upper().endswith(('.EMD', '.EMW')):
                    continue
                path = os.path.join(root, f)
                checked += 1
                problems = check_file(path)
                if problems:
                    bad += 1
                    for p in problems:
                        print('MODEL PROBLEM %s: %s' % (os.path.relpath(path, folder), p))
    print('Models checked: %d, with problems: %d' % (checked, bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
