// RoomInit.cpp - Room initialization (decompiled from Ghidra)
#include "../Globals.h"
#include "../marni/MarniSystem.h"
#include "../marni/PSXTexture.h"
#include "FileLoader.h"
#include "SpriteRenderer.h"
#include "../system/AssetPath.h"
#include "PrintText.h"
#include <cstdio>
#ifdef RE1DC_DIRECT_OPENING_TEST
#include <cstring>
#include "../platform/platform.h"
#endif

// Forward declarations for helpers defined in other files
extern void SetupCharacterData(void);
extern void LoadSoundBank(int, void*);
extern void load_character_sfx(unsigned char);

extern void Object_DeleteAll(int);
extern void object_delete_00442170(int category);
extern void texture_queue_reset(void);
extern void Flg_on(int baseAddr, unsigned int bitIndex);

// Room sub-functions (see Globals.h for the full set)
extern void room_events_check(void);
extern void load_room_bg(void);
extern void load_room_bg_masks(void);
extern void check_camera_switch(int param);
extern void display_room_camera_bg(void);
extern void Room_SetupCollisionCallbacks(void);
extern void Room_LoadEnemySoundBanks(void);

// Entity model loading functions from EntityModelLoader.cpp
extern void LoadEntityEMD(Entity* em, unsigned char entity_id);
extern void Entity_SetJoints(Entity* em, unsigned int param2);
extern void InitAnimStructure(void* animHeaderValue);
extern unsigned int SetupJointStructures(unsigned int param1);

// SCD script runner
extern void run_command_functions(unsigned char* scd_opcodes);

// Texture helpers defined elsewhere
extern void delete_texture_set_secondary(unsigned char);
extern void TexturePage_DeleteSet(unsigned char);

#ifdef RE1DC_DIRECT_OPENING_TEST
// Port addition. The PC rewrote two of the crow gallery's messages (rooms
// 117/617, both characters): the big painting's title, "All living things
// are destined to die", and the last painting's, "A picture of people
// mourning for the dead". The PlayStation, the Saturn and the Director's Cut
// keep the original pair, below in the game's text encoding as their room
// files hold it (message 4 and 0xB). Original games use these; Arrange games
// read the Director's Cut's room (ARRANGE/FILES.TXT), which shows its own
// "From cradle to grave." and "The end of life." instead.
static unsigned char s_crowTitlePs1[] = {   // The title is "Give Me Peaceful Sleep".
    0x04,0x02,0x30,0x44,0x41,0x00,0x50,0x45,0x50,0x48,0x41,0x00,0x45,0x4f,0x00,0x78,
    0x23,0x45,0x52,0x41,0x00,0x29,0x41,0x02,0x2c,0x41,0x3d,0x3f,0x41,0x42,0x51,0x48,
    0x00,0x2f,0x48,0x41,0x41,0x4c,0x19,0x79,0x04,0x02,0x01,0x00,
};
static unsigned char s_crowMessagePs1[] = { // There's a message. "Give me the peace of death,
                                            // and I'll give you the joy of life..."
    0x04,0x02,0x02,0x30,0x44,0x41,0x4e,0x41,0x3a,0x4f,0x00,0x3d,0x00,0x49,0x41,0x4f,
    0x4f,0x3d,0x43,0x41,0x79,0x03,0x00,0x78,0x23,0x45,0x52,0x41,0x00,0x49,0x41,0x00,
    0x50,0x44,0x41,0x00,0x4c,0x41,0x3d,0x3f,0x41,0x00,0x4b,0x42,0x02,0x40,0x41,0x3d,
    0x50,0x44,0x18,0x00,0x3d,0x4a,0x40,0x00,0x25,0x3a,0x48,0x48,0x00,0x43,0x45,0x52,
    0x41,0x00,0x55,0x4b,0x51,0x03,0x00,0x02,0x50,0x44,0x41,0x00,0x46,0x4b,0x55,0x00,
    0x4b,0x42,0x00,0x48,0x45,0x42,0x41,0x79,0x79,0x79,0x19,0x04,0x02,0x01,0x00,
};

// The Director's Cut's own pair (messages 0xD and 0xE of its room, which
// Arrange plays) reads 'The picture is entitled. "From cradle to grave."';
// these are the same without the full stop after "entitled".
static unsigned char s_crowCradleTidy[] = { // The picture is entitled "From cradle to grave."
    0x04,0x02,0x30,0x44,0x41,0x00,0x4c,0x45,0x3f,0x50,0x51,0x4e,0x41,0x00,0x45,0x4f,
    0x00,0x41,0x4a,0x50,0x45,0x50,0x48,0x41,0x40,0x02,0x78,0x22,0x4e,0x4b,0x49,0x00,
    0x3f,0x4e,0x3d,0x40,0x48,0x41,0x00,0x50,0x4b,0x00,0x43,0x4e,0x3d,0x52,0x41,0x79,
    0x19,0x04,0x02,0x01,0x00,
};
static unsigned char s_crowEndTidy[] = {    // The picture is entitled "The end of life."
    0x04,0x02,0x30,0x44,0x41,0x00,0x4c,0x45,0x3f,0x50,0x51,0x4e,0x41,0x00,0x45,0x4f,
    0x00,0x41,0x4a,0x50,0x45,0x50,0x48,0x41,0x40,0x02,0x78,0x30,0x44,0x41,0x00,0x41,
    0x4a,0x40,0x00,0x4b,0x42,0x00,0x48,0x45,0x42,0x41,0x79,0x19,0x04,0x02,0x01,0x00,
};

static unsigned char* crow_gallery_message(unsigned int index)
{
    if (g_battleMode != 0) return NULL;
    if (g_roomId != 0x17 || (g_stageId != 0 && g_stageId != 5)) return NULL;
    if (g_arrangeMode != 0) {
        if (index == 0x0D) return s_crowCradleTidy;
        if (index == 0x0E) return s_crowEndTidy;
        return NULL;
    }
    if (index == 0x04) return s_crowTitlePs1;
    if (index == 0x0B) return s_crowMessagePs1;
    return NULL;
}
#endif

#ifdef RE1DC_DIRECT_OPENING_TEST
// Port addition: a message of the port's own, shown through
// set_message_display in place of the one its id names (once).
static const unsigned char* s_messageOverride = NULL;

// Game Options' DISCARD TYPE: what happens to an item that is no longer
// needed - in RE1, a key that has opened its last door.
// The original (ORIGINAL) opens the status screen on the key's model and asks
// there, leaving the player in the inventory (use_room_action_item and
// handle_message_post_action set MSF_MENU_MODE_KEY_DEPLETED). ASK puts the same
// question in the room, over the paused game, as Resident Evil 2 and 3 do: it
// is the original's own message (global 7, "This key is useless now.
// Discard?"), whose yes carries the discard action itself (post-action 10/2,
// handle_message_post_action), so a yes removes the key exactly as the
// original's does. AUTO discards it and says so. Returns false to leave it to
// the original.
static constexpr auto s_usedUpDiscarded = STR("You discarded\\nthe \\i.");

bool Re1DcDiscardUsedUp(void)
{
    if (g_gameOptions.discardType == 0 || g_battleMode != 0) return false;
    if ((g_menu_choice_id & 0x80) != 0) return false;   // a message is still up
    if (g_gameOptions.discardType == 1) {
        set_message_display(0xC7, g_PauseGameInMsgFlag);
        return true;
    }
    unsigned char* slots = (unsigned char*)g_ItemSlotsPointer;
    unsigned char slot = 0;
    while (slots[slot * 2] != g_selectedItemId) slot++;
    slots[slot * 2] = 0;
    rearrange_item_slots();
    if (GetAssetVersion() == 0) {               // the line is in the USA font
        s_messageOverride = (const unsigned char*)s_usedUpDiscarded.bytes;
        set_message_display(0xC3, g_PauseGameInMsgFlag);
        s_messageOverride = NULL;
    }
    return true;
}
#endif

#ifdef RE1DC_DIRECT_OPENING_TEST
// REBIRTH MODE: the room's messages close when Deadly Silence closes them.
// A scene's 0xF7 waits on the message as well as the voice line, so the close
// is part of the scene's timing; the DS's comes from its text's own codes
// (its message machine 0x2092b2c / 0x20927b0, Research/DS_Rebirth/
// DS_EVENTS.md "Message close times"). REBIRTH/MTsrrp.BIN, from
// dreamcast/tools/ds/rebirth_message_times.py: 'RBMT', u8 our room's message
// count, u8 0, u16 0, u32 FNV-1a of the room's message offset table; per
// message a u16: 0 ours, 1..0x7FFF the update (from the one it is set in, 0)
// the DS closes it at, 0x8000 | K: wait for a press, close K updates after it.
// Read at the room's start into a small table (no heap); dropped when the
// room's offset table is not the one it was made from (another room file).
// Rendering.cpp (UpdateMessageDisplay) does the closing.
static unsigned short s_rbMsgTimes[64];
static int s_rbMsgCount = 0;
extern unsigned short g_rebirthMsgClose;    // Rendering.cpp: this message's entry, 0 none

void Rebirth_MessageRoom(void)
{
    s_rbMsgCount = 0;
    g_rebirthMsgClose = 0;
    if (!Rebirth_Active() || g_knifeMode != 0 || g_RdtPointer == NULL || g_RdtPointer->messages == NULL) return;
    const unsigned char* msgs = g_RdtPointer->messages;
    const int count = (msgs[0] | (msgs[1] << 8)) / 2;
    if (count <= 0 || count > 64) return;
    unsigned int hash = 0x811C9DC5u;
    for (int k = 0; k < count * 2; k++) hash = (hash ^ msgs[k]) * 0x01000193u;
    static unsigned char buf[12 + 64 * 2];
    char path[64];
    sprintf(path, GAME_DATA_ROOT "rebirth\\mt%x%02x%d.bin", (unsigned int)(unsigned char)g_stageId,
            (unsigned int)(unsigned char)g_roomId, (g_main_state_flags & MSF_CHAR_VARIANT) ? 1 : 0);
    char resolved[260];
    const char* file = ResolveAssetRoot(path, resolved, sizeof(resolved));
    const size_t size = plat_file_read_into(file, buf, sizeof(buf));
    if (size == (size_t)-1 || size < 12 || memcmp(buf, "RBMT", 4) != 0) return;
    const unsigned int fileHash = buf[8] | (buf[9] << 8) | (buf[10] << 16) | ((unsigned int)buf[11] << 24);
    if (buf[4] != count || fileHash != hash || size < (size_t)(12 + count * 2)) return;
    for (int k = 0; k < count; k++) s_rbMsgTimes[k] = (unsigned short)(buf[12 + 2 * k] | (buf[13 + 2 * k] << 8));
    s_rbMsgCount = count;
}
#endif

// ============================================================================
// set_message_display (0x00455670)
// Sets up message display state. Called when the game needs to show a text
// message (loading screens, item descriptions, door prompts, etc.).
//
// msg_id: Message identifier
//   - bit 7 (0x80): speed up flag
//   - bit 6 (0x40): if set, use global_messages table; if clear, use RDT messages
//   - bits 0-5: message index within the table
// pause_game: if non-zero, pause game flags during message display
//
// Returns: 0 = message display started, 1 = already displaying (rejected)
// ============================================================================
unsigned int set_message_display(unsigned short msg_id, unsigned short pause_game)
{
    short screenY;

    if ((g_menu_choice_id & 0x80) != 0) {
        return 1;
    }

    g_menu_choice_id = 0x80;

    g_messageFlagsBackup = g_message_flags;
    g_PauseGameInMsgFlag = pause_game;
    g_message_flags = g_message_flags & ~pause_game;
#ifdef RE1DC_DIRECT_OPENING_TEST
    unsigned short rbMsgClose = 0;
#endif

    if ((msg_id & 0x40) == 0) {
        // Room-specific message from RDT data
        // messages pointer at RDT+0x74 points to a message table:
        //   [offset_table: uint16[msg_count]] followed by [message_data...]
        if (g_RdtPointer != NULL && g_RdtPointer->messages != NULL) {
            unsigned char* msgBase = g_RdtPointer->messages;
            unsigned short offset = *(unsigned short*)(msgBase + (msg_id & 0x3F) * 2);
            g_MessagePtr = msgBase + offset;
#ifdef RE1DC_DIRECT_OPENING_TEST
            // Port addition: the crow gallery's two clues in the PlayStation's
            // words in an Original game, and the Director's Cut's tidied in
            // an Arrange game.
            unsigned char* crow = crow_gallery_message(msg_id & 0x3F);
            if (crow != NULL) g_MessagePtr = crow;
            // REBIRTH MODE: a message a puzzle brought (RebirthPuzzle.cpp)
            extern const unsigned char* Rebirth_PuzzleMessage(int index);
            const unsigned char* puzzle = Rebirth_PuzzleMessage(msg_id & 0x3F);
            if (puzzle != NULL) g_MessagePtr = (unsigned char*)puzzle;
            // REBIRTH MODE: when the DS closes this one (Rebirth_MessageRoom)
            if (crow == NULL && puzzle == NULL && s_messageOverride == NULL &&
                (int)(msg_id & 0x3F) < s_rbMsgCount && Rebirth_Active())
                rbMsgClose = s_rbMsgTimes[msg_id & 0x3F];
#endif
        }
    } else {
        // Global message from the global_messages lookup table. The Japanese
        // release keeps its own copy of the table (Biohazard.exe 0x004cde58,
        // its set_message_display at 0x00491980), so the region that owns the
        // asset tree owns the text too — the JPN glyph encoding only makes
        // sense against data\FONT.TIM.
        if (GetAssetVersion() != 0) {
            g_MessagePtr = global_messages_jpn[msg_id & 0x3F];
        } else {
            g_MessagePtr = global_messages[msg_id & 0x3F];
        }
    }

#ifdef RE1DC_DIRECT_OPENING_TEST
    if (s_messageOverride != NULL) g_MessagePtr = (unsigned char*)s_messageOverride;
#endif
    g_MessageStateCounter = 0;
#ifdef RE1DC_DIRECT_OPENING_TEST
    extern void Rebirth_MessageSet(unsigned short entry);     // Rendering.cpp
    Rebirth_MessageSet(rbMsgClose);
#endif

    if ((g_main_state_flags & MSF_MENU_BYTE) == 0) {
        screenY = 181;
    } else {
        screenY = 186;
    }

#ifdef RE1DC_DIRECT_OPENING_TEST
    {
        // REBIRTH MODE's inventory: the DS's text box is lower (MainMenu.cpp)
        extern bool RebirthInv_Shown(void);
        if (screenY == 186 && RebirthInv_Shown()) screenY = 195;
    }
#endif
    g_MessageScreenY = screenY - (short)g_ScreenOffsetY;
    g_lastScanCodeOrMsgID = (DWORD)msg_id;
    g_MessageSpeedUpFlag = (unsigned char)(msg_id & 0x80);

    return 0;
}

// ============================================================================
// set_item_description_message (0x00455730)
// The item viewer's own message setter: shows the examine description of the
// item whose 3D model is on screen. Unlike set_message_display() the index is
// a plain index into g_ItemDescriptions (itemId - 1) - no 0x40 table-select
// bit, no RDT lookup - the speed-up flag is always on, and the text is placed
// at the item viewer's line (0xba) instead of the room dialogue line.
//
// descIndex: index into g_ItemDescriptions (item id - 1)
// pauseGame: flags to clear in g_message_flags while the text is up
//
// Returns: 0 = message display started, 1 = rejected (already displaying)
// ============================================================================
unsigned int set_item_description_message(unsigned short descIndex, unsigned short pauseGame)
{
    if ((g_menu_choice_id & 0x80) != 0) {
        return 1;
    }

    // The Japanese release keeps its own description table (0x004c9370, read
    // by its set_item_description_message at 0x00491a40).
    unsigned char** descriptions = (GetAssetVersion() != 0) ? g_ItemDescriptionsJpn
                                                            : g_ItemDescriptions;

    // The original indexes the table unchecked; the entries past the last item
    // are the zero padding that follows it, so an out-of-range id would set a
    // NULL g_MessagePtr and fault in UpdateMessageDisplay. Refuse instead.
    if (descIndex >= (sizeof(g_ItemDescriptions) / sizeof(g_ItemDescriptions[0])) ||
        descriptions[descIndex] == NULL) {
        return 1;
    }

    g_menu_choice_id = 0x80;

    g_messageFlagsBackup = g_message_flags;
    g_PauseGameInMsgFlag = pauseGame;
    g_message_flags = g_message_flags & ~pauseGame;

    g_MessageStateCounter = 0;
#ifdef RE1DC_DIRECT_OPENING_TEST
    extern void Rebirth_MessageSet(unsigned short entry);     // Rendering.cpp: not a room message
    Rebirth_MessageSet(0);
#endif
    g_MessageSpeedUpFlag = 0x80;
    g_lastScanCodeOrMsgID = (DWORD)descIndex;
    g_MessagePtr = descriptions[descIndex];
    g_MessageScreenY = 0xba - (short)g_ScreenOffsetY;
#ifdef RE1DC_DIRECT_OPENING_TEST
    {
        extern bool RebirthInv_Shown(void);
        if (RebirthInv_Shown()) g_MessageScreenY += 9;
    }
#endif

    return 0;
}

// ============================================================================
// display_game_loading_message (0x00481930)
// Task function: displays the appropriate loading message based on game state.
// Runs as a parallel task during InitializeGame.
//
// Message IDs (bit 6 set = global message table):
//   0x5B = "New game" / initial loading message
//   0x5C = "Loading game" / loading saved game message
//   0x5D = "Soft reset" / attract mode transition message
// ============================================================================
void display_game_loading_message(void)
{
    if ( (g_main_state_flags2 & MSF2_ATTRACT_DEMO) != 0 ) {
        set_message_display(0x5d, 0);
        Task_exit();
    }
    if ( (g_main_state_flags & MSF_CONTINUE_GAME) != 0 ) {
        set_message_display(0x5c, 0);
        Task_exit();
    }
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: Master of Knifing goes straight in, no words (the DS);
    // the Battle Game has its own (BattleMode.cpp).
    if (g_knifeMode != 0) Task_exit();
    if (Battle_LoadingMessage()) Task_exit();
    if (Extreme_LoadingMessage()) Task_exit();
#endif
    set_message_display(0x5b, 0);
    Task_exit();
}

// ============================================================================
// init_room (0x00409990)
// Initializes room state: sets up stage data pointer, room relations table,
// animation function pointers, and calls room_set for full room initialization.
// ============================================================================
void init_room(void)
{
    g_AttractMode_RoomCameraId = 0x1f;
    g_BGM_STATE = 0xFF;
    g_loadDataDestPointer = g_DataBuffer;
    g_StageDataPtr = (void*)g_StageVoiceOffsetTable[g_stageId];
    // Set pointer to current stage's 32-room BGM state block (used by update_room_bgm)
    g_RoomBgmStatePtr = &g_roomBgmState[g_stageId * 32];

    set_player_animations_functions();

    g_RdtLoadDataBackup = g_loadDataDestPointer;

    if ( (g_main_state_flags2 & MSF2_ATTRACT_DEMO) != 0 ){
        // 0x004099f6: Force silence for this room's BGM (0xFF = no BGM)
        g_RoomBgmStatePtr[g_roomId] = 0xFF;
    }
    room_set();
}

// ============================================================================
// room_action_table_reset (0x00477f80)
// Makes all 24 room action slots inert and rewinds the tail. It zeroes ONLY
// byte 0 of each slot - the room_check_actions handler index, which the probe
// loops test first - so the other 11 bytes still hold the previous room's
// values until a door_set / room_action_set / item_model_set overwrites them.
// Called on room load, before the room's init SCD rebuilds the table.
// ============================================================================
void room_action_table_reset(void) {
    unsigned char* p = g_RoomActionTable;
    do {
        *p = 0;
        p += 12;
    } while (p < g_RoomActionTable + 288);
    g_RoomActionTail = g_RoomActionTable;
}

// ============================================================================
// room_set_visited_flag (0x00488570)
// Sets the visited flag for the current room in the room flags bitfield.
// Uses g_StageRoomFlagOffset[stageId % 5] + roomId as the bit index.
// ============================================================================
void room_set_visited_flag(unsigned char stageId, unsigned char roomId) {
    Flg_on((int)g_RoomFlags, (unsigned int)g_StageRoomFlagOffset[stageId % 5] + roomId);
}

// ============================================================================
// room_state_reset (0x00475700)
// Resets room state: clears SCD system flags word 1, the used-item id, the
// event-item id and g_fwdPosActionId. Called from room_set and game_loop. Note:
// room_set also clears SysFlags word 0.
//
// Original (00475700):
//   XOR EAX,EAX
//   MOV [0x00be9833],AL    <- g_pickedItemId (event item id) = 0
//   MOV [0x00be9832],AL    <- g_usedItemId                = 0
//   MOV [0x00be41cc],EAX   <- g_SysFlags[1]               = 0
//   MOV [0x00be9830],EAX   <- g_fwdPosActionId            = 0
// The port previously omitted the first two clears, so g_usedItemId stayed set
// after any item use (menu "use", use_room_action_item) and the room SCD's
// obj10_test item-use dispatch kept firing on later frames - in room10f1 the
// piano cutscene re-triggered every frame instead of playing once.
// ============================================================================
void room_state_reset(void) {
    g_pickedItemId = 0;
    g_usedItemId = 0;
    g_SysFlags[1] = 0;
    g_fwdPosActionId = 0;
}

// ============================================================================
// lab_slides_reset (0x0042a020)
// Resets lab slides function index and state to zero.
// ============================================================================
void lab_slides_reset(void) {
    g_labSlidesFuncIndex = 0;
    g_labSlidesState = 0;
}

// ============================================================================
// room_set (0x00477720)
// Full room initialization: deletes old textures/objects, loads RDT, sets up
// enemies, cameras, collision, sound, BGM, events, and player state.
// ============================================================================
void room_set(void)
{
    Entity* pPrevEntity;
    unsigned int i;
#ifdef RE1DC_DIRECT_OPENING_TEST
    g_Re1DcDoing = "CHANGING ROOM";     // the crash screen (Globals.h)
    g_Re1DcDoingWhich = "";
#endif

    // 0x00477720: g_AttractModeIdleTimer = 1
    g_AttractModeIdleTimer = 1;

#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: the Director's Cut's Arrange bit, which Arrange room
    // scripts test to choose their enemies (selector 0x2E of bank 5). Its
    // program sets it from the game mode at the start of a game; here it
    // follows g_arrangeMode at every room, so loaded saves and resets agree.
    if (g_arrangeMode != 0) g_main_state_flags2 |= MSF2_ARRANGE;
    else g_main_state_flags2 &= ~MSF2_ARRANGE;
    Re1DcApplyArrangeItems();
#endif

    printf("room_set start\n");

    // Delete secondary texture sets 0x17-0x1d
    delete_texture_set_secondary(0x1d);
    delete_texture_set_secondary(0x1c);
    delete_texture_set_secondary(0x1b);
    delete_texture_set_secondary(0x1a);
    delete_texture_set_secondary(0x19);
    delete_texture_set_secondary(0x18);
    delete_texture_set_secondary(0x17);

    // Delete main texture sets 0x30, 0x2e
    TexturePage_DeleteSet(0x30);
    TexturePage_DeleteSet(0x2e);

    printf("sprite delete end\n");

    // Delete objects (category 1)
    object_delete_00442170(1);
    Object_DeleteAll(1);

    printf("object delete end\n");

    // 0x0047780d: Clear lower nibble of main state flags and input flags
    g_main_state_flags &= ~MSF_ROOM_RESET_MASK;
    g_main_state_flags2 &= ~MSF2_ROOM_RESET_MASK;

    // 0x0047782e: Restore g_loadDataDestPointer from backup
    g_loadDataDestPointer = g_RdtLoadDataBackup;

    // 0x00477833: Reset texture queue
    texture_queue_reset();

    // 0x00477838: Reset the room action table
    room_action_table_reset();

    // 0x0047783d: Zero SCD system flags (flag bank 4, both DWORDs)
    g_SysFlags[0] = 0;
    g_SysFlags[1] = 0;

    // 0x0047785b: Clear SCD event active flags (8 entries)
    for (int j = 0; j < 8; j++) {
        g_ScdEventTable[j].active = 0;
    }

    // 0x00477879: Clear bit 0x100000 of g_main_state_flags
    g_main_state_flags &= ~MSF_CAMERA_LOCK;

    // 0x0047788d: Reset player entity fields
    g_playerEntity.unk_e0 = 0;
    g_playerEntity.healthStatusFlags &= 0xbf;

    // 0x004778a1: Set room visited flag
    room_set_visited_flag(g_stageId, g_roomId);

    // 0x004778b8: g_specialRoomLightState = 0xffff
    g_SpecialRoomLightState = 0xffff;

    // 0x004778bd: Reset room state counters
    room_state_reset();

    // 0x004778d2: Clear saved texture bank ID (low byte = validity flag)
    g_SavedTextureBankID &= 0xff00;

    // 0x004778d7: Reset lab slides state
    lab_slides_reset();

    printf("etc set end\n");

    // 0x00477904: Character model switching logic
    if (g_playerEntity.id != g_CharacterModelId) {
        if ((g_CharacterModelId & 8) == 0) {
            if ((g_CharacterModelId < 4) && (g_playerEntity.id < 4)) {
                g_playerEntity.id = g_CharacterModelId;
                if (g_CharacterModelId == 3) {
                    // 0x004778c6: Switch to Rebecca
                    HEALTH_STATUS_BKP = (unsigned short)g_playerEntity.healthStatusFlags;
                    HEALTH_BKP = g_playerEntity.health;
                    g_playerEntity.health = 88;
                    g_playerEntity.maxHealth = 88;
#ifdef RE1DC_DIRECT_OPENING_TEST
                    // Port addition from the Director's Cut (0x80044344,
                    // SLUS_005.51): Rebecca has 64 in an Arrange game, 140 on
                    // DIFFICULTY EASY (GameOptions.cpp, Re1DcFullHealth).
                    g_playerEntity.health = (short)Re1DcFullHealth(88);
                    g_playerEntity.maxHealth = (unsigned char)Re1DcFullHealth(88);
#endif
                    g_RoomItemBackup = g_EquippedItemId;
                    g_playerEntity.healthStatusFlags = 0;
                    g_EquippedItemId = 0;
                    g_ItemSlotsPointer = g_RebeccaItemSlots;
                } else {
                    // 0x00477914: Restore from backup
                    g_playerEntity.health = HEALTH_BKP;
                    g_playerEntity.healthStatusFlags = (unsigned char)HEALTH_STATUS_BKP;
                    g_EquippedItemId = g_RoomItemBackup;
#ifdef RE1DC_DIRECT_OPENING_TEST
                    g_playerEntity.maxHealth = (unsigned char)Re1DcFullHealth(140);
#else
                    g_playerEntity.maxHealth = 140;
#endif
                    g_ItemSlotsPointer = g_ItemsSlots;
                    g_RoomItemBackup = 0;
                }
            }
        } else {
            g_main_state_flags2 |= MSF2_COSTUME_VARIANT;
            g_CharacterModelId &= 7;
        }

        // 0x00477950: Common character setup (reached when bit3 set or ids < 4)
        if ((g_CharacterModelId & 8) != 0 || (g_CharacterModelId < 4 && g_playerEntity.id <= 3)) {
            LoadHeldItemsImages();
            g_playerEntity.animationId = 0;
            g_playerEntity.animFrameId = 0;
            g_playerEntity.action_behavior = 0;
            g_playerEntity.action_state = 0;
            SetupCharacterData();
            LoadSoundBank(g_playerEntity.equippedWeaponId, g_loadDataDestPointer);
        }

        // 0x00477982: Update player id and load character SFX
        g_playerEntity.id = g_CharacterModelId;
        load_character_sfx(g_CharacterModelId);
    }

    // Port addition: a costume picked since the last room (g_costumeChoice)
    // loads here, through the same character setup the original runs above
    // when the closet outfit is put on.
    if (g_playerCostumeReload != 0) {
        g_playerCostumeReload = 0;
        if (g_playerEntity.id <= 3) {
            LoadHeldItemsImages();
            g_playerEntity.animationId = 0;
            g_playerEntity.animFrameId = 0;
            g_playerEntity.action_behavior = 0;
            g_playerEntity.action_state = 0;
            SetupCharacterData();
            LoadSoundBank(g_playerEntity.equippedWeaponId, g_loadDataDestPointer);
        }
    }

    // 0x0047799c:
    printf("player set end\n");

    // 0x004779b4: object_delete_00442170(2)
    object_delete_00442170(2);

    // 0x004779c7: LoadRoomRdt()
    LoadRoomRdt();

#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: walking zones round the table for the zombie technician.
    Re1DcTechnicianZones();
#endif

    // 0x004779d6: object_delete_00442170(3)
    object_delete_00442170(3);

    // 0x004779f3: Set room event flags for room 0x13 camera 4. The original
    // tests the raw room id with no stage guard; the Tyrant-room (main lab)
    // is the only one with a camera 4.
    if ((g_roomCameraId == 4) && (g_roomId == ROOM_MAIN_LAB)) {
        Flg_on((int)&g_EnemiesFlags, 0x52);
        Flg_on((int)&g_EnemiesFlags, 0x53);
        Flg_on((int)&g_EnemiesFlags, 0x54);
    }

    printf("after of Room load\n");

    // 0x00477a37: Setup collision boundaries and 3D sound callbacks
    Room_SetupCollisionCallbacks();

    // 0x00477a45: object_delete_00442170(4)
    object_delete_00442170(4);

    // 0x00477a58: Load per-room enemy sound banks
    Room_LoadEnemySoundBanks();

    // 0x00477a66: object_delete_00442170(5)
    object_delete_00442170(5);

    printf("after of Sound rom set\n");

    // 0x00477a92: InitRoomEffSprite()
    InitRoomEffSprite();

    printf("after of Init eff sprite\n");

    // 0x00477ac5: Sound bank loading loop
    i = 0;
    object_delete_00442170(6);

    g_loadDataDestPointer = g_RdtPointer->vab_sound_file;
    if (g_RdtPointer->omodel_slot_count != 0) {
        do {
            g_omodel_table[i] = g_loadDataDestPointer;
            *(unsigned char*)g_loadDataDestPointer = 0;
            g_loadDataDestPointer = (char*)g_loadDataDestPointer + 0xa4;
            i++;
        } while (i < g_RdtPointer->omodel_slot_count);
    }

    // Item model record slots
    i = 0;
    if (g_RdtPointer->item_count != 0) {
        do {
            g_item_model_table[i] = g_loadDataDestPointer;
            *(unsigned char*)g_loadDataDestPointer = 0;
            g_loadDataDestPointer = (char*)g_loadDataDestPointer + 0xa4;
            i++;
        } while (i < g_RdtPointer->item_count);
    }

    // 0x00477bc8: Reset enemy count and model state
    i = 0;
    g_enemy_count = 0;
    g_omodelCount = 0;
    g_LastEnemyModelId = 0xff;
    g_TextureBankID = 0x06;
    g_TextureCurrentPage = 0x0a;
    g_ItemModelCount = 0;

    object_delete_00442170(7);

    printf("after of model\n");

#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: Extreme Battle's story flags for this room, read by
    // its start-up script (ExtremeBattle.cpp).
    Extreme_RoomStart();
    Rebirth_SceneRoom();        // REBIRTH MODE: this room's DS scene numbers (RebirthScene.cpp)
    Rebirth_MessageRoom();      // REBIRTH MODE: when the DS closes this room's messages (above)
    RebirthEnemy_Prepare();     // REBIRTH MODE: the DS zombie's moves, read before the room sets its enemies up (RebirthEnemy.cpp)
#endif
    // 0x00477c0f: run_command_functions(g_RoomInitScd)
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: not for a Master of Knifing stage, which uses nothing
    // of its host room's but the room itself (KnifeMode.cpp).
    if (g_knifeMode == 0) {
        g_rebirthRoomOwnScript = true;      // REBIRTH MODE: its enemies' enemy_set commands are the DS's (cmd_enemy_set)
        run_command_functions((unsigned char*)g_RoomInitScd);
        g_rebirthRoomOwnScript = false;
    }
#else
    run_command_functions((unsigned char*)g_RoomInitScd);
#endif
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: the zombie technician in the visual data room.
    Re1DcPlaceTechnician();
    Rebirth_RoomPlace();            // REBIRTH MODE's added enemies (Rebirth.cpp)
    extern void Rebirth_GasRoomChange(void);
    Rebirth_GasRoomChange();        // the DS's gas off and its count set again (RebirthPlayer.cpp)
    Extreme_RoomPlace();            // Extreme Battle's new pick-ups (ExtremeBattle.cpp)
    Knife_RoomPlace();              // Master of Knifing's enemies and arm (KnifeMode.cpp)
    // Port addition: Injury Movement's moves for the player, here as well as
    // with the weapon's (LoadEquippedWeaponAnimation) - empty-handed, the
    // weapon loader is not called on the way into a room.
    Re1DcInjuryPrepare();
    Re1DcGrabPrepare();         // GRAB ESCAPE's RE3 moves (Zombie.cpp)
#endif

    // 0x00477c21: g_message_flags |= 0x80
    g_message_flags |= 0x80;

    printf("after of Scenario check\n");

    // 0x00477c45: room_events_check()
    room_events_check();

    // 0x00477c54: g_message_flags &= ~0x80
    g_message_flags &= ~0x80;

    object_delete_00442170(8);

    printf("after of Event\n");

    object_delete_00442170(9);

    // 0x00477c84: Set player joint movement data from RDT
    g_playerEntity.jointMoveData2 = (unsigned int)g_RdtPointer->player_anim_header;
    g_playerEntity.jointMoveData3 = (unsigned int)g_RdtPointer->player_anim_base;

    // 0x00477ca0: Reset enemy model cache and set up entity loop
    g_LastEnemyModelId = 0xff;

    // 0x00477cc3: Enemy entity loading loop
    ENTITY = g_EnemiesList;
    pPrevEntity = NULL;
    // Port addition: an enemy may stand in for its kind with another model
    // (EnemyVariant_Tick). A different model from its neighbour's is a load,
    // not a reuse, even when the kind is the same.
    int lastVariant = 0;
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: with the female zombie among a room's zombies the same
    // model may come round again after another; it is loaded once and the
    // later ones share it (the original shares only with the enemy just
    // before, which is all it needs with one model a kind).
    struct LoadedModel { unsigned char id, variant; unsigned int animHeader, animBase, modelLoadBuffer; };
    LoadedModel loaded[16];
    int loadedCount = 0;
    // Master of Knifing's models load in a buffer of their own (KnifeMode.cpp).
    void* const roomDest = g_loadDataDestPointer;
    void* const knifeModels = Knife_ModelBuffer();
    if (knifeModels != NULL) g_loadDataDestPointer = knifeModels;
#endif
    if (g_enemy_count != 0) {
        do {
            if ((ENTITY->status_flags & 1) != 0) {
                int variant = EnemyVariant_Tick(ENTITY, (int)(ENTITY - g_EnemiesList));
#ifdef RE1DC_DIRECT_OPENING_TEST
                if (variant == 0 && EnemyVariant_Female(ENTITY, (int)(ENTITY - g_EnemiesList))) variant = 4;
                if (variant == 0 && EnemyVariant_Proto(ENTITY, (int)(ENTITY - g_EnemiesList))) variant = 6;
#endif
#ifdef RE1DC_DIRECT_OPENING_TEST
                // Port addition: the Battle Game's zombie Wesker - his own
                // model, a naked zombie's ways in behaviour 9 (BattleMode.cpp).
                if (Battle_IsWesker(ENTITY, (int)i)) {
                    variant = 2;
                    ENTITY->behavior_flags = (unsigned char)((ENTITY->behavior_flags & 0xF0) | 9);
                }
                // and room 15's gold Tyrant, a model of its own - not the
                // ordinary Tyrant's beside it - so only it is coloured gold.
                // Its own number, 5: 3 is the Blender test creature's, and
                // sharing it loaded that file in the Tyrant's place.
                if (Battle_IsGoldTyrant(ENTITY)) variant = 5;
                // Master of Knifing's models, one a kind (KnifeMode.cpp).
                if (g_knifeMode != 0) variant = Knife_ModelVariant(ENTITY);
#endif
                if (variant != lastVariant) g_LastEnemyModelId = 0xff;
                lastVariant = variant;
                EnemyVariant_Request(variant);
#ifdef RE1DC_DIRECT_OPENING_TEST
                int shared = -1;
                for (int k = 0; k < loadedCount; k++) {
                    if (loaded[k].id == ENTITY->id && loaded[k].variant == variant) shared = k;
                }
                if (shared >= 0 && g_LastEnemyModelId != ENTITY->id) {
                    ENTITY->animHeader = loaded[shared].animHeader;
                    ENTITY->animBase = loaded[shared].animBase;
                    ENTITY->modelLoadBuffer = loaded[shared].modelLoadBuffer - 0xc;
                    g_LastEnemyModelId = ENTITY->id;
                } else
#endif
                if (g_LastEnemyModelId == ENTITY->id) {
                    // 0x00477bf7: Reuse previous enemy model data
                    ENTITY->animHeader = pPrevEntity->animHeader;
                    ENTITY->animBase = pPrevEntity->animBase;
                    ENTITY->modelLoadBuffer = pPrevEntity->modelLoadBuffer - 0xc;
                } else {
                    // 0x00477bdc: Load new enemy model
                    g_LastEnemyModelId = ENTITY->id;
                    LoadEntityEMD(ENTITY, ENTITY->id + 4);
#ifdef RE1DC_DIRECT_OPENING_TEST
                    if (loadedCount < 16) {
                        loaded[loadedCount].id = ENTITY->id;
                        loaded[loadedCount].variant = (unsigned char)variant;
                        loaded[loadedCount].animHeader = ENTITY->animHeader;
                        loaded[loadedCount].animBase = ENTITY->animBase;
                        loaded[loadedCount].modelLoadBuffer = ENTITY->modelLoadBuffer + 0xc;
                        loadedCount++;
                    }
#endif
                }
                EnemyVariant_Request(0);
                Entity_SetJoints(ENTITY, 0x7c);
                InitAnimStructure((void*)ENTITY->modelLoadBuffer);
                g_loadDataDestPointer = (void*)SetupJointStructures((unsigned int)g_loadDataDestPointer);
                pPrevEntity = ENTITY;
                if ((g_main_state_flags & MSF_MIRROR_ENABLE) != 0) {
                    SetupEntityJointAnimation();
                }
                i++;
            }
            ENTITY++;
#ifdef RE1DC_DIRECT_OPENING_TEST
            // Port guard: g_enemy_count also counts slots a scene has emptied, so
            // this walk can leave the list, and the next thing in memory is the
            // player: given a model in the room's data, which the next load of
            // the room writes over (the crash skipping the dining room scene).
            if (ENTITY >= g_EnemiesList + 30) break;
#endif
        } while (i < (unsigned int)g_enemy_count);
    }
#ifdef RE1DC_DIRECT_OPENING_TEST
    if (knifeModels != NULL) g_loadDataDestPointer = roomDest;
#endif

    // 0x00477c89: Setup texture bank data
    SetupTextureBankData((short)g_TextureCurrentPage);
    // 0x00477ca0: Save current texture bank ID for cutscene restoration
    g_SavedTextureBankID = *(unsigned short*)&g_TextureBankCell;
    g_CurrentRdtDataTypePtr = g_RdtPointer->cam_switch_zones;

    object_delete_00442170(10);

    printf("after of model set\n");

    // 0x00477e7c: Special case for lab visual data room (slide projector)
    if ((g_stageId == STAGE_LABORATORY) && (g_roomId == ROOM_VISUAL_DATA_ROOM)) {
        load_slides_images();
    }

    // 0x00477e9f: load_room_bg()
    load_room_bg();

    printf("after of Bg room set\n");

    object_delete_00442170(0xb);

    // 0x00477ec8: load_room_bg_masks()
    load_room_bg_masks();

    object_delete_00442170(0xc);

    // 0x00477ef6: Camera setup
    if ((g_main_state_flags & MSF_CAMERA_LOCK) == 0) {
        g_roomCameraId = 0;
#ifdef RE1DC_DIRECT_OPENING_TEST
        // Port addition: an Extreme Battle run starts where camera 0's zones
        // do not reach (ExtremeBattle.cpp): its camera, and that camera's
        // group of zones, as cmd_cut_lock_set finds them.
        const int startCamera = Extreme_StartCamera();
        if (startCamera > 0) {
            g_roomCameraId = (unsigned char)startCamera;
            CAM_SWITCH_ZONE* zone = (CAM_SWITCH_ZONE*)g_RdtPointer->cam_switch_zones;
            while ((unsigned short)zone->camFrom != (unsigned short)startCamera) zone++;
            g_CurrentRdtDataTypePtr = zone;
        }
#endif
        check_camera_switch(1);
    } else {
        display_room_camera_bg();
    }

#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: a Master of Knifing stage takes the room over: its
    // picture, camera and cut-outs (KnifeMode.cpp).
    Knife_RoomStart();
#endif

    // 0x00477f26: Special case for the courtyard heliport
    if ((g_stageId == STAGE_COURTYARD) && (g_roomId == ROOM_HELIPORT)) {
        DAT_00d213c0 = g_loadDataDestPointer;
    }

    object_delete_00442170(0xd);

    g_AttractModeIdleTimer = 0;

    printf("room_set end\n");
}

// ============================================================================
// RDT loading and background colour (moved here from GameState.cpp)
// ============================================================================

extern void SetSpriteBufferFlag(void);
extern void empty_40ae40(int);

// (0x00477d90) - Load RDT file for current room
// Loads the Room Definition Table for the current stage/room, resolves internal
// relative pointers to absolute addresses, and sets up SCD script pointers.
void LoadRoomRdt(void)
{
    static const char hexDigits[] = "0123456789abcdef";

    // 0x00477d97: Set g_RdtPointer to the current load buffer
    g_RdtPointer = (RDT*)g_loadDataDestPointer;

    // 0x00477d9c: ESI = start of camera data (past RDT header)
    unsigned char* cameras = (unsigned char*)(g_RdtPointer + 1);

    // 0x00477da4-0x00477e02: Build RDT file path
    // Format: ./usa/stageX/roomXYYZ.rdt where X=stage, YY=room, Z=flag
    sprintf(FILE_PATH, GAME_DATA_ROOT "stage%c\\room%c%c%c%c.rdt",
            hexDigits[g_stageId + 1],
            hexDigits[g_stageId + 1],
            hexDigits[g_roomId >> 4],
            hexDigits[g_roomId & 0xF],
            hexDigits[(g_main_state_flags & MSF_CHAR_VARIANT) ? 1 : 0]);
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: a battle room is read in place of the PC room it is
    // played as (BattleMode.cpp).
    Battle_RoomFile(FILE_PATH, sizeof(FILE_PATH));
#endif

    SetSpriteBufferFlag();

#ifdef RE1DC_DIRECT_OPENING_TEST
    {
        // Port addition: where the room file ends (REBIRTH MODE reads the
        // effects a room lacks past it, EffectSprites.cpp)
        extern unsigned int g_Re1DcRdtSize;
        const size_t rdtSize = LoadFile(FILE_PATH, g_RdtPointer, 1);
        g_Re1DcRdtSize = rdtSize == (size_t)-1 ? 0 : (unsigned int)rdtSize;
    }
#else
    LoadFile(FILE_PATH, g_RdtPointer, 1);
#endif

    // 0x00477e2a-0x00477e46: Resolve camera pointers
    // Each camera has 2 relative pointer fields (mask_pointer, tim_mask_pointer)
    // that need to be converted to absolute addresses.
    int cameraCount = g_RdtPointer->cameras_count;
    for (int i = 0; i < cameraCount; i++) {
        *(int*)(cameras) += (int)g_RdtPointer;
        *(int*)(cameras + 4) += (int)g_RdtPointer;
        cameras += 0x2C; // sizeof(RDT_Camera)
    }

    // 0x00477e48-0x00477e75: Resolve RDT pointer fields (offset 0x48 to 0x93)
    // These are relative offsets stored as ints, converted to absolute pointers.
    int* ptrField = (int*)((unsigned char*)g_RdtPointer + 0x48);
    int* ptrEnd = (int*)((unsigned char*)g_RdtPointer + 0x94);
    while (ptrField < ptrEnd) {
        *ptrField += (int)g_RdtPointer;
        ptrField++;
    }

    // 0x00477e7e-0x00477ec0: Resolve omodel (room object) model pointers
    // Iterates forward through entries, zeros table backward
    int* omodelPtr = (int*)g_RdtPointer->object_models;
    int omodelCount = g_RdtPointer->omodel_slot_count;
    for (int i = omodelCount; i > 0; i--) {
        // Zero out table entry (reverse order: table[count-1] down to table[0])
        ((int*)g_omodel_table)[i - 1] = 0;
        if (omodelPtr[0] != 0) omodelPtr[0] += (int)g_RdtPointer;
        if (omodelPtr[1] != 0) omodelPtr[1] += (int)g_RdtPointer;
        omodelPtr += 2;
    }

    // 0x00477ec9-0x00477f0b: Resolve item model pointers
    // Same pattern: forward through entries, backward through table
    int* itemPtr = (int*)g_RdtPointer->item_models;
    int itemCount = g_RdtPointer->item_count;
    for (int i = itemCount; i > 0; i--) {
        ((int*)g_item_model_table)[i - 1] = 0;
        if (itemPtr[0] != 0) itemPtr[0] += (int)g_RdtPointer;
        if (itemPtr[1] != 0) itemPtr[1] += (int)g_RdtPointer;
        itemPtr += 2;
    }

    // 0x00477f12-0x00477f27: Set up SCD script pointers
    g_RoomInitScd = g_RdtPointer->initialization_scd;
    g_RoomScdOpcodes = g_RdtPointer->scd_opcodes;
    g_RoomEventScripts = g_RdtPointer->scd_opcodes2;

    // 0x00477f2d-0x00477f3f: Resolve EVT script relative offsets
    int* evtPtr = (int*)g_RoomEventScripts;
    while (*evtPtr != 0) {
        *evtPtr += (int)g_RoomEventScripts;
        evtPtr++;
    }

    // 0x00477f49-0x00477f64: Set back color from ambient light.
    //
    // ambient_light is a COLOR of three SHORTS (Ghidra: COLOR at RDT+6, size 6)
    // and setBackColor takes 12-bit PS1 channels, scaling by 255/4096. Casting to
    // unsigned char first was an 8x underexposure of the ambient term on every
    // room: the mansion hall's 1775 became 239, so the GTE background colour came
    // out 14 instead of 110 and every character model rendered near-black.
    setBackColor(
        (unsigned short)g_RdtPointer->ambient_light_r,
        (unsigned short)g_RdtPointer->ambient_light_g,
        (unsigned short)g_RdtPointer->ambient_light_b);

    // 0x00477f6e: empty_40ae40(0)
    empty_40ae40(0);
}

// (0x0040ada0) - Set background clear color
void setBackColor(unsigned short r, unsigned short g, unsigned short b) {
    // 0x0040ada0-0x0040ae36: Clamp PS1 12-bit color (0-4095) and convert to 8-bit (0-255)
    if (r > 0xFFF) r = 0x1000;
    g_red_color = (unsigned char)((r * 255) / 4096);

    if (g > 0xFFF) g = 0x1000;
    g_green_color = (unsigned char)((g * 255) / 4096);

    if (b > 0xFFF) b = 0x1000;
    g_blue_color = (unsigned char)((b * 255) / 4096);
}

// (0x0040ae40) - Empty function called by LoadRoomRdt
void empty_40ae40(int param) { }
