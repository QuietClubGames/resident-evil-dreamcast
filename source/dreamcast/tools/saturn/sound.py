"""Read the Saturn release's room sound files (SND/SExxx.CDP).

A CDP is a "CD_PACK Ver.1.0": a table of entries (index, file offset, size,
load address) ending in 0xFFFFFFFF. In a room's sound file, the entry loaded
into sound RAM above 0x25A00000 with the larger size is a Sega tone bank:

    header   u16 offsets: mixer, velocity tables, PEG, PLFO, then one per voice
    voice    4 bytes (byte 2 = layer count - 1), then 32 bytes per layer
    layer    start note, end note, then the SCSP slot registers it starts:
             +2 word 0 (bit 4 = 8-bit samples, bits 0-3 = address bits 16-19),
             +4 address bits 0-15, +6 loop start, +8 loop end = length in
             samples, ... +0x19 base note

Sample addresses are relative to the start of the bank. Samples are signed
8- or 16-bit (big-endian) PCM.

The other entries: the one loaded into work RAM is the room's sound table,
8-byte records {category, number, 3, sequence, ...} ending in 0xFFFF;
category 8 is the enemy's sounds, numbered as the PC's Snd_em numbers them.
The small one in sound RAM is the sequence bank: a u16 count, then 4 bytes a
sequence (the second u16 its offset). Each sequence here selects one voice
(b1 07 7f 00 c0 VOICE) and plays note 60, so a layer sounds at
44100 * 2^((60 - base note) / 12) Hz.

Room 309 has two files: SE309.CDP for Ticks and SE309A.CDP for Hunters.
Between them only the enemy's sounds 2, 6 and 7 differ - the cries as it
leaps, when it is hurt and as it dies (he_jump, he_dam, he_nout on the PC);
its steps, swipes and landings are shared. (Sound 8 is the Tick's alone and
the PC's Hunter never plays it.) The other "Tick" samples in the cave files
are the player's cave footsteps and the magnum.

    sound.py DISC.bin list SND/SE309.CDP
    sound.py DISC.bin wav SND/SE309.CDP OUT_DIR      (one WAV per layer)
    sound.py DISC.bin tick OUT_DIR                   (tk_jump/tk_dam/tk_nout.wav)
"""
import hashlib
import os
import re
import struct
import sys
import wave

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from disc import Disc


def entries(cdp):
    if cdp[:16] != b'CD_PACK Ver.1.0\x00':
        raise ValueError('not a CD_PACK file')
    out = []
    at = 16
    while at + 16 <= len(cdp):
        index, offset, size, address = struct.unpack_from('>4I', cdp, at)
        if index == 0xFFFFFFFF:
            break
        out.append((index, offset, size, address))
        at += 16
    return out


def tone_bank(cdp):
    banks = [e for e in entries(cdp) if e[3] >= 0x25A00000]
    if not banks:
        return None
    index, offset, size, address = max(banks, key=lambda e: e[2])
    return cdp[offset:offset + size]


def layers(bank):
    """[(voice, layer, bits, address, length, base note, samples bytes)]"""
    first = struct.unpack_from('>H', bank, 0)[0]
    count = (first - 8) // 2 if first >= 10 else 0
    count = min(count, 128)
    voice_offsets = struct.unpack_from('>%dH' % count, bank, 8) if count else ()
    out = []
    for v, vo in enumerate(voice_offsets):
        if vo + 4 > len(bank):
            continue
        n = (bank[vo + 2] if bank[vo + 2] < 0x80 else -1) + 1
        for l in range(max(0, n)):
            lo = vo + 4 + l * 32
            if lo + 32 > len(bank):
                break
            reg0, sa, lsa, lea = struct.unpack_from('>4H', bank, lo + 2)
            eight = (reg0 & 0x10) != 0
            address = ((reg0 & 0x0F) << 16) | sa
            size = lea * (1 if eight else 2)
            if address + size > len(bank) or lea == 0:
                continue
            out.append((v, l, 8 if eight else 16, address, lea, bank[lo + 0x19], bank[address:address + size]))
    return out


def sequence_voices(cdp):
    """The voice each sequence of the room's sequence bank plays (None if none)."""
    seqs = [e for e in entries(cdp) if e[3] >= 0x25A00000 and e[2] < 0x4000]
    if not seqs:
        return []
    seq = cdp[seqs[0][1]:seqs[0][1] + seqs[0][2]]
    count = struct.unpack_from('>H', seq, 0)[0]
    offsets = [struct.unpack_from('>H', seq, 4 + 4 * k)[0] for k in range(count)]
    out = []
    for k, o in enumerate(offsets):
        end = offsets[k + 1] if k + 1 < count else len(seq)
        m = re.search(rb'\xb1\x07\x7f\x00\xc0(.)', seq[o:end], re.S)
        out.append(m.group(1)[0] if m else None)
    return out


def enemy_sounds(cdp):
    """{enemy sound number: voice} from the room's sound table."""
    table = next(e for e in entries(cdp) if e[3] < 0x25A00000)
    t = cdp[table[1]:table[1] + table[2]]
    voices = sequence_voices(cdp)
    out = {}
    for i in range(0, len(t) - 7, 8):
        if t[i:i + 2] == b'\xff\xff':
            break
        if t[i] == 8 and t[i + 3] < len(voices):
            out[t[i + 1]] = voices[t[i + 3]]
    return out


TICK_SOUNDS = {2: 'tk_jump', 6: 'tk_dam', 7: 'tk_nout'}


def write_wav(path, bits, base_note, data, note=60):
    rate = int(round(44100 * 2 ** ((note - base_note) / 12.0)))
    rate = max(4000, min(48000, rate))
    w = wave.open(path, 'wb')
    w.setnchannels(1)
    w.setframerate(rate)
    if bits == 8:
        w.setsampwidth(1)
        w.writeframes(bytes((b + 128) & 255 for b in data))      # signed to unsigned
    else:
        w.setsampwidth(2)
        w.writeframes(b''.join(data[i:i + 2][::-1] for i in range(0, len(data) - 1, 2)))
    w.close()
    return rate


def main():
    disc = Disc(sys.argv[1])
    if sys.argv[2] == 'tick':
        cdp = disc.file('SND/SE309.CDP')
        by_voice = {}
        for v, l, bits, address, length, base, data in layers(tone_bank(cdp)):
            by_voice.setdefault(v, (bits, base, data))
        os.makedirs(sys.argv[3], exist_ok=True)
        for number, voice in sorted(enemy_sounds(cdp).items()):
            if number not in TICK_SOUNDS:
                continue
            bits, base, data = by_voice[voice]
            path = os.path.join(sys.argv[3], TICK_SOUNDS[number] + '.wav')
            rate = write_wav(path, bits, base, data)
            print('sound %d: voice %d, %d-bit, %d Hz, %.2f s -> %s' % (
                number, voice, bits, rate, len(data) * 8 / bits / rate, path))
        return
    cdp = disc.file(sys.argv[3])
    bank = tone_bank(cdp)
    for v, l, bits, address, length, base, data in layers(bank):
        line = 'voice %2d layer %d  %2d-bit  at %#07x  %6d samples  base note %3d  md5 %s' % (
            v, l, bits, address, length, base, hashlib.md5(data).hexdigest()[:10])
        if sys.argv[2] == 'wav':
            os.makedirs(sys.argv[4], exist_ok=True)
            name = os.path.join(sys.argv[4], '%s_v%02d_l%d.wav' % (os.path.basename(sys.argv[3]).split('.')[0], v, l))
            rate = write_wav(name, bits, base, data)
            line += '  -> %s (%d Hz)' % (os.path.basename(name), rate)
        print(line)


if __name__ == '__main__':
    main()
