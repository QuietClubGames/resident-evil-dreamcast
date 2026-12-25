// BattleMode.cpp - the Saturn release's Battle Game. Port addition, no
// original address.
//
// The title's BATTLE MODE -> BATTLE GAME (TitleScreen.cpp) sets g_battleMode
// and starts a new game as usual. The Battle Game is fifteen rooms played in
// order (dreamcast/tools/saturn/battle.py makes them from the owner's Saturn
// disc into battle/room80n0.rdp: each is a PC room with its own enemies, kept
// as its differences from that room). Everything here follows the Saturn's
// battle program, GAME5.PRG (addresses below are that program's):
//
//  - a new game puts the kit in the item box and nothing in the player's
//    hands (0x6088698), and starts in battle room 1, the mansion storeroom;
//  - battle room n is played as the PC room it was made from (s_battleRooms,
//    the Saturn's 0x6099334): its backgrounds, masks and sounds are that
//    room's, and LoadRoomRdt reads the battle file in its place
//    (Battle_RoomFile). A door's destination in a battle room is the next
//    battle room's number (Battle_DoorDest);
//  - in a fighting room (0x60959a0) the way on opens once every enemy is
//    dead: "STAGE CLEAR!", then the door to the next room, with the player
//    placed where the Saturn's start table (0x60953e0, row 7) puts them;
//  - rooms 1, 6 and 11 are rest rooms with the item box, left by their own
//    door;
//  - the clock (in 1/60 s, as the Saturn's 0x2FFFA0) runs while the game
//    does, and the room after the fifteenth ends the run.
// The results and ranking screens follow (BattleResults.cpp).
#include "../Globals.h"
#include "../system/AssetPath.h"
#include "FileLoader.h"
#include "PrintText.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#ifdef RE1DC_DIRECT_OPENING_TEST

int           g_battleMode = 0;
unsigned char g_titleBattleReturn = 0;
unsigned char g_battleRoom = 0;        // 1..15 while a battle game runs
unsigned int  g_battleTime = 0;        // clear time so far, 1/60 s

struct BattleRoom {
    unsigned char stage;               // the PC room it was made from, stage 0-based
    unsigned char room;
    unsigned char fight;               // 0: a rest room, left by its own door
    unsigned short angle;              // where the player starts (0x60953e0, row 7)
    unsigned short x, z;
};
static const BattleRoom s_battleRooms[16] = {
    { 0, 0x00, 0,    0,     0,     0 },
    { 0, 0x00, 0,  992,  3800,  7400 },   //  1 storeroom: item box
    { 0, 0x03, 1,    0,  3000,  3000 },   //  2 3 zombies
    { 2, 0x02, 1, 1024, 23200, 29200 },   //  3 3 Cerberus
    { 0, 0x17, 1, 1024,  2900, 10600 },   //  4 crows
    { 1, 0x10, 1,    0,  6100,  3600 },   //  5 Yawn
    { 0, 0x00, 0, 3072,  3800,  2700 },   //  6 storeroom again
    { 3, 0x04, 1,    0, 12000, 13000 },   //  7 2 web spinners
    { 3, 0x0C, 1,    0,  2500, 11000 },   //  8 Plant 42
    { 2, 0x09, 1,    0,  4100, 26800 },   //  9 Hunters
    { 2, 0x0C, 1, 1024, 10800, 13000 },   // 10 Black Tiger
    { 2, 0x0E, 0, 3072,  4600,  2500 },   // 11 underground save room
    { 4, 0x09, 1, 1024,  3600,  2700 },   // 12 zombies and zombie Wesker
    { 4, 0x0F, 1, 1024, 12600, 20560 },   // 13 2 Chimeras
    { 4, 0x10, 1, 1024, 22000, 16500 },   // 14 2 Chimeras
    { 4, 0x13, 1, 1024,  4700, 25500 },   // 15 the gold Tyrant
};
#define BATTLE_LAST_ROOM 15

// Leaving a fighting room: the door record's bytes the Saturn keeps for it
// (0x6095950, five a room): the animation's direction variable (record
// +0x08), its sound (+0x09), the animation itself (+0x0A, the .dor file:
// 0x15 ELE04, the lift going down after room 2, 0x1E DOOR03K, 0x07 DOOR07,
// 0x20 DOOR06K, 0x08 DOOR08, 0x0B DOOR11, 0x0D DOOR13), the entry camera
// and its flags (+0x0B).
static const unsigned char s_battleExit[16][5] = {
    { 0, 0, 0, 0, 0 },    { 0, 0, 0, 0, 0 },       { 1, 6, 0x15, 0, 0x40 }, { 2, 0, 0x1e, 5, 0 },
    { 2, 0, 0x07, 1, 0 }, { 0, 0, 0x00, 4, 0 },    { 0, 0, 0, 0, 0 },       { 3, 0, 0x20, 5, 0 },
    { 0, 1, 0x08, 0, 0 }, { 0x0b, 1, 0x08, 0, 0 }, { 0, 1, 0x08, 0, 0 },    { 0, 0, 0, 0, 0 },
    { 0x0b, 1, 0x0b, 3, 0 }, { 0, 1, 0x0b, 3, 0 }, { 0x0a, 0x0c, 0x0d, 0, 0x40 }, { 0, 0, 0, 0, 0 },
};

// Each character's kit, put in the item box: {item, count} pairs ending in
// 0 (0x6088660 Chris, 0x6088677 Jill).
static const unsigned char s_kitChris[] = {
    ITEM_KNIFE, 0, ITEM_BERETTA, 15, ITEM_SHOTGUN, 7, ITEM_COLT_PYTHON_MAG, 6,
    ITEM_CLIP, 75, ITEM_SHELLS, 49, ITEM_MAGNUM_ROUNDS, 48,
    ITEM_FIRST_AID_SPRAY, 1, ITEM_FIRST_AID_SPRAY, 1, ITEM_FIRST_AID_SPRAY, 1, ITEM_FIRST_AID_SPRAY, 1, 0,
};
static const unsigned char s_kitJill[] = {
    ITEM_KNIFE, 0, ITEM_BERETTA, 15, ITEM_SHOTGUN, 7, ITEM_COLT_PYTHON_MAG, 6,
    ITEM_BAZOOKA_EXPLOSIVE, 0, ITEM_CLIP, 75, ITEM_SHELLS, 35, ITEM_MAGNUM_ROUNDS, 36,
    ITEM_EXPLOSIVE_ROUNDS, 6, ITEM_ACID_ROUNDS, 6, ITEM_FLAME_ROUNDS, 6,
    ITEM_FIRST_AID_SPRAY, 1, ITEM_FIRST_AID_SPRAY, 1, ITEM_FIRST_AID_SPRAY, 1, ITEM_FIRST_AID_SPRAY, 1,
    ITEM_FIRST_AID_SPRAY, 1, 0,
};

// Where the room stands (GAME5 0x6088840, state at 0x60a67a4):
//  0 fighting (or resting);
//  1 cleared - "STAGE CLEAR!" on screen for s_clearTimer more updates;
//  2 fading to black, then 3 the door requested;
//  after the last room, 4 a pause, 5 the room fading out behind the player,
//  6 the camera's turn around the player (battle_showcase_*), 7 done.
static unsigned char s_clearState = 0;
static int           s_clearTimer = 0;
static int           s_fadeLevel = 0;       // 0..255 black over the room
static int           s_roomUpdates = 0;     // updates since the room came up
static short         s_clearHealth = 0;     // the player's health when the room was cleared
static unsigned char s_doorRecord[0x18];

// The words over black as a battle game loads, in place of the story's
// "They have escaped into the mansion..." (Saturn, battle game start).
static constexpr auto s_battleIntro =
    STR("\\s\\nYou must defeat\\nall the enemies\\pT\\s\\nand enter into the\\nmysterious zone.\\dT");

// display_game_loading_message: the battle game's words, or false for the
// game's own.
bool Battle_LoadingMessage(void)
{
    if (g_battleMode == 0 || (g_main_state_flags & MSF_CONTINUE_GAME) != 0) return false;
    set_message_display(0x5b, 0);
    g_MessagePtr = (unsigned char*)s_battleIntro.bytes;
    return true;
}

// A new battle game: kit in the item box, empty hands, room 1. Called by
// InitializeGame after the new game's own setup (InitPlayerData).
void Battle_NewGame(void)
{
    g_arrangeMode = 0;
    g_battleRoom = 1;
    g_battleTime = 0;
    s_clearState = 0;
    s_roomUpdates = 0;
    // Jill's eight slots run on past the six of g_ItemsSlots, as in
    // SetInitialItems.
    ItemSlot* hands = g_ItemsSlots;
    const int slots = ((g_playerEntity.id & 3) == CHAR_JILL) ? 8 : 6;
    for (int i = 0; i < slots; i++) {
        hands[i].Id = 0;
        hands[i].qty = 0;
    }
    g_ItemSlotsBitmask = 0;
    g_TotalHeldItems = 0;
    memset(g_itemboxSlots, 0, sizeof(g_itemboxSlots));
    const unsigned char* kit = ((g_playerEntity.id & 3) == CHAR_JILL) ? s_kitJill : s_kitChris;
    for (int slot = 0; kit[slot * 2] != 0 && slot < 48; slot++) {
        g_itemboxSlots[slot].Id = kit[slot * 2];
        g_itemboxSlots[slot].qty = kit[slot * 2 + 1];
    }
    const BattleRoom& room = s_battleRooms[1];
    g_stageId = room.stage;
    g_roomId = room.room;
    g_playerEntity.position.x = (short)room.x;
    g_playerEntity.position.z = (short)room.z;
    g_playerEntity.directionAngle = (short)room.angle;
}

// LoadRoomRdt: the battle room's file in place of the PC room's.
bool Battle_RoomFile(char* path, size_t size)
{
    if (g_battleMode == 0 || g_battleRoom == 0 || g_battleRoom > BATTLE_LAST_ROOM) return false;
    snprintf(path, size, "%sbattle\\room80%x0.rdp", GAME_DATA_ROOT, g_battleRoom);
    return true;
}

// room_transition_load: a door's destination in a battle room is a battle
// room's number. Turn it into the PC room that room is played as.
unsigned char Battle_DoorDest(unsigned char dest)
{
    if (g_battleMode == 0) return dest;
    const unsigned char next = (unsigned char)(dest & 0x1F);
    if (next == 0 || next > BATTLE_LAST_ROOM) return dest;
    g_battleRoom = next;
    s_clearState = 0;
    s_roomUpdates = 0;
    const BattleRoom& room = s_battleRooms[next];
    if (room.stage == g_stageId) return room.room;
    return (unsigned char)(((room.stage + 1) << 5) | room.room);
}

// Is this enemy one the room must lose before the way on opens? The Plant
// 42's roots, the spider web and the lab's computer arms never die.
static bool battle_enemy_counts(const Entity* e)
{
    if ((e->status_flags & 1) == 0) return false;
    switch (e->id) {
    case 14: case 19: case 20: case 21: return false;
    default: return e->id < 0x20;
    }
}

// The Saturn's words on clearing a room, in the game's message font.
static constexpr auto s_stageClear = STR("STAGE CLEAR!");

static void battle_request_door(void)
{
    const unsigned char next = (unsigned char)(g_battleRoom + 1);
    const unsigned char* exit = s_battleExit[g_battleRoom];
    const BattleRoom& to = s_battleRooms[next];
    memset(s_doorRecord, 0, sizeof(s_doorRecord));
    s_doorRecord[0x08] = exit[0];                          // the animation's direction
    s_doorRecord[0x09] = exit[1];                          // its sound
    s_doorRecord[0x0A] = exit[2];                          // the animation (.dor)
    s_doorRecord[0x0B] = (unsigned char)((exit[3] & 0x3F) | (exit[4] & 0x40));
    s_doorRecord[0x0D] = next;                             // Battle_DoorDest maps it
    s_doorRecord[0x0E] = (unsigned char)to.x;
    s_doorRecord[0x0F] = (unsigned char)(to.x >> 8);
    s_doorRecord[0x12] = (unsigned char)to.z;
    s_doorRecord[0x13] = (unsigned char)(to.z >> 8);
    s_doorRecord[0x14] = (unsigned char)to.angle;
    s_doorRecord[0x15] = (unsigned char)(to.angle >> 8);
    s_doorRecord[0x16] = 0xFF;                             // no key
    // The door hand-off a door's own action makes (DebugRoomChange_Trigger).
    g_pendingDoorRecord = (int)s_doorRecord;
    g_main_state_flags |= MSF_GAMEPLAY_ACTIVE;
    g_message_flags = 0;
    g_rect.textureId = 0;
    g_rect.x = -160;
    g_rect.y = -120;
    g_rect.w = 320;
    g_rect.h = 240;
    g_rect.r = 0;
    g_rect.g = 0;
    g_rect.b = 0;
    g_openMenuFlag = 1;
    draw_rect(&g_rect, 0, 0);
    Task_sleep(1);
    StMask(0, 0);
}

// The clock, as the Saturn draws it (GAME5 0x60365c8): the game's 8x14
// font (page 30, as PrintText8x14 reads it: a glyph's index is its row
// times 18 plus its column, where message text starts two rows down) in
// its colour 1, at 32,32, from "%02d^%02d=" - the sheet's '^' and '=' are
// an apostrophe and a quotation mark. It stops at 99'59" (0x57E04).
static void battle_draw_clock(void)
{
    const unsigned int seconds = g_battleTime / 60;
    snprintf(PRINT_TEXT_BUFFER, sizeof(PRINT_TEXT_BUFFER), "%02u^%02u=", seconds / 60, seconds % 60);
    PrintText8x14(32, 32, 1, 0);
}

// After the last room the Saturn turns the camera around the player over
// black while its success theme plays (GAME5 0x6088b38, states 3 and 4 of
// 0x6088840), then goes to the results. Its numbers, kept:
//  - from the room camera: its target, and its eye's distance and direction
//    across the floor (its height is dropped: the eye stays level with the
//    target);
//  - each update the target closes a sixteenth of the way on a point 2560
//    above the player's root, the distance a sixty-fourth of the way on
//    1024, and the camera turns 450 - n (65536 to a turn) at update n;
//  - 400 updates (about 1.5 turns, ending on the player's face).
// The target is kept as the Saturn keeps it, with 14 bits of fraction.
static int s_showTarget[3];
static int s_showDistance;
static int s_showYaw;
static int s_showUpdates;

static void battle_showcase_begin(void)
{
    const RDT_Camera* cameras = (const RDT_Camera*)((const char*)g_RdtPointer + sizeof(RDT));
    const RDT_Camera& cam = cameras[g_roomCameraId];
    const double dx = cam.cam_from_x - cam.cam_to_x;
    const double dz = cam.cam_from_z - cam.cam_to_z;
    s_showTarget[0] = cam.cam_to_x << 14;
    s_showTarget[1] = cam.cam_to_y << 14;
    s_showTarget[2] = cam.cam_to_z << 14;
    s_showDistance = (int)sqrt(dx * dx + dz * dz);
    // -slAtan(dx, dz) + 0x4000: the angle whose sine and cosine are the
    // eye's x and z offsets from the target.
    s_showYaw = (int)(atan2(dx, dz) * 32768.0 / 3.14159265358979) & 0xFFFF;
    s_showUpdates = 0;
}

static void battle_showcase_camera(void)
{
    const int* root = (const int*)g_playerEntity.scaMatrixData.localMatrix.t;
    s_showTarget[0] += ((root[0] << 14) - s_showTarget[0]) >> 4;
    s_showTarget[1] += (((root[1] - 2560) << 14) - s_showTarget[1]) >> 4;
    s_showTarget[2] += ((root[2] << 14) - s_showTarget[2]) >> 4;
    const double angle = s_showYaw * 3.14159265358979 / 32768.0;
    int camera[8];
    camera[3] = s_showTarget[0] >> 14;                      // to
    camera[4] = s_showTarget[1] >> 14;
    camera[5] = s_showTarget[2] >> 14;
    camera[0] = camera[3] + (int)(sin(angle) * s_showDistance);     // from
    camera[1] = camera[4];
    camera[2] = camera[5] + (int)(cos(angle) * s_showDistance);
    camera[6] = 0;                                          // roll
    camera[7] = 0;
    MatrixToCamera((MATRIX*)camera);
    s_showYaw = (s_showYaw + 450 - s_showUpdates) & 0xFFFF;
    if (s_showDistance > 0x400) s_showDistance += (0x400 - s_showDistance) >> 6;
}

// The player stands while the run ends.
static void battle_hold_player(void)
{
    g_PlayerPadHeld = 0;
    g_PlayerPadPressed = 0;
    g_button_pressed_id = 0;
    g_PlayerDpadHeld = 0;
    g_PlayerDpadPressed = 0;
}

// While STAGE CLEAR is up the Saturn holds the player (0x6088b0a, every
// update): its health at full - the real figure kept and put back when the
// words go - and bit 0x100 of the message flags cleared, which is what lets
// the player walk and open the menu (game_loop masks the pad without it).
static void battle_hold_cleared_player(void)
{
    g_playerEntity.health = g_playerEntity.maxHealth;
    g_message_flags &= ~0x100;
}

// A room's last spider can still bring out its young after STAGE CLEAR is
// up (a Web Spinner killed while hanging dangles on its thread for two
// seconds, then releases them: WebSpinner.cpp, ws_web_shoot_b) - and they
// bit a player the clear holds still. They are not in the enemy list the
// clear counts. Once the room is cleared, a spider still dangling lies
// still instead, and young already out are spent (status 0: ws_update_webs
// no longer moves them or lets them bite).
static void battle_calm_spiders(void)
{
    for (int i = 0; i < 30; i++) {
        unsigned char* e = (unsigned char*)&g_EnemiesList[i];
        const Entity* ent = &g_EnemiesList[i];
        if ((ent->status_flags & 1) == 0 || ent->id != 3 || e[0x84] != 3) continue;
        const unsigned char sub = e[0x87];
        if (sub == 4 || sub == 5) {
            e[0x87] = 3;                                    // the body lies still
            e[0x8A] &= (unsigned char)~3;                   // (bit 0 would send it back to 4)
        } else if (sub == 6 && ent->scd_target_ptr != 0) {
            const int young = ((e[0x8A] >> 2) & 0xFE) + 4;
            unsigned char* web = (unsigned char*)(uintptr_t)ent->scd_target_ptr;
            for (int k = 0; k < young; k++) web[k * 0x18C] = 0;
        }
    }
}

// Once an update, from game_loop while the room runs.
void Battle_Update(void)
{
    if (g_battleMode == 0 || g_battleRoom == 0) return;
    if ((g_main_state_flags & MSF_PLAYER_DEAD) == 0 && g_openMenuFlag == 0) {
        if (s_clearState == 0) {                            // stopped by STAGE CLEAR
            g_battleTime += 2;                              // 30 updates a second
            if (g_battleTime > 0x57E03) g_battleTime = 0x57E04;
        }
        s_roomUpdates++;
    }
    if (s_clearState < 4) battle_draw_clock();

    if (!s_battleRooms[g_battleRoom].fight) return;
    switch (s_clearState) {
    case 0: {
        if (s_roomUpdates < 30) return;                     // the room's enemies are up
        for (int i = 0; i < 30; i++) {
            const Entity* e = &g_EnemiesList[i];
            if (battle_enemy_counts(e) && e->health >= 0) return;
        }
        // As the Saturn (0x608889c): the words at once, at 112,112, for 120
        // updates; then a short fade to black and the door, or after the
        // last room its look at the player.
        s_clearState = 1;
        s_clearTimer = 120;
        s_fadeLevel = 0;
        s_clearHealth = g_playerEntity.health > 0 ? g_playerEntity.health : 1;
        battle_hold_cleared_player();
        battle_calm_spiders();
        break;
    }
    case 1:
        PrintFormattedText(112, 112, 0, s_stageClear.bytes);
        battle_calm_spiders();
        if (--s_clearTimer > 0) {
            battle_hold_cleared_player();
            return;
        }
        g_playerEntity.health = s_clearHealth;
        g_message_flags &= ~0x100;
        if (g_battleRoom >= BATTLE_LAST_ROOM) {
            // The run is over: the Saturn stops the room's music, waits 7
            // updates and starts its success theme (the second song of
            // SND/BATTLE.CDP), played once.
            Battle_FinishRun();
            battle_showcase_begin();
            Battle_PlayTrack(NULL, false);
            g_main_state_flags |= MSF_CAMERA_LOCK;
            battle_hold_player();
            s_clearState = 4;
            s_clearTimer = 7;
            return;
        }
        s_clearState = 2;
        return;
    case 2: {
        PrintFormattedText(112, 112, 0, s_stageClear.bytes);
        g_message_flags &= ~0x100;                          // still held until the door
        s_fadeLevel += 26;                                  // about 10 updates
        if (s_fadeLevel > 255) s_fadeLevel = 255;
        RectDrawDesc rect = g_FadingRect;
        rect.textureId = (unsigned int)(2 | 4) << 28;       // the game's black fade
        rect.r = rect.g = rect.b = (unsigned char)s_fadeLevel;
        draw_rect(&rect, 0, 0);
        if (s_fadeLevel < 255) return;
        s_clearState = 3;
        battle_request_door();
        break;
    }
    case 4:
        battle_hold_player();
        if (--s_clearTimer > 0) return;
        Battle_PlayTrack("sat_success", false);
        s_clearState = 5;
        s_clearTimer = 8;
        return;
    case 5: {
        // The room's picture fades out in 8 updates (the Saturn steps its
        // three levels at 0x60a67d0+0xa86.. by 32 down to -256); then its
        // masks go (0x6088d26: every RoomSprEntry's active byte) and its
        // objects.
        battle_hold_player();
        RectDrawDesc rect = g_FadingRect;
        rect.textureId = (unsigned int)(2 | 4) << 28;
        rect.r = rect.g = rect.b = (unsigned char)(255 - (s_clearTimer - 1) * 32);
        draw_rect(&rect, 4000, 1);                          // behind the models
        if (--s_clearTimer > 0) return;
        for (int i = 0; i < 128 && i < (int)g_RdtPointer->sprites_count; i++)
            g_RoomSprEntries[i].active = 0;
        for (int i = 0; i < 9 && i < g_RdtPointer->omodel_slot_count; i++) {
            unsigned char* obj = (unsigned char*)g_omodel_table[i];
            if (obj != NULL) obj[0] &= 0xFE;
        }
        g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_STANDALONE;
        s_clearState = 6;
        return;
    }
    case 6:
        battle_hold_player();
        battle_showcase_camera();
        if (++s_showUpdates <= 0x18F) return;
        // SCORE and RANKING (BattleResults.cpp).
        s_clearState = 7;
        g_main_state_flags &= ~MSF_CAMERA_LOCK;
        g_main_state_flags2 &= MSF2_RESET_KEEP_MASK;
        g_main_state_flags = (g_main_state_flags & ~(MSF_SCREEN_MODE_MASK | MSF_CONTINUE_GAME)) |
                             MSF_SCREEN_STANDALONE;
        Task_chain((void*)battle_results_state);
        return;
    default:
        break;
    }
}

// The room's music. The Saturn's table (0x609accc) holds a music number per
// battle room, which its loader (0x604ca7e) plays as SND/BGMnn.CDP - except
// 0x40, the battle theme (SND/BATTLE.CDP), and 0x34, which in the battle
// stage is BGM34B, its own version of the Tyrant's. The numbers are the
// PC's music groups (g_BgmNameTable), the same rooms' own: 0x0F (rest rooms)
// the save room's music, PC Bgm_31; 0x06 (Yawn) Bgm_08; 0x27 (Plant 42) and
// 0x23 (Black Tiger) Bgm_23 - BGM27.CDP and BGM23.CDP are the same file;
// 0x34 the Tyrant's, Bgm_24 - which the Saturn plays through once and
// then loops from its fight section: bgm_24_battle.wav, made by
// saturn/battle_music.py --tyrant from the PC's two parts (bgm_24a then
// bgm_24b), does the same. The Saturn's own recordings are sat_*.wav in
// Sound/ when the owner has put them on the disc; failing that the PC's
// track, or failing everything the PC room's own music (SoundSystem.cpp).
// Extreme Battle's rooms play its one track the same way.
const char* const* Battle_RoomMusic(void)
{
    static const char* const rest[]    = { "sat_bgm0f", "Bgm_31", NULL };
    static const char* const fight[]   = { "sat_battle", NULL };
    static const char* const yawn[]    = { "sat_bgm06", "Bgm_08", NULL };
    static const char* const monster[] = { "sat_bgm23", "Bgm_23", NULL };
    static const char* const tyrant[]  = { "sat_bgm34b", "bgm_24_battle", "Bgm_24", NULL };
    // Extreme Battle (ExtremeBattle.cpp): its own music in every room -
    // ex_battle.wav, the prototype of Yawn's theme (saturn/battle_music.py
    // --extreme, from the owner's recording) - but a boss's room plays the
    // boss's theme: Black Tiger (3-0C) and Plant 42 (4-0C) Bgm_23, Yawn in
    // the lesson room (7-0C) Bgm_08, the main hall once its Tyrant is coming
    // the Tyrant's. Without ex_battle.wav the rooms' own music.
    static const char* const extreme[] = { "ex_battle", NULL };
    if (g_extremeBattle != 0) {
        if (g_roomId == 0x0C && (g_stageId == 2 || g_stageId == 3)) return monster;
        if (g_roomId == 0x0C && g_stageId == 6) return yawn;
        if (Extreme_HallTyrantComing()) return tyrant;
        return extreme;
    }
    // Master of Knifing: Deadly Silence's two fight tracks (0x20b6314;
    // tools/ds/knife_music.py)
    if (g_knifeMode != 0) {
        static const char* const knife[]      = { "kf_fight", NULL };
        static const char* const knifeFinal[] = { "kf_final", NULL };
        return (g_knifeMode == 1 && g_knifeStage >= 5) ? knifeFinal : knife;
    }
    if (g_battleMode == 0 || g_battleRoom == 0 || g_battleRoom > BATTLE_LAST_ROOM) return NULL;
    switch (g_battleRoom) {
    case 1: case 6: case 11: return rest;
    case 5:  return yawn;
    case 8: case 10: return monster;
    case 15: return tyrant;
    default: return fight;
    }
}

// Room 12's first enemy is zombie Wesker: the Saturn loads em1017 for it,
// then keeps it a naked zombie in behaviour 9 (GAME5 0x603c9e8).
bool Battle_IsWesker(const Entity* e, int ordinal)
{
    return g_battleMode != 0 && g_battleRoom == 12 && ordinal == 0 && e->id == 1;
}

// Room 15's gold Tyrant (GAME5 0x603bd0a): its palette moved red +4, green
// +3, blue -5 (of 31), and 700 health. The port makes the room a two-Tyrant
// fight (Tyrant.cpp, the Saturn story's second Tyrant): an ordinary one in
// slot 0, the gold one in slot 1, which battle.py adds to the room.
bool Battle_IsGoldTyrant(const Entity* e)
{
    return g_battleMode != 0 && g_battleRoom == 15 && e == &g_EnemiesList[1];
}

// Room 15's camera 5 draws no room objects (the Saturn's 0x6055CBA, its
// object loop in the lab).
bool Battle_HidesRoomObjects(void)
{
    return g_battleMode != 0 && g_battleRoom == 15 && g_roomCameraId == 5;
}

#endif // RE1DC_DIRECT_OPENING_TEST
