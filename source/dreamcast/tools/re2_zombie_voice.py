#!/usr/bin/env python3
"""The zombie technician's voice: RE2 Dreamcast's four female zombie clips.

    re2_zombie_voice.py RE2_DISC1 SOUND_DIR

RE2_DISC1 is Resident Evil 2's Dreamcast disc 1 (.cdi or .gdi track 3), read
only. Writes fz_cry1.wav, fz_cry2.wav, fz_fall.wav and fz_moan.wav to
SOUND_DIR (dreamcast/overrides/USA/Sound), 22050 Hz 16-bit mono like RE1's.

The clips are COMMON/SOUND/ENEMY/ENEMY36.SAP's entries 24-27 (the bank of a
room with the zombie girl; banks 41/51/52/56 hold the same four). A SAP is a
16-byte header (u32 uncompressed size at +8) and an ADT-compressed body
(adt.py). Unpacked it is "SOSB": version, size, sample count, then u32 record
offsets; each record is a 64-byte "SOSP" whose byte +4 (high) and u16 +6
(low) give where its data starts (just past a "SOSD" tag) and u16 +10 its
sample count. The data is Yamaha AICA 4-bit ADPCM, two samples a byte, low
nibble first, a fresh decoder for each clip.
"""
import os
import struct
import sys
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, 'saturn'))
from adt import depack          # noqa: E402
from disc import Disc           # noqa: E402

BANK = 'COMMON/SOUND/ENEMY/ENEMY36.SAP'
CLIPS = {24: 'fz_cry1.wav', 25: 'fz_cry2.wav', 26: 'fz_fall.wav', 27: 'fz_moan.wav'}

STEP = (230, 230, 230, 230, 307, 409, 512, 614) * 2


def aica(data, count):
    out = []
    hist, step = 0, 0x7F
    for b in data:
        for nib in (b & 15, b >> 4):
            delta = (step * ((nib & 7) * 2 + 1)) >> 3      # the size, then the sign
            hist = max(-32768, min(32767, hist - delta if nib & 8 else hist + delta))
            step = max(0x7F, min(0x6000, (step * STEP[nib]) >> 8))
            out.append(hist)
            if len(out) == count:
                return out
    return out


def samples(sap):
    size = struct.unpack_from('<I', sap, 8)[0]
    body = depack(sap[16:])[:size]
    if body[:4] != b'SOSB':
        raise SystemExit('%s is not a sound bank' % BANK)
    count = struct.unpack_from('<I', body, 12)[0]
    offsets = struct.unpack_from('<%dI' % count, body, 16)
    clips = []
    for off in offsets:
        rec = body[off:off + 64]
        start = (rec[4] << 16) | struct.unpack_from('<H', rec, 6)[0]
        n = struct.unpack_from('<H', rec, 10)[0]
        clips.append((start, n))
    return body, clips


def main():
    image, out = sys.argv[1], sys.argv[2]
    d = Disc(image)
    hit = [(lba, size) for name, lba, size in d.walk() if name.upper() == BANK]
    if not hit:
        raise SystemExit('No %s on %s - is it RE2 disc 1?' % (BANK, image))
    body, clips = samples(d.read(*hit[0]))
    os.makedirs(out, exist_ok=True)
    for entry, name in CLIPS.items():
        start, n = clips[entry]
        pcm = aica(body[start:start + (n + 1) // 2], n)
        with wave.open(os.path.join(out, name), 'wb') as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(22050)
            w.writeframes(struct.pack('<%dh' % len(pcm), *pcm))
        print(name, n)


if __name__ == '__main__':
    main()
