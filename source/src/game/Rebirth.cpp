// Port addition: REBIRTH MODE, Deadly Silence's Rebirth (Nintendo DS, 2006).
//
// Deadly Silence's Rebirth is the Director's Cut's Arrange game - its switch
// is the Director's Cut's Arrange bit, bank 5 selector 0x2E (MSF2_ARRANGE), and
// its rooms are the Director's Cut's Arrange rooms - with the DS's additions
// on top (Research/DS_Rebirth/FINDINGS.md). So a Rebirth game here is an
// Arrange game (g_arrangeMode 2: every room, view and scene Arrange's), plus:
//
//  - the DS's added enemies: each room's start-up script on the DS places them
//    with its command 0x55, the same handler as enemy_set (its command table
//    0x2122834), under its own if/else conditions. tools/ds/rebirth_rooms.py
//    lifts them, conditions and all, into Data/REBIRTH.BIN; they run here
//    after the room's own start-up script, as the DS runs them inside it.
//  - its own rules: Game Options do not apply (GameOptions.cpp).
//
//  - the knife fights behind doors: going through some doors starts a
//    first-person knife fight (KnifeMode.cpp / KnifeFight.cpp, Master of
//    Knifing's) in place of the room behind, which the player then goes on
//    into. Which doors and when: door_fight below.
//  - its flag bank 14 (0x213bea8), which its room scripts test and set and
//    the PC game has no bank for (CmdFunctions.cpp: g_rebirthBank14).
//
// Still to come (PLAN.md): a fight's reward, the touch puzzles, the DS's own
// voices and text.

#include "../Globals.h"
#include "FileLoader.h"
#include "../system/AssetPath.h"
#include <cstring>
#include <cstdlib>
#include <stdint.h>

#ifdef RE1DC_DIRECT_OPENING_TEST

extern void run_command_functions(unsigned char* scd_opcodes);

// REBIRTH.BIN: "RBR1", u32 count, count x {u8 stage, u8 room, u8 who (0 Chris,
// 1 Jill, 2 both), u8 0, u32 offset, u32 size}, then the scripts, each a
// run_command_functions block chain.
alignas(4) static unsigned char s_rebirthData[24 * 1024];
static int s_rebirthLoaded = 0;     // 0 not tried, 1 loaded, -1 not on the disc

static unsigned int rd32(const unsigned char* p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static bool rebirth_load(void)
{
    if (s_rebirthLoaded == 0) {
        s_rebirthLoaded = -1;
        size_t size = LoadFileBounded(GAME_DATA_ROOT "data\\rebirth.bin", s_rebirthData, sizeof(s_rebirthData));
        if (size != (size_t)0xFFFFFFFFu && size >= 8 && size <= sizeof(s_rebirthData) &&
            memcmp(s_rebirthData, "RBR1", 4) == 0) {
            s_rebirthLoaded = 1;
        }
    }
    return s_rebirthLoaded == 1;
}

bool Rebirth_Available(void)
{
    return rebirth_load();
}

bool Rebirth_Active(void)
{
    // (knife mode 2 is a Rebirth door fight under way)
    return g_arrangeMode == 2 && g_battleMode == 0 && g_extremeBattle == 0 && (g_knifeMode == 0 || g_knifeMode == 2);
}

// ---- the door knife fights ------------------------------------------------------
// Deadly Silence's table 0x212e5b4: {fight, variant, from stage, from room, to
// stage, to room, chance out of 32} - the 35 doors, in the table's order (a
// door's place picks its rule below). Stages as ours (5 the mansion again).
static const unsigned char s_doorFights[35][7] = {
    {0x00, 0x00, 0x00, 0x12, 0x00, 0x11, 0x00},
    {0x00, 0x01, 0x05, 0x12, 0x05, 0x11, 0x00},
    {0x01, 0x00, 0x00, 0x07, 0x00, 0x08, 0x03},
    {0x01, 0x01, 0x05, 0x07, 0x05, 0x08, 0x06},
    {0x02, 0x00, 0x00, 0x09, 0x00, 0x08, 0x03},
    {0x02, 0x01, 0x05, 0x09, 0x05, 0x08, 0x06},
    {0x03, 0x00, 0x00, 0x09, 0x00, 0x13, 0x00},
    {0x03, 0x01, 0x05, 0x09, 0x05, 0x13, 0x00},
    {0x04, 0x00, 0x00, 0x0a, 0x00, 0x17, 0x00},
    {0x04, 0x01, 0x05, 0x0a, 0x05, 0x17, 0x00},
    {0x05, 0x00, 0x00, 0x1b, 0x02, 0x00, 0x09},
    {0x05, 0x01, 0x05, 0x1b, 0x02, 0x00, 0x09},
    {0x06, 0x00, 0x02, 0x01, 0x02, 0x00, 0x09},
    {0x06, 0x01, 0x02, 0x01, 0x02, 0x00, 0x09},
    {0x07, 0x00, 0x02, 0x04, 0x02, 0x02, 0x06},
    {0x08, 0x00, 0x03, 0x00, 0x03, 0x05, 0x06},
    {0x09, 0x00, 0x03, 0x05, 0x03, 0x08, 0x03},
    {0x0a, 0x00, 0x03, 0x08, 0x03, 0x0a, 0x00},
    {0x0b, 0x00, 0x04, 0x0e, 0x04, 0x0c, 0x06},
    {0x0c, 0x00, 0x04, 0x0c, 0x04, 0x0f, 0x0b},
    {0x0d, 0x00, 0x04, 0x08, 0x04, 0x09, 0x00},
    {0x0e, 0x00, 0x03, 0x0a, 0x03, 0x0c, 0x00},
    {0x0e, 0x00, 0x03, 0x08, 0x03, 0x0c, 0x00},
    {0x0f, 0x00, 0x00, 0x06, 0x00, 0x07, 0x06},
    {0x0f, 0x01, 0x05, 0x06, 0x05, 0x07, 0x06},
    {0x10, 0x00, 0x00, 0x09, 0x00, 0x0a, 0x06},
    {0x10, 0x01, 0x05, 0x09, 0x05, 0x0a, 0x06},
    {0x11, 0x00, 0x00, 0x01, 0x00, 0x03, 0x03},
    {0x11, 0x01, 0x05, 0x01, 0x05, 0x03, 0x03},
    {0x12, 0x00, 0x00, 0x03, 0x00, 0x01, 0x03},
    {0x12, 0x01, 0x05, 0x03, 0x05, 0x01, 0x03},
    {0x13, 0x00, 0x03, 0x01, 0x03, 0x00, 0x00},
    {0x14, 0x00, 0x02, 0x0a, 0x02, 0x09, 0x06},
    {0x15, 0x00, 0x02, 0x0f, 0x02, 0x06, 0x00},
    {0x16, 0x00, 0x04, 0x02, 0x04, 0x03, 0x00},
};
#define REBIRTH_FIGHTS 23

// Each fight's record, saved with the game (0x213c038, two bytes a fight):
// [0] low nibble - the fight armed (by passing another door first);
// [1] low nibble - how many times it has been fought (at most 3).
static unsigned char s_fightRecord[REBIRTH_FIGHTS][2];
unsigned int g_rebirthBank12[4];        // the DS's flag bank 12 (0x213be20): the chests opened (RebirthPuzzle.cpp)
unsigned int g_rebirthBank14[4];        // the DS's flag bank 14 (0x213bea8)

static int s_fight = -1, s_fightVariant = 0, s_fightDoor = -1;
static short s_fightHealth = 0;          // the player's health as the fight began (the reward)
extern void Flg_on(int baseAddr, unsigned int bitIndex);
static int s_leaving = 0;               // set while the door out of a won fight loads
alignas(4) static unsigned char s_doorOut[0x18];   // the door the fight stood in front of
alignas(4) static unsigned char s_doorIn[0x18];    // the fight's own, to the host room

static bool bank14_bit(int bit)
{
    return (g_rebirthBank14[bit >> 5] & (0x80000000u >> (bit & 31))) != 0;
}

// The DS's random number & 0x1f below the door's chance (its generator at
// 0x27e0064; ours here).
static bool chance_roll(int door)
{
    return (unsigned int)(rand() & 0x1f) < s_doorFights[door][6];
}

// Deadly Silence's 0x20876c8, its Rebirth half: does this door open on a
// knife fight? Gives the fight, its variant and the door's place.
static bool door_fight(int fromStage, int fromRoom, int toStage, int toRoom, int* fight, int* variant, int* door)
{
    int i = 0;
    while (i < 35 && !(s_doorFights[i][2] == fromStage && s_doorFights[i][3] == fromRoom &&
                       s_doorFights[i][4] == toStage && s_doorFights[i][5] == toRoom)) i++;
    if (i == 35) return false;
    *fight = s_doorFights[i][0];
    *variant = s_doorFights[i][1];
    unsigned char* rec = s_fightRecord[*fight];
    bool fights;
    switch (i) {
    case 2: case 3:                                 // fight 1: once armed, by chance
        fights = (rec[0] & 0xf) != 0 && chance_roll(i);
        break;
    case 4: case 5:                                 // fight 2: by chance; arms fight 1 (0x20876a8)
        fights = chance_roll(i);
        s_fightRecord[1][0] = (unsigned char)((s_fightRecord[1][0] & 0xf0) | 1);
        break;
    case 6: case 7:                                 // fight 3: never
        return false;
    case 10: case 11: case 12: case 13:
        // fights 5 and 6, the courtyard: the variant by a story flag of bank
        // 1, its number by the character (0x2143cc0+0xf4d: Chris 0x2b, Jill 0x28)
        *variant = Flg_ck((int)&g_ScenarioFlags2, (g_playerEntity.id & 1) == 0 ? 0x2b : 0x28) != 0 ? 1 : 0;
        fights = (rec[1] & 0xf) == 0 || chance_roll(i);
        break;
    case 15:                                        // fight 8: only with bank 14 bit 11, then as 16-18
        if (!bank14_bit(0xb)) { fights = false; break; }
        // fall through
    case 25: case 26: case 27: case 28: case 29: case 30:
        // fights 16, 17, 18: the first time through only arms them
        if ((rec[0] & 0xf) == 0) {
            rec[0] = (unsigned char)((rec[0] & 0xf0) | 1);
            fights = false;
        } else {
            fights = (rec[1] & 0xf) == 0 || chance_roll(i);
        }
        break;
    case 16: case 17: case 31:                      // fights 9, 10, 19: only with bank 14 bit 11
        fights = bank14_bit(0xb) && ((rec[1] & 0xf) == 0 || chance_roll(i));
        break;
    case 21: case 22:                               // fight 14: the first time, only without bank 14 bit 11
        fights = !bank14_bit(0xb) && (rec[1] & 0xf) == 0;
        break;
    default:                                        // the first time, then by chance
        fights = (rec[1] & 0xf) == 0 || chance_roll(i);
        break;
    }
    if (!fights) return false;
    if ((rec[1] & 0xf) >= 3) return false;          // fought three times already
    rec[1] = (unsigned char)((rec[1] & 0xf0) | ((rec[1] + 1) & 0xf));
    *door = i;
    return true;
}

void Rebirth_NewGame(void)
{
    memset(s_fightRecord, 0, sizeof(s_fightRecord));
    // Every bank 14 flag starts set: seen on the DS running, the bank reads 0 on
    // the title and becomes all ones as a new game begins (its scripts and code
    // only ever clear bits of it; 406's spider and fights 8/9/10/19 need bit 11
    // set, fight 14 needs it clear).
    memset(g_rebirthBank14, 0xff, sizeof(g_rebirthBank14));
    memset(g_rebirthBank12, 0, sizeof(g_rebirthBank12));
    s_fight = -1;
    s_leaving = 0;
}

// room_transition_load (DoorSystem.cpp), as a door is used: whether a fight
// waits behind it; if so, the door is kept to go on through afterwards.
bool Rebirth_DoorFightBegin(const unsigned char* record)
{
    if (!Rebirth_Active() || g_knifeMode != 0 || s_leaving) return false;
    if ((record[0x0B] & 0x80) != 0) return false;           // a camera change, no door
    const unsigned char dest = record[0x0D];
    int toStage = g_stageId, toRoom = dest & 0x1f;
    if (dest >= 0x20) {
        toStage = (dest >> 5) - 1;
        if (Flg_ck((int)&g_ScenarioFlags, SCENARIO_FLAG_STAGE_VARIANT) != 0 && toStage < 2) toStage += 5;
    }
    int fight, variant, door;
    if (!door_fight(g_stageId, g_roomId, toStage, toRoom, &fight, &variant, &door)) return false;
    s_fight = fight;
    s_fightVariant = variant;
    s_fightDoor = door;
    s_fightHealth = (short)g_playerEntity.health;
    // The door out: this one, its room written as a stage change (the fight
    // is played in another stage's room).
    memcpy(s_doorOut, record, sizeof(s_doorOut));
    const int base = (toStage >= 5) ? toStage - 5 : toStage;
    s_doorOut[0x0D] = (unsigned char)(((base + 1) << 5) | toRoom);
    s_doorOut[0x0B] |= 0x40;            // no door sound: the fight's end loads the room (0x2088dfc)
    return true;
}

// ...and once the door is opening: the room loaded is the fight's
// (KnifeMode.cpp's host room, the mansion's room 8), and the fight is on.
unsigned char* Rebirth_FightDoorIn(void)
{
    memset(s_doorIn, 0, sizeof(s_doorIn));
    s_doorIn[0x0B] = 0x40;                                  // camera 0, no door sound
    s_doorIn[0x0D] = (unsigned char)((1 << 5) | 0x08);
    s_doorIn[0x0E] = (unsigned char)(3800 & 0xff);
    s_doorIn[0x0F] = (unsigned char)(3800 >> 8);
    s_doorIn[0x12] = (unsigned char)(7400 & 0xff);
    s_doorIn[0x13] = (unsigned char)(7400 >> 8);
    s_doorIn[0x14] = (unsigned char)(992 & 0xff);
    s_doorIn[0x15] = (unsigned char)(992 >> 8);
    s_doorIn[0x16] = 0xFF;
    g_knifeMode = 2;
    return s_doorIn;
}

// ============================================================================
// The reward for a won door fight (DS 0x2088be4 / 0x2088cd8 decide it,
// 0x20ae474 places it as the next room loads): a Green Herb by chance when
// the fight left the player at a quarter of full health or less; ammunition
// for the gun carried when no damage was taken (magnum rounds, else shells,
// else clips, the door's own count); otherwise a Green Herb by a chance that
// grows with the damage taken. The fights at doors 0x15/0x16 give nothing.
// The item lies at the door table's spot (0x211f7cc), in a 1800-square pick-up
// zone, set up by the room's own item command (cmd_item_model_set, the DS's
// 0x18 as it builds it at 0x213e304) with the PC's model of that item
// (REBIRTH/RBITEMS.BIN, rebirth_items.py: the PC keeps a model only in the
// rooms that place the item), in the item slot after the room's own.
// ============================================================================
// 0x211f7cc: x, z, then the clips', shells' and magnum rounds' counts, per door
static const short s_rewardSpot[35][3] = {
    {20043, 11273, 0}, {20043, 11273, 0}, {6464, 3635, 0}, {6464, 3635, 0}, {23781, 22511, 0}, {23781, 22511, 0},
    {3694, 4015, 0}, {3694, 4015, 0}, {5782, 8705, 0}, {5782, 8705, 0}, {28454, 8910, 0}, {28454, 8910, 0},
    {25087, 20844, 0}, {25087, 20844, 0}, {5924, 20358, 0}, {5236, 3365, 0}, {8814, 4827, 0}, {5318, 3015, 0},
    {12273, 17443, 0}, {12028, 19007, 0}, {3826, 4481, 0}, {0, 0, 0}, {0, 0, 0}, {4410, 6600, 0}, {4410, 6600, 0},
    {12385, 3758, 0}, {12385, 3758, 0}, {4497, 23857, 0}, {4497, 23857, 0}, {16581, 20289, 0}, {16581, 20289, 0},
    {13029, 12601, 0}, {13330, 5839, 0}, {6759, 6252, 0}, {26400, 3850, 0},
};
static const unsigned char s_rewardCounts[35][3] = {       // 0x211f7d0: clips, shells, magnum rounds
    {3, 10, 10}, {3, 10, 10}, {3, 5, 10}, {3, 5, 10}, {3, 10, 3}, {3, 10, 3}, {3, 10, 10}, {3, 10, 10},
    {3, 10, 10}, {3, 10, 10}, {3, 10, 2}, {3, 10, 2}, {3, 10, 2}, {3, 10, 2}, {10, 4, 10}, {10, 3, 10},
    {5, 10, 10}, {3, 10, 10}, {10, 10, 2}, {10, 10, 4}, {3, 10, 10}, {10, 10, 10}, {10, 10, 10}, {3, 10, 10},
    {3, 10, 10}, {3, 10, 2}, {3, 10, 2}, {3, 10, 3}, {3, 10, 3}, {10, 5, 10}, {10, 7, 10}, {3, 10, 10},
    {10, 10, 3}, {5, 10, 10}, {5, 10, 10},
};
static const unsigned char s_rewardChance[9][4] = {        // 0x212e400: low health, then by damage taken
    {22, 3, 9, 16}, {25, 6, 12, 19}, {22, 3, 9, 16}, {25, 6, 12, 19}, {22, 3, 9, 16},
    {22, 3, 9, 16}, {22, 3, 9, 16}, {22, 3, 9, 16}, {22, 3, 9, 16},
};
#define REWARD_FLAG 0xFF                // the DS's: a room item flag no room uses
#define REWARD_ACTION_SLOT 0x17         // the room action table's last entry

static unsigned char s_rewardItem = 0, s_rewardCount = 0;
static short s_rewardX = 0, s_rewardZ = 0;
static unsigned char* s_rewardWork = NULL;       // the reward's model while its room is the one loaded
alignas(4) static unsigned char s_rewardRec[0xa4];
alignas(4) static unsigned char s_rewardCmd[0x20];
static int s_rewardSlot = -1, s_rewardStage = -1, s_rewardRoom = -1;
extern int get_item_slot(unsigned char itemId);
extern void run_command_functions(unsigned char* scd_opcodes);

static void reward_decide(void)
{
    s_rewardItem = 0;
    const int door = s_fightDoor;
    if (door < 0 || door >= 35 || door == 0x15 || door == 0x16) return;
    const int full = Re1DcFullHealth((g_playerEntity.id & 1) ? 96 : 140);
    const int health = (short)g_playerEntity.health;
    const unsigned char* chance = s_rewardChance[g_playerEntity.id < 9 ? g_playerEntity.id : 0];
    s_rewardX = s_rewardSpot[door][0];
    s_rewardZ = s_rewardSpot[door][1];
    if (health <= full >> 2 && (rand() & 0x1f) < chance[0]) {
        s_rewardItem = 0x44;                                // Green Herb
        s_rewardCount = 1;
        return;
    }
    const int damage = s_fightHealth - health;
    if (damage <= 0) {
        if (get_item_slot(5) >= 0) { s_rewardItem = 0x0E; s_rewardCount = s_rewardCounts[door][2]; }
        else if (get_item_slot(3) >= 0) { s_rewardItem = 0x0C; s_rewardCount = s_rewardCounts[door][1]; }
        else { s_rewardItem = 0x0B; s_rewardCount = s_rewardCounts[door][0]; }
        return;
    }
    const int k = (damage < full >> 1) ? 1 : (damage < full) ? 2 : 3;
    if ((rand() & 0x1f) < chance[k]) {
        s_rewardItem = 0x44;
        s_rewardCount = 1;
    }
}

// The PC's model of an item (RBITEMS.BIN), copied to work (a fresh copy each
// time: the room's set-up rewrites both); also the puzzles' items
// (RebirthPuzzle.cpp). Both callers are a room's set-up. The file (173 KB) is
// read for the one look and given back: until 1 Dec 2026 it was kept for good
// from the first item on, 196 KB of a heap Rebirth's rooms are short of.
static unsigned int s_itemModelBytes = 0;       // what the last model took of its work area
unsigned int Rebirth_ItemModelBytes(void) { return s_itemModelBytes; }
bool Rebirth_ItemModel(unsigned char item, unsigned char* work, unsigned int cap, unsigned int* tmd, unsigned int* tim)
{
    s_itemModelBytes = 0;
    unsigned char* const file = (unsigned char*)malloc(0x30000);
    if (file == NULL) return false;
    bool found = false;
    if (LoadFileBounded(GAME_DATA_ROOT "rebirth\\rbitems.bin", file, 0x30000) != 0xFFFFFFFFu &&
        memcmp(file, "RBIT", 4) == 0) {
        const unsigned int n = rd32(file + 4);
        for (unsigned int i = 0; i < n; i++) {
            const unsigned char* e = file + 8 + i * 20;
            if (rd32(e) != item) continue;
            const unsigned int tmdLen = rd32(e + 8), timLen = rd32(e + 16);
            const unsigned int timAt = (tmdLen + 3) & ~3u;
            if (timAt + timLen > cap) break;
            memcpy(work, file + rd32(e + 4), tmdLen);
            memcpy(work + timAt, file + rd32(e + 12), timLen);
            *tmd = (unsigned int)(uintptr_t)work;
            *tim = (unsigned int)(uintptr_t)(work + timAt);
            s_itemModelBytes = timAt + timLen;
            found = true;
            break;
        }
    }
    free(file);
    return found;
}

static bool reward_model(unsigned char item, unsigned int* tmd, unsigned int* tim)
{
    s_rewardWork = (unsigned char*)malloc(0x14000);
    if (s_rewardWork == NULL) return false;
    return Rebirth_ItemModel(item, s_rewardWork, 0x14000, tmd, tim);
}

static void put_s16(unsigned char* p, int v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }

// After the room's start-up script, in the room the won fight's door leads to.
static void reward_place(void)
{
    s_rewardSlot = -1;
    free(s_rewardWork);                                     // the last room's reward went with the room
    s_rewardWork = NULL;
    if (s_rewardItem == 0) return;
    const unsigned char item = s_rewardItem;
    s_rewardItem = 0;                                       // placed once, as the DS does
    const int slot = g_RdtPointer->item_count;
    unsigned int tmd, tim;
    if (slot >= 8 || !reward_model(item, &tmd, &tim)) return;
    memset(s_rewardRec, 0, sizeof(s_rewardRec));
    g_item_model_table[slot] = s_rewardRec;
    // the room's item models with this one after them, for the command
    static int pairs[16];
    const int* own = (const int*)g_RdtPointer->item_models;
    for (int i = 0; i < slot; i++) { pairs[i * 2] = own[i * 2]; pairs[i * 2 + 1] = own[i * 2 + 1]; }
    pairs[slot * 2] = (int)tmd;
    pairs[slot * 2 + 1] = (int)tim;
    unsigned char* c = s_rewardCmd + 2;                     // the block's size, then the command
    memset(s_rewardCmd, 0, sizeof(s_rewardCmd));
    put_s16(s_rewardCmd, 2 + 0x1a + 2);
    c[0] = 0x18;
    c[1] = REWARD_ACTION_SLOT;
    put_s16(c + 2, s_rewardX - 900);
    put_s16(c + 4, s_rewardZ - 900);
    put_s16(c + 6, 1800);
    put_s16(c + 8, 1800);
    c[10] = item;
    c[11] = s_rewardCount;
    c[12] = (unsigned char)slot;
    c[13] = 0xFF;                                           // lying on the floor, no parent
    put_s16(c + 0x0e, s_rewardX);
    put_s16(c + 0x12, s_rewardZ);
    c[0x16] = REWARD_FLAG;
    c[0x17] = 0x81;
    put_s16(c + 0x18, 0x8000);              // the PC's sparkle on it (the DS lights it with its own glint)
    Flg_on((int)&g_roomItemsFlags, REWARD_FLAG);
    unsigned char* const saved = g_RdtPointer->item_models;
    g_RdtPointer->item_models = (unsigned char*)pairs;
    run_command_functions(s_rewardCmd);
    g_RdtPointer->item_models = saved;
    s_rewardSlot = slot;
    s_rewardStage = g_stageId;
    s_rewardRoom = g_roomId;
}

// render_room_objects (TmdRenderer.cpp): the reward's model, in the slot after
// the room's own, which the room's loop does not reach.
unsigned char* Rebirth_RewardModel(void)
{
    if (s_rewardSlot < 0 || s_rewardStage != g_stageId || s_rewardRoom != g_roomId) return NULL;
    if (s_rewardSlot != g_RdtPointer->item_count || g_item_model_table[s_rewardSlot] != s_rewardRec) return NULL;
    return s_rewardRec;
}

int Rebirth_Fight(void) { return s_fight; }
int Rebirth_FightVariant(void) { return s_fightVariant; }

// The fight won (KnifeMode.cpp): on through the door.
void Rebirth_FightWon(void)
{
    reward_decide();
    s_leaving = 1;
    g_enemy_count = 0;                  // nothing of the fight kept for its room
    g_pendingDoorRecord = (int)(uintptr_t)s_doorOut;
}

// room_transition_load, the door out of a won fight: a Rebirth game again.
bool Rebirth_FightLeaving(void)
{
    if (!s_leaving) return false;
    s_leaving = 0;
    s_fight = -1;
    g_knifeMode = 0;
    return true;
}

// The save file's spare tail (0x43D..0x7EF, SaveLoadScreen.cpp): "RK", a
// version, the fights' records, bank 14.
#define REBIRTH_SAVE_AT 0x780
void Rebirth_SaveWrite(char* saveFile)
{
    unsigned char* p = (unsigned char*)saveFile + REBIRTH_SAVE_AT;
    p[0] = 'R';
    p[1] = 'K';
    p[2] = 2;                                       // 2: bank 12 after bank 14
    memcpy(p + 3, s_fightRecord, sizeof(s_fightRecord));
    for (int i = 0; i < 4; i++) {
        unsigned char* w = p + 3 + sizeof(s_fightRecord) + i * 4;
        for (int k = 0; k < 4; k++) w[k] = (unsigned char)(g_rebirthBank14[i] >> (8 * k));
        unsigned char* v = p + 3 + sizeof(s_fightRecord) + 16 + i * 4;
        for (int k = 0; k < 4; k++) v[k] = (unsigned char)(g_rebirthBank12[i] >> (8 * k));
    }
}

void Rebirth_SaveRead(const char* saveFile, int size)
{
    Rebirth_NewGame();
    const unsigned char* p = (const unsigned char*)saveFile + REBIRTH_SAVE_AT;
    if (size < REBIRTH_SAVE_AT + 3 + (int)sizeof(s_fightRecord) + 16) return;
    if (p[0] != 'R' || p[1] != 'K' || p[2] < 1) return;
    memcpy(s_fightRecord, p + 3, sizeof(s_fightRecord));
    for (int i = 0; i < 4; i++) {
        const unsigned char* w = p + 3 + sizeof(s_fightRecord) + i * 4;
        g_rebirthBank14[i] = (unsigned int)w[0] | ((unsigned int)w[1] << 8) | ((unsigned int)w[2] << 16) |
                             ((unsigned int)w[3] << 24);
    }
    if (p[2] < 2 || size < REBIRTH_SAVE_AT + 3 + (int)sizeof(s_fightRecord) + 32) return;
    for (int i = 0; i < 4; i++) {
        const unsigned char* v = p + 3 + sizeof(s_fightRecord) + 16 + i * 4;
        g_rebirthBank12[i] = (unsigned int)v[0] | ((unsigned int)v[1] << 8) | ((unsigned int)v[2] << 16) |
                             ((unsigned int)v[3] << 24);
    }
}

// After the room's start-up script (RoomInit.cpp): the DS's additions to it.
// Test harness readout (build/flycast-diag exrun.py "rdbg"): [0] the room
// entry found (stage << 24 | room << 16 | who << 8 | 1), [1] our room's
// enemy_set commands skipped, [2] enemy_set commands run, [3] of them after
// the room's own script.
volatile unsigned int g_rebirthDbg[4];
void Rebirth_RoomPlace(void)
{
    extern void Rebirth_StepsRoom(void);
    Rebirth_StepsRoom();                        // the DS's floors and steps (RebirthPlayer.cpp); frees them outside Rebirth
    extern void Rebirth_PuzzleRoom(void);
    if (!Rebirth_Active() || g_knifeMode != 0) {
        Rebirth_PuzzleRoom();                   // gives the last room's copies back; nothing more outside Rebirth
        free(s_rewardWork);
        s_rewardWork = NULL;
        return;
    }
    reward_place();
    Rebirth_PuzzleRoom();                       // the puzzles' room additions (RebirthPuzzle.cpp)
    if (!rebirth_load()) return;
    unsigned int count = rd32(s_rebirthData + 4);
    // the DS record that goes with the room FILE loaded (Chris's or Jill's,
    // as the room loader picks it), not the character chosen at the start -
    // the test harness's room jump leaves the latter at 0 for Jill
    int who = (g_main_state_flags & MSF_CHAR_VARIANT) ? 1 : 0;
    for (unsigned int i = 0; i < count; i++) {
        const unsigned char* e = s_rebirthData + 8 + i * 12;
        if (e[0] != g_stageId || e[1] != g_roomId) continue;
        if (e[2] != 2 && e[2] != who) continue;
        unsigned int at = rd32(e + 4);
        if (at + rd32(e + 8) > sizeof(s_rebirthData)) return;
        g_rebirthDbg[0] = ((unsigned int)g_stageId << 24) | ((unsigned int)g_roomId << 16) | ((unsigned int)who << 8) | 1;
        const unsigned int before = g_rebirthDbg[2];
        run_command_functions(s_rebirthData + at);
        g_rebirthDbg[3] = g_rebirthDbg[2] - before;
        return;
    }
}

#endif
