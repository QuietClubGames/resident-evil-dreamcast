# The Director's Cut's Original mode against the PC game

A survey (2026-10-16) of what the Director's Cut (USA) changes in its
*Original* mode - the normal STAGE1..7 rooms, with Arrange off - compared with
the PlayStation original (USA and Japanese) and the PC game. Arrange mode is
covered elsewhere (AGENTS.md, Arrange mode; `dreamcast/tools/dc/arrange.py`).

## How it was done

The Director's Cut keeps one set of normal rooms for all its modes and steers
them with flags its program sets, all in bank 5 (`g_main_state_flags`):

| Selector | Meaning | Note |
|---|---|---|
| `0x2E` | Arrange mode | `MSF2_ARRANGE` in the port |
| `0x2D` | Beginner mode | main hall: starting health 180 (Chris) / 150 (Jill) instead of 140 / 96 |
| `0x08` | playing Jill | `MSF_CHAR_VARIANT`; the Director's Cut merged many Chris/Jill room files into one that tests it |

`cmd_bit_test` passes when *(flag set) XOR value* is 1, so `bit_test 05 2E 01`
reads "Arrange is off". Every room's initialisation, per-frame and event
scripts were read with those flags fixed (Arrange off, Beginner off, each
character in turn), if/else blocks resolved, and the result compared command
by command with the PlayStation USA, PlayStation Japanese and PC rooms.

Of 318 room files, 274 match the Japanese original, 261 the USA original and
245 the PC. The PC follows the USA layout; most of what separates it from the
Japanese and the Director's Cut is timing inside scripted scenes. 43 room
files match none of them - the Director's Cut's own Original-mode changes,
listed below. Camera angles are the same in all of them (the new angles are
Arrange's).

## The Director's Cut's own changes (Original mode)

Room numbers are file names: stage (1-7), room (hex), and 0 Chris / 1 Jill.

### Text and puzzle clues
- **Large gallery** (117, 617; crow room): two paintings' captions change -
  "Give Me Peaceful Sleep" becomes *"From cradle to grave."* and the "Give
  me the peace of death..." painting becomes *"The end of life."*
- **Guardhouse bar** (404): the clock-dial clue, which in the original only
  says "Some kind of a code...", shows the digits (four variants, two per
  character, chosen by a flag).
- **Dining room** (105, 605): a new examine message, *"There's a hollow
  space beneath the shield."*, and the Blue Jewel's record moved earlier in
  the script.

### Enemies
- **Large gallery, second visit** (617, 6171): five crows instead of four,
  repositioned.
- **Power maze 2** (5101, Jill): one more Chimera.
- **Stage 7 2F elevator passage** (7131, Jill): one more of the room's
  monsters (type 0x11).
- **Stage 6 F-passage** (603): a Hunter starts elsewhere.

### Items
- **Lab B3 private room A** (5091, Jill): ink ribbons x3 instead of x2, now
  shown as a model in the room.
- **Boiler room** (114, 614): the two green herbs' pick-up areas made
  smaller.
- **Main hall** (1061, 6061, Jill): an invisible scripted hand-out next to
  Barry gives item 0x0D instead of 0x31 (the lock pick) - to be checked in
  play.
- Which 3D model shows an item changes in 209/709, 210/710, 403, 50E1, 6181
  and 7170/7171 (no effect on play).

### Scenes, music and fixes
- **Front of attic** (20E): the camera is locked during two scripted moments.
- **Attic** (210, 710) and **lesson room** (70C): the music stops at a
  scripted moment.
- **Lesson room** (70C1, Jill): a scene's look-at and idle animation are
  reworked and the camera unlocks after it; collision changed in 70C0/70C1.
- **Large gallery, stage 6** (6170, Chris): the room is the first visit's
  again - a voice-only cue played here in the original (voice 0x54/0x64)
  is dropped; it still plays from the other rooms that use it.
- **Main hall** (106, 606): a check of "item picked up" replaced with the
  room's item flag (a fix).
- **Plant 42 room** (40C): an extra check before a room action is armed.
- **Lab entry** (5001, Jill): a flag is no longer cleared.
- **Lab B3 private room A** (509): room actions renumbered for the new item.
- **Main hall** (100, 1001): starting health is set through events so that
  Beginner mode can raise it; unchanged in Original mode.
- NPC walking grids added to 116, 209, 212, 40A and 616.

## Not changed

No camera angles, no backgrounds, no new cutscenes in Original mode. The
"reworked cutscenes" noted in `dc/arrange.py` turn out to be the small scene
changes above; the trap room's ceiling and Barry's model are handled by the
Director's Cut's program, not its room files.
