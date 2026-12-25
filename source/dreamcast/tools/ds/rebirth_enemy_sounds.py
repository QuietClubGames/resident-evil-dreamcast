"""REBIRTH MODE's enemies: the Deadly Silence enemy sounds the PC game has no
twin for.

    rebirth_enemy_sounds.py ROM OVERRIDES_USA

The DS keeps every enemy's sounds in one sequence archive (SEQ_SE_ENEMY, 210
sounds); an enemy's code plays a slot of its kind's table, and most slots are
the PC's sounds again. The ones written here are those the game's DS enemy
code asks for by number (RebirthEnemy_SoundLoad, src/game/RebirthEnemy.cpp):

  the zombie (entities/RebirthZombie1.inc): Rebirth's twelve voice sets
  (table 0x212c900: 29-65), its slot 10 (10, and 21 in the second bank's
  rooms), and the steps of the second bank's rooms (13, 19), of room 0x203
  (0xce) and of room 0x1405 (0x29).
  the wasp (entities/RebirthWasp.inc): the sting of its pin (0xc6).
  the Black Tiger (entities/RebirthTiger.inc): sound 1, which its walk reads
  past the end of its sound table from frame 16 on.
  the Tyrant (entities/RebirthTyrant.inc): its sounds 8-11 (177, 178, 179,
  186), which the PC's Tyrant has no twin for.

Each is rendered as knife_sounds.py renders Master of Knifing's (its notes at
their pitch under the DS's envelopes, with the entry's volume) and written as
REBIRTH/SEnnn.WAV, 8 bits (the game keeps sounds in main memory, which is
short).
"""
import os
import struct
import sys
import wave

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cart import Cart                                           # noqa: E402
import knife_sounds as ks                                       # noqa: E402

SSAR_ENEMY = 5
SOUNDS = sorted(set(list(range(29, 66)) + [10, 21, 13, 19, 0xce, 0x29, 0xc6, 1, 177, 178, 179, 186]))


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    rom, out = sys.argv[1:]
    sdat = ks.Sdat(Cart(rom).file('data/sound_data_evil.sdat'))
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    total = biggest = 0
    for number in SOUNDS:
        rate, pcm = ks.render(sdat, SSAR_ENEMY, number)
        data = bytes(((s >> 8) + 128) & 0xff for s in pcm)
        with wave.open(os.path.join(folder, 'SE%03d.WAV' % number), 'wb') as w:
            w.setnchannels(1)
            w.setsampwidth(1)
            w.setframerate(rate)
            w.writeframes(data)
        total += len(data)
        biggest = max(biggest, len(data))
    print('%d enemy sounds, %d KB of samples, the biggest %d KB' % (len(SOUNDS), total // 1024, biggest // 1024))


if __name__ == '__main__':
    main()
