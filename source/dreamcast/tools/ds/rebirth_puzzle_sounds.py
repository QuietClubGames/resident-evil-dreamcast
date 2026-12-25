"""REBIRTH MODE's puzzle sounds, from Deadly Silence's sound archive.

    rebirth_puzzle_sounds.py ROM OVERRIDES_USA

The touch screens play their sounds through 0x20b82fc, which is 0x20b8338
on sequence archive 6, SEQ_SE_STAGE (0x20b8324 is archive 0, SEQ_SE_CORE,
the menus'). Each sequence is rendered as knife_sounds.py renders Master of
Knifing's. Writes REBIRTH/STnnn.WAV (nnn decimal, the SEQ_SE_STAGE number).
"""
import os
import struct
import sys
import wave

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cart import Cart                                           # noqa: E402
import knife_sounds as ks                                       # noqa: E402

SSAR_STAGE = 6
SOUNDS = {
    # chest lock (kind 8): hand step, solved, swap, reset
    0xba: 'chest', 0xbb: 'chest', 0xbc: 'chest', 0xbd: 'chest',
    # grandfather clock (kind 6): chime, minute hand step, let go
    0x0d: 'clock', 0xc8: 'clock', 0xd9: 'clock',
    # balance scale (kind 9): bounce, thud, gem landings, beam at its end, balanced
    # candles (kind 0xB): catching again, blown out
    0xbe: 'candles', 0xbf: 'candles',
    # valve (kind 0xD): turning on, turning back, a lamp, closed
    0xd0: 'valve', 0xd7: 'valve', 0xd6: 'valve', 0x76: 'valve',
    # sword in the door (kind 0x13): a step looser, pulled out
    0xc6: 'sword', 0xc7: 'sword',
    # number pad (kind 1): a button, all lit, solved
    0x69: 'pad', 0xd5: 'pad', 0x6a: 'pad',
    # number lock (kind 4): arrow, number, a sum holds (solved 0xd6 and closing 0x76 as the valve's)
    0xb1: 'lock', 0xb2: 'lock', 0xd8: 'lock',
    # five switches (kind 5): a press, a switch knocked off / start again, out of presses (solved 0xd5 as the pad's)
    0xd4: 'switches', 0x7a: 'switches', 0xb3: 'switches',
    # grave knife game (kind 0xA): a round, the hand, a stab, a miss; the hand scene (Chris / Jill)
    # darts (kind 0xE): stuck, missed, bull's-eye, won
    0xc0: 'darts', 0xc1: 'darts', 0xc2: 'darts', 0xdb: 'darts',
    # CPR (kind 0xC): Richard coughs
    0xcc: 'cpr',
    0xb4: 'grave', 0xb5: 'grave', 0xb6: 'grave', 0xd3: 'grave',   # the hand scene's 0xc5 (Chris) / 0xc4 (Jill) loop (SSEQ jump 0x94): not rendered yet
    # power ladder (kind 7): solved, wrong, a rung placed
    0xb7: 'ladder', 0xb8: 'ladder', 0xb9: 'ladder',
    0xac: 'scale', 0xad: 'scale', 0xae: 'scale', 0xaf: 'scale', 0xb0: 'scale', 0xd1: 'scale', 0xd2: 'scale', 0xda: 'scale',
}


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    rom, out = sys.argv[1:]
    sdat = ks.Sdat(Cart(rom).file('data/sound_data_evil.sdat'))
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    for number in sorted(SOUNDS):
        rate, pcm = ks.render(sdat, SSAR_STAGE, number)
        with wave.open(os.path.join(folder, 'ST%03d.WAV' % number), 'wb') as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(rate)
            w.writeframes(struct.pack('<%dh' % len(pcm), *pcm))
    print('%d puzzle sounds' % len(SOUNDS))


if __name__ == '__main__':
    main()
