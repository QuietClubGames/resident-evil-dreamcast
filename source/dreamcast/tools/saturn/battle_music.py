"""Make the Battle Game's music from the owner's recordings of the Saturn's.

    battle_music.py BATTLE_WAV SUCCESS_WAV SCORE_WAV SOUND_DIR
    battle_music.py --tyrant GAME_SOUND_DIR SOUND_DIR
    battle_music.py --extreme NAME RECORDING SOUND_DIR
    battle_music.py --reloop WAV

The three recordings are the Saturn release's battle theme (SND/BATTLE.CDP's
first song, the fighting rooms), its success theme (that file's second song,
played once after the last room) and its score theme (SND/NAME.CDP, the
SCORE and RANKING screens), in any format FFmpeg reads. SOUND_DIR is
dreamcast/overrides/USA/Sound. They are written there as sat_battle.wav,
sat_success.wav and sat_name.wav, in the form of the game's own music:
22050 Hz, 8-bit, mono (with a triangular dither on the way down to 8 bits).
BattleMode.cpp and BattleResults.cpp play them; without them the rooms play
the PC's music and the screens none.

The battle theme is an introduction and then 25.6 s that repeat (found by
matching the recording against itself: from 13.35 s every sample recurs
564480 samples later). It is written as the introduction and one pass of the
repeat, with a sampler (`smpl`) chunk naming where the repeat starts, so the
port's player (dreamcast/port/audio_kos.cpp) goes round from there and the
introduction is heard once. The success theme is a short piece played once;
the score theme one play-through, its recording's fade-out kept. The success
theme's recording is far quieter than the other two (a third of their
loudness), so it is brought up to the battle theme's (`match_level`: its
root-mean-square level, as far as its loudest sample allows).

--tyrant writes bgm_24_battle.wav for battle room 15 from the PC game's own
Sound folder (read only). The Saturn plays its Tyrant fight music there
(BGM34B.CDP, the same tones and notes as BGM34.CDP) through its build-up
once and then repeats only the fight section: in a recording of the Saturn
game the music follows the PC's bgm_24.wav straight through its first 38 s,
then keeps going round its 33-43 s for the rest of the fight. The PC game
loops the whole of bgm_24.wav, build-up and all, but its Sound folder also
has the two parts as the PlayStation plays them, the build-up bgm_24a.wav
and the fight bgm_24b.wav, made to follow on and to loop without a click
(bgm_24.wav is a separate mix of the same, its fight 0.5 s longer). This
is bgm_24a then bgm_24b, with a smpl chunk naming where bgm_24b starts.

--extreme writes NAME.wav for Extreme Battle from the owner's recording, at
the battle theme's loudness: ex_menu (its menu and player select: RE1's
unused track 2) and ex_battle (its rooms: the Yawn theme's prototype). Where
the music repeats (`find_loop`), it is written up to the end of the longest
whole number of repeats that fits between the opening and any fade-out, with
a smpl chunk naming where that stretch starts, its last 10 ms crossfaded
into what comes just before it: the player goes round seamlessly instead of
from the opening hit after the fade (ex_battle: the recording repeats every
24.38 s, sample for sample every 48.74 s, from 2.0 s). Music with no repeat
loops from the start as before. --reloop does the same to a finished
22050 Hz 8-bit WAV in place.

find_loop needs numpy.

Needs ffmpeg on the PATH (for the recordings).
"""
import array
import os
import random
import struct
import subprocess
import sys

RATE = 22050
BATTLE_PERIOD = 564480          # 25.6 s
BATTLE_REPEAT_FROM = 14.5       # s into the recording: well inside the repeat


def decode(path):
    """The recording as 22050 Hz mono 16-bit samples."""
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-ac', '1', '-ar', str(RATE),
                          '-f', 's16le', '-'], check=True, stdout=subprocess.PIPE).stdout
    samples = array.array('h')
    samples.frombytes(raw[:len(raw) // 2 * 2])
    if sys.byteorder != 'little':
        samples.byteswap()
    return samples


def lead(samples, threshold=200):
    """Where the sound starts (20 ms before the first sample over threshold)."""
    for i, v in enumerate(samples):
        if abs(v) > threshold:
            return max(0, i - RATE // 50)
    return 0


def similarity(samples, a, b, length):
    dot = na = nb = 0
    for i in range(length):
        x, y = samples[a + i], samples[b + i]
        dot += x * y
        na += x * x
        nb += y * y
    return dot / ((na * nb) ** 0.5 + 1e-9)


def rms(samples):
    return (sum(v * v for v in samples) / max(1, len(samples))) ** 0.5


def match_level(samples, like):
    """`samples` at the loudness of `like`, short of clipping."""
    gain = rms(like) / max(1.0, rms(samples))
    peak = max(1, max(abs(v) for v in samples))
    gain = min(gain, 32000.0 / peak)
    return array.array('h', (int(round(v * gain)) for v in samples))


def to_u8(samples):
    noise = random.Random(1)
    out = bytearray(len(samples))
    for i, v in enumerate(samples):
        d = noise.random() - noise.random()             # triangular, +-1 step
        q = int(round(v / 256.0 + d)) + 128
        out[i] = 0 if q < 0 else 255 if q > 255 else q
    return bytes(out)


def write(path, pcm, repeat_from=None):
    fmt = struct.pack('<HHIIHH', 1, 1, RATE, RATE, 1, 8)
    chunks = b'fmt ' + struct.pack('<I', len(fmt)) + fmt
    if repeat_from is not None:
        # Before the data: the port reads only the file's first 4 KB for
        # its chunks when it streams a file.
        smpl = struct.pack('<9I', 0, 0, 1000000000 // RATE, 60, 0, 0, 0, 1, 0)
        smpl += struct.pack('<6I', 0, 0, repeat_from, len(pcm) - 1, 0, 0)
        chunks += b'smpl' + struct.pack('<I', len(smpl)) + smpl
    chunks += b'data' + struct.pack('<I', len(pcm)) + pcm + (b'\0' if len(pcm) & 1 else b'')
    with open(path, 'wb') as f:
        f.write(b'RIFF' + struct.pack('<I', 4 + len(chunks)) + b'WAVE' + chunks)
    note = '' if repeat_from is None else ', repeats from %.2f s' % (repeat_from / RATE)
    print('%s: %.2f s%s' % (os.path.basename(path), len(pcm) / RATE, note))


def wav_data(path):
    """The sample bytes of a PCM WAV file, and its format chunk."""
    b = open(path, 'rb').read()
    at, fmt, data = 12, None, None
    while at + 8 <= len(b):
        tag, size = b[at:at + 4], struct.unpack_from('<I', b, at + 4)[0]
        if tag == b'fmt ':
            fmt = struct.unpack_from('<HHIIHH', b, at + 8)
        elif tag == b'data':
            data = b[at + 8:at + 8 + size]
        at += 8 + size + (size & 1)
    return fmt, data


def tyrant(game_sound, out):
    def find(name):
        for f in os.listdir(game_sound):
            if f.lower() == name:
                return os.path.join(game_sound, f)
        raise SystemExit('%s is not in %s' % (name, game_sound))
    parts = []
    for name in ('bgm_24a.wav', 'bgm_24b.wav'):
        fmt, data = wav_data(find(name))
        if fmt[:2] != (1, 1) or fmt[2] != RATE or fmt[5] != 8:
            raise SystemExit('%s is not 22050 Hz 8-bit mono' % name)
        parts.append(data)
    write(os.path.join(out, 'bgm_24_battle.wav'), parts[0] + parts[1], len(parts[0]))


def track(name, recording, out):
    """`name`.wav from `recording`: from its first sound to its last, looping
    from the start (a smpl chunk; the player plays it once without the
    caller's loop), at the battle theme's loudness when that is there."""
    samples = decode(recording)
    end = len(samples)
    while end > 0 and abs(samples[end - 1]) < 64:
        end -= 1
    samples = samples[lead(samples):end]
    battle = os.path.join(out, 'sat_battle.wav')
    if os.path.exists(battle):
        like = array.array('h', ((v - 128) * 256 for v in wav_data(battle)[1]))
        samples = match_level(samples, like)
    loop = find_loop(samples)
    if loop is None:
        write(os.path.join(out, name + '.wav'), to_u8(samples), 0)
    else:
        write(os.path.join(out, name + '.wav'), to_u8(looped(samples, loop)), loop[0])


def find_loop(samples):
    """-> (loop start, loop end) sample indices of a seamless repeat, or None.
    The repeat's period from the spectrum matched against itself (frames of
    2048, 4..60 s), then the longest whole number of periods that matches
    sample for sample (>= 0.9 correlation over 0.5 s) from a start between
    1.5 and 6 s past the first sound - the earliest that matches at 0.95 -
    ending before any fade (the last second at 90% of the median loudness)."""
    import numpy as np
    x = np.asarray(samples, dtype=np.float32)
    n = len(x)
    hop, win = 512, 2048
    if n < RATE * 12:
        return None
    frames = np.array([np.log1p(np.abs(np.fft.rfft(x[i:i + win] * np.hanning(win)))[:400] / 32.0)
                       for i in range(0, n - win, hop)])
    frames -= frames.mean(1, keepdims=True)
    frames /= np.linalg.norm(frames, axis=1, keepdims=True) + 1e-9
    fps = RATE / hop
    best = (0.0, 0)
    for lag in range(int(4 * fps), int(min(60, n / RATE / 2) * fps)):
        a, b = frames[int(3 * fps):len(frames) - lag], frames[int(3 * fps) + lag:]
        if len(a) < 4 * fps:
            break
        sim = float((a * b).sum(1).mean())
        if sim > best[0]:
            best = (sim, lag)
    if best[0] < 0.8:
        return None
    period = best[1] * hop
    second = [float(np.sqrt((x[i:i + RATE] ** 2).mean())) for i in range(0, n - RATE, RATE)]
    level = float(np.median(second))
    end_ok = max(i for i, v in enumerate(second) if v >= 0.9 * level) * RATE + RATE
    first = lead(samples)
    window = RATE // 2
    for k in range(int((end_ok - first) // period), 0, -1):
        found = None
        for start in range(first + int(1.5 * RATE), first + 6 * RATE, RATE // 4):
            a = x[start:start + window]
            for d in range(-int(0.02 * RATE * k), int(0.02 * RATE * k) + 1):
                p = k * period + d
                if start + p > end_ok:
                    continue
                b = x[start + p:start + p + window]
                c = float(np.dot(a, b) / (np.sqrt(np.dot(a, a) * np.dot(b, b)) + 1e-9))
                if c >= 0.9 and (found is None or c > found[0]):
                    found = (c, start, p)
            if found is not None and found[0] >= 0.95:
                break               # the earliest start that matches this well: furthest from any fade
        if found:
            _, start, p = found
            # The seam where the two sides agree best, sample by sample.
            seam = min(range(start - 256, start + 257),
                       key=lambda s: float(np.abs(x[s:s + 64] - x[s + p:s + p + 64]).sum()))
            return seam, seam + p
    return None


def looped(samples, loop):
    """samples up to the loop's end, its last 10 ms crossfaded into what
    leads up to the loop's start (the player goes round from there)."""
    start, end = loop
    out = array.array('h', samples[:end])
    fade = RATE // 100
    for i in range(fade):
        a = (i + 1) / float(fade)
        v = out[end - fade + i] * (1 - a) + samples[start - fade + i] * a
        out[end - fade + i] = int(max(-32768, min(32767, round(v))))
    return out


def reloop(path):
    fmt, data = wav_data(path)
    if fmt[:2] != (1, 1) or fmt[2] != RATE or fmt[5] != 8:
        raise SystemExit('%s is not 22050 Hz 8-bit mono' % path)
    samples = array.array('h', ((v - 128) * 256 for v in data))
    loop = find_loop(samples)
    if loop is None:
        raise SystemExit('%s: no repeat found' % path)
    write(path, to_u8(looped(samples, loop)), loop[0])


def main():
    if len(sys.argv) == 3 and sys.argv[1] == '--reloop':
        reloop(sys.argv[2])
        return
    if len(sys.argv) == 4 and sys.argv[1] == '--tyrant':
        tyrant(sys.argv[2], sys.argv[3])
        return
    if len(sys.argv) == 5 and sys.argv[1] == '--extreme':
        track(sys.argv[2], sys.argv[3], sys.argv[4])
        return
    if len(sys.argv) != 5:
        raise SystemExit(__doc__)
    battle, success, score, out = sys.argv[1:5]

    samples = decode(battle)
    start = lead(samples)
    repeat = int(BATTLE_REPEAT_FROM * RATE)
    if repeat + BATTLE_PERIOD + RATE > len(samples):
        raise SystemExit('the battle theme recording is too short: it needs one repeat and a second more')
    check = similarity(samples, repeat, repeat + BATTLE_PERIOD, RATE)
    if check < 0.95:
        raise SystemExit('the battle theme does not repeat every 25.6 s from %.1f s (%.2f): '
                         'a different recording?' % (BATTLE_REPEAT_FROM, check))
    write(os.path.join(out, 'sat_battle.wav'),
          to_u8(samples[start:repeat + BATTLE_PERIOD]), repeat - start)

    battle_samples = samples[start:repeat + BATTLE_PERIOD]
    samples = decode(success)
    samples = match_level(samples[lead(samples):], battle_samples)
    write(os.path.join(out, 'sat_success.wav'), to_u8(samples))

    samples = decode(score)
    end = len(samples)
    while end > 0 and abs(samples[end - 1]) < 64:
        end -= 1
    write(os.path.join(out, 'sat_name.wav'), to_u8(samples[lead(samples):end]))


if __name__ == '__main__':
    main()
