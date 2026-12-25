// ============================================================================
// PitView.cpp - port addition, no original address.
//
// The purple Hunter's view up out of room 309's pit (the cave room with the
// roped-off pit and the generator). While the player walks along the pit's
// east edge, the screen shows the owner's painting of the pit seen from its
// bottom, with the game's camera where the Hunter crouches, so the player is
// watched from below as they pass. Leaving that strip puts the room's own
// camera back. A first test of the scene's look: the Hunter himself and his
// leap out come later.
//
// Its pictures, made by dreamcast/tools/make_pit_view.py from the painting:
// Data/PITVIEW.TIM, the background, and Data/PITMASK.TIM, what stands in
// front of the player (the pit's walls below the rim, the rope and posts),
// drawn over the scene. Seen from the pit's bottom the rim hides the
// player's feet, so the walls are part of it.
// ============================================================================
#include "../Globals.h"
#include "FileLoader.h"
#include "../system/AssetPath.h"
#include <cstdio>

#ifdef RE1DC_DIRECT_OPENING_TEST

#define PIT_STAGE 2                 // STAGE3
#define PIT_ROOM  0x09
#define PIT_MASK_SLOT 224           // clear of the slide projector's 240..247 and the Tyrant's 249
#define PIT_MASK_ROWS 128

// The strip beside the pit's east rope (the pit's collision box is x
// 7560..12996, z 19620..25398 in ROOM3090.RDT).
#define PIT_STRIP_X0 12996
#define PIT_STRIP_X1 14800
#define PIT_STRIP_Z0 19620
#define PIT_STRIP_Z1 25398

// The camera, fitted to the painting's rim corners, wall edges and posts (the
// rope stands about 870 high, as camera 3's picture shows it): in the pit's
// west half, 4.3 m below the floor, looking up at the east rim. The game
// drew the player about 43 pixels (of 480) higher than that fit worked out,
// at every spot tried along the rim, so the look is tipped 3.5 degrees
// higher to bring him down until the painting's rope crosses him just
// below the hips, as the room's own cameras show the rope against him.
static const int kPitCamera[8] = { 7875, 4359, 23856,  13778, 396, 22550,  0, 0 };
#define PIT_FOV 230                 // the room's own cameras'

static int s_active = 0;
static int s_lockedByUs = 0;
static int s_mask = 0;

static bool in_strip(void)
{
    const int* t = (const int*)g_playerEntity.scaMatrixData.localMatrix.t;
    return g_stageId == PIT_STAGE && g_roomId == PIT_ROOM &&
           t[0] >= PIT_STRIP_X0 && t[0] <= PIT_STRIP_X1 &&
           t[2] >= PIT_STRIP_Z0 && t[2] <= PIT_STRIP_Z1;
}

static void pit_enter(void)
{
    if (LoadFile(GAME_DATA_ROOT "data\\pitview.tim", g_TimImageBuffer, 0x20) == 0xFFFFFFFFu) return;
    display_image(8, g_TimImageBuffer__bitmap, 320, 240);
    set_scene_render_param(PIT_FOV);
    MatrixToCamera((MATRIX*)kPitCamera);
    g_RdtPointer->sprites_count = 0;            // the room camera's masks are not this view's

    const unsigned char bank = g_TextureBankID;
    const unsigned char page = g_TextureCurrentPage;
    s_mask = 0;
    if (LoadFile(GAME_DATA_ROOT "data\\pitmask.tim", g_TimImageBuffer__bitmap, 0x20) != 0xFFFFFFFFu) {
        LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, PIT_MASK_SLOT, 4, 0, 0, 0);
        s_mask = 1;
    }
    g_TextureBankID = bank;
    g_TextureCurrentPage = page;

    s_lockedByUs = (g_main_state_flags & MSF_CAMERA_LOCK) == 0;
    g_main_state_flags |= MSF_CAMERA_LOCK;
    s_active = 1;
}

static void pit_leave(bool sameRoom)
{
    if (s_mask) cleanup_texture_slot(PIT_MASK_SLOT);
    s_mask = 0;
    if (s_lockedByUs) g_main_state_flags &= ~MSF_CAMERA_LOCK;
    s_lockedByUs = 0;
    s_active = 0;
    if (sameRoom) display_room_camera_bg();     // the room's camera, background and masks again
}

// Once an update, from game_loop, after the camera zones.
void PitView_Update(void)
{
    if (s_active) {
        if (g_stageId != PIT_STAGE || g_roomId != PIT_ROOM) pit_leave(false);
        else if (!in_strip()) pit_leave(true);
        return;
    }
    if ((g_main_state_flags & (MSF_DOOR_TRANSITION | MSF_CAMERA_LOCK)) != 0) return;
    if (in_strip()) pit_enter();
}

// After the room's own masks: the pit's walls and rope over the player.
void PitView_Draw(void)
{
    if (!s_active || !s_mask) return;
    display_texture_rect(PIT_MASK_SLOT, 0, 0, 320, PIT_MASK_ROWS, 0, 0, 320, PIT_MASK_ROWS, 128, 1);
}

#endif
