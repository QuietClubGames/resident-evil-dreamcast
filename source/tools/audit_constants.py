#!/usr/bin/env python3
"""
audit_constants.py - find numbers in the decompiled code that the original
function does not have.

    python3 tools/audit_constants.py [--exe ResidentEvil.exe] [--min N] [FILE...]

Default files: src/game/entities/*.cpp. Default exe: assets/ResidentEvil.exe.

For each function whose original address is given beside it or in the comment
block just above it (a line naming the function, else the block's first
address), every number literal in its body is looked for among the original
function's operands - immediates, memory displacements and the values of
constants it reads from the data sections (ints, floats, doubles) - and those
of any other original address its body's comments name (pieces the decomp
wrote inline). A literal is accepted as its negation, complement, one off (a
comparison the compiler turned round), a shift count, a byte of a bit test, a
negative stored in 16 or 8 bits, a multiplier built from shifts and LEA, or -
added to a byte pointer - an offset reached in two steps. The rest are
reported. It catches the bug Yawn had (commit 7bf1f02): 0x101 in the decomp
where the original has 0x00010001.

Most reports are still not bugs - constants folded together, safety checks
the decomp added, indices into tables - so read each against the disassembly.
Port-only code (#ifdef RE1DC_DIRECT_OPENING_TEST) is left out, and so are
literals below --min (default 9).

The original function is every instruction reachable from its address by its
jumps (switch tables too); a jump to another known function - a call target
in .text, or an address the sources name - is a tail call and not followed.
"""
import argparse
import glob
import os
import re
import struct
import sys

import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from capstone.x86 import X86_OP_IMM, X86_OP_MEM

PROJECT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEXT_LO, TEXT_HI = 0x401000, 0x4AF000
ADDR = re.compile(r'0x00(4[0-9a-fA-F]{5})\b')


class Original:
    def __init__(self, path):
        pe = pefile.PE(path, fast_load=True)
        self.base = pe.OPTIONAL_HEADER.ImageBase
        self.image = pe.get_memory_mapped_image()
        self.md = Cs(CS_ARCH_X86, CS_MODE_32)
        self.md.detail = True
        self.md.skipdata = True
        self.starts = set()
        text = self.image[TEXT_LO - self.base:TEXT_HI - self.base]
        # call rel32 targets: a cheap, good-enough list of function starts
        for m in re.finditer(b'\xe8', text):
            at = TEXT_LO + m.start()
            rel = struct.unpack_from('<i', text, m.start() + 1)[0] if m.start() + 5 <= len(text) else 0
            target = at + 5 + rel
            if TEXT_LO <= target < TEXT_HI and self.looks_like_start(target):
                self.starts.add(target)

    def looks_like_start(self, va):
        before = self.image[va - self.base - 1]
        return before in (0xCC, 0xC3, 0x90) or (va & 15) == 0

    def read(self, va, n):
        off = va - self.base
        if off < 0 or off + n > len(self.image):
            return None
        return self.image[off:off + n]

    def reachable(self, start, others):
        """The function's instructions, found by following its jumps from
        `start`; a jump to another known function is a tail call."""
        seen = {}
        todo = [start]
        lo, hi = start - 0x4000, start + 0x4000
        while todo:
            at = todo.pop()
            while lo <= at < hi and at not in seen:
                code = self.read(at, 16)
                insn = next(self.md.disasm(code, at), None) if code else None
                if insn is None or insn.id == 0:
                    break
                seen[at] = insn
                m = insn.mnemonic
                if m.startswith('ret') or m == 'int3' or m == 'hlt':
                    break
                if m.startswith('j'):
                    op = insn.operands[0]
                    if op.type == X86_OP_IMM:
                        if op.imm not in others or op.imm == start:
                            todo.append(op.imm)
                    elif op.type == X86_OP_MEM and op.mem.base == 0 and op.mem.scale == 4:
                        # a switch's jump table
                        for k in range(256):
                            b = self.read(op.mem.disp + 4 * k, 4)
                            t = struct.unpack('<I', b)[0] if b else 0
                            if not (lo <= t < hi):
                                break
                            todo.append(t)
                    if m == 'jmp':
                        break
                at += insn.size
        return [seen[a] for a in sorted(seen)]

    def values(self, start, others):
        """Every number the function at `start` uses, and its size in bytes."""
        out = set()
        adds, disps = set(), set()
        insns = self.reachable(start, others)
        for insn in insns:
            if insn.mnemonic in ('add', 'sub', 'lea') and len(insn.operands) == 2:
                op = insn.operands[1]
                if op.type == X86_OP_IMM:
                    adds.add(op.imm if insn.mnemonic == 'add' else -op.imm)
                elif op.type == X86_OP_MEM and insn.mnemonic == 'lea':
                    adds.add(op.mem.disp)
            for op in insn.operands:
                if op.type == X86_OP_IMM:
                    v = op.imm & 0xFFFFFFFF
                    out.update((v, v & 0xFFFF, v & 0xFF))
                    if op.imm >= 0x401000:
                        self.constant(op.imm, out)
                elif op.type == X86_OP_MEM:
                    d = op.mem.disp & 0xFFFFFFFF
                    out.update((d, d & 0xFFFF, op.mem.scale))
                    disps.add(op.mem.disp)
                    if op.mem.base == 0 and op.mem.index == 0:
                        self.constant(d, out)
        # an offset split in two: a pointer moved along, then a displacement
        sums = set()
        adds = {a for a in adds if a and abs(a) < 0x10000}
        disps = {d for d in disps if d and abs(d) < 0x10000}
        pairs = adds | {a + b for a in adds for b in adds}
        for a in pairs:
            sums.add(a & 0xFFFFFFFF)
            for d in disps:
                sums.add((a + d) & 0xFFFFFFFF)
        size = (insns[-1].address + insns[-1].size - insns[0].address) if insns else 0
        return out, sums, size

    def constant(self, va, out):
        """A constant in the data the function reads: as int, float, double."""
        b = self.read(va, 8)
        if b is None or va < TEXT_HI:
            return
        i = struct.unpack_from('<I', b)[0]
        out.add(i)
        out.add(i & 0xFFFF)
        out.add(('f', round(struct.unpack_from('<f', b)[0], 4)))
        out.add(('f', round(struct.unpack_from('<d', b)[0], 4)))


def strip(text):
    """Comments and strings blanked (lines kept), port-only blocks blanked."""
    out = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if text.startswith('//', i):
            j = text.find('\n', i)
            j = n if j < 0 else j
            out.append(' ' * (j - i))
            i = j
        elif text.startswith('/*', i):
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r'[^\n]', ' ', text[i:j]))
            i = j
        elif c in '"\'':
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == '\\' else 1
            out.append(' ' * (j + 1 - i))
            i = j + 1
        else:
            out.append(c)
            i += 1
    lines = ''.join(out).split('\n')
    # #ifdef RE1DC_DIRECT_OPENING_TEST ... (#else keeps the PC side) #endif
    depth = []
    for k, line in enumerate(lines):
        s = line.strip()
        if s.startswith('#if'):
            depth.append('port' if re.match(r'#\s*if(def)?\s+.*RE1DC_', s) and '!' not in s else 'other')
            lines[k] = ''
            continue
        if s.startswith('#else') and depth:
            depth[-1] = {'port': 'pc', 'pc': 'port'}.get(depth[-1], depth[-1])
            lines[k] = ''
            continue
        if s.startswith('#endif') and depth:
            depth.pop()
            lines[k] = ''
            continue
        if 'port' in depth or s.startswith('#'):
            lines[k] = ''
    return lines


FUNC = re.compile(r'^[A-Za-z_][\w\s\*&:<>,]*?\b([A-Za-z_]\w*)\s*\([^;{}]*\)\s*(const)?\s*(//.*)?$')


def functions(path):
    """(name, address, first line, body lines) for each function with an address."""
    raw = open(path, encoding='utf-8', errors='replace').read().split('\n')
    code = strip('\n'.join(raw))
    k = 0
    while k < len(code):
        m = FUNC.match(raw[k]) if not raw[k].startswith((' ', '\t', '#', '/', '}')) else None
        if not m or m.group(1) in ('if', 'while', 'for', 'switch', 'return'):
            k += 1
            continue
        # body: the next '{' at the start of a line or ending this one
        j = k
        while j < len(code) and '{' not in code[j] and ';' not in code[j]:
            j += 1
        if j >= len(code) or ';' in code[j].split('{')[0]:
            k += 1
            continue
        depth = 0
        end = j
        for end in range(j, len(code)):
            depth += code[end].count('{') - code[end].count('}')
            if depth <= 0 and '}' in code[end]:
                break
        address = None
        found = ADDR.findall(raw[k])
        if found:
            address = int(found[0], 16)
        else:
            # the comment block just above: a line naming the function, else
            # the block's first address (its heading); further up, only a
            # line naming the function
            a = k - 1
            block = []
            while a >= 0 and raw[a].lstrip().startswith(('//', '/*', '*')):
                block.insert(0, raw[a])
                a -= 1
            above = raw[max(0, k - 40):k]
            named = [l for l in block if re.search(r'%s' % m.group(1), l) and ADDR.search(l)]
            named = named or [l for l in above if re.search(r'%s' % m.group(1), l) and ADDR.search(l)]
            pick = named or [l for l in block if ADDR.search(l)]
            if pick:
                address = int(ADDR.findall(pick[0])[0], 16)
        if address is not None:
            # original addresses the body's comments name: pieces written inline
            inline = {int(h, 16) for l in raw[j:end + 1] for h in ADDR.findall(l)}
            yield m.group(1), address, k + 1, list(enumerate(code[j:end + 1], j + 1)), inline
        k = end + 1


NUM = re.compile(r'(?<![\w.])(-\s*)?(0[xX][0-9a-fA-F]+|\d+\.\d*(?:[eE][-+]?\d+)?[fF]?|\d+)[uUlL]*(?![\w.])')


def literals(body):
    for line, text in body:
        for m in NUM.finditer(text):
            # beside a '*': a multiplier
            if text[:m.start()].rstrip().endswith('>>') and m.group(0).strip() == '31':
                continue                                # a sign: cdq or sar 31
            mult = text[:m.start()].rstrip().endswith('*') or text[m.end():].lstrip().startswith('*')
            # added to a byte pointer: an offset
            offset = bool(re.search(r'char\s*\*\s*\)\s*\(?[\w>.\-\[\]]*\)?\s*[-+]\s*$', text[:m.start()]))
            neg = bool(m.group(1))
            s = m.group(2)
            if '.' in s:
                v = float(s.rstrip('fF'))
                yield line, m.group(0).strip(), ('f', round(-v if neg else v, 4)), mult, offset
            else:
                v = int(s, 0)
                yield line, m.group(0).strip(), (-v if neg else v), mult, offset


def shifts_and_adds(v):
    """A multiplier the compiler can build from shifts, LEA (x3, x5, x9) and
    one subtraction (x(2^k - 1))."""
    v = abs(v)
    if v == 0:
        return False
    while v % 2 == 0:
        v //= 2
    for f in (9, 5, 3):
        while v % f == 0:
            v //= f
    return v == 1 or (v + 1) & v == 0 or (v - 1) & (v - 2) == 0


def known(v, values, multiplier=False):
    if multiplier and not isinstance(v, tuple) and shifts_and_adds(v):
        return True
    if isinstance(v, tuple):
        return v in values or ('f', round(-v[1], 4)) in values
    if v in (0xFF, 0xFFFF, 0xFFFFFFFF):
        return True                                 # a zero-extending load
    candidates = {v, -v, v - 1, v + 1, ~v, -v - 1, -v + 1}
    if v > 0 and v & (v - 1) == 0:
        candidates.add(v.bit_length() - 1)          # a multiply done as a shift
    # a bit test on one byte of a word: 0x800 as 0x08 on its second byte
    u = v & 0xFFFFFFFF
    for shift in (8, 16, 24):
        if u and u & ((1 << shift) - 1) == 0:
            candidates.add(u >> shift)
    for c in candidates:
        if (c & 0xFFFFFFFF) in values or c in values:
            return True
        # a negative number stored in a 16- or 8-bit field
        if c < 0 and ((c & 0xFFFF) in values or (-0x80 <= c and (c & 0xFF) in values)):
            return True
    return False


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[1])
    ap.add_argument('--exe', default=os.path.join(PROJECT_DIR, 'assets', 'ResidentEvil.exe'))
    ap.add_argument('--min', type=int, default=9)
    ap.add_argument('files', nargs='*')
    args = ap.parse_args()
    files = args.files or sorted(glob.glob(os.path.join(PROJECT_DIR, 'src', 'game', 'entities', '*.cpp')))
    exe = Original(args.exe)
    found = []
    for path in files:
        found += [(path,) + f for f in functions(path)]
    named = {f[2] for f in found if TEXT_LO <= f[2] < TEXT_HI}
    others = exe.starts | named
    total = reports = 0
    for path, name, address, line, body, inline in found:
        if not (TEXT_LO <= address < TEXT_HI):
            continue
        values, sums, size = exe.values(address, others)
        for piece in inline - {address}:
            if TEXT_LO <= piece < TEXT_HI:
                more, more_sums, _ = exe.values(piece, others - {piece})
                values |= more
                sums |= more_sums
        total += 1
        missing = []
        for at, text, v, mult, offset in literals(body):
            if not isinstance(v, tuple) and abs(v) < args.min:
                continue
            if isinstance(v, tuple) and v[1] in (0.0, 1.0, -1.0, 0.5, 2.0):
                continue
            if not known(v, values, mult) and not (offset and (v & 0xFFFFFFFF) in sums):
                missing.append((at, text))
        if missing:
            reports += 1
            rel = os.path.relpath(path, PROJECT_DIR)
            print('%s:%d %s (0x%08x, %d bytes)' % (rel, line, name, address, size))
            for at, text in missing:
                print('    line %d: %s' % (at, text))
    print('%d functions checked, %d with numbers the original does not have' % (total, reports), file=sys.stderr)


if __name__ == '__main__':
    main()
