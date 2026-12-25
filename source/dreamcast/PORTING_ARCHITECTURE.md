# PC game logic to Dreamcast: opening-room port

This is the implementation boundary for the first *runtime* room. The current
Dreamcast program is a playback prototype, not yet a port of the PC game loop.
Keep its PC captures as test fixtures, not as production event data. Do not
change the separate DC Project.

## Source of truth

The 1997 USA PC decomp in `src/game/` is the behaviour specification. The
original ROOM1060/ROOM1061 RDT files and EMD/TMD models are data. The PC
opening traces in `dreamcast/reference_*` are regression oracles, not scripts.
Unknown original behaviour must be checked against ResidentEvil.exe/Ghidra;
do not fill gaps with a guessed timeline.

The first-room execution chain is:

1. `src/platform/win32/main.cpp:RunMessageLoop` limits gameplay updates using
   the original 33 ms interval. The VGA display refresh rate is not the event
   update rate.
2. `src/game/GameLoop.cpp` invokes room-event processing and the entity update
   tasks. `src/game/RoomEvents.cpp:room_events_check` runs eight event slots;
   several commands execute in a *single* update until a wait yields. A VM
   that executes one opcode per displayed frame is incorrect.
   `src/game/TaskScheduler.cpp` is also a real dependency: its non-MSVC path
   uses `ucontext.h`, absent from the installed SH-4 toolchain. KOS has native
   threads, but simply swapping schedulers would change task order. A
   Dreamcast implementation must preserve the PC task yield/resume contract.
3. The event VM's state-1 commands configure the selected entity. The
   behaviours in `src/game/entities/CharacterNpc.cpp` and
   `src/game/PlayerAnimations.cpp` advance animations via `Joint_move`. Their
   completion flags determine when the VM can continue. The VM therefore
   cannot be ported faithfully by copying script bytes alone.
4. `src/game/CmdFunctions.cpp` runs SCD commands from the RDT: camera locks,
   speech, messages, effects and room state. For example ROOM1060 event 0
   explicitly requests bank-2 sound IDs 0x17 and 0x18. In the room-6 table
   (`src/game/SoundTables.cpp`) ID 0x17 is `S&W+1`, while 0x18 is null.
5. `src/game/SoundSystem.cpp` resolves positioned effects and footsteps from
   the room sound table. Capturing only `PlayEntitySnd` does not capture every
   `Play3DSnd` or script-triggered sound.
6. `src/game/Rendering.cpp`, the room camera/mask data and the entity joint
   matrices determine the final picture. The Dreamcast renderer is the
   platform replacement for this output, not the source of scene timing.

## Present Dreamcast boundary

`dreamcast/Makefile` currently builds `main.c`, `scene_preview.c`, the movie
players, and `audio_mixer.c`. It does not compile the PC game engine. The
`opening_*.rply` files are approximately 1.6 MB (Chris) and 2.0 MB (Jill)
and contain one captured pose per PC update. `scene_preview_advance` uses a
33 ms delay after the previous update; over-budget rendering therefore causes
slow motion. The present sound staging loads only four room footsteps, so the
opening's `S&W+1` effect is absent. Neither behaviour should become part of
the runtime port.

## Hardware constraints to measure, not assume away

The retail Dreamcast has 16 MB main RAM, 8 MB PVR VRAM and 2 MB AICA sound
RAM. KallistiOS exposes PVR scene submission and VRAM accounting, AICA
streaming, and disc reads. The port must keep its working set bounded and
measure CPU drawing, PVR wait/submission, audio refill and disc I/O on a
retail machine. Source documentation:

- https://kos-docs.dreamcast.wiki/group__hw__memsizes.html
- https://kos-docs.dreamcast.wiki/group__pvr__addresses.html
- https://kos-docs.dreamcast.wiki/group__pvr__mem__mgmt.html
- https://kos-docs.dreamcast.wiki/group__audio__streaming.html
- https://kos-docs.dreamcast.wiki/group__gdrom.html

## Implementation gates

1. **Make an isolated opening-room logic target.** Share or adapt the PC's
   `RoomEvents`, SCD command, entity-animation and `Joint_move` behaviour
   behind Dreamcast platform interfaces. It must load the original RDT and
   models. Avoid a second, guessed interpreter. The existing Dreamcast
   prototype remains usable until this target is verified. Initial SH-4
   syntax checks now pass for `GameLoop.cpp`, `RoomEvents.cpp`,
   `CmdFunctions.cpp`, `CharacterNpc.cpp`, `PlayerAnimations.cpp` and
   `SoundSystem.cpp`; the optional PC trace's `std::snprintf` calls were made
   compatible with the SH-4 C++ library. This is only a *syntax* check, not a
   link or runtime proof. The task scheduler is the first confirmed structural
   blocker (`ucontext.h` missing). `dreamcast/port/TaskScheduler_KOS.cpp`
   now supplies a KOS-thread/semaphore implementation of the PC's cooperative
   three-slot scheduler. It links into the isolated
   `dreamcast/port/tests/task_scheduler_smoke.elf`; that ELF checks sleep,
   resume, chain and async-callback order, but has not yet been executed in an
   emulator or on hardware. A temporary cross-link of all 75 shared-source
   objects plus the KOS scheduler, anchored at `game_start` and `game_loop`,
   reduces the remaining unresolved boundary to actual platform
   implementations: DirectSound playback, MarniDX texture/back-buffer calls,
   controller presence, and file/path/input/debug functions. The first
   `dreamcast/port/platform_kos.cpp` adapter now provides real case-insensitive
   CD path resolution, file reads/writes, elapsed time, environment lookup and
   diagnostics. `dreamcast/port/input_kos.cpp` feeds Maple controller and
   optional keyboard state into the PC game's existing input layout.
   `dreamcast/port/audio_kos.cpp` implements the PC DirectSound bank contract
   over one persistent KOS stereo stream, including looping, volume, pan and
   short start/stop ramps. All 1,110 WAV files in the user's USA Sound and
   Voice folders have PCM formats supported by this adapter (8/16-bit,
   mono/stereo, 22.05/44.1 kHz). The SH-4 link probe now has no unresolved
   sound, controller, file, key or debug symbols. The remaining unresolved
   symbols belong to MarniDX graphics. None of these adapters has yet been
   executed in a live Dreamcast game loop.

   For that graphics boundary, `dreamcast/port/texture_convert.cpp` converts
   the PC renderer's BGR24/RGBA32 uploads to PVR-native RGB565, ARGB1555 or
   ARGB4444, selecting alpha format from the source pixels and padding edges
   without a black fringe. Its native tests pass. `MarniDX_KOS.cpp` now
   uploads those textures into VRAM, queues the PC draw calls, and submits
   background, depth-tested 3D/cutouts and blended geometry to PVR. It
   reports queue overflow rather than silently dropping triangles and waits
   before freeing a texture still used by the GPU. The isolated
   `dreamcast/port/tests/graphics_smoke.elf` cross-builds; it has NOT been
   executed on real hardware or in an emulator. With this backend the 75
   shared PC source files cross-link into a 5.5 MB audit ELF with no
   unresolved symbols, but that audit's `main` intentionally does nothing.
   A separate `dreamcast/port/build_live.sh cdi` target now adds a real KOS
   entry point, initializes the original PC game, and boots directly into
   `game_start` after global assets load. It reads the user's original USA
   asset tree from the disc; it does not use the replay/captured opening.
   Hold X on boot for Jill; the default is Chris. This selector and the
   title/prologue skip are explicitly test-only. The 422 MB CDI contains the
   original USA data except the Movie folder (unused by this direct-opening
   test), and its ISO directory has been checked at the Dreamcast session
   offset. The optimized ELF's text+data+BSS is about 9.6 MiB, leaving at
   most 6.4 MiB for heap, stacks and live assets on a 16 MiB machine before
   KOS overhead. The first hardware test DID boot, but failed visibly: the
   room image appeared as a smaller copy, text was misplaced, actors were
   hidden, and the event appeared to end early. Inspection found that direct
   boot skipped logos_state's 320x240 logical-resolution change and the
   character-select scenario flag, while the new PVR renderer guessed the
   background layer from its size. Those omissions have been corrected in
   source, but the fixes have NOT been validated on hardware. Frame rate,
   memory headroom, masks/layering, audio, and exact event parity remain
   unproven; the first CDI must not be called a faithful opening.

   The next live-test build retains the PC room-event and animation code and
   corrects one verified platform pacing mismatch: after a slow disc read it
   does not execute a burst of overdue game updates. It also reports slow or
   missing asset reads, all active event slots and event-0's RDT offset,
   player animation state, 3D queue/triangle counts, rejected PVR textures,
   clear colour, and a heartbeat if main_loop stops returning. These reports
   are diagnostics, not proof that the green background, missing actors, or
   apparent gunshot freeze are fixed. The current PC reference traces cover
   ONLY the main-hall segment: they end when the room changes, at Chris update
   1070 and Jill update 1353. The final `05 06 17 00` in ROOM1060/1061 event 0
   is an SCD **bit operation**, not a sound command: `0x17` is its flag operand.
   Gunshot effects occur earlier under actual SCD opcode `0x17`, and the PC
   game continues into the dining room. The
   ROOM1050/1051 RDTs contain subsequent event scripts, including character
   animation, sound and camera commands. The live port must continue through
   those scripts; treating the main-hall trace's END as the end of the entire
   opening was an incorrect scope assumption.

   The current isolated live CDI has since been rebuilt with three code-backed
   backend corrections, none yet hardware-validated: (1) KOS texture alpha and
   edge clamping now match the PC backends, instead of turning mask transparency
   into black rectangles and repeating the opposite texture edge; (2) the
   PowerVR translucent list now uses presort mode and keeps PC-submitted actor
   triangles, room masks, shadows and fades in one submission sequence rather
   than splitting them across hardware lists that always render in fixed list
   order; (3) the PC voice wait no longer destroys a spoken line after a fixed
   100,000-iteration spin, but waits for playback status while yielding to the
   AICA worker. The CDI is `dreamcast/port/build/live/RESIDENT EVIL 1.cdi`. These
   changes fix identifiable translation errors; they do not establish that
   narration is black, all models are visible, the whole Chris/Jill dining
   sequence runs, or that real-hardware timing and audio are exact. Those are
   explicit remaining test gates.
2. **Prove logical parity before presentation.** For Chris and Jill, compare
   every VM update against the existing PC traces: event-slot states and
   script offsets, character positions and joint matrices, camera, voice and
   all sound calls. A mismatch is a failed gate, not a cosmetic difference.
3. **Replace the captured renderer input.** Feed the Dreamcast renderer from
   live entity/joint state. Preserve original camera ordering, masks and
   lighting. Remove replay files from the runtime only after the live path
   passes the same visual checks.
4. **Prove timing on hardware.** The game logic must update at the PC's rate;
   rendering cannot add 33 ms of delay *after* each update. Measure the full
   frame and optimise the measured bottleneck until all opening poses can be
   presented at that rate. If a pose misses its deadline, report the miss;
   neither silent skipping nor slow motion counts as success.
5. **Prove audio parity.** Use the PC's final sound calls as the comparison
   point, including SCD sounds, footsteps and speech. Keep one persistent
   AICA output stream, log cue starts/ends and refill gaps, and check both
   scenarios on retail hardware.

This is a staged port. Gate 1 is not complete merely because the RDT is
parsed or the old replay runs at a different speed. A release CDI is not
accepted as a faithful opening until gates 2 through 5 pass.
