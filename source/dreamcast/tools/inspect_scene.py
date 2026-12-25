#!/usr/bin/env python3
"""Validate the retail first-room cameras and EMD model geometry.

This is deliberately a data inspector, not a substitute for the game's room
script or a renderer. Offsets follow Types.h and EntityModelLoader.cpp.
"""

import argparse
import json
import struct
from pathlib import Path


def u32(data: bytes, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


def inspect_room(path: Path) -> dict:
    data = path.read_bytes()
    if len(data) < 0x94:
        raise ValueError(f"{path}: RDT header truncated")
    count = data[1]
    if not count or 0x94 + count * 0x2C > len(data):
        raise ValueError(f"{path}: invalid camera count {count}")
    cameras = []
    for index in range(count):
        offset = 0x94 + index * 0x2C
        values = struct.unpack_from("<11i", data, offset)
        cameras.append({"id": index, "from": values[2:5],
                        "to": values[5:8], "roll": values[8],
                        "fov": values[10]})
    for field in (0x60, 0x64, 0x68):
        offset = u32(data, field)
        if offset and offset >= len(data):
            raise ValueError(f"{path}: script pointer at {field:#x} out of range")
    return {"file": path.name, "bytes": len(data), "cameras": cameras,
            "init_scd": u32(data, 0x60), "frame_scd": u32(data, 0x64),
            "event_scd": u32(data, 0x68)}


def inspect_emd(path: Path) -> dict:
    data = path.read_bytes()
    size = len(data)
    if size < 32:
        raise ValueError(f"{path}: EMD truncated")
    sections = struct.unpack_from("<4I", data, size - 16)
    if not (sections[0] < sections[1] < sections[2] < sections[3]
            < size - 16):
        raise ValueError(f"{path}: invalid section offsets {sections}")
    mesh, texture = sections[2:]
    model_id, flags, count = struct.unpack_from("<3I", data, mesh)
    if count == 0 or count > 64 or mesh + 12 + 28 * count > texture:
        raise ValueError(f"{path}: invalid mesh object table")
    if u32(data, texture) != 0x10:
        raise ValueError(f"{path}: section 3 is not a TIM texture")
    tim_flags = u32(data, texture + 4)
    if tim_flags & 7 not in (0, 1, 2):
        raise ValueError(f"{path}: unsupported TIM depth {tim_flags:#x}")
    object_base = mesh + 12
    total_vertices = total_triangles = 0
    for index in range(count):
        record = struct.unpack_from("<7I", data, object_base + 28 * index)
        vertex_offset, vertex_count, normal_offset, normal_count = record[:4]
        triangle_offset, triangle_count = record[4:6]
        if (object_base + vertex_offset + vertex_count * 8 > texture or
            object_base + normal_offset + normal_count * 8 > texture or
            object_base + triangle_offset + triangle_count * 28 > texture):
            raise ValueError(f"{path}: object {index} exceeds mesh section")
        for triangle in range(triangle_count):
            primitive = object_base + triangle_offset + triangle * 28
            if u32(data, primitive) != 0x34000609:
                raise ValueError(f"{path}: object {index} has unknown primitive")
            for corner in range(3):
                normal_id, vertex_id = struct.unpack_from(
                    "<HH", data, primitive + 16 + corner * 4)
                if normal_id >= normal_count or vertex_id >= vertex_count:
                    raise ValueError(f"{path}: object {index} index out of range")
        total_vertices += vertex_count
        total_triangles += triangle_count
    return {"file": path.name, "bytes": size, "sections": sections,
            "model_id": model_id, "model_flags": flags,
            "objects": count, "vertices": total_vertices,
            "triangles": total_triangles, "tim_flags": tim_flags}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("disc", type=Path, help="prepared Dreamcast disc folder")
    args = parser.parse_args()
    disc = args.disc
    report = {"rooms": [inspect_room(disc / f"room106{i}.rdt")
                        for i in (0, 1)],
              "models": [inspect_emd(disc / f"{name}.emd") for name in
                         ("char10", "char11", "char12", "char13", "em1020",
                          "em1021", "em1022", "em1024")]}
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
