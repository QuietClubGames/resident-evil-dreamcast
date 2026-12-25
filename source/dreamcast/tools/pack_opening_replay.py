#!/usr/bin/env python3
"""Merge the PC decomp's frame-aligned room state and joint poses.

The output is a compact *result* of executing ROOM106x's real event VM,
not a guessed camera timetable or a stream of pre-rendered triangles.
"""

import argparse
import csv
import struct
from pathlib import Path


POSE_HEADER = struct.Struct('<4sI')
POSE_FRAME = struct.Struct('<IBBBB')
MATRIX_SIZE = 32  # PSYQ MATRIX: 9 int16, pad, 3 int32.
JOINTS_PER_ACTOR = 15
ACTORS = 3
HEADER = struct.Struct('<4sIIII')
FRAME_PREFIX = struct.Struct('<BBhBBhh6xQ')
ACTOR_POSITION = struct.Struct('<iiih2x')
FRAME_SIZE = (FRAME_PREFIX.size + ACTORS * ACTOR_POSITION.size +
              ACTORS * JOINTS_PER_ACTOR * MATRIX_SIZE)


def read_poses(path: Path):
    data = path.read_bytes()
    if len(data) < POSE_HEADER.size or POSE_HEADER.unpack_from(data) != (b'REPS', 1):
        raise ValueError('unsupported or truncated pose capture')
    offset = POSE_HEADER.size
    while offset < len(data):
        if offset + POSE_FRAME.size > len(data):
            raise ValueError('truncated pose frame header')
        engine_frame, camera, character, sprite_count, visible = POSE_FRAME.unpack_from(data, offset)
        offset += POSE_FRAME.size
        if sprite_count > 64 or offset + sprite_count > len(data):
            raise ValueError('invalid pose sprite count')
        sprite_mask = sum((data[offset + i] != 0) << i
                          for i in range(sprite_count))
        offset += sprite_count
        matrices = bytearray()
        for _ in range(ACTORS):
            if offset >= len(data):
                raise ValueError('truncated actor pose')
            count = data[offset]
            offset += 1
            if count != JOINTS_PER_ACTOR:
                raise ValueError(f'expected {JOINTS_PER_ACTOR} joints, got {count}')
            size = count * MATRIX_SIZE
            if offset + size > len(data):
                raise ValueError('truncated joint matrices')
            matrices.extend(data[offset:offset + size])
            offset += size
        yield engine_frame, camera, character, visible, sprite_count, sprite_mask, matrices


def read_states(path: Path, character: int):
    with path.open(newline='', encoding='utf-8') as stream:
        reader = csv.DictReader(stream)
        previous = -1
        finished = False
        for row in reader:
            if row['update'] == 'END':
                finished = True
                break
            update = int(row['update'])
            if update != previous + 1:
                raise ValueError('missing or duplicate event update')
            previous = update
            if int(row['character']) != character:
                raise ValueError('wrong character in event trace')
            yield row
        if not finished:
            raise ValueError('event trace lacks room-handoff marker')


def read_sfx(path: Path, frame_count: int) -> dict[int, list[int]]:
    cues = {}
    with path.open(newline='', encoding='utf-8') as stream:
        for row in csv.DictReader(stream):
            update = int(row['update'])
            sound_id = int(row['sound_id'])
            if not 0 <= update < frame_count or not 0 <= sound_id < 48:
                raise ValueError('PC opening SFX cue outside replay bounds')
            cues.setdefault(update, []).append(sound_id)
            if len(cues[update]) > 2:
                raise ValueError(f'more than two PC SFX on update {update}')
    return cues


def pack(trace: Path, poses: Path, target: Path, character: int,
         sfx: Path | None = None) -> int:
    states = list(read_states(trace, character))
    frames = list(read_poses(poses))
    if len(states) != len(frames):
        raise ValueError(f'event/pose frame count differs: {len(states)} vs {len(frames)}')
    sfx_cues = read_sfx(sfx, len(states)) if sfx else {}
    payload = bytearray()
    for index, (row, pose) in enumerate(zip(states, frames)):
        engine_frame, camera, pose_character, visible, sprite_count, sprite_mask, matrices = pose
        if (int(row['engine_frame']) != engine_frame or
                int(row['camera']) != camera or pose_character != character):
            raise ValueError(f'event/pose mismatch at update {index}')
        cue = int(row['voice_cue'])
        if not -2 <= cue <= 255:
            raise ValueError(f'unsupported voice cue at update {index}')
        voice_active = int(row['voice'])
        if voice_active not in (0, 1):
            raise ValueError(f'invalid PC voice state at update {index}')
        sound_cues = sfx_cues.get(index, ())
        payload.extend(FRAME_PREFIX.pack(camera, visible, cue,
                                         sprite_count, voice_active,
                                         sound_cues[0] if sound_cues else -1,
                                         sound_cues[1] if len(sound_cues) > 1
                                         else -1, sprite_mask))
        for actor in ('player', 'npc0', 'npc1'):
            payload.extend(ACTOR_POSITION.pack(
                int(row[f'{actor}_x']), int(row[f'{actor}_y']),
                int(row[f'{actor}_z']), int(row[f'{actor}_yaw'])))
        payload.extend(matrices)
    target.write_bytes(HEADER.pack(b'RPLY', 4, character, len(states), FRAME_SIZE)
                       + payload)
    return len(states)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('trace', type=Path)
    parser.add_argument('poses', type=Path)
    parser.add_argument('target', type=Path)
    parser.add_argument('character', type=int, choices=(0, 1))
    parser.add_argument('--sfx', type=Path,
                        help='PC-captured PlayEntitySnd calls, update-aligned')
    args = parser.parse_args()
    print(f'{pack(args.trace, args.poses, args.target, args.character, args.sfx)} verified frames')
