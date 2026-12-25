#!/usr/bin/env python3
"""Software-rasterize a baked room frame to inspect UVs, not just triangle tints."""

import argparse
import struct
from pathlib import Path

from PIL import Image


def rgb555(value):
    return tuple(((value >> shift) & 31) * 255 // 31 for shift in (0, 5, 10))


def argb1555(value):
    return tuple(((value >> shift) & 31) * 255 // 31 for shift in (10, 5, 0))


def render(disc, scenario, frame, target):
    camera = (disc / f'scene106{scenario}.cam').read_bytes()[frame]
    background = (disc / f'rc106{camera}.pix').read_bytes()
    image = Image.new('RGB', (320, 240))
    image.putdata([rgb555(value) for value in
                   struct.unpack('<76800H', background)])
    image = image.resize((640, 480), Image.Resampling.NEAREST)
    output = image.load()
    # Match the Dreamcast model pass: foreground pixels win per pixel, and
    # texture coordinates interpolate in perspective rather than screen space.
    depth_buffer = [0.0] * (640 * 480)
    names = (('char10', 'em1024', 'em1021') if scenario == 0 else
             ('char11', 'em1024', 'em1022'))
    textures = [struct.unpack('<65536H', (disc / f'{name}.argb1555').read_bytes())
                for name in names]
    shadow = struct.unpack('<1024H', (disc / 'shadow.argb4444').read_bytes())
    scene = (disc / f'scene106{scenario}.tri').read_bytes()
    if scene[:4] != b'RE3A':
        raise ValueError('bad scene file')
    frames, triangles = struct.unpack_from('<II', scene, 4)
    if not 0 <= frame < frames:
        raise ValueError(f'frame must be 0..{frames - 1}')
    for index in range(triangles):
        offset = 12 + (frame * triangles + index) * 64
        texture = scene[offset]
        v = [struct.unpack_from('<5f', scene, offset + 4 + corner * 20)
             for corner in range(3)]
        x0, y0, d0, u0, w0 = v[0]
        x1, y1, d1, u1, w1 = v[1]
        x2, y2, d2, u2, w2 = v[2]
        det = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2)
        if abs(det) < 0.0001:
            continue
        left = max(0, int(min(x0, x1, x2)))
        top = max(0, int(min(y0, y1, y2)))
        right = min(639, int(max(x0, x1, x2)) + 1)
        bottom = min(479, int(max(y0, y1, y2)) + 1)
        for py in range(top, bottom + 1):
            for px in range(left, right + 1):
                fy, fx = py + 0.5, px + 0.5
                a = ((y1 - y2) * (fx - x2) + (x2 - x1) * (fy - y2)) / det
                b = ((y2 - y0) * (fx - x2) + (x0 - x2) * (fy - y2)) / det
                c = 1 - a - b
                if min(a, b, c) < 0:
                    continue
                if texture == 3:
                    u = a * u0 + b * u1 + c * u2
                    w = a * w0 + b * w1 + c * w2
                    tx = min(31, max(0, int(u * 32)))
                    ty = min(31, max(0, int(w * 32)))
                    alpha = ((shadow[ty * 32 + tx] >> 12) & 15) / 15
                    old = output[px, py]
                    output[px, py] = tuple(round(channel * (1 - alpha))
                                           for channel in old)
                else:
                    inverse_depth = a / d0 + b / d1 + c / d2
                    buffer_index = py * 640 + px
                    if inverse_depth <= depth_buffer[buffer_index]:
                        continue
                    u = (a * u0 / d0 + b * u1 / d1 + c * u2 / d2) / inverse_depth
                    w = (a * w0 / d0 + b * w1 / d1 + c * w2 / d2) / inverse_depth
                    tx = min(255, max(0, int(u * 256)))
                    ty = min(255, max(0, int(w * 256)))
                    color = textures[texture][ty * 256 + tx]
                    if color & 0x8000:
                        output[px, py] = argb1555(color)
                        depth_buffer[buffer_index] = inverse_depth
    overlay_file = disc / f'osp106{camera}.ovl'
    if overlay_file.is_file():
        overlays = overlay_file.read_bytes()
        count = struct.unpack_from('<I', overlays, 4)[0]
        mask = struct.unpack('<65536H',
                             (disc / f'osp106{camera}.argb1555').read_bytes())
        for index in range(count):
            x, y, width, height, u, v, depth, _flags = struct.unpack_from(
                '<hhHHHHHH', overlays, 8 + index * 16)
            inverse_depth = 1 / (depth * 16) if depth else 1 / 550
            for sy in range(max(0, y * 2), min(480, (y + height) * 2)):
                for sx in range(max(0, x * 2), min(640, (x + width) * 2)):
                    if inverse_depth <= depth_buffer[sy * 640 + sx]:
                        continue
                    tx = u + (sx // 2 - x)
                    ty = v + (sy // 2 - y)
                    color = mask[ty * 256 + tx]
                    if color & 0x8000:
                        output[sx, sy] = argb1555(color)
    image.save(target)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('disc', type=Path)
    parser.add_argument('scenario', type=int, choices=(0, 1))
    parser.add_argument('target', type=Path)
    parser.add_argument('--frame', type=int, default=0)
    arguments = parser.parse_args()
    render(arguments.disc, arguments.scenario, arguments.frame,
           arguments.target)
