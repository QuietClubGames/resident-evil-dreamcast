"""REBIRTH MODE's footsteps: Deadly Silence's own, from its sound archive.

    rebirth_steps.py ROM OVERRIDES_USA

ROM            the Deadly Silence (USA) cartridge image (.nds)
OVERRIDES_USA  dreamcast/overrides/USA

The DS player's step (0x20ac214) looks up the floor under the player in the
room's footstep zones, turns its value into a row of three sounds (tables
0x2121d40 and 0x2121e08; RebirthPlayer.cpp has them) - walking, running and
a third step - and plays that sound of SEQ_SE_FOOT, the sequence archive of
the steps (its sequence n is sound n; 0 is the silent SE_MUON). In the water
of an effect zone it takes row 16 instead.

Each sequence is written as knife_sounds.py writes Master of Knifing's: its
notes at their pitch under the DS's envelopes, with the entry's volume.
Writes REBIRTH/FTnnn.WAV for the sounds 1..47 the rows name.

The floor values are the DS's own: its rooms keep the PC's footstep zones
(the same rectangles in 159 of 160 rooms) but number each floor by material,
1..47 across the game, where the PC's are offsets into the room's own sound
table. So the DS's zones are written too, as REBIRTH/RBSTEPS.BIN: "RBST",
u16 room count, u16 0, then per room u8 stage (ours, as rebirth_rooms.py
numbers them), u8 room, u8 zone count, u8 0, u32 offset; at each offset its
zones, five u16 each (x, z, width, depth, floor value), in the DS's order.
Every record of a room has the same zones.
"""
import os
import struct
import sys
import wave

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cart import Cart                                           # noqa: E402
import knife_sounds as ks                                       # noqa: E402
import rebirth_rooms                                            # noqa: E402

SSAR_FOOT = 3
SOUNDS = range(1, 0x30)         # every sound 0x2121e08's rows 0..16 name


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    rom, out = sys.argv[1:]
    sdat = ks.Sdat(Cart(rom).file('data/sound_data_evil.sdat'))
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    total = 0
    for number in SOUNDS:
        rate, pcm = ks.render(sdat, SSAR_FOOT, number)
        with wave.open(os.path.join(folder, 'FT%03d.WAV' % number), 'wb') as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(rate)
            w.writeframes(struct.pack('<%dh' % len(pcm), *pcm))
        total += len(pcm) * 2
    print('%d steps, %d KB of samples' % (len(SOUNDS), total // 1024))
    write_zones(rom, folder)


def write_zones(rom, folder):
    recs = rebirth_rooms.records(rom)
    rooms = []
    for (s, r), lst in sorted(recs.items()):
        if s in (1, 2) and (s + 7, r) in recs:
            continue                                # the stage 8/9 copy stands for it
        rec = lst[0]
        if len(rec) < 0x68:
            continue
        at = struct.unpack_from('<I', rec, 0x54)[0]        # the PC header's 0x5C
        if at == 0 or at >= len(rec):
            continue
        n = rec[at]
        rooms.append((rebirth_rooms.SECOND_COPY.get(s, s) - 1, r, rec[at + 2:at + 2 + n * 10], n))
    head = b'RBST' + struct.pack('<HH', len(rooms), 0)
    base = len(head) + 8 * len(rooms)
    table, blobs = b'', b''
    for stage, room, zones, n in rooms:
        table += struct.pack('<BBBBI', stage, room, n, 0, base + len(blobs))
        blobs += zones + bytes(-len(zones) & 3)
    with open(os.path.join(folder, 'RBSTEPS.BIN'), 'wb') as f:
        f.write(head + table + blobs)
    print('RBSTEPS.BIN: %d rooms with floors' % len(rooms))


if __name__ == '__main__':
    main()
