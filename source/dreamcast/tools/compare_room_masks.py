#!/usr/bin/env python3
"""Measure foreground-mask pixels against their camera's original PC image.

Room masks are cutouts of the static camera picture. If their opaque texels do
not match the picture underneath, no draw order can hide the wrong-image seam.
"""

import argparse
import struct
from pathlib import Path

from prepare_room_overlays import (embedded_camera_tim, sprites_for_camera,
                                   texture_from_osp, texture_from_tim)


def compare(pixels: bytes, picture: bytes, sprites: list) -> tuple[int, int, float]:
    count = identical = distance = 0
    for x, y, width, height, u, v, _depth, _flags in sprites:
        for dy in range(height):
            py = y + dy
            if not 0 <= py < 240:
                continue
            for dx in range(width):
                px = x + dx
                if not 0 <= px < 320:
                    continue
                fg = struct.unpack_from('<H', pixels,
                                        2 * ((v + dy) * 256 + u + dx))[0]
                if not fg & 0x8000:
                    continue
                bg = struct.unpack_from('<H', picture,
                                        2 * (py * 320 + px))[0]
                fr, fgr, fb = (fg >> 10) & 31, (fg >> 5) & 31, fg & 31
                br, bgr, bb = bg & 31, (bg >> 5) & 31, (bg >> 10) & 31
                diff = abs(fr - br) + abs(fgr - bgr) + abs(fb - bb)
                count += 1
                identical += diff == 0
                distance += diff
    return count, identical, distance / count if count else 0.0


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='GOG installation directory')
    parser.add_argument('disc', type=Path, help='prepared Dreamcast disc directory')
    args = parser.parse_args()
    room = (args.disc / 'room1060.rdt').read_bytes()
    for camera in range(7):
        sprites = sprites_for_camera(room, camera)
        background = (args.disc / f'rc106{camera}.pix').read_bytes()
        embedded, _w, _h = texture_from_tim(embedded_camera_tim(room, camera))
        sources = [('RDT', embedded)]
        # The first mansion floor has internal stage id 0 and room id 06.
        # ROOM1060.RDT is the stage-directory naming scheme, not the OSP
        # naming scheme; OSP0106* belongs to a different stage/room.
        pak = args.source / 'USA' / 'Objspr' / f'OSP0006{camera}.pak'
        if pak.is_file():
            osp, _w, _h = texture_from_osp(pak.read_bytes())
            sources.insert(0, ('OSP', osp))
        for name, pixels in sources:
            count, identical, mean_diff = compare(pixels, background, sprites)
            print(f'camera {camera} {name}: {count} opaque samples, '
                  f'{identical / count:.1%} exact, '
                  f'{mean_diff:.2f}/93 mean RGB distance')


if __name__ == '__main__':
    main()
