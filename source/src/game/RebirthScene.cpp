// ============================================================================
// RebirthScene.cpp - REBIRTH MODE's scenes posed as Deadly Silence poses them.
// Port addition, no original address; the addresses in comments are the DS
// ARM9 program's (Research/DS_Rebirth/DS_SCENES.md).
//
// The DS has no room animations. Its event commands 0x84 / 0x85 carry a
// "scene number" that the program turns into one of the PLAYER moves (the
// men's or the women's list - the lists the player and the people share,
// REBIRTH/RBMEN.ANM / RBWOMEN.ANM): 0x2059bcc, tables below. The DS rewrote
// its scripts' numbers, so which scene number stands for each of OUR rooms'
// pose commands is a table made from the DS rooms themselves
// (dreamcast/tools/ds/rebirth_scenes.py -> REBIRTH/RBSCENE.BIN): for each
// room file, the file offset of every pose command the DS room pairs, and
// its DS scene number. A command with no entry keeps its PC animation.
//
// This file: the table and the look-up. The player's scene behaviours are in
// RebirthScene.inc (PlayerAnimations.cpp).
// ============================================================================
#include "../Globals.h"
#include "FileLoader.h"
#include "../system/AssetPath.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../platform/platform.h"
#include "entities/EntityCommon.h"

#ifdef RE1DC_DIRECT_OPENING_TEST

int g_rebirthScenePending = -1;
int g_rebirthSceneForce = 0;
bool g_rebirthScenePaired = false;
int g_rebirthSceneNumber = -1;

// 0x211d6f4: the men's scene numbers 0x00-0x4d -> their move (0x7fff none).
static const unsigned short s_sceneMen[0x4e] = {
    0x0078, 0x0079, 0x007a, 0x007b, 0x0087, 0x0088, 0x0089, 0x008a, 0x008b, 0x0095, 0x0097, 0x0098,
    0x0099, 0x009a, 0x009b, 0x009c, 0x009d, 0x009e, 0x00a1, 0x00a2, 0x00a4, 0x00b3, 0x00b4, 0x00b5,
    0x00b6, 0x00b7, 0x00b8, 0x007c, 0x007d, 0x007e, 0x007f, 0x0080, 0x0081, 0x0082, 0x0083, 0x7fff,
    0x0084, 0x0085, 0x0086, 0x008c, 0x008d, 0x7fff, 0x008f, 0x0090, 0x0091, 0x0092, 0x0093, 0x0094,
    0x0096, 0x009f, 0x00a0, 0x00a3, 0x00a5, 0x00b1, 0x00b2, 0x7fff, 0x7fff, 0x00b9, 0x00ba, 0x00bb,
    0x00bc, 0x00bd, 0x00be, 0x00bf, 0x00c0, 0x00a6, 0x00a7, 0x00a8, 0x00a9, 0x00aa, 0x00ab, 0x00c6,
    0x00ac, 0x00ad, 0x00ae, 0x00af, 0x00b0, 0x0000,
};
// 0x211d5fc: the women's, 0x00-0x38.
static const unsigned short s_sceneWomen[0x39] = {
    0x0074, 0x0075, 0x0076, 0x0077, 0x0078, 0x0079, 0x007a, 0x007c, 0x007d, 0x007f, 0x0080, 0x0081,
    0x0082, 0x0083, 0x0084, 0x0085, 0x0086, 0x0087, 0x0088, 0x0089, 0x008a, 0x0095, 0x0096, 0x0097,
    0x0098, 0x0099, 0x009a, 0x007b, 0x007e, 0x0091, 0x0092, 0x0093, 0x0094, 0x7fff, 0x009b, 0x009c,
    0x009d, 0x009e, 0x009f, 0x7fff, 0x7fff, 0x00a0, 0x00a1, 0x00a2, 0x00a3, 0x00a4, 0x00a5, 0x00a6,
    0x00a7, 0x000b, 0x008b, 0x008c, 0x008d, 0x008e, 0x008f, 0x0090, 0x00a9,
};
// 0x211d790: numbers with bit 0x80, 0x00-0x7b -> a shared move (0x8000 + n,
// through the men / women pair table 0x21221a0 when it is played).
static const unsigned short s_sceneShared[0x7c] = {
    0x8000, 0x8001, 0x8002, 0x8003, 0x8004, 0x8005, 0x8006, 0x8008, 0x8008, 0x8009, 0x800a, 0x800b,
    0x7fff, 0x800c, 0x7fff, 0x800d, 0x7fff, 0x800e, 0x800f, 0x7fff, 0x7fff, 0x7fff, 0x8010, 0x8011,
    0x7fff, 0x7fff, 0x8012, 0x7fff, 0x7fff, 0x7fff, 0x8013, 0x7fff, 0x7fff, 0x8014, 0x8015, 0x8016,
    0x8017, 0x8018, 0x8019, 0x801a, 0x801b, 0x801c, 0x801d, 0x801e, 0x801f, 0x8020, 0x8021, 0x8022,
    0x8023, 0x8024, 0x8025, 0x8026, 0x8027, 0x8028, 0x8029, 0x802a, 0x802b, 0x802c, 0x802d, 0x802e,
    0x802f, 0x8030, 0x8031, 0x8032, 0x8033, 0x8034, 0x8035, 0x8036, 0x8037, 0x8038, 0x8039, 0x803a,
    0x803b, 0x803c, 0x803d, 0x803e, 0x803f, 0x8040, 0x8041, 0x8042, 0x8049, 0x7fff, 0x804a, 0x804b,
    0x804c, 0x804d, 0x804e, 0x804f, 0x8050, 0x8051, 0x8052, 0x8053, 0x8054, 0x8055, 0x8056, 0x8057,
    0x8058, 0x8059, 0x805a, 0x805b, 0x805c, 0x805d, 0x805e, 0x805f, 0x8060, 0x8061, 0x8062, 0x8063,
    0x8064, 0x8065, 0x8066, 0x8067, 0x8068, 0x8069, 0x806a, 0x806b, 0x806c, 0x806d, 0x806e, 0x806f,
    0x8070, 0x8071, 0x8072, 0x8073,
};

// 0x2059bcc for a person (the player, or ids 0x20 on): the move a scene
// number stands for - a plain move of the side's list, or a shared number;
// none (0x7fff) is the stand, 0x8000. (Past the men's and women's lists the
// DS reads whatever follows them; no room's number goes there.)
int Rebirth_SceneMoveOf(int number, int women)
{
    unsigned int v = 0x7fff;
    if ((number & 0x80) != 0) {
        if ((number & 0x7f) < 0x7c) v = s_sceneShared[number & 0x7f];
    } else if (women) {
        if (number < 0x39) v = s_sceneWomen[number];
    } else {
        if (number < 0x4e) v = s_sceneMen[number];
    }
    if (v == 0x7fff) v = 0x8000;
    return (int)v;
}

// 0x2059b70: the frame a repeating pose (scene flag 0x10) starts again on,
// by the move playing - lists 0x211d558 [side] of (frame, move); -1: none.
static const short s_repeatMen[][2] = {
    {20, 1}, {0, 11}, {16, 12}, {20, 23}, {0, 37}, {0, 38}, {0, 39}, {0, 60},
    {0, 61}, {0, 62}, {0, 63}, {0, 64}, {0, 65}, {0, 66}, {0, 67}, {0, 68},
    {0, 69}, {0, 70}, {14, 88}, {20, 145}, {0, 148}, {0, 154}, {0, 156}, {0, 168},
    {0, 169}, {0, 170}, {0, 174}, {0, 176}, {0, 179}, {0, 181}, {0, 188}, {0, 191},
};
static const short s_repeatWomen[][2] = {
    {20, 1}, {0, 10}, {16, 12}, {20, 21}, {0, 37}, {0, 38}, {0, 39}, {0, 57},
    {0, 58}, {0, 59}, {0, 60}, {0, 61}, {0, 62}, {0, 63}, {14, 85}, {0, 131},
    {0, 133}, {0, 139}, {0, 140}, {0, 141}, {0, 142}, {0, 149}, {0, 151}, {10, 158},
};
int Rebirth_SceneRepeatFrame(int move, int women)
{
    const short (*list)[2] = women ? s_repeatWomen : s_repeatMen;
    const int n = women ? (int)(sizeof(s_repeatWomen) / sizeof(s_repeatWomen[0]))
                        : (int)(sizeof(s_repeatMen) / sizeof(s_repeatMen[0]));
    for (int k = 0; k < n; k++)
        if (list[k][1] == move) return list[k][0];
    return -1;
}

// ---- REBIRTH/RBSCENE.BIN ---------------------------------------------------
// 'RBSC', u16 rooms, u16 0; per room 8 bytes: u8 stage, u8 room, u8 player
// file (0 Chris's, 1 Jill's), u8 0, u32 offset of its list; a list: u16
// count, u16 0, then u32 each, ascending: (file offset << 8) | scene number.
// The file is read into the room's data buffer at the room's start and only
// this room's list is kept there (the heap has nothing to spare: even this
// file's 16 KB as a malloc ran the Dreamcast out of memory at the dining
// room's first camera change).
static const unsigned int* s_list = NULL;   // this room's entries
static void rbs_people_room(void);
static void rbs_list_room(void);
static void rbs_events_reset(void);
static void rbs_events_room(void);
static int s_count = 0;

void Rebirth_SceneRoom(void)
{
    s_list = NULL;
    s_count = 0;
    g_rebirthScenePending = -1;
    g_rebirthSceneForce = 0;
    g_rebirthScenePaired = false;
    rbs_events_reset();
    if (!Rebirth_Active()) return;
    rbs_people_room();
    rbs_list_room();
    rbs_events_room();          // after the people's file: the events' people's moves are checked in it
}

static void rbs_list_room(void)
{
    unsigned char* at = (unsigned char*)(((uintptr_t)g_loadDataDestPointer + 3) & ~(uintptr_t)3);
    const unsigned char* end = (const unsigned char*)g_DataBuffer + sizeof(g_DataBuffer);
    if (at >= end) return;
    const unsigned int size = LoadFileBounded(GAME_DATA_ROOT "rebirth\\rbscene.bin", at, (unsigned int)(end - at));
    if (size == 0xFFFFFFFFu || size < 8 || memcmp(at, "RBSC", 4) != 0) return;
    const int rooms = *(unsigned short*)(at + 4);
    const int player = (g_main_state_flags & MSF_CHAR_VARIANT) ? 1 : 0;
    for (int k = 0; k < rooms; k++) {
        const unsigned char* r = at + 8 + k * 8;
        if (r[0] == (unsigned char)g_stageId && r[1] == (unsigned char)g_roomId && r[2] == player) {
            const unsigned char* list = at + *(const unsigned int*)(r + 4);
            const int count = *(const unsigned short*)list;
            memmove(at, list + 4, (size_t)count * 4);       // the list alone, at the front
            s_list = (const unsigned int*)at;
            s_count = count;
            g_loadDataDestPointer = (void*)(at + count * 4);
            return;
        }
    }
}

// ---- the people ------------------------------------------------------------
// The DS poses the people of a scene (ids 0x20 on) with the player moves too -
// the men's list or the women's by table 0x211d560 (0x2059b28) - through
// 0x20bb6ec. The game holds one side's list, for the player; the room's file
// REBIRTH/SNsrrp.BIN (dreamcast/tools/ds/rebirth_scene_people.py) has just
// the moves this room's paired poses give its people, read behind the list
// above. A person whose pose command is paired and whose move is in the file
// plays it. When the file also has the moves the DS's own routines for the
// people play (the walks, the run, the stand ...: Rebirth_PersonDS), those
// routines run the person (entities/RebirthPeople.inc, from CharacterNpc.cpp)
// on the move player further down; else only the pose is the DS's, lent to
// the PC's npc_scd_01 (Rebirth_ScenePersonBegin / End). An unpaired pose is
// still the PC's animation of that character.
static const unsigned char s_personWomen[16] = { 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0 };   // 0x211d560
static const unsigned char* s_people = NULL;        // the room's SN file, in the room buffer
unsigned int g_rebirthScenePersonSteps = 0;          // updates a person spent in a DS pose (for the test harness)
static signed char s_personPose[30];                // per enemy slot: its move's place in the file, -1 none
static bool s_peopleWalk[2];                        // the file has the people's routines' moves for the men / the women

// A person's DS move, beside the enemy list (the DS body's +4, and its
// model's frame position +0x10 [0] >> 12; whole frames always).
static struct RbqPerson {
    short move;             // the move of the side's list playing, -1 none (the next one starts afresh)
    short place;            // its number in the file's list for that side
    short pos;              // the frame position
    short root;             // the frame its root was last posed on
    unsigned char counter;  // +0xa2 as the player left it (a script that sets the frame is seen by it)
} s_pq[30];

static const unsigned char* rbq_entry(int women, int move)
{
    if (s_people == NULL) return NULL;
    const int n = *(const unsigned short*)(s_people + 4);
    for (int k = 0; k < n && k < 127; k++) {
        const unsigned char* e = s_people + 24 + k * 4;
        if (e[0] == women && *(const unsigned short*)(e + 2) == (unsigned int)move) return e;
    }
    return NULL;
}

// ---- the DS room's own events (REBIRTH/EVsrrp.BIN) ---------------------------
// Our rooms' events were written for the PC's animations; the DS room's
// version of each, event N for our N, has the waits and nudges its own moves
// need. dreamcast/tools/ds/rebirth_events.py lifts the ones our engine runs
// with the same meaning (Research/DS_Rebirth/DS_EVENTS.md) and translates
// what the DS renumbered: 'RBEV', u16 events, u16 our room's event count,
// u32 FNV-1a of our room's event offsets; per event u8 our number, u8
// people's moves, u16 size, u32 offset; at the offset the event's bytes,
// then (4-aligned) per move u8 side, u8 0, u16 the move. Read into the
// room's data buffer behind the people's file (the heap has nothing to
// spare). When the room is started on one of those numbers (ScdEventEntry_
// Init, RoomEvents.cpp) the DS's bytes run - unless a puzzle has put an
// event of its own there (RebirthPuzzle.cpp: the table entry is not the
// room's any more). The events go together: a missing person's move, or a
// room not the one the file was made from, and the room keeps all its own.
#define RBE_MAX 64
static unsigned char* s_evScript[RBE_MAX];      // the DS's bytes for our event N, NULL: ours
static unsigned char* s_evOwn[RBE_MAX];         // our room's event N as loaded (the puzzles may replace it)
static const unsigned char* s_evFrom = NULL;    // the file in the room buffer
static const unsigned char* s_evTo = NULL;
static int s_evRoomCount = 0;
unsigned int g_rebirthEventsUsed = 0;           // DS events started (for the test harness)

// The DS's pose-done flags (bank 0xB) stay on until the next pose on that
// flag starts (0x2059334 / 0x2059304 / 0x20592d4 clear them); ours are
// g_SysFlags' second word, which the PC wipes every update after the events
// (room_state_reset), so a PC script sees each for one update only. A DS
// script waits on a flag again later (the main hall's opening waits twice on
// the player's 0x20 after one walk; Chris's has one event set 0x27 for
// another to wait on), so while the DS's events run, the flags their poses
// and their own flag commands have used are kept here and put back before
// each update's events (GameLoop.cpp). Only those: the word's others stay
// the PC's.
static unsigned int s_evDoneKept = 0;       // the flags' state after the last events
static unsigned int s_evDoneUsed = 0;       // the flags the DS's poses or flag commands have used

static void rbs_events_reset(void)
{
    s_evDoneKept = s_evDoneUsed = 0;
    memset(s_evScript, 0, sizeof(s_evScript));
    memset(s_evOwn, 0, sizeof(s_evOwn));
    s_evFrom = s_evTo = NULL;
    s_evRoomCount = 0;
}

static unsigned int rbe_rd32(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned int)p[3] << 24); }
static unsigned int rbe_rd16(const unsigned char* p) { return p[0] | (p[1] << 8); }
static const unsigned char* rbq_entry(int women, int move);

static void rbs_events_room(void)
{
    if (!Rebirth_PlayerDS() || g_knifeMode != 0 || g_RoomEventScripts == NULL || g_RdtPointer == NULL) return;
    // our room's events as loaded (LoadRoomRdt has made the offsets addresses)
    unsigned char** table = (unsigned char**)g_RoomEventScripts;
    int count = 0;
    unsigned int hash = 0x811C9DC5u;
    while (count < RBE_MAX && table[count] != NULL) {
        const unsigned int off = (unsigned int)(table[count] - (unsigned char*)table);
        for (int k = 0; k < 4; k++) hash = (hash ^ ((off >> (8 * k)) & 0xff)) * 0x01000193u;
        count++;
    }
    if (count == 0 || count >= RBE_MAX) return;
    unsigned char* at = (unsigned char*)(((uintptr_t)g_loadDataDestPointer + 3) & ~(uintptr_t)3);
    const unsigned char* end = (const unsigned char*)g_DataBuffer + sizeof(g_DataBuffer);
    if (at >= end) return;
    char path[64];
    sprintf(path, GAME_DATA_ROOT "rebirth\\ev%x%02x%d.bin", (unsigned int)(unsigned char)g_stageId,
            (unsigned int)(unsigned char)g_roomId, (g_main_state_flags & MSF_CHAR_VARIANT) ? 1 : 0);
    char resolved[260];
    const char* file = ResolveAssetRoot(path, resolved, sizeof(resolved));
    const size_t size = plat_file_read_into(file, at, (size_t)(end - at));      // most rooms have none
    if (size == (size_t)-1 || size < 12 || memcmp(at, "RBEV", 4) != 0) return;
    const int n = (int)rbe_rd16(at + 4);
    if ((int)rbe_rd16(at + 6) != count || rbe_rd32(at + 8) != hash || 12 + n * 8 > (int)size) return;
    for (int i = 0; i < n; i++) {
        const unsigned char* e = at + 12 + i * 8;
        const int ev = e[0], moves = e[1];
        const unsigned int len = rbe_rd16(e + 2), off = rbe_rd32(e + 4);
        const unsigned int movesAt = off + ((len + 3) & ~3u);
        if (ev >= count || len == 0 || movesAt + (unsigned int)moves * 4 > size) return;
        for (int k = 0; k < moves; k++) {
            const unsigned char* m = at + movesAt + k * 4;
            if (rbq_entry(m[0], (int)rbe_rd16(m + 2)) == NULL) return;      // the person would play a PC animation
        }
    }
    for (int i = 0; i < n; i++) {
        const unsigned char* e = at + 12 + i * 8;
        s_evScript[e[0]] = at + rbe_rd32(e + 4);
    }
    for (int i = 0; i < count; i++) s_evOwn[i] = table[i];
    s_evRoomCount = count;
    s_evFrom = at;
    s_evTo = at + size;
    g_loadDataDestPointer = (void*)(at + ((size + 3) & ~(size_t)3));
}

unsigned char* Rebirth_EventScript(int index)
{
    if (!Rebirth_Active() || s_evFrom == NULL || index < 0 || index >= s_evRoomCount || s_evScript[index] == NULL) return NULL;
    if (((unsigned char**)g_RoomEventScripts)[index] != s_evOwn[index]) return NULL;   // a puzzle's event there now
    g_rebirthEventsUsed++;
    return s_evScript[index];
}

bool Rebirth_EventOwns(const unsigned char* p)
{
    return s_evFrom != NULL && p >= s_evFrom && p < s_evTo;
}

// A DS event's pose has cleared its done flag `flag` (RoomEvents.cpp), or
// its flag command used it (CmdFunctions.cpp).
void Rebirth_EventDoneCleared(unsigned int flag)
{
    if ((flag & ~0x1Fu) == 0x20) s_evDoneUsed |= 0x80000000u >> (flag & 0x1F);
}

// Before the events: the kept flags back, with those set since.
void Rebirth_EventDoneIn(void)
{
    if (s_evFrom == NULL || s_evDoneUsed == 0) return;
    g_SysFlags[1] |= s_evDoneKept & s_evDoneUsed;
}

// After the events, before room_state_reset wipes the word.
void Rebirth_EventDoneOut(void)
{
    if (s_evFrom == NULL) return;
    s_evDoneKept = g_SysFlags[1] & s_evDoneUsed;
}

static void rbs_people_room(void)
{
    s_people = NULL;
    memset(s_personPose, -1, sizeof(s_personPose));
    s_peopleWalk[0] = s_peopleWalk[1] = false;
    for (int i = 0; i < 30; i++) { s_pq[i].move = -1; s_pq[i].pos = 0; s_pq[i].root = -1; s_pq[i].counter = 0; }
    unsigned char* at = (unsigned char*)(((uintptr_t)g_loadDataDestPointer + 3) & ~(uintptr_t)3);
    const unsigned char* end = (const unsigned char*)g_DataBuffer + sizeof(g_DataBuffer);
    if (at >= end) return;
    char path[64];
    sprintf(path, GAME_DATA_ROOT "rebirth\\sn%x%02x%d.bin", (unsigned int)(unsigned char)g_stageId,
            (unsigned int)(unsigned char)g_roomId, (g_main_state_flags & MSF_CHAR_VARIANT) ? 1 : 0);
    char resolved[260];
    const char* file = ResolveAssetRoot(path, resolved, sizeof(resolved));
    const size_t size = plat_file_read_into(file, at, (size_t)(end - at));      // most rooms have none
    if (size == (size_t)-1 || size < 24 || memcmp(at, "RBSN", 4) != 0) return;
    s_people = at;
    g_loadDataDestPointer = (void*)(at + ((size + 3) & ~3u));
    // the people's routines' moves (rebirth_scene_people.py WALK and TURNED)
    static const unsigned char walk[7] = { 0, 1, 2, 3, 4, 5, 0x17 };
    for (int side = 0; side < 2; side++) {
        bool all = *(const unsigned int*)(s_people + 8 + side * 8) != 0;
        for (int k = 0; all && k < 7; k++) {
            const int move = Rebirth_PairMove(0x8000 + walk[k], side);
            all = move >= 0 && rbq_entry(side, move) != NULL;
        }
        s_peopleWalk[side] = all && rbq_entry(side, side ? 0x7f : 0x95) != NULL;
    }
}

void Rebirth_PersonForget(void);
bool Rebirth_PersonPlay(int move);

void Rebirth_ScenePersonOther(Entity* person)
{
    const int i = (int)(person - g_EnemiesList);
    if (i >= 0 && i < 30) s_personPose[i] = -1;
}

void Rebirth_ScenePersonPose(Entity* person, const unsigned char* command)
{
    const int i = (int)(person - g_EnemiesList);
    if (i < 0 || i >= 30) return;
    s_personPose[i] = -1;
    if (s_people == NULL || person->id < 0x20 || person->id > 0x2f) return;
    const int number = Rebirth_SceneLookup(command);
    if (number < 0) return;
    const int women = s_personWomen[person->id - 0x20];
    int move = Rebirth_SceneMoveOf(number, women);
    if (move >= 0x8000) move = Rebirth_PairMove(move, women);
    if (move < 0) return;
    const int n = *(const unsigned short*)(s_people + 4);
    for (int k = 0; k < n && k < 127; k++) {
        const unsigned char* e = s_people + 24 + k * 4;
        if (e[0] == women && *(const unsigned short*)(e + 2) == (unsigned int)move) { s_personPose[i] = (signed char)k; break; }
    }
    if (s_personPose[i] < 0 || !s_peopleWalk[women]) return;
    // 0x2059058 (0x84) / 0x2058f88 (0x85): the command itself starts the
    // person's move (0x20bb6ec) - afresh when 0x84's flag byte has 0x80
    // (+4 = 0x7fff first) or the behaviour is 8 (+4 = 0x802a first, which is
    // no move of a list); the same move again goes on from where it is.
    Entity* const saved = ENTITY;
    ENTITY = person;
    if ((command[0] == 0x84 && (command[3] & 0x80) != 0) || (command[0] == 0x85 && command[1] == 8)) Rebirth_PersonForget();
    Rebirth_PersonPlay(move);
    ENTITY = saved;
}

// npc_scd_01, entered: ENTITY's own moves and animation number kept in
// `keep`, the DS pose's put in their place; false: this person has none.
bool Rebirth_ScenePersonBegin(unsigned int* keep)
{
    const int i = (int)(ENTITY - g_EnemiesList);
    if (!Rebirth_Active() || s_people == NULL || i < 0 || i >= 30 || s_personPose[i] < 0 || ENTITY->state != 8) return false;
    const unsigned char* e = s_people + 24 + s_personPose[i] * 4;
    const unsigned int emr = *(const unsigned int*)(s_people + 8 + e[0] * 8);
    const unsigned int edd = *(const unsigned int*)(s_people + 12 + e[0] * 8);
    if (emr == 0) return false;
    g_rebirthScenePersonSteps++;
    keep[0] = ENTITY->animHeader;
    keep[1] = ENTITY->animBase;
    keep[2] = ENTITY->animationId;
    ENTITY->animHeader = (unsigned int)(uintptr_t)(s_people + emr);
    ENTITY->animBase = (unsigned int)(uintptr_t)(s_people + edd);
    ENTITY->animationId = e[1];
    return true;
}

void Rebirth_ScenePersonEnd(const unsigned int* keep)
{
    ENTITY->animHeader = keep[0];
    ENTITY->animBase = keep[1];
    ENTITY->animationId = (unsigned char)keep[2];
}

// ---- the people's move player (0x20bb6ec, 0x20bb780) -------------------------
// For the person in ENTITY, as RebirthEnemy.cpp plays an enemy's DS moves and
// RebirthPlayer.cpp the player's: the move is lent to Joint_move for the
// call (the person's own animationId is the DS's +0xa1, a number to the
// routines), one frame an update.
static int rbq_index(void)
{
    const int i = (int)(ENTITY - g_EnemiesList);
    return (i >= 0 && i < 30 && ENTITY->id >= 0x20 && ENTITY->id <= 0x2f) ? i : -1;
}

// 0x2059b28: the men's list (0) or the women's (1) for the person in ENTITY.
int Rebirth_PersonSide(void)
{
    return (ENTITY->id >= 0x20 && ENTITY->id <= 0x2f) ? s_personWomen[ENTITY->id - 0x20] : 0;
}

// Has the person in ENTITY the DS's moves here - is it run the DS way?
bool Rebirth_PersonDS(void)
{
    return Rebirth_Active() && s_people != NULL && rbq_index() >= 0 && s_peopleWalk[Rebirth_PersonSide()];
}

// The person's pose command was paired with a DS scene number, and its move
// is in the room's file.
bool Rebirth_PersonPosed(void)
{
    const int i = rbq_index();
    return i >= 0 && s_personPose[i] >= 0;
}

int Rebirth_PersonMove(void)
{
    const int i = rbq_index();
    return i < 0 ? -1 : s_pq[i].move;
}

// +4 = 0x7fff: the next move played starts afresh, even the same one.
void Rebirth_PersonForget(void)
{
    const int i = rbq_index();
    if (i >= 0) s_pq[i].move = -1;
}

// 0x20bb6ec: play a move - a shared number (0x8000 + n) through the pair
// table 0x21221a0 for the person's side (none there: nothing happens), or a
// move of the side's list. Another move starts at frame 0 with +0xa2 = 0;
// the same move is left as it is. False: not played - the room's file has
// not got it (ours: the DS has every move in memory), or the pair is none.
bool Rebirth_PersonPlay(int move)
{
    const int i = rbq_index();
    if (i < 0 || s_people == NULL) return false;
    const int women = Rebirth_PersonSide();
    if (move >= 0x8000) {
        move = Rebirth_PairMove(move, women);
        if (move < 0) return false;
    }
    RbqPerson* const p = &s_pq[i];
    if (move == p->move) return true;
    const unsigned char* e = rbq_entry(women, move);
    if (e == NULL) return false;
    p->move = (short)move;
    p->place = e[1];
    p->pos = 0;
    p->root = -1;
    p->counter = 0;
    ENTITY->animation_frame_id = 0;
    return true;
}

static unsigned int rbq_emr(void) { return (unsigned int)(uintptr_t)(s_people + *(const unsigned int*)(s_people + 8 + Rebirth_PersonSide() * 8)); }
static unsigned int rbq_edd(void) { return (unsigned int)(uintptr_t)(s_people + *(const unsigned int*)(s_people + 12 + Rebirth_PersonSide() * 8)); }

static int rbq_frames(const RbqPerson* p)
{
    return *(const unsigned short*)(rbq_edd() + (unsigned int)p->place * 4);
}

int Rebirth_PersonFrames(void)
{
    const int i = rbq_index();
    return (i < 0 || s_pq[i].move < 0 || s_people == NULL) ? 0 : rbq_frames(&s_pq[i]);
}

// The frame position put by hand, with +0xa2 (**(model + 0x10) = f << 12),
// or on the move's end.
void Rebirth_PersonSetFrame(int f)
{
    const int i = rbq_index();
    if (i < 0) return;
    s_pq[i].pos = (short)f;
    s_pq[i].counter = (unsigned char)f;
    ENTITY->animation_frame_id = (unsigned char)f;
}

void Rebirth_PersonSetEnd(void)
{
    const int i = rbq_index();
    if (i < 0 || s_pq[i].move < 0 || s_people == NULL) return;
    s_pq[i].pos = (short)rbq_frames(&s_pq[i]);
}

// +0xa2 written alone (the DS's routines clear it without touching the
// model's frame position).
void Rebirth_PersonCounter(int v)
{
    const int i = rbq_index();
    ENTITY->animation_frame_id = (unsigned char)v;
    if (i >= 0) s_pq[i].counter = (unsigned char)v;
}

// The root node's step into frame f of the playing move (the frame's speed
// words, 20.12 model units - as RebirthEnemy.cpp rbe_frame_speed; the two
// moves whose steps overflow 16 bits, the ledge jumps, are none of the
// people's).
static void rbq_frame_speed(const RbqPerson* p, int f, int* out)
{
    const int frames = rbq_frames(p);
    if (f >= frames) f = frames - 1;
    if (f < 0 || frames <= 0) { out[0] = out[1] = out[2] = 0; return; }
    const unsigned int emr = rbq_emr(), edd = rbq_edd();
    const unsigned short* slot = (const unsigned short*)(edd + (unsigned int)p->place * 4);
    const unsigned short* entry = (const unsigned short*)(edd + (slot[1] & 0xFFFC) + (unsigned int)f * 4);
    const unsigned short fo = *(unsigned short*)(emr + 2);
    const unsigned short size = *(unsigned short*)(emr + 6);
    const short* data = (const short*)(emr + ((fo + 3) & ~3u) + (unsigned int)entry[0] * size);
    out[0] = data[3];
    out[1] = data[4];
    out[2] = data[5];
}

// 0x2075608: the pose of the frame the position is on, blended from the
// last pose while blend_counter counts down; the body's x and z blended as
// the DS blends the whole pose (RebirthPlayer.cpp rbp_pose).
static void rbq_pose(RbqPerson* p, int blendStep)
{
    const int frames = rbq_frames(p);
    if (frames <= 0) return;
    // Ours, a guess at the DS: a script command that sets the frame (0x89 /
    // 0x8a write +0xa2 in our game) moves the frame position with it, as
    // the player's parked pose takes its frame from +0xa2 (0x20a7eb0).
    if (ENTITY->animation_frame_id != p->counter) p->pos = ENTITY->animation_frame_id;
    int f = p->pos;
    if (f >= frames) f = frames - 1;
    if (f < 0) f = 0;
    const unsigned char id = ENTITY->animationId;
    const unsigned char frameId = ENTITY->animation_frame_id;
    const unsigned char timing = ENTITY->timing_control;
    ENTITY->animationId = (unsigned char)p->place;
    ENTITY->animation_frame_id = (unsigned char)f;
    ENTITY->timing_control = 0;
    p->root = (short)f;
    JointStruct* const root = ENTITY->jointsStructs;
    const int blend = ENTITY->blend_counter;
    const int ox = root->transform.t[0], oz = root->transform.t[2];
    Joint_move(0, rbq_emr(), rbq_edd(), (short)blendStep);
    if (blend != 0 && blendStep != 0) {
        const int inv = 0x1000 / blendStep - blend;
        const int nx = root->transform.t[0] * inv * blendStep, cx = ox * blend * blendStep;
        const int nz = root->transform.t[2] * inv * blendStep, cz = oz * blend * blendStep;
        root->transform.t[0] = ((nx + ((nx >> 31) & 0xFFF)) >> 12) + ((cx + ((cx >> 31) & 0xFFF)) >> 12);
        root->transform.t[2] = ((nz + ((nz >> 31) & 0xFFF)) >> 12) + ((cz + ((cz >> 31) & 0xFFF)) >> 12);
    }
    ENTITY->animationId = id;
    ENTITY->animation_frame_id = frameId;
    ENTITY->timing_control = timing;
    g_rebirthScenePersonSteps++;
}

// 0x2075330: one step of the frame position. Mode 1 loops, 2 runs back to
// the start, 3 loops backwards, 0 stops at the end. (0x20bb780 hands
// 0x2075738 its mode as it is - no 0x80: a loop goes back to frame 0.)
static int rbq_step(RbqPerson* p, unsigned int mode)
{
    const int end = rbq_frames(p);
    int done = 0;
    mode &= 0x7f;
    if (mode == 1) {
        if (end <= p->pos) { p->pos = 0; ENTITY->animation_frame_id = 0; done = 1; }
        else p->pos++;
    } else if (mode == 2) {
        if (p->pos <= 0) { p->pos = 0; done = 1; }
        else p->pos--;
    } else if (mode == 3) {
        if (p->pos <= 0) { p->pos = (short)end; ENTITY->animation_frame_id = 0; done = 1; }
        else p->pos--;
    } else {
        if (end <= p->pos) { p->pos = (short)end; done = 1; }
        else p->pos++;
    }
    if (!done) ENTITY->animation_frame_id++;
    p->counter = ENTITY->animation_frame_id;
    return done;
}

// 0x2059ab0: the moves whose root motion moves the person (list 0x212d010:
// men 0x211d570, women 0x211d584).
static bool rbq_rooted(const RbqPerson* p)
{
    static const short rootMoves[2][9] = {
        { 0x13, 0x51, 0x52, 0x53, 0x54, 0x5b, 0x67, 0xb4, 0x8e },
        { 0x14, 0x4e, 0x4f, 0x50, 0x51, 0x58, 0x9d, 0x64, 0x7e },
    };
    const short* list = rootMoves[Rebirth_PersonSide() != 0 ? 1 : 0];
    for (int k = 0; k < 9; k++) if (list[k] == p->move) return true;
    return false;
}

// 0x20bb780: one step of the person's move - 0x2075738 (the frame held
// while +0xa3 counts, unless a blend is starting; else the pose and a step),
// or, for a move of 0x2059ab0's list, 0x2090fc4 with all three axes: the
// step and the root node's movement across it onto the person's place
// (RebirthPlayer.cpp rbp_move_root, its plain form). Then the DS copies the
// hand's matrix for the weapon model - no twin, the PC's weapon joint does
// that. 1: the move ended (or wrapped).
int Rebirth_PersonStep(unsigned int mode, int blendStep)
{
    const int i = rbq_index();
    if (i < 0 || s_people == NULL || s_pq[i].move < 0 || blendStep == 0) return 0;
    RbqPerson* const p = &s_pq[i];
    if (ENTITY->timing_control != 0 && 0x1000 / blendStep - 1 != ENTITY->blend_counter) {
        ENTITY->timing_control--;
        return 0;
    }
    if (!rbq_rooted(p)) {
        rbq_pose(p, blendStep);
        return rbq_step(p, mode);
    }
    int prev = p->root;
    int done = 0;
    bool wrapped = false;
    if ((mode & 0x7f) == 1) {
        if (rbq_frames(p) <= p->pos) {
            p->pos = 0;
            ENTITY->animation_frame_id = 0;
            p->counter = 0;
            wrapped = true;
            done = 1;
        }
        rbq_pose(p, blendStep);
        rbq_step(p, mode);
    } else {
        rbq_pose(p, blendStep);
        done = rbq_step(p, mode);
        if (done != 0 && (mode & 1) != 0) { rbq_pose(p, blendStep); rbq_step(p, mode); }
    }
    const int posed = p->root;
    int v[3] = { 0, 0, 0 };
    int sp[3];
    if (wrapped) prev = -1;
    for (int f = prev + 1; f <= posed; f++) {
        rbq_frame_speed(p, f, sp);
        v[0] += sp[0]; v[1] += sp[1]; v[2] += sp[2];
    }
    for (int f = posed + 1; f <= prev; f++) {       // a move run backwards
        rbq_frame_speed(p, f, sp);
        v[0] -= sp[0]; v[1] -= sp[1]; v[2] -= sp[2];
    }
    v[1] = -v[1];
    v[2] = -v[2];
    const int yaw = ENTITY->angle;
    const int c = RebirthEnemy_Cos(yaw), sn = RebirthEnemy_Sin(yaw);
    int w[3] = { (c * v[0] + sn * v[2]) / 0x1000, v[1], (-sn * v[0] + c * v[2]) / 0x1000 };
    for (int k = 0; k < 3; k++) {
        int x = (int)((float)w[k] * 99.0f);
        x = (x < 0) ? x - 0x800 : x + 0x800;
        w[k] = x >> 12;
    }
    ENTITY->scaMatrixData.localMatrix.t[0] += w[0];
    ENTITY->scaMatrixData.localMatrix.t[1] += w[1];
    ENTITY->scaMatrixData.localMatrix.t[2] += w[2];
    return done;
}

// The DS scene number of the pose command at `command` (a 0x84 / 0x85 in the
// room file as loaded), or -1.
int Rebirth_SceneLookup(const unsigned char* command)
{
    extern bool Rebirth_PuzzleOwns(const unsigned char* p);     // RebirthPuzzle.cpp
    // An event lifted from the DS room (rebirth_puzzles.py): its byte is the
    // DS scene number already (0x84 aa .. .. / 0x85 bb aa ..).
    if (Rebirth_PuzzleOwns(command)) return command[0] == 0x84 ? command[1] : command[2];
    // the DS room's own events (above): the same
    if (Rebirth_EventOwns(command)) return command[0] == 0x84 ? command[1] : command[2];
    if (s_list == NULL || g_RdtPointer == NULL) return -1;
    const unsigned char* base = (const unsigned char*)g_RdtPointer;
    if (command < base) return -1;
    const unsigned int offset = (unsigned int)(command - base);
    if (offset >= 0x1000000) return -1;
    int lo = 0, hi = s_count - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        const unsigned int at = s_list[mid] >> 8;
        if (at == offset) return (int)(s_list[mid] & 0xff);
        if (at < offset) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}

#endif
