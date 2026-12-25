#!/usr/bin/env python3
"""Host-only flat-shaded check of the baked first-frame Dreamcast geometry."""

import argparse
import struct
from pathlib import Path
from PIL import Image, ImageDraw


def unpack_rgb565(value):
    return (((value >> 11) & 31) * 255 // 31,
            ((value >> 5) & 63) * 255 // 63,
            (value & 31) * 255 // 31)


def unpack_argb1555(value):
    return (((value >> 10) & 31) * 255 // 31,
            ((value >> 5) & 31) * 255 // 31,
            (value & 31) * 255 // 31)


def unpack_psx_bgr555(value):
    return ((value & 31) * 255 // 31,
            ((value >> 5) & 31) * 255 // 31,
            ((value >> 10) & 31) * 255 // 31)


def render(disc, scenario, output, frame):
    background = (disc / 'rc1060.pix').read_bytes()
    pixels = [unpack_psx_bgr555(value) for value in
              struct.unpack('<76800H', background)]
    image = Image.new('RGB', (320, 240))
    image.putdata(pixels)
    image = image.resize((640, 480), Image.Resampling.NEAREST)
    draw = ImageDraw.Draw(image, 'RGBA')
    names = (('char10', 'em1024', 'em1021') if scenario == 0 else
             ('char11', 'em1024', 'em1022'))
    palettes = [struct.unpack('<65536H', (disc / f'{name}.argb1555').read_bytes())
                for name in names]
    shadow = struct.unpack('<1024H', (disc / 'shadow.argb4444').read_bytes())
    data = (disc / f'scene106{scenario}.tri').read_bytes()
    if data[:4] != b'RE3A':
        raise ValueError('bad preview triangle file')
    frames, count = struct.unpack_from('<II', data, 4)
    if not 0 <= frame < frames:
        raise ValueError(f'frame must be 0..{frames - 1}')
    for i in range(count):
        offset = 12 + 64 * (frame * count + i)
        texture = data[offset]
        vertices = [struct.unpack_from('<5f', data, offset + 4 + j * 20)
                    for j in range(3)]
        x, y = ((sum(v[3] for v in vertices) / 3,
                 sum(v[4] for v in vertices) / 3))
        if texture == 3:
            px = min(31, max(0, int(x * 32)))
            py = min(31, max(0, int(y * 32)))
            opacity = ((shadow[py * 32 + px] >> 12) & 15) * 17
            if opacity:
                draw.polygon([(v[0], v[1]) for v in vertices],
                             fill=(0, 0, 0, opacity))
        else:
            px = min(255, max(0, int(x * 256)))
            py = min(255, max(0, int(y * 256)))
            sample = palettes[texture][py * 256 + px]
            if sample & 0x8000:
                draw.polygon([(v[0], v[1]) for v in vertices],
                             fill=unpack_argb1555(sample) + (255,))
    image.save(output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('disc', type=Path)
    parser.add_argument('scenario', type=int, choices=(0, 1))
    parser.add_argument('output', type=Path)
    parser.add_argument('--frame', type=int, default=0)
    args = parser.parse_args()
    render(args.disc, args.scenario, args.output, args.frame)
