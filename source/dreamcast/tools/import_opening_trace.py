#!/usr/bin/env python3
"""Pack a PC-engine ROOM106 opening trace into bounded Dreamcast replay state.

The input is produced by RoomEvents.cpp with its opt-in opening recorder. No
camera or actor timing is inferred from a linear scan of the RDT bytecode.
"""

import argparse
import csv
import struct
from pathlib import Path


ACTOR_FIELDS = ('x', 'y', 'z', 'yaw', 'anim', 'frame')
RECORD = struct.Struct('<BBH' + 'iiihBB' * 3)
HEADER = struct.Struct('<4sIII')


def actor(row, prefix):
    values = [int(row[f'{prefix}_{field}']) for field in ACTOR_FIELDS]
    if any(not -32768 <= value <= 32767 for value in values[3:4]):
        raise ValueError(f'{prefix}: yaw exceeds signed 16-bit range')
    if any(not 0 <= value <= 255 for value in values[4:]):
        raise ValueError(f'{prefix}: invalid animation ID/frame')
    return values


def pack_trace(source: Path, target: Path, character: int) -> int:
    records = bytearray()
    started = False
    last_update = None
    finished = False
    with source.open(newline='', encoding='utf-8') as stream:
        for row in csv.DictReader(stream):
            if row['update'] == 'END':
                if started:
                    finished = True
                break
            update = int(row['update'])
            if last_update is not None and update != last_update + 1:
                raise ValueError('opening trace has a missing or duplicate update')
            last_update = update
            if int(row['character']) != character:
                raise ValueError('trace contains the wrong selected character')
            active = int(row['events'])
            if not started:
                if not active & 1:
                    continue
                started = True
            elif not active & 1:
                finished = True
                break
            camera = int(row['camera'])
            voice = int(row['voice'])
            if not 0 <= camera < 8 or voice not in (0, 1):
                raise ValueError('invalid camera or voice state')
            records.extend(RECORD.pack(
                camera, voice, active,
                *actor(row, 'player'), *actor(row, 'npc0'),
                *actor(row, 'npc1')))
    if not started or not finished:
        raise ValueError('trace does not contain a completed opening event')
    count = len(records) // RECORD.size
    target.write_bytes(HEADER.pack(b'REVT', 1, character, count) + records)
    return count


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('target', type=Path)
    parser.add_argument('character', type=int, choices=(0, 1))
    args = parser.parse_args()
    print(f'{pack_trace(args.source, args.target, args.character)} updates')
