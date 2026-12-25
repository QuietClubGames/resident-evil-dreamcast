# Dreamcast performance investigation

Status: investigation report, 2026-10-14. Nothing large has been rewritten yet;
the changes already made are listed under "Done so far". The real console is
the target: every figure below says whether it was measured on a Dreamcast, in
Flycast, or is a suspicion.

## How to read the figures

The diagnostic overlay (both triggers + Y; press twice for the PROFILE page)
measures each camera angle separately, from 45 updates after the camera comes
up, and only while the overlay is hidden. An "update" is one pass of the game
(logic and drawing). The game is meant to run 30 updates a second, one every
33 ms.

The game never skips logic to catch up (`main_kos.cpp`: a late update moves the
deadline to the time it finished). So when an update takes longer than 33 ms
the whole game slows down - movement, animation and enemies alike - and a
faster update brings it back to its intended speed. None of the work below
changes how many updates run or what each one simulates.

## The scene: 2F corridor (room 201, camera 1), three zombies and Chris

**Dreamcast, before commit fc23b65** (owner's photos):

| | |
|---|---|
| Pace | 44 ms between updates on average; 83 of 94 updates late (about 22 a second) |
| Average update | 38.8 ms |
| Game logic | 5.2 ms, of which scene preparation 4.7 (enemy model queuing 3.1, player 1.0); enemy AI 0.2, player 0.1, room scripts 0, camera check 0 |
| Model transform, lighting, collection (XF) | **17.3 ms** |
| Depth sort | 1.1 ms |
| Triangle hand-off to the PowerVR queue (DRW) | **9.6 ms** |
| 2D | 0.4 ms |
| PowerVR wait and present | 0.4 ms |
| Everything else ("rest") | **4.8 ms** |
| Slowest update | 62 ms |

**Flycast, current build (7f69ab2)**, same camera, same three zombies:

| | |
|---|---|
| Average update | 24.9 ms |
| Game logic | 4.2 ms (scene preparation 3.3: enemy model queuing 2.1, player 0.7) |
| XF | 7.4 ms: vertices transformed and lit 3.2, triangles culled and collected 4.1 |
| Sort | 1.2 ms |
| DRW | 5.9 ms: walk 1.2, hand-off 3.7, room masks and shadows between triangles 0.9 |
| PowerVR wait | 5.6 ms (emulator only: 0.4 ms on the console) |
| Per update | 66 model objects, 8202 vertices read, 1567 of them distinct, 1335 triangles kept, 60 async hand-offs taking 1.9 ms, 2.9-4.1 ms in the audio mixer, 0 texture uploads |

The emulator runs this code faster than the console (24.9 against 38.8 ms
before the latest changes) and does not charge realistically for memory
traffic, so its figures show where time goes, not how much a console will
save. The console figures for the current build are still needed (see "Next
measurement").

## Findings

### 1. Model pass: per-vertex work (XF) - measured on the console

`FlushTmdObjects` (src/game/TmdRenderer.cpp). Each body part's vertex buffer
stores every corner of every triangle separately, so a mesh vertex shared by
six triangles is read six times. The PC code removed the repeats with a hash
lookup per vertex, every frame - on the console that lookup was itself a large
share of the 17.3 ms. Lighting turned every normal into view space and
unpacked the ambient colour (three divisions) per vertex.

*Evidence:* console XF 17.3 ms. In Flycast the vertex step was 7.1 of 9.5 ms of
XF in the main hall; 6216 vertices were read there for 1250 distinct ones.

*Done (fc23b65):* each mesh's repeats are worked out once and remembered;
only distinct vertices are transformed and lit; the lights are turned into
each object's own space once per object. Flycast, main hall: XF 9.5 -> 5.2 ms,
whole update 21.5 -> 16.7 ms; pictures identical. Console confirmation pending.

### 2. Model pass: per-triangle work - measured in Flycast, part of the console's XF and DRW

After the vertex step, each input triangle is checked (index range, near clip,
back face) and every kept one is written as a 136-byte record (`TmdTri`: 30
floats) into a pool of 8192; the records are sorted, then read back in depth
order and converted into PowerVR vertices: one division for depth and four
float-to-integer conversions for colour per corner, 96 bytes of vertex and 16
of state per triangle.

*Evidence:* Flycast, corridor: triangle step 4.1 ms for 2734 input triangles,
hand-off 3.7 ms for 1335 kept. The 136-byte records (about 180 KB a frame,
written then read back in sorted, scattered order) are far larger than the
SH-4's 16 KB data cache; the emulator does not charge for those misses, the
console does - a likely reason the console's XF and DRW are both larger.

*Done (fc23b65):* the hand-off works out list, draw state and texture mapping
once per batch instead of per triangle, and takes the sorted triangles by
pointer instead of copying each into a batch first.

*Proposed:* see Tier 2, item A.

### 3. Software audio mixer - measured in Flycast; console figure pending

`mix_callback` (dreamcast/port/audio_kos.cpp). Every sound the game plays is
mixed by the main CPU into one 22.05 kHz stereo stream; the AICA sound chip
only plays the result. For every output sample and every playing sound it
does 64-bit position arithmetic, end-of-sound and disc-stream checks, an
envelope step, and two chains of multiplies (gain, envelope, volume level)
per channel. The compiler turns the constant divisions into multiplications,
so the cost is the amount of work, not division.

KOS asks for audio about every 186 ms, 4096 samples at a time, so the mixer
runs in bursts in its own thread and lands in whatever part of the frame is
running then.

*Evidence:* Flycast: 0.85 ms per update in the main hall (music and voices),
2.9-4.1 ms per update in the corridor (the zombies' sounds as well). More
zombies means more sounds, so this grows exactly where the slowdown is. The
bursts are a plausible cause of the console's 4.8 ms "rest" and of slow-update
spikes, but that is not yet measured on the console.

*Proposed:* Tier 1 item 1 (rewrite the loop, same output), Tier 2 item D (let
the AICA mix).

### 4. Async hand-offs are KOS thread switches - measured in Flycast

`ExecAsync` (dreamcast/port/TaskScheduler_KOS.cpp). The PC engine's task
system switched stacks with a few instructions; the port gives each game task
a KOS thread and hands control over with semaphores. When a task calls
`ExecAsync`, the scheduler thread runs the callback and the task resumes at
once, in the same update - two full thread switches. `render_entity` calls it
for every body part of every character every frame (`FUN_00483080` ->
`AsyncCreateTmdObject`), where the callback only looks up an object that
already exists.

*Evidence:* Flycast, corridor: 60 hand-offs per update taking 1.9 ms - most of
the 2.1 ms "enemy model queuing". 66 objects, so it grows with every character
and body part.

*Proposed:* Tier 1 item 2.

### 5. Double precision in per-frame code - found by disassembly

The build uses `-m4-single`, so `double` is real 64-bit arithmetic, and so is
converting an unsigned integer to float. Places that run every frame:

- TmdRenderer.cpp, the depth-ordered walk: `(float)maskDepths[...]` (an
  unsigned) - once per triangle, about 1300 times a frame.
- SpriteRenderer.cpp: `floor()` four times per room-mask sprite, and an
  unsigned-to-float conversion per effect sprite.
- GteMatrix.cpp `FUN_0040ac80`: a double square root and divisions per light,
  three times per character per frame.

*Evidence:* the double-precision instructions found in the compiled objects.
Each costs tens of cycles; together they are small, but free to remove with
identical results.

### 6. Depth sort - measured on both

`std::sort` of every kept triangle by depth, then OT depth, then index: 1.1 ms
on the console. A stable radix sort on the same keys gives the same order.

### 7. What is already cheap - measured on the console

These were suspected and are not the problem:

- Enemy AI and collision: 0.2 ms for three zombies. Player logic: 0.1 ms.
- Skeletal animation (joint matrices): about 0.2 ms for three zombies (Flycast).
- Room scripts and camera checks: under 0.1 ms.
- Ground shadows: 0.07 ms. Room objects: about 0.
- 2D: 0.4 ms.
- The PowerVR itself: 0.4 ms waiting. The graphics chip finishes in time; the
  CPU feeding it is the bottleneck. Its error counters (memory page, PVRERR)
  are there to catch overflows.
- Texture uploads during play: none (Flycast, corridor). Textures are converted
  and uploaded when a room or camera loads, not per frame.
- Triangle count as such: 1335 triangles a frame is well within the PowerVR's
  ability. The cost is the CPU work per triangle, not the number the GPU draws.

### 8. Room loading - from the code

Files are read 2048 bytes at a time into an unaligned buffer
(`read_cd_without_stream`, platform_kos.cpp) - deliberately, because KOS's
streaming read left a GD-ROM stream open that could hang an optical-drive
emulator. As a result every sector is a separate drive command. This affects
load times (behind the door animation) and the music feeder, not the frame
rate. Proposed: Tier 2 item E.

### 9. Memory over a long session

- The new remembered-vertex table drops a mesh's entry when its buffer is
  freed (7f69ab2), so it does not grow with play.
- Per frame nothing is allocated; textures and models are allocated on room
  loads. The memory page shows free heap (HEAP) and the largest free block
  (BIG): photographs of it after a long session would show fragmentation if
  it happens.

## Proposed work, in order

### Tier 1 - low risk, same results, high confidence

1. **Audio mixer loop.** Mix one sound at a time over the whole request
   instead of every sound per sample; compute each sound's gain and level once
   per request; check for the end of a sound once per run instead of per
   sample; 32-bit positions for sounds held in RAM; envelope steps only while
   a sound ramps in or out. Output identical, or within one least-significant
   bit of 16-bit audio. Expected: most of the 3-4 ms per update, and smaller
   bursts. Risk: audio glitches if done wrong - checked by comparing the
   mixed output of the old and new code sample for sample.
2. **Direct async calls.** When a task calls `ExecAsync` and the scheduler
   would run the callback and resume the task immediately anyway, call it
   directly on the task's own (256 KB) stack. Same order, same update.
   Expected: most of the 1.9 ms (Flycast) for four characters, more with more
   characters. Risk: a callback that depends on running on the scheduler's
   thread; each of the 30 call sites is to be checked.
3. **Double precision out of per-frame code** (item 5). Exact results.
   Expected: small (tenths of a millisecond).

### Tier 2 - larger changes, larger gains, review first

A. **Compact triangle path.** Work out depth reciprocal and packed colour once
   per distinct vertex; keep only 16 bytes per kept triangle (object, three
   corners, depth); build the PowerVR vertices straight from the per-vertex
   results at hand-off. Removes the 136-byte records, three of the four
   divisions and all float-to-integer conversions per corner. Expected: a large
   part of the triangle step and hand-off (together 7.8 ms in Flycast, more on
   the console). Risk: moderate - draw order and texture coordinates must stay
   exactly as now; compared frame by frame against captures.
B. **Radix sort** for the depth order (item 6). Same order. Expected: most of
   1.1 ms.
C. **SH-4 vector instructions** (`ftrv` 4x4 transform, `fipr` dot product, as
   KOS's `mat_trans_single3` and `fipr` provide) for vertex transform and
   lighting. Expected: a share of the vertex step. Risk: low-moderate (rounding
   differs in the last bit of a float; not visible).
D. **Mixing on the AICA.** The sound chip has 64 channels with hardware volume
   and pan; letting it mix moves the whole mixer off the SH-4. Risk: higher -
   sounds must live in the 2 MB of sound RAM (music keeps streaming), and
   volume, pan, looping and the "sound has finished" status the game waits on
   must behave exactly as now. *Done for short sounds (2026-10-16), see the
   results log.*
E. **Multi-sector disc reads** for loading: read whole sectors into an aligned
   buffer with one drive command per run, without KOS's open-ended stream.
   Load times only. Risk: must be tested on an optical-drive emulator and a
   real drive.

Not proposed: lowering texture quality, removing shadows or effects, fewer
enemies, lower audio quality, a lower frame rate, or simpler models. None is
needed on the evidence above.

## Higher-detail models (Deadly Silence, about 1000-1200 triangles)

From the corridor figures, a character costs:

- a fixed amount per body part (about 17 parts per zombie): the async hand-off
  and per-object set-up;
- an amount per distinct vertex (transform and lighting);
- an amount per input triangle (culling and collection) and per kept triangle
  (hand-off);
- its share of the sort (grows slightly faster than the triangle count).

Nothing grows disproportionately: animation cost depends on the skeleton, not
the mesh, and lighting is per distinct vertex. So a 1100-triangle model costs
roughly 1.6 times a 700-triangle one in the per-triangle parts and the same in
the per-part ones. On the console today that is too much (the corridor is
already over budget); after Tier 1 and Tier 2 item A the per-triangle cost is
the part that shrinks most. How many such characters fit on screen at 30
updates a second has to be measured on the console after those changes - it
is not honest to give a number before then.

## Measurement in place

PROFILE page (both triggers + Y twice), per camera, slowest and average:

- Pace, total update, logic, model transform, sort, hand-off, 2D, PowerVR,
  rest.
- Logic split: room scripts, camera, enemies (AI), player, scene preparation.
- Scene preparation split (SCN): shadows, room objects, enemy joints and model
  queuing, player joints and model queuing, 2D effects.
- Model pass split (3D): vertices, triangles, walk, hand-off, masks.
- Counts (last line): async hand-offs and their time, audio mixer time, objects,
  vertices read and lit, triangles, texture uploads.

Memory page (both triggers + Y once): heap, largest block, VRAM, texture
counts, per-list triangle counts, the PowerVR's error events, the shadow
texture's state.

Cost of measuring: a few hundred timer reads and counter additions per update
(well under a millisecond); all of it is compiled only into the Dreamcast
build and can be removed with the overlay.

## Results log

Flycast figures are the average update on the 2F corridor's zombie camera
(room 201, camera 1, three zombies and Chris), from the same scripted run each
time (`schedule_hallway201.lua` in the harness). Console figures are added as
photos come in.

| Change | Total | Logic | XF | Sort | DRW | Mixer | Async |
|---|---|---|---|---|---|---|---|
| Before fc23b65 (console) | 38.8 | 5.2 | 17.3 | 1.1 | 9.6 | - | - |
| 7f69ab2 (Flycast) | 24.9 | 4.2 | 7.4 | 1.2 | 5.9 | 2.9-4.1 | 1.9 |
| Mixer a bank at a time (Flycast) | 23.4 | 4.1 | 6.9 | 1.2 | 5.8 | 1.3 | 1.9 |
| + skip the full-volume envelope step, async calls direct, no double precision in the walk and mask snapping (Flycast) | 21.0 | 2.1 | 6.6 | 1.5 | 5.6 | 0.85-0.9 | 0.06 |
| + compact triangle path (Flycast) | 19.1 | 1.9 | 6.5 | 1.5 | 4.2 | 0.5 | 0.06 |
| Radix sort in place of std::sort (Flycast) - tried, slower, not kept | 20.1 | 2.0 | 6.6 | 2.4 | 4.1 | 0.8 | 0.06 |
| + per-vertex work on ftrv/fipr (Flycast) | 18.6 | 2.0 | 5.8 | 1.2 | 4.6 | 0.6 | 0.06 |
| + primitives translated once per mesh (Flycast) | 16.8 | 2.1 | 3.8 | 1.2 | 4.7 | 0.85 | 0.06 |
| **9debb46 on the console** (owner's photos) | **22.7** | 2.8 | 5.3 | 1.6 | 6.6 | 0.9 | 0.1 |

On the console with 9debb46, same corridor and camera: pace 32 ms on average
(was 44), 75 of 226 updates late (was 83 of 94). Of the 22.7 ms average
update, 5.3 ms is now spent waiting for the PowerVR to finish the previous
frame (was 0.4) - the CPU finishes its own work in about 17.4 ms, half the
38.8 ms it took before. "Rest" fell from 4.8 ms to under 1 ms. Model pass on
the console: vertices 3.3 ms, triangles 1.9, walk 2.1, hand-off 3.8, masks
1.4. Per update: 62 objects, 7733 vertices read (1477 distinct), 1217
triangles, 56 async calls in 0.1 ms, mixer 0.9 ms. The slowest update (36
ms) had 14 ms of game logic of which the measured parts (scripts, camera,
enemies, player, scene) account for only 2: something else in the game task
spikes now and then.

The compact path's arrays take about 524 KB (16384 finished vertices of 16
bytes, 6229 triangles of 44 bytes) where the 30-float pool took 847 KB.

### Other screens (Flycast)

CPU time per update, without the wait for the PowerVR (which in Flycast
includes waiting for the next vertical blank on 60 Hz screens), from the
running averages `g_Re1DcRecentPhaseUs`:

| Screen | Pace | CPU per update |
|---|---|---|
| Title, character select | 16 ms | 0.4-1 ms |
| Main hall, opening cutscene (four characters) | 33 ms | about 11 ms |
| Status screen | 16 ms | about 1.8 ms |
| Item check (3D knife) | 16 ms | about 3.4 ms |
| Map | 16 ms | about 1.8 ms |
| 2F corridor, three zombies | 33 ms | about 15.7 ms |

Menus run at 60 Hz and have a 16 ms budget; they use a small part of it.

### Long play (Flycast)

A soak test changes room through the debug menu again and again (16 room
entries, including the corridor's zombies and a death) while the heap, VRAM
and texture counts are logged. Free heap moves between 3.5 and 4.8 MB with the
room and comes back to the same figure in the same room; the heap's high-water
mark does not grow after the first change; VRAM free and the live texture
count repeat room for room; no texture failed to load.

The model pass's per-mesh caches (distinct vertices, translated primitives)
first lived on the heap. They are small (about 115 KB in that test) but are
made between a room's large temporary buffers, and the heap's high-water mark
ended about 0.5 MB higher than with no caches at all - fragmentation, not size
(checked by a build with the caches turned off). They now live in a pool of
their own (192 KB, first fit with coalescing; the memory page's MESHCACHE line
shows use, peak and refusals; a refusal only sends that mesh down the slower
path). Peak use over the soak: 79 KB, nothing refused, back to under 1 KB at
each room change.

The mixer's output is checked identical to the original's, sample for sample,
by `dreamcast/port/tests/audio_mix_test.cpp` (20,000 random situations). The
compact triangle path is checked by building with `RE1DC_VERIFY_MODEL_PASS`
defined in TmdRenderer.cpp and MarniDX_KOS.cpp: every PowerVR vertex is made
both ways and compared, and `g_Re1DcModelVerify` counts the comparisons and the
differences (5.16 million vertices, none different, over the regression tour:
prologue, main hall, item check, door animation, zombies, knife, map). The
vector-instruction vertex step (dreamcast/port/vertex_kos.cpp) cannot be bit
for bit - ftrv, fipr and one reciprocal per vertex round differently - so the
same build compares it with the C loop numerically (`g_Re1DcVertexVerify`):
1.45 million vertices, every position within a thousandth of a pixel, every
depth within a millionth, no clip flag or colour channel different. A console's
ftrv and fipr are less exact than Flycast's emulation of them; a colour channel
may differ by one step in 255 there. The triangle step's fast path
(`TmdEmitTriangles`, over each mesh's primitives translated once into
distinct-vertex terms) is checked against the general loop record by record
(`g_Re1DcEmitVerify`): 80,362 objects over the tour, none different.

### Hitches and judder (after 9debb46)

- **The mixer's bursts.** The console's slowest corridor update (36 ms) had
  12 ms of game logic that none of the measured parts accounted for; in
  Flycast the same kind of update showed the audio mixer taking 11 ms at once.
  KOS asked for audio 4096 frames (186 ms) at a time and the mixer did each
  request in one go, inside whatever update was running. The AICA ring is now
  8 KB per channel (2048 frames, 93 ms per refill; 186 ms per wrap, twice what
  had once proved too short), and the mixer takes its lock a 256-frame block
  at a time, so the game never waits on it for a whole refill. Flycast: the
  worst burst 11 -> 4 ms, the slowest update 30 -> 23.5 ms. Sounds also start
  sooner: 93 ms after the game asks instead of 186.
- **Judder.** Updates were started by the 33 ms clock, at any point between
  two of the display's vertical blanks, so some frames stayed on screen for
  three blanks and the next for one - even with every update on time. Counted
  in Flycast from the display's own frame-buffer address over 5 s of the
  corridor: 41 of about 150 frames uneven. Updates now start on the blanks
  (every second blank in play, every blank on 60 Hz screens): 26 uneven. The
  game then runs at 29.97 updates a second, the PlayStation's rate, instead of
  the PC pump's 30.3. What remains comes from frames whose work and drawing
  together run past the second blank; the profile page's SHOWN line counts
  frames shown for 1, 2 and 3+ blanks on the current camera so the console
  can say how much remains there.
- The profile's logic line now also shows MNU (game_loop between the camera
  check and the enemies) and OTH (everything else in the logic phase), and
  the counters time each game task.

### Short sounds on the sound chip (2026-10-16)

Every sound of up to 65,534 samples (the chip's loop registers are 16-bit:
nearly all effects; music and most voices are longer) is also copied into
sound RAM when it is loaded and played on two of the AICA's channels, one
sounding left and one right, each at the mixer's own gain for that side
(volume, pan, Game Config level) in the chip's 0.375 dB steps
(`audio_kos.cpp`, `aica_play`). The channel registers are written from the
SH-4: KOS's driver commands have 8-bit linear volume (6 dB steps near
silence) and 3 dB pan steps. 24 sounds at once; one that finds no channel or
sound RAM is mixed as before, as are music, long voices and films.
`g_optAicaMix` (debug menu, Quick Access -> SOUND CHIP MIX) puts every sound
back through the mixer, `RE1DC_AICA_MIX 0` builds without it.

Flycast, Arrange 2F hall with a zombie, 30 s of play: mixer 1.19 -> 0.51 ms
per update (what remains is the music and the stream's own work). The two
paths recorded from Flycast's output (SDL's disk audio driver) and compared
in 2 s stretches: each within 0.6 dB, the same clicks (none from sounds),
no sound missing or played twice. Sounds on the chip start about 0.1 s
sooner - the mixer's output waits half the stream ring (93 ms) before it is
heard - and the game's "has this sound finished" sees their real end, so
script waits on them end that much sooner too; both closer to the PC's
DirectSound. Copying into sound RAM: 99 ms over the run in Flycast, 7 ms
at most for one sound - Flycast's G2 bus timing is not the console's, so
the overlay's last line (CHIP ... COPY ... MAX ...) should be read on one.
The release of a stopped sound is the chip's (rate 31, a few ms) instead of
the mixer's 96-frame fade; its attack is immediate, as on PC.

**Off by default again (2026-10-16), pending a console test.** On the user's
console sounds went missing - every menu sound after the first, and some in
play. A key event (KYONEX) keys on only channels that are keyed off; a
one-shot that has played to its end is still keyed on, and the first version
cleared its key-on bit without an event, so a voice reused before any other
sound's event was keyed on from "on" and stayed silent. Flycast starts such
a channel anyway. `aica_retire` now makes the event as it retires a voice,
and a sound restarted on its own voice waits one sample period between its
key-off and key-on. Checked in Flycast (title and character select, chip on
and off, recorded); not yet on a console, so `g_optAicaMix` starts off - turn
it on in the debug menu to test it there.

### Hand-off and vertex step for the console's memory (after 2e542e3)

- The queue no longer stores a draw state per triangle: runs of triangles
  with one state are recorded once (`DrawRun`), and Present walks runs
  instead of every triangle three times. A verification build rebuilt the old
  per-triangle stream and compared fingerprints of every header and vertex
  sent: 4362 frames, none different.
- The model hand-off asks for the next triangle's finished vertices and
  texture coordinates ahead (they are scattered by the depth order), and
  claims each output vertex's cache line with movca.l instead of reading it
  from RAM first; the depth-ordered walk asks for its records a few ahead.
  The vertex step takes 1 / z from fsrra. Flycast does not model memory
  latency, so it shows nothing for these (or a little cost); the console
  decides. Outputs: checked identical (verification build over the tour).
- The PowerVR phase was assumed to be mostly waiting. Split in two (the
  profile's PVR WAIT and SEND line): in Flycast it is nearly all sending
  (3.8 ms in the corridor, 3.7 of it the punch-through list - about 2.6 us
  per triangle while the store queues wait on the tile accelerator), and
  0.002 ms waiting. If the console shows the same, vertex DMA (KOS's
  dma_enabled mode: the lists built in RAM and fed to the TA by DMA while the
  CPU starts the next frame) is the next large change.

### Console: 2F stairs, three zombies (after 0bd9c39)

The console's profile page, camera 1 of the stairs room off the 2F corridor
(stage 2, room 1), Chris and three zombies:

| | ms |
|---|---|
| Mean update | 23.3 (logic 2.9, XF 5.8, sort 1.8, draw 7.0, 2D 0.4, PVR 4.8) |
| Slowest update | 29 |
| PVR | WAIT 0, SEND 4.7 - all of it sending, as in Flycast |
| Pace | average 33, longest 44, 38 of 102 updates late |
| Frames shown | 22 for one blank, 59 for two, 21 for three or more |
| Geometry | 8127 vertices (1575 lit), 1382 triangles, 69 objects |

No update came near 33 ms, yet a third started late and one frame in five
stayed up for three blanks: the time was lost between updates. The game
thread waits for its blank in genwait; the vertical-blank interrupt wakes it,
but KOS only makes a woken thread ready - with the processor idle (the idle
thread sleeps in arch_sleep) it switched to the game at its next scheduler
tick, every 10 ms (THD_SCHED_HZ 100). Updates began anywhere from 0 to 10 ms
after their blank, and those past about 4 ms finished after the blank their
frame was due on. The interrupt now asks for the game at once
(thd_schedule_next) when the game is waiting for a blank. The profile page's
SHOWN line gained WAKE: updates begun under 1 ms after their blank, 1-3,
3-6 and over 6 ms after.

Flycast, the 2F corridor, about 930 updates standing still:

| | before | after |
|---|---|---|
| WAKE <1 / 1-3 / 3-6 / >6 ms | 117 / 191 / 282 / 333 | 920 / 0 / 3 / 0 |
| Frames shown 1 / 2 / 3+ blanks | 134 / 661 / 134 | 0 / 929 / 0 |
| Updates late (gap over 34 ms) | 320 | 40 |

This was most of the remaining judder, in the emulator as well as on the
console, and nothing to do with how much work a frame has. PVR SEND (4.7 ms,
a fifth of the update) is the next large item: vertex DMA.

## Next measurement

On the console, with the current disc (7f69ab2 or later): play the corridor
with the three zombies with the overlay off, then open the PROFILE page and
photograph it. That gives the console's figures after fc23b65 and the first
console readings of the mixer (MIX), the async hand-offs (ASYNC) and the
geometry counts, which decide the order of Tier 1.
