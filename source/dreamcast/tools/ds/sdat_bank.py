"""Extract the waves a named SDAT bank uses, as WAV files.
usage: sdat_bank.py SDAT OUTDIR BANKNAME..."""
import struct, sys, os, wave, re
d = open(sys.argv[1], 'rb').read()
out = sys.argv[2]; os.makedirs(out, exist_ok=True)
symb_off, symb_len, info_off, info_len, fat_off, fat_len = struct.unpack_from('<6I', d, 0x10)
S = d[symb_off:]; I = d[info_off:]; F = d[fat_off:]
def names(k):
    rec = struct.unpack_from('<I', S, 8 + 4*k)[0]
    n = struct.unpack_from('<I', S, rec)[0]
    r = []
    for i in range(n):
        no = struct.unpack_from('<I', S, rec + 4 + 4*i)[0]
        r.append(S[no:S.index(b'\0', no)].decode() if no else '')
    return r
def info(k):
    rec = struct.unpack_from('<I', I, 8 + 4*k)[0]
    n = struct.unpack_from('<I', I, rec)[0]
    return [struct.unpack_from('<I', I, rec + 4 + 4*i)[0] for i in range(n)]
def fat(fid):
    off, ln = struct.unpack_from('<II', F, 12 + 16*fid)
    return d[off:off+ln]
banks = names(2); bank_info = info(2)
swar_info = info(3); swar_names = names(3)
swar_cache = {}
def swar(idx):
    if idx not in swar_cache:
        fid = struct.unpack_from('<H', I, swar_info[idx])[0]
        w = fat(fid)
        assert w[:4] == b'SWAR'
        n = struct.unpack_from('<I', w, 0x38)[0]
        offs = [struct.unpack_from('<I', w, 0x3C + 4*i)[0] for i in range(n)]
        swar_cache[idx] = (w, offs)
    return swar_cache[idx]
IMA_STEP = [7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767]
IMA_IDX = [-1,-1,-1,-1,2,4,6,8]
def swav(idx, n):
    w, offs = swar(idx)
    o = offs[n]
    typ, loop, rate, tim, lstart, llen = struct.unpack_from('<BBHHHI', w, o)
    total = (lstart + llen) * 4
    data = w[o+12:o+12+total]
    if typ == 0:
        return rate, b''.join(struct.pack('<h', (b - 256 if b > 127 else b) * 256) for b in data)
    if typ == 1:
        return rate, data
    pred, step = struct.unpack_from('<hH', data, 0); step &= 0x7F
    pcm = []
    for byte in data[4:]:
        for nib in (byte & 15, byte >> 4):
            st = IMA_STEP[step]
            diff = st >> 3
            if nib & 1: diff += st >> 2
            if nib & 2: diff += st >> 1
            if nib & 4: diff += st
            pred = max(-32768, min(32767, pred - diff if nib & 8 else pred + diff))
            step = max(0, min(88, step + IMA_IDX[nib & 7]))
            pcm.append(pred)
    return rate, struct.pack('<%dh' % len(pcm), *pcm)
for bname in sys.argv[3:]:
    bi = banks.index(bname)
    fid, unk, *wa = struct.unpack_from('<HH4H', I, bank_info[bi])
    b = fat(fid)
    assert b[:4] == b'SBNK'
    n = struct.unpack_from('<I', b, 0x38)[0]
    seen = []
    for i in range(n):
        typ, off = struct.unpack_from('<BH', b, 0x3C + 4*i)
        if typ == 0: continue
        if typ < 16:
            regs = [struct.unpack_from('<HH', b, off)]
        elif typ == 16:
            lo, hi = b[off], b[off+1]
            regs = [struct.unpack_from('<HH', b, off + 2 + 12*k + 2) for k in range(hi - lo + 1)]
        elif typ == 17:
            cnt = sum(1 for k in range(8) if b[off+k])
            regs = [struct.unpack_from('<HH', b, off + 8 + 12*k + 2) for k in range(cnt)]
        else:
            continue
        for sw, ar in regs:
            if (sw, ar) in seen: continue
            seen.append((sw, ar))
            rate, pcm = swav(wa[ar], sw)
            fn = os.path.join(out, f"{bname}_{i:02d}_{swar_names[wa[ar]]}_{sw}.wav")
            with wave.open(fn, 'wb') as o:
                o.setnchannels(1); o.setsampwidth(2); o.setframerate(rate); o.writeframes(pcm)
            print(f"{os.path.basename(fn):48s} {len(pcm)/2/rate:5.2f}s {rate}Hz")
