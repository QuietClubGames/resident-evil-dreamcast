#!/usr/bin/env python3
"""Trace linear ROOM1060/1061 event commands without inventing motion.

The frame column is a MINIMUM: voice/flag waits can extend it. The trace stops
at control flow needing the full event stack. Opcode lengths come from
RoomEvents.cpp, and SCD command widths from tools/mine_room_scd.py.
"""

import argparse
import struct
from pathlib import Path


def opening_event(data: bytes, index: int) -> tuple[int, bytes]:
    section = struct.unpack_from('<I', data, 0x68)[0]
    entry = struct.unpack_from('<I', data, section + index * 4)[0]
    if entry == 0:
        raise ValueError(f'event {index} is absent')
    start = section + entry
    if start >= len(data):
        raise ValueError(f'event {index} out of file')
    return start, data[start:]


def trace_prefix(path: Path, event_index: int, max_commands=1000) -> list[dict]:
    data = path.read_bytes()
    start, event = opening_event(data, event_index)
    cursor = 0
    state = 0
    frame = 0
    entity = 'player'
    result = []
    for _ in range(max_commands):
        op = event[cursor]
        address = start + cursor
        label = None
        width = None
        if op in (0x00, 0xFE):
            width, label = 1, 'nop'
        elif op == 0xFF:
            width, label = 1, 'end event'
        elif op == 0xF6 and event[cursor + 1] == 0xF7:
            width, label = 2, 'wait until voice/message finishes'
        elif op == 0xF7:
            width, label = 1, 'wait until voice/message finishes'
        elif op == 0xF8 and event[cursor + 1] == 0xF9:
            width = 4
            ticks = struct.unpack_from('<H', event, cursor + 2)[0]
            label = f'wait {ticks} event updates'
            frame += ticks
        elif op == 0xFC and event[cursor + 1] == 0x06 and \
                event[cursor + 6:cursor + 8] == b'\xfe\xfd':
            width = 8
            label = ('wait for SCD test ' +
                     event[cursor + 2:cursor + 6].hex(' '))
        elif state == 0 and op == 0x07:
            width = event[cursor + 1]
            label = f'execute SCD {event[cursor + 2:cursor + width].hex(" ")}'
        elif state == 0 and op == 0x06:
            width = event[cursor + 1]
            label = f'run SCD block {event[cursor + 2:cursor + width].hex(" ")}'
        elif state == 0 and op == 0x04:
            width = 3
            kind, slot = event[cursor + 1:cursor + 3]
            entity = ('player' if kind == 0 else
                      f'enemy slot {slot}' if kind == 1 else
                      f'object kind {kind} slot {slot}')
            label = f'select {entity}'
        elif state == 0 and op == 0x05:
            width = 4
            label = f'create event slot {event[cursor + 1]} script {event[cursor + 2]}'
        elif state == 0 and op == 0x09:
            width = 2
            label = f'deactivate event slot {event[cursor + 1]}'
        elif state == 0 and op == 0x01:
            width, label, state = 1, f'animate {entity}', 1
        elif state == 1 and op == 0x80:
            width, label, state = 1, f'end animation setup for {entity}', 0
        elif state == 1 and op == 0x8B:
            width, label, state = 1, f'end animation wait for {entity}', 0
        elif state == 1 and op == 0x00:
            width, label = 1, f'animation nop for {entity}'
        elif state == 1 and op == 0x82:
            width, label = 1, f'clear {entity} behavior flag'
        elif state == 1 and op == 0x83:
            width = 7
            label = f'set {entity} behavior {event[cursor + 1] & 15} with animation parameters'
        elif state == 1 and op == 0x81:
            width = 10 if event[cursor + 1] & 15 else 2
            label = f'set {entity} look-at target'
        elif state == 1 and op == 0x84:
            width = 4
            label = f'set {entity} animation {event[cursor + 1]}'
        elif state == 1 and op == 0x87:
            width = 4
            label = f'set {entity} animation flags'
        elif state == 1 and op == 0x85:
            width = 4
            label = f'set {entity} behavior/animation'
        elif state == 1 and op == 0x86:
            width = 1
            label = f'set {entity} idle'
        elif state == 1 and op == 0x88:
            width = 4
            label = f'set {entity} animation timer'
        elif state == 1 and op in (0x89, 0x8A):
            width = 2
            label = f'set {entity} animation frame'
        else:
            result.append({'offset': address, 'frame': frame,
                           'action': f'stop: opcode {op:02x} in state {state} needs full interpreter'})
            break
        if cursor + width > len(event):
            raise ValueError(f'event truncated at {address:#x}')
        result.append({'offset': address, 'frame': frame, 'action': label})
        cursor += width
        if op == 0xFF:
            break
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('room', type=Path)
    parser.add_argument('event', type=int)
    args = parser.parse_args()
    for step in trace_prefix(args.room, args.event):
        print(f'{step["offset"]:#07x}  min+{step["frame"]:03d}  {step["action"]}')
