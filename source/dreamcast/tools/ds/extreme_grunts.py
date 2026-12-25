"""Barry's and Wesker's grunts for Extreme Battle, from Deadly Silence.

    extreme_grunts.py GAME_USA_DIR GRUNT_DIR OVERRIDES_USA_DIR

GRUNT_DIR holds the Deadly Silence grunt banks taken from the owner's
cartridge (Research/RE2_Extreme_Battle/scripts/sdat_bank.py on
data/sound_data_evil.sdat, which dreamcast/tools/ds/cart.py copies out):
BANK_BARRY_00..03_*.wav, BANK_WESKER_00..03_*.wav and BANK_CHRIS_*.wav.

The PC plays a player's four grunts from Sound/Chris01..04.wav (SoundSystem
.cpp, g_charSfx_00). Matched by their loudness over time, Chris01..04 are the
DS Chris bank's first four sounds in order, the fourth (1.2 s) the death cry.
Barry's and Wesker's banks have three grunts each, the third their death cry,
then a sound the Chris bank shares (wave 83). So: 01 their first, 02 and 03
their second, 04 their third. Written as Sound/Barry01..04.wav and
Wesker01..04.wav, 22,050 Hz 16-bit mono as the PC's (the DS's are
18,702 Hz), each at the loudness of the Chris grunt in its slot.
"""
import math
import os
import struct
import sys
import wave

SLOTS = (0, 1, 1, 2)            # DS bank sound for PC slots 01..04
RATE = 22050


def find(folder, prefix):
    for f in sorted(os.listdir(folder)):
        if f.upper().startswith(prefix.upper()):
            return os.path.join(folder, f)
    raise SystemExit('%s: no %s*' % (folder, prefix))


def read(path):
    w = wave.open(path)
    if w.getsampwidth() != 2 or w.getnchannels() != 1:
        raise SystemExit('%s: not 16-bit mono' % path)
    n = w.getnframes()
    return list(struct.unpack('<%dh' % n, w.readframes(n))), w.getframerate()


def resample(samples, rate):
    if rate == RATE:
        return samples
    out = []
    step = rate / RATE
    for i in range(int(len(samples) / step)):
        x = i * step
        k = int(x)
        f = x - k
        b = samples[k + 1] if k + 1 < len(samples) else samples[k]
        out.append(samples[k] * (1 - f) + b * f)
    return out


def rms(samples):
    return math.sqrt(sum(s * s for s in samples) / max(1, len(samples)))


def write(path, samples):
    w = wave.open(path, 'wb')
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(RATE)
    w.writeframes(struct.pack('<%dh' % len(samples), *[max(-32768, min(32767, int(round(s)))) for s in samples]))
    w.close()


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    game, grunts, overrides = sys.argv[1:]
    sound = os.path.join(overrides, 'Sound')
    os.makedirs(sound, exist_ok=True)
    pc_sound = os.path.join(game, 'Sound')
    for who, bank in (('Barry', 'BANK_BARRY_'), ('Wesker', 'BANK_WESKER_')):
        for slot, ds in enumerate(SLOTS, 1):
            samples, rate = read(find(grunts, '%s%02d_' % (bank, ds)))
            samples = resample(samples, rate)
            chris, _ = read(find(pc_sound, 'Chris%02d' % slot))
            gain = rms(chris) / max(1.0, rms(samples))
            peak = max(abs(s) for s in samples) * gain
            if peak > 32000:
                gain *= 32000 / peak
            write(os.path.join(sound, '%s%02d.wav' % (who, slot)), [s * gain for s in samples])
            print('Sound/%s%02d.wav: %s%02d, %.2f s, gain %.2f' % (who, slot, bank, ds, len(samples) / RATE, gain))


if __name__ == '__main__':
    main()
