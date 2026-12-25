"""Master of Knifing's sounds, taken from Deadly Silence's sound archive.

    knife_sounds.py ROM OUTDIR

ROM     the Deadly Silence (USA) cartridge image (.nds)
OUTDIR  where to write them (dreamcast/overrides/USA/KNIFE)

The knife fights name a sound by an id (0x2091bd0), which the table at
0x21200b8 turns into a group and a number of the sound archive's
sequence archives: group 1 is SEQ_SE_ARMS (the knife), group 2 is
SEQ_SE_ENEMY (heard through the DS's player 5). An id with a pair has a
second number further on, which only Rebirth's fights 20 and 21 use
(0x20b6b5c / 0x2088674), so Master of Knifing takes the first. Those
sequences are a note or two of PCM instruments (base note 60, centre pan),
so each is written here as its samples at their notes' pitch - the note
above 60 and the bend (0xc4) across its range of 2 semitones - under the
DS's envelope (the instrument's or the track's own, 0xd0..0xd3; a note with
a length is let go after it), its tracks together, with the entry's volume
and the notes' velocity squared, as the DS's sequence volumes are.
Writes SAnnn.WAV for SEQ_SE_ARMS nnn and SEnnn.WAV for SEQ_SE_ENEMY nnn.
"""
import os
import struct
import sys
import wave

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cart import Cart                                           # noqa: E402

# 0x21200b8: id -> (type, pair offset, number); type 1 = SEQ_SE_ARMS,
# 2 = SEQ_SE_ENEMY.
TABLE = [
    (1, 0, 34), (1, 0, 35), (1, 0, 36), (1, 0, 37), (2, 10, 1), (2, 10, 2), (2, 10, 3), (2, 10, 4),
    (2, 10, 10), (2, 10, 11), (2, 10, 2), (2, 0, 29), (2, 0, 30), (2, 0, 31), (2, 0, 12), (2, 0, 19),
    (2, 0, 14), (2, 0, 15), (2, 0, 21), (2, 0, 22), (2, 0, 13), (2, 8, 96), (2, 8, 97), (2, 8, 98),
    (2, 8, 100), (2, 8, 99), (2, 8, 101), (2, 8, 102), (2, 8, 103), (2, 0, 104), (2, 0, 105), (2, 0, 106),
    (2, 0, 108), (2, 0, 107), (2, 0, 109), (2, 0, 110), (2, 0, 111), (2, 0, 68), (2, 0, 69), (2, 0, 70),
    (2, 0, 71), (2, 0, 72), (2, 0, 73), (2, 0, 74), (2, 0, 76), (2, 0, 77), (2, 0, 78), (2, 0, 88),
    (2, 0, 90), (2, 0, 89), (2, 0, 94), (2, 0, 95), (2, 0, 91), (2, 0, 93), (2, 0, 92), (2, 0, 148),
    (2, 0, 149), (2, 0, 150), (2, 0, 151), (2, 0, 152), (2, 0, 153), (2, 0, 154), (2, 0, 155), (2, 0, 156),
    (2, 0, 157), (2, 0, 158), (2, 0, 199), (2, 0, 200), (2, 2, 192), (2, 0, 189), (2, 0, 197), (2, 2, 193),
    (2, 2, 194), (2, 0, 195), (2, 0, 196), (2, 0, 188), (2, 0, 191), (2, 0, 190), (2, 0, 201), (2, 0, 205),
    (2, 0, 206),
]
SSAR_ARMS, SSAR_ENEMY = 1, 5

# The PC game's own files these are - Deadly Silence keeps RE1's sounds,
# stored at other rates and put back to their pitch by the note: each
# sample at the pitch it is played, against the PC's Sound folder, by
# normalised cross-correlation at 11025 Hz, 0.75 and over (most 0.95 and
# over). The game plays those instead (KnifeMode.cpp), so they are not
# written here.
PC_FILES = {
    (SSAR_ARMS, 34): 'knife01',
    (SSAR_ENEMY, 13): 'zep_ftl', (SSAR_ENEMY, 15): 'ze_kamu', (SSAR_ENEMY, 19): 'ze_ftl',
    (SSAR_ENEMY, 73): 'cer_taob', (SSAR_ENEMY, 77): 'cer_runmx', (SSAR_ENEMY, 88): 'rvcar1',
    (SSAR_ENEMY, 89): 'rvpat', (SSAR_ENEMY, 90): 'rvcar2', (SSAR_ENEMY, 93): 'rvfryed',
    (SSAR_ENEMY, 96): 'hu_walka', (SSAR_ENEMY, 97): 'hu_walkb', (SSAR_ENEMY, 100): 'hu_land',
    (SSAR_ENEMY, 104): 'he_walka', (SSAR_ENEMY, 108): 'he_land',
}

IMA_STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73,
            80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494,
            544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499,
            2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487,
            12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]
IMA_IDX = [-1, -1, -1, -1, 2, 4, 6, 8]


class Sdat:
    def __init__(self, d):
        self.d = d
        _, _, info_off, _, fat_off, _ = struct.unpack_from('<6I', d, 0x10)
        self.I = d[info_off:]
        self.F = d[fat_off:]

    def info(self, k):
        rec = struct.unpack_from('<I', self.I, 8 + 4 * k)[0]
        n = struct.unpack_from('<I', self.I, rec)[0]
        return [struct.unpack_from('<I', self.I, rec + 4 + 4 * i)[0] for i in range(n)]

    def fat(self, fid):
        off, ln = struct.unpack_from('<II', self.F, 12 + 16 * fid)
        return self.d[off:off + ln]

    def file(self, kind, index):
        return self.fat(struct.unpack_from('<H', self.I, self.info(kind)[index])[0])


def swav_pcm(swar, n):
    """A wave of a SWAR as (rate, [16-bit samples])."""
    count = struct.unpack_from('<I', swar, 0x38)[0]
    assert n < count
    o = struct.unpack_from('<I', swar, 0x3C + 4 * n)[0]
    typ, loop, rate, timer, lstart, llen = struct.unpack_from('<BBHHHI', swar, o)
    data = swar[o + 12:o + 12 + (lstart + llen) * 4]
    if typ == 0:
        return rate, [(b - 256 if b > 127 else b) * 256 for b in data]
    if typ == 1:
        return rate, list(struct.unpack('<%dh' % (len(data) // 2), data))
    pred, step = struct.unpack_from('<hH', data, 0)
    step &= 0x7F
    pcm = []
    for byte in data[4:]:
        for nib in (byte & 15, byte >> 4):
            st = IMA_STEP[step]
            diff = st >> 3
            if nib & 1:
                diff += st >> 2
            if nib & 2:
                diff += st >> 1
            if nib & 4:
                diff += st
            pred = max(-32768, min(32767, pred - diff if nib & 8 else pred + diff))
            step = max(0, min(88, step + IMA_IDX[nib & 7]))
            pcm.append(pred)
    return rate, pcm


def varlen(b, i):
    v = 0
    while True:
        c = b[i]
        i += 1
        v = (v << 7) | (c & 0x7f)
        if c & 0x80 == 0:
            return v, i


# The DS's sequencer: tempo 120 is 96 ticks a second (240 a tick, an update
# every 5.2 ms adding the tempo); its envelope moves once an update, its
# level in 128ths of a decibel, from 0 down to -92544 (silent).
TICK = 1.0 / 96.0
ENV_STEP = 64 * 2728 / 33513982.0
SILENT = -92544


def env_rate(x):
    """Decay and release values as the DS converts them (SND's decay table)."""
    if x == 127:
        return 0xFFFF
    if x == 126:
        return 0x3C00
    if x < 50:
        return x * 2 + 1
    return 0x1E00 // (126 - x)


def sustain_level(x):
    """The sustain's level, 128ths of a decibel: its square's decibels."""
    if x == 0:
        return SILENT
    import math
    return int(round(20.0 * math.log10((x / 127.0) ** 2) * 128))


def note_samples(sdat, swars, bank, prog, note, bend, vel, length, adsr, out_rate):
    """One note at out_rate: the sample at its pitch, under its envelope;
    length None plays the sample through."""
    import math
    b = sdat.file(2, bank)
    typ, ioff = struct.unpack_from('<BH', b, 0x3C + prog * 4)
    if typ not in (1, 2):
        raise ValueError('bank %d instrument %d is type %d' % (bank, prog, typ))
    sw, ar, base, att, dec, sus, rel, pan = struct.unpack_from('<HHBBBBBB', b, ioff)
    a, d, s_, r = [v if v != 0xff else w for v, w in zip(adsr, (att, dec, sus, rel))]
    if typ == 2:
        # the DS's PSG tone: a square wave, duty (sw + 1) / 8, one 8-step
        # period per cycle at the note's pitch (base: the note played at the
        # step rate); as a long looped sample so the code below can play it
        duty = min(sw, 6) + 1
        cycle = [0x7fff * 0.5 if k < duty else -0x7fff * 0.5 for k in range(8)]
        rate, pcm = 8 * 440.0 * 2.0 ** ((base - 69) / 12.0), cycle * 4000
    else:
        rate, pcm = swav_pcm(sdat.file(3, swars[ar]), sw)
    step = rate * 2.0 ** (((note - base) + bend * 2 / 128.0) / 12.0) / out_rate
    out = []
    pos = 0.0
    level = 0                                   # attack 127: at once
    sus_level = sustain_level(s_)
    t = 0.0
    held = True
    next_env = 0.0
    while pos < len(pcm) - 1:
        if t >= next_env:
            if held and length is not None and t >= length * TICK:
                held = False
            if held:
                level = max(sus_level, level - env_rate(d))
            else:
                level = level - env_rate(r)
                if level <= SILENT:
                    break
            next_env += ENV_STEP
        i = int(pos)
        f = pos - i
        v = pcm[i] * (1.0 - f) + pcm[i + 1] * f
        out.append(v * 10.0 ** (level / 128.0 / 20.0) * (vel / 127.0) ** 2)
        pos += step
        t += 1.0 / out_rate
    return out


def render(sdat, ssar_index, number):
    """The sequence's notes -> (rate, samples): its tracks from the start
    together, each note under its envelope."""
    s = sdat.file(1, ssar_index)
    assert s[:4] == b'SSAR'
    data_off = struct.unpack_from('<I', s, 0x18)[0]
    off, bank, vol, _, _, _ = struct.unpack_from('<IHBBBB', s, 0x20 + number * 12)
    swars = struct.unpack_from('<4h', sdat.I, sdat.info(2)[bank] + 4)
    b = sdat.file(2, bank)
    # the notes: (start tick, prog, note, bend, velocity, length, adsr)
    notes = []
    tracks = [data_off + off]
    while tracks:
        i = tracks.pop(0)
        prog, bend, tick, adsr = 0, 0, 0, [0xff, 0xff, 0xff, 0xff]
        while True:
            op = s[i]
            i += 1
            if op < 0x80:
                vel = s[i]
                length, i = varlen(s, i + 1)
                notes.append((tick, prog, op, bend, vel, length if length else None, list(adsr)))
            elif op == 0x80:
                w, i = varlen(s, i)
                tick += w
            elif op == 0x81:
                prog, i = varlen(s, i)
            elif op == 0x93:
                tracks.append(data_off + (s[i + 1] | s[i + 2] << 8 | s[i + 3] << 16))
                i += 4
            elif op == 0xfe:
                i += 2
            elif op == 0xc4:
                bend = s[i] - 256 if s[i] > 127 else s[i]
                i += 1
            elif 0xd0 <= op <= 0xd3:
                adsr[op - 0xd0] = s[i]
                i += 1
            elif 0xc0 <= op <= 0xdf:
                i += 1
            elif op == 0xff:
                break
            else:
                raise ValueError('SSAR %d #%d: event %#x' % (ssar_index, number, op))
    rates = []
    for tick, prog, note, bend, vel, length, adsr in notes:
        typ, ioff = struct.unpack_from('<BH', b, 0x3C + prog * 4)
        sw, ar, base = struct.unpack_from('<HHB', b, ioff)
        rate, _ = swav_pcm(sdat.file(3, swars[ar]), sw)
        rates.append(int(round(rate * 2.0 ** (((note - base) + bend * 2 / 128.0) / 12.0))))
    out_rate = max(rates)
    mix = []
    for tick, prog, note, bend, vel, length, adsr in notes:
        at = int(round(tick * TICK * out_rate))
        part = note_samples(sdat, swars, bank, prog, note, bend, vel, length, adsr, out_rate)
        if len(mix) < at + len(part):
            mix.extend([0.0] * (at + len(part) - len(mix)))
        for k, v in enumerate(part):
            mix[at + k] += v
    amp = (vol / 127.0) ** 2
    return out_rate, [max(-32768, min(32767, int(round(v * amp)))) for v in mix]


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    rom, out = sys.argv[1:]
    sdat = Sdat(Cart(rom).file('data/sound_data_evil.sdat'))
    os.makedirs(out, exist_ok=True)
    wanted = set()
    for typ, pair, number in TABLE:
        group = SSAR_ARMS if typ == 1 else SSAR_ENEMY
        if (group, number) not in PC_FILES:
            wanted.add((group, number))
    total = 0
    for group, number in sorted(wanted):
        rate, pcm = render(sdat, group, number)
        name = ('SA%03d.WAV' if group == SSAR_ARMS else 'SE%03d.WAV') % number
        with wave.open(os.path.join(out, name), 'wb') as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(rate)
            w.writeframes(struct.pack('<%dh' % len(pcm), *pcm))
        total += len(pcm) * 2
    # the menus' sounds (SEQ_SE_CORE, 0x20b8324): cursor, cancel, choose, pause, resume
    for number in (1, 2, 3, 4, 5, 0x45, 0x47):      # and the critical cries (0x2121cf0)
        rate, pcm = render(sdat, 0, number)
        with wave.open(os.path.join(out, 'SC%03d.WAV' % number), 'wb') as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(rate)
            w.writeframes(struct.pack('<%dh' % len(pcm), *pcm))
    print('%d sounds, %d KB of samples' % (len(wanted), total // 1024))


if __name__ == '__main__':
    main()
