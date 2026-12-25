// main_loop.cpp - Main game loop
// Original function: main_loop at 0x00428eb0 (Ghidra)
// Adapted from Ghidra decompilation
#include "Globals.h"
#include "../system/AssetPath.h"
#ifdef RE1DC_DIRECT_OPENING_TEST
#include <stdint.h>
extern bool g_Re1DcShowDiagnostics;
extern uint32_t g_Re1DcTextureSnapshot[16];
extern uint32_t g_Re1DcFootprintSnapshot[5];
extern uint32_t g_Re1DcRoomsEntered;
extern uint32_t g_Re1DcCurrentRoomVisit;
extern uint32_t g_Re1DcLastUpdateMs;
extern uint32_t g_Re1DcLastItemLoad[6];
extern uint32_t g_Re1DcLastItemBuild[5];
extern uint32_t g_Re1DcLastDoorLoad[6];
extern volatile uint32_t g_Re1DcTextureFailCount;
extern volatile uint32_t g_Re1DcHeapTail;
extern volatile uint32_t g_Re1DcHeapFree;
extern volatile uint32_t g_Re1DcHeapLargest;
extern void Re1DcRenderBudgetStats(uint32_t out[6]);
extern uint32_t Re1DcTrimmedTextureBytes(void);
extern uint32_t Re1DcAudioStreamedBanks(void);
extern uint32_t g_Re1DcSlowFrame[9];
extern uint32_t g_Re1DcRoomPace[4];
extern uint32_t g_Re1DcMeanFrame[9];
extern uint32_t g_Re1DcSlowLogic[6];
extern uint32_t g_Re1DcMeanLogic[6];
extern int g_Re1DcDiagnosticsPage;
extern uint32_t g_Re1DcSlowScene[8];
extern uint32_t g_Re1DcMeanScene[8];
extern uint32_t g_Re1DcSlowDraw[5];
extern uint32_t g_Re1DcMeanDraw[5];
extern uint32_t g_Re1DcSlowCounters[RE1DC_COUNTER_COUNT];
extern uint32_t g_Re1DcMeanCounters[RE1DC_COUNTER_COUNT];
extern uint32_t Re1DcAudioStreamUnderrunFrames(void);
extern void Re1DcFileStats(uint32_t out[4]);
extern void EffectRenderStatsForDiagnostics(unsigned int out[7]);
extern void EffectSpawnStatsForDiagnostics(unsigned int out[5]);
extern void RoomMaskStatsForDiagnostics(unsigned int out[4]);
extern void TextureCLUTCacheStatsForDiagnostics(unsigned int out[2]);
extern unsigned int EffectPageUploadFailuresForDiagnostics(void);
extern void Re1DcLastPvrTimings(uint32_t*, uint32_t*, uint32_t*);
#endif
#ifdef RE1DC_VERBOSE_HUD
#include <stdint.h>
extern int TmdQueueCountForDiagnostics(void);
extern int TmdCollectedForDiagnostics(void);
extern int TmdLightPeakForDiagnostics(void);
extern void TmdPathForDiagnostics(int* out);
extern void TmdGeometryStatsForDiagnostics(int* out);
extern void TmdVertexProbeForDiagnostics(int* out);
extern void ModelSourceStatsForDiagnostics(int* out);
extern void ModelColorPathForDiagnostics(unsigned int* out);
extern void OpeningEmdLoadsForDiagnostics(unsigned int* out);
extern void TmdVisibilityStatsForDiagnostics(int* out);
extern void TmdColorStatsForDiagnostics(int* out);
extern unsigned int Re1DcLastModelQueued(void);
extern unsigned int Re1DcLastInvalidTextures(void);
extern void Re1DcLastFullScreen(unsigned int*, unsigned int*, unsigned int*);
extern void Re1DcLastModelDrawInfo(unsigned int*);
#endif

// 0x00470750 - declared in SpriteRenderer.h; the signature must match that
// definition exactly (see the stub-overload note on display_room_camera_bg).
extern void Display_SetParams(int param1, int param2);

// Sprite animation/screen tint state (original addresses 0x00be41d0-0x00be41d4)
// These are global in the original binary; game_start resets g_spriteAnimIntensity
// to prevent stale white-flash overlays from the character-select fade transition.
int g_spriteAnimActive;             // 0x00be41d0
int g_spriteAnimR;                  // 0x00be41d1
int g_spriteAnimG;                  // 0x00be41d2
int g_spriteAnimB;                  // 0x00be41d3
short g_spriteAnimIntensity;        // 0x00be41d4

// g_pressF9Flag is defined in Globals.cpp and declared in Globals.h; the old
// file-local `static` here shadowed it, so window_proc's clear had no effect
// on this file (GCC rejects the shadowing outright).
static int g_fading_007d9048;       // 0x007d9048
static int g_fading_007d904c;       // 0x007d904c
int g_MaxHealthDisplayFlag;  // 0x00d227c0 (also written by the effect system)
RectDrawDesc g_FadingRect = { 0x60000000, -160, -120, 320, 240, 0, 0, 0 };  // 0x004ba720
static RectDrawDesc g_LetterboxBarTop    = { 0x60000000, -164, -130, 328,  38, 0, 0, 0 };  // 0x004ba730
static RectDrawDesc g_LetterboxBarBottom = { 0x60000000, -164,   92, 328,  38, 0, 0, 0 };  // 0x004ba740

// ============================================================================
// main_loop - Main game update/rendering (0x00428eb0)
// Called once per frame by the outer Win32 message loop. No internal loop.
// ============================================================================
int main_loop(void)
{
    SetFrameRateMode(g_bGameActive != 0);

    // 0x00428ed1: Initialize game on first run
    if ((char)init_game_flag == 0) {
        init_and_start_game();
        init_game_flag = 1;
    }

    // 0x00428ee0: Frame startup - input update
    InputUpdate();
    PlayerPad_Update();

    // 0x00428eff: Check for special key combination (F9/F10/F11 scan codes)
    // Only fires when no message is currently displayed (bit 0x80 of g_menu_choice_id = message active)
    if ((g_padEdgeDetectedWord != 0) && (((g_lastScanCodeOrMsgID == 0x5b || (g_lastScanCodeOrMsgID == 0x5c)) || (g_lastScanCodeOrMsgID == 0x5d)))) {
        DAT_00d91bc8 = 1;
        g_menu_choice_id = 0;
    }

    if ((g_main_state_flags2 & MSF2_ATTRACT_DEMO) == 0) {
        if (g_isSideWinderConnected) {
            g_PlayerPadHeld |= 0x800;
            g_button_pressed_id |= 0x800;
            g_isSideWinderConnected = FALSE;
        }
        if (g_isPaused) {
            WORD savedButtons = (WORD)g_button_pressed_id;
            g_button_pressed_id |= 0x900;
            g_isPaused = FALSE;
            g_PlayerPadHeld = savedButtons | 0x900;
        }
    } else {
        g_isSideWinderConnected = FALSE;
        g_isPaused = FALSE;
    }

    // Declared before the _post goto so the jump cannot cross their
    // initialisations (GCC rejects that; MSVC allowed it). Assigned at their
    // use sites below.
    bool shakeActive;
    BYTE intensity;

    if ((g_main_state_flags & MSF_FMV_REQUEST) != 0) {
        g_window_rect.h = 240;
        g_main_state_flags &= ~MSF_FMV_REQUEST;
        g_window_rect.w = 320;
        g_CurrentFMVID = (int)g_selectedFmvId;
        g_bMCINotifyEnabled = TRUE;
        g_window_rect.textureId = 0;
        g_window_rect.r = 0;
        g_FmvCharacterId = (int)g_SelectedCharactedId;
        g_window_rect.g = 0;
        g_window_rect.b = 0;
        g_window_rect.x = -g_ScreenOffsetX;
        g_window_rect.y = -g_ScreenOffsetY;
        draw_rect(&g_window_rect, 0, 0);
        g_bMCINotifyFlag = TRUE;
        StMask(1, 0);
        goto _post;
    }

    if ((g_AttractModeIdleTimer == 0) && ((g_main_state_flags & MSF_VOICE_PLAYING) == 0) &&
        (g_displayReturnToTitleScreen_Flag != 0)) {

        // F9 return-to-title prompt. The Japanese build (Biohazard.exe
        // 0x00484130, strings at 0x004cb2d8/0x004cb2d4/0x004cb2c0) shows a
        // dialog instead of the USA sentence: the action title at y=100, a
        // large "F9" at (0x8c,0x78) and the cancel hint at (0x1c,0xa0).
        if (GetAssetVersion() != 0) {
            sprintf(PRINT_TEXT_BUFFER, "RETURN TITLE");
            PrintText8x14(0x46, 100, 128, 1);

            sprintf(PRINT_TEXT_BUFFER, "F9");
            PrintText8x14(0x8c, 0x78, 128, 1);

            sprintf(PRINT_TEXT_BUFFER, "(CANCEL: OTHER KEY)");
            PrintText8x14(0x1c, 0xa0, 128, 1);
        } else {
            sprintf(PRINT_TEXT_BUFFER, "Press F9 to abort game and return to");
            PrintText8x14(16, 100, 128, 1);

            sprintf(PRINT_TEXT_BUFFER, "title screen.");
            PRINT_TEXT_BUFFER[0x0C] = 0x9d;
            PrintText8x14(16, 116, 128, 1);

            sprintf(PRINT_TEXT_BUFFER, "Or any other key to continue game.");
            PRINT_TEXT_BUFFER[0x21] = 0x9d;
            PrintText8x14(16, 150, 128, 1);
        }

        g_window_rect.w = 320;
        g_window_rect.textureId = 0;
        g_window_rect.r = 0;
        g_window_rect.g = 0;
        g_window_rect.b = 0;
        g_window_rect.x = -g_ScreenOffsetX;
        g_window_rect.h = 240;
        g_window_rect.y = -g_ScreenOffsetY;
        draw_rect(&g_window_rect, 100, 1);

        if (g_pressF9Flag == 0) {
            PauseSounds();
        }
        g_pressF9Flag = 1;

        if (g_PlayerPadHeld != 0) {
            g_displayReturnToTitleScreen_Flag = FALSE;
            ResumePausedSounds();
        }
        goto _post;
    }

    if (g_displayExitGameScreen_flag != 0) {
        // F9 exit-to-desktop prompt. The Japanese build shows the same dialog
        // with "EXIT GAME" at x=0x5a instead of "RETURN TITLE" at x=0x46.
        if (GetAssetVersion() != 0) {
            sprintf(PRINT_TEXT_BUFFER, "EXIT GAME");
            PrintText8x14(0x5a, 100, 128, 1);

            sprintf(PRINT_TEXT_BUFFER, "F9");
            PrintText8x14(0x8c, 0x78, 128, 1);

            sprintf(PRINT_TEXT_BUFFER, "(CANCEL: OTHER KEY)");
            PrintText8x14(0x1c, 0xa0, 128, 1);
        } else {
            sprintf(PRINT_TEXT_BUFFER, "Press F9 to exit game and return");
            PrintText8x14(16, 100, 128, 1);

            sprintf(PRINT_TEXT_BUFFER, "to desktop.");
            PRINT_TEXT_BUFFER[0x0A] = 0x9d;
            PrintText8x14(16, 116, 128, 1);

            sprintf(PRINT_TEXT_BUFFER, "Or any other key to return to");
            PrintText8x14(16, 150, 128, 1);

            sprintf(PRINT_TEXT_BUFFER, "title screen.");
            PRINT_TEXT_BUFFER[0x0C] = 0x9d;
            PrintText8x14(16, 166, 128, 1);
        }

        g_window_rect.w = 320;
        g_window_rect.textureId = 0;
        g_window_rect.r = 0;
        g_window_rect.g = 0;
        g_window_rect.b = 0;
        g_window_rect.x = -g_ScreenOffsetX;
        g_window_rect.h = 240;
        g_window_rect.y = -g_ScreenOffsetY;
        draw_rect(&g_window_rect, 100, 1);

        if (g_PlayerPadHeld != 0) {
            g_displayExitGameScreen_flag = FALSE;
        }
        goto _post;
    }

    if (g_pressF9Flag != 0) {
        g_pressF9Flag = 0;
        ResumePausedSounds();
    }

    UpdateDemoTimer();

    if ((g_main_state_flags & MSF_PANNING_RESET) != 0) {
        ResetScreenPanning();
    }
    if (g_SndFadeType != 0) {
        UpdateSoundFadeState();
    }
    if (g_SndRampFramesLeft != 0) {
        UpdateSoundDecay();
    }

    // 0x004297e5-0x004297f6: msf2 bit 1 is the screen-shake enable (SCD bank 5,
    // byte offset 4, bit 0x02 - set by the boulder tunnel's event scripts), and
    // the gate is `CMP byte ptr [0x00be41c1], BL` - byte 1 of msf only, i.e. no
    // menu/message/got-item state. Testing `g_main_state_flags >> 8` instead of
    // `(g_main_state_flags >> 8) & 0xFF` folded in bits 16-31, which always hold
    // the "game loop active"/"game initialized" bits during play, so the shake
    // never ran once.
    shakeActive = ((g_main_state_flags2 & MSF2_SCREEN_SHAKE) != 0) &&
                  ((g_main_state_flags & MSF_MENU_BYTE) == 0);

    // The offsets have to be rolled BEFORE TaskScheduler_Update, not at the end
    // of the frame where the original rolls them (0x004297f6). The original
    // transforms everything it draws into the ordering table during the task
    // pass, so one roll per frame feeds the whole next frame uniformly. This
    // port only bakes the offset in at queue time for the 2D sprites and the
    // room masks (AddSprite/draw_texture add g_ScreenOffsetX); the 3D pass and
    // the background quad read g_SubpixelOffsetX/g_displayImageOriginX live at
    // render time. Rolling at the end therefore cut the frame in half - the
    // masks were drawn with the previous roll while the entities and the
    // background used the new one, which is the mask/background desync.
    if (shakeActive) {
        ApplyScreenShake();
    }

    if ((g_main_state_flags & MSF_FADE_ACTIVE) != 0) {
        // Fade transition in progress
        if (g_fading_state < 0) {
            g_fading_007d9048 = 0;
            g_FadingRect.textureId = (unsigned int)(g_fade_type_id | 4) << 28;
            g_fading_state = 0;
            if (g_fading_counter < 1) {
                g_fading_state = 0x7FFF;
            }
            g_fading_007d904c = 0;
            if ((g_TasksTable[0].state & 0x40) == 0) {
                Task_suspend(0);
            } else {
                g_fading_007d904c = g_TasksTable[0].state;
            }
        }

        g_FadingRect.b = (BYTE)(g_fading_state >> 7);
        g_fading_007d9048 += g_fading_counter;

        if ((g_fading_007d9048 & 0xFC00) == 0x400) {
            g_FadingRect.b = 8;
        }
        g_fading_007d9048 &= 0x2FF;

        g_FadingRect.r = g_FadingRect.b;
        g_FadingRect.g = g_FadingRect.b;

        draw_rect(&g_FadingRect, 0, 0);

        RE1DC_PHASE(7);
        TaskScheduler_Update();
        RE1DC_PHASE(0);

        g_fading_state += g_fading_counter;

        if (g_fading_state < 0) {
            g_fading_counter = 0;
            g_main_state_flags &= ~MSF_FADE_ACTIVE;
            g_fading_state = 0;
            if (g_fading_007d904c == 0) {
                Task_Resume(0);
            }
            goto _fade_done;
        }
    } else {
_fade_done:
        g_spriteAnimActive ^= 1;
        g_MaxHealthDisplayFlag = 0x7FFFFFFF;

        RE1DC_PHASE(7);
        TaskScheduler_Update();
        RE1DC_PHASE(0);

        if ((g_menu_choice_id & 0x80) != 0) {
            UpdateMessageDisplay();
        }

        if (g_fading_state >= 0) {
            g_FadingRect.textureId = (unsigned int)(g_fade_type_id | 4) << 28;
            g_FadingRect.r = (BYTE)(g_fading_state >> 7);
            g_fading_state += g_fading_counter;

            int blend;
            if ((g_playerEntity.health < 0) && (g_MaxHealthDisplayFlag != 0x7FFFFFFF)) {
                blend = 100;
            } else {
                blend = 0;
            }

            g_FadingRect.g = g_FadingRect.r;
            g_FadingRect.b = g_FadingRect.r;

            draw_rect(&g_FadingRect, blend, 0);
        }
    }

    // 0x004297e0: Sprite animation intensity
    if ((g_main_state_flags & MSF_INTENSITY_RAMP) != 0) {
        if ((unsigned __int8)g_spriteAnimIntensity < 0xF0) {
            g_spriteAnimIntensity += 16;
        }
    } else if ((unsigned __int8)g_spriteAnimIntensity > 0x0F) {
        g_spriteAnimIntensity -= 16;
    }

    intensity = (BYTE)g_spriteAnimIntensity;
    g_LetterboxBarTop.r = intensity;
    g_LetterboxBarTop.g = intensity;
    g_LetterboxBarTop.b = intensity;
    g_LetterboxBarBottom.r = intensity;
    g_LetterboxBarBottom.g = intensity;
    g_LetterboxBarBottom.b = intensity;

    // Original PS1 GPU POLY_F4 screen-tint primitives (dead code in D3D11 port).
    // In the original binary these wrote to the PS1 ordering table for screen
    // color tinting. The modern port uses draw_rect() with the letterbox bars
    // instead. Preserved here for reference; writing to the array crashes on
    // modern Windows due to linker section placement.
    // Poly_F4_ARRAY_004ba750[g_spriteAnimActive].r0 = intensity;
    // Poly_F4_ARRAY_004ba750[g_spriteAnimActive].g0 = intensity;
    // Poly_F4_ARRAY_004ba750[g_spriteAnimActive].b0 = intensity;
    // Poly_F4_ARRAY_004ba750[g_spriteAnimActive + 2].r0 = intensity;
    // Poly_F4_ARRAY_004ba750[g_spriteAnimActive + 2].g0 = intensity;
    // Poly_F4_ARRAY_004ba750[g_spriteAnimActive + 2].b0 = intensity;

    if (g_spriteAnimIntensity == 0xF0) {
        g_LetterboxBarTop.r = 0xFF;
        g_LetterboxBarTop.g = 0xFF;
        g_LetterboxBarTop.b = 0xFF;
        g_LetterboxBarBottom.r = 0xFF;
        g_LetterboxBarBottom.g = 0xFF;
        g_LetterboxBarBottom.b = 0xFF;
    }

    if ((g_main_state_flags & (MSF_ROOM_TRANSITION | MSF_MENU_ACTIVE)) == 0) {
        if (g_spriteAnimIntensity != 0) {
            if ((g_stageId == STAGE_LABORATORY) && (g_roomId == ROOM_MAIN_LAB) && (g_roomCameraId == 5)) {
                draw_rect(&g_LetterboxBarTop, 0, 0);
                draw_rect(&g_LetterboxBarBottom, 0, 0);
            } else {
                draw_rect(&g_LetterboxBarTop, 0x28, 0);
                draw_rect(&g_LetterboxBarBottom, 0x28, 0);
            }
        }

        bool roomLight = g_SpecialRoomLightState >= 0;
#ifdef RE1DC_DIRECT_OPENING_TEST
        // REBIRTH MODE: a puzzle screen covers the room; the room's coloured
        // light (the control room's red alarm, drawn over everything) is not
        // laid over it - the DS's own screens light themselves
        {
            extern bool Rebirth_PuzzleShowing(void);
            if (Rebirth_PuzzleShowing()) roomLight = false;
        }
#endif
        if (roomLight) {
            g_FadingRect.textureId = (unsigned int)(g_SpecialRoomLightR | 4) << 28;

            BYTE lightMask = (BYTE)(g_SpecialRoomLightState >> 7);
            g_FadingRect.r = g_SpecialR1 & lightMask;
            g_FadingRect.g = g_SpecialG1 & lightMask;
            g_FadingRect.b = lightMask & g_SpecialB1;

            // Stage 3, Room 5, Camera 3: double color components
            if ((g_stageId == STAGE_COURTYARD) && (g_roomId == ROOM_FOUNTAIN) && (g_roomCameraId == 3)) {
                if ((g_FadingRect.r & 0x80) == 0) {
                    g_FadingRect.r = g_FadingRect.r << 1;
                } else {
                    g_FadingRect.r = 0xFF;
                }
                if ((g_FadingRect.g & 0x80) == 0) {
                    g_FadingRect.g = g_FadingRect.g << 1;
                } else {
                    g_FadingRect.g = 0xFF;
                }
                if ((g_FadingRect.b & 0x80) == 0) {
                    g_FadingRect.b = g_FadingRect.b << 1;
                } else {
                    g_FadingRect.b = 0xFF;
                }
            }

            g_SpecialRoomLightState += g_SpecialRoomLightDelta;

            if ((g_stageId == STAGE_GUARDHOUSE) && (g_roomId == ROOM_CONTROL_ROOM)) {
                draw_rect(&g_FadingRect, 0x14, 0);
                int blend2;
                if ((g_roomCameraId == 4) || (g_roomCameraId == 3)) {
                    blend2 = 0x14;
                } else {
                    blend2 = 0x31;
                }
                draw_rect(&g_FadingRect, blend2, 0);
            } else {
                bool useSpecialFade = true;

                if ((g_stageId == STAGE_COURTYARD) && (useSpecialFade = (g_roomId != ROOM_COURTYARD_GARDEN), g_roomId == ROOM_WATER_GATE)) {
                    useSpecialFade = false;
                }
                if (g_stageId == STAGE_COURTYARD) {
                    if (g_roomId == ROOM_FALLS) {
                        useSpecialFade = false;
                    }
                    if ((g_roomId == ROOM_FOUNTAIN) && (g_roomCameraId == 0)) {
                        useSpecialFade = false;
                    }
                }
                if (g_stageId == STAGE_COURTYARD) {
                    if ((g_roomId == ROOM_BOULDER_2_PASSAGE) && (g_roomCameraId == 1)) {
                        useSpecialFade = false;
                    }
                    if ((g_roomId == ROOM_ELEVATOR_TO_LABORATORY) && (g_roomCameraId == 0)) {
                        useSpecialFade = false;
                    }
                }
                if ((g_stageId == STAGE_LABORATORY) && (g_roomId == ROOM_LABORATORY_ENTRY)) {
                    useSpecialFade = false;
                }

                if (useSpecialFade) {
                    draw_rect(&g_FadingRect, 0x31, 0);
                }
            }
        }
    }

    // 0x00429dc0: Screen state flags
    if ((g_main_state_flags & MSF_SCREEN_STANDALONE) != 0) {
        g_window_rect.w = 320;
        g_window_rect.textureId = 0;
        g_window_rect.r = g_spriteAnimR;
        g_window_rect.x = -g_ScreenOffsetX;
        g_window_rect.g = g_spriteAnimG;
        g_window_rect.h = 240;
        g_window_rect.y = -g_ScreenOffsetY;
        g_window_rect.b = g_spriteAnimB;
        SetScreenReadyWithDebugColor(g_spriteAnimR, g_spriteAnimG, g_spriteAnimB);
    } else if ((g_main_state_flags & MSF_SCREEN_REBUILD) != 0) {
        if ((g_main_state_flags2 & MSF2_SCREEN_BORDER) == 0) {
            ResetScreenAndRebuildSprites(g_spriteAnimActive == 0 ? 0xF0 : 0);

            if (shakeActive) {
                // ResetScreenAndRebuildSprites just re-centred the screen offset
                // and put the display image back at (0,0), both of which the
                // render-time readers below would otherwise pick up. Re-apply
                // this frame's roll - the same values the masks queued during
                // TaskScheduler_Update already baked in - so the whole frame
                // agrees. No re-roll here: that happened before the task pass.
                SetScreenOffset(g_ScreenShakeOffsetX + 160, g_ScreenShakeOffsetY + 120);

                // The room background is the display image, not a sprite, so
                // SetScreenOffset does not touch it - only its own origin does.
                // The original moves that origin in ApplyShakeAndRebuildSprites
                // (0x0045ab72), but that whole branch sits behind msf2 bit 2,
                // the "background inset to 316x236 so the shake has 2px of
                // margin" mode, and nothing in the retail exe ever sets msf2
                // bit 2 - so its background never moved. No inset is needed
                // here: OT_InsertPrimitive shifts the sampled window instead of
                // the full-screen quad, so nothing can be uncovered.
                Display_SetParams(g_ScreenShakeOffsetX, g_ScreenShakeOffsetY);
            }
#ifdef RE1DC_DIRECT_OPENING_TEST
            // Master of Knifing's quake moves its picture (KnifeMode.cpp).
            if (g_knifeMode != 0) Display_SetParams(0, Knife_PictureShift());
#endif
        } else {
            ApplyShakeAndRebuildSprites();
        }
    }

    // (0x004297f6's ApplyScreenShake call lives at the top of the frame here -
    // see the note next to it.)

    if (g_ScreenAccessCheck != 0) {
        SetScreenReady(1);
    }

    // empty_483510(): returns 0 in the original - call dropped
    UpdateMusicWaitState();

_post:
    // 0x0042a060: FMV cleanup on state change
    if ((g_main_state_flags & MSF_FMV_REQUEST) != 0) {
        ResetFmvRenderState();
        g_window_rect.x = -g_ScreenOffsetX;
        g_window_rect.textureId = 0;
        g_window_rect.r = 0;
        g_window_rect.g = 0;
        g_window_rect.b = 0;
        g_window_rect.y = -g_ScreenOffsetY;
        g_window_rect.w = 320;
        g_window_rect.h = 240;
        draw_rect(&g_window_rect, 0, 0);
        StMask(1, 1);
    }

    // The isolated real-hardware test has no serial display. Show only the
    // measurements needed to distinguish a stopped event, an empty TMD queue,
    // geometry rejected before PowerVR, and failed texture handles. These
    // glyphs use the game's existing font renderer; no event timing changes.
#ifdef RE1DC_VERBOSE_HUD
    {
        unsigned int active = 0;
        for (unsigned int i = 0; i < 8; ++i)
            if (g_ScdEventTable[i].active) active |= 1u << i;
        unsigned long offset = 0;
        if (g_RdtPointer && g_ScdEventTable[0].scriptPtr)
            offset = (unsigned long)((uintptr_t)g_ScdEventTable[0].scriptPtr -
                                     (uintptr_t)g_RdtPointer);
        sprintf(PRINT_TEXT_BUFFER, "EV%04lX A%02X C%u MSG%u/%u", offset,
                active, (unsigned)g_roomCameraId,
                (unsigned)g_MessageStateCounter, (unsigned)g_MessageCharTimer);
        // Opening events use 28-pixel letterbox bars. Keep this temporary
        // diagnostic inside the visible scene rather than hidden by the bar.
        PrintText8x8(0, 34, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "NPC%u J%u Q%d TRI%d P%u L%d BAD%u",
                (unsigned)g_enemy_count, (unsigned)g_playerEntity.jointCount,
                TmdQueueCountForDiagnostics(), TmdCollectedForDiagnostics(),
                Re1DcLastModelQueued(), TmdLightPeakForDiagnostics(),
                Re1DcLastInvalidTextures());
        PrintText8x8(0, 44, 128, 1);
        int path[7];
        TmdPathForDiagnostics(path);
        sprintf(PRINT_TEXT_BUFFER, "E%d S%d N%d Z%d B%d F%d T%d",
                path[0], path[1], path[2], path[3], path[4],
                path[5], path[6]);
        PrintText8x8(0, 54, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "X%d Z%d C%d/%d T%d D%d",
                g_playerEntity.scaMatrixData.localMatrix.t[0],
                g_playerEntity.scaMatrixData.localMatrix.t[2],
                (int)g_RoomCameraData.m[2][0],
                (int)g_RoomCameraData.m[2][2],
                g_RoomCameraData.t[2], g_gteRotTransMatrix.t[2]);
        PrintText8x8(0, 64, 128, 1);
        unsigned int fullCount, fullColor, fullTexture;
        Re1DcLastFullScreen(&fullCount, &fullColor, &fullTexture);
        sprintf(PRINT_TEXT_BUFFER, "FULL%u RGB%06X TEX%u CLR%d,%d,%d",
                fullCount, fullColor & 0xFFFFFFu, fullTexture,
                (int)g_debugClearR, (int)g_debugClearG,
                (int)g_debugClearB);
        PrintText8x8(0, 74, 128, 1);
        int geometry[10];
        TmdGeometryStatsForDiagnostics(geometry);
        sprintf(PRINT_TEXT_BUFFER, "G%d FACE%d BF%d Z%d N%d FOV%d",
                geometry[0], geometry[2], geometry[4], geometry[6],
                geometry[7], g_sceneRenderParam);
        PrintText8x8(0, 84, 128, 1);
        int vis[8];
        TmdVisibilityStatsForDiagnostics(vis);
        sprintf(PRINT_TEXT_BUFFER, "VIS%d BB%d:%d %d:%d",
                vis[0], vis[1], vis[2], vis[3], vis[4]);
        PrintText8x8(0, 94, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "UN%d COL%d AMB%06X",
                vis[5], vis[6], (unsigned)vis[7] & 0xFFFFFFu);
        PrintText8x8(0, 104, 128, 1);
        unsigned int drawInfo[4];
        Re1DcLastModelDrawInfo(drawInfo);
        sprintf(PRINT_TEXT_BUFFER, "MODEL%08X F%X O%u Z%u",
                drawInfo[0], drawInfo[1], drawInfo[2], drawInfo[3]);
        PrintText8x8(0, 114, 128, 1);
        int colorStats[10];
        TmdColorStatsForDiagnostics(colorStats);
        sprintf(PRINT_TEXT_BUFFER, "LIT%d V%d S%d/%d/%d MID%d OUT%d",
                colorStats[0], colorStats[1], colorStats[2], colorStats[3],
                colorStats[4], colorStats[5], colorStats[6]);
        PrintText8x8(0, 124, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "RAW%d NZ%d TEXOBJ%d",
                colorStats[7], colorStats[8], colorStats[9]);
        PrintText8x8(0, 134, 128, 1);
        unsigned int modelColors[27];
        ModelColorPathForDiagnostics(modelColors);
        sprintf(PRINT_TEXT_BUFFER, "WRITE%08X/%08X/%08X STO%08X",
                modelColors[0], modelColors[1], modelColors[2], modelColors[3]);
        PrintText8x8(0, 144, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "TEXSTORE%u K%u/%08X FAIL%u OK%u",
                modelColors[22], modelColors[23], modelColors[24],
                modelColors[25], modelColors[26]);
        PrintText8x8(0, 154, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "STO-W%u OTHER%u",
                modelColors[7], modelColors[8]);
        PrintText8x8(0, 164, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "STO-C%08X K%u,%u,%u,%u,%u,%u",
                modelColors[9], modelColors[10], modelColors[11],
                modelColors[12], modelColors[13], modelColors[14], modelColors[15]);
        PrintText8x8(0, 174, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "PKT%08X NZ%u MAX%u",
                modelColors[16], modelColors[17], modelColors[18]);
        PrintText8x8(0, 184, 128, 1);
        unsigned int emdLoads[6];
        OpeningEmdLoadsForDiagnostics(emdLoads);
        sprintf(PRINT_TEXT_BUFFER, "EMD%u:%08X %u:%08X %u:%08X",
                emdLoads[0], emdLoads[1], emdLoads[2], emdLoads[3],
                emdLoads[4], emdLoads[5]);
        PrintText8x8(0, 194, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "STORE%08X %08X %08X",
                modelColors[19], modelColors[20], modelColors[21]);
        PrintText8x8(0, 204, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "TEXSTORE%u K%u/%08X FAIL%u OK%u",
                modelColors[22], modelColors[23], modelColors[24],
                modelColors[25], modelColors[26]);
        PrintText8x8(0, 214, 128, 1);
    }
#endif
    // Hidden during normal play. A real console has no attached debugger, so
    // both triggers + Y can show the counters needed for a repeat-room test.
#ifdef RE1DC_DIRECT_OPENING_TEST
    if (g_Re1DcShowDiagnostics && g_Re1DcDiagnosticsPage == 1) {
        // The frame profile page (see the phase and logic lists in
        // main_kos.cpp). Everything is per camera angle, measured while the
        // overlay was hidden, from a second and a half after the camera came
        // up: play the slow spot with the overlay off, then open this page
        // on the same camera. Milliseconds, except MEAN's tenths.
        sprintf(PRINT_TEXT_BUFFER, "PROFILE DC %u/%u CAMERA %u",
                (unsigned)g_stageId, (unsigned)g_roomId, (unsigned)g_roomCameraId);
        PrintText8x8(0, 34, 128, 1);
        // The pace play ran at: average and longest ms between updates (33
        // is full speed), and how many of the measured updates came late.
        sprintf(PRINT_TEXT_BUFFER, "PACE AVG%lu MAX%lu LATE%lu/%lu",
                (unsigned long)g_Re1DcRoomPace[0], (unsigned long)g_Re1DcRoomPace[1],
                (unsigned long)g_Re1DcRoomPace[2], (unsigned long)g_Re1DcRoomPace[3]);
        PrintText8x8(0, 54, 128, 1);
        // How long each frame stayed on the TV since this camera came up, in
        // 60 Hz refreshes: two is a steady 30 frames a second; one or three
        // and more is judder.
        {
            // WAKE: how many updates began under 1 ms after their blank,
            // 1-3, 3-6 and over 6 ms after it.
            extern uint32_t g_Re1DcCameraShown[3];
            extern uint32_t g_Re1DcCameraWake[4];
            sprintf(PRINT_TEXT_BUFFER, "SHOWN 1X%lu 2X%lu 3X+%lu WAKE%lu/%lu/%lu/%lu",
                    (unsigned long)g_Re1DcCameraShown[0],
                    (unsigned long)g_Re1DcCameraShown[1],
                    (unsigned long)g_Re1DcCameraShown[2],
                    (unsigned long)g_Re1DcCameraWake[0], (unsigned long)g_Re1DcCameraWake[1],
                    (unsigned long)g_Re1DcCameraWake[2], (unsigned long)g_Re1DcCameraWake[3]);
            PrintText8x8(0, 64, 128, 1);
        }
        // The slowest update: total, game logic, model transform and
        // lighting, depth sort, triangle and mask submission, all 2D, and
        // the PowerVR present.
        sprintf(PRINT_TEXT_BUFFER, "SLOW%lu LOG%lu XF%lu SRT%lu DRW%lu 2D%lu PVR%lu",
                (unsigned long)(g_Re1DcSlowFrame[8] / 1000),
                (unsigned long)(g_Re1DcSlowFrame[0] / 1000),
                (unsigned long)(g_Re1DcSlowFrame[2] / 1000),
                (unsigned long)(g_Re1DcSlowFrame[3] / 1000),
                (unsigned long)(g_Re1DcSlowFrame[4] / 1000),
                (unsigned long)((g_Re1DcSlowFrame[1] + g_Re1DcSlowFrame[5]) / 1000),
                (unsigned long)(g_Re1DcSlowFrame[6] / 1000));
        PrintText8x8(0, 74, 128, 1);
        // Its game logic: room scripts, camera check, enemies, player, scene
        // preparation.
        // MNU: game_loop between the camera check and the enemies (menu
        // buttons, doors, aim). OTH: the rest of the logic phase - the other
        // tasks, the scheduler, and game_loop outside the measured parts.
        {
            uint32_t parts = 0;
            for (int part = 0; part < 6; part++) parts += g_Re1DcSlowLogic[part];
            const uint32_t other = g_Re1DcSlowFrame[0] > parts ? g_Re1DcSlowFrame[0] - parts : 0;
            sprintf(PRINT_TEXT_BUFFER, " LOGIC SCD%lu CAM%lu EN%lu PL%lu SCN%lu MNU%lu OTH%lu",
                    (unsigned long)(g_Re1DcSlowLogic[0] / 1000),
                    (unsigned long)(g_Re1DcSlowLogic[1] / 1000),
                    (unsigned long)(g_Re1DcSlowLogic[2] / 1000),
                    (unsigned long)(g_Re1DcSlowLogic[3] / 1000),
                    (unsigned long)(g_Re1DcSlowLogic[4] / 1000),
                    (unsigned long)(g_Re1DcSlowLogic[5] / 1000),
                    (unsigned long)(other / 1000));
        }
        PrintText8x8(0, 84, 128, 1);
        // The average update, the same way, in tenths of a millisecond.
        sprintf(PRINT_TEXT_BUFFER, "MEAN%lu LOG%lu XF%lu SRT%lu DRW%lu 2D%lu PVR%lu",
                (unsigned long)(g_Re1DcMeanFrame[8] / 100),
                (unsigned long)(g_Re1DcMeanFrame[0] / 100),
                (unsigned long)(g_Re1DcMeanFrame[2] / 100),
                (unsigned long)(g_Re1DcMeanFrame[3] / 100),
                (unsigned long)(g_Re1DcMeanFrame[4] / 100),
                (unsigned long)((g_Re1DcMeanFrame[1] + g_Re1DcMeanFrame[5]) / 100),
                (unsigned long)(g_Re1DcMeanFrame[6] / 100));
        PrintText8x8(0, 104, 128, 1);
        {
            uint32_t parts = 0;
            for (int part = 0; part < 6; part++) parts += g_Re1DcMeanLogic[part];
            const uint32_t other = g_Re1DcMeanFrame[0] > parts ? g_Re1DcMeanFrame[0] - parts : 0;
            sprintf(PRINT_TEXT_BUFFER, " LOGIC SCD%lu CAM%lu EN%lu PL%lu SCN%lu MNU%lu OTH%lu",
                    (unsigned long)(g_Re1DcMeanLogic[0] / 100),
                    (unsigned long)(g_Re1DcMeanLogic[1] / 100),
                    (unsigned long)(g_Re1DcMeanLogic[2] / 100),
                    (unsigned long)(g_Re1DcMeanLogic[3] / 100),
                    (unsigned long)(g_Re1DcMeanLogic[4] / 100),
                    (unsigned long)(g_Re1DcMeanLogic[5] / 100),
                    (unsigned long)(other / 100));
        }
        PrintText8x8(0, 114, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "ENEMIES %u", (unsigned)g_enemy_count);
        PrintText8x8(0, 134, 128, 1);
        // Scene preparation (SCN above) split, in tenths of a millisecond:
        // shadows, room objects updated and queued, enemy joints and models,
        // player joints and model, 2D effects and room sprites.
        for (int row = 0; row < 2; row++) {
            const uint32_t* scene = row == 0 ? g_Re1DcSlowScene : g_Re1DcMeanScene;
            sprintf(PRINT_TEXT_BUFFER, "%s SH%lu RO%lu/%lu EN%lu/%lu PL%lu/%lu FX%lu",
                    row == 0 ? "SCN SLOW" : "SCN MEAN",
                    (unsigned long)(scene[0] / 100), (unsigned long)(scene[1] / 100),
                    (unsigned long)(scene[2] / 100), (unsigned long)(scene[3] / 100),
                    (unsigned long)(scene[4] / 100), (unsigned long)(scene[5] / 100),
                    (unsigned long)(scene[6] / 100), (unsigned long)(scene[7] / 100));
            PrintText8x8(0, 154 + row * 10, 128, 1);
        }
        // The model pass (XF and DRW above) split, in tenths of a
        // millisecond: vertices transformed and lit, triangles collected,
        // the rest of the submission walk, triangles handed to the PowerVR
        // queue, and the room masks and shadows drawn between them.
        for (int row = 0; row < 2; row++) {
            const uint32_t* draw = row == 0 ? g_Re1DcSlowDraw : g_Re1DcMeanDraw;
            sprintf(PRINT_TEXT_BUFFER, "%s VX%lu TRI%lu WALK%lu SUB%lu MASK%lu",
                    row == 0 ? "3D SLOW" : "3D MEAN",
                    (unsigned long)(draw[0] / 100), (unsigned long)(draw[1] / 100),
                    (unsigned long)(draw[2] / 100), (unsigned long)(draw[3] / 100),
                    (unsigned long)(draw[4] / 100));
            PrintText8x8(0, 184 + row * 10, 128, 1);
        }
        // Per average update: async hand-offs from a task and their time in
        // tenths of a millisecond, the audio mixer's time, and the model
        // pass's objects, vertices read, vertices lit and triangles kept.
        {
            const uint32_t* c = g_Re1DcMeanCounters;
            sprintf(PRINT_TEXT_BUFFER, "PVR WAIT%lu SEND%lu", (unsigned long)(c[RE1DC_COUNTER_PVR_WAIT_US] / 100),
                    (unsigned long)(c[RE1DC_COUNTER_PVR_SUBMIT_US] / 100));
            PrintText8x8(0, 224, 128, 1);
            sprintf(PRINT_TEXT_BUFFER, "ASYNC%lu/%lu MIX%lu OBJ%lu V%lu/%lu T%lu TX%lu",
                    (unsigned long)c[RE1DC_COUNTER_ASYNC_CALLS],
                    (unsigned long)(c[RE1DC_COUNTER_ASYNC_US] / 100),
                    (unsigned long)(c[RE1DC_COUNTER_MIX_US] / 100),
                    (unsigned long)c[RE1DC_COUNTER_OBJECTS],
                    (unsigned long)c[RE1DC_COUNTER_VERTICES],
                    (unsigned long)c[RE1DC_COUNTER_LIT],
                    (unsigned long)c[RE1DC_COUNTER_TRIANGLES],
                    (unsigned long)c[RE1DC_COUNTER_TEXTURES]);
            PrintText8x8(0, 214, 128, 1);
        }
    }
    if (g_Re1DcShowDiagnostics && g_Re1DcDiagnosticsPage == 0) {
        uint32_t file[4] = {}, waitMs = 0, submitMs = 0, lists[3] = {};
        unsigned int effects[7] = {}, masks[4] = {};
        unsigned int spawn[5] = {};
        unsigned int cache[2] = {};
        Re1DcFileStats(file);
        EffectRenderStatsForDiagnostics(effects);
        EffectSpawnStatsForDiagnostics(spawn);
        TextureCLUTCacheStatsForDiagnostics(cache);
        RoomMaskStatsForDiagnostics(masks);
        Re1DcLastPvrTimings(&waitMs, &submitMs, lists);
        sprintf(PRINT_TEXT_BUFFER, "DC %u/%u C%u VIS%lu ROOMS%lu",
                (unsigned)g_stageId, (unsigned)g_roomId,
                (unsigned)g_roomCameraId,
                (unsigned long)g_Re1DcCurrentRoomVisit,
                (unsigned long)g_Re1DcRoomsEntered);
        PrintText8x8(0, 34, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "VR%luK TEX%lu/%luK PAGE%lu RET%lu",
                (unsigned long)(g_Re1DcTextureSnapshot[6] / 1024),
                (unsigned long)g_Re1DcTextureSnapshot[0],
                (unsigned long)(g_Re1DcTextureSnapshot[1] / 1024),
                (unsigned long)g_Re1DcTextureSnapshot[2],
                (unsigned long)g_Re1DcTextureSnapshot[4]);
        PrintText8x8(0, 44, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "FAIL TEX%lu FILE%lu FX%u MASK%u EFX%u",
                (unsigned long)g_Re1DcTextureFailCount,
                (unsigned long)file[1],
                EffectPageUploadFailuresForDiagnostics(),
                masks[1] + masks[2], effects[1] + effects[2]);
        PrintText8x8(0, 54, 128, 1);
        // Update duration includes rendering and disc waits, so calling it
        // "CPU" would misidentify a hardware slowdown. IO is worst load so far.
        sprintf(PRINT_TEXT_BUFFER, "MS FRAME%lu PVR%lu/%lu IOMAX%lu BAD%lu",
                (unsigned long)g_Re1DcLastUpdateMs,
                (unsigned long)waitMs, (unsigned long)submitMs,
                (unsigned long)file[3],
                (unsigned long)g_Re1DcTextureSnapshot[9]);
        PrintText8x8(0, 64, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "MASK %u/%u FX %u/%u",
                masks[3], masks[0], effects[3], effects[0]);
        PrintText8x8(0, 74, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "FXNEW%u OK%u FULL%u DATA%u AN%u",
                spawn[0], spawn[4], spawn[1], spawn[2], spawn[3]);
        PrintText8x8(0, 84, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "PVR OP%lu TR%lu PT%lu CRT%lu DEL%lu",
                (unsigned long)lists[0], (unsigned long)lists[1],
                (unsigned long)lists[2],
                (unsigned long)g_Re1DcTextureSnapshot[7],
                (unsigned long)g_Re1DcTextureSnapshot[8]);
        PrintText8x8(0, 94, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "RAM CLUT%u/%uK HEAPTAIL%luK",
                cache[0], cache[1] / 1024,
                (unsigned long)(g_Re1DcHeapTail / 1024));
        PrintText8x8(0, 104, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "PAD%luK BG%luK OTHER%lu/%luK",
                (unsigned long)(g_Re1DcFootprintSnapshot[1] / 1024),
                (unsigned long)(g_Re1DcFootprintSnapshot[2] / 1024),
                (unsigned long)g_Re1DcFootprintSnapshot[3],
                (unsigned long)(g_Re1DcFootprintSnapshot[4] / 1024));
        PrintText8x8(0, 114, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "ALLOC SLOT%lu SPACE%lu REJ%lu CONV%lu",
                (unsigned long)g_Re1DcTextureSnapshot[11],
                (unsigned long)g_Re1DcTextureSnapshot[12],
                (unsigned long)g_Re1DcTextureSnapshot[13],
                (unsigned long)g_Re1DcTextureSnapshot[14]);
        PrintText8x8(0, 124, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "ITEM%lu %luK RD%lu MK%lu F%lu T%lu",
                (unsigned long)g_Re1DcLastItemLoad[0],
                (unsigned long)(g_Re1DcLastItemLoad[1] / 1024),
                (unsigned long)g_Re1DcLastItemLoad[2],
                (unsigned long)g_Re1DcLastItemLoad[3],
                (unsigned long)g_Re1DcLastItemLoad[4],
                (unsigned long)g_Re1DcLastItemLoad[5]);
        PrintText8x8(0, 134, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "MODEL N%lu P%lu S%lu E%lu/%lu",
                (unsigned long)g_Re1DcLastItemBuild[0],
                (unsigned long)g_Re1DcLastItemBuild[1],
                (unsigned long)g_Re1DcLastItemBuild[2],
                (unsigned long)g_Re1DcLastItemBuild[3],
                (unsigned long)g_Re1DcLastItemBuild[4]);
        PrintText8x8(0, 144, 128, 1);
        sprintf(PRINT_TEXT_BUFFER, "DOOR%lu %luK RD%lu MK%lu F%lu T%lu",
                (unsigned long)g_Re1DcLastDoorLoad[0],
                (unsigned long)(g_Re1DcLastDoorLoad[1] / 1024),
                (unsigned long)g_Re1DcLastDoorLoad[2],
                (unsigned long)g_Re1DcLastDoorLoad[3],
                (unsigned long)g_Re1DcLastDoorLoad[4],
                (unsigned long)g_Re1DcLastDoorLoad[5]);
        PrintText8x8(0, 154, 128, 1);
        // HEAP is free main RAM (sampled once a second); BIG is the largest
        // block malloc could return at the last room change. TA is the
        // tile accelerator's measured worst frame against its vertex buffer;
        // DROP counts triangles this backend refused because a frame was full.
        uint32_t budget[6] = {};
        Re1DcRenderBudgetStats(budget);
        sprintf(PRINT_TEXT_BUFFER, "HEAP%luK BIG%luK TA%lu/%luK DROP%lu",
                (unsigned long)(g_Re1DcHeapFree / 1024),
                (unsigned long)(g_Re1DcHeapLargest / 1024),
                (unsigned long)(budget[0] / 1024),
                (unsigned long)(budget[1] / 1024),
                (unsigned long)budget[3]);
        PrintText8x8(0, 164, 128, 1);
        // Draw-order routing last frame: opaque fills placed beneath the 3D
        // pass, and cutout model triangles kept in submission order.
        // TRIM is VRAM saved by not uploading transparent texture borders.
        sprintf(PRINT_TEXT_BUFFER, "ORDER UNDER%lu INLINE%lu TRIM%luK",
                (unsigned long)budget[4], (unsigned long)budget[5],
                (unsigned long)(Re1DcTrimmedTextureBytes() / 1024));
        PrintText8x8(0, 174, 128, 1);
        // Sounds played from disc so far, and frames of silence inserted
        // because their data arrived late (0 unless the drive fell behind).
        // POLL: the sound worker's refill checks more than 40 ms apart, and
        // the longest gap (ms); past half the AICA ring (93 ms) the chip
        // replays stale audio.
        extern uint32_t Re1DcAudioLatePolls(void);
        extern volatile uint32_t g_Re1DcAudioPollMaxMs;
        sprintf(PRINT_TEXT_BUFFER, "AUDIO STREAM%lu LATE%lu POLL%lu MAX%lu",
                (unsigned long)Re1DcAudioStreamedBanks(),
                (unsigned long)Re1DcAudioStreamUnderrunFrames(),
                (unsigned long)Re1DcAudioLatePolls(),
                (unsigned long)g_Re1DcAudioPollMaxMs);
        PrintText8x8(0, 184, 128, 1);
        // Ground shadows: queued, drawn and skipped since boot, and the
        // shadow texture (page 0x2F) as VRAM holds it - present, format,
        // highest alpha, texels with any alpha, size.
        {
            extern unsigned int g_Re1DcShadowStats[3];
            extern void Re1DcTextureProbe(unsigned int handle, uint32_t out[6]);
            uint32_t probe[6];
            Re1DcTextureProbe((unsigned int)g_TexturePageSRV[0x2F], probe);
            sprintf(PRINT_TEXT_BUFFER, "SHADOW Q%u D%u S%u T%lu F%lu A%lu N%lu %lux%lu",
                    g_Re1DcShadowStats[0], g_Re1DcShadowStats[1], g_Re1DcShadowStats[2],
                    (unsigned long)probe[0], (unsigned long)probe[1],
                    (unsigned long)probe[2], (unsigned long)probe[3],
                    (unsigned long)probe[4], (unsigned long)probe[5]);
            PrintText8x8(0, 194, 128, 1);
            // The PowerVR's error events since boot (Re1DcPvrErrors).
            extern void Re1DcPvrErrors(uint32_t out[5]);
            uint32_t errors[5];
            Re1DcPvrErrors(errors);
            sprintf(PRINT_TEXT_BUFFER, "PVRERR ISP%lu STRIP%lu OPB%lu IN%lu OVF%lu",
                    (unsigned long)errors[0], (unsigned long)errors[1],
                    (unsigned long)errors[2], (unsigned long)errors[3],
                    (unsigned long)errors[4]);
            PrintText8x8(0, 204, 128, 1);
            // The model pass's per-mesh cache pool (TmdRenderer.cpp): in use,
            // most ever in use, requests refused.
            extern volatile unsigned int g_Re1DcMeshCache[3];
            sprintf(PRINT_TEXT_BUFFER, "MESHCACHE %luK PEAK%luK OF192K FAIL%lu",
                    (unsigned long)(g_Re1DcMeshCache[0] / 1024),
                    (unsigned long)(g_Re1DcMeshCache[1] / 1024),
                    (unsigned long)g_Re1DcMeshCache[2]);
            PrintText8x8(0, 214, 128, 1);
            // Sounds on the sound chip (audio_kos.cpp, g_optAicaMix): started
            // there, left to the mixer for want of a channel, sound RAM in
            // use, refused it; the copying into sound RAM, in all (ms) and
            // the longest single sound (ms).
            extern void Re1DcAudioAicaStats(uint32_t out[6]);
            uint32_t chip[6];
            Re1DcAudioAicaStats(chip);
            sprintf(PRINT_TEXT_BUFFER, "CHIP%s %lu MIX%lu %luK FULL%lu COPY%lu MAX%lu",
                    g_optAicaMix ? "" : " OFF",
                    (unsigned long)chip[0], (unsigned long)chip[1],
                    (unsigned long)(chip[2] / 1024), (unsigned long)chip[3],
                    (unsigned long)chip[4], (unsigned long)(chip[5] / 1000));
            PrintText8x8(0, 224, 128, 1);
        }
        // The frame profile is the overlay's second page (above).
    }
#endif
    // 0x0042a0d0: Frame timing + present governor
    FrameRateGovernor();
    g_gameTimerSnapshot = Game_timer;
    DAT_004d46d4 = Game_timer;

    return 1;
}
