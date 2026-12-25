"""Deadly Silence's Rebirth additions to the rooms, for REBIRTH MODE.

    rebirth_rooms.py ROM OVERRIDES_USA          (writes Data/REBIRTH.BIN)
    rebirth_rooms.py ROM --list                 (prints what it would keep)

Deadly Silence's rooms (data/cpac_stageN.bin block 2, read with cart.py) are
the Director's Cut's Arrange rooms - Rebirth is the Director's Cut's Arrange
bit, bank 5 selector 0x2E (our MSF2_ARRANGE) - with the DS's own additions
written in two commands of its own: 0x55, which runs enemy_set's handler
(command table 0x2122834 entry 0x55 = entry 0x1B = 0x20b2c04), and 0x56, which
runs item_model_set's (= entry 0x18, 0x20b2cf0). REBIRTH MODE plays our Arrange
rooms, so what it needs from the DS is only those additions, each under the
same if/else conditions the DS puts round it.
(Since 1 Dec 2026 eighteen rooms are not Arrange's own but the Director's Cut's
normal rooms or the PC's, as on the DS - rebirth_views.py. What this file
keeps does not depend on our room.)

For every room record this keeps, from its initialization script, the 0x55
lines (0x56 and the touch screens come with the puzzles) and the if/else
structure enclosing them with their condition commands; everything else is
dropped and the if/else lengths are recomputed (cmd_if / cmd_else / cmd_end_if:
an if-part ends with end_if, or with an else whose length counts from itself
and whose part has no end_if). 0x55 is written as 0x1B, the
command it is on the DS. The result runs after the room's own start-up script
(RoomInit.cpp, Rebirth_RoomPlace).

The rooms' own enemies come from the DS too (17 Nov 2026, the owner's word).
The DS did not leave the Arrange rooms' enemy_set commands (0x1B) alone:
many stand somewhere else, face another way or have another behaviour (the
gallery's crows sit about 100 units from the PC's perches), and in many rooms
Rebirth's branch sets other enemies than the room's own. So every 0x1B of an
enemy (kinds under 0x20) is kept as well, under its conditions, and in
REBIRTH MODE the game skips our rooms' own enemy_set commands for enemies
while the start-up script runs (CmdFunctions.cpp cmd_enemy_set). The people
(kinds 0x20 on) stay our rooms': their commands carry values of the DS's own.

Records: DS stage N is our stage N-1; record 0 is Chris's, 1 Jill's (a room
with one record serves both). DS stages 8 and 9 hold the four rooms the DS
plays as the Director's Cut's Arrange versions (wardrobe 112, bathroom 113,
closet 11C, terrace 212): those records stand for stage 1/2's in Rebirth.

REBIRTH.BIN: "RBR1", u32 count, then count x {u8 stage, u8 room, u8 who
(0 Chris, 1 Jill, 2 both), u8 0, u32 offset, u32 size}, then the scripts -
each a run_command_functions block chain (u16 size including itself, commands,
... u16 0).
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', '..', '..', 'tools'))
from cart import Cart, Pack                                    # noqa: E402
import mine_room_scd as M                                      # noqa: E402

COND = {0x04, 0x06, 0x07, 0x10, 0x11, 0x1A, 0x1D, 0x22, 0x36, 0x38, 0x3C, 0x3F, 0x50, 0x54}
KEEP = {0x55}
AS = {0x55: 0x1B}
SECOND_COPY = {8: 1, 9: 2}
# Kind 0x19 is Deadly Silence's name for the PC's small shark: its enemy set
# (0x2055790) turns a Neptune (0x0B) whose behaviour has bit 1 (the PC's small
# variant, Neptune.cpp) into 0x19, which has the Neptune's code (kind table
# 0x211d024: 0x2042c3c) with a model of its own (em0b01), as the DS does not
# shrink models the way the PC does. Its added ones are written back as 0x0B.
# Zombie behaviour 15 is the DS's running zombie, ported in Zombie.cpp.
KIND_AS = {0x19: 0x0B}


def records(rom):
    """{(ds_stage, room): [record bytes, ...]}"""
    cart = Cart(rom)
    out = {}
    for s in '123456789':
        p = Pack(cart.file('data/cpac_stage%s.bin' % s))
        idx = p.entry(2, 0)
        n = len(p.blocks[2])
        starts = [(r, b) for r, b in enumerate(idx) if b]
        for k, (r, b) in enumerate(starts):
            end = starts[k + 1][1] if k + 1 < len(starts) else n
            out[(int(s), r)] = [p.entry(2, i) for i in range(b, end)]
    return out


# Commands whose length depends on an operand (tools/rdt_event_editor.html,
# SCD_VLEN_TOTAL, from CmdFunctions.cpp): total length including the opcode.
VLEN = {
    0x17: lambda a: 10 if a[3] <= 3 else 6,
    0x28: lambda a: 8 if a[2] == 1 else (4 if a[2] in (6, 8) else 6),
    0x33: lambda a: {0: 2, 1: 4, 3: 4, 4: 2, 5: 4, 6: 2, 7: 2, 8: 4, 9: 4, 10: 4}.get(a[0], 2),
}


# Commands whose length on the DS differs from the PC's (read from the DS
# handler's advance of the script pointer 0x213daa8): 0x46 (0x20b3c84) adds 0x2c.
DS_LEN = {0x46: 0x2c}


def width(data, at):
    op = data[at]
    if op in DS_LEN:
        return DS_LEN[op]
    if op in VLEN:
        return VLEN[op](data[at + 1:at + 8])
    if op not in M.CMDS or M.CMDS[op][1] is None:
        raise ValueError('unknown command %02x at %#x' % (op, at))
    return 1 + M.CMDS[op][1]


def parse(data, at, end):
    """Commands from at to end as a tree: ('cmd', bytes) / ('if', conds, body, else_body)."""
    out = []
    while at < end:
        op = data[at]
        if op == 0x01:
            region = at + 2 + data[at + 1]
            at += 2
            conds = []
            while data[at] in COND:
                w = width(data, at)
                conds.append(data[at:at + w])
                at += w
            if data[region - 2] not in (0x02, 0x03):
                raise ValueError('if at %#x: no end_if/else at its end' % (at - 2))
            # cmd_if pushes region (where a false condition resumes); the if-part
            # ends with end_if, which pops it, or with else, which pops it and
            # skips its K bytes counted from the else itself (cmd_else) - the
            # else-part has no end_if of its own.
            if data[region - 2] == 0x02:
                body = parse(data, at, region - 2)
                else_end = region - 2 + data[region - 1]
                else_body = parse(data, region, else_end)
                out.append(('if', conds, body, else_body))
                at = else_end
            else:
                body = parse(data, at, region - 2)              # end_if is the last 2 bytes
                out.append(('if', conds, body, None))
                at = region
        elif op == 0x00:
            at += 1
        else:
            w = width(data, at)
            out.append(('cmd', data[at:at + w]))
            at += w
    return out


def tested_room_flags(tree):
    """The room flags (bank 4, SysFlags) the conditions of a kept tree test."""
    out = set()
    for node in tree:
        conds = [node[1]] if node[0] == 'cmd' else node[1]
        for c in conds:
            if c[0] == 0x04 and c[1] == 4:
                out.add(c[2])
        if node[0] == 'if':
            out |= tested_room_flags(node[2])
            if node[3]:
                out |= tested_room_flags(node[3])
    return out


def reduce(tree, room_flags=frozenset()):
    """Keep the kept commands, the ifs round them, and any condition command
    standing before one in the same run (a false one stops the run there).
    Also the DS's own sets and clears (0x05) of the room flags (bank 4) in
    room_flags - flags the kept conditions test: the DS sets them in the same
    script before testing them (406 sets 0x1F, then places its spider only
    while 0x1F is set), and our rooms' own scripts do not."""
    out = []
    pending = []
    for node in tree:
        if node[0] == 'cmd':
            if node[1][0] == 0x05 and node[1][1] == 4 and node[1][2] in room_flags:
                out += pending
                pending = []
                out.append(('cmd', bytes(node[1])))
            elif node[1][0] in KEEP or (node[1][0] == 0x1B and node[1][1] < 0x20):
                c = bytearray(node[1])
                if c[0] in (0x55, 0x1B):
                    c[1] = KIND_AS.get(c[1], c[1])
                c[0] = AS.get(c[0], c[0])
                out += pending
                pending = []
                out.append(('cmd', bytes(c)))
            elif node[1][0] in COND:
                pending.append(node)
        else:
            _, conds, body, else_body = node
            body = reduce(body, room_flags)
            else_body = reduce(else_body, room_flags) if else_body is not None else []
            if body or else_body:
                out += pending
                pending = []
                out.append(('if', conds, body, else_body or None))
    return out


def emit(tree):
    b = bytearray()
    for node in tree:
        if node[0] == 'cmd':
            b += node[1]
            continue
        _, conds, body, else_body = node
        inner = b''.join(conds) + emit(body)
        if else_body is not None:
            # the else pops the if and skips its part, counted from itself
            # (cmd_else): no end_if after the part
            tail = emit(else_body)
            assert len(tail) + 2 < 256
            b += bytes([0x01, len(inner) + 2]) + inner + bytes([0x02, len(tail) + 2]) + tail
        else:
            b += bytes([0x01, len(inner) + 2]) + inner + b'\x03\x00'
        assert len(inner) + 2 < 256
    return bytes(b)


def check_block(b, start, end):
    """Run a kept block by run_command_functions' rules (cmd_if pushes where a
    failing condition resumes; a failing condition pops and resumes there;
    cmd_else pops and skips its count from itself; cmd_end_if pops), once
    with every condition true and once with each false: every path must stay
    on command boundaries and end with nothing on the stack."""
    bounds = set()
    at = start
    while at < end:
        bounds.add(at)
        at += 2 if b[at] in (0x01, 0x02, 0x03) else width(b, at)
    if at != end:
        raise ValueError('block does not end on a command')
    bounds.add(end)
    conds = [a for a in bounds if a < end and b[a] in COND]
    for fail in [None] + conds:
        at, stack = start, []
        while at < end:
            if at not in bounds:
                raise ValueError('jump into a command at %#x' % at)
            op = b[at]
            if op == 0x01:
                stack.append(at + 2 + b[at + 1]); at += 2
            elif op == 0x02:
                stack.pop(); at += b[at + 1]
            elif op == 0x03:
                stack.pop(); at += 2
            elif op in COND and at == fail:
                at = stack.pop()
            else:
                at += width(b, at)
        if at != end or stack:
            raise ValueError('path (failing %s) ends at %#x with %d on the stack' % (fail, at, len(stack)))


def room_script(rec):
    """The kept part of a record's initialization script as a block chain, or None."""
    if len(rec) < 0x68:
        return None                                 # an empty pack entry
    at = struct.unpack_from('<I', rec, 0x58)[0]
    chain = bytearray()
    while True:
        size = struct.unpack_from('<H', rec, at)[0]
        if size == 0:
            break
        tree = parse(rec, at + 2, at + size)
        flags = frozenset()
        while True:                                 # a kept set's own ifs may test more
            more = frozenset(tested_room_flags(reduce(tree, flags)))
            if more <= flags:
                break
            flags |= more
        kept = emit(reduce(tree, flags))
        if kept:
            check_block(kept, 0, len(kept))
            kept += b'\x00' * (len(kept) & 1)
            chain += struct.pack('<H', len(kept) + 2) + kept
        at += size
    if not chain:
        return None
    return bytes(chain) + b'\x00\x00'


def build(rom):
    recs = records(rom)
    entries = []
    for (s, r), lst in sorted(recs.items()):
        if s in (1, 2) and (s + 7, r) in recs:
            continue                                # the stage 8/9 copy stands for it
        stage = SECOND_COPY.get(s, s) - 1
        try:
            scripts = [room_script(x) for x in lst]
        except ValueError as e:
            raise ValueError('DS room %d%02X: %s' % (s, r, e))
        if len(scripts) == 2 and scripts[0] == scripts[1]:
            scripts = [scripts[0]]
        for who, sc in enumerate(scripts):
            if sc:
                entries.append((stage, r, 2 if len(scripts) == 1 else who, sc))
    return entries


def main():
    rom = sys.argv[1]
    entries = build(rom)
    if sys.argv[2] == '--list':
        for stage, room, who, sc in entries:
            print('stage %d room %02X %-5s %4d bytes  %s' % (stage, room, ('Chris', 'Jill', 'both')[who],
                                                           len(sc), sc.hex(' ')))
        return
    head = b'RBR1' + struct.pack('<I', len(entries))
    table = b''
    blobs = b''
    base = len(head) + 12 * len(entries)
    for stage, room, who, sc in entries:
        table += struct.pack('<BBBBII', stage, room, who, 0, base + len(blobs), len(sc))
        blobs += sc
        blobs += b'\x00' * (-len(blobs) & 3)
    out = os.path.join(sys.argv[2], 'Data', 'REBIRTH.BIN')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, 'wb') as f:
        f.write(head + table + blobs)
    print('%s: %d room scripts, %d bytes' % (out, len(entries), len(head + table + blobs)))


if __name__ == '__main__':
    main()
