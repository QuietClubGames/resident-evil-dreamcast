"""REBIRTH MODE: how long Deadly Silence waits on each voice line.

    rebirth_voice_lengths.py ROM.nds GAME_DIR OVERRIDES_DIR

A room script waits for a line to end (the PC's 0xF7, the DS's test of the
voice bit, bank 5 flag 0x0e) before its next pose or line, so a scene's
timing is the length of its lines. Where Rebirth speaks the PC's recording of
a line the DS also has (the same name, rebirth_events.py), the DS's
recording is often longer (in the main hall 0.1 to 0.9 seconds a line), and
the scene ran ahead of the DS's. This writes, per stage table and line, how
many updates (30 a second) the DS's recording lasts where that is longer than
ours; the game keeps the line's wait on that long (SoundSystem.cpp). A line
the DS's recording is shorter for keeps ours: the next line waits for our
recording to end anyway, so a shorter wait would only stop the game there.

Out: REBIRTH/RBVOXLEN.BIN - 'RBVL', u16 lines per stage table (5), then per
line a u16 (0: ours as it is).
"""
import math
import os
import struct
import sys
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cart import Cart                                           # noqa: E402
from knife_sounds import Sdat                                   # noqa: E402
import rebirth_events as rev                                    # noqa: E402


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    rom, game, overrides = sys.argv[1:]
    raw = Cart(rom).file('data/sound_data_evil.sdat')
    sd = Sdat(raw)
    names = rev.strm_names(raw)
    info = sd.info(7)
    by_name = {}
    for i, n in enumerate(names):
        if n and i < len(info) and info[i]:
            by_name.setdefault(n.lower(), i)
    pc_files = {}
    for root, _, files in os.walk(game):
        for f in files:
            if f.lower().endswith('.wav'):
                pc_files.setdefault(f.lower()[:-4], os.path.join(root, f))
    tables = rev.pc_voice_names()
    out = bytearray(b'RBVL') + struct.pack('<5H', *[len(t) for t in tables])
    longer = 0
    for t in tables:
        for name in t:
            k = name.lower()
            frames = 0
            if k in by_name and k in pc_files:
                s = sd.fat(struct.unpack_from('<H', sd.I, info[by_name[k]])[0])
                ds = struct.unpack_from('<I', s, 0x24)[0] / struct.unpack_from('<H', s, 0x1c)[0]
                w = wave.open(pc_files[k])
                pc = w.getnframes() / w.getframerate()
                if ds > pc:
                    frames = int(math.ceil(ds * 30))
                    longer += 1
            out += struct.pack('<H', frames)
    path = os.path.join(overrides, 'REBIRTH', 'RBVOXLEN.BIN')
    open(path, 'wb').write(out)
    print('%s: %d lines, %d the DS waits on longer' % (path, sum(len(t) for t in tables), longer))


if __name__ == '__main__':
    main()
