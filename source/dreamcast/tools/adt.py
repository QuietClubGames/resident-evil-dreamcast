#!/usr/bin/env python3
"""Decompress Capcom "ADT" files (RE2 PC .ADT pictures; on the Dreamcast also
the RDT rooms and other data).  A Python rewrite of the algorithm as
documented by Patrice Mandin's reevengi-tools (depack_adt.c, GPL): skip 4
bytes, then blocks of [16-bit symbol count] each with three canonical
Huffman tables (16 / 512 / 16 entries) and LZ77 matches into a 16 KB window.

  python3 -I adt.py IN OUT
  python3 -I adt.py --dir INDIR OUTDIR [GLOB]   # every matching file
"""
import fnmatch
import os
import sys


class Bits:
    def __init__(self, d, pos):
        self.d = d
        self.p = pos
        self.byte = 0
        self.nbit = 0

    def _next(self):
        if self.p < len(self.d):
            self.byte = self.d[self.p]
        else:
            self.byte = 0
        self.p += 1

    def bit(self):
        self.nbit -= 1
        if self.nbit < 0:
            self.nbit = 7
            self._next()
        return (self.byte >> self.nbit) & 1

    def bits(self, n):
        ormask = 0
        val = self.byte
        while n > self.nbit:
            n -= self.nbit
            am = ((1 << self.nbit) - 1) & val
            am <<= n
            self._next()
            val = self.byte
            self.nbit = 8
            ormask |= am
        self.nbit -= n
        val >>= self.nbit
        return (val & ((1 << n) - 1)) | ormask

    def gamma(self):
        z = 0
        while self.bit() == 0:
            z += 1
        v = 1
        while z > 0:
            v = self.bit() + (v << 1)
            z -= 1
        return v


class Table:
    def __init__(self, n):
        self.n = n
        self.length = [0] * n
        self.code = [0] * n
        self.tree = None

    def build(self):
        freq = [0] * 17
        for l in self.length:
            if l <= 16:
                freq[l] += 1
        tmp = [0] * 18
        for i in range(16):
            tmp[i + 2] = ((tmp[i + 1] + freq[i + 1]) << 1) & 0xffff
        for i in range(18):
            for j in range(self.n):
                if self.length[j] == i:
                    self.code[j] = tmp[i] & 0xffff
                    tmp[i] += 1
        # tree: nodes indexed n.. ; leaves are < n
        tree = {}
        root = self.n
        nxt = self.n + 1
        tree[root] = [-1, -1]
        for i in range(self.n):
            st = self.code[i]
            ln = self.length[i]
            cur = root
            for j in range(ln):
                side = 1 if (st >> (ln - j - 1)) & 1 else 0
                if j + 1 == ln:
                    tree[cur][side] = i
                    break
                if tree[cur][side] == -1:
                    tree[cur][side] = nxt
                    tree[nxt] = [-1, -1]
                    cur = nxt
                    nxt += 1
                else:
                    cur = tree[cur][side]
        self.tree = tree
        self.root = root

    def read(self, bs):
        cur = self.root
        while True:
            cur = self.tree[cur][bs.bit()]
            if cur < self.n:
                if cur < 0:
                    raise ValueError('bad code')
                return cur


def read_lengths_delta(bs, t):
    prev = 0
    for i in range(t.n):
        if bs.bit():
            t.length[i] = bs.gamma() ^ prev
        else:
            t.length[i] = prev
        prev = t.length[i]


def depack(d):
    bs = Bits(d, 4)
    t1, t2, t3 = Table(16), Table(512), Table(16)
    win = bytearray(0x4000)
    wpos = 0
    out = bytearray()
    blen = bs.bits(8) | (bs.bits(8) << 8)
    while blen > 0:
        read_lengths_delta(bs, t1)
        t1.build()
        tmp = [0] * 512
        cur = bs.bit()
        j = 0
        while j < 512:
            if cur:
                c = bs.gamma()
                for i in range(c):
                    if j + i < 512:
                        tmp[j + i] = t1.read(bs)
                j += c
                cur = 0
                continue
            c = bs.gamma()
            j += c
            cur = 1
        acc = 0
        for i in range(512):
            acc ^= tmp[i]
            t2.length[i] = acc
        t2.build()
        read_lengths_delta(bs, t3)
        t3.build()
        for _ in range(blen):
            sym = t2.read(bs)
            if sym < 256:
                out.append(sym)
                win[wpos] = sym
                wpos = (wpos + 1) & 0x3fff
            else:
                n = sym - 0xfd
                dist = t3.read(bs)
                if dist != 0:
                    nb = dist - 1
                    dist = (bs.bits(nb) & 0xffff) + (1 << nb)
                sp = (wpos - dist - 1) & 0x3fff
                for _ in range(n):
                    c = win[sp]
                    out.append(c)
                    win[wpos] = c
                    wpos = (wpos + 1) & 0x3fff
                    sp = (sp + 1) & 0x3fff
        blen = bs.bits(8) | (bs.bits(8) << 8)
    return bytes(out)


def main():
    if sys.argv[1] == '--dir':
        src, dst = sys.argv[2], sys.argv[3]
        pat = sys.argv[4] if len(sys.argv) > 4 else '*'
        os.makedirs(dst, exist_ok=True)
        for fn in sorted(os.listdir(src)):
            if not fnmatch.fnmatch(fn.upper(), pat.upper()):
                continue
            try:
                o = depack(open(os.path.join(src, fn), 'rb').read())
            except Exception as e:
                print('FAIL', fn, e)
                continue
            open(os.path.join(dst, fn), 'wb').write(o)
            print(fn, len(o))
    else:
        o = depack(open(sys.argv[1], 'rb').read())
        open(sys.argv[2], 'wb').write(o)
        print(len(o))


if __name__ == '__main__':
    main()
