# Dreamcast bring-up target

This directory is an isolated KallistiOS target for the Resident Evil PC
decompilation. It does not modify or depend on files from the unrelated
`/home/user/dcproject` project.

The current bring-up follows the original decompiled startup path using assets
from the user's GOG installation:

1. Play `USA/MOVIE/capcom.avi`.
2. Play the title opening movie, `USA/MOVIE/OU.avi`.
3. Display `USA/DATA/TITLE.PIX` and the real controller prompt/menu atlas from
   `USA/DATA/t_start.tim` through PowerVR.
4. The first Start/A press opens NEW GAME / LOAD GAME. Confirming NEW GAME
   plays the original `USA/SOUND/evil01.wav` (the "Resident Evil" voice), as
   prescribed by `TitleScreen.cpp`. The title then follows that routine's exact
   30 Hz states 6, 7, 8, 9 and 4: four white-flash phases followed by the black
   fade into the character-selection screen. The menu item itself does not
   flash independently.
5. Display the genuine `SEL_BACK.PIX` background and composited Chris/Jill
   police cards from `Select_b.tim`. Left/Right runs the original 34-frame card
   swap, `Select06.wav` movement sound, scaling, depth swap, shadow and cursor
   animation. This screen uses the original menu-rate mode (about 60 Hz), not
   the title transition's 30 Hz mode. Start/A plays `Select05.wav` and follows
   the original transition timing.
6. At the handoff where `CharacterSelectionScreen.cpp`
   records the selected character and requests FMV 1, `PU.avi`, Chris plays the
   complete prologue. Jill follows `VideoPlayback.cpp` and omits original frames
   1778 through 1884, the Chris-only dialogue beat, before continuing the same
   movie. Start skips after the original 100-update grace period. Playback then
   displays the real stage 1, room 06, camera 0 background from `RC1060.pak`,
   matching the fresh `bio_card.dat` camera state. This is a first-room visual bring-up, not yet gameplay:
   masks, general script execution, camera switching, interactive movement and
   collision are not ported.
   An earlier test image had bright false-color flecks because our Python PAK
   decoder emitted the LZW KwKwK byte in the wrong order. The decoder is fixed;
   the staged image is now the original room pixels, with no cleanup filter.
   The room background defaults to the PC decomp's point sampling rather than
   bilinear smoothing. Press Y in the room to switch between them on hardware;
   this changes only presentation, never the source pixels.
   Both scenario RDTs and the real character EMDs are staged. The build now
   draws original meshes and transparent TIM textures projected through the
   currently scripted camera.
   The model TIM is a 256x256 image split into two 128-pixel halves with
   separate palette rows. The converter and UVs preserve that layout; an
   earlier 512-pixel atlas sampled the wrong colours on many triangles.
   Model triangles now use PowerVR's punch-through texture list and a real
   per-vertex depth value, so nearer limbs and faces can occlude farther ones
   instead of relying on whole-triangle draw order. The user has confirmed
   the model appearance improved on hardware.
   Character ground shadows use the original `DATA/KAGE.TIM` mask and the
   player/NPC quad dimensions from their initialization routines. Chris's
   initial special pose now comes from `ROOM1060.RDT`'s embedded player
   animation data. All eight `RC1060`-`RC1067` camera backgrounds and the
   eleven opening voice lines are staged for the live event runner. The short
   preview now follows Jill's first script camera cut, from 0 to 1 at update
   20; Chris's first cut occurs after this preview ends. Original RDT sprite
   rectangles and OSP foreground textures for cameras 0-3 are depth-tested
   against the characters. The user's PC installation has no matching OSP
   files for cameras 4-6, so none are fabricated.
   The first 48 room updates remain as a fallback visual preview. Jill's event-0
   walk targets and Chris's initial Wesker animation are taken from their
   separate RDT event scripts; movement is an approximation of the PC behavior
   functions, not execution of the full event system. Press X to replay the
   short preview from its beginning.
   Without the verified opening replay, that preview holds before later
   dialogue and event commands. Chris's preview includes Jill and Wesker; Jill's includes
   Barry and Wesker. Positions and facing angles are decoded from each RDT's
   fresh New Game player-pos and enemy-set commands.
   `tools/inspect_scene.py disc` now validates both RDT camera tables and all
   staged EMD triangle indices against the original files.
   `tools/prepare_scene_preview.py` bakes the EMD/EMW skeleton poses for this
   bounded event segment. The whole room event VM, live skeletal animation,
   and player control still need runtime implementations before this
   is playable.

The current test CDI contains PC-decomp-verified opening replays for both
characters: 1,071 room updates for Chris and 1,354 for Jill, ending at the
original room handoff. The opt-in `RE1_OPENING_AUTORUN=0|1` mode skips menus and
FMV but runs the actual PC room scripts unattended. `RE1_OPENING_TRACE` and
`RE1_OPENING_POSES` record, on the same update, executed camera and speech
cues, live joint matrices, active room sprites, and actor positions. The
recorder also marks the real next-room transition. `tools/pack_opening_replay.py`
rejects incomplete or frame-misaligned captures and creates compact `RPLY`
files. The Dreamcast renders the original EMD meshes and TIM textures through
those poses in real time; it does not store a movie or thousands of baked
triangle frames. The full openings therefore consume about 1.6 and 2.0 MiB
of system RAM, respectively, instead of an impractical full-length triangle
stream. The playback clock uses the PC game's 33 ms gameplay update interval;
the staged original voice lines start on the recorded event updates. The v4
replay also carries the PC trace's voice-playing flag and up to two original
room sound-effect calls per update.
The clock starts at the first room frame, after the last model-file checks,
so those disc reads cannot consume the first event updates. The renderer now
submits each distinct 33 ms pose once instead of redrawing it at display rate.
It advances only one update at a time: if drawing runs late, the sequence slows
as the PC loop does rather than jumping over poses or voice cues. When the PC
trace reaches a speech-wait boundary, the replay holds there until Dreamcast
speech has finished. Pressing X logs slow updates, the longest step, and
speech waits. Sustained timing still needs to be checked on real hardware.

Menu effects and room speech now use one persistent 22.05 kHz mono AICA PCM
stream with separate voice, music, and effects buses. The selected scenario's
speech clips are loaded before its replay clock starts; cue changes do no CD
I/O and no longer destroy/recreate the AICA stream. The active voice ramps in
and out to avoid hard sample discontinuities. The stream has a 4 KiB buffer
and a dedicated 2 ms refill worker; pressing X during the room replay logs
poll failures and refill/callback gaps that may put the buffer at risk. KOS
does not expose an exact hardware underrun count, so these are diagnostic
warnings, not proof of a particular audio fault. The music bus is available to the
mixer, but actual in-game music tracks and long-track streaming are not yet
implemented. Room models and ground shadows now use the PC
`MatrixToCamera`/Y-flipped TMD transform; `tools/compare_opening_projection.py`
checks captured frames against the decomp's transform sequence. Foreground
sprites write depth and use the room's reverse submission order; the prior
camera-0-to-3-only version still showed layering errors on real hardware.
Models now use each EMD triangle's original Gouraud normals, the RDT room
ambient, and its three lights with the PC renderer's distance attenuation and
diffuse-light convention. This replaces the former full-white vertex tint;
the resulting appearance has not yet been checked on Dreamcast hardware.
Chris's opening also mounts the original `WS212.TMD` handgun on Jill's recorded
hand joint. The PC `ROOM1060` setup gives her `behavior_flags=2`, and its
character loader obtains this separate mesh; it is not in the body EMD.

This is a faithful *replay of the PC engine's executed event*, not yet a
Dreamcast implementation of the interactive room event VM or game simulation.
It stops at the handoff to the next room, where gameplay would continue.
The PC issues footsteps from movement routines through `PlayEntitySnd`, with
the room's floor-zone sound table. Separate unattended PC runs captured those
calls and verified that their event states match the staged poses. Foreground
mask sprites follow the captured active flags for cameras 0-6. All seven use the
ROOM106 RDT's embedded TIM cutouts. A direct pixel comparison found that the
formerly used OSP01060..63 images differed greatly from their camera pictures;
the embedded TIM cutouts match the corresponding background to within about
0.4-2 RGB555 levels per opaque sample on average. Their appearance and depth
behaviour still need real Dreamcast verification. Successful compilation is
not proof of smooth playback.
Footsteps in both openings use PC-captured `PlayEntitySnd` update numbers and
the four room-106 floor samples from the original sound table. Five Jill
updates have two simultaneous footsteps; the replay and effect mixer preserve
both calls. The effect stream is currently mono, so the PC's 3D panning is
not yet reproduced. Other room effects and music still need porting.
Press X to restart the opening replay. If no verified RPLY file is staged, the
older 48-update preview remains available.

The current trial encodes the original 10 pictures per second as 320x240 RoQ,
with mono 22.05 kHz sound in the same file. The original MPEG experiment
could not decode fast enough on real hardware (maximum picture delay and an
almost empty ready-picture queue); raw YUV removed that decode cost but made
the trial disc too large for a full game. RoQ is a compact Dreamcast-oriented
candidate, not yet verified for picture quality or sync on real hardware.
The preparation step also
converts the TIM palette texture to ARGB4444 and resamples the title voice to fit
KallistiOS's short-SFX sample limit. All copyrighted outputs remain in the
ignored `disc/` directory and are never committed.

`src/roq_movie_player.c` uses the credited DreamRoQ decoder under
`third_party/libdreamroq/`, with an eight-picture queue (2 MiB), a 128 KiB
audio ring, and two 512x256 RGB565 textures. Playback preloads pictures and sound, then
starts the sound and video clocks together. Every original picture is presented
in order; the player measures lateness rather than intentionally skipping.
Hold X during a movie for a hardware diagnostic: red boxes show maximum picture
lateness, cyan boxes show pictures waiting, and magenta signals a sound underrun.
Start skips after the original opening grace period. No real-hardware success
claim should be made until those measurements and subjective quality are checked.

The trial movies retain the PC originals' native 320x240 resolution and are
displayed at 4:3. PowerVR requires a 512x256 texture backing the 320x240
image; texture coordinates exclude the invisible padding. The vendored decoder
uses full-range RoQ YUV conversion and rounds to the nearest RGB565 color
level. Truncating instead caused a measurable dark bias on the Dreamcast path.

The application owns the queue, clock, PowerVR presentation, audio stream, and
cancellation in `src/roq_movie_player.c`; DreamRoQ supplies only RoQ decoding.
Movie playback now waits for the decoded soundtrack to finish as well as the
last picture, instead of shutting the AICA stream down at the video boundary.
The earlier MPEG and raw-video experiments remain in source or under `patches/`
for comparison but are excluded from the disc. DreamRoQ's KOS-style license is
included at `third_party/libdreamroq/LICENSE.KOS`; its original authors are
Mike Melanson and Josh Pearson, with the library fork by lerabot.

From Ubuntu WSL:

```sh
cd '/mnt/c/Users/user/Documents/Decomp RE1/re1-dreamcast/dreamcast'
. /home/user/kos/environ.sh
make cdi
```

Outputs are `re1dc.elf` for a loader/emulator and `re1dc.cdi` for a disc image.
Start skips the current movie. On the character screen, Left/Right changes the
character, A/Start confirms, and B returns to the title menu.
