#!/usr/bin/env python3
"""Compare the old Dreamcast model projection with the PC decomp path.

This is a diagnostic, not a screen capture. The PC side follows
MatrixToCamera, CompMatrix, SetRotAndTransMatrix, and PSXObjReadVertex.
"""

import argparse
import math
import statistics
import struct
from pathlib import Path


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def matvec(matrix, vector):
    return [dot(row, vector) for row in matrix]


def matrix(data, offset):
    rotation = struct.unpack_from('<9h', data, offset)
    translation = struct.unpack_from('<3i', data, offset + 20)
    return ([list(rotation[i * 3:i * 3 + 3]) for i in range(3)],
            translation)


def camera(room, index):
    offset = 0x94 + index * 0x2c
    start = struct.unpack_from('<3i', room, offset + 8)
    end = struct.unpack_from('<3i', room, offset + 20)
    fov = struct.unpack_from('<i', room, offset + 40)[0]
    dx, dy, dz = (end[i] - start[i] for i in range(3))
    length = math.sqrt(dx * dx + dy * dy + dz * dz)
    horizontal = math.hypot(dx, dz)
    right = [dz / horizontal, 0, -dx / horizontal]
    down = [-dy * dx / (horizontal * length),
            horizontal / length,
            -dy * dz / (horizontal * length)]
    forward = [dx / length, dy / length, dz / length]
    pc_up = [dy * dx / (horizontal * length),
             horizontal / length,
             dy * dz / (horizontal * length)]
    pc_forward = [dx / length, -dy / length, dz / length]
    pc_rotation = [[math.trunc(value * 4096) / 4096
                    for value in row] for row in (right, pc_up, pc_forward)]
    return start, fov, [right, down, forward], pc_rotation


def vertices(model):
    mesh = struct.unpack_from('<I', model, len(model) - 8)[0]
    base = mesh + 12
    for bone in range(15):
        entry = base + bone * 28
        vertex_offset, vertex_count = struct.unpack_from('<2I', model, entry)
        for index in range(vertex_count):
            yield bone, struct.unpack_from('<3h', model,
                                           base + vertex_offset + index * 8)


def compare(disc, character, frame_index, actor=0, verbose=True):
    name = 'jill' if character else 'chris'
    replay = (disc / f'opening_{name}.rply').read_bytes()
    room = (disc / f'room106{character}.rdt').read_bytes()
    record_size = struct.unpack_from('<I', replay, 16)[0]
    frame = replay[20 + frame_index * record_size:20 + (frame_index + 1) * record_size]
    camera_id = frame[0]
    start, fov, cam, pc_camera = camera(room, camera_id)
    names = (('char10', 'em1024', 'em1021') if character == 0 else
             ('char11', 'em1024', 'em1022'))
    model = (disc / (names[actor] + '.emd')).read_bytes()
    errors = []
    corrected_errors = []
    examples = []
    for bone, vertex in vertices(model):
        matrix_offset = record_size - 3 * 15 * 32
        rotation, translation = matrix(
            frame, matrix_offset + actor * 15 * 32 + bone * 32)
        rotation = [[v / 4096 for v in row] for row in rotation]

        # Current Dreamcast: raw model point -> world -> camera basis.
        world = [translation[i] + dot(rotation[i], vertex)
                 for i in range(3)]
        relative = [world[i] - start[i] for i in range(3)]
        dc_view = [dot(cam[i], relative) for i in range(3)]
        if dc_view[2] <= 65:
            continue
        dc = (320 + 2 * fov * dc_view[0] / dc_view[2],
              240 + 2 * fov * dc_view[1] / dc_view[2])

        # PC: camera*joint via CompMatrix. ApplyMatrixLV negates vector Y
        # before rotation and result Y afterward. SetRotAndTransMatrix flips
        # composed translation Y; PSXObjReadVertex flips input vertex Y.
        c = pc_camera
        cam_translation = matvec(c, [-start[0], start[1], -start[2]])
        cam_translation[1] = -cam_translation[1]
        rotated_translation = matvec(c, [translation[0], -translation[1],
                                         translation[2]])
        rotated_translation[1] = -rotated_translation[1]
        composed_translation = [cam_translation[i] + rotated_translation[i]
                                for i in range(3)]
        composed_translation[1] = -composed_translation[1]
        pc_vertex = [vertex[0], -vertex[1], vertex[2]]
        rotated_vertex = matvec(rotation, pc_vertex)
        pc_view = [dot(c[i], rotated_vertex) + composed_translation[i]
                   for i in range(3)]
        if pc_view[2] <= 65:
            continue
        pc = (320 + 2 * fov * pc_view[0] / pc_view[2],
              240 - 2 * fov * pc_view[1] / pc_view[2])
        # scene_preview.c's corrected path: negate source Y and world/camera
        # translation Y before applying MatrixToCamera's 4.12 rotation.
        relative_corrected = [rotated_vertex[0] + translation[0] - start[0],
                              rotated_vertex[1] - translation[1] + start[1],
                              rotated_vertex[2] + translation[2] - start[2]]
        updated_view = matvec(c, relative_corrected)
        updated = (320 + 2 * fov * updated_view[0] / updated_view[2],
                   240 - 2 * fov * updated_view[1] / updated_view[2])
        difference = math.dist(dc, pc)
        errors.append(difference)
        corrected_errors.append(math.dist(updated, pc))
        if len(examples) < 5:
            examples.append((bone, vertex, tuple(round(v, 1) for v in dc),
                             tuple(round(v, 1) for v in pc)))
    if verbose:
        print(name, 'actor', names[actor], 'frame', frame_index, 'camera', camera_id,
              'vertices', len(errors), 'median pixel disagreement',
              round(statistics.median(errors), 1), 'max', round(max(errors), 1),
              'corrected max', round(max(corrected_errors), 5))
        for example in examples:
            print(' ', example)
    return statistics.median(errors), max(errors), max(corrected_errors)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('disc', type=Path)
    parser.add_argument('character', type=int, choices=(0, 1))
    parser.add_argument('frame', type=int)
    parser.add_argument('--actor', type=int, choices=(0, 1, 2), default=0)
    args = parser.parse_args()
    compare(args.disc, args.character, args.frame, actor=args.actor)
