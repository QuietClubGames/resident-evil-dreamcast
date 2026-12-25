#!/usr/bin/env python3
"""Stage original ROOM106 camera sprites and matching embedded TIM masks.

Room_LoadCameraSprites in the PC decomp defines the sprite rectangles. The
sprite's posData is an ordering-table depth, not a draw-on-top switch.
"""

import struct
from pathlib import Path


def sprites_for_camera(room: bytes, camera_id: int):
    camera = 0x94 + 0x2c * camera_id
    group_offset = struct.unpack_from('<I', room, camera)[0]
    if not group_offset:
        return []
    group_count = struct.unpack_from('<I', room, group_offset)[0]
    if group_count > 64:
        raise ValueError(f'camera {camera_id}: invalid sprite group count')
    headers = [struct.unpack_from('<HHhh', room, group_offset + 4 + i * 8)
               for i in range(group_count)]
    cursor = group_offset + 4 + group_count * 8
    sprites = []
    for count, _clut, origin_x, origin_y in headers:
        for _ in range(count):
            u, v, dx, dy, depth, flags = struct.unpack_from(
                '<BBBBHH', room, cursor)
            if flags & 0xf000:
                width = height = (flags & 0xf1ff) >> 9
                cursor += 8
            else:
                width, height = struct.unpack_from('<HH', room, cursor + 8)
                cursor += 12
            if not width or not height or u + width > 256 or v + height > 256:
                raise ValueError(f'camera {camera_id}: invalid overlay rectangle')
            if flags & 0x1f:
                raise ValueError(f'camera {camera_id}: unhandled texture page')
            # Room_LoadCameraSprites subtracts (160,120), then the normal
            # screen offset adds it back. Keep logical 320x240 coordinates.
            sprites.append((origin_x + dx, origin_y + dy,
                            width, height, u, v, depth, flags))
    return sprites


def texture_from_tim(tim: bytes) -> tuple[bytes, int, int]:
    """Expand an 8-bit room-mask TIM into a 256-square PVR texture."""
    if struct.unpack_from('<II', tim) != (0x10, 9):
        raise ValueError('room mask is not an 8-bit indexed TIM')
    clut_size, _x, _y, colors, palettes = struct.unpack_from('<I4H', tim, 8)
    if (colors, palettes) != (256, 1):
        raise ValueError('unexpected room mask palette')
    palette = struct.unpack_from('<256H', tim, 20)
    image = 8 + clut_size
    size, _x, _y, words, height = struct.unpack_from('<I4H', tim, image)
    width = words * 2
    if not (0 < width <= 256 and 0 < height <= 256 and
            size == width * height + 12):
        raise ValueError('unexpected room mask dimensions')
    indices = tim[image + 12:image + size]
    if len(indices) != width * height:
        raise ValueError('truncated room mask TIM')
    converted = bytearray(256 * 256 * 2)
    for y in range(height):
        for x in range(width):
            index = indices[y * width + x]
            value = palette[index]
            # The PC texture loader keys only palette index zero. Other
            # entries remain opaque even if their colour happens to be black.
            color = 0 if index == 0 else (
                0x8000 | ((value & 31) << 10) | (value & 0x03e0) |
                ((value >> 10) & 31))
            struct.pack_into('<H', converted, 2 * (y * 256 + x), color)
    return bytes(converted), width, height


def texture_from_osp(pak: bytes) -> tuple[bytes, int, int]:
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
    from pak_view import PakDecoder

    return texture_from_tim(PakDecoder(pak).run())


def embedded_camera_tim(room: bytes, camera_id: int) -> bytes:
    pointer = struct.unpack_from('<I', room, 0x94 + 0x2c * camera_id + 4)[0]
    if not pointer or pointer + 20 > len(room):
        raise ValueError(f'camera {camera_id}: missing embedded mask TIM')
    clut_size = struct.unpack_from('<I', room, pointer + 8)[0]
    image = pointer + 8 + clut_size
    if image + 12 > len(room):
        raise ValueError(f'camera {camera_id}: truncated embedded mask TIM')
    image_size = struct.unpack_from('<I', room, image)[0]
    end = image + image_size
    if end > len(room):
        raise ValueError(f'camera {camera_id}: truncated embedded mask pixels')
    return room[pointer:end]


def prepare(source: Path, disc: Path) -> dict[int, int]:
    del source  # External OSP PAKs do not match the ROOM106 PC camera pictures.
    room = (disc / 'room1060.rdt').read_bytes()
    count_by_camera = {}
    for camera_id in range(8):
        sprites = sprites_for_camera(room, camera_id)
        # Preserve RDT source order: the PC's g_RoomSprEntries[i].active mask
        # refers to this index. PowerVR's depth test supplies the ordering.
        if not sprites:
            continue
        # ROOM106's embedded TIMs are the cutouts used for this prepared
        # preview. The corresponding PC-game files are OSP00060..66; earlier
        # comparisons used OSP0106*, which are a different room and gave a
        # misleading large mismatch. Correct OSP and embedded TIM pixels both
        # match the RC106 pictures closely (about 0.4-2 RGB555 levels).
        pixels, width, height = texture_from_tim(
            embedded_camera_tim(room, camera_id))
        if any(u + w > width or v + h > height
               for _x, _y, w, h, u, v, _depth, _flags in sprites):
            raise ValueError(f'camera {camera_id}: sprites exceed mask TIM')
        (disc / f'osp106{camera_id}.argb1555').write_bytes(pixels)
        payload = bytearray(struct.pack('<4sI', b'ROVL', len(sprites)))
        for x, y, width, height, u, v, depth, flags in sprites:
            payload.extend(struct.pack('<hhHHHHHH', x, y, width, height,
                                       u, v, depth, flags))
        (disc / f'osp106{camera_id}.ovl').write_bytes(payload)
        count_by_camera[camera_id] = len(sprites)
    return count_by_camera
