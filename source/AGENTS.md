# Resident Evil 1 for PC Decompilation Project

## What this is

A decompilation of the 1997 Resident Evil 1 PC release (the USA build, as shipped
by GOG — same binary as the 1997 retail disc). The code is reconstructed as a
Win32 C++ project that reproduces the original binary's behaviour, not a
redesign: original function and global addresses stay in comments, and the
original's quirks are preserved rather than cleaned up.

## Current state

- **USA port: function-complete and playable.** 1800 of 1801 in-scope game
  functions are implemented; the single remainder
  (`ent_setanim_walkto_helper`, `0x0040c3d0`) is documented. The Release build
  has been play-tested end to end by the user. Remaining work is bug fixes and
  new features — not finding missing functions.
- **JPN (Biohazard, MediaKite release): partial.** The Japanese text encoding,
  the message / item-name / item-description / font tables and the save/load
  screen strings are ported, generated into `src/game/JpnTextTables.cpp` and
  selected at runtime with `config.ini [Assets] Version=JPN`. Everything else
  that release has and the USA build does not is **not ported yet**.
- **Linux port: playable.** A native 32-bit binary (`-m32`) shares every game
  translation unit and swaps the platform layer plus the renderer backend
  (SDL2 + OpenGL 3.3 core, ffmpeg for FMV). Verified running on Ubuntu and
  CachyOS, keyboard and gamepad. See `docs/LINUX_PORT.md`.

## Project goal

The USA release is no longer the end of the project. The goal now is to **add
features from other RE1 releases** on top of this port, starting with the
Japanese MediaKite version. Extend behaviour; keep the existing USA behaviour
as the default so the two do not silently diverge.

## Ghidra programs

Two programs are available in the Ghidra project. Both are reverse-engineering
sources for this repo:

| Program | What it is | Use it for |
|---|---|---|
| `ResidentEvil.exe` | USA PC release (1997 / GOG) | the primary source — every address, function and global already in this repo comes from it |
| `Biohazard.exe` | Japanese MediaKite PC release | the features, text and data the USA build does not have; the JPN tables in `src/game/JpnTextTables.cpp` were generated from it |

- Query code through the MCP Ghidra server. **If the server is unavailable,
  stop and ask the user for help — do not guess code from memory.**
- Addresses differ between the two programs. If an address does not match what
  you expect, ask the user which program is currently loaded.
- When you port something from `Biohazard.exe`, name the program in the comment
  so it is not mistaken for a USA address, e.g. `// 0x004912C0 (Biohazard.exe)`.
- The entry point in the USA program is `main` at `0x00441350`.

## Reverse engineering rules

- Comment the original address of every function you rewrite and every global
  you declare.
- Name unnamed functions, globals and locals — and rename them in the Ghidra
  project too, so the next session sees the same names.
- Implement the dependencies of what you port. Do not stub or skip functions;
  this project keeps as much of the original code as possible.
- **Global placement.** Before defining a new global, read
  `docs/MEMORY_LAYOUT.md` and check its original address:
  - `0x00be41e0..0x00be9620` (game-init wipe range) → the global must also be
    cleared by `ResetGameStateBlock()` in `src/game/GameStart.cpp`. The old
    `.gwipe` / `.sched` / `.items` linker sections are **gone**; every global is
    now an ordinary definition and the wipe is an explicit per-name clear.
  - `0x00be9620..0x00be9a3c` (bio card / save block) → a `BioCardLayout` field.
  - Never rely on linker adjacency for a range operation (`memclr`/`memcpy`/
    pointer walk across two different globals) or for past-the-end addressing —
    model the range explicitly. Getting this wrong corrupts memory silently.
  - The "Mechanism" sections of `docs/MEMORY_LAYOUT.md` predate the section
    removal; treat them as history, not as instructions.
- If you cannot test a change yourself (i.e. playing the game), do not assume it
  is solved — ask the user to test and tell you the result.

## Tools (`tools/`)

`tools/` holds decompilation tooling and the verifiers whose artifacts live
there; `tests/` holds the test harness (`check_platform_boundary.py`,
`compile_linux.sh`, `rgba_to_png.py`). Keep that split.

Most tools read the original binaries (`assets/ResidentEvil.exe`,
`assets/Biohazard.exe`) or the shipped assets (`assets/USA|JPN/...`) and print
decoded data — they are how a table is confirmed against the original instead
of guessed. Run them from the repo root.

**Extraction from the original binaries**
- `decode_re1.py` — decode the game's custom text encoding (`PrintFormattedText` / `PrintText8x14` strings).
- `decode_msg_table.py` — decode the global message table from `ResidentEvil.exe` for comparison with the `STR()` sources in `Globals.cpp`.
- `extract_global_messages.py`, `extract_item_descriptions.py` (table at `0x004C6160`), `extract_string_table.py` — pull specific tables out of the original binary.
- `mine_effect_tables.py`, `gen_effect_c_tables.py` — mine the billboard-effect tables and emit them as C initializer lists for `EffectSystem.cpp`.
- `mine_room_scd.py` — dump and decode an RDT's per-frame SCD room script.
- `scd_widths.py` — derive SCD command argument widths from the original's dispatch table (`0x4c1110`).
- `progress_report.py` — how many original functions are implemented in `src/` (needs a Ghidra function-entry dump; see its header).

**Verifiers — run them after touching what they cover**
- `verify_msg_encoding.py` — replicates the `STR()` `Encoded` constructor and compares the encoded global messages against the original bytes.
- `verify_msg_fixes.py` — same idea for the fixed `STR()` sources, byte for byte.
- `audit_constants.py` — every number in a decompiled function that the original function's code does not have (default: the enemy code in `src/game/entities/`; `--exe` names `ResidentEvil.exe` if it is not in `assets/`). It catches mistakes like Yawn's starting state word (0x101 for 0x00010001). As of 2026-10-16 the enemy code's 44 reports were all read against the disassembly and none is a wrong number: compiler-built multipliers, offsets reached in two steps, the decomp's own range checks, table indices.

**Asset and file inspection**
- `dump_tim.py` — parse a PSX TIM and write a viewable PPM.
- `dump_esp_sprite.py` — decode a sprite region of an effspr TIM (pixels + CLUT, with the STP bit).
- `pak_view.py` — view `.pak` background images (LZW → TIM → PNG/PPM).
- `dump_room_masks.py` — per-camera room-mask (overlay) sprite tables from RDTs.
- `dump_init_doors.py` — init-script `door_set` records and other room-action entries.
- `dump_init_scd.py` — an RDT's initialization SCD (header `+0x60`).
- `dor_disasm.py`, `door_script_parse.py` — disassemble / parse the `.dor` door-animation scripts.
- `evt_disasm.py` — an RDT's SCD *event* scripts (the cutscene VM, not the command stream `mine_room_scd.py` handles).
- `sim_zone_walk.py` — simulate the zone-graph walkers with the original's exact memory model over real RDT zone tables.

**Japanese (Biohazard.exe)**
- `jpn_font_table.py` — glyph map of the JPN font (`data\FONT.TIM`).
- `jpn_msg_decode.py` — decode / re-encode the JPN text tables straight from the JPN executable.
- `gen_jpn_text.py` — generate the C++ side from those two (`JpnTextTables.cpp`, `JpnFontTable.h`, and `test_str_jp.cpp`).

**Editors (open in a browser, no build)**
- `rdt_event_editor.html` — RDT event editor; `node tools/test_rdt_editor.js` runs its headless tests (add `--quick` for assertions only).
- `save_editor.html` — PC save-file editor.

**Linux** — `package_linux.sh` and `elf_needed.py`; both are described in the Linux port section above.

`test_str_jp.cpp` is **generated** by `gen_jpn_text.py` — do not edit it by hand.

## Code style

- The original is C++ compiled into a Win32 game. The decomp follows that style
  and keeps the original's structure.
- Strictly 32-bit: no 64-bit libraries, types or arithmetic assumptions.
- Capcom's **Marni System** is a DirectX 5 wrapper over the PSYQ (PS1 SDK). On
  modern Windows it is backed by a DX11 / XInput layer (`MarniDX`,
  `MarniXInput`); on Linux by OpenGL + SDL2. Both keep the original Marni method
  set — see `docs/MARNI_SYSTEM.md`.

## Platform boundary

`src/game/` must stay OS-agnostic: no `<windows.h>`, no Win32 API calls.
Everything OS-specific sits behind `src/platform/` (`platform.h` plus `win32/`
and `linux/`). `tests/check_platform_boundary.py` enforces this in CI — run it
before committing.

## Linux port

- `CMakeLists.txt` is the source-of-truth translation-unit list for Linux;
  `Game.vcxproj` for Windows. **Keep both in sync when adding a file.**
- Backends: `src/platform/linux/{platform,input,audio,video,config,crash,main,stubs}.cpp`
  and `src/marni/MarniDX_GL.cpp` + `src/marni/MarniGLFuncs.{h,cpp}` (hand-rolled
  GL loader, no glad/GLEW).
- Build on a 64-bit host with 32-bit support (WSL Ubuntu 24.04 is the reference
  environment):
  ```
  cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release
  cmake --build build/linux -j
  ```
  Dependencies and the Arch/CachyOS package names are in the README.
- The binary can be launched from anywhere: assets and saves come from
  `config.ini` (`[Assets] Path`, `[Save] Path`), resolved against the
  **executable's** directory. Defaults are `<exe dir>/USA` and
  `<exe dir>/SAVE` (case-resolved against the filesystem).
- Headless test hooks (`src/platform/linux/main.cpp`):
  `--press <SDL scancode> <frame> [hold]`, `--capture <file> [frames]` (writes
  `RE1CAP <w> <h>\n` + RGBA; convert with `python3 tests/rgba_to_png.py`), and
  `RE1_DEBUGLOG=1` to append trace output to `re1_debug.log`. A fatal signal
  writes a symbolized `crash.log`.
- Portable bundle for other distributions: `bash tools/package_linux.sh` →
  `dist/residentevil-<version>-linux-x86/` (binary + bundled 32-bit libraries +
  launcher). Game data is never bundled.
- `python3 tools/elf_needed.py <binary>` prints the ELF class and `DT_NEEDED`
  order — use it when a run fails with "error while loading shared libraries".

## Dreamcast port (work in progress)

`dreamcast/port/` is a KallistiOS target that links the same game translation
units as the PC builds and replaces the platform layer and renderer
(`MarniDX_KOS.cpp`, PowerVR). `dreamcast/README.md` and
`dreamcast/PORTING_ARCHITECTURE.md` still describe the earlier opening-room
replay prototype in `dreamcast/src/`; trust the code over them.

- **Build** (WSL Ubuntu, after `. /home/user/kos/environ.sh`):
  `dreamcast/port/build_live.sh elf` or `... cdi`. It reads the user's own game
  data via `RE1_GOG_USA` and writes under `dreamcast/port/build/live/`. Objects
  are rebuilt by source mtime only - after a header change, touch its users or
  clear the build directory. Keep each ELF beside the CDI made from it: the
  on-console fault screen reports a PC that only that ELF can resolve.
- **Scope**: the disc boots through the original `logos_state` ->
  `title_state` -> character select path (New Game, Load Game, the idle
  attract demos). Holding X (Jill) or Y (Chris) at power-on takes the older
  shortcut straight into `game_start`. Saves go to the first memory card as
  `RE1dat<N>.dat`. Port-only changes to shared code
  go behind `RE1DC_DIRECT_OPENING_TEST` (the name predates the title boot);
  the PC behaviour must not change.
- **Movies.** The disc carries the game's own `Movie/*.avi` files,
  unconverted (Cinepak 320x240, PCM sound). `movie_avi.cpp` reads and
  decodes them and is portable: `dreamcast/port/tests/movie_decode_test.cpp`
  builds it natively and compares every frame of every file with FFmpeg, and
  checks the part reader used for the prologue's cut - run it after touching
  the decoder. `video_kos.cpp` is the `plat_video_*` backend behind
  `src/video/VideoPlayback.cpp`: it reads the file on the game thread, queues
  sound into the mixer (`Re1DcMovieAudio*`, `audio_kos.cpp`) and times the
  picture from the moment that sound is heard. `main_kos.cpp` runs
  `UpdateVideoPlayback` in place of `main_loop` while a movie is up, as the
  PC message loop does. Jill's prologue is two parts of one file;
  `Re1DcMovieThenFrom` tells the backend where the second starts so it reads
  across the join without a pause. Quick Access -> Movie in the debug menu
  plays any entry of the FMV table over the current room.
- **Emulator checks.** `build/flycast-diag/run-test.ps1` runs the current
  image in an off-screen Flycast, presses buttons from `schedule.lua` and
  saves captures at chosen emulated seconds. Use it before asking for a
  hardware test, and reset `schedule.lua` to no steps afterwards.
- **Emulator success is not hardware proof.** Three classes of fault show up
  only on a console:
  - *Alignment.* SH-4 raises an address error on a misaligned 16/32-bit
    access. Read words out of SCD, event and door-record bytes bytewise, and
    give every global of a `#pragma pack(1)` type `alignas(4)` if anything
    reaches it through an `int*`/`short*`. `-Wcast-align=strict` and a scan of
    the linked image for data objects that are not 4-aligned find candidates.
  - *Tile-accelerator limits.* A frame must fit the PVR vertex buffer; KOS
    only `dbglog`s an overflow. The backend budgets each frame and refuses
    triangles beyond it (`DROP` on the overlay).
  - *The background plane.* Pixels no primitive covers come out blue or
    green on a console, whatever `pvr_set_bg_color` was given; Flycast shows
    them black. The backend covers standalone screens (`Clear`) and frames
    with nothing drawn (`Present`) with a flat quad instead. A new path that
    presents a partly covered frame needs the same.
  - *Memory.* 16 MB of RAM and 8 MB of VRAM, with no paging. Static buffers
    come straight out of the heap; every texture is 16-bit.
- **Performance.** `dreamcast/PERFORMANCE.md` is the investigation of where
  a console's frame time goes (measured figures, findings, and the order of
  proposed work). Keep it current when an optimisation lands or a console
  measurement comes in.
- **Model pass speed.** `FlushTmdObjects` (TmdRenderer.cpp) is the frame's
  biggest cost wherever characters are on screen; the Dreamcast build has its
  own path through it, all behind `RE1DC_DIRECT_OPENING_TEST`:
  - each mesh's repeated vertices and its primitives are worked out once and
    remembered (`TmdVertexRemapFor`, `TmdPrimitiveProgram`), in a pool of
    their own (`TmdCacheAlloc`, 192 KB - on the heap they fragmented it), and
    forgotten when the mesh's vertex buffer is freed;
  - the distinct vertices are transformed, lit and finished for the PowerVR
    on the SH-4's vector instructions (`Re1DcFinishVertices`,
    dreamcast/port/vertex_kos.cpp);
  - triangles are kept compact (`TmdTriDc`: pointers to finished vertices and
    texture coordinates) and built into PowerVR vertices by
    `MarniDX::DrawModelTriangles`.
  `#define RE1DC_VERIFY_MODEL_PASS` at the top of TmdRenderer.cpp and
  MarniDX_KOS.cpp builds the general path beside the fast one and compares
  them (counters `g_Re1DcModelVerify`, `g_Re1DcVertexVerify`,
  `g_Re1DcEmitVerify`); run it after touching any of this.
  `ExecAsync` calls its callback directly (TaskScheduler_KOS.cpp), and the
  audio mixer's arithmetic is in `audio_mix.cpp`, checked against the original
  loop by `dreamcast/port/tests/audio_mix_test.cpp`. Short sounds (up to
  65,534 samples) skip the mixer: `audio_kos.cpp` copies them into sound RAM
  and plays each on two AICA channels it programs itself (left and right at
  the mixer's gains) while `g_optAicaMix` (debug menu Quick Access) is on -
  off by default until a console confirms the key-event fix in
  `aica_retire` (`dreamcast/PERFORMANCE.md`); `RE1DC_AICA_MIX 0` builds
  without it. To hear what
  Flycast plays, run it with `backend = sdl2` and `aica.Volume = 100` in
  `emu.cfg` and `SDL_AUDIODRIVER=disk`, `SDL_DISKAUDIOFILE=<file>` in the
  environment: the file is 44.1 kHz 16-bit stereo (put `emu.cfg` back after).
- **Draw order.** PowerVR renders opaque, punch-through and translucent lists
  in that fixed order, not in submission order. `append_triangle` chooses the
  list per primitive to preserve the PC painter order; read its comment before
  changing how anything is queued.
  Room masks (foreground cutouts) are painted, not depth-tested: in the
  punch-through list with a depth test they covered a character standing in
  front of them whatever the depths (room 5-14 camera 1, console and Flycast
  alike). `append_triangles_3d` puts a mask in the translucent list with no
  depth test or write, and every model triangle after the frame's first mask
  goes there too in order (`maskSeen`, like `blendedUnderlay`), so the model
  pass's depth interleave gives the PC's painter result. It costs
  translucent-list fill on a console: check the frame profile in busy rooms.
- **State-driven emulator runs.** `build/flycast-diag/exrun.py MODE [--pick N]
  [--jill] [--room STAGE ROOM] [--place X Z ...]` writes `schedule.lua` from
  the ELF's symbols: `extreme` (title -> BATTLE MODE -> PLAYER SELECT),
  `direct` (Y held at power-on with Extreme Battle on), `normal`. It reads the
  game's state each frame (flycast.lua's `plan.tick`), so it does not drift
  with timings; it jumps rooms by the debug menu and stands the player at each
  place 3 s apart, noting times in `state.txt`. `battle` mode with
  `--broom N` jumps into Battle Game room N; `--kill N` clears the first N
  enemy slots' status. Every run writes `trace.txt`: each change of room,
  battle room, message flags and LAST STEP (`g_Re1DcDoing`, the file or
  script step), frozen when the console restarts - how room 15's crash was
  found (a reboot in Flycast is a jump to address 0).
- **Room sweep.** `build/flycast-diag/roomsweep.py` (double-click: `Room sweep
  (overnight).bat`) loads every room file the disc has - Original, Arrange and
  Rebirth, Chris and Jill, 348 rooms a mode - with exrun.py's debug room jump,
  29 rooms an emulator session. A room is fine when the player got control in
  it; it fails when the emulator stopped, the serial output shows a stop
  screen, the game's state stopped changing, or control never came within 90
  emulated seconds. After a failure the emulator restarts at the next room.
  Results are kept room by room (`build/flycast-diag/roomsweep/results.json`,
  tied to the disc's date: a new disc starts a new sweep), so a stopped sweep
  carries on. The report is `Room sweep report.md` in the folder above this
  one: failures with the last game-state lines, the rooms with the least free
  heap, the slowest rooms. `--interp` runs the exact CPU; `--modes`, `--chars`,
  `--stages`, `--limit N` cut the run down. It checks loading only.
  Reading its report (learnt on the first full run, 25 Nov 2026): MOVED ON
  is a room whose own scene sends the player elsewhere (106 to 105 at the
  start, 310 to 305, 40C to 408 for Chris, 50D to 501, 512 to 50B, 606 to
  605) - not a fault. Thirteen room files are not rooms of their stage
  (`DebugRoomSelectable`, `NOT_ROOMS` in the script) and are left out.
  "Control" is bit 0x100 of `g_message_flags` only (`EXCTL=0x100` for
  `exrun.py`, whose own default also wants bit 0x4): bit 0x4 is the
  enemies' switch, and a room may hold it off until the player acts - room
  208/708 parks the corridor zombie that follows you in until you try the
  far door (zone 3, handler 9), and the player can walk meanwhile. Those are
  listed as HELD. A failure keeps a picture and the last state lines in
  `roomsweep/fail/`; `--only 208,20A` runs chosen rooms again. A second
  emulator can run beside a sweep from a copy of `flycast.exe`, `flycast.lua`,
  `emu.cfg`, `data/`, `exrun.py` and the two `.ps1` files in another folder.
- **Dreamcast memory: what the first full sweep found (26 Nov 2026).** The
  heap is 7.7 MB (from `_end` to the top of RAM). Three things were wrong:
  1. The debug menu's room jump kept a 768 KB buffer from its first use
     (`s_neighbourRdt`, DebugMenu.cpp) - so EVERY harness run and sweep had
     768 KB less heap than a player. It is freed after each look now. Heap
     numbers measured before this date with a room jump are 768 KB low.
  2. KOS allocated a fresh 256 KB stack for every game task: each door
     (`DoorAnimTask`), status screen, options screen, and each `Task_chain`.
     With the heap fragmented that failed even with 0.9-1.2 MB free:
     "Failed to create Dreamcast game task" on leaving a dozen REBIRTH rooms
     in the sweep. `TaskScheduler_KOS.cpp` now keeps one stack block per slot
     for good (game task 256 KB, slot 1 96 KB) and joins a leaving thread
     before its block is reused. `g_Re1DcTaskStackUsed` is the deepest each
     has been (game task ~17 KB through a new game, rooms, the ending and
     its films; slot 1 ~15 KB for the status screen); the sweep report
     prints it, and a stack within 2 KB of full stops with its own message.
  3. `RebirthPlayer.cpp` took 0xE0000 for either moves file; it is sized per
     file now (221 KB back for Jill and Rebecca).
  REBIRTH MODE still stands about 1.8 MB over the plain game in every room:
  the player's DS moves (885 KB men / 696 KB women) and, once touched, three
  196 KB buffers kept for good - the puzzle file and its work area
  (`s_pzFile`, `s_pzWork`, RebirthPuzzle.cpp) and the item models
  (`s_rewardFile`, Rebirth.cpp). Its tightest room measured, courtyard 300
  as Chris, has 828 KB free on arrival and 628 KB at the lowest point of a
  door. Those three buffers are the next thing to give back if a room ever
  needs it. The same room's sounds (whole WAV files, ~1.4 MB) and the vertex
  arena are the plain game's too.
  To see who holds the heap: `Research/Session_Tools/2026-11/heapwalk.lua`
  with `probe.py` walks the allocator's blocks from the emulator and lists
  every one of 16 KB and more with its first words (RBAN, RBIT, RBPZ, RIFF).
- **The sweep of 26 Nov 2026 (disc of 00:46): 966 loads, 915 fine, 44 moved
  on, 7 flagged, none a memory stop.** The seven, all Jill's:
  20A in Arrange and Rebirth and 20B in Original - the balcony scene with
  Forest and Barry. The jump stands her where the scene's walk misses its
  mark (she ends at x = -372 and the scene waits for ever); through the real
  door from 208 the scene runs to its end in all three modes (checked).
  514 in all three - the heliport with a new game's flags; not judged.
  20D in Rebirth - the emulator closed, as in the old hunt for that room
  (Chris passed it this time). Tightest room after the fixes: Rebirth 513 as
  Chris, 941 KB free. Deepest stacks over the whole run: game task 16,424
  bytes of 262,144, door and menu task 12,396 of 98,304.
- **1 Dec 2026: Rebirth's three standing buffers given back; a camera hook for pictures.**
  The puzzle room file is read for the room's set-up only and freed at its end
  (`pz_file_done`, RebirthPuzzle.cpp); the room's copy is cut down to what it
  holds with `realloc` (a smaller block stays where it is in KOS's allocator)
  and freed at the next room; the item models file (RBITEMS.BIN) is read for one
  look inside `Rebirth_ItemModel` and freed (both its callers are a room's
  set-up), and a reward's model is freed at the next room. Courtyard 300 as
  Chris: 828 KB free on arrival before, 1,418 KB after; chest room 118 shows
  its chest (its copy is 135 KB).
  `g_sceneTestCut` (GameLoop.cpp, `Re1DcTestCut` in CmdFunctions.cpp): the
  harness writes camera + 1 and the room shows that camera, as
  cmd_current_cut_set would. For pictures: a player PUT somewhere is in none of
  the zones the current camera leads from, so the game never changes camera for
  him. `shots.py` schedule entry: `T pk:<address of _g_sceneTestCut>:NN+`.
  The room sweep now waits up to 330 s for a scene that is still plainly
  running (Jill's 514 is the two-minute scene with Wesker, which then goes to
  513 by itself - checked in Original and Rebirth) and lists a Rebirth door
  knife fight as a fight, not a failure (the tool does not fight; the player
  dies and a new game starts, which read as "stayed in room 106").
  The Rebirth half of the sweep on that disc (1 Dec, 322 loads): 305 fine, 13
  moved on, 4 flagged and none new - Chris 509 (a door knife fight started and
  was lost), Jill 20A and 70A (the balcony scene: the jump's placement, fine by
  the real door), Jill 20D (the old open one; this time no control rather than
  the emulator closing). Jill 702 and 703 stopped giving frames for 40 s at
  02:30 and passed when run again (--only): the PC was busy - the second
  stall came during the opening scene, before any room. Tightest room now:
  503 as Chris, 1.40 MB free. Deepest stacks: 16,816 and 12,292 bytes.
- **REBIRTH MODE shows eighteen rooms through the ORIGINAL cameras (1 Dec 2026).**
  Deadly Silence's rooms are the Director's Cut's NORMAL rooms; only the lab's
  505, 507, 511 and four mansion rooms (112, 113, 11C, 212, with their return
  twins) have Arrange's cameras there. A Rebirth game is g_arrangeMode 2 and
  used to take every Arrange file. Now `FileLoader.cpp` `ArrangeRedirect` looks
  in `rebirth/views.txt` first (made by `dreamcast/tools/ds/rebirth_views.py`,
  the first step of `Get Rebirth files.bat`): the room files of 107, 10B, 11A,
  201-204, 300, 400, 404, 607, 60B, 61A, 701-704 and 718 come from
  `rebirth/stageN/*.rdp` (the Director's Cut's normal room, rebuilt on the
  PC's) or are the PC's own ("name>="), and their pictures and mask pictures
  are the PC's. Arrange mode is untouched. The Rebirth converters read "the
  room a Rebirth game loads" through `rebirth_scenes.our_room` /
  `arrange_list`, which know that list - run rebirth_views.py before them.
  The whole story, the checks against the DS and what else moved:
  `Research/DS_Rebirth/FINDINGS.md`, "Which views Rebirth shows".
  The Rebirth sweep on that disc (322 loads): 320 fine or moved on, 2 flagged,
  both old - Jill 20A (the balcony: the jump's placement) and Jill 20D (the
  open one; the emulator closed). 503 and 509 met a door knife fight for both
  characters and were fine when run again with --only.
- **Backups and working files.** `Back up RE1.bat` writes a dated folder under
  `D:\RE1 backups`: a git bundle of every branch, the working files without
  build output, the emulator harness scripts (they live in the ignored
  `build/flycast-diag`), `Research`, the art folders, Claude's notes and the
  latest disc. Scripts written during a session belong in
  `Research/Session_Tools/` or `Research/DS_Rebirth/tools/trace/`, not the temp
  folder: a temp clean-up on 24 Nov 2026 took the DS screen-capture script.
  The owner's console checklist is `Hardware test checklist.md` in the folder
  above (the long record behind it:
  `Research/Hardware_Test_History_to_2026-11-25.md`).
- **Arrange ending rewards (the owner's choice, 25 Nov 2026).** With
  `g_arrangeMode == 1` the ending follows the Director's Cut's own code
  (`Research/Arrange_Audit/AUDIT_RESULT.md`, last section): the bonus and
  the rocket launcher for a clock of three hours or less (not the PC's
  no-save run), no Special Key and no machine gun, and for endings 6 and 7
  the Colt Python with `SCENARIO_FLAG_INF_COLT` (0x7A): an empty one is
  given six rounds (`weapon_autoaim_check`), shows no number on the status
  screen and makes no dry-fire click. Original and Rebirth keep the PC's.
- **Rebirth (Deadly Silence) enemies: two traps found on the sharks, 25 Nov 2026.**
  The record of each DS enemy port is `Research/DS_Rebirth/*_diff.md`; the port
  itself is `src/game/entities/Rebirth*.inc` over `RebirthEnemy.cpp`. (1) The DS
  calls its matrix-times-vector routine (0x20ae45c) with ONE vector as input
  and output in four places - the dog's and the shark's wall probe and set-up
  nudge - and the routine stores x before it works out z, so the result is
  not a rotation. `RebirthEnemy_ApplyInPlace` copies it; a DS routine that
  "matches the PC's" still needs its argument pointers looked at. (2) A DS
  model's rest pose is not always where its moves hold the parts:
  `dreamcast/tools/ds/knife_models.py` `MOVE_PLACES` lists the models whose
  part offsets are taken from the moves (the sharks so far; its comment names
  the others found and why some cannot be done in the PC move format).
- **Debug menu and presets.** Both triggers + X opens the port's debug menu
  (room change, inventory, flag editor, quick save/load to the memory card).
  Quick Access -> Presets loads ready-made game states from the disc: put
  PC-format save files in `dreamcast/presets/` as `preset01.dat` ..
  `preset32.dat` and `build_live.sh` adds them. The PC build writes the same
  format from its own F1 quick save (`[Debug] EnableDebug=1`).
- **Added controls.** `g_optQuickTurn` (back + run turns 180 degrees, as in
  RE3) and `g_optReloadButton` (X reloads the equipped gun while aiming) are port additions
  in `PlayerAnimations.cpp`, off by default and switched on in `main_kos.cpp`.
  The PC builds have no setting or button for them yet.
- **Title menu.** With `Data/MENUFONT.TIM` on the disc
  (`dreamcast/tools/make_menu_font.py`) the title types its menu in that font
  (`TitleScreen.cpp`, `display_texture_rect`): New Game, Load Game, Battle
  Game, Game Config, Extras. Only the first two lead anywhere so far; the
  table `s_titleMenu` is where the others get enabled. The font has capitals
  only; the sheet holds the selected entry's colours (a face and a shadow),
  the game darkens it for the rest and reads each letter's width off it.
- **Hold to repeat.** In menus a held direction presses again after 330 ms,
  then every 100 ms (`PlayerPad_Update`, InputSystem.cpp; the debug menu
  has its own in `DebugMenu.cpp`): while the menu task runs
  (`MSF_MENU_ACTIVE`) or the play loop is not running (`g_Re1DcPlayFrames`
  has not moved for 200 ms - play keeps `MSF_SCREEN_REBUILD`, so the
  screen-mode bits cannot tell). The title menu moves the way it is laid
  out (`title_menu_move`: left/right along the row; up/down to the same
  column of the row above/below), and so does NEW GAME's grid; neither goes
  round at an edge - RIGHT on ARRANGE MODE has to stay there (below).
- **Menu feel.** The port's menus use `MenuFeel.cpp`: the status screen's
  own sounds (`cursor` on a move or a value step, `decide`, `cancel`), a
  fade to black and back between screens drawn with the game's fade
  rectangle at the original Option Mode's speed (the menu draws it over
  itself, because the game's fade suspends task 0), and a slow pulse of the
  selected entry. New menu screens should use the same three.
- **Pause.** Start during a game pauses it (`PauseMenu.cpp`): input_kos.cpp
  reports Start as `PAD_HW_PAUSE` while a game runs (Y keeps the status
  screen; Game Config's labels say PAUSE START), and `g_gamePaused` makes
  game_loop skip room scripts, the Battle/Extreme clocks, enemies, the player,
  the status button and the play time, while the scene still draws frozen
  and dimmed under PAUSED in menufont.tim's letters (loaded into texture slot
  13, free during play - slots in use were read off a running game). A shows
  RESUME / GAME CONFIG / EXIT GAME, sliding in; Start resumes, B steps back.
  GAME CONFIG is the title's screen in place of the scene
  (`g_pauseHidesScene`, the pad passed through by `g_pauseConfigOpen`); its
  settings are live globals, saved as it closes, and `display_room_camera_bg`
  puts the room back. EXIT GAME asks (NO first), fades to black and
  stays black - no scene (`g_pauseHidesScene`), the held sound dropped
  (`Re1DcAudioDropHeld`) - while `g_resetGameFlag` hands over to the title
  (`PauseMenu_Reset` in game_loop's reset), which fades in on its menu with
  no film or PRESS START (`g_titleBattleReturn` 4), a Battle Game or Extreme
  Battle on BATTLE MODE (1). The sound playing as it opens is held, not
  stopped (`Re1DcAudioHold`, audio_kos.cpp: those banks are neither mixed
  nor advanced) and carries on from the same point, through Game Config
  too; a sound started meanwhile (the screens' clicks) is let go of its
  hold by PlaySound.
- **Grab escape.** GAME OPTIONS > GRAB ESCAPE (on by default; saved with
  the game's options, version 5, byte 11, and in the settings file as
  `grabEscapeOff`): a zombie's hold follows RE3's rule, read from RE3
  Dreamcast's 1ST_READ.BIN (`Research/RE3_Grab_Escape/`; same code at
  0x8c06fa72 and 0x8c07b82a for its two zombie kinds) and checked against
  RE3 running in Flycast. The hold timer starts at 148 (74 on Easy - RE3's
  G+0x75fa bit 0); every update it loses 2, plus 5 when any button or
  direction is newly pressed (RE3's 0x8c048560); below 0 the zombie lets go.
  Bites come 15 updates in, then every 40 (RE3's bite frames), so a full
  hold is two bites in about 2.5 s; mashing frees the player in about 1 s
  after one. RE1's own bite timer (ATTACK_TIMER) is switched off while it
  is on. The release is the original's own (zombie_attack case 4, the
  player's player_anim_attack_recoil state 3). Zombie.cpp, case 3 /
  `GRAB_ESCAPE_*`. In every mode, the Battle Game and Extreme Battle too
  (the user's choice: it is their setting). With it on, a
  standing zombie's grab also LOOKS like RE3's: RE3's own moves, made by
  `dreamcast/tools/make_grab_moves.py GAME_USA RE3_FILES dreamcast/overrides/USA`
  - `Enemy/GRABZ.EMR` (RE3 EM10 set 1 moves 12 grab, 13 hold and bite, 14
  pushed off and staggering back, fitted to RE1's zombie skeleton: RE3's
  hangs from the chest with the arms down, RE1's from the hips with the
  arms out, so each joint's world turn is carried over, not its angles;
  checked within 2.5 degrees) and `Players/GRAB0.EMR` / `GRAB1.EMR` (the
  player's grabbed moves, set 2: Carlos's from RE3's `EMD08/EM10.EMD` for
  Chris and Barry, Jill's for Jill and Rebecca; 0-2 front, 3-5 behind, as
  RE1 numbers them). Both games place the pair round one grab point, with
  each frame's speed field the offset from it. Read at a room's start
  (`Re1DcGrabPrepare`); the grabbing zombie plays them through its own
  animHeader/animBase, kept and put back once it leaves the attack state
  (four slots: a zombie still staggers back while another grabs); the
  player's through `player_anim_attack_recoil` (`Re1DcGrabPlayerMoves`).
  RE3 turns the player to face a front grab (zombie angle + 0x800), so
  RE1's +0x800 after its front release is skipped; the bite's blood and a
  death in the hold use RE1's angle. A laying zombie keeps RE1's moves.
- **Back from the character select.** B on the character select (the
  original's, used by Original, Arrange and the Battle Game) goes back to the
  title's choice it came from, through `g_titleBattleReturn` (1 BATTLE MODE,
  2 NEW GAME on ORIGINAL MODE, 3 on ARRANGE MODE; TitleScreen.cpp).
- **Game Options.** NEW GAME on the title asks for ORIGINAL MODE / ARRANGE
  MODE / REBIRTH MODE (to come: highlighted, not chosen) / GAME OPTIONS, two
  to a row (`TitleScreen.cpp`). RIGHT held on ARRANGE MODE for 90 updates in
  all turns it green, as the Director's Cut's TITLE.EXE does (a count of
  0x5A from when the choice opens, down only while RIGHT is held on Arrange,
  never back up); chosen green, it is the Director's Cut's green Arrange
  (its flag 0x10000, mode byte 3): `g_gameOptions.doubleAmmo`, saved with
  the game's options, doubles the ammunition and ink ribbons picked up
  (`room_event_item_pickup`; the Director's Cut's flags 0x50000 at SLUS_005.51
  0x8002ce24, ids 0x0B..0x12 and 0x2F, which also cover its Beginner: DIFFICULTY
  EASY doubles them too). Holding RIGHT as long again turns it
  back to white (the user's addition; the button must be let go between). An
  Arrange game types its save's line in green (`SAVE_REVEAL_COLOUR`,
  SaveLoadScreen.cpp) and its memory card icon pulses green
  (`Data/SAVECHRG.BIN`, `Data/SAVEJILG.BIN`: `make_vmu_icon.py
  --green-pulse` on Chris's and Jill's frames). GAME OPTIONS opens `GameOptions.cpp`: Game
  Config's screen in red without the controller, its fixed part one picture
  (`Data/OPTIONBG.PIX`, `dreamcast/tools/make_options_assets.py`, which also
  copies the PC's own `Statface.tim` and `Select_b.tim` as
  `Data/STATFACB.TIM` and `Data/SELCARDB.TIM`), drawn over with
  Game Config's small font. The options are the next new game's rules
  (`g_newGameOptions`, kept in the settings file): DIFFICULTY, ENEMY VARIETY
  (the Ticks: off / the playthrough's roll / all, `EnemyVariant_Tick`),
  ARRANGE HANDGUN (`g_optArrangeHandgun`), DOORS, SAVING (FREE: the
  typewriter needs no ribbon, `check_typewriter` and the save), DISCARD TYPE
  (an item no longer needed - in RE1 a key at its last door: ORIGINAL the status screen's question, ASK the same
  question - the original's own global message 7, whose yes carries the
  discard post-action 10/2 - in the room over the paused game as RE2/RE3 do,
  AUTO discards and says "You discarded the X." through a port message
  shown in place of global 3: `Re1DcDiscardUsedUp`, RoomInit.cpp, called where
  use_room_action_item and handle_message_post_action would set
  MSF_MENU_MODE_KEY_DEPLETED; keys are used by the action button at the
  door, door_try_enter), INJURY
  MOVEMENT (off by default; RE3's hurt moves - holding the side at CAUTION,
  the limp at DANGER - at RE3's own speeds: see below) - and the
  PORTRAITS (type A the port's portraits and character select cards, type B
  the PC's, with a preview of Chris or Jill), which apply at once. A new game copies the rules into
  `g_gameOptions` (`Re1DcGameOptionsStart`), saved with the game at 0x7F0 of
  the save file ("RO", version 4, the values, then doubleAmmo, injuryMovement and discardType: the original zeroes
  0x43D..0x800 and never reads it); a save without them plays with the
  defaults. DIFFICULTY: EASY is the Director's Cut's Beginner (its damage
  column and full health 180 / 150, Rebecca 140: `s_beginnerDamage`,
  `Re1DcFullHealth`, which also gives an Arrange game the Director's Cut's
  Arrange 100 / 70 / 64; Easy wins over Arrange), HARD the US PlayStation's weaker weapons
  (`s_usDamage`, WeaponDamage.cpp). DOORS FAST runs
  the door's scripts two steps a frame (`DoorAnimLoop`).
- **Battle Options.** BATTLE MODE's choice is BATTLE GAME / EXTREME BATTLE,
  then BATTLE OPTIONS alone under them (`TitleScreen.cpp`,
  `TITLE_MODE_BATTLE_OPTIONS`; DOWN from either battle reaches it): the Game
  Options screen in blue (`GameOptions_SetBattle(1)`, `data/battlebg.pix`
  from `make_options_assets.py`, which writes both pictures; colours: Game
  Config green, Extras yellow, Game Options red, Battle Options blue) with
  six rows - DIFFICULTY, ENEMY VARIETY, DOORS, INJURY MOVEMENT, GRAB ESCAPE,
  PORTRAITS (`kBattleRows`). Their values are the battles' own
  (`g_newBattleOptions`, `g_optBattlePortraits`): a Battle Game or Extreme
  Battle run starts with them (`Re1DcGameOptionsStart`; arrange handgun,
  saving and discard as by default), every other new game with Game
  Options'; changing one screen never changes the other. PORTRAITS follows
  the run (`portraits_type`: the status screen's sheet and the character
  select's cards). Kept in the settings file as two bytes (`battleSet`,
  `battleOptions` packed, settings_kos.cpp); a file without them starts the
  battles with Game Options' values. DIFFICULTY now counts in the battles:
  Easy's damage, health (Extreme Battle's kit health too) and doubled
  pick-ups, Hard's damage; Arrange's health and damage never apply there.
- **Menu look (the user's rule).** Every port menu is a themed picture
  with dark see-through strips baked behind its rows (black at 105, 120
  behind a description line) and light text on them: Game Config green,
  Extras yellow-brown, Game Options red, Battle Options blue. Lists and
  settings use the small cream font (INK), the highlighted one gold and
  pulsing; headings and the Extras menu's entries use the title lettering
  in cream with a dark edge - the red and blue headings are baked that way
  by make_options_assets.py, Extras draws them from a recoloured copy of
  menufont.tim loaded at the title (`TITLE_HEADING_SLOT` 48,
  `TitleMenu_Heading`: tinting cannot lighten the grey sheet). Extras pages
  with rows have their own striped pictures (EXMENUBG, EXCOSTBG, EXFILMBG,
  EXSOUNDBG from make_extras_assets.py, `strips()`, rows shared with
  Extras.cpp); EXTRASBG stays plain for the rest.
- **Extras.** The title's Extras entry opens `Extras.cpp` (the title hands
  over to it as to Game Config: `title_sub_*`). Its pictures and lists come
  from `dreamcast/tools/make_extras_assets.py`: the background, the films'
  stills (`EXMOVn.TIM`, four 128x96 cells to an 8-bit sheet, loaded into
  texture slots 30.. while the Movie Theater is up) and titles
  (`EXMOVIE.TXT`, from the owner's `movies.txt`), the Sound Test's lists of
  the game's own sound files (`EXSOUND.TXT`), and the credits, baked into
  pictures (`EXCREDn.PIX`) from the owner's `credits.txt` because a page of
  letters is more sprites than a frame can queue (`MAX_SPRITE_COMMANDS`,
  300). Films play through the game's own request (`MSF_FMV_REQUEST`).
  Held buttons are `g_RawPadHeld`: `g_PlayerPadHeld` is, despite its name,
  the update's presses again (`PlayerPad_Update`). The menus run 60 updates
  a second and the game's animations are made for 30, so the live models
  step every other update. The Costumes character's floor shadow is baked
  into its background picture (`make_extras_assets.py`, `SHADOW`): a
  translucent 2D sprite queued under the 3D pass does not show on the
  PowerVR. Pad bits in the game's pad word: action 0x0080, cancel 0x0040; Y gives
  Start's bit (0x0800), so a screen that uses Y backs out on B alone, and
  the triggers and X are read from the pad itself
  (`g_pMasterInputState.joysticks[0]`). Costumes and the Model Viewer draw
  live models the way the original Option Mode does (its lights and fixed
  camera, `options_render_entity`): the playable ones loaded as the player
  is, everything else into the first enemy slot and `g_DataBuffer` as
  `room_set` loads enemies - both are free at the title and put back after.
  The viewer frames each move from its mesh's vertices over the move's
  frames (`model_fit`). Barry is shown from his partner model `em1022`:
  `char12.emd` has one mesh object fewer than a playable model needs, and
  loading it as the player reads past its table. After `InitAnimStructure`
  an entity's `modelLoadBuffer` points 12 bytes into its mesh header (at the
  first object), not at the header. The Art Gallery's pictures are the
  owner's: `make_extras_assets.py --gallery DIR` (PNG/JPEG, sorted by name,
  titles from `titles.txt` as `file|title` or from the file names), kept in
  `dreamcast/overrides/sources/extras/gallery/`; without them the screen
  says there are none.
- **Game Config.** The title's Game Config entry opens `GameConfig.cpp`: one
  baked picture (`Data/CONFIGBG.PIX`) with only the changing parts drawn over
  it from `Data/CONFFONT.TIM`. `dreamcast/tools/make_config_assets.py` builds
  both and shares its positions with the code. The settings are `g_opt*`
  globals: the control type (four layouts, carried out in `input_kos.cpp`),
  quick turn, reload button, mono sound and the music and effects volumes
  (`audio_kos.cpp`) - and auto aim, which is the original's own switch
  `g_aimReticleEnabled` (the aim's turn to the nearest enemy in front; on
  as shipped, and by default). There is no vibration setting: rumble, when
  it is made, is to follow whether a vibration pack is plugged in. The
  types apply only while the player is being played:
  the title and the in-game menus always read type A, so B backs out of
  every menu. Under types A and B the left trigger opens the status screen
  straight onto the map (`g_openMapDirect`, `game_loop` and `main_menu`). In
  the item viewer the right trigger zooms in and the left out.
- **VMU screen.** `vmu_screen_kos.cpp` puts pictures on every VMU's screen,
  as RE3's Dreamcast release does: the title out of play, the highlighted
  character's portrait at character select (`Re1DcVmuPortrait`) and in
  Extras -> Costumes, the heartbeat in play and on the status screen (RE1's
  status rule: health less one over a quarter of full, 2-3 FINE, 1 CAUTION,
  0 DANGER; the POISON set while `healthStatusFlags & 0x22`; a frame every
  367 ms, RE3's 11 updates), the new character for 4 s when the player
  changes (Chris and Rebecca), and ACCESS then Ok or Error around every
  card write (`Re1DcVmuCardWrite`: `FileWrite`, the settings file). "In
  play" is the play loop or the status screen counting `g_Re1DcPlayFrames`
  lately, with no door, death, attract demo or camera held by a room
  script (`MSF_GAMEPLAY_ACTIVE` only marks the start of play). Pictures:
  `Data/VMUSCR.BIN` from the owner's `VMU Art` folder
  (`dreamcast/tools/make_vmu_screen.py`, `--plain-title` for the plain
  title); without it the VMU screens are left alone. A picture is sent only
  when it changes. In Flycast, `rend.FloatVMUs = yes` in `emu.cfg` shows the
  VMU screens in the captures.
- **Settings file.** `settings_kos.cpp` keeps the Game Config settings and
  each character's costume in `RE1sys.dat` on the save card, apart from the
  game saves: read at power-on over the defaults, written when Game Config
  is left with something changed. Its icon is `Data/SYSICON.BIN`
  (`dreamcast/tools/make_vmu_icon.py`). A memory card file icon has at most
  three frames: the console's memory card manager shows a file with four as
  damaged (checked with the real BIOS in Flycast). Game saves get Chris's or
  Jill's icon (`Data/SAVECHR.BIN`, `Data/SAVEJIL.BIN`) and a label naming the
  character and slot (`Re1DcLabelSaveFile`, `main_kos.cpp`); Rebecca's part
  counts as Chris's game. An Arrange game's saves get the green versions,
  `Data/SAVECHRG.BIN` and `Data/SAVEJILG.BIN`. An icon has one 16-colour palette for all frames;
  `make_vmu_icon.py --reduce` reduces richer art.
- **Graded results.** `g_optGradedResults` (`EndingScreen.cpp`) ranks a
  finished run S/A/B/C from its time, saves, first aid sprays, ending and
  special-weapon use; the rank picks the results picture
  (`Data/RANK<C|J><S|A|B|C>.PIX`) and is drawn on it from `Data/EN07R.TIM`.
  `dreamcast/tools/make_results_assets.py` builds those files from PNGs. The
  sprays and special-weapon marker live in `g_BioCard.runStats`, a byte that
  is padding in the original save. Quick Access -> Results in the debug menu
  previews any rank without finishing the game.
- **Extra costumes.** `g_costumeChoice` (`EntityModelLoader.cpp`) gives each
  character a costume: models in `USA/Costume/<name>/` on the disc, each named
  after the model it replaces (`char10`/`char11`/`char13` playable,
  `em1020`/`em1021`/`em1023`/`em102c` as the partner). The debug menu's Quick
  Access -> Costume cycles the player's and it loads at the next room. The
  models are ordinary EMDs - the Director's Cut outfits and community mods -
  and share the character's weapon files, unless the folder brings its own
  `wXX.emw` (`ExtraCostumeWeapon`).
- **Weapon sheets.** A weapon file is hand and gun in one mesh, textured
  from a character's sheet, so a costume's sheet (and a weapon painted for
  another character's sheet: Chris's Ingram, Jill's MINIMI, what Rebecca
  borrows from Jill) gave weapons the wrong pixels.
  `dreamcast/tools/make_weapon_sheets.py GAME_USA dreamcast/overrides/USA`
  writes `Players/CHAR10W.TIM`/`CHAR11W.TIM`/`CHAR13W.TIM` and the same in
  each costume folder: page 0 the guns in the colours of the sheet each was
  painted for, page 1 the hands recoloured to the costume's own bare hand.
  The game loads it as the second page of the player's bank 0x16 (palettes
  two CLUT rows past the body's), gives weapons page offset 9 instead of 7
  and moves each weapon's hand piece (its largest connected piece) to page
  1 (`WeaponHandToSheet`, EntityModelLoader.cpp "Weapon sheets"). Where two
  weapons painted for different sheets want the same texels the tool moves
  one and writes that character's copy of its file (`W08J.EMW` and so on),
  read in place of the shared one. Costumes' own weapon files keep the body
  sheet. The same sheet serves the character as the partner (Chris
  `em1020`, Jill `em1021`, Rebecca `em1023`, holding `WSxxx.TMD` from
  `g_charWeaponTmdTable`): it is stored as the next page of the partner's
  own texture bank (`TmdProcessingCallback`) and `LoadCharacterWeaponTmd`
  does the same as the player's loader. Re-run the tool after adding a costume or changing a weapon fix;
  `costume.py` does not need it. It costs 65 KB of heap (the page's pixel
  copy) and two 64 KB half-page textures while a weapon is drawn. The part of a
  player model before its texture, plus its joints, must fit
  `g_entityModelBuffer`, which the Dreamcast build makes 8 KB larger than
  the original's 52224 bytes (`ENTITY_MODEL_BUFFER_SIZE`, `Globals.h`); a
  model past it loads but draws nothing. The Extras' Costumes screen
  chooses one per character and saves it in the settings file; the debug
  menu shares the same choice but does not save it. Barry is the fourth costume
  character (`g_costumeChoice[3]`, his partner model `em1022.emd`, never played;
  the settings file keeps his choice in a spare byte, `barryCostume`, so older
  files read as before). The owner's Blender outfits: NURSE and ZERO (Rebecca,
  playable and partner - one mesh on `char13`, `em1023` and `em102c`, which
  share a skeleton) and AGENT (Barry), entries 16-18, after the custom folders
  so saved numbers keep their meaning. COCKTAIL (Jill, entry 20, after
  WESKER): the trial edition's (15 Jan 1996) grey dress, `em102e.emd` on
  that disc (same skeleton and moves as `char11`), converted to a PC-layout
  `dreamcast/outfits/TRIAL_DRESS/CHAR11.EMD` (git-ignored), finished by the
  owner in Blender (thigh holster added) and sent to `Costume/COCKTAIL/`
  (CHAR11.EMD + CHAR11W.TIM) with the add-on's export and weapon sheets.
  Jill only; her partner model `em1021` is not dressed. Emulator: Extras >
  Costumes lists it and shows her holding each weapon.
  Barry has a weapon sheet like the others (`CHAR12W.TIM`, copies `W0xB.EMW`;
  make_weapon_sheets.py lists Chris's weapon files - g_weaponPathTable's
  block 2 - and his partner guns WS224/WS225, so a playable Barry is
  ready), loaded for him as partner (id 0x22) or player (block 2), his
  costume choice `g_costumeChoice[3]`. The add-on's Send to costume runs
  the tool after writing any costume model (`run_weapon_sheets`). Barry's costume fists copy
  the outfit's hand texel by texel (`hand_transfer`: the weapon texel's place on
  the game's hand, the nearest point of the costume's hand, its colour) - the
  likeness match (`recolour`) smeared AGENT's bare hand; the other characters
  keep the likeness match they were checked with (`DIRECT_HANDS`). Third-party files and their authors are listed in
  `dreamcast/CREDITS.md`; add to it whenever one is put on the disc.
- **Model file layout (mirror crash).** A model's mesh must be laid out as the PC's are: the
  object table, every object's triangles, then every object's points, then normals. The mirror
  (SCD `mirror_set`, rooms like 113's bathroom) copies the player's table up to the first object's
  points (SetupEntityJointAnimation, FUN_0048c020) and flips the triangles inside the copy; with
  points first (our converters' old layout) the copy was just the table and the flip wrote over the
  room's next allocations - a fault (PC=1) moments later, Jill in the police outfit entering 113.
  `write_tmd` in `ds/costume.py`, `model/emdtool.py` and `saturn/convert.py` now write the PC layout;
  FUN_0048bfe0 sizes the hand copy (a DS outfit's is 36 KB, the original's room 0x7A00), and
  cmd_mirror_set drops the reflection rather than overrun g_DataBuffer (`g_Re1DcMirrorNeed/Room/Hand`).
- **Build-time model check.** `build_live.sh` runs `dreamcast/tools/model/check_models.py` on
  `overrides/USA` and stops the build on a model or weapon file that breaks the game's rules (the
  PC layout, textured triangles only, corners in range, no body part without triangles, 8-bit
  texture, the player buffer's size). The original game's 99 files and the disc's 84 pass.
- **Crash screen in words.** `g_Re1DcDoing` / `g_Re1DcDoingWhich` (Globals.h) note the last risky
  step - a room change (room_set), a file load (LoadFile, the path's tail in g_Re1DcLastFile), a
  room-script command (scd_dispatch, names from the generated `src/game/ScdCommandNames.h`) - and
  the fault screen prints them as LAST STEP (hardware_diagnostics.cpp). Checked by forcing a fault
  through mirror_set in Flycast.
- **Model pipeline (Blender).** `dreamcast/tools/model/emdtool.py` turns a PC model (`export`) or a
  Deadly Silence character on a PC skeleton (`export-ds`, through `ds/costume.py`'s `body`) into a
  glTF `.glb` - armature `NN_name`, mesh rigidly weighted one vertex to one bone, the TIM as a PNG
  atlas (128-pixel pages side by side), each EDD animation an action `anim_NN` at 30 fps - and
  `import`s one back onto a base model (mesh, texture, bone offsets; animations with `--animations`;
  a whole new skeleton with `--new-skeleton`). The EMD: the last five words are [an enemy's extra
  EDD, EMR, EDD, TMD, TIM] (LoadEntityEMD, size-0x14); EMR = u16 parent-table offset, frame
  offset, joint count, frame size, joint offsets, the parent table, then frames of 6 shorts (root
  position, speed) and 3 shorts per joint (4096 a turn; in the file's own space a joint turns by
  Rx(x) Ry(y) Rz(z), Y down - the PC's RotMatrix builds the Y-flipped S Rx(x) Ry(y) Rz(z) S and its
  ApplyMatrixLV flips offsets to match, so do not use the PC's form in file space: it twisted every
  pose, and round trips cannot show it - check poses by eye with the contact sheet);
  EDD = (frame count, offset) per animation, then u32 per frame (low 16 bits the frame). Import
  works from world positions, so Blender's own bone rolls do not matter, keeps the original's
  angle numbers where a pose is unchanged (two Euler forms give one rotation) and stores each
  distinct frame once. Checked: export -> Blender 4.4 import/export (30 fps scene) -> import is
  exact (`emdcompare.py`); an edited Chris ran in Flycast as a costume.
  `blender_roundtrip.py` is the headless Blender check. The user's guide is `dreamcast/MODELS.md`;
  costume folders `Costume/CUSTOM1..4` are for their own models (`s_extraCostumes`).
  The Blender add-on (`dreamcast/tools/model/blender_re1/`, zipped with emdtool.py and rimage.py
  by `make_blender_addon.py`) runs the same conversion inside Blender: File > Import/Export > RE1
  Model and the 3D view's RE1 sidebar tab (character picker, rule checks with fixes, a dry-run
  check, send to a CUSTOM costume folder, animations with play/label/copy). emdtool needs no
  Pillow any more (`rimage.py`: PNG in/out, median-cut palette) so it runs in Blender's Python;
  only `export-ds` still needs Pillow. Test it headless with BLENDER_USER_SCRIPTS/CONFIG pointed
  at a scratch folder, so the user's own Blender is not touched.
  Also: New human (the character as a non-exported guide, `re1_reference`, and an empty body),
  New creature (a 7-bone starter, `re1_new_skeleton` -> emdtool `--new-skeleton`), Game look,
  a numbered contact sheet of the actions (workbench renders), default labels for a playable
  model's own animations (0 stand, 4 death fall, 5-34 aim poses; walk/run are in the weapon
  files), and Test in emulator (`test_costume.ps1`: build, then Flycast direct-booted as Chris or
  Jill with g_costumeChoice poked to the CUSTOM slot). emdtool refuses a bone with no triangles.
  Weapon files: a playable character's walk, run, aim and fire are in `Players/Wxx.EMW` (EMR at 0,
  EDD, one mesh - the hand and gun drawn on bone 14 - and the last two words EDD and TMD offsets;
  W?0 is empty-handed). `export-weapon CHAR.EMD Wxx.EMW` shows the body holding it (`weapon_view`),
  `import ... --weapon Wxx.EMW` writes the weapon file (moves with --animations, bone 14's triangles
  as the mesh); the add-on's weapon picker does both. Round trip through Blender exact (W00/W02/W08).
  Animation library: other models' or weapon files' actions opened hidden (`re1_library`, named
  `lib|<source>|NN`, not exported), copied onto the model by `retarget` - per bone matched by NN_
  number, the source's world-space delta (pose matrix x rest inverse) applied to the target's rest,
  root height scaled by the hip-height ratio (checked: Chris's W00 run on Jill, every joint's turn
  identical). Also New empty animation, the two-page UV check/fit (no face across u=0.5 of a
  256-wide sheet), Build disc (`dreamcast/tools/build_disc.ps1`, also `Build disc.bat`) and Update
  add-on (reinstalls from the repo).
  Look: the sidebar is six panels (Bring in, Checks, Texture plan, Into the game, Animations,
  Animation library); imports use the glTF importer's `bone_heuristic='TEMPERANCE'` (its default aimed limb
  bones backwards - they looked like bones jutting out) with stick display and side colours; the
  library model stands beside yours with a preview play button per animation; Texture map draws the
  sheet with each part's area coloured and numbered, the pages split and the free space chequered.
  The picture guide's screenshots come from a Blender run with a scratch user config.
  Bones: after import `aim_bones` points every bone through its own part (one child: at its
  joint; else towards its children's middle or its part's centroid, as far as the part reaches)
  and rewrites the imported actions so poses are unchanged (move' = C^-1 move C, C = old rest^-1
  new rest; checked: every bone's deform matrix over every frame equal to 1e-5 on Chris,
  Cerberus and Jill+W12, round trips exact). Texture plan: `Object.re1_zones` (name, parts as
  bone numbers, x/y/w/h pixels from the top-left; no parts = free), suggested on every import
  (`suggest_plan`: pixels rasterised per part, parts sharing >=30% grouped, patches joined across
  8 px, specks merged, then `free_areas`' biggest empty rectangles); playable models also rasterise
  every weapon file's hand-and-gun (bit GUNS, own areas on part 14) - Chris's sheet then has one
  40x24 free area. Drawn over the image editor by a SpaceImageEditor draw handler (outlines,
  names that fit); panels in both the 3D view and the image editor sidebar; `pack_into` shelf-packs
  UV islands into an area. `Install Blender add-on.bat` -> `install_blender_addon.ps1` ->
  Blender -b `install_addon.py` (zip, install, enable, folders, save prefs); it waits for Blender
  to be closed (-NoWait for testing with scratch BLENDER_USER_* folders).
  Workflow helpers: What's next (`steps_for`: per-model ticks, manual ones as `re1_done_*` on the
  armature, `re1_checked` set by Check), Body parts (`friendly` names; assign/select a bone's
  points through the edit bmesh's deform layer; Colour by bone = a POINT colour attribute
  "RE1 bone colours" shown with solid VERTEX colouring; `assign_pieces` = connected pieces by
  edges, nearest bone segment majority, split point by point under 60%), Mirror sides (L/R axis
  from paired bone heads, bmesh delete/duplicate/reflect/reverse, groups swapped by name),
  creature templates (`CREATURE_TEMPLATES`, `template_moves` keyed as anim_00 idle / anim_01 walk,
  world-axis turns converted per bone), Bend test (action "RE1 bend test", not exported),
  Game colours (`emdtool.quantise` per 128-pixel page into a preview image swapped into the
  material), backups (`dreamcast/model_backups/<slot>/`, git-ignored). A new skeleton always
  exports its animations. Model viewer: EnemyVariant_Request(3) loads RE1DC_CREATURE_FILE
  (`costume/creature/creature.emd`) as an enemy (VIEW_CREATURE, TEST MODEL under CREATURES, listed
  only when the file is on the disc; the MADE IN BLENDER group is gone - the user wants finished
  models listed with the creatures); `g_Re1DcViewerTest` (Extras.cpp) set to 1 by the emulator makes
  the title skip PRESS START, open Extras straight into the viewer on it, then reads 2;
  `test_viewer.ps1` pokes it (flycast.lua pokes take an optional "only while it holds" byte).
  Checked in Flycast: a four-legged template creature listed, drawn and animated.
  Facing: the game's front is +X in its own (and the armature's) space; `face_front` turns every
  RE1 armature object -90 degrees about Z so models face -Y, and `export_model` sets the armature's
  matrix_world to identity while the glTF is written (round trips still exact; templates are given
  facing -Y in metres and built with `to_game`, x GAME_SIZE 1.64, so a new creature's front is the
  game's). Bone names: `emdtool.part_names` names a skeleton that is not the playable one's from its
  shape (chains reaching the floor legs, the highest middle one the head, side by +z = left, a
  side's two legs front/back, single bones beside an arm parts, 5+ chains segments) - the zombie
  is 00_body 01_chest 02_head 03-05 R arm 06-08 L arm 09-14 legs, not the human table. The library
  retargets by name (`bone_key`), falling back to numbers. Start something new: `re1_moves_like`
  (MODELS + NEW_<template>) and `re1_body_from` (OWN / GUIDE / BLOCKS / EMPTY / another model whose
  bone names cover 80% - `fits`); `transplant` fits a body part by part (same name, else the nearest
  unpartnered joint), each point turned by the bone directions' rotation difference and stretched by
  the length ratio (0.6-1.6), one bone per point. The two-legged template uses the playable bone
  names. Assign pieces: whole piece to the bone nearest its middle unless it is over 1.6x that bone.
  Rest poses differ (a zombie's arms are out, a T-pose; Rebecca's hang down) and moves are turns
  from the rest, so `transplant` turns each borrowed limb from its bone's direction to its
  partner's (minimal rotation; hands/feet/head take the parent's, the trunk none), rebuilds the
  joints along those turns at the body's own lengths, moves the skeleton's joints there (moved,
  not turned) and re-aims (aim_bones); "Skeleton's size" then scales it uniformly to the
  creature's height. Imports now show the true rest pose (the pose bones are reset; before, the
  last imported action's pose showed). Proportions (`Shape`: joints and points in armature space,
  bones only translated or scaled along themselves, so their turn and the animations hold;
  `keep_floor` against `re1_floor`; Height also scales the root's keyed moves) and Fit bones to my
  body (each joint to the middle of its part's points near the parent part, then re-aimed).
  Keep plain copies of bone data: entering Edit Mode on any armature invalidates Bone references.
  T-pose to model in: an action "RE1 T-pose" (`tpose_basis`: arm chains turned straight out along
  the side axis, leg bones straight down, about their joints) with the armature modifiers shown on
  the cage in Edit Mode, so the body is edited as posed (exact back to the rest: one bone per
  point). Never exported: export_model zeroes the pose while writing, and emdtool skips "RE1 ..."
  actions silently. Assigning a part (and Assign every piece) while T-posed keeps points where
  they are seen (`posed_moves`). The rest pose itself is never changed (a T-posed rest would break
  playable characters, whose weapon files hold their own skeleton).
  Controls (`add_controls`): non-deform CTL_ bones in bone collection "RE1 controls" - CTL_root (the
  game roots take a CHILD_OF with inverse = its rest), per limb (`limb_chains`: arm/leg word chains
  of 2+) a handle CTL_<side>_<end>_IK (the end bone COPY_ROTATIONs it), a pole CTL_..._pole and a
  hidden twin chain CTL_..._ik1..n that carries the IK (chain_count n, lock_ik_y on all, the last
  also lock_ik_x: a hinge about its Z = the rest bend plane's normal) while the limb's bones
  COPY_TRANSFORMS their twins; every constraint's influence is driven (AVERAGE driver, no Python)
  by an object property "IK left arm"... / "Look at" (DAMPED_TRACK on the head). Bones inside an
  IK chain cannot be posed by hand (the solver owns them), so `tune_pole` bends the limb's own
  bones (`bend_limb`, flat, towards the pole), places the handles as `place_limb_handles` would,
  turns the switch on and searches pole_angle (144 steps) for the angle that brings the limb back,
  checked at a second, opening bend, trying the twins' roll a quarter turn if that is better; a
  limb bent at rest (the Hunter) gets its pole along its own knee direction. Switching on runs
  `handles_follow` over every anim action (handle = end bone matrix, pole from the knee direction,
  keyed every frame), off runs `bones_follow` (final matrices re-keyed onto the bones), both leaving
  the model standing as it stood; `export_model` bakes the same way and writes with the switches
  off (the glTF exporter does not follow the IK), export_def_bones=True drops the CTL_ bones.
  Checked: Chris every bone <= 0.075 units from the original over the death fall with all IK on,
  rest 0.0002, on-then-off 0.0003; Hunter <= 0.024; dog/spider 0. Remember `arm.update_tag()` after
  changing a custom property from Python or drivers do not see it.
  Make quads: bmesh join_triangles per bone (only triangles wholly on one bone), cmp_uvs and seams,
  30 degrees by default (redo panel "How flat"); Jill 316 of 673 triangles into 158 quads. The glTF
  exporter re-splits each quad, maybe on the other diagonal - same triangle count and texture.
  RE2/RE3 moves: `classic.py` reads their files (sections: word 0 the
  table's offset, word 1 the count). An animation set = EDD + EMR. RE3 EDD
  entries 8 bytes {count, offset, u32 first frame}, frame list u16 (low 8
  bits the frame from the first, 0x100 = hold the previous); RE2 entries 4
  bytes {count, offset}, list u32 (low 12 bits, frames from the file's
  first). EMR as RE1's header {parent table, frame offset, count, frame
  size}, rest offsets only when the frame offset is past 8 (an enemy's set
  of the player's grabbed moves has none: it plays on the player's
  skeleton, PL00.PLD). Frames: RE3 4 shorts (root speed x/y/z, height),
  RE2 6 (position, speed), then 12-bit angles packed two to three bytes,
  low first, x y z per joint, RE1's own rotation order. RE3 player bones:
  0 chest 1 head 2-4 R arm 5-7 L arm 8 hips 9-11 R leg 12-14 L leg; RE2:
  0 chest 1 hips 2-4 R leg 5-7 L leg 8 head 9-11 R arm 12-14 L arm -
  exported with RE1's bone names (a block body; their meshes are another
  format) so the add-on library (`Open RE2/RE3 file`, `library_add`) copies
  them by name. Checked by contact sheet: RE3 Jill's walk/run/idle/injured
  set and the zombie's grabbed set on RE1 Jill, RE2 Leon's moves on Chris.
  `Get RE2 and RE3 files.bat` runs `classic.py pull` on the owner's discs
  (RE3 GDI track03, RE2 disc 1 CDI) into `Decomp RE1/RE2|RE3/files`; RE2's
  Dreamcast enemies are inside its room files (no EMD files) - not read.
- **Injury Movement.** `dreamcast/tools/make_injury_moves.py GAME_USA RE3_PLD
  dreamcast/overrides/USA/Players` writes `Players/INJURY0.EMR` (Carlos's
  hurt moves, PL08W01, for Chris and Barry) and `INJURY1.EMR` (Jill's, PL00W01,
  for Jill and Rebecca): RE3 moves 3/4/5 (caution walk, run, standing),
  6/7/8 (danger) and 10 (danger walk back), the joints reordered to RE1's
  with the angles copied, the root height scaled to the RE1 walk's, each
  frame's speed x RE3's own per-frame distance (RE3's speed field is the
  distance since the move's start). Laid out as a weapon file's animation
  half (EMR at 0, EDD, last two words), so `Joint_move` plays it as it is;
  one file covers every gun and outfit. `PlayerAnimations.cpp` ("Injury
  Movement"): `Re1DcInjuryPrepare` reads the player's file when weapons load
  (room start, weapon change; `plat_file_read_into` - an fopen/ftell probe
  failed on the disc); `injury_begin` swaps attackAnim for walk, turn on the
  spot (the hurt walk, no speed), run, standing and the danger walk back,
  or the original's back when healed, and gives the frame's speed. The
  condition is the status screen's (health less one over a quarter of
  full: CAUTION yellow and orange share the moves, DANGER red); poison
  does not change it. Aiming and firing keep their own moves. Saved with the
  game's options (version 3, byte 9) and in the settings file. Emulator:
  Chris and Jill in every state, healing back, carried through a door;
  Rebecca (character 3, the women's file); the knife equipped while at
  DANGER; empty-handed (the moves also load at room start, room_set - the
  weapon loader is not called then); a quick save and load bring the option
  and the limp back. Footstep sounds still fall on RE1's walk frames.
- **Dresses that bend (DressDeform.cpp).** A costume folder may carry
  `DRESS.DAT` (`dreamcast/tools/model/make_dress.py COSTUME_FOLDER`): the
  hips part's skirt (the piece reaching past mid-thigh) with how much each
  point follows each thigh - nothing at the crotch, `FOLLOW` (0.4) at the
  hem, split between the legs by side (all of a thigh made the back fly out
  like a flag). Each time the player is drawn (`render_entity`: the mirror
  and death screen too; `options_render_entity`: Extras) the hips part's
  vertex buffer (PSXObject_Store's: x, -y, z, normal, 11 floats) is bent
  from a rest copy - blended between the hips and the thighs' local
  transforms, then pushed out of each thigh and shin (tubes of the model's
  own median thickness; the thigh's top quarter left alone) - and marked
  moving (`TmdMarkDynamicVertexBuffer`: the remap cache skips its sample
  check). Rest copies are kept per buffer (the mirror's copy of the player
  has its own buffers and only world matrices in its joints - it reuses the
  legs of the last normal pass). No animation is touched. ALICE (Jill,
  costume 6, `Costume/ALICE/`, the owner's model) replaced Lady Hunk (moved
  to `overrides/sources/unused/LADYHUNK`). Emulator: walk, run, aim and
  fire the Beretta in the dress; Extras > Costumes. Test switch:
  `g_Re1DcViewerTest` 3 opens Extras straight on Costumes (Jill's tab), and
  from then on it shows the outfit holding each weapon in turn, 3 s apart.
  Mirror (room 113): the reflection shows the dress (emulator: Alice at
  x 7000, z 2150 facing 0x400, walking into the sink - that spot is inside the sink unit, so she is drawn over the counter and looks lifted; start at x 7000, z 3600 and let her walk to the counter, which stops her at 6706, 3442). Test the mirror
  there: from camera 0 the glass only shows a reflection from that end of
  the sink - at x 5600 the true reflection falls on the wall beside the
  glass, where the room picture covers it, which looked like a broken
  mirror (`build/flycast-diag/mkmirror.py COSTUME X Z ANGLE`). The original
  bounds a reflection only across the mirror's width (mirror_point_visible),
  so below the glass the reflection's legs showed on the sink top (room
  113's camera 0 has no cut-out there) - dark on Jill's uniform, plain in
  the red dress. The port keeps a reflection to the glass where its outline
  is known: entity_draw_mirror_reflection's `kGlass` table (stage, room,
  camera, the glass as a quad in the room picture's 320x240 pixels, measured
  off `RCsrrc.pak`) -> `TmdSetReflectionClip`, and the renderer drops a
  reflection triangle whose middle is outside it (enemies' reflections
  too). The table: rooms 113 (camera 0, the bathroom) and 112 (camera 1,
  the tall mirror under the canopy - the glass between its curtains down to
  the bench), and the second visit's 613/612 (stage index 5, the same
  pictures). Rooms 111/611, 40B and 50A set a mirror up with mirror_set's
  enable bit clear and never switch it on, so they draw no reflection at
  all (scanned: no other script or event sets one). `mksurvey.py STAGE ROOM
  ANGLE X,Z ...` in build/flycast-diag stands Jill at each place for a room
  survey.
- **Deadly Silence costumes.** `dreamcast/tools/ds/` reads the DS cartridge
  image: `cart.py` its file system and `cpac_*.bin` packs (LZ77), `nsbmd.py`
  Nintendo DS models. The DS character models are on the PC skeleton at a
  hundredth of the size, with the PC parts' bone names; `costume.py` makes
  `DSNINJA` (Chris's ninja outfit, `em3200`), `DSPOLICE` (Jill's police
  uniform, `em3300`) and `DSCHEER` (Rebecca's cheerleader outfit,
  `em3500`) from them - each the playable model and the partner models
  (`em1020`/`em1021`/`em1023`/`em102c`), with the PC model's animations,
  the DS joint positions (the DS gives every woman one skeleton, so
  Rebecca's outfit is built on Jill's proportions; the root is set so the
  feet stand where the PC model's do) and the DS mesh and textures, and the
  outfit's own weapon files from the DS weapon models (the DS sheets are
  laid out differently from the PC's). A weapon file carries its own copy
  of the skeleton, used while the weapon is out, so it gets the same joints.
  The DS never had the MINIMI (`W08`) or the Ingram (`W18`): for those the
  set keeps the PC mesh and has its hand and gun pixels copied from the PC
  sheet into free corners of the DS one. Run `costume.py` with
  `--weapons dreamcast/overrides/USA/Players` so they are built from the
  weapon fixes the disc carries. Each character's costume is chosen on its
  own (`ExtraCostume_Select`): a folder with models for several characters,
  like the Director's Cut, dresses only the one it was chosen for. The DS has no other outfits for these
  three, and none for Barry.
- **Arrange mode.** NEW GAME on the title asks Original Mode or Arrange Mode
  (`TitleScreen.cpp`, B backs out); Arrange sets `g_arrangeMode`, kept in
  the save as `RUNSTAT_ARRANGE` (a bit of `g_BioCard.runStats`, padding in
  the original) and restored by `InitializeGame` when a save is loaded. `dreamcast/tools/dc/arrange.py` converts
  the Director's Cut's Arrange rooms (STAGE8..E on its disc) from the
  owner's disc image: the room file is the PC's own format and is used as
  it is (the Director's Cut's normal rooms equal the PC's up to the sound
  bank), the backgrounds are the BSS's MDEC frames (`dc/mdec.py`, checked
  against the PC's pictures of the same cameras) written as `RCnrrc.pak`,
  and the masks are the room file's camera pictures padded to the PC's
  256x256 `OSP0srrc.pak` - all under `overrides/USA/ARRANGE/` with the PC's
  names and listed in `ARRANGE/FILES.TXT`, which `LoadFile` consults while
  `g_arrangeMode` is set. STAGE8..STAGEE are stages 1..7 (stages 6 and 7
  show 1 and 2's backgrounds and masks, as on PC); all 66 Arrange room files
  are converted. The Director's Cut plays its normal STAGE1..7 rooms for the
  rest, and 148 of those are not the PC's; the 106 that test its Arrange bit
  (and have no Arrange room of their own) hold Arrange's item, enemy and
  event changes, so the converter copies those (the rest differ for the Director's Cut's own reasons - reworked
  cutscenes and models its program handles and the PC's does not, like the
  trap room's ceiling and Barry - and Arrange keeps the PC's)
  (their cameras are the PC's, so the PC's pictures serve, except four
  cameras whose mask tables differ and get their own masks). Where the PC
  has a Jill room file (`ROOMsrr1`) and the Director's Cut has none, its one
  file serves both characters: `FILES.TXT` lines `name>other` send Jill to
  the shared file (31 rooms; a room with an Arrange file of its own is
  judged by the Arrange files alone - room 112 has a normal Jill file but
  one Arrange file; where the shared file would be the PC's, the
  PC's Jill file stays). Every room file is written without the
  PlayStation sound bank at its end (`trim_rdt`) - unless anything the room points at lies past it, item and object models' TIMs and camera mask tables included (the Director's Cut keeps some item TIMs there: cutting them left room 2031's acid rounds without a texture and Barry drawn from the wrong bank; `dc/check_arrange.py GAME_USA dreamcast/overrides/USA` checks every converted room for that and for enemy models missing - run it after `arrange.py`). To save disc space
  (each has an option of `arrange.py` that puts it back): an Arrange
  picture that is only the PlayStation's softer copy of the PC's
  (`same_picture`, 50 of 153) is left out, and the camera shows the PC's
  picture and masks - unless a room showing it places its masks
  differently (`--dc-backgrounds` keeps them all); a room file the same as
  another is a `name>other` line (`--no-room-aliases`); and the rest are
  kept as their differences from the PC's room of the same name
  (`ROOMxxxx.RDP`, `make_patch`, 147 rooms; `--whole-rooms` keeps whole
  files), which `LoadFile` rebuilds as it reads them (`ArrangeRebuild`,
  reading the PC's file in pieces with `plat_file_read_at`, and checking
  the result's hash). Room files: 61 MB as 12 MB; the Arrange folder is
  20 MB. The disc's data session is 318,000 sectors (650 MB of ISO, a
  744 MB CDI) starting at sector 11,702: about 73 of an 80-minute CD-R's
  minutes, some 62 MB to spare (it was 79 of 80 before this).
  The Director's Cut's program is PS-X EXE overlays (`STAGEn.EXE`, loaded at
  0x80105400) built without optimisation and with the PC's entity layout, so
  its additions translate almost line for line (capstone with `skipdata`).
  Enemy ids 0x16..0x1F are placeholders on PC; in Arrange an id whose
  Director's Cut model the converter copied loads it (0x16 is Forest's
  zombie, `em1016`/`em1116`), saved as `ARRANGE/ENEMY/DC1016.EMD` and so on
  because `ENEMY/EM1016.EMD` is already the Saturn's Tick. Once Forest's
  model is read the entity becomes id 0, an ordinary zombie, as the
  Director's Cut's loader does (aim, damage and hit reactions are all
  indexed by id and stop below 0x13/0x14); the Director's Cut's zombie
  behaviour 11 (`zombie_get_up`, lying until a room event clears bit 0x80,
  then gets up) and its lying record are in `Zombie.cpp`.
  Arrange room scripts choose their enemies with the Director's Cut's
  Arrange bit, `MSF2_ARRANGE` (bank 5 selector 0x2E), which `room_set`
  keeps equal to `g_arrangeMode`. Their sounds: the PC names a room's enemy
  sounds by room (`g_RoomSoundNameTable`), so `dc/arrange_sounds.py` writes
  `ARRANGE/SOUNDS.TXT` with the slots an Arrange room's enemies need from
  other PC rooms, and `Room_LoadEnemySoundBanks` reads it in Arrange mode. SOUNDS.TXT also lends room sounds an Arrange room's
  own scripts play where its PC room's row has none (`SCRIPT_SOUNDS`):
  room 101's dogs crash through the windows with slot 23, room 718's crows
  with slot 24 - glass.wav both, found by matching each Director's Cut room's
  PlayStation samples (its sound bank, header +0x8C/+0x90) against the PC's
  sound files.
  The Director's Cut's other Arrange rules are found by its tests of
  0x800c3004 & 0x20000 (its msf2); so far the Hunter's decapitation gate
  (75/52 player health in Arrange, `Hunter.cpp`) and its fast zombies
  (behaviours 12-14, the flag at entity+0x16B, `zombie_chase_walk`), its
  damage table and the handgun's critical (`s_arrangeDamage`,
  `s_arrangeHandgunCritical`, `WeaponDamage.cpp`: a handgun shot hits as
  the Colt Python's on 2 rolls in 16), Rebecca's 64 health (`RoomInit.cpp`)
  and its custom handgun, a separate item from the Beretta: item 4 in an
  Arrange game (the PC's dum-dum Colt Python, which no room places) - called
  BERETTA, its own description, icon 0x4B (the Director's Cut's four extra
  icons are added to `Data/ITEM_ALL.PIX`) and examine model
  `Item_m2/I00V_S1.IVM`, 15 rounds of clips, firing as the Beretta
  (`Re1DcWeaponOfItem`) and drawn from `Players/W0F.EMW`/`W1F.EMW` (the
  Beretta mesh painted on the Director's Cut's own Chris and Jill sheets;
  `make_weapon_sheets.py` lays them out on the weapon sheet from the
  Director's Cut models `arrange.py` keeps in `overrides/sources/dc/`, off
  the disc; Rebecca's, `W3F.EMW`, is the port's: her W32 - Jill's mesh -
  with W1F's texturing, made by `arrange.py`). `Re1DcApplyArrangeItems`
  (`MenuData.cpp`) swaps item 4's
  records in and out; an Arrange Jill starts with it, Arrange rooms place
  it, and `g_optArrangeHandgun` (on) can turn it back into the Beretta. The
  player outfit swap is left out on purpose: the chosen costume stays.
  `dc/arrange_survey.py` lists what the Arrange room scripts use that no PC
  room does. The Director's Cut numbers some items differently: its
  Lockpick is 13 (the PC's Dum-dum Rounds) and 49/50 are the two halves of
  the Moon Crest Arrange places in rooms 20A and 210 (after Yawn), combined
  into it. `arrange.py` renumbers its rooms' items for the PC's table
  (`DC_ITEMS`: Lockpick 49, first half 13, second half 50) and appends the
  halves' icons to `item_all.pix` (0x4D/0x4E); in an Arrange game items 13
  and 50 are the halves (`Re1DcApplyArrangeHalves`, MenuData.cpp: the Moon
  Crest's name, description and model, combine groups 35/36), and their own examine models, the Director's Cut's
  `Item_m2/I60V_L.IVM` (first half) and `I60V_R.IVM` (second) - its model
  table, u16 file numbers at SLUS_005.51 0x7E66A, and its item records at
  0x7E9A0 (item N at +N*4) say so; both are key items with no count, named
  MOON CREST, "A carving of the moon.". The PC tells ammunition by number
  (11..18 show a count and stack), so item 13 asks `Re1DcArrangeHalfA` first
  (no count, no green-Arrange doubling). Combining them makes the Moon Crest,
  which was never a combine's result on PC: its record's combine group is
  0x80, past `g_ItemImageTypeTable` (item_mix.pix rows), so
  `menu_item_combine_refresh` draws such a result's icon from item_all.pix
  (`g_ItemsImageBuffer`) instead. Emulator: both halves in an Arrange
  inventory (set through the debug menu's inventory editor, which rebuilds
  the slots - poking memory alone does not), no count, CHECK shows the half,
  combined into one Moon Crest with its own icon. It also draws
  solid the object faces the Director's Cut marks semi-transparent where
  the PC's own model is solid (`opaque_like_pc`: room 107's glass cabinet -
  the PC blends a marked object whole; drawn texel by texel, as the
  PlayStation does, its dark glass top is see-through, and the owner
  prefers it solid). The Director's Cut's
  spider spawn kind 4 (room 405, at Wesker's feet) lies dead from the start
  (`wsp_state0`, WebSpinner.cpp). Effects: the PC picks each room's effect
  sprite colours and blending per page from a fixed per-room table
  (`g_RoomEffectSpriteTable`, 0xFF = not drawn); the Director's Cut's
  Arrange rooms lay their sprites out differently in eleven rooms, so in an
  Arrange game `effect_depth_record` (EffectSystem.cpp) gives those pages
  the record of a PC room with the same page, or one of two added records
  (the dogs' window glass in room 101, the crows' in room 718, which fell on
  a page the table leaves out).
- **Per-texel semi-transparency.** The PlayStation blends only the texels
  of a semi-transparent face whose palette entry has its top bit (STP) set.
  The PC does it once, for room 20A's water tank: the model half
  see-through, then a copy over it, solid, from a texture with the STP
  texels cut out (FUN_00484d90/FUN_00484e40/FUN_00485000). That copy lands
  above the screen here, so the tank came out see-through, stand and all,
  and the draining water showed through its foot. The Dreamcast draws the
  solid pass from the model's own spare object entries instead
  (`Re1DcOpaqueTexelPass`, TmdRenderer.cpp; `Re1DcTexelBlendSlot` names the
  tank). The tiger statue's blue jewel (rooms 10D/60D, object 1), which
  cmd_omodel_set marks semi-transparent (FUN_00473e40), has no STP texel, so
  it is drawn solid (still unlit) instead of half the dark statue behind it.
  Room objects' palette entry 0x8000
  (black, STP) is moved to 0x8400 where index 0 is not the colour key
  (`Re1DcSolidStpBlack`, CmdFunctions.cpp): the PC keys out every black
  entry of such a palette, which made holes in room 20A's bookcase doors,
  room 20F's cupboard and the dark grain of other furniture; the
  PlayStation draws them black.
- **Crow gallery text.** The PC rewrote the crow gallery's two clues (rooms
  117/617: the big painting's title and the last painting's message). An
  Original game shows the PlayStation's words instead ("Give Me Peaceful
  Sleep", "Give me the peace of death...": `crow_gallery_message`,
  `RoomInit.cpp`); an Arrange game reads the Director's Cut's room, which
  has its own ("From cradle to grave.", "The end of life."), shown without
  the Director's Cut's stray full stop after "entitled".
- **File pictures.** Bio Hazard (Japanese PlayStation) draws a picture of
  each document behind the page being read; `dreamcast/tools/jp_file_pictures.py`
  copies its `ITEM_M2/FILEI01..17.TIM` from the owner's disc to
  `overrides/USA/Item_m2/`, and the English reader (`pickup_screen_render`,
  MainMenu.cpp "File pictures") draws the file's picture, chosen by the
  Japanese table `g_jpnFileiIndex`, behind the white-on-transparent pages
  the way the Japanese reader does (`g_jpnReaderFrame`), with the arrows on
  the picture's sheet in place of `arror.tim`. It fades out on the pages
  that are a picture themselves (a palette without transparent black at 7:
  Barry's photo, the pass codes). FILEI01, 02 and 05 are used by no file.
  Without the files the reader is the PC's.
- **Knife Master (Deadly Silence's Master of Knifing).** BATTLE MODE's third
  entry. `KnifeFight.cpp` is the DS knife module ported function by function
  (DS byte layouts, accessors at DS offsets); `KnifeMode.cpp` is the Dreamcast
  side (stage view, enemy bodies, HUD, menu, results, VMU top four). Facts and
  addresses: `Research/DS_Master_of_Knife/FINDINGS.md` and `PORT.md`, beside
  this repo. The single-screen rule applies: the DS's real screens and art,
  adapted to one screen. The pause is the game's own (`PauseMenu.cpp`), YOU
  DIED the PC's. Assets: `dreamcast/tools/ds` (`knifing.py`, `knife_models.py`,
  `knife_fx.py`, `knife_music.py`, `knife_screens.py`, `knife_sounds.py`);
  the menu picture is `overrides/sources/knife_ds/EDIT_ME_knife_menu_picture.png`.
  The engine's 250 TMD slots do not hold a stage's five copies of each enemy,
  so knife fights only get 90 more on the heap (`TmdExtraSlots_Ensure/Release`,
  released at the first cleanup outside the mode) and copies borrow the first
  copy's vertex and index buffers (`g_tmdSlotSource`, `g_tmdSlotBorrowed`;
  `ObjectCleanupCallback` leaves those buffers to the lender). Peak 332 slots,
  lowest free heap about 1100 KB. Test stages in order, not by jumping: a jump
  hides what the earlier stages leave loaded. Critical hits are counters: a 20
  frame window from the enemy's attack animation (`kf_windows`); 18 scored in
  one emulator fight (tally +0x18), never heard, since tests run muted. The
  music gap the owner reported is not in the track and the stream had 0
  underruns; it waits on a hardware test.
- **Battle titles.** BATTLE GAME has a title of its own
  (`Battle_TitleState`, `BattleResults.cpp`; `make_battle_title.py` bakes the
  owner's art and logo): BATTLE in from the left, GAME from the right, a white
  flash, then GAME START and RANKING. `characterSelectionScreen` sends the
  Battle Game and Knife Master to their titles first (`Battle_ToSelect`,
  `Knife_ToSelect` say when the title has passed them on). The title menu
  leaves for both by `TITLE_CONFIG_LEAVING`, the quick fade Extreme Battle
  uses, not the new game's flash. Coming back to BATTLE MODE
  (`g_titleBattleReturn` 1) lands on the battle last chosen
  (`s_titleBattleCursor`).
- **Battle Mode.** The title's BATTLE MODE opens a choice (BATTLE GAME so
  far) that starts the Saturn release's Battle Game (`BattleMode.cpp`,
  `g_battleMode`), copied from its battle program GAME5.PRG and ranking
  program RANKING.PRG (SH-2, load at 0x0602B000; disassemble with
  `sh-elf-objdump -b binary -m sh2 -EB`). `dreamcast/tools/saturn/battle.py`
  makes `overrides/USA/BATTLE/` from the owner's Saturn disc: the fifteen
  rooms (STAGE8, Saturn LZ) as their differences from the PC rooms they copy
  (`.RDP`, rebuilt by `LoadFile`), zombie Wesker's models, the results
  screens' backdrop and font sheet, and the rooms' extra enemy sounds
  (none). A battle room is played as its PC room (`s_battleRooms`) with the
  battle file read in its place; the Tyrant's lab (room 15) shows the Saturn's own
  backgrounds - its tubes painted smashed, the capsule painted in, the lab
  door at the back - with mask pictures cut from them (a mask texel is left out where the
  Saturn's picture differs from the PC's: a tube that is no longer there), and without the four
  glass tube models its script puts out, which the Saturn does not show
  (`OWN_PICTURES`, `HIDDEN_OBJECTS`; `saturn/bss.py` reads the Saturn's
  room pictures). They go in `BATTLE/` under the PC's names, listed in
  `BATTLE/FILES.TXT`, which `LoadFile` consults while `g_battleMode` is set
  (`BattleRedirect`, as Arrange's `files.txt`). Every other battle room's
  Saturn pictures are the PC's. The port makes room 15 a two-Tyrant fight
  (the user's idea, from the Saturn story's second Tyrant, GAME4.PRG; notes
  in `Research/Saturn_Second_Tyrant/`): `battle.py` adds a second Tyrant in
  slot 1 and stands glass object 0 in the tank by the door; the first
  Tyrant is ordinary (220), the second loads its own model copy coloured
  gold (`Battle_IsGoldTyrant(e)`, RoomInit's variant 5 - it was 3, which
  the Blender test creature later took: room 15 then loaded `creature.emd`
  as the gold Tyrant and crashed at its door; each EnemyVariant_Request
  number must stay one model's) and waits out of
  sight (status bit 2 and behaviour bit 0x80, above the tank, so nothing
  collides with it or aims at it). The Saturn starts its scene when the
  player heads for the far exit; the Battle Game has no exit to head for,
  so 75 updates after the first one is down the Saturn's sequence runs (`Tyrant.cpp`, "the Battle Game's last room"):
  camera 5 (no room objects drawn there, `Battle_HidesRoomObjects`), the
  player turned to the tank, then the gold Tyrant bursting out (animation 6
  from frame 85, the PC pod's glass shards moved to the tank, the glass
  object hidden), cameras 1 and 2, the pad back. The first one's body stays; doors name battle rooms; the kit goes in
  the item box; a cleared fighting room shows STAGE CLEAR! and opens the
  next; once a room is cleared its spiders release no young and any already out stop (`battle_calm_spiders`: the clear does not count them, and they bit the held player); losing a Battle Game brings the title back on its BATTLE MODE menu (`g_titleBattleReturn`). Zombie Wesker (room 12's first enemy) is a naked zombie in
  behaviour 9 (chase, double health) with em1017; the gold Tyrant (room 15)
  has its palette moved +4/+3/-5 (the Saturn's 0x603a680 on its own Tyrant
  palette, whose tones match the PC's) then red x1.2 and blue x0.75, because
  the Saturn draws it warmer than the PC's lighting does (measured from a
  recording), and 700 health. After room 15,
  `BattleResults.cpp` shows SCORE and RANKING (points: supplies left x2/6/
  10/15/150, life %, seconds under 720/420 plus 50 a minute; rank
  "JIHGFEDCBAS"[points/100]), three-letter names, and keeps each
  character's top ten on the card in the settings file `RE1sys.dat`,
  after the settings, written as soon as a run makes the table (the
  Saturn asks "Do you want to save?"; the user preferred it automatic)
  (`Re1DcSettingsSaveBattleRanks`; earlier discs' `RE1bat.dat` is still
  read when the settings file has none). The Saturn's closing question
  ("Do you want to continue this game?") is left out too, at the user's
  wish: the action button on the table returns to the title's BATTLE MODE
  menu (`g_titleBattleReturn`). Its SAVE2.BIN lettering (rows 160-239 of
  `BATTLE/BATFONT.TIM`, added by `saturn/battle.py`) is unused. Music: the Saturn's
  recordings as `Sound/sat_*.wav` when on the disc, else the PC's track:
  `dreamcast/tools/saturn/battle_music.py` makes `sat_battle` (fighting
  rooms; an introduction, then a repeat named by a `smpl` chunk, which the
  streamed-music player loops from - `Bank::loopStart`), `sat_success`
  (once, after the last room's clear) and `sat_name` (SCORE and RANKING)
  from the owner's recordings. The Saturn's room music numbers are the
  PC's music groups (its loader plays BGMnn.CDP; 0x40 is BATTLE.CDP, 0x34
  in the battle stage BGM34B): rest rooms Bgm_31, Yawn Bgm_08, Plant 42 and
  Black Tiger Bgm_23 (BGM23/BGM27.CDP are one file), the Tyrant Bgm_24 -
  the PC tracks until `sat_bgm0f`/`06`/`23`/`34b` recordings are made.
  The battle loop is GAME5 0x6088840: STAGE CLEAR! (message font, 112,112)
  for 120 updates with the clock stopped, then a fade and the door; after
  room 15 the music stops, 7 updates, the success theme, the room's picture
  fades out over 8 and its masks (RoomSprEntry.active) and objects go, and
  for 400 updates the camera turns around the player (level, around a
  point 2560 above its root, closing on 1024 away, turning 450 - n a
  update) - `battle_showcase_*`, drawn as the room with
  `MSF_SCREEN_STANDALONE` and `MatrixToCamera`. The clock is `PrintText8x14`
  colour 1 at 32,32 from `"%02d^%02d="` (font page 30's '^' and '=' are
  ' and "), as the Saturn's (0x60365c8).
- **Extreme Battle fixes (2026-10-26, from the owner's Rebecca run).** A scene
  can no longer change the picked character (cmd_state_byte_set skips index 9
  in Extreme: ROOM3100's lift arrival set Chris, room_set swapped Rebecca for
  Chris's backup health 0). MO disks become the character's strongest gun's
  ammo (Extreme_RoomItem). The lab terminal's visual-data-room lock (0x25) is
  released at the start; the MO disk room (0x26) stays locked. No Brad radio
  call (events 0/1 skipped in 2-00 and 2-04). The Black Tiger cave's web is
  moved over door 0, the way on (Extreme_EnemySet moves its enemy_set; door 1
  back on, door 0 off until flag 0x8A). Scenario flag 0-3D set at the start:
  cave 2-0B after the boulder chase (the boulder smashed into the wall, the
  invisible boxes across the passage off). GAME START and the player pick
  play sound\ex_start.wav / ex_pick.wav (MENU_SOUND_EX_*; RE2 DC's own
  Extreme Battle banks CORE14/CORE15 entry 03, all candidates in
  overrides/sources/extreme/re2_sounds; decide.wav without them); GAME START
  goes white then black in ~0.7 s, the pick's hold is 28 updates.
- **Extreme Battle** (in progress; design in
  `Decomp RE1/Research/RE2_Extreme_Battle/DESIGN.md`). BATTLE MODE's second
  entry (`g_extremeBattle`, `ExtremeBattle.cpp`): the real rooms played
  backwards, not room copies. A run starts in the lab's Tyrant room (5-13)
  with the character's kit in eight slots (`Re1DcPlayerSlots` counts them
  everywhere) after the briefing over black, with no prologue film, the
  PC's damage, health and ink ribbons whatever the Game Options say, and
  death returning to BATTLE MODE. Rooms come up without their story scenes
  through scenario flags: `s_startFlags` for the whole run (bank 1 C0 set:
  no Rebecca; 4B clear: no Jill in the lab) and `s_roomFlags` set only in
  their room, just before its start-up script (`Extreme_RoomStart`, called
  in room_set): 0x37 "Tyrant fight done" in 5-13/5-14 only, because
  elsewhere it starts the self-destruct escape. A room script's bit_test
  passes when the flag DIFFERS from its third byte. The clock is 1/60 s,
  +2 an update; stage 1 ends on the fountain lift's arrival in the
  courtyard (stage index 2), once `g_message_flags & 0x104` (enemies and
  player control) is back: STAGE CLEAR with the time, then the next goal.
  Emulator: the lab route 5-13 -> 5-00 quiet for Chris and Jill (zombies
  kept), the lift up, STAGE CLEAR. Stage 2 starts with the story flags its rooms need (`s_startFlags`): the
  fountain drained with both medals in (0-1B/1C/1D: the lift comes up into an
  empty basin; the cage, the steps, then round the basin to the ladder hatch
  down to 30F - emulator), the courtyard's winch lift waiting at the bottom
  (0-30: Falls 302 <-> courtyard 301 both ways - emulator) with the courtyard
  pool full (0-2F clear: drained, 302 pours water down the caves' ladder),
  the guardhouse corridor's door into Plant 42's room there (0-44: without
  it ROOM4080 puts "obstructed from the opposite side" in its place, as the
  original does until you have been inside - emulator: 408 -> 40C, the plant
  drops in) and that corridor's number panel solved (0-21, its side door).
  Doors a room script covers with a message only open by such flags;
  door_try_enter never sees them. Left shut on purpose: the fountain's welded
  gate (its room 303 has only a jammed door), the second-playthrough closet
  (6-12, 0-7B), the lab doors that need its power. Stage 2 plays the PC rooms as they are
  (fountain lift down, caves 30F/30D/30C Black Tiger/30B/307, the Falls,
  gate path 304, guardhouse 400/405/408) except Plant 42's room, whose
  bank-1 flags 37/38 are set there (`s_roomFlags`, now {stage, room, bank,
  flag}) so the plant is fought without the partner's rescue scene, and its
  fireplace's Helmet Key is the battery (`Extreme_RoomItem`, from
  cmd_item_model_set; the item arms once the player has walked into the
  fireplace's trigger area, sys flag 3E, and the plant is dead). The battery
  goes in the Falls' socket (room action 4: item-use flag 0x0C), which
  powers the lift (0-32); riding it up to the garden (3-00) ends stage 2.
  Stage messages use global id 0x43 with their text replaced: 0x5B..0x5D are
  loading messages, which main_loop cuts short on a button press without
  giving the message flags back. Stage 3: killing Plant 42 raises scenario
  flag 0 (the second-visit mansion, +5 on door stages, room_transition_load),
  so the garden's door leads to 6-1B. The second-visit main hall gets bank-1
  flags 00/02/03 (none of its scenes). The four chemicals borrow the lab's
  UMB No.2/4/7/13 (mixes Yellow-6, NP-003, V-JOLT as SAMPLE 2/4, 3/4 and
  T-VIRUS) with their own names (ending 0x07, the message's return from an
  item name), descriptions and combine groups 37..39
  (`Re1DcApplyExtremeItems`, MenuData.cpp). One is always in the lesson room
  (7-0C, Yawn 2) on a new pick-up written straight into the room action
  table (`Extreme_RoomPlace`: slot 0x17, a record laid out as
  cmd_item_model_set's operands, taken flag 0xF8); three go to 3 of 7 rooms
  rolled at the start, each turning one of the room's own pick-ups into the
  chemical. Entering the second-visit main hall holding all four (mixed or
  not) places the heliport Tyrant (id 0x10, killed flag 241, its eruption
  entrance) by a built enemy_set; door_try_enter refuses every exit while it
  lives (`Extreme_DoorHeld`); below 201 health it takes its rocket death
  (`Extreme_FinalTyrant` in tyrant_update: behaviour_flags 0x40 and state
  word 0x000D0008, as yield_to_scd hands the SCD a Tyrant). The hall's room
  action 3 (the front doors) is the run's: missing chemicals, Tyrant alive,
  sample unmixed each have their line; otherwise the last STAGE CLEAR, the
  ending, and the title's BATTLE MODE (g_titleBattleReturn + g_resetGameFlag).
  Emulator: the whole finale. PLAYER SELECT (`ExtremeSelect_*`, Extras.cpp)
  is RE2's (BIO2DC.EXE 0xF86B4, its 0xF9E1C/0xF9EE0): the five partner
  models (em1020..24) loaded at once into enemy slots 0-4 and g_DataBuffer
  stand on a wheel (RE2's layout, RE1's art - the user's design: the status
  screen's bars and a grey PLAYER SELECT plate on top, `select_top.png` in
  overrides/sources/extreme; along the bottom one panel drawn in the
  inventory's style by make_extreme_assets.py - its bezel's double ridge at
  the measured colours, its blue darkening upward, a divider - with the name
  and five kit lines in RE1's 8x14 game text from fontus.tim and the kit's
  six pictures keyed onto the blue with their counts in the status screen's
  green digits; red arrows at the screen's edges, y 108) of radius 2250 seen
  by RE2's own camera (5190,-2400,780)
  -> (0,-2000,130), projection 300 - RE1's people are RE2's size, hips 1807
  up; places 819 apart, front 1024, turning 32 an update, facings eased to
  RE2's table; lit less the further back; the boxes (`EXSELPN.TIM`) drawn
  over the models; name and kit typed with RE2's block cursor (font cell
  127). Each holds their own weapon: a playable weapon file on the partner
  model (all ten files - models then weapons, `xsel_load_step` - read in
  the select's first update, behind black, as RE2 loads before its select
  shows (not in ExtremeSelect_Open, which runs before the fade's black frame
  is shown - the half-faded menu stayed up while it read; one fully black
  frame is shown first, Open puts up a black picture and the background
  comes with the files, and MenuFeel's full black is the opaque fill): read one an update while the screen was up, each read
  held the game 0.2-0.5 s, so for seconds the wheel crept, a held direction
  repeated and A went unheard; the select asks main_kos for the game's 30
  updates a second, `g_Re1DcHalfRate`, at RE2's per-frame timings: five
  models at 60 crawled on a console) (`Re1DcPartnerHoldWeaponFile`, CharacterNpc.cpp - the file's
  hand-and-weapon mesh on joint 14, its moves for Joint_move; partner and
  playable models share the 15-joint skeleton): Chris W03 shotgun, Jill W16
  bazooka, Barry W04 Colt Python (his weapon sheet is made for
  g_weaponPathTable block 2, Chris's files - his own W24 drew with the wrong
  texels), Rebecca W3F Arrange Beretta, Wesker Chris's W01 knife from
  Chris's sheet (`g_Re1DcWeskerChrisSheet`, EntityModelLoader.cpp, set only
  while the select loads). They idle as player_behavior_00_idle: the
  model's own move 0 for 100 frames, then the weapon file's move 0 into its
  move 1 loop (for the knife and handguns that idle raises a hand to the
  face). On A (only the decide sound - no title voice, no title white flash
  after: the title's hand-off goes straight to its last, dark fade state, 4)
  a white flash over the scene fading over 24 updates (RE2's, about 0.8 s,
  measured from the owner's video) and the weapon file's move 5, the raise to aim
  (Jill's 8, aim up: her hip-height launcher would be behind the boxes),
  held at its end. The boxes' overlay is exactly their frame (x 8..311,
  y 150..237: a band of backdrop in it cut the models off). Extreme
  Battle's Rebecca has Arrange's Beretta (item 4, `Re1DcArrangeHandgunActive`
  true for her whatever the Arrange option). A run starts at the back of the
  Tyrant's room in front of his tank (10700, 9000, facing 0xC00) on camera
  2: camera 0's zones do not reach there, so room_set takes the camera and
  its zone group from `Extreme_StartCamera` once. Rooms hold only supplies:
  `Extreme_RoomItem` (from cmd_item_model_set; a left-out pick-up is set up
  as already taken - its room-items flag cleared - never skipped: skipping the
  command left its model slot holding a previous room's object and faulted
  a console in render_room_objects) keeps ammunition, ink
  ribbons, herbs and sprays plus the run's battery and chemical spots, and
  leaves out keys, crests, files, maps, weapons and the lab's bottles; and
  cmd_enemy_set places no S.T.A.R.S. member (ids 0x20 on - the lab's dead
  Wesker among them). Its menu (`ExtremeMenu.cpp`) is the owner's mock-up:
  the green logo over the picture held at 55%, the entries in the title's own
  lettering (`TitleMenu_Text`, menufont.tim), at RE2's pace measured from the
  owner's video (60 updates a second): the picture fades up over 36, the words
  slide in over 30 and flash as they meet, the entries are there at once;
  GAME START flashes white (15), darkens the picture under the logo (42),
  fades the other entries, then fades logo and GAME START out over 156 - about
  3.7 s to black (RE2's 3.9). Music (the user's choice; RE2's mode does have its own music - an earlier
  note here saying its rooms play their normal music was wrong): its menu
  plays `Sound/ex_menu.wav` once as it comes up (RE1's unused track 2,
  ExtremeMenu.cpp), PLAYER SELECT loops the game's own `bgm_49.wav`
  ("Barry's Conversation" on the OST - found by matching the owner's
  recording's notes against every game file, 0.95 against 0.74 for the
  next), its rooms `ex_battle.wav` (the prototype of Yawn's
  theme), boss rooms their boss's theme - Black Tiger and Plant 42 Bgm_23,
  Yawn's lesson room Bgm_08, the main hall once its Tyrant is coming the
  Tyrant's (`Battle_RoomMusic`). Both made by `saturn/battle_music.py
  --extreme NAME RECORDING DIR` from the owner's recordings, 22050 Hz 8-bit
  mono, levelled to sat_battle. Barry and Wesker are playable: Barry as
  character id 2 (Jill's scenario, PLAYER SELECT's mapping) with his own
  `Enemy/CHAR12.EMD`, and Wesker as Chris (id 0) in the hidden costume
  `XWESKER` (`COSTUME_XWESKER`, worn only for his run: `costume_of`,
  EntityModelLoader.cpp; ExtraCostume_Covers never offers it).
  `dreamcast/tools/model/make_extreme_people.py GAME_USA OVERRIDES_USA` makes
  both: a playable model has 16 mesh objects (the 16th is the ejected
  magazine, joint 15) and the game's CHAR12 and EM1024 have 15, so Chris's
  magazine is added with its two texture patches copied into free room;
  Wesker is Chris's moves on EM1024's skeleton, mesh and texture (every
  partner model's skeleton is its playable one's). A weapon file carries the
  skeleton the body takes while it is out, so `make_weapon_sheets.py` (run
  after) writes Barry's `Players/WxxB.EMW` - every one, W00 the empty hand
  too - with CHAR12's joints (`FIT`), and Chris's copies `WxxC.EMW` into
  `Costume/XWESKER/` with Wesker's (`FIT_FOLDERS`), which
  `Re1DcWeaponCopyPath` reads before `Players/` (Rebecca's own files carry
  Jill's joints - an original quirk, left). Their grunts: Deadly Silence's
  (`dreamcast/tools/ds/extreme_grunts.py GAME_USA GRUNT_DIR OVERRIDES_USA`,
  `Sound/Barry01..04`, `Wesker01..04`: PC Chris01..04 are the DS Chris bank's
  first four in order; their 01 = DS 00, 02 and 03 = DS 01, 04 = DS 02, the
  death cry), tables 8 and 9 of `g_charactersSfxTable`. Kits `s_kitBarry`,
  `s_kitWesker`. Their status portraits are the owner's
  (`overrides/sources/barry.png`, `wesker.png`, through make_statface.py):
  Barry in cell id 2 of `Statface.tim`, Wesker in Chris's cell of
  `Data/STATFACW.TIM`. Type B (`STATFACB.TIM`, live-action) is the owner's
  revised set over the PC's sheet (`sources/*_b.png`, cut from
  `typeb_strip.png`; re-run make_statface.py after make_options_assets.py,
  which copies the PC's sheet over it), Wesker's in `STATFAWB.TIM`.
  `Re1DcPortraitFile` gives a Wesker run his sheet of the chosen type; game_start reloads slot 9 when the wanted sheet changes
  (`Re1DcPortraitsFollowRun`, GameOptions.cpp). Wesker's Beretta
  has Arrange's handgun critical (WeaponDamage.cpp, g_extremePick 4). Emulator: both picked, kit, equip, aim. The select saves and puts
  back the texture banks' redirect/allocated tables (each model load marks
  its banks and nothing clears them). No door wants a key in Extreme Battle
  (door_try_enter: a key's door or a one-way door opens, its lock flag
  raised; only 0xFF jammed doors stay shut). rearrange_item_slots
  (SaveLoadScreen.cpp) counts `Re1DcPlayerSlots()`: at 6 it wiped slots 7-8
  when an item was used up (Rebecca's herb took her ink ribbon). Room music:
  `Sound/ex_battle.wav` in every room when on the disc
  (`Battle_RoomMusic`; `saturn/battle_music.py --extreme RECORDING DIR`
  makes it from the owner's recording of RE2's, looping from the start, at
  sat_battle's loudness; it goes round between two points where the music
  repeats sample for sample - 2.00 s to 50.75 s, two of its 24.38 s
  repeats - not from its opening hit after its fade: `find_loop`, and
  `--reloop WAV` to redo a finished file). Not yet: levels, records, the art.
- **Saturn models.** `dreamcast/tools/saturn/` reads the Saturn release's
  disc image. Each `ENEMY/*.EMD` there is the PC-format model, byte for byte,
  followed by the Saturn's own mesh and textures (compressed; `unpack.py` is
  the game's decompressor transcribed from `GAME1.PRG`) and palette, all in
  Sega SGL structures (`model.py`). `render.py` draws them. `EM1016`/`EM1116`
  are the Tick - the Hunter's skeleton and animations with its own mesh -
  and `EM1017`/`EM1117` zombie Wesker. `convert.py` writes a PC-format
  model from one (the skeleton and animations copied, the mesh rebuilt as
  triangles, the per-polygon textures packed into one 256x256 sheet at about
  half size) brightened 1.35x (`BRIGHTEN`: the Saturn paints model
  textures darker and brightens them as it shades; measured on the zombie,
  which both releases texture with the same art); put as `dreamcast/overrides/USA/Enemy/EM1016.EMD` and
  `EM1116.EMD`, the underground's Hunters become Ticks by a roll kept in the
  save (`EnemyVariant_Tick`, `EntityModelLoader.cpp`; `RoomInit.cpp` loads
  both models in a room that has both). `sound.py` reads the Saturn's
  per-room sound files (`SND/SExxx.CDP`, Sega tone banks). Room 309 has one
  for Hunters and one for Ticks, and they differ only in the enemy's three
  cries (he_jump, he_dam, he_nout); `sound.py DISC tick DIR` writes the
  Tick's as `tk_jump/tk_dam/tk_nout.wav`, which go in
  `dreamcast/overrides/USA/Sound/`. `SoundSystem.cpp` loads them beside the
  Hunter's in the cave rooms and `Snd_em` plays them for a Tick.
- **Zombie technician (female zombie).** The user's Blender model
  (`Desktop/Female Zombie/Female Zombie - technician v2.blend`, exported by the
  add-on on the zombie's skeleton with its 31 moves) is
  `dreamcast/overrides/USA/Enemy/EM1018.EMD` (`RE1DC_FEMALE_ZOMBIE_FILE`). She
  is one placed enemy, not a stand-in (the user wanted the back passage's
  zombies back; an earlier build swapped one zombie in three): the lab's
  visual data room (stage 5 room 4, the slide room, no enemy in the
  original or Arrange) gets her after its init script
  (`Re1DcPlaceTechnician`, called from `room_set`): a 0x1B enemy_set built in
  code - white-coat zombie id 0, behaviour 4, two collision boxes as room
  503's, slot 0, at `RE1DC_TECHNICIAN_X/Z` facing the door
  (`RE1DC_TECHNICIAN_ANGLE` 3072). Her killed flag is enemy flag 240
  (`RE1DC_TECHNICIAN_FLAG`): no enemy_set of any PC or Arrange room uses it
  and no room script tests it (scanned). `Re1DcTechnicianHere` (her room, not
  the Battle Game or the attract demo, flag clear, file on the disc) gates
  everything; `EnemyVariant_Female` is true for the enemy with her flag in her
  room, so RoomInit loads her model (variant 4) and `Snd_emBank` her voice.
  Her room's sound slots 0-9 are empty in the original, so
  `Room_LoadEnemySoundBanks` fills them from room 503's (the lab zombies')
  while she is there, and `Room_LoadTickSounds` loads
  `fz_cry1/fz_cry2/fz_fall/fz_moan.wav` (`dreamcast/overrides/USA/Sound/`) for
  slots 4, 5, 8, 9. Her texture lands in banks 14-15 (bank 16 after her), clear of
  the slide pictures (bank 9). Emulator-checked: she walks to Chris, auto
  aim swings him onto her (angle 1536 -> 680, her bearing), the Beretta
  hits, she dies with a blood pool and is gone on re-entry; the back
  passage's zombies are the originals again. Not checked: the slide show
  played with her in the room. Her model moves the room's mask picture to
  bank 0x10, which the original AddSprite (`cmp edx,0x10; jle`, 0x0046de0b)
  keeps in the first VRAM band: the table's masks vanished and Chris drew
  over the table. The Dreamcast build treats page 0x10 as the second band
  (SpriteRenderer.cpp, `pageCode >= 0x10`); PC unchanged.
  Her room's one small walking zone left her lost behind the table, so
  `Re1DcTechnicianZones` (after LoadRoomRdt) points walk_zones at a ring of
  four zones round the table and chairs (screen end, right aisle, door end,
  left aisle); emulator: from the right aisle she goes round the screen end
  to Chris in the left aisle and bites. While the slide projector shows in her room
  (`Re1DcSlidesShowing`: the interactive-screen scenario flag, which
  lab_slides_finish clears - `g_labSlidesFuncIndex` stays 2 after the
  slides, so testing it froze her for good) GameLoop neither updates nor
  draws enemies; emulator: hidden in front of the screen through the real
  slide show, chasing again the moment it ends. She also waits, still drawn,
  through the room's scripted scene (the panel's switch turning the wall:
  its event scripts clear g_message_flags 0x100, the player's control bit,
  until the end - `Re1DcTechnicianHeld`); enemies freeze for message boxes
  on their own (zombie_update's 0x04 test) but not for scenes, and this room
  had no enemy to freeze. Emulator: frozen through panel, switch and wall,
  chasing again after. The RE2
  Dreamcast banks: `COMMON/SOUND/ENEMY/ENEMYnn.SAP` = 16-byte header +
  ADT-compressed body (`adt.py` from offset 16) -> "SOSB" (count, record
  offsets), 64-byte "SOSP" records (byte +4 and u16 +6 = address of the
  sample data just past its "SOSD" tag - entries share data; nibble count
  u16 at +10; pitch word at +0x10, 0x7800 = 22050 Hz), Yamaha AICA 4-bit
  ADPCM. A bank is per ROOM, not per enemy: each Sce_em_set's Sound_flg
  byte is a sound type; BIO2DC.EXE's pair table at VA 0x194e7c (73 pairs,
  index = bank number, decimal in ENEMYnn / hex in ENEMnn.EDH) picks the
  bank for the room's one or two types. The zombie girl (id 0x13) uses
  types 0A/0B/2C/2D, only in pair banks 36/41/51/52/56, and all of them hold
  the same four female clips (entries 24-27; entries 0-9 are the shared
  zombie steps/hits): 24, 25 = attack cries, 26 (0.4 s) = knocked-down
  groan, 27 (1.8 s) = moan. ENEMY03 (type 0x24) is a MALE zombie set - the
  first pick used it by mistake and the user heard it.
  Extras: ZOMBIE TECHNICIAN under CREATURES (VIEW_FEMALE).
- **Replacement and extra game files.** A file under `dreamcast/overrides/USA/`
  goes on the disc in place of the one at the same path in the user's copy,
  which is never modified; a file with no counterpart is added. The folder is
  ignored by git. The status-screen portraits
  are made this way: `dreamcast/tools/make_statface.py` rebuilds
  `Data/Statface.tim` from PNGs. The character select cards are the same
  idea: `dreamcast/tools/make_select_cards.py` exports `Data/Select_b.tim`
  to PNGs and rebuilds it from replacement cards or just the two photos.
- **Pacing.** main_kos.cpp starts updates on the display's vertical blanks
  (a vblank handler counts them): every second blank in play, every blank
  where the PC pump would use 16 ms. The port always drives 60 Hz. Paced by
  the 33 ms clock, frames judder; the price is the PlayStation's 29.97
  updates a second instead of the PC's 30.3. A late update still runs the
  next one at once, with no catch-up.
- **Diagnostics.** Both triggers + Y steps an overlay through two pages and
  off: memory and loading (VRAM, heap, frame budget, last door/item load),
  then the frame profile. The profile is kept per camera angle, from a second
  and a half after the camera comes up, measured only while the overlay is
  hidden (drawing it is itself costly - every letter is a sprite): the pace
  between updates, the slowest and the average update split into game logic
  (itself split into room scripts, camera check, enemies, player and scene
  preparation - `RE1DC_LOGIC` in `game_loop`, the last split again by
  `RE1DC_SCENE`), model transform, sort, draw, 2D and PowerVR present, and
  the model pass split by `RE1DC_DRAW` (vertices, triangles, walk, hand-off,
  masks). The memory page also reads back the shadow texture from video
  memory and counts the PowerVR's own error events, which a console raises
  and an emulator never does. On a console, play the slow spot with the overlay
  off, then open the profile page on the same camera. Faults, stalls and heap exhaustion stop on a
  screen that names the cause. A fault's screen also lists, on the right,
  the stack pointer and the code addresses found on the stack above it
  (the callers, newest first): when PC and PR are both garbage - a
  return address overwritten - look those up with
  `sh-elf-addr2line -f -C -e "RESIDENT EVIL 1.elf"`.
- **Scene skip** (`src/game/SceneSkip.cpp`, table `SceneSkipData.inc` made
  by `dreamcast/tools/dc/scene_skip_table.py` from emulator recordings).
  Start in a scene: a fixed black (`SKIP_BLACK_MS`), then either a stop at
  the scene's question or item screen, or a made-up door that rebuilds the
  room with the scene's flag changes. After the door the black holds until
  the room's script gives control back (`SKIP_LANDING`), then the enemies
  go back as the scene left them (`SkipEnemy`, `SKIP_ENEMY_KEEP`: no
  pointers, and only into a slot the room set up again), the killed-enemy
  flags are held back over the load so the bodies load, and the cinema bars
  and held camera are put as the scene left them. What a later visit does
  not load (Barry walking off) is gone after a skip, by decision. Traps:
  stopped mid-scene the player is in scripted state 8 (skip does what idle
  command 0x86 does); a script's room change leaves a garbage door record
  (the table tool makes one from the arrival); `g_enemy_count` reads 0 at
  landing; a slot `cmd_enemy_set` passed over keeps another room's
  leftovers; the scene's own end turns off `MSF_INTENSITY_RAMP` (bars),
  which is not in the save block. Also: a stop checks the people it hands
  the scripts to are the recorded ones (else it fades back into the scene);
  BuildEnemySnap's re-entry note is made the scene's end before the reload;
  objects a scene moves go where it leaves them, others the load moved go
  back where the player had them; the player is put back on the end spot;
  the scene's changes are made again once the room is up (arrival clears
  some, e.g. `SCENARIO_FLAG_MENU_FADE_LATCH`). The table tool checks story
  flags against the scene's own scripts (`SKIP_RDT`, `SKIP_ARRANGE_RDT`) and
  a second play-through (`SKIP_ENDS`).

## VTable calling conventions

When rewriting code that calls through raw vtable pointers (not C++ virtual
methods), check the calling convention used by the vtable's adapter layer:

- **CMarniDirect3D** vtables use `__cdecl` wrappers (`self` as first stack arg)
- **CMarniViewport2** vtables use `__stdcall` wrappers (callee cleans stack, `RET N`)
- **CMarniBits** vtables use `__cdecl` wrappers (`self` as first stack arg)

A mismatch (e.g. calling a `__stdcall` vtable entry with a `__cdecl` function
pointer type) causes Run-Time Check Failure #0 at runtime. See
`docs/CLASSES_AND_VTABLES.md` for the full convention table and adapter
signatures.

## Game design

- Stage directories and room RDT files are 1-indexed, but `g_stageId` is
  0-indexed. Most stage tests use the 0-index form — use the 0-index stage
  constants in `src/game/Types.h`. Some tests use the 1-index form to get the
  absolute index of mansion stages (see the same header).
- When commenting about a stage, use the 1-index number or its name; when
  documenting a memory index, use hex with the 0-index notation.
- **Task-based game logic**: gameplay is organized into tasks scheduled every
  frame (`docs/TASK_SCHEDULER.md`). The engine depends on this system, so adapt
  it exactly — including the naked-assembly stack switch on MSVC.


## Build

- **Windows**: `build.bat` (Release) / `build_debug.bat` (Debug), MSVC v145
  (VS 2026) locally; CI uses v143. `WholeProgramOptimization` **must stay
  disabled** in Release — `/GL` + `/LTCG` miscompiles the task scheduler's naked
  assembly and causes intermittent crashes at room load.
- **Linux**: see the Linux port section above.
