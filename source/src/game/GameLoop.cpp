// GameLoop.cpp - Main gameplay loop (game_loop at 0x00480b30)
// Decompiled from Ghidra with original addresses.
//
// This is the core gameplay loop that runs during active gameplay. It handles:
//   - Per-frame entity/camera/room updates
//   - Menu open/close state machine
//   - SCD script execution and room event processing
//   - Player death state machine with timed fade-out
//   - Countdown timer display (self-destruct sequences)
//   - Debug save menu access
//   - Attract demo transition
//
// Returns: 0 = game completed (chains to ending_state), 1 = died/quit (chains to title_state)
// Called by: game_start (0x00480710)
// ============================================================================
#include "../Globals.h"
#include "../marni/MarniInput.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include "../DebugPrint.h"
#include "../platform/platform.h"

// Opt-in companion to RoomEvents.cpp's CSV reference trace. Capturing the
// *computed joint matrices* preserves blends and look-at rotations that an
// animation-ID timeline alone cannot reproduce. No game path reads this file.
static void CaptureOpeningPoses(void)
{
    static bool checked = false;
    static FILE* poses = nullptr;
    if (!checked) {
        checked = true;
        const char* path = std::getenv("RE1_OPENING_POSES");
        if (path && *path) poses = std::fopen(path, "wb");
        else {
            char directory[512];
            if (plat_exe_dir(directory, sizeof(directory))) {
                char marker[576], output[576];
                snprintf(marker, sizeof(marker),
                              "%s/opening_trace.request", directory);
                snprintf(output, sizeof(output),
                              "%s/opening_poses.bin", directory);
                FILE* request = std::fopen(marker, "rb");
                if (request) {
                    std::fclose(request);
                    poses = std::fopen(output, "wb");
                }
            }
        }
        if (poses) {
            const unsigned char header[8] = {'R','E','P','S',1,0,0,0};
            std::fwrite(header, 1, sizeof(header), poses);
        }
    }
    if (!poses || g_stageId != STAGE_MANSION_1F ||
        g_roomId != ROOM_MAIN_HALL) return;
    const unsigned int frame = (unsigned int)DAT_004d2294;
    const unsigned char camera = g_roomCameraId;
    const unsigned char player = g_playerEntity.id;
    const unsigned char sprite_count = g_RdtPointer
        ? g_RdtPointer->sprites_count : 0;
    const unsigned char visible =
        1 |
        ((g_EnemiesList[0].status_flags & 1) ? 2 : 0) |
        ((g_EnemiesList[1].status_flags & 1) ? 4 : 0);
    std::fwrite(&frame, sizeof(frame), 1, poses);
    std::fwrite(&camera, 1, 1, poses);
    std::fwrite(&player, 1, 1, poses);
    std::fwrite(&sprite_count, 1, 1, poses);
    std::fwrite(&visible, 1, 1, poses);
    for (unsigned int i = 0; i < sprite_count; ++i) {
        const unsigned char active = g_RoomSprEntries[i].active;
        std::fwrite(&active, 1, 1, poses);
    }
    Entity* actors[3] = {(Entity*)&g_playerEntity,
                         &g_EnemiesList[0], &g_EnemiesList[1]};
    for (Entity* actor : actors) {
        const unsigned char count = actor->jointsStructs &&
            actor->jointCount <= 32 ? actor->jointCount : 0;
        std::fwrite(&count, 1, 1, poses);
        for (unsigned int joint = 0; joint < count; ++joint) {
            std::fwrite(&actor->jointsStructs[joint].world,
                        sizeof(MATRIX), 1, poses);
        }
    }
    std::fflush(poses);
}

// Forward declarations for functions only used within game_loop
extern void FUN_00473f10(int* baseAddr, unsigned int bitIndex);
extern void run_command_functions(unsigned char* scd_opcodes);
extern void room_events_check(void);
extern void TraceOpeningEventState(void);
extern void room_state_reset(void);
#ifdef RE1DC_DIRECT_OPENING_TEST
volatile unsigned short g_sceneTestStart = 0;
volatile unsigned char g_sceneTestCut = 0;      // the harness: show camera N - 1 (Re1DcTestCut, CmdFunctions.cpp)
extern void Re1DcTestCut(int cam);
extern void ScdEventEntry_Create(unsigned int slot, int scriptIndex);
#endif
extern void BuildSndFadeTbl(char distSteps, int fadeType);   // SoundSystem.cpp (0x0047ff90)

// Debug: load-screen request state machine (0 = idle, 1 = fade out,
// 2 = restore + restart). Port-added; armed by the F1 debug menu's QUICK
// ACCESS load list with g_debugLoadSlot set (debug features enabled only).
// Restores the picked slot's bio card (DebugQuick_LoadSlot) and takes the
// title-load route into game_start: with g_main_state_flags bit 0x10000000
// set, InitializeGame takes its continue branch and rebuilds the saved stage
// (TitleScreen.cpp cases 2/3, GameStart.cpp InitializeGame).
static int g_debugLoadScreenState = 0;

// ============================================================================
// game_loop (0x00480b30)
// Main gameplay loop: entities, cameras, rooms, menus, combat.
// Returns: 0 = game completed -> ending, 1 = died/quit -> title
// ============================================================================
int game_loop(void)
{
    // 0x00480b30-0x00480b51: Wait for any pending menu/message to close
    while ((g_menu_choice_id & 0x80) != 0) {
        Task_sleep(1);
    }

    // 0x00480b53: Mark gameplay active
    g_main_state_flags |= MSF_GAMEPLAY_ACTIVE;

    // 0x00480b66: Initialize message backup and saved light state
    g_short_message_flags = 0xFFFF;
    g_int_008f8898 = -1;

    // 0x00480b70: Seed RNG for attract mode demo playback
    if ((g_main_state_flags2 & MSF2_ATTRACT_DEMO) != 0) {
        srand(0);
    }

    // 0x00480b83: Initialize screen transition mask
    StMask(0, 6);

    // ========================================================================
    // Outer loop: runs each time we re-enter gameplay from a menu
    // ========================================================================
    do {
        // 0x00480b8f-0x00480bd4: Set up fade-in for room
        g_fade_type_id = 2;
        g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_REBUILD;

        int hasFlag = Flg_ck((int)g_ScenarioFlags, SCENARIO_FLAG_MENU_FADE_LATCH);
        g_fading_counter = 0xFF5D;
        if (hasFlag == 0) {
            g_fading_counter = 0xE800;
        }

        fade_update();

        g_SpecialRoomLightState = (short)g_int_008f8898;
        Task_sleep(1);

        // 0x00480bf2-0x00480c2e: Set message flags and reset input/menu state
        g_message_flags = 0xFD3F;
        if ((g_main_state_flags & MSF_GAMEPLAY_ACTIVE) == 0) {
            g_message_flags = 1;
        }

        g_PlayerDpadPressed = 0;
        g_PlayerReloadPressed = 0;   // port addition, see Globals.h
        g_openMenuFlag = 2;
        g_main_state_flags &= ~(MSF_GAMEPLAY_ACTIVE | MSF_UNUSED_27);
        g_PlayerDpadHeld = 0;

        // ====================================================================
        // Inner frame loop: runs once per game frame during gameplay
        // ====================================================================
LAB_00480c33:
        do {
#ifdef RE1DC_DIRECT_OPENING_TEST
            // Port addition: the VMU's screen shows the heartbeat while this
            // loop runs (dreamcast/port/vmu_screen_kos.cpp).
            ++g_Re1DcPlayFrames;
#endif
            // 0x00480c33-0x00480c4a: Per-frame random seed and reset
            g_RandSeed = (short)rand();
            // Per-frame item-use flag bank: room logic re-arms it this frame
            g_itemUseFlags[0] = 0;
            g_itemUseFlags[1] = 0;
            g_PlayerHealthCopy = g_playerEntity.health;

            // 0x00480c56-0x00480c65: Check interactive object states
            check_desk_state();
            check_itembox_state();
            check_typewriter_state();
            check_event_item_usage();

            // Debug: quick access load. Fade-out gate; restores the slot
            // picked in the debug menu's load list. The arming flag is only
            // ever set while debug features are enabled.
            // DebugQuick_LoadSlot only RETURNS on success (an invalid slot is
            // rejected by the menu), and Task_chain(game_start) below replaces
            // this task, so state 2 never falls through.
            if (g_debugOpenLoadScreenFlag != 0) {
                g_debugOpenLoadScreenFlag = 0;
                if ((g_openMenuFlag == 0) && (g_loadSaveStateFlag == 0) &&
                    ((g_main_state_flags & MSF_MENU_ACTIVE) == 0)) {
                    g_debugLoadScreenState = 1;
                }
            }
            // Port addition: the debug menu's results preview (Quick Access ->
            // Results) goes straight to the ending task with a forced rank.
            if (g_debugOpenResultsFlag != 0) {
                g_debugOpenResultsFlag = 0;
                if ((g_openMenuFlag == 0) && (g_loadSaveStateFlag == 0) &&
                    ((g_main_state_flags & MSF_MENU_ACTIVE) == 0)) {
                    extern void ending_state(void);
                    g_main_state_flags = 0;
                    g_main_state_flags2 = g_main_state_flags2 & MSF2_RESET_KEEP_MASK;
                    g_gameTimerSnapshot = Game_timer;
                    Task_chain((void*)ending_state);
                } else {
                    g_debugResultsGrade = 0;
                }
            }
            switch (g_debugLoadScreenState) {
            case 1: // fade out to black
                g_fade_type_id = 2;
                g_fading_counter = 0x1000;
                fade_update();
                g_debugLoadScreenState = 2;
                break;
            case 2: // black reached: restore the slot, restart gameplay
                if ((short)g_fading_state < 0) {
                    // Title load flow (TitleScreen.cpp cases 2/3): the restored
                    // card carries 0x10000000 in g_main_state_flags, so
                    // InitializeGame's continue branch rebuilds the saved stage
                    DebugQuick_LoadSlot(g_debugLoadSlot);
                    g_loadSaveStateFlag = 0;
                    Game_timer = g_gameTimerSnapshot;
                    g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_STANDALONE;
                    g_debugLoadScreenState = 0;     // not reached: Task_chain swaps the task
                    Task_chain((void*)game_start);
                }
                break;
            }

            // 0x00480c6a-0x00480ca0: Countdown timer management (self-destruct)
            if ((DAT_004d2294 > 29) || (g_CountdownTimer == 0x7FFF)) {
                DAT_004d2294 = 0;
                if (g_CountdownTimer < 0x7FFE) {
                    if ((g_main_state_flags & MSF_PLAYER_DEAD) == 0) {
                        g_CountdownTimer = g_CountdownTimer + 1;
                    }
                } else {
                    g_CountdownTimer = 0;
                }
            }

            // 0x00480ca7: Check if countdown timer active (self-destruct sequence)
            if ((g_main_state_flags2 & MSF2_COUNTDOWN_ACTIVE) == 0) {
                // ----- Normal gameplay path -----
LAB_00480d7c:
                // 0x00480d7c-0x00480d85: Increment frame counter (unless dead)
                if ((g_main_state_flags & MSF_PLAYER_DEAD) == 0
#ifdef RE1DC_DIRECT_OPENING_TEST
                    && g_gamePaused == 0
#endif
                    ) {
                    DAT_004d2294 = DAT_004d2294 + 1;
                }

                // 0x00480d85-0x00480d9d: Execute SCD room scripts, then step the
                // event VM and clear the per-frame room state. The original
                // calls these three back to back (0x00473f60, 0x0041d6a0,
                // 0x00475700); room_events_check and room_state_reset used to be
                // commented out here, which meant no room event script ever
                // advanced during gameplay.
                //
                // Debug menu open: skip them along with the rest of the pause
                // (update_entities / scene render below). The scripts test the
                // same flag banks the flag editor writes - letting them run
                // fires the script's event branch (fade-out, cutscene) the
                // moment a bit is toggled, blacking the background.
                // g_debugMenuOpen stays 0 while debug features are disabled.
                RE1DC_LOGIC(-1);
                if (g_debugMenuOpen == 0
#ifdef RE1DC_DIRECT_OPENING_TEST
                    && g_gamePaused == 0            // port addition: the pause screen holds the game
#endif
                    ) {
#ifdef RE1DC_DIRECT_OPENING_TEST
                    // Port addition: a Master of Knifing stage runs none of
                    // its host room's scripts - their events would drive the
                    // knife fight's entities as the room's own (KnifeMode.cpp).
                    // Port addition: the scene recorder starts a script the way a
                    // room action does (create_room_event): high byte slot + 1.
                    if (g_sceneTestStart != 0) {
                        ScdEventEntry_Create((g_sceneTestStart >> 8) - 1, g_sceneTestStart & 0xff);
                        g_sceneTestStart = 0;
                    }
                    if (g_sceneTestCut != 0) {
                        Re1DcTestCut(g_sceneTestCut - 1);
                        g_sceneTestCut = 0;
                    }
                    if (g_knifeMode == 0) {
                        Rebirth_EventDoneIn();          // the DS's pose-done flags stay on (RebirthScene.cpp)
                        run_command_functions((unsigned char*)g_RoomScdOpcodes);
                        extern void Rebirth_PuzzleRoomUpdate(void);
                        Rebirth_PuzzleRoomUpdate();     // the puzzles' per-update lines (RebirthPuzzle.cpp)
                        extern void Rebirth_GasUpdate(void);
                        Rebirth_GasUpdate();            // the DS's gas in room 411 (RebirthPlayer.cpp)
                        room_events_check();
                        Rebirth_EventDoneOut();
                    }
#else
                    run_command_functions((unsigned char*)g_RoomScdOpcodes);
                    room_events_check();
#endif
                    room_state_reset();
#ifdef RE1DC_DIRECT_OPENING_TEST
                    // Port addition: the Battle Game's clock and rooms.
                    Battle_Update();
                    Extreme_Update();
#endif

                    // 0x00480d98: Check interactive screen display
                    check_and_display_interactive_screen();
#ifdef RE1DC_DIRECT_OPENING_TEST
                    Rebirth_PuzzleFrame();          // port addition: REBIRTH MODE's puzzles (RebirthPuzzle.cpp)
#endif
                }
                RE1DC_LOGIC(0);

                // 0x00480d9d-0x00480dcd: Handle game reset request (F9 key)
                if (g_resetGameFlag != 0) {
                    g_resetGameFlag = 0;
                    StMask(0, 3);
                    g_main_state_flags2 &= MSF2_RESET_KEEP_MASK;
                    g_main_state_flags = (g_main_state_flags & ~(MSF_SCREEN_MODE_MASK | MSF_CONTINUE_GAME)) | MSF_SCREEN_STANDALONE;
#ifdef RE1DC_DIRECT_OPENING_TEST
                    PauseMenu_Reset();              // port addition: EXIT GAME from the pause
#endif
                    Task_chain((void*)title_state);
                }

                // 0x00480dcd-0x00480de8: Camera zone switching
#ifdef RE1DC_DIRECT_OPENING_TEST
                // Port addition: a Master of Knifing stage keeps its own
                // camera (KnifeMode.cpp), whatever the host room's zones say.
                if (g_knifeMode != 0) {
                    g_main_state_flags &= ~MSF_CAMERA_REDRAW;
                } else
#endif
                if ((g_main_state_flags & MSF_CAMERA_REDRAW) == 0) {
                    check_camera_switch(0);
                } else {
                    g_main_state_flags &= ~MSF_CAMERA_REDRAW;
                    display_room_camera_bg();
                }
#ifdef RE1DC_DIRECT_OPENING_TEST
                // Port addition: the view up out of room 309's pit (PitView.cpp).
                if (g_debugMenuOpen == 0 && g_gamePaused == 0) PitView_Update();
#endif
                RE1DC_LOGIC(1);

                // 0x00480de8-0x00480e89: Menu button detection
                WORD savedMsgFlags = g_message_flags;

                // Debug: opens the item box (the F1 debug menu's quick access
                // ITEMBOX entry arms g_debugOpenItemboxFlag). Sets menu mode 2
                // (0x1000, consumed by main_menu's mode scan) and requests the
                // menu through the same g_openMenuFlag path as the START button.
                // The mode bits are cleared when the menu closes
                // (menu_restore_game_state: g_main_state_flags &= 0xFFFF00FF).
                // Only armed while debug features are enabled.
                if (g_debugOpenItemboxFlag != 0) {
                    g_debugOpenItemboxFlag = 0;
                    if ((g_openMenuFlag == 0) && (g_loadSaveStateFlag == 0) &&
                        ((g_main_state_flags & MSF_MENU_ACTIVE) == 0)) {
                        g_main_state_flags |= MSF_MENU_MODE_ITEMBOX;
                        g_openMenuFlag = 1;
                        g_message_flags &= 0xFF7A;
                        g_short_message_flags = savedMsgFlags;
                    }
                }

                // Debug: F6 toggles the in-game texture viewer overlay. The
                // overlay draws through the pending-sprite queue each frame
                // (FrameRateGovernor flushes it with the rest of the frame)
                // and freezes the player by blanking the pad state.
                if (g_debugTextureViewerFlag != 0) {
                    g_debugTextureViewerFlag = 0;
                    g_debugTextureViewerOpen = 1;
                }
                if (g_debugTextureViewerOpen) {
                    if (texture_viewer_overlay() == 0) {
                        g_debugTextureViewerOpen = 0;
                    }
                }

                // Debug: F1 opens the interactive debug menu overlay. While it
                // reports open, gameplay is paused underneath: skip
                // update_entities below, and the pad is blanked for this
                // frame by PlayerPad_Update (InputSystem.cpp), which keeps
                // the raw/edge history continuous so closing the menu does
                // not re-fire held keys as fresh presses. Confirming "ROOM
                // CHANGE" closes it and hands a synthetic door record to
                // game_loop's menu path (DebugMenu.cpp).
                if (debug_menu_overlay() != 0) {
                    g_debugMenuOpen = 1;
                } else {
                    g_debugMenuOpen = 0;
                }
#ifdef RE1DC_DIRECT_OPENING_TEST
                // Port addition: Start pauses (PauseMenu.cpp), and in a scene
                // it skips (SceneSkip.cpp).
                PauseMenu_Frame();
                SceneSkip_Frame();
#endif
#ifdef RE1DC_DIRECT_OPENING_TEST
                // Port addition: under control types A and B the left trigger
                // opens the map. It asks for the menu exactly as the status
                // button does below; g_openMapDirect then has main_menu go
                // straight to the map of where the player is. Never during an
                // attract demo.
                // The trigger has to be held on its own for a few updates:
                // both triggers together begin the debug menu's combination,
                // and a player rarely lands them on the same update.
                bool mapPressed = false;
                {
                    static int s_mapHeldFor = 0;
                    const DWORD pad = g_pMasterInputState.joysticks[0].currPress;
                    if ((pad & PAD_HW_LTRIG) == 0) {
                        s_mapHeldFor = 0;
                    } else if ((pad & PAD_HW_RTRIG) != 0) {
                        s_mapHeldFor = -1;              // not a map press until let go
                    } else if (s_mapHeldFor >= 0) {
                        if (++s_mapHeldFor == 4) {
                            // Not in REBIRTH MODE: L is the quick knife there
                            // (the owner, 2026-11-06).
                            mapPressed = g_optControlType < 2 &&
                                         (g_main_state_flags2 & MSF2_ATTRACT_DEMO) == 0 &&
                                         !Rebirth_Active();
                        }
                    }
                }
#endif
                if (((g_playerEntity.isBeingAttackedFlag == 0) &&
#ifdef RE1DC_DIRECT_OPENING_TEST
                     g_gamePaused == 0 &&
#endif
                     ((g_message_flags & 0x100) != 0) &&
                     ((g_message_flags & 0x40) != 0) &&
                     ((g_main_state_flags & MSF_MENU_ACTIVE) == 0)))
                {
                    // Check START+bit8 combo (Option Mode)
                    if ((((g_button_pressed_id >> 8) & 0xFF) & 9) == 9 &&
                        ((g_main_state_flags & MSF_MENU_PENDING) == 0))
                    {
                        // Enable Option Mode menu
                        g_main_state_flags |= MSF_OPTIONS_REQUEST;
                    }
#ifdef RE1DC_DIRECT_OPENING_TEST
                    else if (mapPressed && ((g_main_state_flags & MSF_MENU_PENDING) == 0))
                    {
                        g_openMapDirect = 1;
                    }
#endif
                    else if (((g_PlayerPadHeld >> 8) & 8) == 0 &&
                             ((g_main_state_flags & MSF_MENU_PENDING) == 0))
                    {
                        goto LAB_00480e89;
                    }

                    // Menu requested
                    g_openMenuFlag = 1;
                    g_message_flags &= 0xFF7A;
                    g_short_message_flags = savedMsgFlags;
                }

LAB_00480e89:
                // 0x00480e89-0x00480ebd: Update entities and player
                // Debug menu open: pause entity/enemy updates while it is up.
                // g_debugMenuOpen stays 0 while debug features are disabled.
                RE1DC_LOGIC(5);
#ifdef RE1DC_DIRECT_OPENING_TEST
                // Port addition: the zombie technician waits while the slide
                // projector runs in her room (the visual data room has no
                // enemy in the original, so nothing else is held). She would
                // otherwise bite the player, who cannot move during the slides.
                // She also waits through the room's scripted scene
                // (Re1DcTechnicianHeld).
                if (g_debugMenuOpen == 0 && g_gamePaused == 0 && !Re1DcSlidesShowing() && !Re1DcTechnicianHeld()) {
                    // Master of Knifing drives its enemies and arm itself (KnifeMode.cpp).
                    if (g_knifeMode != 0) Knife_Update();
                    else update_entities();
                }
#else
                if (g_debugMenuOpen == 0) {
                    update_entities();
                }
#endif
                RE1DC_LOGIC(2);

                if (((g_playerEntity.zoneFlags & 0x20) != 0) ||
                    ((g_message_flags & 0x100) == 0))
                {
                    g_PlayerDpadHeld &= 0xC000;
                    g_PlayerDpadPressed &= 0xC000;
                }

                // 0x00480ebd-0x00480ecf: Player animation and position update
#ifdef RE1DC_DIRECT_OPENING_TEST
                if (g_gamePaused == 0) {            // port addition: paused, the player holds still
#endif
                update_player_anim();
                g_main_state_flags2 &= ~MSF2_EFFECT_ZONE;
                update_player_position(&g_playerEntity, 1);
#ifdef RE1DC_DIRECT_OPENING_TEST
                }
#endif
                RE1DC_LOGIC(3);

                // 0x00480ecf-0x00480f70: Screen effects, room objects, entity
                // and player rendering, 2D effects and room sprites.
                // Debug menu open: skip the whole scene render so the pending
                // queue only holds the menu box + text (drawn over the last
                // presented frame) and nothing draws on top of the menu.
                // g_debugMenuOpen stays 0 while debug features are disabled.
                if (g_debugMenuOpen == 0
#ifdef RE1DC_DIRECT_OPENING_TEST
                    && g_pauseHidesScene == 0       // port addition: the pause screen's Game Config is up
#endif
                    ) {
                    RE1DC_SCENE(-1);
                    DrawFadeSpr();
                    RE1DC_SCENE(0);
                    update_room_objects();
                    RE1DC_SCENE(1);

                    // 0x00480ed4: Draw the room's own 3D objects (omodels + item models)
                    if (g_dwRoomObjectRenderEnabled != 0
#ifdef RE1DC_DIRECT_OPENING_TEST
                        && !Battle_HidesRoomObjects()
#endif
                        ) {
                        render_room_objects();
                    }
                    RE1DC_SCENE(2);

                    // 0x00480ee5-0x00480f52: Entity rendering loop (enemies).
                    // EntityComputeJointWorldMatrices, EntityApplyLookAtRotation and
                    // render_entity all operate on the GLOBAL ENTITY pointer,
                    // so the loop has to advance that global — walking a local copy
                    // leaves every helper transforming whichever entity was set last.
                    ENTITY = g_EnemiesList;
                    int entCount = g_enemy_count;
                    while (entCount != 0) {
                        if ((ENTITY->status_flags & 0x01) != 0) {
                            entCount = entCount - 1;
                            EntityComputeJointWorldMatrices(*(unsigned short*)&ENTITY->pad_ca);
                            EntityApplyLookAtRotation();
                            RE1DC_SCENE(3);
#ifdef RE1DC_DIRECT_OPENING_TEST
                            // Port addition: the zombie technician is not seen
                            // while the slides show (her room has no other enemy).
                            // REBIRTH MODE: the DS Yawn's chain entries keep the head's other bits
                            // in their behaviour byte (0x03, 0x83 - RebirthYawn.inc); bit 0 alone
                            // marks one (render_entity skips only exactly 1). Drawn, each drew the
                            // whole Yawn again: sixteen a frame, 55 ms an update.
                            const bool rbYawnChain = (ENTITY->id == 0x0D || ENTITY->id == 0x12) &&
                                                     (ENTITY->behavior_flags & 1) != 0 && Rebirth_Active();
                            if (g_dwEntityRenderEnabled != 0 && !Re1DcSlidesShowing() && !Knife_EntityHidden(ENTITY) && !rbYawnChain) {
                                render_entity(ENTITY);
                                Knife_EntityLightingEnd();
                            }
#else
                            if (g_dwEntityRenderEnabled != 0) {
                                render_entity(ENTITY);
                            }
#endif
                            RE1DC_SCENE(4);
                        }
                        ENTITY++;
#ifdef RE1DC_DIRECT_OPENING_TEST
                        // Port guard: g_enemy_count also counts slots a scene has
                        // emptied, so this walk would go on past the player into
                        // whatever follows it and draw that as an enemy.
                        if (ENTITY >= g_EnemiesList + 30) break;
#endif
                    }

                    // 0x00480f54-0x00480f89: Player entity rendering
                    ENTITY = (Entity*)&g_playerEntity;
                    EntityComputeJointWorldMatrices(g_playerEntity.unk_ca);
                    EntityApplyLookAtRotation();
                    RE1DC_SCENE(5);
#ifdef RE1DC_DIRECT_OPENING_TEST
                    // Master of Knifing has no player on screen but the arm.
                    if (g_dwEntityRenderEnabled != 0 && g_knifeMode == 0) {
#else
                    if (g_dwEntityRenderEnabled != 0) {
#endif
                        render_entity((Entity*)&g_playerEntity);
                    }
                    RE1DC_SCENE(6);

                    // 0x00480f6e-0x00480f70: 2D effects and room sprites
                    update_2d_effects();
                    DrawRoomSpr();
#ifdef RE1DC_DIRECT_OPENING_TEST
                    PitView_Draw();                 // port addition: the pit's walls and rope over the player
                    Knife_Draw();                   // port addition: Master of Knifing's cut-outs
#endif
                    RE1DC_SCENE(7);
                    CaptureOpeningPoses();
                    // Record the state alongside the rendered joint poses.
                    // room_events_check also runs during room setup and may
                    // return early; recording there made both streams drift.
                    TraceOpeningEventState();
                }
                RE1DC_LOGIC(4);

                // 0x00480f70-0x00480f90: Debug save menu
                if (g_displayDebugSaveMenu == 0) {
                    g_debugSaveMenuFlag = 1;
                } else {
                    g_displayDebugSaveMenu = 0;
                    if (g_debugSaveMenuFlag != 0) {
                        g_debugSaveMenuFlag = 0;
                        DebugSaveMenu();
                    }
                }

                // 0x00480f90-0x00480fae: Check player death
                if (((g_main_state_flags2 & MSF2_ATTRACT_DEMO) == 0) &&
                    (g_playerEntity.health < 0))
                {
                    g_main_state_flags |= MSF_PLAYER_DEAD;
                }
            }
            else {
                // ----- Countdown timer active (self-destruct sequence) -----
                if (g_CountdownTimer != 180) {
                    // 0x00480cb4-0x00480d7c: Display countdown timer
                    sprintf(PRINT_TEXT_BUFFER, "%2d:%02d:%d%d",
                            2 - g_CountdownTimer / 60,
                            59 - (unsigned int)g_CountdownTimer % 60,
                            DAT_004d2294 / -3 + 9,
                            (DAT_004d2294 + 1) % 10);
                    PrintText8x14(0x84, 0x20, (0x77 < g_CountdownTimer) + 1, 0);
                    goto LAB_00480d7c;
                }
                // 0x00480cbd-0x00480cee: Timer expired - trigger explosion FMV
                g_fmvDataPointer = g_loadDataDestPointer;
                g_playerEntity.flags = 0;
                g_main_state_flags |= (MSF_PLAYER_DEAD | MSF_FMV_REQUEST);
                g_main_state_flags2 &= ~MSF2_COUNTDOWN_ACTIVE;
                g_selectedFmvId = 2;
            }

            // ====================================================================
            // Death state machine (0x00480ff4)
            // ====================================================================
            if ((g_main_state_flags & MSF_PLAYER_DEAD) != 0) {
                switch (DAT_00be9614) {
                case 0:
                    // 0x00480ff4-0x004810c5: Death trigger - check room-specific behavior
                    if (((g_main_state_flags2 & (MSF2_DEATH_VARIANT | MSF2_ATTRACT_DEMO)) == 0) &&
                        (g_CountdownTimer != 180))
                    {
                        if ((g_stageId == STAGE_MANSION_2F) && (g_roomId == ROOM_ATTIC)) {
                            // Yawn 1 death: immediate death fade
                            TimeoutDeathFadeOut();
                            DAT_00be9614 = 3;
                        }
                        else if ((g_stageId == STAGE_MANSION_RETURN_2F) && (g_roomId == ROOM_LESSON_ROOM)) {
                            // Yawn 2 death: immediate death fade
                            TimeoutDeathFadeOut();
                            DAT_00be9614 = 3;
                        }
                        else if ((g_stageId == STAGE_GUARDHOUSE) && (g_roomId == ROOM_WATER_TANK)) {
                            // Neptune death: immediate death fade
                            TimeoutDeathFadeOut();
                            DAT_00be9614 = 3;
                        }
                        else {
                            // Other rooms: 90-frame delay before death
                            DAT_004d2288 = 0x5A;
#ifdef RE1DC_DIRECT_OPENING_TEST
                            // Port change: the Saturn's longer look at the
                            // kill - 128 updates before the fade (its timer
                            // at 0x0602D9C8) - with its quicker brighten
                            // (TimeoutDeathFadeOut). The PlayStation fades
                            // at once, the PC after 90.
                            DAT_004d2288 = 0x80;
#endif
                            DAT_00be9614 = 1;
                            goto switchD_00480ff4_caseD_1;
                        }
                    }
                    else {
                        // Countdown expired or attract mode: immediate death fade
                        TimeoutDeathFadeOut();
                        DAT_00be9614 = 3;
                    }
                    break;

                case 1:
switchD_00480ff4_caseD_1:
                    // 0x004810c5-0x004810e5: Death delay countdown
                    if (DAT_004d2288 == 0) {
                        DAT_00be9614 = 2;
                        goto switchD_00480ff4_caseD_2;
                    }
                    DAT_004d2288 = DAT_004d2288 - 1;
                    break;

                case 2:
switchD_00480ff4_caseD_2:
                    // 0x004810e5-0x004810f4: Delay expired - start fade out
                    TimeoutDeathFadeOut();
                    DAT_00be9614 = 3;
                    // fall through

                case 3:
                    // 0x004810f4-0x00481118: Wait for fade to complete, then die
                    if ((short)g_fading_state < 0) {
                        die_state();
                        return (g_main_state_flags2 & MSF2_DEATH_VARIANT) == 0;
                    }
                    break;
                }
            }

            // 0x00481118-0x0048112e: Frame timing and attract demo check
            Task_sleep(1);
#ifdef RE1DC_DIRECT_OPENING_TEST
            if (g_gamePaused == 0)                  // port addition: the play time stops while paused
#endif
            Game_timer = Game_timer + 1;
            StartAttractDemo();

            // 0x00481133-0x00481176: Menu flag state machine
            if (g_openMenuFlag != 1) {
                if (g_openMenuFlag == 2) {
                    // State 2 -> 3: menu initialization complete
                    g_openMenuFlag = 3;
                    g_message_flags = 0;
                }
                else if ((g_openMenuFlag == 3) && ((short)g_fading_state < 1)) {
                    // State 3 -> 0: menu closing, restore flags
                    g_message_flags = g_short_message_flags | 0x200;
                    g_openMenuFlag = 0;
                    FUN_00473f10((int*)g_ScenarioFlags, SCENARIO_FLAG_MENU_FADE_LATCH);
                }
                goto LAB_00480c33;
            }

            // g_openMenuFlag == 1: menu requested, check message state
        } while ((g_menu_choice_id & 0x80) != 0);

        // ====================================================================
        // Menu is now open (0x00481176-0x0048123d)
        // ====================================================================

        // 0x00481176-0x004811a5: Save light state and start menu fade
        if ((g_main_state_flags & MSF_GAMEPLAY_ACTIVE) == 0) {
            g_int_008f8898 = (int)(short)g_SpecialRoomLightState;
            set_fading(2, 0xC00);
        } else {
#ifdef RE1DC_DIRECT_OPENING_TEST
            if (g_sceneSkipping == 0)               // port addition: it is black already
#endif
            set_fading(2, 0x600);
            g_int_008f8898 = -1;
        }

        // 0x004811a5-0x004811e3: Set up black overlay rect for menu background
        g_rect.textureId = 0;
        g_SpecialRoomLightState = 0xFFFF;
        g_rect.r = 0;
        g_rect.g = 0;
        g_rect.b = 0;
        g_rect.x = -0xA0;
        g_rect.y = -0x78;
        g_rect.w = 0x140;
        g_rect.h = 0xF0;

        // 0x004811e3-0x004811ee: Transition to menu rendering mode
        g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_STANDALONE;
        StMask(0, 1);

        // 0x004811ee-0x0048123d: Execute appropriate menu handler
        if ((g_main_state_flags & MSF_GAMEPLAY_ACTIVE) == 0) {
            // Normal gameplay: open in-game menu (status/inventory/map)
            check_menus_state();
        } else {
            // First load or room transition: restore room state
            room_transition_load();
            // Debug menu room change: place the player at the destination
            // room's first door once the room is loaded (DebugMenu.cpp). No-op
            // for normal door transitions (and always a no-op while debug
            // features are disabled: the arming flag is never set).
            DebugRoomChange_ApplyPendingPlacement();
            g_short_message_flags = 0xFFFF;
        }

    } while (true);
}

// ============================================================================
// check_menus_state (0x004815f0)
// Opens and processes the in-game menu system. Called from game_loop when the
// player requests a menu (START button). Dispatches to either the main menu
// (status/inventory/map) or the options menu (key bindings/display/sound)
// depending on whether the Option Mode flag (0x400000) was set.
//
// Flow:
//   1. Wait one frame for message system to settle
//   2. Set DAT_004d228c (menu processing flag)
//   3. If option mode flag set: clear it, set g_loadSaveStateFlag, run options_menu
//      Else: run main_menu
//   4. Set menu active flag (0x8000) in g_main_state_flags
//   5. Wait one frame, clear processing flag, cleanup
// ============================================================================
void check_menus_state(void)
{
    // 0x004815f0: Wait one frame
    Task_sleep(1);

    // 0x004815f7: Set menu processing flag
    DAT_004d228c = 1;

    // 0x00481604-0x00481626: Determine which menu to open
    if ((g_main_state_flags & MSF_OPTIONS_REQUEST) != 0) {
        // Option Mode requested (START+bit8 combo detected in game_loop)
        g_main_state_flags &= ~MSF_OPTIONS_REQUEST;
        g_loadSaveStateFlag = 1;
        // 0x00481621: PUSH 0x4761b0 (options_menu)
        Task_execute(1, (void*)options_menu);
    } else {
        // 0x00481628: PUSH 0x463710 (main_menu)
        Task_execute(1, (void*)main_menu);
    }

    // 0x00481637: Set menu active flag
    g_main_state_flags |= MSF_MENU_ACTIVE;

    // 0x00481641: Wait for menu task to complete
    Task_sleep(1);

    // 0x00481648: Clear menu processing flag
    DAT_004d228c = 0;

    // 0x00481655: Cleanup tail call to 0x00412380 - empty in the original,
    // call dropped
}

// UpdateDemoTimer (0x00429ce0) - increments demo idle timer and resets when threshold reached
void UpdateDemoTimer(void) {
  if ((g_main_state_flags2 & MSF2_ATTRACT_DEMO) != 0 &&
      (g_message_flags & 0x200) != 0 &&
      g_DemoTimerCur != 0) {
    g_DemoTimerCur++;
    if ((int)(g_DemoTimerMax - 1) <= (int)(unsigned short)g_DemoTimerCur) {
      g_DemoTimerCur = 0;
    }
  }
}

// ============================================================================
// StartAttractDemo (0x004818b0)
// Attract demo watchdog, called once per frame from game_loop. While the
// attract/demo flag (msf2 bit 28) is set it ends the demo roll when the
// playback timer runs out or the player presses a button, triggering the
// same death-fade path that returns to the title screen.
// ============================================================================
void StartAttractDemo(void)
{
    // 0x004818b0: only active during attract demo playback
    if ((g_main_state_flags2 & MSF2_ATTRACT_DEMO) == 0) {
        return;
    }

#ifdef RE1DC_DIRECT_OPENING_TEST
    // A demo whose player is killed can never end by itself. A demo does not
    // treat health below zero as death (game_loop), so its player fights on;
    // but a later attack on him plays the death and leaves him in player
    // state 4, which zeroes g_message_flags every frame. UpdateDemoTimer does
    // not count without bit 0x200 of it, and the test below waits on that
    // count for ever, the game still running. On this build that happens in
    // the third demo (pdemo2, Chris and the corridor zombies) at frame 706 of
    // its 868. Whether the PC game does the same there has not been checked.
    // Count the frames the timer misses and end the demo where its recording
    // ends.
    static int s_demoDeadFrames = 0;
    if (g_playerEntity.health < 0 && (g_message_flags & 0x200) == 0) {
        ++s_demoDeadFrames;
    } else {
        s_demoDeadFrames = 0;
    }
    const bool demoPlayerDied = s_demoDeadFrames > 0 &&
        (int)(unsigned short)g_DemoTimerCur + s_demoDeadFrames + 10 >
            (int)(unsigned short)g_DemoTimerMax;
#else
    const bool demoPlayerDied = false;
#endif

    // 0x004818b9-0x004818e0: keep playing while DemoTimerCur+10 <= Max and
    // no button is held (ReadPadBoth reads the live pad, not the scripted one)
    if (!demoPlayerDied &&
        (int)(unsigned short)g_DemoTimerCur + 10 <= (int)(unsigned short)g_DemoTimerMax &&
        (ReadPadBoth() & 0xFFFF) == 0) {
        return;
    }

    // 0x004818e2: don't restart the ending fade if one is already running
    if ((g_main_state_flags & MSF_PLAYER_DEAD) != 0) {
        return;
    }

    // 0x004818eb-0x0048191c: end the demo - reset the playback timer,
    // stop the sound fade, request the death fade back to the title and
    // restore the controller config saved by LoadAttractModePlayerData
    g_DemoTimerCur = 1;
    *(WORD*)&DAT_00ac98f8 = 0;              // 0x00ac98f8 (word write in original)
    BuildSndFadeTbl((char)0xFD, 0x2B);
    g_main_state_flags |= MSF_PLAYER_DEAD;
    g_message_flags &= 0xFE70;
    g_controllerConfig = (unsigned char)g_AttractMode_ControllerConfig;
}

