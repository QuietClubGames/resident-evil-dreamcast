#!/usr/bin/env python3
"""Bake a short, explicitly limited preview of each fresh New Game room event.

The cast and initial positions come from the first-run SCD branch. Jill's
event-0 walk targets come from the RDT event bytecode. This is not a full event
interpreter: voices, camera cuts, later commands, and collision remain absent.
"""

import math
import struct
from pathlib import Path

from inspect_scene import inspect_emd, inspect_room
from inspect_opening_events import trace_prefix

ROOT = Path(__file__).resolve().parents[1]
DISC = ROOT / "disc"


def argb1555(color, palette_index):
    if palette_index == 0:
        return 0
    r = color & 31
    g = (color >> 5) & 31
    b = (color >> 10) & 31
    return 0x8000 | (r << 10) | (g << 5) | b


def texture_pages(path):
    data = path.read_bytes()
    tex = struct.unpack_from("<I", data, len(data) - 4)[0]
    clut_size, _, _, colors, palettes = struct.unpack_from("<I4H", data, tex + 8)
    if colors != 256 or palettes != 2:
        raise ValueError(f"unexpected palette in {path}")
    palettes_data = [struct.unpack_from("<256H", data, tex + 20 + row * 512)
                     for row in range(2)]
    image = tex + 8 + clut_size
    image_size, _, _, words, height = struct.unpack_from("<I4H", data, image)
    if (words, height, image_size) != (128, 256, 65548):
        raise ValueError(f"unexpected image in {path}")
    indices = data[image + 12:image + image_size]
    # The source TIM is 256 pixels wide. Its two 128-pixel halves use separate
    # CLUT rows; the model's U coordinates are 0..127 within either half.
    # The PC renderer applies U/256 + (page ? 0.5 : 0), not a 512px atlas.
    out = bytearray(256 * 256 * 2)
    for y in range(256):
        for x in range(256):
            color_index = indices[y * 256 + x]
            page = x // 128
            struct.pack_into("<H", out, (y * 256 + x) * 2,
                             argb1555(palettes_data[page][color_index],
                                      color_index))
    return out


def shadow_texture(path):
    """Convert the PC ground-shadow mask to a 32x32 ARGB4444 texture."""
    data = path.read_bytes()
    if struct.unpack_from('<2I', data) != (0x10, 9):
        raise ValueError('unexpected KAGE.TIM header')
    clut_size, _, _, colors, palettes = struct.unpack_from('<I4H', data, 8)
    if (colors, palettes) != (256, 1):
        raise ValueError('unexpected KAGE.TIM palette')
    palette = struct.unpack_from('<256H', data, 20)
    image = 8 + clut_size
    _, _, _, words, height = struct.unpack_from('<I4H', data, image)
    if (words, height) != (13, 29):
        raise ValueError('unexpected KAGE.TIM image size')
    indices = data[image + 12:image + 12 + 26 * 29]
    out = bytearray(32 * 32 * 2)
    for y in range(29):
        for x in range(26):
            r = palette[indices[y * 26 + x]] & 31
            source_alpha = ((255 - r * 8) * 2) & 255
            coverage = 255 - source_alpha
            # TextureLoader.cpp's mode-1 page blends toward RGB555 0x3DEF.
            opacity = round(coverage * (31 - 15) * 15 / (31 * 255))
            struct.pack_into('<H', out, (y * 32 + x) * 2,
                             max(0, min(15, opacity)) << 12)
    return out


def matmul(a, b):
    return tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3))
                       for j in range(3)) for i in range(3))


def mv(m, v):
    return tuple(sum(m[i][j] * v[j] for j in range(3)) for i in range(3))


def rot(angles):
    x, y, z = (v * math.pi / 2048 for v in angles)
    cx, sx, cy, sy, cz, sz = math.cos(x), math.sin(x), math.cos(y), math.sin(y), math.cos(z), math.sin(z)
    rx = ((1, 0, 0), (0, cx, -sx), (0, sx, cx))
    ry = ((cy, 0, sy), (0, 1, 0), (-sy, 0, cy))
    rz = ((cz, -sz, 0), (sz, cz, 0), (0, 0, 1))
    return matmul(rz, matmul(ry, rx))


def animation_frame(data, animation_id, frame_index, weapon=False,
                    section_offsets=None):
    if section_offsets is not None:
        skeleton, animation = section_offsets
    else:
        sections = struct.unpack_from('<2I' if weapon else '<4I', data,
                                       len(data) - (8 if weapon else 16))
        skeleton, animation = (0, sections[0]) if weapon else sections[:2]
    stride = struct.unpack_from('<H', data, skeleton + 6)[0]
    frame_base = struct.unpack_from('<H', data, skeleton + 2)[0]
    count, offset = struct.unpack_from('<2H', data, animation + animation_id * 4)
    if not count or frame_index >= count:
        raise ValueError(f'animation {animation_id} has no frame {frame_index}')
    frame_id, duration = struct.unpack_from('<2H', data,
                                             animation + offset + frame_index * 4)
    start = skeleton + frame_base + frame_id * stride
    if start + stride > animation:
        raise ValueError('animation pose runs outside skeleton section')
    return struct.unpack_from(f'<{stride // 2}h', data, start), duration


def model_triangles(path, world, yaw, animation_id=0, animation_frame_index=0,
                    animation_source=None):
    inspect_emd(path)
    data = path.read_bytes()
    skel, _, count, stride = struct.unpack_from("<4H", data)
    if count not in (15, 16) or stride < 12 + count * 6:
        raise ValueError(f"unexpected skeleton in {path}")
    offsets = [struct.unpack_from("<3h", data, 8 + i * 6) for i in range(count)]
    links = [struct.unpack_from("<2H", data, skel + i * 4) for i in range(count)]
    if isinstance(animation_source, tuple):
        frame, _ = animation_frame(animation_source[0], animation_id,
                                   animation_frame_index,
                                   section_offsets=animation_source[1:])
    else:
        frame, _ = animation_frame(animation_source or data, animation_id,
                                   animation_frame_index,
                                   weapon=animation_source is not None)
    angles = [frame[6 + i * 3:9 + i * 3] for i in range(count)]
    children = [[] for _ in range(count)]
    for i, (number, offset) in enumerate(links):
        if skel + offset + number > struct.unpack_from("<H", data, 2)[0]:
            raise ValueError(f"invalid skeleton links in {path}")
        children[i] = list(data[skel + offset:skel + offset + number])
    parents = [-1] * count
    for parent, descendants in enumerate(children):
        for child in descendants:
            if child >= count or parents[child] != -1:
                raise ValueError(f"invalid skeleton tree in {path}")
            parents[child] = parent
    transforms = [None] * count

    def bone(i):
        if transforms[i] is not None:
            return transforms[i]
        local = rot(angles[i])
        offset = offsets[i]
        parent = parents[i]
        if parent < 0:
            matrix = matmul(rot((0, yaw, 0)), local)
            position = tuple(world[k] + frame[k] for k in range(3))
        else:
            pm, pp = bone(parent)
            matrix = matmul(pm, local)
            moved = mv(pm, offset)
            position = tuple(pp[k] + moved[k] for k in range(3))
        transforms[i] = (matrix, position)
        return transforms[i]

    mesh = struct.unpack_from("<I", data, len(data) - 8)[0]
    obj_count = struct.unpack_from("<I", data, mesh + 8)[0]
    base = mesh + 12
    result = []
    for obj in range(min(obj_count, count)):
        vertex_off, vertex_count, _, _, tri_off, tri_count, _ = struct.unpack_from(
            "<7I", data, base + obj * 28)
        matrix, position = bone(obj)
        vertices = []
        for vi in range(vertex_count):
            vertex = struct.unpack_from("<3h", data, base + vertex_off + vi * 8)
            moved = mv(matrix, vertex)
            vertices.append(tuple(position[k] + moved[k] for k in range(3)))
        for ti in range(tri_count):
            p = base + tri_off + ti * 28
            coords = [(data[p + 4 + k * 4], data[p + 5 + k * 4]) for k in range(3)]
            page = struct.unpack_from("<H", data, p + 10)[0] & 1
            indices = [struct.unpack_from("<H", data, p + 18 + k * 4)[0]
                       for k in range(3)]
            result.append((tuple(vertices[index] for index in indices), coords, page))
    return result


def project(camera, point):
    start, end = camera["from"], camera["to"]
    dx, dy, dz = (end[i] - start[i] for i in range(3))
    length = math.sqrt(dx * dx + dy * dy + dz * dz)
    horizontal = math.hypot(dx, dz)
    forward = (dx / length, dy / length, dz / length)
    right = (dz / horizontal, 0, -dx / horizontal)
    down = (forward[1] * right[2] - forward[2] * right[1],
            forward[2] * right[0] - forward[0] * right[2],
            forward[0] * right[1] - forward[1] * right[0])
    relative = tuple(point[i] - start[i] for i in range(3))
    depth = sum(forward[i] * relative[i] for i in range(3))
    if depth <= 64:
        return None
    scale = camera["fov"] * 2 / depth
    return (320 + scale * sum(right[i] * relative[i] for i in range(3)),
            240 + scale * sum(down[i] * relative[i] for i in range(3)), depth)


def shadow_triangles(camera, world, yaw, key):
    half_w, half_h = (500, 700) if key == 'player' else (512, 640)
    matrix = rot((0, yaw, 0))
    corners = []
    for x, z in ((-half_w, half_h), (half_w, half_h),
                 (-half_w, -half_h), (half_w, -half_h)):
        shifted = mv(matrix, (x, 0, z - 80))
        corners.append(project(camera, tuple(world[i] + shifted[i]
                                             for i in range(3))))
    if any(corner is None for corner in corners):
        return []
    uv = ((0, 0), (26 / 32, 0), (0, 29 / 32), (26 / 32, 29 / 32))
    records = []
    for indices in ((0, 1, 2), (2, 1, 3)):
        record = bytearray(struct.pack('<B3x', 3))
        for i in indices:
            vertex = corners[i]
            record.extend(struct.pack('<5f', vertex[0], vertex[1],
                                      vertex[2], uv[i][0], uv[i][1]))
        # Draw each shadow just behind nearby body triangles.
        depth = sum(corners[i][2] for i in indices) / 3 + 800
        records.append((depth, record))
    return records


def angle_toward(world, target):
    return round(-math.atan2(target[1] - world[2],
                             target[0] - world[0]) * 2048 / math.pi) & 0xfff


def turn_toward(yaw, desired, step):
    delta = (desired - yaw + step) & 0xfff
    if delta < step * 2:
        return yaw, True
    return ((yaw + step) if delta <= 0x800 else (yaw - step)) & 0xfff, False


def scripted_behaviors(room, event_id):
    data = room.read_bytes()
    trace = trace_prefix(room, event_id)
    current = None
    actions = {}
    for entry in trace:
        action = entry['action']
        if action.startswith('select '):
            current = action[7:]
        elif action.startswith('set ') and ' behavior ' in action:
            offset = entry['offset']
            if data[offset] != 0x83 or current is None:
                raise ValueError('unexpected opening behavior instruction')
            target = struct.unpack_from('<2H', data, offset + 2)
            actions[current] = (entry['frame'], target,
                                data[offset + 1] & 15)
    if 'player' not in actions or 'enemy slot 0' not in actions:
        raise ValueError('opening event lacks required character behavior')
    return actions


def initial_cast(room, index):
    """Decode exact first-run enemy_set/player_pos_set records in ROOM106x."""
    data = room.read_bytes()
    offsets = ((0x2fd1e, 0x2fd34, 0x2fd4a) if index == 0 else
               (0x2fda6, 0x2fdbc, 0x2fdd2))
    enemy_names = {0x24: 'em1024', 0x21: 'em1021', 0x22: 'em1022'}
    player = offsets[2]
    if data[player] != 0x20:
        raise ValueError('fresh-game player placement is not player_pos_set')
    cast = [[f'char1{index}',
             [float(value) for value in struct.unpack_from('<3h', data, player + 8)],
             struct.unpack_from('<h', data, player + 4)[0], 'player']]
    for offset in offsets[:2]:
        if data[offset] != 0x1b or data[offset + 1] not in enemy_names:
            raise ValueError('fresh-game companion placement is not enemy_set')
        slot = data[offset + 18] & 15
        cast.append([enemy_names[data[offset + 1]],
                     [float(value) for value in struct.unpack_from('<3h', data, offset + 12)],
                     struct.unpack_from('<h', data, offset + 8)[0],
                     f'enemy slot {slot}'])
    if [actor[3] for actor in cast] != ['player', 'enemy slot 0', 'enemy slot 1']:
        raise ValueError('unexpected opening enemy slots')
    return cast


def build_scenario(index):
    room = DISC / f"room106{index}.rdt"
    room_data = room.read_bytes()
    room_animation = (room_data,
                      struct.unpack_from('<I', room_data, 0x6c)[0],
                      struct.unpack_from('<I', room_data, 0x70)[0])
    cameras = inspect_room(room)["cameras"]
    actions = scripted_behaviors(room, 0) if index == 1 else {}
    cast = initial_cast(room, index)
    (DISC / 'shadow.argb4444').write_bytes(shadow_texture(DISC / 'kage.tim'))
    for name, _, _, _ in cast:
        texture = texture_pages(DISC / f'{name}.emd')
        (DISC / f'{name}.argb1555').write_bytes(texture)
    frame_count = 48
    camera_by_tick = bytearray(frame_count)
    camera_cuts = []
    for entry in trace_prefix(room, 0):
        if entry['action'].startswith('execute SCD 09 '):
            camera_cuts.append((entry['frame'],
                                int(entry['action'].split()[-1], 16)))
    active_camera = 0
    for tick in range(frame_count):
        for when, camera_id in camera_cuts:
            if when == tick:
                active_camera = camera_id
        camera_by_tick[tick] = active_camera
    output = bytearray(struct.pack('<4sII', b'RE3A', frame_count, 0))
    count = None
    for tick in range(frame_count):
        camera = cameras[camera_by_tick[tick]]
        records = []
        for model_id, actor in enumerate(cast):
            name, world, yaw, key = actor
            anim_id = anim_frame = 0
            anim_source = None
            if key in actions and tick >= actions[key][0]:
                trigger, target, behavior = actions[key]
                if behavior == 2:
                    desired = angle_toward(world, target)
                    yaw, aligned = turn_toward(yaw, desired, 0x28)
                    if tick > trigger and aligned:
                        anim_id = 2 if key == 'player' else 7
                        anim_frame = (tick - trigger - 1) % 28
                        speed = 93
                        if 21 <= anim_frame <= 27 or 7 <= anim_frame <= 13:
                            speed -= 13
                        if 23 <= anim_frame <= 25 or 9 <= anim_frame <= 11:
                            speed -= 14
                        if math.hypot(world[0] - target[0],
                                      world[2] - target[1]) >= 150:
                            world[0] += math.cos(yaw * math.pi / 2048) * speed
                            world[2] -= math.sin(yaw * math.pi / 2048) * speed
                    if key == 'player':
                        anim_source = (DISC / 'w10.emw').read_bytes()
                elif behavior == 6:
                    desired = angle_toward(world, target)
                    yaw, _ = turn_toward(yaw, desired, 0x28)
                    anim_id = 7
                    anim_frame = min(tick - trigger, 27)
                actor[2] = yaw
            elif index == 0 and key == 'enemy slot 0':
                # Chris event 3 sets Wesker's animation 41 immediately.
                anim_id = 41
                anim_frame = min(tick, 23)
            elif index == 0 and key == 'player':
                # Chris event 1 sets animation 39 from ROOM1060's embedded
                # player animation pair, not char10.emd or W00.EMW.
                anim_id = 39
                anim_frame = min(tick, 13)
                anim_source = room_animation
            records.extend(shadow_triangles(camera, world, yaw, key))
            for vertices, coords, page in model_triangles(
                    DISC / f'{name}.emd', world, yaw, anim_id, anim_frame,
                    anim_source):
                projected = [project(camera, vertex) for vertex in vertices]
                if any(vertex is None for vertex in projected):
                    continue
                record = bytearray(struct.pack('<B3x', model_id))
                for vertex, (u, v) in zip(projected, coords):
                    record.extend(struct.pack('<5f', vertex[0], vertex[1],
                                              vertex[2], (page * 128 + u) / 256,
                                              v / 256))
                records.append((sum(vertex[2] for vertex in projected) / 3,
                                record))
        records.sort(key=lambda item: item[0], reverse=True)
        if count is None:
            count = len(records)
            struct.pack_into('<I', output, 8, count)
        elif len(records) != count:
            raise ValueError('preview frame triangle count changed')
        for _, record in records:
            output.extend(record)
    target = DISC / f'scene106{index}.tri'
    target.write_bytes(output)
    (DISC / f'scene106{index}.cam').write_bytes(camera_by_tick)
    print(f'{target.name}: {frame_count} event updates, {count} triangles/frame, '
          f'{len(cast)} real models')


if __name__ == '__main__':
    build_scenario(0)
    build_scenario(1)
