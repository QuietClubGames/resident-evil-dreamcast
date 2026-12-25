"""Master of Knifing's music, taken from Deadly Silence.

    knife_music.py ROM SOUND_DIR

ROM        the Deadly Silence (USA) cartridge image (.nds)
SOUND_DIR  dreamcast/overrides/USA/Sound

Written to Sound/ as kf_*.wav. In a knife fight the sound manager (0x20b6314) asks for stream 0x4b
(STRM_BGM69) on stages 1 to 4 and 0x46 (STRM_BGM61) on the Final Stage. Both
are written as 8-bit WAV files at their own rates, with a smpl chunk naming
the DS's repeat point (the port plays such a file once and repeats from there
by itself; the chunk goes before the data, as battle_music.py's).
"""
import os
import random
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cart import Cart                                          # noqa: E402
from knife_sounds import IMA_IDX, IMA_STEP, Sdat, TICK, note_samples, varlen   # noqa: E402

TRACKS = ((0x4b, 'kf_fight'), (0x46, 'kf_final'))
# Sequences, played on the DS's own instruments: BGM_GOAL as a stage ends
# (0x20908b0), BGM_SELECT on the results (0x20908e4).
SEQUENCES = ((7, 'kf_goal'), (6, 'kf_select'))
RATE = 22050


def ima_block(b, count, out):
    """One STRM block: predictor, step index, then 4-bit samples, low nibble first."""
    pred, idx = struct.unpack_from('<hh', b, 0)
    idx = max(0, min(88, idx))
    out.append(pred)
    i = 4
    while count > 1:
        byte = b[i]
        i += 1
        for code in (byte & 15, byte >> 4):
            if count <= 1:
                break
            step = IMA_STEP[idx]
            d = step >> 3
            if code & 1:
                d += step >> 2
            if code & 2:
                d += step >> 1
            if code & 4:
                d += step
            pred = pred - d if code & 8 else pred + d
            pred = max(-32768, min(32767, pred))
            idx = max(0, min(88, idx + IMA_IDX[code & 7]))
            out.append(pred)
            count -= 1


def decode(s):
    """A mono IMA-ADPCM STRM -> (rate, samples, repeat point or None)."""
    assert s[:4] == b'STRM'
    enc, loop, ch = s[0x18], s[0x19], s[0x1a]
    assert enc == 2 and ch == 1
    rate = struct.unpack_from('<H', s, 0x1c)[0]
    loop_at, total, data_at, blocks, block_len, block_n, last_len, last_n = struct.unpack_from('<8I', s, 0x20)
    out = []
    for k in range(blocks):
        at = data_at + k * block_len
        ima_block(s[at:at + (last_len if k == blocks - 1 else block_len)], last_n if k == blocks - 1 else block_n, out)
    return rate, out[:total], (loop_at if loop else None)


def sequence_notes(s):
    """An SSEQ's notes -> (notes, tempo, loop start tick, loop end tick):
    every track from the start, one pass of a track's d4..fc loop."""
    at = struct.unpack_from('<I', s, 0x18)[0]
    tracks = [at]
    notes = []
    tempo = 120
    loop = [None, None]
    while tracks:
        i = tracks.pop(0)
        prog, bend, tick, volume, adsr = 0, 0, 0, 127, [0xff, 0xff, 0xff, 0xff]
        while True:
            op = s[i]
            i += 1
            if op < 0x80:
                vel = s[i]
                length, i = varlen(s, i + 1)
                notes.append((tick, prog, op, bend, vel, length if length else None, list(adsr), volume))
            elif op == 0x80:
                w, i = varlen(s, i)
                tick += w
            elif op == 0x81:
                prog, i = varlen(s, i)
            elif op == 0x93:
                tracks.append(at + (s[i + 1] | s[i + 2] << 8 | s[i + 3] << 16))
                i += 4
            elif op == 0xfe:
                i += 2
            elif op == 0xe1:
                tempo = s[i] | s[i + 1] << 8
                i += 2
            elif op == 0xc1:
                volume = s[i]
                i += 1
            elif op == 0xc4:
                bend = s[i] - 256 if s[i] > 127 else s[i]
                i += 1
            elif 0xd0 <= op <= 0xd3:
                adsr[op - 0xd0] = s[i]
                i += 1
            elif op == 0xd4:
                loop[0] = tick
                i += 1
            elif op == 0xfc:
                loop[1] = tick
                break
            elif 0xc0 <= op <= 0xdf:
                i += 1
            elif op == 0xff:
                break
            else:
                raise ValueError('event %#x' % op)
    return notes, tempo, loop[0], loop[1]


def render_sequence(sdat, number):
    """Sequence `number` -> (samples at RATE, repeat point or None): a looping
    one's tail wraps round onto its start."""
    rec = sdat.info(0)[number]
    fid, _, bank, vol = struct.unpack_from('<HHHB', sdat.I, rec)
    s = sdat.fat(fid)
    notes, tempo, start, end = sequence_notes(s)
    swars = struct.unpack_from('<4h', sdat.I, sdat.info(2)[bank] + 4)
    tick = TICK * 120.0 / tempo
    mix = []
    for at, prog, note, bend, vel, length, adsr, volume in notes:
        if end is not None and at >= end:
            continue
        held = None if length is None else length * tick / TICK
        part = note_samples(sdat, swars, bank, prog, note, bend, vel, held, adsr, RATE)
        begin = int(round(at * tick * RATE))
        gain = (volume / 127.0) ** 2
        if len(mix) < begin + len(part):
            mix.extend([0.0] * (begin + len(part) - len(mix)))
        for k, v in enumerate(part):
            mix[begin + k] += v * gain
    repeat = None
    if end is not None:
        stop = int(round(end * tick * RATE))
        repeat = int(round((start or 0) * tick * RATE))
        for k in range(stop, len(mix)):
            mix[repeat + (k - stop) % (stop - repeat)] += mix[k]
        del mix[stop:]
    amp = (vol / 127.0) ** 2
    return [max(-32768, min(32767, int(round(v * amp)))) for v in mix], repeat


def to_u8(samples):
    noise = random.Random(1)
    out = bytearray(len(samples))
    for i, v in enumerate(samples):
        q = int(round(v / 256.0 + noise.random() - noise.random())) + 128
        out[i] = 0 if q < 0 else 255 if q > 255 else q
    return bytes(out)


def write(path, rate, pcm, repeat_from):
    fmt = struct.pack('<HHIIHH', 1, 1, rate, rate, 1, 8)
    chunks = b'fmt ' + struct.pack('<I', len(fmt)) + fmt
    if repeat_from is not None:
        smpl = struct.pack('<9I', 0, 0, 1000000000 // rate, 60, 0, 0, 0, 1, 0)
        smpl += struct.pack('<6I', 0, 0, repeat_from, len(pcm) - 1, 0, 0)
        chunks += b'smpl' + struct.pack('<I', len(smpl)) + smpl
    chunks += b'data' + struct.pack('<I', len(pcm)) + pcm + (b'\0' if len(pcm) & 1 else b'')
    with open(path, 'wb') as f:
        f.write(b'RIFF' + struct.pack('<I', 4 + len(chunks)) + b'WAVE' + chunks)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    rom, out = sys.argv[1:]
    sdat = Sdat(Cart(rom).file('data/sound_data_evil.sdat'))
    os.makedirs(out, exist_ok=True)
    for index, name in TRACKS:
        rate, samples, repeat = decode(sdat.file(7, index))
        write(os.path.join(out, name + '.wav'), rate, to_u8(samples), repeat)
        print('%s.wav: %.1f s at %d Hz, repeats from %s' % (name, len(samples) / rate, rate, repeat))
    for number, name in SEQUENCES:
        samples, repeat = render_sequence(sdat, number)
        write(os.path.join(out, name + '.wav'), RATE, to_u8(samples), repeat)
        print('%s.wav: %.1f s, repeats from %s' % (name, len(samples) / RATE, repeat))


if __name__ == '__main__':
    main()
