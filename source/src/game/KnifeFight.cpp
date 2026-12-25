// ============================================================================
// KnifeFight.cpp - Deadly Silence's knife-fight module (its ARM9 program,
// 0x0207c000..0x02092f00), ported for Master of Knifing. Port addition, no
// original (PC) address: the addresses in comments are the DS program's.
//
// The port keeps the DS's own objects and their byte layouts, and each
// function follows the DS one line for line, so the fights play as Deadly
// Silence's do. The objects are plain blocks of bytes read through the
// accessors below at the DS's offsets:
//
//   a body    the DS engine's entity (the player and every enemy): +0 its
//             model, +9 kind, +0xa variant, +0x30/+0x34/+0x38 position,
//             +0x42/+0x44/+0x46 angles, +0x90..+0x93 its routine's stage and
//             state, +0x94 health, +0xa1 animation-list entry playing, +0xa2
//             frames played, +0xae root-motion scale;
//   a slot    an enemy's knife-fight record (0x1e8 bytes): +0 its body, +4
//             slot number, +0x2c behaviour routine, +0x30 spawn point, +0x34
//             animation list, +0x24 attack list, ...;
//   the manager  the enemy list (the player object's +0x4c8): +0xd4 the fight
//             record's header, +0xd8 positions, +0xdc spawn points, +0xe0
//             enemy entries, +0x130 sixteen slots;
//   the fight state (DS 0x021375ac): what the fight is and how it stands.
//
// The DS engine's own routines it calls (animation, model nodes, maths,
// sound) are given Dreamcast versions here, on the RE1 entities KnifeMode.cpp
// draws the models with. Research/DS_Master_of_Knife/PORT.md tracks what is
// ported.
// ============================================================================
#include "../Globals.h"
#include "KnifeFight.h"
#include <cstring>
#include <math.h>

#ifdef RE1DC_DIRECT_OPENING_TEST

// ---- the DS objects' bytes ------------------------------------------------
#define U8(p, o)  (*(unsigned char*)((char*)(p) + (o)))
#define S8(p, o)  (*(signed char*)((char*)(p) + (o)))
#define U16(p, o) (*(unsigned short*)((char*)(p) + (o)))
#define S16(p, o) (*(short*)((char*)(p) + (o)))
#define U32(p, o) (*(unsigned int*)((char*)(p) + (o)))
#define I32(p, o) (*(int*)((char*)(p) + (o)))
#define PTR(p, o) (*(unsigned char**)((char*)(p) + (o)))

typedef unsigned char u8;

// A slot's body (its +0).
#define BODY(slot) PTR(slot, 0)

// ---- the fight state, DS 0x021375ac -----------------------------------------
//   +2 the fight is over (0x2088638)        +0x11 every enemy dies (0x2088470)
//   +0x28 hit serial (0x2088550)            +0x29..+0x2b the fight's ids
//   +0x4c the character (1 Jill, 3 Rebecca) +0x58 (0x2088658)
//   +0x64 the player object
alignas(4) static u8 s_fight[0x80];          // read as words (U32/PTR): an odd address faults on the SH-4
static u8* fight_player(void) { return PTR(s_fight, 0x64); }

// The enemy list: the player object's +0x4c8 (0x2088580).
static u8* kf_manager(void) { return fight_player() + 0x4c8; }

// ---- the player object: the body, the player's knife fields, then the enemy
// list (0x4c8 + 0x130 + 16 slots of 0x1e8).
#define KF_PLAYER_SIZE   0x4c8
#define KF_SLOT_SIZE     0x1e8
#define KF_MANAGER_SIZE  (0x130 + 16 * KF_SLOT_SIZE)
static unsigned int s_playerObject[(KF_PLAYER_SIZE + KF_MANAGER_SIZE + 3) / 4];

// ---- random numbers: a fixed list of 128, from its start each fight
// (0x2087f48, the list 0x212e534, its place 0x21375a8).
static const u8 s_randomList[128] = {
    20, 5, 22, 15, 14, 0, 11, 28, 16, 26, 9, 17, 21, 30, 12, 23,
    13, 23, 25, 10, 5, 8, 18, 21, 12, 1, 24, 31, 0, 3, 26, 7,
    4, 8, 29, 8, 24, 28, 7, 16, 3, 11, 15, 6, 20, 28, 25, 12,
    17, 22, 0, 26, 3, 19, 10, 23, 14, 30, 19, 29, 13, 8, 2, 9,
    24, 18, 4, 26, 19, 11, 30, 0, 21, 7, 10, 27, 1, 24, 16, 6,
    9, 25, 4, 12, 28, 20, 2, 14, 27, 9, 7, 18, 27, 1, 31, 14,
    27, 4, 17, 6, 31, 10, 29, 2, 25, 19, 11, 22, 5, 15, 6, 20,
    15, 5, 29, 17, 1, 23, 18, 2, 13, 22, 31, 16, 13, 3, 21, 30,
};
static u8 s_randomAt = 0;

static u8 kf_random(void)                       // 0x2087f48
{
    const u8 at = s_randomAt;
    s_randomAt = (u8)((s_randomAt + 1) & 0x7f);
    return s_randomList[at];
}

// ---- the knife kinds (0x211f2ac, 3 bytes each): RE1's enemy number, the DS
// model, the damage class.
static const u8 s_kindTable[8][3] = {
    { 0x00,  2, 0x00 }, { 0x06, 23, 0x06 }, { 0x02,  6, 0x02 }, { 0x05, 11, 0x05 },
    { 0x0D, 80, 0x0D }, { 0x00,  3, 0x00 }, { 0x00,  5, 0x16 }, { 0x00,  4, 0x00 },
};

static u8 kf_kind_enemy(int kind) { return s_kindTable[kind][0]; }     // 0x2083c20
static u8 kf_kind_model(int kind) { return s_kindTable[kind][1]; }     // 0x208568c

// The animation group each kind's models play from (0x20824b0).
static u8 kf_kind_group(u8* slot)
{
    switch (U8(BODY(slot), 9)) {
    case 1: return 7;           // Hunter
    case 2: return 3;           // dog
    case 3: return 6;           // crow
    case 4: return 0x10;        // Yawn
    case 0: case 5: case 6: case 7: return 1;   // zombies
    default: return 0x29;
    }
}

// What each state is (0x212e36c): slot +5 when a state starts.
static const u8 s_stateClass[0x11] = { 0, 0, 0, 2, 1, 5, 5, 0, 0, 0, 5, 2, 2, 0, 0, 0, 0 };

// An enemy entry's +0xb picks a pair from 0x211f2c4: slot +0xa and +0xc.
static const unsigned short s_entryTimers[16][2] = {
    { 0, 0 }, { 60, 4 }, { 180, 4 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 },
    { 0, 0 }, { 15, 5 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 60, 3 }, { 90, 5 }, { 0, 0 },
};

// ---- fight-state questions -------------------------------------------------
static u8   kf_all_die(void)    { return U8(s_fight, 0x11); }          // 0x2088470
static u8   kf_over(void)       { return U8(s_fight, 2); }             // 0x2088638
static int  kf_minus_one(void)  { return I32(s_fight, 0x58); }         // 0x2088658
static bool kf_is_woman(void)                                          // 0x208844c
{
    return S16(s_fight, 0x4c) == 1 || S16(s_fight, 0x4c) == 3;
}
static u8 kf_hit_serial(void)                                          // 0x2088550
{
    U8(s_fight, 0x28) = (u8)((U8(s_fight, 0x28) + 1) & 0x7f);
    return (u8)(U8(s_fight, 0x28) + 1);
}
static void kf_stop_clock(void) { U16(fight_player(), 0x350) = 0; }   // 0x20884f0

// ---- the manager's tables ---------------------------------------------------
// A spawn point (+0xdc, 16 bytes): +2 the kinds it takes (0 any), +6 its
// group, +8.. the path of positions (0xff ends). A position (+0xd8, 16
// bytes): +4 the facing / 16, +8/+9 positions taken with it, +0xc/+0xe x, z.
static u8* kf_point(unsigned int point)                                // 0x208495c
{
    if (point >= 0x10) return NULL;
    return PTR(kf_manager(), 0xdc) + point * 0x10;
}

// The position the slot stands at on its path (0x20849ac).
static u8 kf_slot_position(u8* slot)
{
    if (U8(slot, 0x30) >= 0x10) return 0xff;
    return U8(kf_point(U8(slot, 0x30)), U8(slot, 0x31) + 8);
}

// Who stands at a position: +0xfc, one byte each (0xff nobody) (0x2084810).
static void kf_take_position(unsigned int pos, unsigned int slotNo)
{
    if (pos >= 0x20 || (slotNo >= 0x10 && slotNo != 0xff)) return;
    u8* taken = kf_manager() + 0xfc;
    const u8* p = PTR(kf_manager(), 0xd8) + pos * 0x10;
    taken[pos] = (u8)slotNo;
    if (U8(p, 8) < 0x20) taken[U8(p, 8)] = (u8)slotNo;
    if (U8(p, 9) < 0x20) taken[U8(p, 9)] = (u8)slotNo;
}

static void kf_leave_position(unsigned int pos) { kf_take_position(pos, 0xff); }    // 0x208486c

// Is the position free for this slot (0x2084794)?
static bool kf_position_free(u8* slot, unsigned int pos)
{
    if (pos >= 0x20) return false;
    const u8 who = U8(kf_manager(), 0xfc + pos);
    return who == 0xff || who == U8(slot, 4);
}

// Is the point group empty (0x20846d4)?
static bool kf_group_empty(unsigned int group)
{
    if (group >= 0x10) return false;
    return S8(kf_manager(), 0x11c + group) < 1;
}

// The slot moves on to its path's next position, when that is free (0x2084708).
static bool kf_path_next(u8* slot)
{
    if (U8(slot, 0x31) >= 7) return false;
    kf_take_position(U8(slot, 0x32), U8(slot, 4));
    const u8 next = U8(kf_point(U8(slot, 0x30)), U8(slot, 0x31) + 9);
    if (next < 0x20 && kf_position_free(slot, next)) {
        U8(slot, 0x31) = (u8)(U8(slot, 0x31) + 1);
        kf_take_position(next, U8(slot, 4));
        return true;
    }
    return false;
}

// The slot's position again from its path (0x20847e0).
static void kf_slot_reposition(u8* slot)
{
    kf_leave_position(U8(slot, 0x32));
    U8(slot, 0x32) = kf_slot_position(slot);
    kf_take_position(U8(slot, 0x32), U8(slot, 4));
}

// Free every position along the slot's point the slot holds (0x208487c).
static void kf_leave_path(u8* slot)
{
    const u8* point = kf_point(U8(slot, 0x30));
    u8* m = kf_manager();
    for (unsigned int i = 0; i <= 7; i++) {
        const signed char pos = (signed char)point[8 + i];
        if (pos < 0 || pos > 0x20) return;
        if (U8(slot, 4) == U8(m, 0xfc + pos)) kf_leave_position((u8)pos);
    }
}

// The 2-bit state of point group n, in the word at +0x12c (0x2084fe0).
static void kf_group_state(u8* m, unsigned int group, unsigned int value)
{
    if (group > 0xe) return;
    U32(m, 0x12c) &= ~(3u << (group * 2));
    U32(m, 0x12c) |= (value & 3) << (group * 2);
}

// Where and which way an enemy stands (0x20848ec).
static void kf_place(u8* slot, const unsigned short* angles, const int* pos)
{
    u8* body = BODY(slot);
    U16(body, 0x42) = angles[0] & 0xfff;
    U16(body, 0x44) = angles[1] & 0xfff;
    U16(body, 0x46) = angles[2] & 0xfff;
    I32(body, 0x30) = pos[0];
    I32(body, 0x34) = pos[1];
    I32(body, 0x38) = pos[2];
}

// A free spawn point for the slot (0x20851d8): the 16 points shuffled with
// the random list, the first that takes the slot's kind and whose group is
// empty - failing that, the least used one that takes it.
static unsigned int kf_pick_point(u8* m, int slotNo)
{
    u8 order[16];
    for (int i = 0; i < 16; i++) order[i] = (u8)i;     // 0x212e38c
    for (unsigned int i = 0; i < 0x10; i++) {
        const u8 keep = order[i];
        const unsigned int r = kf_random() & 0xf;
        order[i] = order[r];
        order[r] = keep;
    }
    unsigned int best = 0xff;
    const u8 kind = U8(BODY(m + 0x130 + slotNo * KF_SLOT_SIZE), 9);
    for (unsigned int i = 0; i < 0x10; i++) {
        const unsigned int p = order[i];
        if (p >= U8(m, 0xe6)) continue;
        const u8* point = PTR(m, 0xdc) + p * 0x10;
        const unsigned int kinds = U16(point, 2);
        if (kinds != 0 && ((kinds >> kind) & 1) == 0) continue;
        if (kf_group_empty(point[6])) return p;
        if (best == 0xff ||
            S8(m, 0x11c + point[6]) < S8(m, 0x11c + U8(PTR(m, 0xdc) + best * 0x10, 6)))
            best = p;
    }
    if (best > 0xf) best = 0;
    return best;
}

// ---- the engine's side (Dreamcast versions) ---------------------------------
// A body for a new enemy (0x205568c: the DS's enemy set). Bodies come from a
// pool; KnifeMode.cpp gives each its RE1 entity to be drawn with.
#define KF_BODY_SIZE 0x4c8
static unsigned int s_bodies[16][KF_BODY_SIZE / 4];
alignas(4) static u8 s_bodyUsed[16];

static u8* kf_body_new(u8 kind, u8 variant)
{
    for (int i = 0; i < 16; i++) {
        if (s_bodyUsed[i]) continue;
        s_bodyUsed[i] = 1;
        u8* body = (u8*)s_bodies[i];
        memset(body, 0, KF_BODY_SIZE);
        U8(body, 9) = kind;
        U8(body, 10) = variant;
        PTR(body, 0) = KnifeModel_New(body, kind);
        return body;
    }
    return NULL;
}

static void kf_body_free(u8* body)                                      // 0x2053c54
{
    for (int i = 0; i < 16; i++) {
        if ((u8*)s_bodies[i] != body) continue;
        KnifeModel_Free(body);
        s_bodyUsed[i] = 0;
    }
}

// The current body (DTCM 0x027e000c): the one the animation routines work on.
static u8* s_current = NULL;

// ---- the enemy list ----------------------------------------------------------
static void kf_set_routine(u8* slot);
static bool kf_entry_move(u8* slot);

// Forget the slot's enemy (0x2085188).
static void kf_slot_free(u8* m, int slotNo)
{
    u8* slot = m + 0x130 + slotNo * KF_SLOT_SIZE;
    if (BODY(slot) != NULL) kf_body_free(BODY(slot));
    memset(slot, 0, KF_SLOT_SIZE);
}

static void kf_free_all(u8* m)                                          // 0x2085144
{
    for (int i = 0; i < 16; i++) {
        if (BODY(m + 0x130 + i * KF_SLOT_SIZE) != NULL) kf_slot_free(m, i);
    }
}

// Start an enemy from an entry (0x20853b0).
static bool kf_spawn(u8* m, const u8* entry)
{
    if (entry == NULL) return false;
    for (unsigned int n = 0; n < 0x10; n++) {
        u8* slot = m + 0x130 + n * KF_SLOT_SIZE;
        if (BODY(slot) != NULL) continue;
        if (!KnifeModel_HasRoom((u8)U16(entry, 2))) return false;       // waits: never an enemy with no model
        BODY(slot) = kf_body_new((u8)U16(entry, 2), entry[4]);
        if (BODY(slot) == NULL) return false;
        s_current = BODY(slot);
        KnifeModel_Load(BODY(slot), kf_kind_model(U8(BODY(slot), 9)), kf_kind_group(slot));
        kf_set_routine(slot);
        U8(BODY(slot), 0x90) = 0;
        U8(BODY(slot), 0x91) = 0;
        U8(BODY(slot), 0x92) = 0;
        U8(BODY(slot), 0x93) = 0;
        U8(slot, 4) = (u8)n;
        U16(BODY(slot), 0xae) = 0x1200;
        u8 point = entry[7];
        if (point > 0xf) point = (u8)kf_pick_point(m, n);
        U8(slot, 0x30) = point;
        U8(slot, 0x31) = 0;
        U8(slot, 0x32) = kf_slot_position(slot);
        const u8 group = U8(PTR(m, 0xdc) + U8(slot, 0x30) * 0x10, 6);
        U8(m, 0x11c + group) = (u8)(U8(m, 0x11c + group) + 1);
        U8(slot, 0x22) = entry[8];
        U8(slot, 7) = (u8)((U8(slot, 7) & 0xf7) | ((entry[10] & 1) << 3));
        if (entry[0xb] < 0xf9) {
            U16(slot, 10) = s_entryTimers[entry[0xb] & 0xf][0];
            U8(slot, 0xc) = (u8)s_entryTimers[entry[0xb] & 0xf][1];
        }
        if (U8(slot, 0x22) < 0xf) kf_group_state(m, U8(slot, 0x22), 2);
        const u8* pos = PTR(m, 0xd8) +
                        (signed char)U8(PTR(m, 0xdc) + U8(slot, 0x30) * 0x10, 8) * 0x10;
        const int xyz[3] = { S16(pos, 0xc), 0, S16(pos, 0xe) };
        const unsigned short angles[3] = { 0, (unsigned short)(pos[4] << 4), 0 };
        kf_place(slot, angles, xyz);
        if (S8(m, 0xe8) != -1) U8(m, 0xe8) = (u8)(U8(m, 0xe8) + 1);
        U8(m, 0xe9) = (u8)(U8(m, 0xe9) + 1);
        U8(m, 0xeb) |= (u8)(1 << U8(BODY(slot), 9));
        U8(BODY(slot), 0xb) = 1;
        U8(BODY(slot), 8) = 0;
        return true;
    }
    return false;
}

// Step the entry list on past the entries already spawned (0x2084f2c).
static void kf_entries_skip(u8* m)
{
    while (U8(m, 0xe4) < U8(m, 0xe7)) {
        const u8* entry = PTR(m, 0xe0) + U8(m, 0xe4) * 0x10;
        if (entry[1] == 0x81) {
            if (U8(m, 0xe8) <= entry[6]) return;
            kf_group_state(m, entry[8], 1);
            if (entry[10] != 0) U8(m, 0xea) = (u8)((U8(m, 0xea) & 0xfe) | 1);
        }
        U8(m, 0xe4) = (u8)(U8(m, 0xe4) + 1);
    }
}

// The entry list, every update (0x2084c9c): the next entry spawns when its
// turn and conditions come; while the list waits, crows come in a crow
// fight (fights 14 and 23).
static void kf_entries_step(u8* m)
{
    const unsigned int spawned = U8(m, 0xe8);
    const unsigned int total = U16(PTR(m, 0xd4), 6);
    const u8* entry = PTR(m, 0xe0) + U8(m, 0xe4) * 0x10;
    if (spawned >= total) return;
    if (U8(m, 0xe4) < U8(m, 0xe7) && spawned == entry[6]) {
        const int cond = I32(entry, 0xc);
        const signed char jump = (signed char)entry[9];
        if ((cond << 1) < 0 && ((int)spawned < (int)(total - 1) || U8(m, 0xe9) != 0)) {
            U8(m, 0xe4) = (u8)(U8(m, 0xe4) + jump);
        } else if (cond < 0 && U8(m, 0xe9) != 0) {
            U8(m, 0xe4) = (u8)(U8(m, 0xe4) + jump);
        } else if ((cond << 2) < 0 && !kf_is_woman()) {
            U8(m, 0xe4) = (u8)(U8(m, 0xe4) + jump);
        } else {
            for (unsigned int g = 0; g < 0xf; g++) {
                const unsigned int want = ((U32(entry, 0xc) & 0xfffffff) >> (g * 2)) & 3;
                if (want == 0 || want == ((U32(m, 300) >> (g * 2)) & 3)) continue;
                U8(m, 0xe4) = (u8)(U8(m, 0xe4) + jump);
                if (want != 0 && jump >= 1) kf_group_state(m, entry[8], 1);
                return;
            }
            if (kf_spawn(m, entry)) U8(m, 0xe4) = (u8)(U8(m, 0xe4) + 1);
        }
    } else if (U8(m, 0xe9) < 4) {
        u8 extra[16];
        memset(extra, 0, sizeof(extra));
        const u8 fightId = U8(s_fight, 0x2a);
        if (fightId == 0x0e || fightId == 0x17) {
            U16(extra, 2) = 3;          // a crow
            extra[4] = 4;
        }
        extra[5] = 0xff;
        extra[7] = 0xff;
        extra[8] = 0xff;
        extra[10] = 0;
        extra[0xb] = 0;
        kf_spawn(m, extra);
    }
}

// ---- an enemy's animations ---------------------------------------------------
// The animation list (slot +0x34: a pointer to {entries, sounds}, +0x38 how
// many): 8 bytes an entry - the DS animation, its class, flags (1 loops,
// 2/4/8 no root motion on x/y/z, 0x10 no blend, 0x20 armour), the frame its
// blow lands on, the frame its critical window opens on.
static const u8* kf_anim_entry(u8* slot, unsigned int n)                // 0x2082398
{
    if (n >= U8(slot, 0x38)) return NULL;
    return PTR(PTR(slot, 0x34), 0) + n * 8;
}

static int kf_frame(void)               { return KnifeModel_Frame(s_current); }             // 0x2082348
static unsigned int kf_frames(void)     { return KnifeModel_FrameCount(s_current) & 0xff; } // 0x2082360
static bool kf_anim_ending(void)        { return kf_frames() <= (unsigned int)(kf_frame() + 1); } // 0x20822dc
static bool kf_anim_ended(void)         { return kf_frames() <= (unsigned int)kf_frame(); }       // 0x2082314

// Armour off / on (0x2083d28 / 0x2083d68): slot +0xd.
static void kf_armour_off(u8* slot)
{
    U8(slot, 0xd) &= 0xfe;
    U8(slot, 0xd) &= 0xfd;
    U8(slot, 0xd) &= 0xef;
    U8(slot, 0xd) &= 0xf7;
    U8(slot, 0xd) |= 4;
}

static void kf_armour_on(u8* slot)
{
    U8(slot, 0xd) |= 4;
    U8(slot, 0xd) |= 2;
    U8(slot, 0xd) |= 0x10;
    U8(slot, 0xd) |= 8;
    U8(slot, 0xd) &= 0xfe;
}

// Play animation-list entry n from frame `frame` (0x20823b4).
static void kf_play(u8* slot, unsigned int n, int frame, int noBlend)
{
    const u8* e = kf_anim_entry(slot, n);
    if (e == NULL) return;
    U8(BODY(slot), 0xa1) = (u8)n;
    S16(slot, 0x58) = 0;
    U8(slot, 7) = (u8)((U8(slot, 7) & 0xfe) | 1);
    U8(PTR(slot, 0x48), 8) = 0;
    S16(slot, 0x3a) = ((e[2] & 0x10) != 0 || noBlend != 0) ? 1 : 8;
    U8(BODY(slot), 0x98) = (u8)(S16(slot, 0x3a) - 1);
    if ((e[2] & 0x20) != 0) kf_armour_on(slot);
    else kf_armour_off(slot);
    KnifeModel_SetAnimation(BODY(slot), kf_kind_group(slot), e[0]);     // 0x20a04b8
    KnifeModel_SetFrame(s_current, frame);                              // 0x2090b7c
}

// ...unless it is playing already (0x2082488).
static void kf_play_new(u8* slot, unsigned int n, int frame, int noBlend)
{
    if (n != U8(BODY(slot), 0xa1)) kf_play(slot, n, frame, noBlend);
}

// The animation's next frame, every update (0x2082068): held while +0x1c
// counts down (moving every other update), root motion on the axes the
// entry lets move.
static void kf_animate(u8* slot)
{
    if (S8(slot, 0x1c) > 0) {
        U8(slot, 0x1c) = (u8)(U8(slot, 0x1c) - 1);
        if (S8(slot, 0x1d) > 0) {
            U8(slot, 0x1d) = (u8)(U8(slot, 0x1d) - 1);
            return;
        }
        U8(slot, 0x1d) = 1;
    }
    const u8* e = kf_anim_entry(slot, U8(BODY(slot), 0xa1));
    if (e == NULL) return;
    unsigned int flags = 0;
    if ((U8(slot, 7) & 0x40) == 0) {
        if ((e[2] & 2) == 0) flags |= 1;
        if ((e[2] & 4) == 0) flags |= 2;
        if ((e[2] & 8) == 0) flags |= 4;
    }
    KnifeModel_Advance(s_current, e[2] & 1, 0x1000 / S16(slot, 0x3a), flags);    // 0x209109c
}

// ---- turning ------------------------------------------------------------------
// An angle folded to 0..0x800 (0x2084c68).
static int kf_fold(unsigned short a)
{
    a &= 0xfff;
    int v = (short)a;
    if ((v & 0x800) != 0) v = (short)(~a & 0x7ff);
    return v;
}

static void kf_turn_by(u8* slot, unsigned short step)                   // 0x2084c40
{
    U16(BODY(slot), 0x44) = (unsigned short)((S16(BODY(slot), 0x44) + (step & 0xfff)) & 0xfff);
}

// Turn toward an angle at the slot's turning speed, +0x20 (0x2084b78).
static void kf_turn_to(u8* slot, unsigned short to)
{
    to &= 0xfff;
    const int diff = ((int)(short)to - (int)S16(BODY(slot), 0x44)) * 0x10000 >> 0x10;
    int step;
    if (kf_fold((unsigned short)diff) < 0x401) {
        step = S16(slot, 0x20);
        if (kf_fold((unsigned short)diff) < step * 2) step = (step << 0xf) >> 0x10;
    } else {
        step = (S16(slot, 0x20) + (S16(slot, 0x20) >> 1)) * 0x10000 >> 0x10;
    }
    if (kf_fold((unsigned short)diff) < step) U16(BODY(slot), 0x44) = to;
    else if ((diff & 0xfff) < 0x800) kf_turn_by(slot, (unsigned short)step);
    else kf_turn_by(slot, (unsigned short)((step * -0x10000) >> 0x10));
}

// The angle from one point to another (ITCM 0x1ff9fd8).
static short kf_angle(int x1, int z1, int x2, int z2)
{
    return (short)((((int)KnifeMath_Atan2Idx(x2 - x1, z2 - z1) >> 4) - 0x400) & 0xfff);
}

// How far the body is from a point on the floor (0x2084b48).
static unsigned int kf_distance(u8* slot, const int* p)
{
    const int dz = I32(BODY(slot), 0x38) - p[2];
    const int dx = I32(BODY(slot), 0x30) - p[0];
    return KnifeMath_Sqrt((unsigned int)(dx * dx + dz * dz));
}

// The slot's position on the floor (0x20849dc).
static bool kf_position_xyz(u8* slot, short* out)
{
    const u8 pos = kf_slot_position(slot);
    if (pos < 0x20) {
        const u8* p = PTR(kf_manager(), 0xd8) + pos * 0x10;
        out[0] = S16(p, 0xc);
        out[1] = 0;
        out[2] = S16(p, 0xe);
    }
    return pos < 0x20;
}

static const u8* kf_position(unsigned int pos)                          // 0x2084984
{
    if (pos >= 0x20) return NULL;
    return PTR(kf_manager(), 0xd8) + pos * 0x10;
}

// Within reach of the player, by the slot's attack distance (0x2084afc).
static bool kf_near_player(u8* slot)
{
    const int z = (short)I32(BODY(slot), 0x38);
    const int x = (short)I32(BODY(slot), 0x30);
    return (int)KnifeMath_Sqrt((unsigned int)(x * x + z * z)) < S16(slot, 0x10) - 0x200;
}

// The "chance" flag, slot +7 bit 2, by the slot's chance out of 32 (0x2084694).
static void kf_roll_chance(u8* slot)
{
    const u8 r = (u8)(kf_random() & 0x1f);
    const u8 on = (r < U8(slot, 0x16)) ? 1 : 0;
    U8(slot, 7) = (u8)((U8(slot, 7) & 0xfb) | (on << 2));
}

static u8 kf_player_state(void) { return U8(fight_player(), 0x17b); }  // 0x2088604

// ---- the shared states (0x2082a10..0x2083544) -------------------------------
// Set the state (0x208358c): +0x91, its steps +0x92/+0x93 from 0.
void KnifeEnemy_SetState(u8* slot, unsigned int state)
{
    if ((state & 0x80) == 0 && state > 0x10) return;
    U8(BODY(slot), 0x91) = (u8)state;
    U8(BODY(slot), 0x92) = 0;
    U8(BODY(slot), 0x93) = 0;
    U8(slot, 5) = ((state & 0x80) == 0) ? s_stateClass[state] : 0;
    U8(slot, 0xd) &= 0xdf;
    U8(slot, 0xd) &= 0xbf;
}

static void kf_step(u8* slot)       { U8(BODY(slot), 0x92) = (u8)(U8(BODY(slot), 0x92) + 1); }
static void kf_step_done(u8* slot)  { kf_step(slot); U8(slot, 7) |= 2; }
static void kf_state_end(u8* slot)  { U8(BODY(slot), 0x92) = 0xff; }   // 0x20834cc, 0x2083128

// Wait for the animation's end (0x20834dc, 0x2082ea8).
static void kf_wait_anim(u8* slot)
{
    if (kf_anim_ending()) kf_step_done(slot);
}

// State 0: stand (0x2083544).
static void kf_state_stand(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: kf_play_new(slot, 0, 0, 0); kf_step(slot);                  // 0x2083514
            kf_wait_anim(slot); break;
    case 1: kf_wait_anim(slot); break;
    case 2: kf_state_end(slot); break;
    }
}

// Walk the path toward the player (0x208326c).
static void kf_walk(u8* slot)
{
    short at[3];
    kf_position_xyz(slot, at);
    int p[3] = { at[0], at[1], at[2] };
    const unsigned int far = kf_distance(slot, p);
    const u8* pos = kf_position(kf_slot_position(slot));
    if (pos[1] == 4 || far > 0x1ff) {
        p[0] = p[1] = p[2] = 0;
        const unsigned int toPlayer = kf_distance(slot, p);
        const short reach = ((U8(slot, 7) & 4) != 0) ? S16(slot, 0x12) : S16(slot, 0x10);
        if ((unsigned int)(int)reach < toPlayer) {
            const short a = kf_angle(I32(BODY(slot), 0x30), I32(BODY(slot), 0x38), at[0], at[2]);
            const int off = kf_fold((unsigned short)(short)((a - S16(BODY(slot), 0x44)) & 0xfff));
            if (far < 0x601 && off < 0x101) {
                if (far < 0x400 && off > 0x300 && kf_fold((unsigned short)S16(BODY(slot), 0x44)) > 0x600) {
                    U8(BODY(slot), 0x93) = 0;
                    kf_step(slot);
                }
            } else {
                kf_turn_to(slot, (unsigned short)a);
            }
            U8(BODY(slot), 0x93) = (u8)(U8(BODY(slot), 0x93) + 1);
            if (U8(BODY(slot), 0x93) > 0xf0) {
                U8(BODY(slot), 0x93) = 0;
                kf_step(slot);
            }
        } else {
            U8(BODY(slot), 0x93) = 0;
            kf_step_done(slot);
        }
    } else {
        U8(BODY(slot), 0x93) = 0;
        kf_step(slot);
    }
}

// State 1: walk (0x2083484).
static void kf_state_walk(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: kf_play_new(slot, 1, 0, 0); kf_step(slot);                  // 0x2083454
            kf_walk(slot); break;
    case 1: kf_walk(slot); break;
    case 2: kf_state_end(slot); break;
    }
}

// State 2: close in (0x20830e0).
static void kf_state_close(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: kf_play_new(slot, 2, 0, 0); kf_step(slot);                  // 0x20830b0
            kf_walk(slot); break;
    case 1: kf_walk(slot); break;
    case 2: kf_state_end(slot); break;
    }
}

// Face the player (0x2082f64).
static void kf_face_player(u8* slot)
{
    U8(slot, 7) |= 0x40;
    const short a = kf_angle(I32(BODY(slot), 0x30), I32(BODY(slot), 0x38), 0, 0);
    const short d = (short)(a - S16(BODY(slot), 0x44));
    const unsigned short hi = (unsigned short)((d + 0x30) & 0xfff);
    const unsigned short lo = (unsigned short)((d - 0x30) & 0xfff);
    if (hi == 0 || lo == 0 || (((hi ^ lo) & 0x800) != 0 && kf_fold((unsigned short)d) < 0x400)) {
        kf_step_done(slot);
    } else {
        kf_turn_to(slot, (unsigned short)a);
    }
}

// The attack +0x93 from the attack list (0x2082ee0): its animation, its
// record into +0x98.., its damage index into +0x9a.
static void kf_attack_start(u8* slot)
{
    const u8* a = PTR(slot, 0x24) + U8(BODY(slot), 0x93) * 0xc;
    kf_play(slot, a[0], 0, 0);
    U16(slot, 0x98) = U16(a, 4);
    S16(slot, 0x9a) = (short)(signed char)((a[3] == 0) ? U8(slot, 0x14) : U8(slot, 0x15));
    U8(slot, 0x9c) = a[8];
    U8(slot, 0x9e) = a[10];
    U8(slot, 0x9f) = a[0xb];
    kf_step(slot);
}

// State 3: attack (0x2083054).
static void kf_state_attack(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:                                                             // 0x208302c
        if (U8(BODY(slot), 0x93) < U8(slot, 0x23)) kf_step(slot);
        else kf_state_end(slot);
        kf_face_player(slot);
        break;
    case 1: kf_face_player(slot); break;
    case 2: kf_attack_start(slot); kf_wait_anim(slot); break;
    case 3: kf_wait_anim(slot); break;
    case 4: kf_state_end(slot); break;
    }
}

// Play entry +0x93 (0x2082e2c).
static void kf_play_93(u8* slot)
{
    kf_play(slot, U8(BODY(slot), 0x93), 0, 0);
    kf_step(slot);
}

// State 4: flinch (0x2082e60).
static void kf_state_flinch(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: kf_play_93(slot); kf_wait_anim(slot); break;
    case 1: kf_wait_anim(slot); break;
    case 2: kf_state_end(slot); break;
    }
}

// Up off the floor, or dead (0x2082d28).
static void kf_down_end(u8* slot)
{
    if (S16(BODY(slot), 0x94) < 1) {
        U8(BODY(slot), 0x90) = 2;
        KnifeEnemy_SetState(slot, 10);
    } else {
        kf_state_end(slot);
    }
}

// Knocked down (0x2082bb8): drops to the floor from a height, turns to
// face away from the camera, and slumps against a wall (+7 bit 7).
static void kf_knocked(u8* slot)
{
    kf_turn_to(slot, 0x800);
    if (I32(slot, 0x1c8) < 0) {
        U8(slot, 5) |= 8;
        u8* body = BODY(slot);
        I32(body, 0x34) -= I32(slot, 0x1c8) / I32(slot, 0x1cc) - 1;
        if (I32(body, 0x34) >= 0) {
            I32(slot, 0x1cc) = 0;
            I32(slot, 0x1c8) = 0;
            I32(body, 0x34) = 0;
            U8(slot, 5) &= 0xf7;
        }
    }
    if ((U8(slot, 7) & 0x80) != 0 && (unsigned int)kf_frame() < 0xe) kf_play_new(slot, 0x12, 0, 0);
    if (kf_anim_ending()) kf_step(slot);
}

// State 6: dropped (0x2082ce0).
static void kf_state_dropped(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:                                                             // 0x2082c98
        kf_play(slot, U8(BODY(slot), 0x93), 0, 0);
        I32(slot, 0x1c8) = I32(BODY(slot), 0x34);
        I32(slot, 0x1cc) = 0xc;
        kf_step(slot);
        kf_knocked(slot);
        break;
    case 1: kf_knocked(slot); break;
    case 2: kf_down_end(slot); break;
    }
}

// Turn round, play to the end (0x2082afc).
static void kf_turn_round(u8* slot)
{
    kf_turn_to(slot, 0x800);
    if (kf_anim_ending()) kf_step_done(slot);
}

// State 7: turn back (0x2082b70).
static void kf_state_turn(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: kf_play(slot, 0xf, 0, 0); kf_step(slot);                    // 0x2082b40
            kf_turn_round(slot); break;
    case 1: kf_turn_round(slot); break;
    case 2: kf_state_end(slot); break;
    }
}

// State 8 (0x2082ab4).
static void kf_state_8(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:                                                             // 0x2082a78
        kf_play(slot, 0x10, 0, 0);
        U8(slot, 0xd) |= 0x40;
        kf_step(slot);
        kf_wait_anim(slot);
        break;
    case 1: kf_wait_anim(slot); break;
    case 2: U8(slot, 0xd) &= 0xbf; kf_state_end(slot); break;           // 0x2082a60
    }
}

// Sidestep toward the slot's position (0x2082910 / 0x208284c): turn at the
// turning speed, one way or the other by +0x93, until the yaw swings past
// straight ahead (0x2082910) or round behind (0x208284c).
static void kf_side_turn(u8* slot, bool ahead)
{
    const unsigned short was = U16(BODY(slot), 0x44);
    const short step = (U8(BODY(slot), 0x93) == 0) ? (short)-S16(slot, 0x20) : S16(slot, 0x20);
    short at[3];
    kf_position_xyz(slot, at);
    const short a = kf_angle(I32(BODY(slot), 0x30), I32(BODY(slot), 0x38), at[0], at[2]);
    if (kf_fold((unsigned short)((((int)(short)was - (int)a) * 0x10000) >> 0x10)) > 0x80)
        kf_turn_by(slot, (unsigned short)step);
    if (((was ^ U16(BODY(slot), 0x44)) & 0x800) != 0) {
        const int f = kf_fold(U16(BODY(slot), 0x44));
        if (ahead && f < 0x401) kf_step(slot);
        if (!ahead && f > 0x400) kf_step_done(slot);
    }
}

// State 9 (0x2082a10).
static void kf_state_9(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:                                                             // 0x20829c4
        kf_play_new(slot, 2, 0, 0);
        U8(BODY(slot), 0x93) = (I32(BODY(slot), 0x38) < 1) ? 1 : 0;
        kf_step(slot);
        kf_side_turn(slot, true);
        break;
    case 1: kf_side_turn(slot, true); break;
    case 2: kf_side_turn(slot, false); break;
    case 3: kf_state_end(slot); break;
    }
}

// Walk the path, with no reach check (0x2083138).
static void kf_walk_path(u8* slot)
{
    short at[3];
    kf_position_xyz(slot, at);
    int p[3] = { at[0], at[1], at[2] };
    const unsigned int far = kf_distance(slot, p);
    if (far < 0x200) {
        U8(BODY(slot), 0x93) = 0;
        kf_step(slot);
    } else if (at[0] <= I32(BODY(slot), 0x30)) {
        U8(BODY(slot), 0x93) = 0;
        kf_step(slot);
    }
    const short a = kf_angle(I32(BODY(slot), 0x30), I32(BODY(slot), 0x38), at[0], at[2]);
    if (far > 0x600 || kf_fold((unsigned short)(short)((a - S16(BODY(slot), 0x44)) & 0xfff)) > 0x100)
        kf_turn_to(slot, (unsigned short)a);
    U8(BODY(slot), 0x93) = (u8)(U8(BODY(slot), 0x93) + 1);
    if (U8(BODY(slot), 0x93) > 0xf0) {
        U8(BODY(slot), 0x93) = 0;
        kf_step(slot);
    }
}

// Turn on the spot, by +0x93 one way or the other, until well round (0x2082514).
static void kf_spin(u8* slot)
{
    const short step = (U8(BODY(slot), 0x93) == 0) ? S16(slot, 0x20) : (short)-S16(slot, 0x20);
    kf_turn_by(slot, (unsigned short)step);
    if (kf_fold((unsigned short)S16(BODY(slot), 0x44)) > 0x300) kf_step(slot);
}

// State 15 (0x208259c).
static void kf_state_15(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: kf_play_new(slot, 2, 0, 0); kf_step(slot);                  // 0x20830b0
            kf_walk_path(slot); break;
    case 1: kf_walk_path(slot); break;
    case 2:                                                             // 0x208256c
        U8(BODY(slot), 0x93) = (I32(BODY(slot), 0x38) > 0) ? 0 : 1;
        kf_step(slot);
        kf_spin(slot);
        break;
    case 3: kf_spin(slot); break;
    case 4: kf_state_end(slot); break;
    }
}

// Count the entry's timer down while the list holds it back (0x2082610).
static void kf_entry_wait(u8* slot)
{
    S16(slot, 10) = (short)(S16(slot, 10) - 1);
    if (S16(slot, 10) > 0 &&
        (signed char)(U8(kf_manager(), 0xe8) - U8(kf_manager(), 0xe9)) < S8(slot, 0xc)) {
        if (kf_anim_ended()) kf_play(slot, U8(BODY(slot), 0xa1), 0, 0);
        return;
    }
    kf_step_done(slot);
}

// State 16: waiting to come on (0x20826a8).
static void kf_state_16(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:                                                             // 0x2082690, 0x2082df8
        U8(slot, 0xd) |= 0x20;
        kf_play(slot, U8(BODY(slot), 0x93), 0, 1);
        kf_step(slot);
        kf_entry_wait(slot);
        break;
    case 1: kf_entry_wait(slot); break;
    case 2: U8(slot, 0xd) &= 0xdf; kf_state_end(slot); break;           // 0x20825f8
    }
}

// ---- what every enemy does ------------------------------------------------------
// Its record set up (0x2083748): the pointers into itself, the animation
// list's first entry, the defaults the kinds then change.
static void kf_enemy_common_setup(u8* slot)
{
    u8* body = BODY(slot);
    if (U8(body, 10) > 7) U8(body, 10) = 0;
    PTR(slot, 0x40) = slot;
    U8(slot, 0x44) = 0;
    U8(slot, 0x45) = 1;
    U8(slot, 0x46) = 0;
    U8(slot, 0x47) = U8(body, 9);
    PTR(slot, 0x48) = slot + 0x8c;          // the body's mark and defence
    PTR(slot, 0x4c) = slot + 0x98;          // the attack being made
    PTR(slot, 0x50) = slot + 0xa0;          // the hit taken
    S16(slot, 0x58) = 0;
    S16(slot, 0x70) = 1;
    U8(slot, 0x54) = 0;
    U8(slot, 0x55) = 0;
    I32(slot, 0x90) = 0x3f800000;           // 1.0
    I32(slot, 0x8c) = I32(slot, 0x90);
    for (int i = 0; i < 5; i++) {           // the attack spheres
        PTR(slot, 0x5c + i * 4) = slot + 0xbc + i * 8;
        U8(slot, 0xbc + i * 8) = 7;
        PTR(slot, 0xc0 + i * 8) = slot + 0x114 + i * 0x10;
    }
    for (int i = 0; i < 6; i++) {           // the body's hit parts
        PTR(slot, 0x74 + i * 4) = slot + 0xe4 + i * 8;
        U8(slot, 0xe4 + i * 8) = 7;
        PTR(slot, 0xe8 + i * 8) = slot + 0x164 + i * 0x10;
    }
    U8(body, 0x98) = 0;
    kf_play(slot, 0, 0, 1);
    kf_animate(slot);
    kf_animate(slot);
    S16(slot, 0x18) = 0;
    U8(slot, 0x17) = 0x1f;
    S16(slot, 0x20) = 0x40;
    S16(slot, 0x10) = 0x800;
    S16(slot, 0x12) = 0xb00;
    U8(slot, 0x16) = 0;
    PTR(slot, 0x28) = NULL;
    S16(slot, 8) = 600;
    kf_armour_off(slot);
    if (S16(slot, 10) < 1) {
        kf_entry_move(slot);
    } else {
        KnifeEnemy_SetState(slot, 0x10);
        U8(body, 0x93) = 0;
    }
    U8(body, 0x90) = 1;
}

// The entry's way on (0x2083da8): its position's +5 names a move (state
// 0xe), or it walks on (state 2).
static bool kf_entry_move(u8* slot)
{
    const u8* pos = kf_position(kf_slot_position(slot));
    if (pos == NULL || pos[5] == 0xff) {
        KnifeEnemy_SetState(slot, 2);
        return false;
    }
    KnifeEnemy_SetState(slot, 0xe);
    U8(BODY(slot), 0x93) = pos[5];
    return true;
}

// The window of a critical hit and the blow's landing, every update
// (0x2082144): on the entry's LAND frame the attack is live (+0x58, a new hit
// serial in +0x54); from its CRIT frame the body's mark is 2 for 20 frames
// while the attack can still be stopped (+7 bit 0). Footstep and voice
// sounds on their frames.
static void kf_windows(u8* slot)
{
    const u8* const* lists = (const u8* const*)PTR(slot, 0x34);
    const unsigned int n = U8(BODY(slot), 0xa1);
    const unsigned int f = (unsigned int)kf_frame() & 0xff;
    const u8* e = lists[0] + n * 8;
    if (e[3] != 0xff && f == e[3]) {
        S16(slot, 0x58) = 1;
        U8(slot, 0x54) = kf_hit_serial();
        kf_armour_off(slot);
    }
    if (e[4] != 0xff && f == e[4] && (U8(slot, 7) & 1) != 0) U8(PTR(slot, 0x48), 8) = 2;
    if (e[4] != 0xff && f == (unsigned int)e[4] + 0x14) U8(PTR(slot, 0x48), 8) = 0;
    const int pos[3] = { I32(BODY(slot), 0x30), I32(BODY(slot), 0x34), I32(BODY(slot), 0x38) };
    const u8* snd = lists[1] + n * 8;
    for (int i = 0; i < 2; i++) {
        if (snd[4 + i] != 0xff && f == snd[4 + i]) KnifeSound_At(snd[6 + i], pos);   // 0x2091bd0
    }
    int x = I32(BODY(slot), 0x30); if (x < 0) x = -x;
    int z = I32(BODY(slot), 0x38); if (z < 0) z = -z;
    if (x < 0x3000 && z < 0x2000) {
        for (int i = 0; i < 4; i++) {
            if (snd[i] != 0xff && f == snd[i]) KnifeSound_At(U8(slot, 6), pos);
        }
    }
}

// ---- the quake (0x2090a64 / 0x2090ad4 / 0x2090ab8) -------------------------------
// A countdown (0x2137e88, up to 0x25) picks a shake from 0x2120090: the
// picture moves by it (0x20b87d4) and every standing enemy by it x -0x48
// (kf_enemy_tail), so the room seems to jump. Started by heavy blows, the
// player's bites and Yawn's slams; one step down each update (0x208a2bc).
static const signed char s_quakeTable[0x26] = {
    0, -1, 0, -1, 0, 1, 0, -1, 0, 1, 0, -2, 0, 2, 0, -3, 0, 3, 0,
    -4, 0, 4, 0, -5, 0, 5, 0, -6, 0, 6, 0, -7, 0, 7, 0, -8, 0, 8,
};
static int s_quake = 0;
static int s_quakeShown = 0;                    // the picture's, as last put (0x20b87d4)

static void kf_quake(int n)                                             // 0x2090ad4
{
    if (n > 0x25) n = 0x25;
    s_quake = n;
    s_quakeShown = s_quakeTable[n];
}

static void kf_quake_step(void)                                         // 0x2090a64
{
    s_quakeShown = s_quakeTable[s_quake];
    if (s_quake != 0) s_quake--;
}

static bool kf_quaking(void) { return s_quake > 0; }                    // 0x2090a9c

// The height a standing enemy is put at (0x2090ab8).
static int kf_floor_bob(void) { return s_quakeTable[s_quake]; }

// How far the picture is moved, in DS pixels, up positive.
int KnifeFight_Quake(void) { return s_quakeShown; }

// Where a model node is in the world, with an offset at the node and the
// slot's part-offset table (+0x28) applied (0x2084564).
static void kf_node_position(u8* slot, u8* out, unsigned int node)
{
    int local[3] = { 0, 0, 0 };
    int at[3];
    const short* table = (const short*)PTR(slot, 0x28);
    if (table == NULL) {
        KnifeModel_NodeWorld(BODY(slot), node, local, at);              // 0x2091448
    } else {
        const unsigned int nodes = KnifeModel_NodeCount(BODY(slot));    // 0x2082054
        unsigned int u = 0;
        while ((unsigned int)(table[u * 8] & 0xff) < nodes) {
            if (node == (unsigned int)(table[u * 8] & 0xff)) {
                local[0] = table[u * 8 + 1] << 12;
                local[1] = table[u * 8 + 2] << 12;
                local[2] = table[u * 8 + 3] << 12;
                break;
            }
            u++;
        }
        KnifeModel_NodeWorld(BODY(slot), node, local, at);              // 0x2091310
        if ((table[u * 8] >> 8) != 0) at[0] = I32(BODY(slot), 0x30);
        at[0] += table[u * 8 + 4];
        at[1] += table[u * 8 + 5];
        at[2] += table[u * 8 + 6];
    }
    I32(out, 0) = at[0];
    I32(out, 4) = at[1];
    I32(out, 8) = at[2];
}

// The body's hit parts and, while its blow is live, the attack's spheres
// (0x2084430): parts from the kind's table (+0x1c4: node, radius), spheres
// of 500 at the attack record's nodes (its bytes 1 and 2).
static void kf_hit_parts(u8* slot)
{
    if ((U8(slot, 0xd) & 0x20) != 0 || (U8(slot, 7) & 0x10) != 0) {
        S16(slot, 0x70) = 0;
    } else {
        S16(slot, 0x70) = 1;
        const int* parts = (const int*)PTR(slot, 0x1c4);
        for (int i = 0; i < S16(slot, 0xba); i++) {
            u8* part = PTR(slot, 0xe8 + i * 8);
            I32(part, 0xc) = parts[i * 2 + 1];
            kf_node_position(slot, part, (unsigned int)parts[i * 2] & 0xff);
        }
    }
    if ((U8(slot, 5) & 2) == 0) {
        S16(slot, 0x58) = 0;
    } else if (S16(slot, 0x58) != 0) {
        S16(slot, 0x5a) = 0;
        S16(slot, 0xb8) = 0;
        const u8* attack = PTR(slot, 0x24) + U8(BODY(slot), 0x93) * 0xc;
        for (int i = 0; i < 2; i++) {
            if (attack[1 + i] == 0xff) continue;
            u8* sphere = PTR(slot, 0xc0 + S16(slot, 0xb8) * 8);
            I32(sphere, 0xc) = 500;
            kf_node_position(slot, sphere, attack[1 + i]);
            S16(slot, 0x5a) = (short)(S16(slot, 0x5a) + 1);
            S16(slot, 0xb8) = (short)(S16(slot, 0xb8) + 1);
        }
    }
}

// After every update of an enemy (0x2083670).
static void kf_enemy_tail(u8* slot)
{
    if (S8(slot, 0x1e) > 0) {                                           // 0x2083f50
        KnifeEnemy_Push(slot, 0, 0);                                    // 0x2084a1c
        U8(slot, 0x1e) = (u8)(U8(slot, 0x1e) - 1);
    }
    kf_animate(slot);
    U8(slot, 7) &= 0xbf;
    U8(slot, 7) &= 0x7f;
    int wall[2];
    if ((U8(slot, 7) & 0x10) == 0 &&
        KnifeEnemy_WallAhead(BODY(slot) + 0x30, S16(slot, 8), wall) > 0 && wall[0] < -0xc00)
        U8(slot, 7) |= 0x80;
    if ((U8(slot, 5) & 8) == 0) I32(BODY(slot), 0x34) = kf_floor_bob() * -0x48;
    kf_windows(slot);
    kf_hit_parts(slot);
    KnifeHit_Queue(slot + 0x40);                                        // 0x208756c
    if (U8(BODY(slot), 10) > 6) U8(slot, 0xd) = (u8)((U8(slot, 0xd) & 0xfe) | 1);
}

// The flinch an attack gives (0x2084024): an entry of the animation list,
// or 0xff for none.
static unsigned int kf_flinch_for(u8* slot, const u8* hit)
{
    if (hit[6] == 0x12 && U8(PTR(slot, 0x48), 8) == 2) return 4;
    switch (U16(hit, 2) & 0xf) {
    case 1:
        if ((U8(slot, 0xd) & 4) != 0) return 0xff;
        return (hit[5] == 0) ? 9 : 4;
    case 2:
        if ((U8(slot, 0xd) & 2) != 0) return 0xff;
        switch (hit[4]) {
        case 0: return 4;
        case 2: return 9;
        case 3: case 4: case 5: return (hit[5] == 0) ? 6 : 8;
        case 6: return 10;
        case 1: case 7: case 8: return (hit[5] == 0) ? 5 : 7;
        default: return 4;
        }
    case 5:
        if ((U8(slot, 0xd) & 0x10) != 0) return 0xff;
        return 4;
    case 6:
        if ((U8(slot, 0xd) & 8) != 0) return 0xff;
        return (kf_fold(U16(BODY(slot), 0x44)) > 0x400) ? 9 : 10;
    default:
        return 9;
    }
}

// A kill (0x2083e48): the list's count, the positions freed, the fight's
// end when it was the last, the score.
static void kf_slot_killed(u8* slot)
{
    u8* m = kf_manager();
    U8(m, 0xe9) = (u8)(U8(m, 0xe9) - 1);
    kf_leave_path(slot);
    const u8 group = U8(PTR(m, 0xdc) + U8(slot, 0x30) * 0x10, 6);
    U8(m, 0x11c + group) = (u8)(U8(m, 0x11c + group) - 1);
    if (S8(m, 0x11c + group) < 0) U8(m, 0x11c + group) = 0;
    if ((U16(PTR(m, 0xd4), 6) <= U8(m, 0xe8) && U8(m, 0xe9) == 0) || (U8(slot, 7) & 8) != 0)
        kf_stop_clock();
    KnifeScore_Kill(slot);                                              // 0x208e158
    const bool critical = U8(PTR(slot, 0x50), 6) == 0x12 && U8(PTR(slot, 0x48), 8) == 2 &&
                          (U8(slot, 0xd) & 1) == 0;
    KnifeSound_Death(kf_kind_enemy(U8(BODY(slot), 9)), critical);       // 0x2095798 / 0x2095808
}

// A hit taken, every update before the state (0x2084184): the damage off
// health and onto the stagger total; dead, flinching or knocked down. A
// critical slash (attack 0x12 while the mark is 2) kills outright.
static void kf_take_hit(u8* slot)
{
    if ((U8(slot, 0x44) & 2) == 0 && (U8(slot, 0x44) & 8) == 0) return;
    if ((U8(slot, 5) & 4) != 0) return;
    if ((U8(slot, 0xd) & 0x40) != 0) return;
    if (U8(BODY(slot), 0x91) == 8) return;
    const u8* hit = PTR(slot, 0x50);
    short damage;
    if (U8(PTR(slot, 0x48), 8) == 2 && (U8(slot, 0xd) & 1) != 0)
        damage = KnifePlayer_CriticalDamage();                          // 250 x the player's
    else
        damage = S16(hit, 0);
    S16(BODY(slot), 0x94) = (short)(S16(BODY(slot), 0x94) - damage);
    S16(slot, 0x18) = (short)(S16(slot, 0x18) + damage);
    if (hit[6] != 0x12 || U8(PTR(slot, 0x48), 8) != 2 || (U8(slot, 0xd) & 1) != 0) {
        if (S16(BODY(slot), 0x94) < 1) {
            KnifeEnemy_SetState(slot, 5);
            U8(BODY(slot), 0x93) = (u8)kf_flinch_for(slot, hit);
            kf_slot_killed(slot);
            return;
        }
        if (S16(slot, 0x18) < S16(slot, 0x1a) && (U8(slot, 5) & 8) == 0) {
            U8(slot, 7) &= 0xfe;
            const unsigned int fl = kf_flinch_for(slot, hit);
            if (fl < 0x13) {
                KnifeEnemy_SetState(slot, 4);
                U8(BODY(slot), 0x93) = (u8)fl;
            } else {
                U8(slot, 0x1c) = 4;
                U8(slot, 0x1d) = 1;
            }
            if ((U8(slot, 7) & 0x20) != 0) return;
            U8(slot, 0x1e) = 0;
            U8(slot, 0x1f) = (u8)(hit[2] & 0xf);
            return;
        }
        S16(slot, 0x18) = 0;
        KnifeEnemy_SetState(slot, 5);
        U8(BODY(slot), 0x93) = (u8)kf_flinch_for(slot, hit);
        return;
    }
    S16(BODY(slot), 0x94) = 0;
    kf_slot_killed(slot);
    KnifeEnemy_SetState(slot, 6);
    const unsigned int type = U16(hit, 2) & 0xf;
    if (type == 1 || type != 2) {
        U8(BODY(slot), 0x93) = (I32(BODY(slot), 0x38) < 1) ? 0xd : 0xe;
        return;
    }
    switch (hit[4]) {
    case 3: case 4: case 5: U8(BODY(slot), 0x93) = 0xe; return;
    case 2: case 6: U8(BODY(slot), 0x93) = (I32(BODY(slot), 0x38) < 1) ? 0xd : 0xe; return;
    default: U8(BODY(slot), 0x93) = 0xd; return;
    }
}

// The attack being made was stopped (0x2083f84): a dog's leap hit in the
// air (state 0xb), and the critical window shut.
static void kf_attack_stopped(u8* slot)
{
    const u8 f = U8(slot, 0x44);
    if ((f & 1) == 0 && (f & 4) == 0) return;
    if ((f & 4) != 0 && (U16(PTR(slot, 0x4c), 0) & 0xf) == 3 && kf_player_state() != 5)
        KnifeEnemy_SetState(slot, 0xb);
    if (U8(BODY(slot), 9) == 4) {
        const u8 ps = kf_player_state();
        if (ps != 2 && ps != 4) return;
    }
    U8(slot, 7) &= 0xfe;
    U8(PTR(slot, 0x48), 8) = 0;
    kf_armour_off(slot);
}

// ---- leaving the fight ------------------------------------------------------------
// The shadow under a body (0x2091624 on body +0x54): shown, alpha 20, its
// size by two factors of 4096.
static void kf_shadow(u8* body, float w, float d)
{
    u8* sh = body + 0x54;
    U8(sh, 0x2e) = 1;
    U8(sh, 0x30) = 0;
    U8(sh, 0x2f) = 0x14;
    U16(sh, 0x2c) = 0;
    U16(sh, 0x32) = 0;
    U16(sh, 0x34) = 0;
    I32(sh, 0x24) = (int)(4096.0f * w);
    I32(sh, 0x28) = (int)(4096.0f * d);
}

// State 10: the body lies while its shadow fades (0x208280c / 0x2082798),
// then it is gone (0x20835ec): its group's state set, the body flagged for
// the list to free (stage 3).
static void kf_enemy_gone(u8* slot)
{
    u8* body = BODY(slot);
    if (U8(body, 0x91) == 10 && U8(body, 0x92) != 0xff) {
        if (U8(body, 0x92) == 0) kf_step(slot);                         // 0x20827f8
        else if (U8(body, 0x92) != 1) { kf_state_end(slot); return; }
        int a = (S8(body, 0x54 + 0x2f) - 1);
        if (a < 0) a = 0;
        U8(body, 0x54 + 0x2f) = (u8)a;
        U8(slot, 0x17) = (u8)(U8(slot, 0x17) - 1);
        if (U8(slot, 0x17) < 2) kf_step(slot);
        return;
    }
    u8* m = kf_manager();
    U8(body, 0xb) = 0;
    kf_group_state(m, U8(slot, 0x22), 1);                               // 0x2084fb4
    if ((U8(slot, 7) & 8) != 0) U8(m, 0xea) = (u8)((U8(m, 0xea) & 0xfe) | 1);
    U8(body, 0x90) = 3;
}

// ---- the zombie (kinds 0, 5, 6, 7) --------------------------------------------
// Its lists (0x212d43c: animations 0x212d4ec, sounds 0x212d58c), attacks
// (0x212d444), hit parts (0x212d45c) and part offsets (0x212d47c).
static const u8 s_zombieAnims[20][8] = {
    {  0, 0,    1, 0xff, 0xff }, { 24, 1,    1, 0xff, 0xff }, { 35, 1,    1, 0xff, 0xff },
    { 31, 2,    0,   23,   20 }, { 33, 3, 0x10, 0xff, 0xff }, { 22, 3, 0x10, 0xff, 0xff },
    { 21, 3, 0x10, 0xff, 0xff }, { 28, 3, 0x10, 0xff, 0xff }, { 27, 3, 0x10, 0xff, 0xff },
    {  3, 3, 0x10, 0xff, 0xff }, { 23, 3, 0x10, 0xff, 0xff }, { 34, 3,    0, 0xff, 0xff },
    { 19, 3,    0, 0xff, 0xff }, { 25, 3, 0x10, 0xff, 0xff }, { 26, 3, 0x10, 0xff, 0xff },
    { 29, 1,    1, 0xff, 0xff }, { 15, 3,    0, 0xff, 0xff }, { 30, 2, 0x20,   40,   36 },
    { 32, 3, 0x10, 0xff, 0xff }, {  8, 3,    0, 0xff, 0xff },
};
static const u8 s_zombieSounds[20][8] = {
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 },
    {    5,   22, 0xff, 0xff, 0xff, 0xff,  0, 0 }, { 0xff, 0xff, 0xff, 0xff,   10, 0xff, 12, 0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 13, 0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 13, 0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 13, 0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 13, 0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 13, 0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 13, 0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 13, 0 }, { 0xff, 0xff, 0xff, 0xff,    2,   39, 13, 4 },
    { 0xff, 0xff, 0xff, 0xff,    2,   39, 13, 4 }, { 0xff, 0xff, 0xff, 0xff,    2,   16, 13, 68 },
    { 0xff, 0xff, 0xff, 0xff,    2,   16, 13, 68 }, {   21,   57, 0xff, 0xff, 0xff, 0xff,  0, 0 },
    {   24,   46, 0xff, 0xff, 0xff, 0xff,  0, 0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff,  8, 0 },
    { 0xff, 0xff, 0xff, 0xff,    2,   44, 68, 4 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 },
};
static const u8* const s_zombieLists[2] = { &s_zombieAnims[0][0], &s_zombieSounds[0][0] };
static const u8 s_zombieAttacks[2][12] = {
    {  3, 9, 0xff, 0, 0, 0, 0, 0, 0, 0, 12, 0 },
    { 17, 9, 0xff, 1, 0, 0, 0, 0, 0, 0,  0, 0 },
};
// node, radius
static const int s_zombieParts[4][2] = { { 9, 550 }, { 8, 550 }, { 11, 200 }, { 14, 200 } };
// node | flag << 8, offset at the node (x, y, z), offset after (x, y, z), 0
static const short s_zombieOffsets[3][8] = {
    { 9 | (0 << 8), 0, 0, 0, -704, 0, 0, 0 },
    { 8 | (1 << 8), 0, 0, 0, -704, 0, 0, 0 },
    { 0xff, 0, 0, 0, 0, 0, 0, 0 },
};
// HP, stagger limit, chance out of 32, normal | strong damage index << 8 (0x212d4ac)
static const short s_zombieStats[8][4] = {
    { 160, 160,  0, 6 | (10 << 8) }, { 320, 160,  0, 6 | (10 << 8) },
    { 240, 240, 12, 6 | (10 << 8) }, { 320, 360,  0, 8 | (10 << 8) },
    { 320, 360, 12, 8 | (12 << 8) }, { 360, 360,  0, 6 | (10 << 8) },
    { 800, 360, 12, 9 | (13 << 8) }, { 900, 360, 12, 9 | (13 << 8) },
};

// Zombie setup (0x207d690).
static void kf_zombie_setup(u8* slot)
{
    PTR(slot, 0x34) = (u8*)s_zombieLists;
    U8(slot, 0x38) = 0x14;
    PTR(slot, 0x24) = (u8*)s_zombieAttacks;
    U8(slot, 0x23) = 2;
    PTR(slot, 0x1c4) = (u8*)s_zombieParts;
    U8(slot, 6) = (U8(BODY(slot), 9) == 5) ? 10 : 5;
    kf_enemy_common_setup(slot);
    S16(slot, 0x5a) = 1;
    S16(slot, 0x72) = 4;
    S16(slot, 0xb8) = 1;
    S16(slot, 0xba) = 4;
    if (U8(BODY(slot), 9) == 6) I32(PTR(slot, 0x48), 4) = 0x3f400000;  // Forest takes 0.75
    const short* st = s_zombieStats[U8(BODY(slot), 10) & 7];
    S16(BODY(slot), 0x94) = st[0];
    S16(slot, 0x1a) = st[1];
    U8(slot, 0x16) = (u8)st[2];
    U8(slot, 0x14) = (u8)(st[3] & 0xff);
    U8(slot, 0x15) = (u8)(st[3] >> 8);
    S16(slot, 0x10) = 0xa04;
    S16(slot, 0x12) = 0xb6b;
    PTR(slot, 0x28) = (u8*)s_zombieOffsets;
    I32(slot, 0x1cc) = 0x78;
    kf_shadow(BODY(slot), 2.2f, 1.6f);
    if (S16(slot, 10) > 0) {
        if (!kf_entry_move(slot)) {
            KnifeEnemy_SetState(slot, 0x10);
            U8(BODY(slot), 0x93) = 0;
        } else {
            KnifeEnemy_SetState(slot, 0x10);
            U8(slot, 5) |= 4;
            U8(BODY(slot), 0x93) = 0x13;
        }
    }
}

// ---- the zombie's own states ---------------------------------------------------
// State 5: hit down (0x207cffc).
static void kf_zombie_down(u8* slot)
{
    u8* body = BODY(slot);
    switch (U8(body, 0x92)) {
    case 0:                                                             // 0x207cf98
        if (U8(body, 0x93) < 0x13) {
            if (U8(body, 0x93) == 4) U8(body, 0x93) = 9;
            kf_play_93(slot);
        } else {
            U8(body, 0x92) = 3;
            kf_play(slot, 0xb, 0, 1);
            kf_armour_off(slot);
        }
        U8(slot, 7) |= 2;
        break;
    case 1: kf_wait_anim(slot); break;
    case 2:                                                             // 0x2082d64
        kf_play(slot, 0xb, 0, 0);
        kf_armour_off(slot);
        I32(slot, 0x1c8) = I32(body, 0x34);
        I32(slot, 0x1cc) = 0x10;
        kf_step(slot);
        kf_wait_anim(slot);
        break;
    case 3: kf_wait_anim(slot); break;
    case 4: kf_down_end(slot); break;
    }
}

// State 12: the grab (0x207d1e4). On the entry's LAND frame the bite lands
// as an attack against the player.
static void kf_zombie_grab(u8* slot)
{
    u8* body = BODY(slot);
    switch (U8(body, 0x92)) {
    case 0:                                                             // 0x207d1a0
        kf_play_new(slot, 0x11, 0, 0);
        U8(slot, 0xd) &= 0xef;
        U8(slot, 5) = 0;
        kf_step(slot);
        kf_face_player(slot);
        break;
    case 1: kf_face_player(slot); break;
    case 2: {                                                           // 0x207d10c
        const u8* e = kf_anim_entry(slot, U8(body, 0xa1));
        if (e[3] == (unsigned int)kf_frame()) {
            const int at[3] = { I32(body, 0x30), -0x800, I32(body, 0x38) };
            KnifeEnemy_Bite(at, S16(body, 0x44), U8(slot, 0x15));       // 0x207cc80
            kf_armour_off(slot);
            U8(PTR(slot, 0x48), 8) = 0;
            kf_step(slot);
        }
        break;
    }
    case 3: kf_wait_anim(slot); break;
    case 4: kf_state_end(slot); break;
    }
}

// State 14: coming on (0x207d0bc).
static void kf_zombie_enter(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:                                                             // 0x207d080
        U8(slot, 0xd) |= 0x40;
        kf_play_new(slot, 0x13, 0, 1);
        kf_step(slot);
        if (U8(s_fight, 0x23) != 0) kf_step(slot);                      // 0x207d058, 0x2088530
        break;
    case 1: if (U8(s_fight, 0x23) != 0) kf_step(slot); break;
    case 2: kf_entry_wait(slot); break;
    case 3: U8(slot, 0xd) &= 0xbf; kf_state_end(slot); break;           // 0x2082a60
    }
}

// State 0x81: turned away (0x207cf4c).
static void kf_zombie_turned(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:                                                             // 0x207cf34, 0x2082b40
        U8(slot, 0xd) |= 0x40;
        kf_play(slot, 0xf, 0, 0);
        kf_step(slot);
        break;
    case 1: kf_turn_round(slot); break;                                 // 0x2082afc
    case 2: U8(slot, 0xd) &= 0xbf; kf_state_end(slot); break;           // 0x207cf1c
    }
}

// Is no zombie grabbing the player now (0x207cea8)?
static bool kf_no_zombie_grabbing(void)
{
    u8* m = kf_manager();
    for (unsigned int n = 0; n < 0x10; n++) {
        const u8* body = BODY(m + 0x130 + n * KF_SLOT_SIZE);
        if (body == NULL) continue;
        const u8 kind = U8(body, 9);
        if ((kind == 0 || (u8)(kind - 5) < 3) && U8(body, 0x91) == 0xc) return false;
    }
    return true;
}

// Turn back after a flinch (0x207ce5c)?
static bool kf_zombie_turns_back(u8* slot)
{
    if (kf_near_player(slot)) return true;
    if (I32(BODY(slot), 0x30) >= 0xb01) return false;
    if (I32(slot, 0x1d0) != 0) return false;
    return (kf_random() & 1) != 0;
}

// The zombie's main routine (0x207d24c), and its stages (0x207d850).
static void kf_zombie_states(u8* slot)
{
    kf_take_hit(slot);
    kf_attack_stopped(slot);
    for (;;) {
        U8(slot, 7) &= 0xfd;
        u8* body = BODY(slot);
        switch (U8(body, 0x91)) {
        case 0x00: kf_state_stand(slot); break;
        case 0x01: kf_state_walk(slot); break;
        case 0x02: kf_state_close(slot); break;
        case 0x03: kf_state_attack(slot); break;
        case 0x04: kf_state_flinch(slot); break;
        case 0x05: kf_zombie_down(slot); break;
        case 0x06: kf_state_dropped(slot); break;
        case 0x07: kf_state_turn(slot); break;
        case 0x08: kf_state_8(slot); break;
        case 0x09: kf_state_9(slot); break;
        case 0x0c: kf_zombie_grab(slot); break;
        case 0x0e: kf_zombie_enter(slot); break;
        case 0x0f: kf_state_15(slot); break;
        case 0x10: kf_state_16(slot); break;
        case 0x81: kf_zombie_turned(slot); break;
        default: break;
        }
        if (U8(body, 0x92) == 0xff) {
            switch (U8(body, 0x91)) {
            case 0x00:
            case 0x09:
                if (!kf_path_next(slot)) KnifeEnemy_SetState(slot, 0);
                else { kf_roll_chance(slot); KnifeEnemy_SetState(slot, 2); }
                break;
            case 0x01:
            case 0x02:
            case 0x0f: {
                kf_slot_position(slot);
                const u8* pos = kf_position(kf_slot_position(slot));
                switch (pos != NULL ? (pos[1] & 0xf) : 0) {
                case 1:
                case 2:
                    kf_slot_reposition(slot);
                    KnifeEnemy_SetState(slot, kf_path_next(slot) ? 2 : 0);
                    break;
                case 3:
                    kf_slot_reposition(slot);
                    if (!kf_path_next(slot)) KnifeEnemy_SetState(slot, 0);
                    else { kf_roll_chance(slot); KnifeEnemy_SetState(slot, 2); }
                    break;
                case 4: {
                    kf_slot_reposition(slot);
                    const u8* point = kf_point(U8(slot, 0x30));
                    kf_take_position(point[U8(slot, 0x31) + 7], U8(slot, 4));
                    if ((U8(slot, 7) & 4) != 0 && kf_no_zombie_grabbing()) {
                        KnifeEnemy_SetState(slot, 0xc);
                        U8(body, 0x93) = 1;
                        U8(slot, 7) &= 0xfb;
                    } else {
                        KnifeEnemy_SetState(slot, 3);
                        U8(body, 0x93) = 0;
                    }
                    break;
                }
                default: break;
                }
                break;
            }
            case 0x03:
            case 0x0c:
                if (kf_player_state() == 5) {
                    KnifeEnemy_SetState(slot, 3);
                    U8(body, 0x93) = 0;
                } else {
                    KnifeEnemy_SetState(slot, 7);
                    I32(slot, 0x1d0) = 1;
                }
                break;
            case 0x04:
            turnBack:
                if (!kf_zombie_turns_back(slot)) {
                    KnifeEnemy_SetState(slot, 2);
                    I32(slot, 0x1d0) = 0;
                } else {
                    KnifeEnemy_SetState(slot, 7);
                    I32(slot, 0x1d0) = 1;
                }
                break;
            case 0x05:
            case 0x0e:
                KnifeEnemy_SetState(slot, 8);
                break;
            case 0x07:
            case 0x81:
                kf_roll_chance(slot);
                KnifeEnemy_SetState(slot, 2);
                I32(slot, 0x1d0) = 0;
                break;
            case 0x08:
                if (kf_fold(U16(body, 0x44)) > 0x3ff) {
                    I32(slot, 0x1d0) = 1;
                    goto turnBack;
                }
                KnifeEnemy_SetState(slot, 0x81);
                break;
            case 0x10:
                if (kf_entry_move(slot)) U8(body, 0x93) = 0x13;
                break;
            default:
                break;
            }
        }
        if ((U8(slot, 7) & 2) == 0) {
            kf_enemy_tail(slot);
            return;
        }
    }
}

static void kf_zombie(u8* slot)                                         // 0x207d850
{
    switch (U8(BODY(slot), 0x90)) {
    case 0: kf_zombie_setup(slot); kf_zombie_states(slot); break;
    case 1: kf_zombie_states(slot); break;
    case 3: break;
    default: kf_enemy_gone(slot); break;                                // 0x20835ec
    }
}

// ---- what the Hunter and the others share -----------------------------------------
// Moved along the yaw by `distance` (0x2084a1c): RotY of (distance, 0, 0),
// unless the facing is locked (+7 bit 6).
void KnifeEnemy_Push(u8* slot, int yaw, int distance)
{
    if ((U8(slot, 7) & 0x40) != 0) return;
    const int a = yaw & 0xfff;
    const int c = KnifeMath_Cos(a), s = KnifeMath_Sin(a);
    const long long d = (long long)distance << 12;
    const int vx = (int)((d * c) >> 12);
    const int vz = (int)((d * -s) >> 12);
    I32(BODY(slot), 0x30) += vx >> 12;
    I32(BODY(slot), 0x38) += vz >> 12;
}

// Falling: +0x1c8 down onto the height, 0x40 more each update up to 0x300
// (0x207da14).
static void kf_fall(u8* slot)
{
    I32(BODY(slot), 0x34) += I32(slot, 0x1c8);
    I32(slot, 0x1c8) = (I32(slot, 0x1c8) < 0x300) ? I32(slot, 0x1c8) + 0x40 : 0x300;
}

// State 5 for those who are not zombies (0x2082db0): knocked down.
static void kf_state_knocked(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:                                                             // 0x2082d64
        kf_play(slot, 0xb, 0, 0);
        kf_armour_off(slot);
        I32(slot, 0x1c8) = I32(BODY(slot), 0x34);
        I32(slot, 0x1cc) = 0x10;
        kf_step(slot);
        kf_knocked(slot);
        break;
    case 1: kf_knocked(slot); break;
    case 2: kf_down_end(slot); break;
    }
}

// State 14 for the others: an entry move, played to its end (0x2082708).
static void kf_state_entry(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:                                                             // 0x20826f0, 0x2082df8
        U8(slot, 0xd) |= 0x40;
        kf_play(slot, U8(BODY(slot), 0x93), 0, 1);
        kf_step(slot);
        kf_wait_anim(slot);
        break;
    case 1: kf_wait_anim(slot); break;
    case 2: U8(slot, 0xd) &= 0xbf; kf_state_end(slot); break;           // 0x2082a60
    }
}

// ---- the Hunter (kind 1) ----------------------------------------------------------
// Its lists (0x212d634: animations 0x212d76c, sounds 0x212d85c), attacks
// (0x212d70c), hit parts (0x212d65c), part offsets (0x212d6bc), stats
// (0x212d67c) and leap chances by variant (0x212d62c).
static const u8 s_hunterAnims[30][8] = {
    {  0, 0, 11, 0xff, 0xff }, {  2, 1,  5, 0xff, 0xff }, {  1, 1,  1, 0xff, 0xff },
    { 37, 2,  0,   18,   16 }, { 29, 3, 16, 0xff, 0xff }, { 42, 3, 16, 0xff, 0xff },
    { 41, 3, 16, 0xff, 0xff }, { 28, 3, 16, 0xff, 0xff }, { 27, 3, 16, 0xff, 0xff },
    { 30, 3, 16, 0xff, 0xff }, { 31, 3, 16, 0xff, 0xff }, { 22, 3, 16, 0xff, 0xff },
    { 23, 3, 16, 0xff, 0xff }, { 33, 3, 16, 0xff, 0xff }, { 32, 3, 16, 0xff, 0xff },
    { 43, 1,  0, 0xff, 0xff }, { 18, 3,  0, 0xff, 0xff }, { 44, 2,  0,   26,   26 },
    { 34, 3, 16, 0xff, 0xff }, { 24, 1,  0, 0xff, 0xff }, { 25, 1, 16, 0xff, 0xff },
    { 26, 1, 16, 0xff, 0xff }, { 35, 2,  0,   18,   16 }, { 36, 2,  0,   18,   16 },
    { 38, 2,  0,   18,   16 }, { 39, 2,  0,   18,   16 }, { 40, 2,  0,   18,   16 },
    { 13, 2,  0,   26,   26 }, { 11, 2,  0, 0xff, 0xff }, { 12, 1,  0, 0xff, 0xff },
};
static const u8 s_hunterSounds[30][8] = {
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    {    8,   22, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff,   15, 0xff, 72,  0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 27,  0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 27,  0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 27,  0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 27,  0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 27,  0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 27,  0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 27,  0 }, { 0xff, 0xff, 0xff, 0xff,    2,   16, 28, 24 },
    { 0xff, 0xff, 0xff, 0xff,    2,   16, 28, 24 }, { 0xff, 0xff, 0xff, 0xff,    2,   12, 28, 68 },
    { 0xff, 0xff, 0xff, 0xff,    2,   12, 28, 68 }, {   19, 0xff, 0xff, 0xff,   19, 0xff, 24,  0 },
    { 0xff, 0xff, 0xff, 0xff,   20, 0xff, 24,  0 }, { 0xff, 0xff, 0xff, 0xff,   12,   31, 23, 24 },
    { 0xff, 0xff, 0xff, 0xff,    2,   32, 68, 24 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 24,  0 },
    { 0xff, 0xff, 0xff, 0xff,   15, 0xff, 72,  0 }, { 0xff, 0xff, 0xff, 0xff,   15, 0xff, 72,  0 },
    { 0xff, 0xff, 0xff, 0xff,   15, 0xff, 72,  0 }, { 0xff, 0xff, 0xff, 0xff,   15, 0xff, 72,  0 },
    { 0xff, 0xff, 0xff, 0xff,   15, 0xff, 72,  0 }, { 0xff, 0xff, 0xff, 0xff,   12,   31, 23, 24 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 28,  0 }, {   23, 0xff, 0xff, 0xff,    2, 0xff, 28,  0 },
};
static const u8* const s_hunterLists[2] = { &s_hunterAnims[0][0], &s_hunterSounds[0][0] };
static const u8 s_hunterAttacks[8][12] = {
    { 22, 16, 0xff, 0, 2,  0, 0, 0, 4, 0, 17, 0 }, { 23, 16, 0xff, 0, 2,  0, 0, 0, 5, 0, 18, 0 },
    {  3, 16, 0xff, 0, 2,  0, 0, 0, 3, 0, 19, 0 }, { 24, 13, 0xff, 0, 2,  0, 0, 0, 8, 0, 14, 0 },
    { 25, 13, 0xff, 0, 2,  0, 0, 0, 7, 0, 16, 0 }, { 26, 13, 0xff, 0, 2,  0, 0, 0, 1, 0, 15, 0 },
    { 27, 16, 0xff, 1, 2, 64, 0, 0, 5, 0, 20, 0 }, { 17, 16,   13, 1, 2, 64, 0, 0, 5, 0, 20, 0 },
};
static const int s_hunterParts[4][2] = { { 9, 550 }, { 8, 550 }, { 12, 200 }, { 15, 200 } };
static const short s_hunterOffsets[5][8] = {
    { 16 | (0 << 8), 0, 0, 0, -448,     0, 0, 0 },
    { 13 | (0 << 8), 0, 0, 0,  448,     0, 0, 0 },
    {  9 | (1 << 8), 0, 0, 0,    0, -1216, 0, 0 },
    {  8 | (1 << 8), 0, 0, 0,    0, -1216, 0, 0 },
    { 0xff, 0, 0, 0, 0, 0, 0, 0 },
};
static const short s_hunterStats[8][4] = {
    { 400, 640,  9, 15 | (18 << 8) }, { 400, 640, 16, 15 | (18 << 8) },
    { 400, 640,  9, 15 | (18 << 8) }, { 400, 640, 19, 15 | (18 << 8) },
    { 400, 640,  0, 15 | (18 << 8) }, { 200, 640,  0, 14 | (18 << 8) },
    { 200, 640, 16, 15 | (21 << 8) }, { 800, 640, 13, 17 | (21 << 8) },
};
static const u8 s_hunterLeapChance[8] = { 0, 0, 32, 11, 0, 0, 0, 16 };

// Hunter setup (0x207e410).
static void kf_hunter_setup(u8* slot)
{
    PTR(slot, 0x34) = (u8*)s_hunterLists;
    U8(slot, 0x38) = 0x1e;
    PTR(slot, 0x24) = (u8*)s_hunterAttacks;
    U8(slot, 0x23) = 8;
    PTR(slot, 0x1c4) = (u8*)s_hunterParts;
    U8(slot, 6) = 0x16;
    kf_enemy_common_setup(slot);
    S16(slot, 0x5a) = 1;
    S16(slot, 0x72) = 4;
    S16(slot, 0xb8) = 1;
    S16(slot, 0xba) = 4;
    const short* st = s_hunterStats[U8(BODY(slot), 10) & 7];
    S16(BODY(slot), 0x94) = st[0];
    S16(slot, 0x1a) = st[1];
    U8(slot, 0x16) = (u8)st[2];
    U8(slot, 0x14) = (u8)(st[3] & 0xff);
    U8(slot, 0x15) = (u8)(st[3] >> 8);
    S16(slot, 0x20) = 0x90;
    S16(slot, 0x10) = 0xdc4;
    PTR(slot, 0x28) = (u8*)s_hunterOffsets;
    kf_shadow(BODY(slot), 3.5f, 2.75f);
    U16(BODY(slot), 0x54 + 0x32) = 0x60;                                // 0x20915f0
    U16(BODY(slot), 0x54 + 0x34) = 0;
    u8* body = BODY(slot);
    if (U8(body, 0x91) == 0xe) {
        if (U8(body, 0x93) == 0) KnifeEnemy_SetState(slot, 0x82);
        else if (U8(body, 0x93) == 1) U8(body, 0x93) = 0x1d;
    }
}

// Which attack (0x207d918): by the side it stands, one of three at random.
static void kf_hunter_pick_attack(u8* slot)
{
    const u8 r = (u8)(kf_random() % 3);
    if (I32(BODY(slot), 0x38) < 0) U8(BODY(slot), 0x93) = (r == 0) ? 1 : (r == 1) ? 0 : 2;
    else U8(BODY(slot), 0x93) = (r == 0) ? 4 : (r == 1) ? 3 : 5;
}

// The leap flag (0x207d8a4): far off (0x1600 and more), by the chance.
static void kf_hunter_roll_leap(u8* slot)
{
    const int zero[3] = { 0, 0, 0 };
    if (kf_distance(slot, zero) < 0x1600) {
        U8(slot, 7) &= 0xfb;
    } else {
        const u8 on = ((u8)(kf_random() & 0x1f) < U8(slot, 0x16)) ? 1 : 0;
        U8(slot, 7) = (u8)((U8(slot, 7) & 0xfb) | (on << 2));
    }
}

static bool kf_hunter_leaps_far(u8* slot)                               // 0x207d9dc
{
    return kf_random() < s_hunterLeapChance[U8(BODY(slot), 10) & 7];
}

// The leap's push: toward a point ahead, its distance / 23 plus 34 less 3
// each update, through frames 11..33 (0x207dd50 / 0x207dce0).
static void kf_hunter_leap_aim(u8* slot, int ahead)
{
    const int at[3] = { ahead, 0, 0 };
    I32(slot, 0x1cc) = (int)kf_distance(slot, at) / 0x17;
    I32(slot, 0x1d0) = 0x22;
    kf_step(slot);
}

static void kf_hunter_leap_push(u8* slot)
{
    const unsigned int f = (unsigned int)kf_frame();
    if (f < 0xb || f > 0x21) {
        U8(slot, 5) &= 0xf7;
    } else {
        KnifeEnemy_Push(slot, U16(BODY(slot), 0x44), I32(slot, 0x1cc) + I32(slot, 0x1d0));
        I32(slot, 0x1d0) -= 3;
        U8(slot, 5) |= 8;
    }
    kf_wait_anim(slot);
}

// State 12: the long leap and slash (0x207ddb4).
static void kf_hunter_leap(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:
        if (U8(BODY(slot), 0x93) < U8(slot, 0x23)) kf_step(slot);
        else kf_state_end(slot);
        kf_face_player(slot);
        break;
    case 1: kf_face_player(slot); break;
    case 2: kf_attack_start(slot); kf_hunter_leap_aim(slot, 1936); kf_hunter_leap_push(slot); break;
    case 3: kf_hunter_leap_aim(slot, 1936); kf_hunter_leap_push(slot); break;
    case 4: kf_hunter_leap_push(slot); break;
    case 5: kf_state_end(slot); break;
    }
}

// Land after a jump (0x207dbfc): fall until the floor, then the landing.
static void kf_hunter_land(u8* slot)
{
    kf_fall(slot);
    if (I32(BODY(slot), 0x34) >= 0) {
        I32(BODY(slot), 0x34) = 0;
        kf_play(slot, 0x15, 0, 0);
        U8(slot, 5) &= 0xf7;
        kf_step(slot);
    }
}

static void kf_hunter_jump_push(u8* slot)                               // 0x207da98
{
    KnifeEnemy_Push(slot, U16(BODY(slot), 0x44), I32(slot, 0x1cc) + I32(slot, 0x1d0));
    I32(slot, 0x1d0) -= 3;
    kf_hunter_land(slot);
}

// State 0x80: a jump in at the player (0x207db80).
static void kf_hunter_jump(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: U8(BODY(slot), 0x93) = 0x13; kf_play_93(slot); kf_face_player(slot); break;
    case 1: kf_face_player(slot); break;
    case 2: kf_wait_anim(slot); break;
    case 3:                                                             // 0x207db38
        kf_play(slot, 0x14, 0, 0);
        I32(slot, 0x1c8) = -0x2c0;
        U8(slot, 5) |= 8;
        kf_step(slot);
        kf_hunter_leap_aim(slot, 2816);                                 // 0x207dad4
        kf_hunter_jump_push(slot);
        break;
    case 4: kf_hunter_leap_aim(slot, 2816); kf_hunter_jump_push(slot); break;
    case 5: kf_hunter_jump_push(slot); break;
    case 6: kf_state_end(slot); break;
    }
}

// State 0x81: a short hop (0x207da40).
static void kf_hunter_hop(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: U8(BODY(slot), 0x93) = 0x1c; kf_play_93(slot); kf_face_player(slot); break;
    case 1: kf_face_player(slot); break;
    case 2: kf_wait_anim(slot); break;
    case 3: kf_state_end(slot); break;
    }
}

// State 0x82: dropping in from above (0x207dc90).
static void kf_hunter_drop(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:                                                             // 0x207dc54
        U8(BODY(slot), 0x93) = 0x14;
        I32(BODY(slot), 0x34) = -0x2000;
        I32(slot, 0x1c8) = 0x80;
        U8(slot, 5) |= 8;
        kf_play(slot, U8(BODY(slot), 0x93), 0, 1);
        kf_step(slot);
        kf_hunter_land(slot);
        break;
    case 1: kf_hunter_land(slot); break;
    case 2: kf_wait_anim(slot); break;
    case 3: kf_state_end(slot); break;
    }
}

// After closing in, a leap or the walk on (part of 0x207de28).
static void kf_hunter_after_walk(u8* slot)
{
    const u8* pos = kf_position(kf_slot_position(slot));
    switch (pos != NULL ? (pos[1] & 0xf) : 0) {
    case 1:
    case 2:
        kf_slot_reposition(slot);
        KnifeEnemy_SetState(slot, kf_path_next(slot) ? 2 : 0);
        break;
    case 3:
        kf_slot_reposition(slot);
        kf_hunter_roll_leap(slot);
        if (!kf_path_next(slot)) {
            KnifeEnemy_SetState(slot, 0);
        } else if ((U8(slot, 7) & 4) != 0) {
            KnifeEnemy_SetState(slot, kf_hunter_leaps_far(slot) ? 0x81 : 0x80);
            U8(slot, 7) &= 0xfb;
            kf_path_next(slot);
            kf_take_position(kf_point(U8(slot, 0x30))[U8(slot, 0x31) + 7], U8(slot, 4));
        } else {
            KnifeEnemy_SetState(slot, 2);
        }
        break;
    case 4:
        kf_slot_reposition(slot);
        kf_take_position(kf_point(U8(slot, 0x30))[U8(slot, 0x31) + 7], U8(slot, 4));
        KnifeEnemy_SetState(slot, 3);
        kf_hunter_pick_attack(slot);
        break;
    default: break;
    }
}

// Attack or fall back (0x207e2a4 in 0x207de28).
static void kf_hunter_attack_again(u8* slot)
{
    if (kf_player_state() == 5) {
        KnifeEnemy_SetState(slot, 0x81);
    } else if (!kf_near_player(slot) && kf_random() > 8) {
        KnifeEnemy_SetState(slot, 3);
        kf_hunter_pick_attack(slot);
    } else {
        KnifeEnemy_SetState(slot, 7);
    }
}

// The Hunter's main routine (0x207de28), and its stages (0x207e58c).
static void kf_hunter_states(u8* slot)
{
    kf_take_hit(slot);
    kf_attack_stopped(slot);
    for (;;) {
        U8(slot, 7) &= 0xfd;
        u8* body = BODY(slot);
        const u8 state = U8(body, 0x91);
        switch (state) {
        case 0x00: kf_state_stand(slot); break;
        case 0x01: kf_state_walk(slot); break;
        case 0x02: kf_state_close(slot); break;
        case 0x03: kf_state_attack(slot); break;
        case 0x04: kf_state_flinch(slot); break;
        case 0x05: kf_state_knocked(slot); break;
        case 0x06: kf_state_dropped(slot); break;
        case 0x07: kf_state_turn(slot); break;
        case 0x08: kf_state_8(slot); break;
        case 0x09: kf_state_9(slot); break;
        case 0x0c: kf_hunter_leap(slot); break;
        case 0x0e: kf_state_entry(slot); break;
        case 0x0f: kf_state_15(slot); break;
        case 0x10: kf_state_16(slot); break;
        case 0x80: kf_hunter_jump(slot); break;
        case 0x81: kf_hunter_hop(slot); break;
        case 0x82: kf_hunter_drop(slot); break;
        default: break;
        }
        if (U8(body, 0x92) == 0xff) {
            switch (U8(body, 0x91)) {
            case 0x81: KnifeEnemy_SetState(slot, 0xc); U8(body, 0x93) = 7; break;
            case 0x82: kf_hunter_after_walk(slot); break;
            case 0x80: KnifeEnemy_SetState(slot, 3); kf_hunter_pick_attack(slot); break;
            case 0x00:
            case 0x09:
                if (!kf_path_next(slot)) {
                    KnifeEnemy_SetState(slot, 0);
                } else {
                    const u8* pos = kf_position(U8(slot, 0x32));
                    if (pos != NULL && (pos[1] & 0xf) == 3 && (U8(slot, 7) & 4) != 0) {
                        KnifeEnemy_SetState(slot, kf_hunter_leaps_far(slot) ? 0x81 : 0x80);
                        U8(slot, 7) &= 0xfb;
                        const u8* now = kf_position(kf_slot_position(slot));
                        if (now == NULL || (now[1] & 0xf) != 4) kf_path_next(slot);
                        kf_take_position(kf_point(U8(slot, 0x30))[U8(slot, 0x31) + 7], U8(slot, 4));
                    } else {
                        KnifeEnemy_SetState(slot, 2);
                    }
                }
                break;
            case 0x01:
            case 0x02:
            case 0x0e:
            case 0x0f:
                kf_hunter_after_walk(slot);
                break;
            case 0x03: kf_hunter_attack_again(slot); break;
            case 0x04:
            case 0x08:
                if (!kf_near_player(slot) && kf_random() > 8) KnifeEnemy_SetState(slot, 2);
                else KnifeEnemy_SetState(slot, 7);
                break;
            case 0x05: KnifeEnemy_SetState(slot, 8); break;
            case 0x07:
                kf_hunter_roll_leap(slot);
                if ((U8(slot, 7) & 4) != 0) {
                    KnifeEnemy_SetState(slot, kf_hunter_leaps_far(slot) ? 0x81 : 0x80);
                    U8(slot, 7) &= 0xfb;
                } else {
                    KnifeEnemy_SetState(slot, 2);
                }
                break;
            case 0x0c:
                I32(body, 0x34) = 0;
                kf_slot_reposition(slot);
                kf_hunter_attack_again(slot);
                break;
            case 0x10: kf_entry_move(slot); break;
            default: break;
            }
        }
        if ((U8(slot, 7) & 2) == 0) {
            kf_enemy_tail(slot);
            return;
        }
    }
}

static void kf_hunter(u8* slot)                                         // 0x207e58c
{
    switch (U8(BODY(slot), 0x90)) {
    case 0: kf_hunter_setup(slot); kf_hunter_states(slot); break;
    case 1: kf_hunter_states(slot); break;
    case 3: break;
    default: kf_enemy_gone(slot); break;
    }
}

// ---- the dog (kind 2) -------------------------------------------------------------
// Its lists (0x212d94c: animations 0x212dae4, sounds 0x212da14), attacks
// (0x212d954), hit parts (0x212d984), part offsets (0x212d9a4), stats
// (0x212d9d4) and, by variant, the weights of going now or waiting when
// another dog is about (0x212d96c).
static const u8 s_dogAnims[26][8] = {
    { 27, 0,  1, 0xff, 0xff }, { 14, 1,  1, 0xff, 0xff }, {  2, 1,  1, 0xff, 0xff },
    { 22, 2,  0,   10,    7 }, {  9, 3, 16, 0xff, 0xff }, {  9, 3, 16, 0xff, 0xff },
    {  9, 3, 16, 0xff, 0xff }, {  9, 3, 16, 0xff, 0xff }, {  9, 3, 16, 0xff, 0xff },
    {  9, 3, 16, 0xff, 0xff }, {  9, 3, 16, 0xff, 0xff }, { 12, 3, 16, 0xff, 0xff },
    { 12, 3, 16, 0xff, 0xff }, { 18, 3, 16, 0xff, 0xff }, { 18, 3, 16, 0xff, 0xff },
    { 10, 1,  0, 0xff, 0xff }, { 13, 3,  0, 0xff, 0xff }, { 22, 2,  0,   10,    7 },
    { 18, 3, 16, 0xff, 0xff }, {  3, 0,  1, 0xff, 0xff }, { 17, 2, 16, 0xff, 0xff },
    { 19, 2, 16, 0xff, 0xff }, { 20, 2, 17, 0xff, 0xff }, { 21, 2, 16, 0xff, 0xff },
    { 24, 0,  0, 0xff, 0xff }, { 26, 1,  0, 0xff, 0xff },
};
static const u8 s_dogSounds[26][8] = {
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    {    2, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff,   27, 0xff, 38,  0 },
    { 0xff, 0xff, 0xff, 0xff,   27, 0xff, 38,  0 }, { 0xff, 0xff, 0xff, 0xff,    2,   13, 44, 68 },
    { 0xff, 0xff, 0xff, 0xff,    2,   13, 44, 68 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff,   13, 0xff, 38,  0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 76,  0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 69,  0 },
};
static const u8* const s_dogLists[2] = { &s_dogAnims[0][0], &s_dogSounds[0][0] };
static const u8 s_dogAttacks[2][12] = {
    { 3, 10, 0xff, 1, 3, 0, 0, 0, 0, 0, 21, 0 },
    { 3, 10, 0xff, 0, 0, 0, 0, 0, 0, 0, 22, 0 },
};
static const u8 s_dogWeights[8][3] = {
    { 32, 0, 0 }, { 32, 0, 0 }, { 0, 0, 32 }, { 32, 0, 0 },
    { 0, 32, 0 }, { 32, 0, 0 }, { 32, 0, 0 }, { 32, 0, 0 },
};
static const int s_dogParts[4][2] = { { 11, 600 }, { 8, 500 }, { 13, 300 }, { 15, 300 } };
static const short s_dogOffsets[3][8] = {
    { 11 | (0 << 8),  320,    0, 0, 0, 128, 0, 0 },
    { 10 | (0 << 8), -256, -192, 0, 0,   0, 0, 0 },
    { 0xff, 0, 0, 0, 0, 0, 0, 0 },
};
static const short s_dogStats[8][4] = {
    { 400, 400,  0, 22 | (26 << 8) }, { 400, 400, 25, 22 | (26 << 8) },
    { 400, 400,  0, 22 | (26 << 8) }, { 400, 400,  0, 22 | (26 << 8) },
    { 100, 100,  8, 22 | (26 << 8) }, { 400, 400, 32, 22 | (26 << 8) },
    { 100, 100, 16, 22 | (26 << 8) }, { 100, 100, 16, 22 | (26 << 8) },
};

// Dog setup (0x207f464). Its own words: +0x1c8 howls to give, +0x1cc how it
// waits its turn with the other dogs (0 not, 1/2 the stand's end, 3 told to
// go by another, 4 counting +0x1d0 down).
static void kf_dog_setup(u8* slot)
{
    PTR(slot, 0x34) = (u8*)s_dogLists;
    U8(slot, 0x38) = 0x1a;
    PTR(slot, 0x24) = (u8*)s_dogAttacks;
    U8(slot, 0x23) = 2;
    PTR(slot, 0x1c4) = (u8*)s_dogParts;
    U8(slot, 6) = 0x25;
    kf_enemy_common_setup(slot);
    S16(slot, 0x5a) = 1;
    S16(slot, 0x72) = 4;
    S16(slot, 0xb8) = 1;
    S16(slot, 0xba) = 4;
    const short* st = s_dogStats[U8(BODY(slot), 10) & 7];
    S16(BODY(slot), 0x94) = st[0];
    S16(slot, 0x1a) = st[1];
    U8(slot, 0x16) = (u8)st[2];
    U8(slot, 0x14) = (u8)(st[3] & 0xff);
    U8(slot, 0x15) = (u8)(st[3] >> 8);
    S16(slot, 0x20) = 0xc0;
    S16(slot, 0x10) = 0x1d00;
    S16(slot, 0x12) = 0x1d00;
    PTR(slot, 0x28) = (u8*)s_dogOffsets;
    kf_shadow(BODY(slot), 1.6f, 2.2f);
    U16(BODY(slot), 0xae) = 0x1000;
    if (U8(BODY(slot), 0x91) == 0xe) {
        U8(BODY(slot), 0x93) = 0x19;
        U8(slot, 7) |= 0x10;
    }
    I32(slot, 0x1cc) = 0;
}

// Which of going now (0), waiting 2 (1) or waiting 20 (2): the variant's
// weights out of 32 against a random number (0x207e5e0).
static unsigned int kf_dog_pick(u8* slot)
{
    const u8 r = kf_random();
    u8 sum = 0;
    for (unsigned int i = 0; i < 3; i++) {
        sum = (u8)(sum + s_dogWeights[U8(BODY(slot), 10) & 7][i]);
        if (r < sum) return i;
    }
    return 0;
}

// Whether the dog howls and leaps now, by what the other dogs are doing
// (0x207e64c): the first other living dog already taking turns decides.
static bool kf_dog_goes(u8* slot)
{
    u8* m = kf_manager();
    u8* other = NULL;
    for (unsigned int i = 0; i < 0x10; i++) {
        u8* s = m + 0x130 + i * KF_SLOT_SIZE;
        u8* b = BODY(s);
        if (b != NULL && U8(BODY(slot), 9) == U8(b, 9) && U8(slot, 4) != U8(s, 4) &&
            S16(b, 0x94) > 0 && I32(s, 0x1cc) != 0) {
            other = s;
            break;
        }
    }
    if (other == NULL) return true;
    const u8 state = U8(BODY(other), 0x91);
    if (state < 0xc) {
        if (state > 10) return true;
        if (state < 4) {
            if (state == 0) {
                I32(other, 0x1cc) = 3;
                I32(slot, 0x1cc) = 4;
                U8(slot, 7) &= 0xfb;
                return true;
            }
            if (state == 3) return false;
        }
    } else if (state < 0xd) {
        return false;
    } else if (state == 0x80) {
        return false;
    }
    switch (kf_dog_pick(slot)) {
    case 1: I32(slot, 0x1cc) = 2; I32(slot, 0x1d0) = 2; return false;
    case 2: I32(slot, 0x1cc) = 2; I32(slot, 0x1d0) = 0x14; return false;
    default: return true;
    }
}

// Standing, facing the player, until its turn (0x207e7b4).
static void kf_dog_wait(u8* slot)
{
    kf_turn_to(slot, (unsigned short)kf_angle(I32(BODY(slot), 0x30), I32(BODY(slot), 0x38), 0, 0));
    switch (I32(slot, 0x1cc)) {
    case 1:
    case 2:
        if (kf_anim_ending()) kf_step_done(slot);
        break;
    case 3:
        I32(slot, 0x1cc) = 4;
        U8(slot, 7) &= 0xfb;
        break;
    case 4:
        I32(slot, 0x1d0) -= 1;
        if (I32(slot, 0x1d0) < 1) kf_step_done(slot);
        break;
    default:
        break;
    }
}

// State 0: stand (0x207e88c).
static void kf_dog_stand(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: kf_play_new(slot, 0, 0, 0); kf_step(slot);                  // 0x2083514
            kf_dog_wait(slot); break;
    case 1: kf_dog_wait(slot); break;
    case 2: kf_state_end(slot); break;
    }
}

// State 0xe: in through the window (0x207eaa4 / 0x207e8f0 / 0x207e8d4): its
// leap in from frame 0, set down to the floor's height, breaking the
// window (0x2018204, effects 0x15 and 0x21); 0x2088118 is the Rebirth
// hallway fight's (0x12) alone.
static void kf_glass(u8* slot)
{
    KnifeEffect_Glass(&I32(BODY(slot), 0x30), U16(BODY(slot), 0x44));
}

static void kf_dog_enter(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:
        kf_play(slot, 0x19, 0, 1);
        kf_glass(slot);
        U8(slot, 5) |= 8;
        U8(slot, 7) |= 0x10;
        kf_step(slot);
        kf_wait_anim(slot);
        break;
    case 1: kf_wait_anim(slot); break;
    case 2: U8(slot, 7) &= 0xef; kf_state_end(slot); break;
    }
}

// State 0x80: the howl, once or twice (0x207eb98 / 0x207eb54 / 0x207eaec).
static void kf_dog_howl(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:
        U8(BODY(slot), 0x93) = 0x18;
        kf_play_93(slot);
        I32(slot, 0x1c8) = ((U8(slot, 7) & 4) != 0) ? 2 : 1;
        I32(slot, 0x1cc) = 1;
        kf_face_player(slot);
        break;
    case 1: kf_face_player(slot); break;
    case 2:
        if (kf_anim_ending()) {
            I32(slot, 0x1c8) -= 1;
            if (I32(slot, 0x1c8) < 1) kf_step_done(slot);
            else kf_play(slot, 0x18, 0, 0);
        }
        break;
    case 3: kf_state_end(slot); break;
    }
}

// States 3 and 0xc: crouch, then the leap or the bite (0x207ec5c /
// 0x207ec2c / 0x207ebe8).
static void kf_dog_leap(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: kf_play_new(slot, 0x13, 0, 0); kf_step(slot);
            kf_face_player(slot); break;
    case 1: kf_face_player(slot); break;
    case 2:
        if (kf_frame() > 10) {
            U8(slot, 5) |= 8;
            kf_step_done(slot);
        }
        break;
    case 3: kf_attack_start(slot); kf_wait_anim(slot); break;
    case 4: kf_wait_anim(slot); break;
    case 5: kf_state_end(slot); break;
    }
}

// State 0xb: a leap that landed, the dog on the player (0x207ef5c):
// set at the arm (0x207eed0), its hold (0x207ee08), biting while the player
// is held and letting go once free (0x207ed28), back down (0x207ecc4).
static void kf_dog_hold(u8* slot)
{
    static const unsigned short facing[3] = { 0, 0x800, 0 };
    u8* body = BODY(slot);
    switch (U8(body, 0x92)) {
    case 0: {
        static const int at[3] = { 0x796, 0, -0x40 };
        kf_place(slot, facing, at);
        kf_play_new(slot, 0x15, 0, 0);
        U8(body, 0x93) = 0;
        U8(slot, 5) |= 8;
        kf_step(slot);
    }   // fall through
    case 1: {
        const u8 ps = kf_player_state();
        if (kf_anim_ended()) {
            static const int at[3] = { 0x926, 0, -270 };
            kf_place(slot, facing, at);
            kf_play_new(slot, 0x16, 0, 0);
            kf_step(slot);
        }
        if (ps == 2 || ps == 5) {
            kf_play_new(slot, 0x14, 0, 0);
            U8(body, 0x92) = (u8)(U8(body, 0x92) + 2);
        }
        break;
    }
    case 2: {
        const u8 ps = kf_player_state();
        if (!kf_anim_ended()) {
            if (ps == 2 || ps == 5) {
                kf_play_new(slot, 0x14, 0, 0);
                kf_step(slot);
            }
        } else {
            if (ps == 0) {
                kf_play_new(slot, 0x17, 0, 0);
                U8(slot, 5) |= 1;
                kf_step(slot);
            }
            if (U8(body, 0x93) % 6 == 0) {
                U8(body, 0x93) = 0;
                KnifeSound_At(0x4b, &I32(body, 0x30));
            }
            U8(body, 0x93) = (u8)(U8(body, 0x93) + 1);
        }
        break;
    }
    case 3:
        if (kf_anim_ending()) {
            if ((U8(slot, 5) & 1) == 0) {
                kf_play_new(slot, 2, 0, 1);
                kf_turn_by(slot, 0x800);
            }
            kf_step_done(slot);
        }
        break;
    case 4: kf_state_end(slot); break;
    }
}

// Where its path takes it once a move ends (0x207efc4, at 0x207f254).
static void kf_dog_path(u8* slot)
{
    kf_slot_position(slot);
    const u8* pos = kf_position(kf_slot_position(slot));
    switch (pos != NULL ? (pos[1] & 0xf) : 0) {
    case 1:
    case 2:
        kf_slot_reposition(slot);
        KnifeEnemy_SetState(slot, kf_path_next(slot) ? 2 : 9);
        break;
    case 3:
        kf_slot_reposition(slot);
        if (!kf_path_next(slot)) {
            KnifeEnemy_SetState(slot, 9);
        } else {
            kf_roll_chance(slot);
            KnifeEnemy_SetState(slot, 2);
            I32(slot, 0x1cc) = 1;
        }
        break;
    case 4: {
        kf_slot_reposition(slot);
        const u8* point = kf_point(U8(slot, 0x30));
        kf_take_position(point[U8(slot, 0x31) + 7], U8(slot, 4));
        KnifeEnemy_SetState(slot, kf_dog_goes(slot) ? 0x80 : 0);
        break;
    }
    default:
        break;
    }
}

// The dog's main routine (0x207efc4).
static void kf_dog_states(u8* slot)
{
    kf_take_hit(slot);
    kf_attack_stopped(slot);
    U8(slot, 7) &= 0x7f;
    for (;;) {
        U8(slot, 7) &= 0xfd;
        u8* body = BODY(slot);
        switch (U8(body, 0x91)) {
        case 0x00: kf_dog_stand(slot); break;
        case 0x01: kf_state_walk(slot); break;
        case 0x02: kf_state_close(slot); break;
        case 0x03: kf_dog_leap(slot); break;
        case 0x04: kf_state_flinch(slot); break;
        case 0x05: kf_state_knocked(slot); break;
        case 0x06: kf_state_dropped(slot); break;
        case 0x07: kf_state_turn(slot); break;
        case 0x08: kf_state_8(slot); break;
        case 0x09: kf_state_9(slot); break;
        case 0x0b: kf_dog_hold(slot); break;
        case 0x0c: kf_dog_leap(slot); break;
        case 0x0e: kf_dog_enter(slot); break;
        case 0x0f: kf_state_15(slot); break;
        case 0x10: kf_state_16(slot); break;
        case 0x80: kf_dog_howl(slot); break;
        default: break;
        }
        if (U8(body, 0x92) == 0xff) {
            switch (U8(body, 0x91)) {
            case 0x00:
                KnifeEnemy_SetState(slot, (I32(slot, 0x1cc) == 4 || kf_dog_goes(slot)) ? 0x80 : 0);
                break;
            case 0x01:
            case 0x02:
            case 0x0e:
                kf_dog_path(slot);
                break;
            case 0x03:
                U8(slot, 0x31) = (u8)(U8(slot, 0x31) - 1);
                S16(body, 0x44) = 0;
                KnifeEnemy_SetState(slot, 0xf);
                break;
            case 0x04: KnifeEnemy_SetState(slot, 0xf); break;
            case 0x05: KnifeEnemy_SetState(slot, 8); break;
            case 0x07: KnifeEnemy_SetState(slot, 2); break;
            case 0x08: KnifeEnemy_SetState(slot, 0xf); break;
            case 0x09:
                if (!kf_path_next(slot)) {
                    KnifeEnemy_SetState(slot, 9);
                } else {
                    const u8* pos = kf_position(U8(slot, 0x32));
                    if (pos != NULL && (pos[1] & 0xf) == 3) I32(slot, 0x1cc) = 1;
                    KnifeEnemy_SetState(slot, 2);
                }
                break;
            case 0x0b:
                kf_slot_reposition(slot);
                U8(slot, 0x31) = (u8)(U8(slot, 0x31) - 1);
                KnifeEnemy_SetState(slot, ((U8(slot, 5) & 1) != 0) ? 8 : 0xf);
                break;
            case 0x0c:
                kf_slot_reposition(slot);
                U8(slot, 0x31) = (u8)(U8(slot, 0x31) - 1);
                S16(body, 0x44) = 0;
                KnifeEnemy_SetState(slot, 0xf);
                break;
            case 0x0f:
                kf_roll_chance(slot);
                kf_dog_path(slot);
                break;
            case 0x10: kf_entry_move(slot); break;
            case 0x80:
                KnifeEnemy_SetState(slot, 0xc);
                if ((U8(slot, 7) & 4) != 0) {
                    U8(body, 0x93) = 0;
                    U8(slot, 7) &= 0xfb;
                } else {
                    U8(body, 0x93) = 1;
                }
                break;
            default:
                break;
            }
        }
        if ((U8(slot, 7) & 2) == 0) {
            kf_enemy_tail(slot);
            return;
        }
    }
}

static void kf_dog(u8* slot)                                            // 0x207f5c8
{
    switch (U8(BODY(slot), 0x90)) {
    case 0: kf_dog_setup(slot); kf_dog_states(slot); break;
    case 1: kf_dog_states(slot); break;
    case 3: break;
    default: kf_enemy_gone(slot); break;
    }
}

// ---- Yawn (kind 4) ----------------------------------------------------------------
// His lists (0x212ddfc: animations 0x212e004, sounds 0x212e11c), attacks
// (0x212df68, each with his pose in byte 8), hit parts (0x212de10), part
// offsets (0x212de68), stats (0x212de28), damage taken by variant (0x212dea8:
// armoured, mouth open or swaying, full), attack weights by variant and
// phase (0x212e234), the charge's live frames (0x212ddf0) and the sway's
// rhythm (0x212ddf4). The six things in the room that shake (0x2080918,
// kind 0xf on em0a00) and the pool under him (0x207c910, kind 0x10) are
// here yet.
static const u8 s_yawnAnims[35][8] = {
    { 40, 0, 33, 0xff, 0xff }, { 40, 1, 33, 0xff, 0xff }, { 40, 1, 33, 0xff, 0xff },
    { 27, 2, 32,   26, 0xff }, { 24, 3, 48, 0xff, 0xff }, { 23, 3, 48, 0xff, 0xff },
    { 22, 3, 48, 0xff, 0xff }, { 23, 3, 48, 0xff, 0xff }, { 22, 3, 48, 0xff, 0xff },
    { 25, 3, 48, 0xff, 0xff }, { 26, 3, 48, 0xff, 0xff }, { 34, 3, 16, 0xff, 0xff },
    { 34, 3, 16, 0xff, 0xff }, { 34, 3, 16, 0xff, 0xff }, { 34, 3, 16, 0xff, 0xff },
    { 40, 1, 33, 0xff, 0xff }, { 47, 3, 32, 0xff, 0xff }, { 31, 2, 32,   19, 0xff },
    {  6, 3, 16, 0xff, 0xff }, { 28, 2, 32,   26, 0xff }, { 29, 2, 32,   26, 0xff },
    { 33, 0, 49, 0xff, 0xff }, { 37, 0, 32, 0xff, 0xff }, { 35, 1, 32, 0xff, 0xff },
    { 38, 0, 32, 0xff, 0xff }, { 32, 3, 32, 0xff, 0xff }, { 39, 2, 32,   31,   25 },
    { 21, 0, 33, 0xff, 0xff }, { 41, 2, 32, 0xff, 0xff }, { 42, 2, 32,   21, 0xff },
    { 45, 0, 32, 0xff, 0xff }, { 46, 0, 32, 0xff, 0xff }, { 43, 0, 32, 0xff, 0xff },
    { 44, 0, 32, 0xff, 0xff }, { 48, 0, 32, 0xff, 0xff },
};
static const u8 s_yawnSounds[35][8] = {
    {    5,   22, 0xff, 0xff, 0xff, 0xff,  0,  0 }, {    5,   22, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    {    5,   22, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff,   10, 0xff, 57,  0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 78,  0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 78,  0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 78,  0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 78,  0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 78,  0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 78,  0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 78,  0 }, { 0xff, 0xff, 0xff, 0xff,    2,  112, 66, 67 },
    { 0xff, 0xff, 0xff, 0xff,    2,  112, 66, 67 }, { 0xff, 0xff, 0xff, 0xff,    2,  112, 66, 67 },
    { 0xff, 0xff, 0xff, 0xff,    2,  112, 66, 67 }, {   21,   57, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 57,  0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff,   10, 0xff, 57,  0 },
    { 0xff, 0xff, 0xff, 0xff,   10, 0xff, 57,  0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 56,  0 },
    { 0xff, 0xff, 0xff, 0xff,   31, 0xff, 79,  0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 78,  0 },
    { 0xff, 0xff, 0xff, 0xff,   10, 0xff, 57,  0 }, {    5,   22, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    { 0xff, 0xff, 0xff, 0xff,   10, 0xff, 57,  0 }, { 0xff, 0xff, 0xff, 0xff,   10, 0xff, 57,  0 },
    {    5,   22, 0xff, 0xff, 0xff, 0xff,  0,  0 }, {    5,   22, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    {    5,   22, 0xff, 0xff, 0xff, 0xff,  0,  0 }, {    5,   22, 0xff, 0xff, 0xff, 0xff,  0,  0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0,  0 },
};
static const u8* const s_yawnLists[2] = { &s_yawnAnims[0][0], &s_yawnSounds[0][0] };
static const u8 s_yawnAttacks[13][12] = {
    {  3, 2, 0xff, 0, 0, 0, 38, 0, 6, 0, 24, 0 }, { 17, 2, 0xff, 1, 0, 0, 38, 0, 2, 0, 24, 0 },
    { 19, 2, 0xff, 0, 0, 0, 38, 0, 4, 0, 24, 0 }, { 20, 2, 0xff, 0, 0, 0, 38, 0, 8, 0, 24, 0 },
    { 28, 2, 0xff, 1, 0, 0, 38, 0, 2, 0, 24, 0 }, { 29, 2, 0xff, 0, 0, 0, 38, 0, 6, 0, 24, 0 },
    { 26, 2, 0xff, 0, 0, 0, 38, 0, 6, 0, 25, 0 }, {  3, 2, 0xff, 0, 0, 0, 38, 0, 2, 0, 24, 0 },
    { 29, 2, 0xff, 0, 0, 0, 38, 0, 2, 0, 24, 0 }, { 29, 2, 0xff, 0, 0, 0, 38, 0, 0, 0, 24, 0 },
    {  3, 2, 0xff, 0, 0, 0, 38, 0, 0, 0, 24, 0 }, { 19, 2, 0xff, 0, 0, 0, 38, 0, 0, 0, 24, 0 },
    { 20, 2, 0xff, 0, 0, 0, 38, 0, 0, 0, 24, 0 },
};
static const int s_yawnParts[3][2] = { { 1, 700 }, { 2, 600 }, { 4, 1050 } };
static const short s_yawnOffsets[4][8] = {
    { 1 | (0 << 8), 352,    0, 0,    0, 0, 0, 0 },
    { 2 | (0 << 8),   0,    0, 0, -704, 0, 0, 0 },
    { 4 | (0 << 8),   0, -896, 0,    0, 0, 0, 0 },
    { 0xff, 0, 0, 0, 0, 0, 0, 0 },
};
static const short s_yawnStats[8][4] = {
    { 1600, 1360, 0, 38 | (42 << 8) }, { 6400, 1360, 0, 38 | (42 << 8) },
    {  900, 6400, 0, 39 | (42 << 8) }, { 1000, 6400, 0, 40 | (42 << 8) },
    { 1600, 1200, 0, 38 | (42 << 8) }, { 1600, 1200, 0, 38 | (42 << 8) },
    { 1600, 1200, 0, 38 | (42 << 8) }, { 1600, 1200, 0, 38 | (42 << 8) },
};
static const float s_yawnTaken[8][3] = {
    { 0.035f, 0.2f, 1.0f }, { 0.035f, 0.2f, 1.0f }, { 0.035f, 0.5f, 1.0f }, { 0.035f, 0.5f, 1.0f },
    { 0.035f, 0.2f, 1.0f }, { 0.035f, 0.2f, 1.0f }, { 0.035f, 0.2f, 1.0f }, { 0.035f, 0.2f, 1.0f },
};
static const u8 s_yawnWeights[4][6][13] = {
    { { 22, 0,  5,  5,  0, 0,  0,  0, 0, 32,  0,  0,  0 }, { 10, 0,  6,  6,  0, 0,  0, 10, 0, 32,  0,  0,  0 },
      {  9, 0, 10, 10,  0, 0,  0,  3, 0, 32,  0,  0,  0 }, {  7, 0,  6,  6,  0, 0,  0, 13, 0, 32,  0,  0,  0 },
      {  8, 0,  8,  8,  0, 0,  0,  8, 0, 32,  0,  0,  0 }, {  8, 0,  8,  8,  0, 0,  0,  8, 0, 32,  0,  0,  0 } },
    { { 16, 0,  8,  8,  0, 0,  0,  0, 0, 32,  0,  0,  0 }, {  8, 0,  6,  6, 12, 0,  0,  0, 0, 32,  0,  0,  0 },
      {  8, 0,  6,  6, 12, 0,  0,  0, 0, 32,  0,  0,  0 }, {  5, 0,  4,  4, 19, 0,  0,  0, 0, 32,  0,  0,  0 },
      {  5, 0,  4,  4, 19, 0,  0,  0, 0, 32,  0,  0,  0 }, {  0, 0,  0,  0,  0, 0, 32,  0, 0, 32,  0,  0,  0 } },
    { {  0, 0,  0,  0,  0, 0,  0,  0, 0,  0, 20,  6,  6 }, {  0, 0,  0,  0,  0, 0,  0,  0, 0,  0, 14,  9,  9 },
      {  0, 0,  0,  0,  0, 0,  0,  0, 0,  0, 14,  9,  9 }, {  0, 0,  0,  0,  0, 0,  0,  0, 0,  0, 10, 11, 11 },
      {  0, 0,  0,  0,  0, 0,  0,  0, 0,  0, 10, 11, 11 }, {  0, 0,  0,  0,  0, 0,  0,  0, 0,  0, 10, 11, 11 } },
    { {  0, 0,  0,  0,  0, 0,  0,  0, 0,  0, 20,  6,  6 }, {  0, 0,  0,  0,  0, 0,  0,  0, 0,  0, 14,  9,  9 },
      {  0, 0,  0,  0,  0, 0,  0,  0, 0,  0, 14,  9,  9 }, {  0, 0,  0,  0,  0, 0,  0,  0, 0,  0, 10, 11, 11 },
      {  0, 0,  0,  0,  0, 0,  0,  0, 0,  0, 10, 11, 11 }, {  0, 0,  0,  0,  0, 0,  0,  0, 0,  0, 10, 11, 11 } },
};
static const u8 s_yawnChargeFrames[4] = { 26, 50, 71, 0xff };
static const u8 s_yawnRhythm[8] = { 1, 1, 0, 1, 1, 0, 1, 0 };

static bool kf_pose_answered(int pose, int code);

static float* kf_attributes(u8* slot) { return (float*)PTR(slot, 0x48); }   // attack, defence, mark at +8

static float kf_yawn_taken(u8* slot, int which)
{
    return s_yawnTaken[U8(BODY(slot), 10) & 7][which];
}

static void kf_yawn_room(u8* slot);

// Yawn setup (0x2081e7c). His own words: +0x1c8 the attack he is set on,
// +0x1cc the sway's choice and the charge's step, +0x1d0 the triple
// strike's count, +0x1d4 the damage taken with his mouth open, +0x1d8 the
// sway's place in its rhythm.
static void kf_yawn_setup(u8* slot)
{
    PTR(slot, 0x34) = (u8*)s_yawnLists;
    U8(slot, 0x38) = 0x23;
    PTR(slot, 0x24) = (u8*)s_yawnAttacks;
    U8(slot, 0x23) = 0xd;
    PTR(slot, 0x1c4) = (u8*)s_yawnParts;
    U8(slot, 6) = 0x37;
    kf_enemy_common_setup(slot);
    U8(slot, 0x45) = 2;
    U8(slot, 0x46) = 2;
    S16(slot, 0x5a) = 1;
    S16(slot, 0x72) = 3;
    S16(slot, 0xb8) = 1;
    S16(slot, 0xba) = 3;
    const short* st = s_yawnStats[U8(BODY(slot), 10) & 7];
    S16(BODY(slot), 0x94) = st[0];
    S16(slot, 0x1a) = st[1];
    U8(slot, 0x16) = (u8)st[2];
    U8(slot, 0x14) = (u8)(st[3] & 0xff);
    U8(slot, 0x15) = (u8)(st[3] >> 8);
    S16(slot, 0x10) = 0xc27;
    S16(slot, 0x12) = 0x146b;
    PTR(slot, 0x28) = (u8*)s_yawnOffsets;
    U8(slot, 7) |= 0x20;
    U16(BODY(slot), 0xae) = 0x1000;
    I32(slot, 0x1d0) = 0;
    I32(slot, 0x1d4) = 0;
    S16(slot, 0x1d8) = 0;
    kf_yawn_room(slot);
}

// Whether an animation-list entry is one of his lunges (0x2080998).
static bool kf_yawn_lunge(unsigned int entry)
{
    return entry == 3 || entry == 0x13 || entry == 0x1c || entry == 0x1f || entry == 0x21;
}

// ...and whether an attack's is (0x2080978).
static bool kf_yawn_attack_lunges(unsigned int attack)
{
    return kf_yawn_lunge(s_yawnAttacks[attack][0]);
}

// His next attack (0x2080c3c): the weights of the phase his lost HP puts
// him in, against M - his base HP, 1600 for Chris's 6400-HP Yawn too - and
// the player's HP against 60% of the most.
static unsigned int kf_yawn_choose(u8* slot)
{
    const unsigned int v = U8(BODY(slot), 10);
    int m = s_yawnStats[v & 7][0];
    const float lost = (float)(m - S16(BODY(slot), 0x94));
    if (v == 1) m = s_yawnStats[0][0];
    const float mf = (float)m;
    u8* p = fight_player();
    const int hp = S16(p, 0x94);
    const int most = (U8(p, 0x4c4) != 0) ? 130 : 100;               // 0x2144c04 +0x16c
    int phase;
    if (0.4f * mf > lost) phase = 0;
    else if (0.85f * mf > lost) phase = (hp < most * 6 / 10) ? 1 : 2;
    else if (mf > lost) phase = (hp < most * 6 / 10) ? 3 : 4;
    else phase = 5;
    const u8* w = s_yawnWeights[(v < 4) ? v : 0][phase];
    const u8 r = kf_random();
    u8 sum = 0;
    for (unsigned int i = 0; i < 13; i++) {
        sum = (u8)(sum + w[i]);
        if (r < sum) return i;
    }
    return 0;
}

// What a hit does to him this update (0x2080a08): his armour off within 5
// frames of an attack's land frame, back on after; how much he takes by the
// animation he is in; the deadly bite's x100.
static void kf_yawn_armour(u8* slot)
{
    u8* body = BODY(slot);
    const unsigned int f = (unsigned int)kf_frame() & 0xff;
    const u8* e = kf_anim_entry(slot, U8(body, 0xa1));
    const unsigned int land = (e != NULL) ? e[3] : 0xff;
    if (land != 0xff) {
        if (f >= land + 5) {
            kf_armour_on(slot);
            S16(slot, 0x58) = 0;
        } else if ((int)f >= (int)land - 5) {
            kf_armour_off(slot);
            U8(slot, 0xd) &= 0xfb;
        }
    }
    float* attr = kf_attributes(slot);
    const u8 a = U8(body, 0xa1);
    bool mouth = false, full = false, armoured = false;
    if (a == 0x15) full = true;
    else if ((a >= 4 && a <= 9) || a == 0x16 || a == 0x18) mouth = true;
    else if (a == 0x20 || a == 0x21) { U8(slot, 0xd) &= 0xf7; mouth = true; }
    else if (a == 0x1a || a == 0x1c) { }
    else armoured = true;
    if (full) {
        U8(attr, 8) = 1;
        attr[1] = kf_yawn_taken(slot, 2);
    } else if (mouth) {
        U8(attr, 8) = 1;
        attr[1] = kf_yawn_taken(slot, 1);
    } else if (armoured) {
        if ((U8(slot, 0xd) & 2) != 0) {
            U8(attr, 8) = 0;
            attr[1] = (S16(body, 0x94) < 0xb) ? 0.001f : kf_yawn_taken(slot, 0);
        } else {
            U8(attr, 8) = 1;
            attr[1] = kf_yawn_taken(slot, 2);
        }
        U8(slot, 0xd) &= 0xf7;
    }
    attr[0] = (a == 0x1a) ? 100.0f : 1.0f;
}

// State 0: the sway (0x20814c4 / 0x208145c / 0x20812c0 / 0x2081264), on
// its rhythm; a choice of attack at the rhythm's rests, or straight on
// from the deeper sways (entries 0x20, 0x21).
static void kf_yawn_sway(u8* slot)
{
    u8* body = BODY(slot);
    switch (U8(body, 0x92)) {
    case 0: {
        const bool chosen = I32(slot, 0x1cc) != 0;
        if (chosen) I32(slot, 0x1cc) = 0;
        if (U8(body, 0xa1) != 2) kf_play_new(slot, chosen ? 0x1f : 0x1e, 0, 0);
        I32(slot, 0x1c8) = 0xe;
        I32(slot, 0x1d0) = 0;
        kf_step(slot);
    }   // fall through
    case 1:
        if (kf_anim_ended()) {
            const u8 cur = U8(body, 0xa1);
            const int alt = (cur == 0x1e || cur == 0x20) ? 1 : 0;
            if (cur == 0x20 || cur == 0x21 || s_yawnRhythm[S16(slot, 0x1d8)] == 0) {
                I32(slot, 0x1c8) = (int)kf_yawn_choose(slot);
                U8(body, 0x93) = (u8)I32(slot, 0x1c8);
                U8(body, 0x93) = kf_yawn_attack_lunges((unsigned int)I32(slot, 0x1c8) & 0xff) ? 0x1e : 0x1f;
                if (kf_yawn_lunge(U8(body, 0xa1)) == kf_yawn_lunge(U8(body, 0x93))) kf_step(slot);
                kf_play(slot, alt + 0x1e, 0, 1);
                S16(slot, 0x1d8) = (short)((S16(slot, 0x1d8) + 1) & 7);
                kf_step_done(slot);
            } else {
                U8(body, 0x93) = (u8)(U8(body, 0x93) + 1);
                kf_play(slot, (U8(body, 0x93) < 2) ? alt + 0x1e : alt + 0x20, 0, 1);
            }
        }
        break;
    case 2:
        if (kf_anim_ended()) {
            if (U8(body, 0x93) == U8(body, 0xa1)) kf_step_done(slot);
            else kf_play(slot, U8(body, 0x93), 0, 1);
        }
        break;
    case 3: kf_state_end(slot); break;
    }
}

// State 2: on toward the player (0x2081834 / 0x208180c).
static void kf_yawn_approach(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: kf_play_new(slot, 2, 0, 0); kf_step(slot);                  // 0x20830b0
            kf_walk(slot); KnifeEnemy_Push(slot, U16(BODY(slot), 0x44), 0x60); break;
    case 1: kf_walk(slot); KnifeEnemy_Push(slot, U16(BODY(slot), 0x44), 0x60); break;
    case 2: kf_state_end(slot); break;
    }
}

// State 7: back off (0x20817c4 / 0x2081790).
static void kf_yawn_back(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: kf_play_new(slot, 2, 0, 0); kf_step(slot);
            kf_wait_anim(slot); KnifeEnemy_Push(slot, U16(BODY(slot), 0x44) ^ 0x800, 0x30); break;
    case 1: kf_wait_anim(slot); KnifeEnemy_Push(slot, U16(BODY(slot), 0x44) ^ 0x800, 0x30); break;
    case 2: kf_state_end(slot); break;
    }
}

// State 4: hit (0x2081734): reeling, unless the swipe missed his pose
// (0x208167c); then open (0x2081598) for 70 or 100 updates (0x2081514).
static void kf_yawn_hit(u8* slot)
{
    u8* body = BODY(slot);
    switch (U8(body, 0x92)) {
    case 0:
        if (U8(body, 10) < 2) {
            if (U8(body, 0xa1) == 0x15) {
                U8(body, 0x93) = 4;
            } else {
                if (!kf_pose_answered(U8(PTR(slot, 0x50), 4), U8(slot, 0x9c))) U8(body, 0x93) = 0x19;
                if (U8(body, 0x93) == 10 || U8(body, 0x93) == 4) U8(body, 0x93) = 9;
            }
        } else {
            U8(body, 0x93) = 4;
        }
        U8(slot, 0x9c) = 2;
        U8(slot, 0xd) |= 8;
        kf_play(slot, U8(body, 0x93), 0, 0);
        kf_step(slot);
        // fall through
    case 1:
        if ((unsigned int)(I32(slot, 0x1c8) - 7) < 2) {
            if ((unsigned int)kf_frame() > 0x11) kf_state_end(slot);
        } else if (kf_anim_ended()) {
            const u8 e = U8(body, 0x93);
            if (e == 0x19 || e == 4) {
                kf_state_end(slot);
            } else {
                kf_play(slot, 0x15, (e == 8 || e == 6 || e == 9) ? 0x28 : 0, 1);
                I32(slot, 0x1cc) = (I32(slot, 0x1c8) == 9 || I32(slot, 0x1c8) == 4) ? 100 : 0x46;
                kf_step(slot);
            }
        }
        break;
    case 2:
        I32(slot, 0x1cc) -= 1;
        if (I32(slot, 0x1cc) < 1) {
            kf_armour_off(slot);
            U8(slot, 0xd) &= 0xfb;
        }
        if (kf_anim_ended() && I32(slot, 0x1cc) < 1) {
            kf_step(slot);
            kf_play(slot, 0x16, 0, 0);
            U8(slot, 7) |= 2;
        }
        break;
    case 3: kf_wait_anim(slot); break;
    case 4: kf_state_end(slot); break;
    }
}

// States 5 and 6: down (0x2081008): the fall (0x2082d64, the music let go
// when dead, 0x2090954 - not ported), the room shaking where he lands
// (0x2080f5c), then up or dead.
static void kf_yawn_down(u8* slot)
{
    u8* body = BODY(slot);
    switch (U8(body, 0x92)) {
    case 0:
        kf_play(slot, 0xb, 0, 0);                                       // 0x2082d64
        kf_armour_off(slot);
        I32(slot, 0x1c8) = I32(body, 0x34);
        I32(slot, 0x1cc) = 0x10;
        kf_step(slot);
        // fall through
    case 1:
        if ((signed char)kf_frame() == (signed char)s_yawnSounds[U8(body, 0xa1)][5]) {
            U8(s_fight, 0xc) = 1;                                       // 0x2088490
            kf_quake(0x25);
        }
        if (kf_anim_ended() && !kf_quaking()) {
            I32(body, 0x34) = 0;
            kf_step(slot);
        }
        break;
    case 2: kf_down_end(slot); break;
    }
}

// State 0xe: his way in (0x2080f00), landing with the room shaking.
static void kf_yawn_enter(u8* slot)
{
    u8* body = BODY(slot);
    switch (U8(body, 0x92)) {
    case 0: kf_play(slot, 0x22, 0, 1); kf_step(slot);                   // 0x2080ed0
        // fall through
    case 1:                                                             // 0x2080e84
        if (kf_anim_ended()) {
            kf_play(slot, 0x17, 0, 1);
            kf_step_done(slot);
        }
        break;
    case 2:                                                             // 0x2080e44
        if (kf_anim_ended()) {
            kf_play(slot, 0x18, 0, 1);
            kf_step(slot);
        }
        break;
    case 3:                                                             // 0x2080dc4
        if ((unsigned int)kf_frame() == s_yawnSounds[U8(body, 0xa1)][4]) {
            U8(s_fight, 0xc) = 1;
            kf_quake(0xf);
        }
        if (kf_anim_ended()) {
            kf_play(slot, 0x18, 0, 1);
            kf_step(slot);
        }
        break;
    case 4: kf_state_end(slot); break;
    }
}

// State 0x80: the mouth open (0x2082750).
static void kf_yawn_mouth(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: kf_play_93(slot); kf_wait_anim(slot); break;
    case 1: kf_wait_anim(slot); break;
    case 2: kf_state_end(slot); break;
    }
}

// The charge's three blows, live from frames 26, 50 and 71, his armour off
// around the last (0x2081050).
static void kf_yawn_charging(u8* slot)
{
    const unsigned int f = (unsigned int)kf_frame() & 0xff;
    const u8* c = s_yawnChargeFrames;
    if (f < (unsigned int)c[2] + 5) {
        if ((int)c[2] - 5 <= (int)f) {
            kf_armour_off(slot);
            U8(slot, 0xd) &= 0xfb;
            U8(slot, 0x9c) = 0;
        }
    } else {
        kf_armour_on(slot);
        U8(kf_attributes(slot), 8) = 0;
        kf_attributes(slot)[1] = (S16(BODY(slot), 0x94) < 0xb) ? 0.001f : kf_yawn_taken(slot, 0);
    }
    const int k = I32(slot, 0x1cc);
    if (f < c[k]) {
        if (k < 1 || (unsigned int)c[k - 1] + 10 != f) {
            if ((U8(slot, 0x44) & 2) != 0 || (U8(slot, 0x44) & 8) != 0) S16(slot, 0x58) = 0;
        } else {
            S16(slot, 0x58) = 0;
        }
    } else {
        S16(slot, 0x58) = 1;
        U8(slot, 0x54) = kf_hit_serial();
        I32(slot, 0x1cc) += 1;
    }
    kf_wait_anim(slot);
}

// State 0x81: the charge (0x2081208).
static void kf_yawn_charge(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:                                                             // 0x20811e0
        if (U8(BODY(slot), 0x93) < U8(slot, 0x23)) kf_step(slot);     // 0x208302c
        else kf_state_end(slot);
        U8(slot, 5) |= 2;
        I32(slot, 0x1cc) = 0;
        kf_face_player(slot);
        break;
    case 1: kf_face_player(slot); break;
    case 2:                                                             // 0x20811a0
        kf_attack_start(slot);
        U8(kf_attributes(slot), 8) = 1;
        kf_attributes(slot)[1] = kf_yawn_taken(slot, 2);
        kf_yawn_charging(slot);
        break;
    case 3: kf_yawn_charging(slot); break;
    case 4: kf_state_end(slot); break;
    }
}

// Back to the sway after an attack (0x2081888, at 0x2081cb4).
static void kf_yawn_attack_done(u8* slot)
{
    I32(slot, 0x1cc) = kf_yawn_attack_lunges(U8(BODY(slot), 0x93)) ? 0 : 1;
    KnifeEnemy_SetState(slot, 0);
}

// The attack he is set on, once at his place (0x2081888, at 0x2081afc).
static void kf_yawn_at_place(u8* slot)
{
    u8* body = BODY(slot);
    kf_slot_position(slot);
    const u8* pos = kf_position(kf_slot_position(slot));
    if (pos != NULL && (pos[1] & 0xf) == 4) {
        if ((U8(slot, 7) & 4) != 0) {
            KnifeEnemy_SetState(slot, 0xc);
            U8(body, 0x93) = 1;
            U8(slot, 7) &= 0xfb;
        } else if (I32(slot, 0x1c8) == 4) {
            KnifeEnemy_SetState(slot, 0x81);
            U8(body, 0x93) = (u8)I32(slot, 0x1c8);
        } else if (I32(slot, 0x1c8) == 6) {
            KnifeEnemy_SetState(slot, 0x80);
            U8(body, 0x93) = 0x18;
        } else {
            KnifeEnemy_SetState(slot, 3);
            U8(body, 0x93) = (u8)I32(slot, 0x1c8);
        }
    } else {
        KnifeEnemy_SetState(slot, kf_path_next(slot) ? 2 : 0);
    }
}

// The main routine (0x2081888).
static void kf_yawn_states(u8* slot)
{
    kf_take_hit(slot);
    kf_attack_stopped(slot);
    U8(slot, 7) &= 0x7f;
    if ((U8(slot, 5) & 3) == 0) U8(slot, 0x9c) = 2;
    // the open mouth: what he takes there adds up apart, and past
    // 230 x his mouth's share he dies at once
    if (U8(BODY(slot), 0x91) == 0x80 && ((U8(slot, 0x44) & 2) != 0 || (U8(slot, 0x44) & 8) != 0)) {
        I32(slot, 0x1d4) += S16(PTR(slot, 0x50), 0);
        if (230.0f * kf_yawn_taken(slot, 1) <= (float)I32(slot, 0x1d4)) {
            S16(BODY(slot), 0x94) = 0;
            KnifeEnemy_SetState(slot, 5);
            U8(BODY(slot), 0x93) = 0xb;
            kf_slot_killed(slot);
        }
    }
    for (;;) {
        U8(slot, 7) &= 0xfd;
        u8* body = BODY(slot);
        switch (U8(body, 0x91)) {
        case 0x00: kf_yawn_sway(slot); break;
        case 0x01: kf_state_walk(slot); break;
        case 0x02: kf_yawn_approach(slot); break;
        case 0x03: kf_state_attack(slot); break;
        case 0x04: kf_yawn_hit(slot); break;
        case 0x05:
        case 0x06: kf_yawn_down(slot); break;
        case 0x07: kf_yawn_back(slot); break;
        case 0x08: kf_state_8(slot); break;
        case 0x09: kf_state_9(slot); break;
        case 0x0c: kf_state_attack(slot); break;
        case 0x0e: kf_yawn_enter(slot); break;
        case 0x0f: kf_state_15(slot); break;
        case 0x10: kf_state_16(slot); break;
        case 0x80: kf_yawn_mouth(slot); break;
        case 0x81: kf_yawn_charge(slot); break;
        default: break;
        }
        if (U8(body, 0x92) == 0xff) {
            switch (U8(body, 0x91)) {
            case 0x80:
                KnifeEnemy_SetState(slot, 3);
                I32(slot, 0x1c8) = 6;
                U8(body, 0x93) = 6;
                break;
            case 0x81:
            case 0x03:
            case 0x0c:
                kf_yawn_attack_done(slot);
                break;
            case 0x00:
            case 0x09:
                kf_yawn_at_place(slot);
                break;
            case 0x01:
            case 0x02:
            case 0x0f: {
                kf_slot_position(slot);
                const u8* pos = kf_position(kf_slot_position(slot));
                switch (pos != NULL ? (pos[1] & 0xf) : 0) {
                case 1:
                case 2:
                    kf_slot_reposition(slot);
                    KnifeEnemy_SetState(slot, kf_path_next(slot) ? 2 : 0);
                    break;
                case 3:
                    kf_slot_reposition(slot);
                    if (!kf_path_next(slot)) {
                        KnifeEnemy_SetState(slot, 0);
                    } else {
                        kf_roll_chance(slot);
                        KnifeEnemy_SetState(slot, 2);
                    }
                    break;
                case 4:
                    kf_slot_reposition(slot);
                    KnifeEnemy_SetState(slot, 0);
                    break;
                default:
                    break;
                }
                break;
            }
            case 0x04:
                if (I32(slot, 0x1c8) == 7) {
                    KnifeEnemy_SetState(slot, 3);
                    I32(slot, 0x1c8) = 8;
                    U8(body, 0x93) = 8;
                    break;
                }
                if (I32(slot, 0x1c8) == 8) {
                    I32(slot, 0x1d0) += 1;
                    KnifeEnemy_SetState(slot, 3);
                    if (I32(slot, 0x1d0) < 1) {
                        KnifeEnemy_SetState(slot, 3);
                        I32(slot, 0x1c8) = 8;
                        U8(body, 0x93) = 8;
                    } else {
                        I32(slot, 0x1c8) = 9;
                        U8(body, 0x93) = 9;
                        I32(slot, 0x1d0) = 0;
                    }
                    break;
                }
                // fall through
            case 0x08: {
                I32(slot, 0x1d0) = 0;
                if (kf_near_player(slot)) {
                    KnifeEnemy_SetState(slot, 7);
                } else {
                    const u8* pos = kf_position(U8(slot, 0x32));
                    if (pos != NULL && (pos[1] & 0xf) == 4) {
                        KnifeEnemy_SetState(slot, 0);
                        I32(slot, 0x1cc) = 0;
                    } else {
                        KnifeEnemy_SetState(slot, 2);
                    }
                }
                break;
            }
            case 0x05: KnifeEnemy_SetState(slot, 8); break;
            case 0x07: kf_roll_chance(slot); KnifeEnemy_SetState(slot, 2); break;
            case 0x0e: KnifeEnemy_SetState(slot, 2); break;
            case 0x10: kf_entry_move(slot); break;
            default: break;
            }
        }
        if ((U8(slot, 7) & 2) == 0) {
            kf_yawn_armour(slot);
            kf_enemy_tail(slot);
            return;
        }
    }
}

static void kf_yawn(u8* slot)                                           // 0x2082000
{
    switch (U8(BODY(slot), 0x90)) {
    case 0: kf_yawn_setup(slot); kf_yawn_states(slot); break;
    case 1: kf_yawn_states(slot); break;
    case 3: break;
    default: kf_enemy_gone(slot); break;
    }
}

// ---- the crow (kind 3) ----------------------------------------------------------
// Its lists (0x212dbb4: animations 0x212dd48, sounds 0x212dca0), attacks
// (0x212dbfc), hit parts (0x212dbdc), part offsets (0x212dbbc), stats
// (0x212dc20) and by variant its hover count and attack weights (0x212dc60).
static const u8 s_crowAnims[21][8] = {
    { 19, 0,  1, 0xff, 0xff }, {  5, 1,  1, 0xff, 0xff }, {  5, 1,  1, 0xff, 0xff },
    { 17, 2,  0,    5,    1 }, {  6, 3, 16, 0xff, 0xff }, {  6, 3, 16, 0xff, 0xff },
    {  6, 3, 16, 0xff, 0xff }, {  6, 3, 16, 0xff, 0xff }, {  6, 3, 16, 0xff, 0xff },
    {  6, 3, 16, 0xff, 0xff }, {  6, 3, 16, 0xff, 0xff }, { 18, 3, 16, 0xff, 0xff },
    { 18, 3, 16, 0xff, 0xff }, { 13, 3, 16,    1, 0xff }, { 13, 3, 16,    1, 0xff },
    {  5, 1,  0, 0xff, 0xff }, {  9, 3,  0, 0xff, 0xff }, { 16, 2,  0,    5,    1 },
    { 15, 3, 16, 0xff, 0xff }, { 14, 3, 16, 0xff, 0xff }, { 20, 3,  0, 0xff, 0xff },
};
static const u8 s_crowSounds[21][8] = {
    {    6, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 }, {    6, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 },
    {    6, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 54, 0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 47, 0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 47, 0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 48, 0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 48, 0 }, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 52, 0 },
    { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 54, 0 }, { 0xff, 0xff, 0xff, 0xff,    2, 0xff, 54, 0 },
    { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  0, 0 },
};
static const u8* const s_crowLists[2] = { &s_crowAnims[0][0], &s_crowSounds[0][0] };
static const u8 s_crowAttacks[3][12] = {
    {  3, 7, 0xff, 0, 4, 0, 0, 0, 0, 0, 23, 0 },
    { 17, 7, 0xff, 1, 1, 0, 0, 0, 0, 0, 23, 0 },
    { 14, 1, 0xff, 0, 6, 0, 5, 0, 0, 0, 11, 0 },
};
static const int s_crowParts[4][2] = { { 6, 230 }, { 2, 230 }, { 10, 120 }, { 13, 120 } };
static const short s_crowOffsets[3][8] = {
    { 7 | (0 << 8), 512, 0, 0, 0, 0, 0, 0 },
    { 0xff, 0, 0, 0, 0, 0, 0, 0 },
    { 6 | (0 << 8), 0, 230, 0, 2, 0, 230, 0 },
};
static const short s_crowStats[8][4] = {
    { 1, 1,  0, 30 | (34 << 8) }, { 1, 1,  0, 30 | (34 << 8) }, { 1, 1, 32, 30 | (34 << 8) },
    { 1, 1, 16, 30 | (34 << 8) }, { 1, 1,  0, 30 | (34 << 8) }, { 1, 1,  8, 30 | (34 << 8) },
    { 1, 1, 16, 30 | (34 << 8) }, { 1, 1, 16, 30 | (34 << 8) },
};
static const u8 s_crowChoices[8][8] = {
    { 15, 0, 16, 16, 0, 0, 0, 0 }, { 25, 0, 0, 16, 16, 0, 0, 0 }, { 30, 32, 0, 0, 0, 0, 0, 0 },
    { 30, 0, 32, 0, 0, 0, 0, 0 }, { 60, 0, 16, 16, 0, 0, 0, 0 }, { 30, 32, 0, 0, 0, 0, 0, 0 },
    { 30, 32, 0, 0, 0, 0, 0, 0 }, { 30, 32, 0, 0, 0, 0, 0, 0 },
};

// Crow setup (0x2080620).
static void kf_crow_setup(u8* slot)
{
    PTR(slot, 0x34) = (u8*)s_crowLists;
    U8(slot, 0x38) = 0x15;
    PTR(slot, 0x24) = (u8*)s_crowAttacks;
    U8(slot, 0x23) = 3;
    PTR(slot, 0x1c4) = (u8*)s_crowParts;
    U8(slot, 6) = 0x35;
    kf_enemy_common_setup(slot);
    S16(slot, 0x5a) = 1;
    S16(slot, 0x72) = 4;
    S16(slot, 0xb8) = 1;
    S16(slot, 0xba) = 4;
    const short* st = s_crowStats[U8(BODY(slot), 10) & 7];
    S16(BODY(slot), 0x94) = st[0];
    S16(slot, 0x1a) = st[1];
    U8(slot, 0x16) = (u8)st[2];
    U8(slot, 0x14) = (u8)(st[3] & 0xff);
    U8(slot, 0x15) = (u8)(st[3] >> 8);
    S16(slot, 0x20) = 0xa0;
    S16(slot, 0x10) = 0x805;
    S16(slot, 0x12) = 0xa93;
    PTR(slot, 0x28) = (u8*)s_crowOffsets;
    I32(BODY(slot), 0x34) = -0x800;
    I32(slot, 0x1cc) = 0;
    I32(slot, 0x1d0) = 0;
    kf_shadow(BODY(slot), 1.8f, 1.2f);
    U16(BODY(slot), 0xae) = 0xd00;
}

// The flight's bob (0x207f854): the height and roll from a sine running at
// 0x800 an update (+0x1cc).
static void kf_crow_bob(u8* slot)
{
    const int a = (I32(slot, 0x1cc) >> 4) & 0xfff;
    I32(BODY(slot), 0x34) = ((KnifeMath_Sin(a) << 9) >> 0xc) - 0x800;
    S16(BODY(slot), 0x46) = (short)((KnifeMath_Cos(a) << 7) >> 0xc);
    I32(slot, 0x1cc) = (int)((unsigned int)(I32(slot, 0x1cc) + 0x800) & 0xffff);
}

// Flying speed (0x207f7e0): up to 0xc0 while a flying animation (class 1)
// plays, down to 0 in a hovering one (class 0).
static void kf_crow_speed(u8* slot)
{
    const u8* e = kf_anim_entry(slot, U8(BODY(slot), 0xa1));
    if (e == NULL) return;
    if (e[1] == 1) {
        if (I32(slot, 0x1d0) < 0xc0) {
            I32(slot, 0x1d0) += 0x40;
            if (I32(slot, 0x1d0) > 0xc0) I32(slot, 0x1d0) = 0xc0;
        }
    } else if (e[1] == 0 && I32(slot, 0x1d0) > 0) {
        I32(slot, 0x1d0) -= 0x40;
        if (I32(slot, 0x1d0) < 0) I32(slot, 0x1d0) = 0;
    }
}

static void kf_crow_fly(u8* slot) { KnifeEnemy_Push(slot, U16(BODY(slot), 0x44), I32(slot, 0x1d0)); }

static void kf_feathers_new(u8* crow);
static void kf_splat_new(int variant, int turn);
static void kf_strike_new(const int* at, int variant);
static void kf_teeth_new(const int* at);
static void kf_sword_new(const int* at, int variant);
static void kf_flash_new(int n);

// How many crows are up (0x207f61c).
static int kf_crows(void)
{
    u8* m = kf_manager();
    int n = 0;
    for (int i = 0; i < 0x10; i++) {
        const u8* body = BODY(m + 0x130 + i * KF_SLOT_SIZE);
        if (body != NULL && U8(body, 9) == 0xb) n++;
    }
    return n;
}

// Which way a knocked crow flies (0x207f66c): at the nearest other enemy
// within 0x1800 by angle, or straight back.
static unsigned int kf_crow_target_angle(u8* slot)
{
    u8* m = kf_manager();
    unsigned int best = 0x200, last = 0xffffffffu;
    if (U8(m, 0xe9) == 0) return 0;
    for (unsigned int n = 0; n < 0x10; n++) {
        u8* other = m + 0x130 + n * KF_SLOT_SIZE;
        if (BODY(other) == NULL || U8(BODY(other), 9) >= 8) continue;      // 0x2085378
        if (U8(slot, 4) == U8(other, 4)) continue;
        const int at[3] = { S16(BODY(other), 0x30), S16(BODY(other), 0x32), S16(BODY(other), 0x34) };
        if (kf_distance(slot, at) >= 0x1800) continue;
        const short a = kf_angle(I32(BODY(slot), 0x30), I32(BODY(slot), 0x38),
                                 I32(BODY(other), 0x30), I32(BODY(other), 0x38));
        last = (unsigned int)(int)a;
        if (kf_fold((unsigned short)last) < kf_fold((unsigned short)best)) best = last;
    }
    if ((last & 0xf000) != 0) best = 0;
    return best;
}

// How many attacks it makes before flying off (0x207f774): weighted by
// the variant's row.
static unsigned int kf_crow_attack_count(u8* slot)
{
    const u8 r = kf_random();
    u8 sum = 0;
    const u8* row = s_crowChoices[U8(BODY(slot), 10) & 7];
    for (unsigned int u = 0; u <= 6; u++) {
        sum = (u8)(sum + row[u + 1]);
        if (r < sum) return u + 1;
    }
    return 1;
}

// State 0: hover facing the player for the variant's count (0x207fce8).
static void kf_crow_hover(u8* slot)
{
    u8* body = BODY(slot);
    switch (U8(body, 0x92)) {
    case 0:                                                             // 0x207fc94
        kf_play_new(slot, 0, 0, 0);
        kf_step(slot);
        U8(body, 0x93) = s_crowChoices[U8(body, 10) & 7][0];
        if (KnifeFight_SystemByte(6) != 0 && (U8(body, 0x93) & 0x80) == 0) U8(body, 0x93) |= 0x80;
        kf_crow_fly(slot);                                              // 0x207fc6c
        kf_face_player(slot);
        break;
    case 1: kf_crow_fly(slot); kf_face_player(slot); break;
    case 2:                                                             // 0x207fbd4
        U8(body, 0x93) = (u8)(U8(body, 0x93) - 1);
        if (U8(body, 0x93) == 0) kf_step(slot);
        if (KnifeFight_SystemByte(6) != 0 && (U8(body, 0x93) & 0x80) != 0 && (U8(body, 0x93) & 0x7f) < 10) {
            const int pos[3] = { I32(body, 0x30), I32(body, 0x34), I32(body, 0x38) };
            KnifeSound_At(0x34, pos);
            U8(body, 0x93) &= 0x7f;
        }
        kf_crow_fly(slot);
        break;
    case 3: kf_state_end(slot); break;
    }
}

// Fly the path in (0x208014c).
static void kf_crow_walk(u8* slot) { kf_walk(slot); kf_crow_fly(slot); kf_crow_bob(slot); }

// States 1 and 2 (0x208017c).
static void kf_crow_in(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: kf_play_new(slot, 2, 0, 0); kf_step(slot); kf_crow_walk(slot); break;
    case 1: kf_crow_walk(slot); break;
    case 2: kf_state_end(slot); break;
    }
}

// Fall to the floor (0x207ff60 / 0x207fdb0).
static void kf_crow_falls(u8* slot)
{
    u8* body = BODY(slot);
    if (I32(body, 0x34) < 0 && !kf_anim_ended()) {
        if ((U8(slot, 7) & 0x80) != 0 && I32(body, 0x34) < -0x2ff) U8(body, 0x92) = 0xff;
    } else {
        I32(body, 0x34) = 0;
        kf_play(slot, 0x13, 0, 0);
        kf_step(slot);
    }
}

// State 5: struck down (0x208004c).
static void kf_crow_down(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:                                                             // 0x207ffe8
        kf_play(slot, 0xb, 0, 0);
        kf_armour_off(slot);
        I32(slot, 0x1c8) = I32(BODY(slot), 0x34);
        I32(slot, 0x1cc) = 0x10;
        kf_step(slot);
        kf_feathers_new(slot);
        U16(BODY(slot), 0x44) = 0x800;
        kf_crow_falls(slot);
        break;
    case 1: kf_crow_falls(slot); break;
    case 2: kf_wait_anim(slot); break;
    case 3: kf_down_end(slot); break;
    }
}

// State 6: knocked flying - into the other enemies, as the crow's third
// attack (0x207ff10).
static void kf_crow_knocked(u8* slot)
{
    u8* body = BODY(slot);
    switch (U8(body, 0x92)) {
    case 0: {                                                           // 0x207fe38
        kf_play_93(slot);
        kf_feathers_new(slot);
        U8(slot, 5) |= 2;
        U8(body, 0x93) = 2;
        U8(slot, 0x45) = 2;
        U8(slot, 0x46) = 0;
        const u8* a = s_crowAttacks[U8(body, 0x93)];
        U16(slot, 0x98) = U16(a, 4);
        U16(slot, 0x9a) = U16(a, 6);
        U8(slot, 0x9c) = a[8];
        U8(slot, 0x9e) = a[10];
        U8(slot, 0x9f) = a[0xb];
        U16(body, 0x44) = (unsigned short)((kf_crow_target_angle(slot) + 0x800) & 0xfff);
        kf_crow_falls(slot);
        break;
    }
    case 1: kf_crow_falls(slot); break;
    case 2: kf_wait_anim(slot); break;
    case 3: kf_down_end(slot); break;
    }
}

// State 9: turn about on the wing (0x20800fc).
static void kf_crow_turn(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0:                                                             // 0x20829c4
        kf_play_new(slot, 2, 0, 0);
        U8(BODY(slot), 0x93) = (I32(BODY(slot), 0x38) < 1) ? 1 : 0;
        kf_step(slot);
        kf_side_turn(slot, true); kf_crow_fly(slot); kf_crow_bob(slot);
        break;
    case 1: kf_side_turn(slot, true); kf_crow_fly(slot); kf_crow_bob(slot); break;
    case 2: kf_side_turn(slot, false); kf_crow_fly(slot); kf_crow_bob(slot); break;
    case 3: kf_state_end(slot); break;
    }
}

// State 14: swooping in (0x207fa90).
static void kf_crow_swoop(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: {                                                           // 0x207f8d8
        kf_glass(slot);                                                 // 0x207f8d8
        kf_play_new(slot, 2, 0, 0);
        const int pos[3] = { I32(BODY(slot), 0x30), I32(BODY(slot), 0x34), I32(BODY(slot), 0x38) };
        KnifeSound_At(0x45, pos);
        U8(slot, 7) |= 0x10;
        kf_step(slot);
        kf_crow_walk(slot);
        break;
    }
    case 1: kf_crow_walk(slot); break;
    case 2: U8(slot, 7) &= 0xef; kf_state_end(slot); break;             // 0x207f8bc
    }
}

// State 15: fly the path back (0x207fd68).
static void kf_crow_back(u8* slot)
{
    switch (U8(BODY(slot), 0x92)) {
    case 0: kf_play_new(slot, 2, 0, 0); kf_step(slot);
            kf_walk_path(slot); kf_crow_fly(slot); kf_crow_bob(slot); break;
    case 1: kf_walk_path(slot); kf_crow_fly(slot); kf_crow_bob(slot); break;
    case 2: kf_state_end(slot); break;
    }
}

// State 0x80: dropped from the air (0x207fb70).
static void kf_crow_drop(u8* slot)
{
    u8* body = BODY(slot);
    switch (U8(body, 0x92)) {
    case 0:
        U8(body, 0x93) = 0x12;
        kf_play(slot, U8(body, 0x93), 0, 1);                            // 0x2082df8
        kf_step(slot);
        if (kf_anim_ended()) { kf_play(slot, 0x14, 0, 0); kf_step(slot); }
        break;
    case 1: if (kf_anim_ended()) { kf_play(slot, 0x14, 0, 0); kf_step(slot); } break;   // 0x207fb30
    case 2:                                                             // 0x207fad8
        if (I32(body, 0x34) >= 0 || kf_anim_ended()) {
            I32(body, 0x34) = 0;
            kf_play(slot, 0x13, 0, 0);
            kf_step(slot);
        }
        break;
    case 3: kf_wait_anim(slot); break;
    case 4: kf_down_end(slot); break;
    }
}

// Down the path one and back (0x2080548).
static void kf_crow_retreat(u8* slot)
{
    U8(slot, 0x31) = (u8)(U8(slot, 0x31) - 1);
    kf_slot_reposition(slot);
    KnifeEnemy_SetState(slot, 0xf);
}

// The crow's main routine (0x20801d0), and its stages (0x2080784).
static void kf_crow_states(u8* slot)
{
    kf_take_hit(slot);
    kf_attack_stopped(slot);
    for (;;) {
        U8(slot, 7) &= 0xfd;
        u8* body = BODY(slot);
        switch (U8(body, 0x91)) {
        case 0x00: kf_crow_hover(slot); break;
        case 0x01:
        case 0x02: kf_crow_in(slot); break;
        case 0x03:
        case 0x0c: kf_state_attack(slot); break;
        case 0x04: kf_state_flinch(slot); break;
        case 0x05: kf_crow_down(slot); break;
        case 0x06: kf_crow_knocked(slot); break;
        case 0x07: kf_state_turn(slot); break;
        case 0x08: kf_state_8(slot); break;
        case 0x09: kf_crow_turn(slot); break;
        case 0x0e: kf_crow_swoop(slot); break;
        case 0x0f: kf_crow_back(slot); break;
        case 0x10: kf_state_16(slot); break;
        case 0x80: kf_crow_drop(slot); break;
        default: break;
        }
        if (U8(body, 0x92) == 0xff) {
            switch (U8(body, 0x91)) {
            case 0x00:
                if ((U8(slot, 7) & 4) != 0) {
                    KnifeEnemy_SetState(slot, 0xc);
                    U8(body, 0x93) = 1;
                    U8(slot, 7) &= 0xfb;
                } else {
                    KnifeEnemy_SetState(slot, 3);
                    S16(slot, 0x1d8) = (short)kf_crow_attack_count(slot);
                }
                break;
            case 0x03:
                S16(slot, 0x1d8) = (short)(S16(slot, 0x1d8) - 1);
                if (S16(slot, 0x1d8) == 0) kf_crow_retreat(slot);
                else KnifeEnemy_SetState(slot, 3);
                break;
            case 0x04: KnifeEnemy_SetState(slot, 2); break;
            case 0x0b:
                U8(slot, 0x31) = (u8)(U8(slot, 0x31) - 1);
                kf_slot_reposition(slot);
                // fall through
            case 0x05:
            case 0x06:
                KnifeEnemy_SetState(slot, (U8(slot, 7) & 0x80) != 0 ? 0x80 : 8);
                break;
            case 0x07: KnifeEnemy_SetState(slot, 2); break;
            case 0x08: KnifeEnemy_SetState(slot, 0xf); break;
            case 0x09: KnifeEnemy_SetState(slot, kf_path_next(slot) ? 2 : 9); break;
            case 0x0c: kf_crow_retreat(slot); break;
            case 0x0f: kf_roll_chance(slot);
                // fall through
            case 0x01:
            case 0x02:
            case 0x0e: {
                const u8* pos = kf_position(kf_slot_position(slot));
                switch (pos != NULL ? (pos[1] & 0xf) : 0) {
                case 1:
                case 2:
                    kf_slot_reposition(slot);
                    KnifeEnemy_SetState(slot, kf_path_next(slot) ? 2 : 9);
                    break;
                case 3:
                    kf_slot_reposition(slot);
                    if (kf_path_next(slot)) { kf_roll_chance(slot); KnifeEnemy_SetState(slot, 2); }
                    else KnifeEnemy_SetState(slot, 9);
                    break;
                case 4:
                    kf_slot_reposition(slot);
                    kf_take_position(kf_point(U8(slot, 0x30))[U8(slot, 0x31) + 7], U8(slot, 4));
                    KnifeEnemy_SetState(slot, 0);
                    break;
                default: break;
                }
                break;
            }
            case 0x10: kf_entry_move(slot); break;
            default: break;
            }
        }
        if ((U8(slot, 7) & 2) == 0) {
            kf_crow_speed(slot);
            U8(slot, 5) |= 8;
            kf_enemy_tail(slot);
            return;
        }
    }
}

static void kf_crow(u8* slot)                                           // 0x2080784
{
    switch (U8(BODY(slot), 0x90)) {
    case 0: kf_crow_setup(slot); kf_crow_states(slot); break;
    case 1: kf_crow_states(slot); break;
    case 3: break;
    default: kf_enemy_gone(slot); break;
    }
}

// The behaviour routine for the slot's kind (0x20856a4).
static void kf_set_routine(u8* slot)
{
    switch (U8(BODY(slot), 9)) {
    case 0: case 5: case 6: case 7: PTR(slot, 0x2c) = (u8*)&kf_zombie; break;
    case 1: PTR(slot, 0x2c) = (u8*)&kf_hunter; break;
    case 2: PTR(slot, 0x2c) = (u8*)&kf_dog; break;
    case 3: PTR(slot, 0x2c) = (u8*)&kf_crow; break;
    case 4: PTR(slot, 0x2c) = (u8*)&kf_yawn; break;
    default: PTR(slot, 0x2c) = NULL; break;
    }
}

// ---- the manager, every update (0x2083cd0) -----------------------------------
static void kf_manager_start(u8* m)                                     // 0x2083c38
{
    for (int i = 0; i < 0x20; i++) U8(m, 0xfc + i) = 0xff;
    for (int i = 0; i < 0x10; i++) U8(m, 0x11c + i) = 0;
    U8(m, 0xe9) = 0;
    U8(m, 0xe8) = 0;
    U8(m, 0xeb) = 0;
    if (KnifeFight_SystemByte(4) == 1 && kf_minus_one() != 0)
        U16(PTR(m, 0xd4), 6) = (unsigned short)(U16(PTR(m, 0xd4), 6) - 1);
    kf_entries_skip(m);
    kf_entries_step(m);
    U8(m, 4) = 1;
}


static void kf_manager_update(u8* m)                                    // 0x208398c
{
    unsigned int alive = 0;
    for (unsigned int n = 0; n < 0x10; n++) {
        u8* slot = m + 0x130 + n * KF_SLOT_SIZE;
        u8* body = BODY(slot);
        if (body == NULL) continue;
        if (U8(body, 9) < 8) {
            if (U8(body, 0x90) == 3) {
                kf_slot_free(m, n);
                continue;
            }
            alive++;
            if (kf_all_die() != 0 && S16(body, 0x94) > 0) {
                S16(body, 0x94) = 0;
                KnifeEnemy_SetState(slot, 5);
                kf_slot_killed(slot);
            }
            if (U8(body, 8) == 0) {
                if (!kf_position_free(slot, U8(slot, 0x32))) continue;
                U8(body, 8) = 1;
                kf_slot_reposition(slot);
            }
        }
        if (PTR(slot, 0x2c) != NULL) {
            s_current = body;
            ((void (*)(u8*))PTR(slot, 0x2c))(slot);
        }
    }
    if (alive < 5) {
        kf_entries_skip(m);
        kf_entries_step(m);
    }
    if (kf_over() != 0) U8(m, 4) = 3;
}

static void kf_manager_end(u8* m)                                       // 0x2083964
{
    if (U8(m, 4) != 4) {
        kf_free_all(m);
        U8(m, 4) = 4;
    }
}

void KnifeFight_EnemiesUpdate(void)                                     // 0x2083cd0
{
    u8* m = kf_manager();
    switch (U8(m, 4)) {
    case 0: kf_manager_start(m); break;
    case 1: kf_manager_update(m); break;
    case 4: break;
    default: kf_manager_end(m); break;
    }
}

// The base damage of each damage index (0x211f724).
static const u8 s_damageTable[32] = {
    30, 40, 40, 60, 20, 15, 10, 10, 15, 20, 10, 20, 25, 30, 12, 15,
    20, 25, 30, 30, 40, 40,  5,  5,  5,  5,  5,  5,  5,  5,  2,  8,
};

static u8 s_gameOver = 0;               // the player is dead (DS 0x2143cc0 + 0xf43)

// ---- the fight's tallies (DS 0x21374cc) -----------------------------------------
//   +0xa hits taken, +0xc damage taken, +0x10 swings, +0x12 hits landed,
//   +0x14 misses, +0x16 best combo, +0x18 criticals, +0x1a best critical
//   chain, +0x1c score, +0x20 combo, +0x22 critical chain, +0x24 damage,
//   +0x28 the multiplier (float), +0x34 the last damage taken.
alignas(4) static u8 s_tally[0x40];

static void kf_count_swing(void) { S16(s_tally, 0x10) = (short)(S16(s_tally, 0x10) + 1); }   // 0x2085f2c
static void kf_count_miss(void)  { S16(s_tally, 0x14) = (short)(S16(s_tally, 0x14) + 1); }   // 0x2085f14

static void kf_count_damage(int damage)                                 // 0x2085f44
{
    S16(s_tally, 0x34) = (short)damage;
    I32(s_tally, 0x24) += damage;
    I32(s_tally, 0xc) += damage;
    S16(s_tally, 0xa) = (short)(S16(s_tally, 0xa) + 1);
}

// Points (0x2085c54): rounded up to tens, the score held under 10,000,000.
static void kf_add_points(int points)
{
    const unsigned int s = (unsigned int)((points + 9) / 10) * 10 + U32(s_tally, 0x1c);
    U32(s_tally, 0x1c) = (s > 9999999u) ? 9999999u : s;
}

// The points for a hit of each kind (0x211fdd4 by 0x208e2c4): 0 slash, 1
// stab, 2, 3, 4 critical, ...
static const int s_hitPoints[8] = { 50, 30, 200, 200, 400, 100, 110, 150 };
static void kf_points_for(int n) { if (n < 8) kf_add_points(s_hitPoints[n]); }   // 0x208e2c4

// The combo counter lives while the HUD's combo display does (0x2088158).
// Not ported yet: a hit within the last 60 updates keeps it going.
static int s_comboTimer = 0;
static bool kf_combo_alive(void) { return s_comboTimer > 0; }

static void kf_combo_check(void)                                        // 0x2085db8
{
    if (!kf_combo_alive()) {
        S16(s_tally, 0x20) = 0;
        S16(s_tally, 0x22) = 0;
    }
}

static void kf_combo_cap(void)                                          // 0x2085de8
{
    if (U16(s_tally, 0x20) > 999) S16(s_tally, 0x20) = 999;
    if (U16(s_tally, 0x16) < U16(s_tally, 0x20)) U16(s_tally, 0x16) = U16(s_tally, 0x20);
}

static void kf_chain_cap(void)                                          // 0x2085e1c
{
    if (U16(s_tally, 0x22) > 999) S16(s_tally, 0x22) = 999;
    if (U16(s_tally, 0x1a) < U16(s_tally, 0x22)) U16(s_tally, 0x1a) = U16(s_tally, 0x22);
}

// A hit landed (0x2085e50): mark 0 ordinary, 1 neutral, 2 critical.
static void kf_count_hit(int mark, int landed)
{
    kf_combo_check();
    if (landed != 0 && U8(fight_player(), 0x4bc) == 0)
        S16(s_tally, 0x12) = (short)(S16(s_tally, 0x12) + 1);
    S16(s_tally, 0x20) = (short)(S16(s_tally, 0x20) + 1);
    kf_combo_cap();
    if (mark == 2) {
        S16(s_tally, 0x18) = (short)(S16(s_tally, 0x18) + 1);
        S16(s_tally, 0x22) = (short)(S16(s_tally, 0x22) + 1);
        kf_chain_cap();
    } else if (mark != 1) {
        S16(s_tally, 0x22) = 0;
    }
    s_comboTimer = 60;                                                  // 0x2088204: the combo shown
}

// The score multiplier (0x2085ce0): 1 + combo x 0.12, times 1 + chain x
// 0.607 (1.3036 for a chain of 1 within a longer combo), at most 99.99.
static float kf_multiplier(void)
{
    kf_combo_check();
    float m = 1.0f, c = 1.0f;
    const unsigned int combo = U16(s_tally, 0x20);
    if (combo != 0) {
        m = 1.0f + (float)combo * 0.12f;
        const short chain = S16(s_tally, 0x22);
        if (chain != 0) {
            if (chain == 1 && combo >= 2) c = 1.3036f;
            else c = 1.0f + (float)chain * 0.607f;
        }
    }
    float r = m * c;
    if (r > 99.99f) r = 99.99f;
    *(float*)(s_tally + 0x28) = r;
    return r;
}

// ---- the hit queue (DS 0x2137504) --------------------------------------------------
// Every fighter's hitter (enemy slot +0x40, player +0x320) is queued each
// update; 0x208752c then pairs attack spheres with body parts.
static int s_hitCount = 0;
static u8* s_hitters[8];
alignas(4) static u8 s_hitResults[8][16];   // DS 0x2137528; words at +8/+12 - unaligned it faulted on hardware (Jill, Master of Knifing, 14 Nov)

void KnifeHit_Queue(u8* h)                                              // 0x208756c
{
    U8(h, 4) = 0;
    if (s_hitCount < 8 && (S16(h, 0x18) != 0 || S16(h, 0x30) != 0)) s_hitters[s_hitCount++] = h;
}

static void kf_hit_queue_clear(void)                                    // 0x20875cc
{
    s_hitCount = 0;
    for (int i = 0; i < 8; i++) {
        S16(s_hitResults[i], 0) = 0;
        I32(s_hitResults[i], 8) = -1;
        I32(s_hitResults[i], 12) = 0;
        U8(s_hitResults[i], 5) = 0xff;
        U8(s_hitResults[i], 7) = 0xff;
        U8(s_hitResults[i], 3) = 0;
        U8(s_hitResults[i], 2) = 0;
    }
}

// A shape: {+0 type, +4 -> {x, y, z, radius}} (7 a sphere, 1 a point).
static int kf_dist3(const int* a, const int* b)
{
    const long long dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    const long long d2 = dx * dx + dy * dy + dz * dz;
    long long r = 0, bit = 1LL << 62;
    long long v = d2;
    while (bit > v) bit >>= 2;
    while (bit != 0) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return (int)r;
}

// How deep two shapes overlap, -1 apart (0x207ad70).
static int kf_touch(const u8* a, const u8* b)
{
    const int kinds = b[0] | (a[0] << 4);
    const int* pa = (const int*)PTR(a, 4);
    const int* pb = (const int*)PTR(b, 4);
    if (kinds == 0x77) {                                                // 0x207ab6c
        const int d = kf_dist3(pa, pb), r = pa[3] + pb[3];
        return (r < d) ? -1 : r - d;
    }
    if (kinds == 0x17 || kinds == 0x71) {                               // 0x207ab34
        const int* p = (kinds == 0x17) ? pa : pb;
        const int* s = (kinds == 0x17) ? pb : pa;
        const int d = kf_dist3(p, s);
        return (s[3] < d) ? -1 : s[3] - d;
    }
    return (kinds == 0x14 || kinds == 0x74) ? 0 : -1;
}

// May a and b fight at all (0x20871a4)?
static bool kf_opponents(const u8* a, const u8* b)
{
    if (U8(b, 7) != 4) {
        u8 sa = U8(a, 5); if (sa == 2) sa = U8(a, 6);
        u8 sb = U8(b, 5); if (sb == 2) sb = U8(b, 6);
        return sa != sb;
    }
    if (U8(a, 5) == 0) return true;
    return U8(a, 5) == 2 && U8(a, 6) == 0;
}

// Does this part count (0x2087208)? A dog's leap (type 3) misses the
// player's second part unless the player is grabbed.
static bool kf_part_counts(const u8* att, const u8* def, int part)
{
    if (U8(def, 5) != 0 || part != 1) return true;
    if (U8(att, 7) == 2 && (U16(PTR(att, 0xc), 0) & 0xf) == 3) return kf_player_state() != 4;
    return true;
}

// The pairs that touch (0x2087278): for each live attacker, the deepest
// touch of its spheres on each other fighter's parts, by part priority.
static bool kf_hit_pairs(void)
{
    bool any = false;
    for (int i = 0; i < s_hitCount; i++) {
        u8* a = s_hitters[i];
        if (S16(a, 0x18) == 0 || S16(a, 0x1a) == 0) continue;
        for (int j = 0; j < s_hitCount; j++) {
            u8* r = s_hitResults[j];
            u8* d = s_hitters[j];
            if ((U16(r, 0) & 2) != 0 || i == j) continue;
            if (S16(d, 0x30) == 0 || S16(d, 0x32) == 0) continue;
            if (!kf_opponents(a, d)) continue;
            if (S8(d, 0x15) == S8(a, 0x14)) continue;           // already hit by this blow
            for (int s = 0; s < S16(a, 0x1a); s++) {
                for (int p = 0; p < S16(d, 0x32); p++) {
                    if (!kf_part_counts(a, d, p)) continue;
                    const u8* part = PTR(d, 0x34 + p * 4);
                    if (S8(r, 2) > (int)part[1]) continue;
                    const int depth = kf_touch(PTR(a, 0x1c + s * 4), part);
                    if (depth < 0) continue;
                    if (S8(r, 2) < (int)part[1] || I32(r, 8) < depth) {
                        I32(r, 8) = depth;
                        U8(r, 2) = part[1];
                        U8(r, 6) = (u8)p;
                        U8(s_hitResults[i], 4) = (u8)s;
                    }
                }
            }
            if (I32(r, 8) != -1) {
                U16(r, 0) |= 2;
                U8(r, 7) = (u8)i;
                any = true;
                U16(s_hitResults[i], 0) |= 1;
                U8(s_hitResults[i], 5) = (u8)j;
            }
        }
    }
    return any;
}

// Each fighter's distance from the player, for a stab's choice (0x2087470).
static void kf_hit_distances(void)
{
    if (U8(s_hitters[0], 5) != 0) return;
    const int* at = (const int*)PTR(fight_player(), 0x3c0);
    for (int i = 1; i < s_hitCount; i++) {
        const u8* h = s_hitters[i];
        if (U8(h, 5) == 0 || (U8(h, 5) == 2 && U8(h, 6) != 0)) continue;
        const int* p = (const int*)PTR(PTR(h, 0x38), 4);
        const int v[3] = { p[0] - at[0], 0, p[2] - at[2] };
        const int zero[3] = { 0, 0, 0 };
        I32(s_hitResults[i], 12) = kf_dist3(v, zero);
    }
}

// A stab takes only the nearest it reaches (0x2087040).
static void kf_stab_nearest(void)
{
    if (U8(s_hitters[0], 5) != 0 || (U16(s_hitResults[0], 0) & 1) == 0) return;
    if ((U16(PTR(s_hitters[0], 0xc), 0) & 0xf) == 1) {
        u8 mark[9] = { 0 };
        int best = 0, nearest = 0x7ffff;
        for (int i = 1; i < s_hitCount; i++) {
            if ((U16(s_hitResults[i], 0) & 2) == 0 || U8(s_hitResults[i], 7) != 0) continue;
            mark[i] = 1;
            if (I32(s_hitResults[i], 12) < nearest) {
                mark[best] = 1;
                mark[i] = 2;
                nearest = I32(s_hitResults[i], 12);
                best = i;
            }
        }
        if (best != 0) {
            for (int i = 1; i < s_hitCount; i++) {
                if (mark[i] == 1) U16(s_hitResults[i], 0) &= 0xfffd;
                if (mark[i] == 2) U8(s_hitResults[0], 5) = (u8)i;
            }
        }
    }
    const int t = S8(s_hitResults[0], 5);
    if (t >= 0 && (U16(s_hitResults[t], 0) & 1) != 0 && U8(s_hitResults[t], 5) == 0) {
        U16(s_hitResults[0], 0) &= 0xfffd;
        U16(s_hitResults[t], 0) &= 0xfffe;
    }
}

// Where the blow struck (0x2086d58 / 0x2086cf4): between the sphere and the part.
static void kf_strike_point(int* out, const u8* att, int s, const u8* def, int p)
{
    const u8* sh = PTR(att, 0x1c + s * 4);
    const u8* pt = PTR(def, 0x34 + p * 4);
    const int* a = (const int*)PTR(sh, 4);
    const int* b = (const int*)PTR(pt, 4);
    out[0] = out[1] = out[2] = 0;
    switch (U8(att, 7)) {
    case 0: case 5: case 6: case 7:
        if (U8(PTR(att, 0xc), 6) == 0xc) { out[0] = a[0]; out[1] = a[1]; out[2] = a[2]; return; }
        break;
    default: break;
    }
    if (sh[0] * 9 + pt[0] == 0x46) {                                   // 0x2086cf4
        out[0] = (b[0] - b[3] < a[0] - a[3]) ? b[0] - b[3] : a[0] - a[3];
        out[1] = (a[1] + b[1]) >> 1;
        out[2] = (a[2] + b[2]) >> 1;
    }
}

// Yawn's pose answered by the swipe (0x20808a8).
static bool kf_pose_answered(int pose, int code)
{
    if (code == 0) return true;
    switch (pose) {
    case 2: return code == 6;
    case 3: case 4: return code == 8;
    case 1: case 8: return code == 4;
    default: return false;
    }
}

// RE1's blood (0x2018260: effect 0, its tint row by enemy, 0x211d02a), the
// player's by 0x20182f0. The DS's table has its naked and green-coat zombies
// (kinds 5, 7) green; here every zombie is red unless Blood Color says green,
// by the user's choice: only the Hunter (kind 1) and Yawn keep their own.
static void kf_blood(int kind, const int* at)
{
    static const u8 rows[8] = { 0, 8, 0, 0, 0x14, 0, 0, 0 };            // by knife kind
    KnifeEffect_Blood((kind >= 0 && kind < 8) ? rows[kind] : 0, at);
}

// The hit's effect (0x2086820), by the attack's effect byte and the
// defender's kind and mark: the quake, the sound and the points, and what
// the blow came to - 1 turned aside (Yawn, unopened), 4 his pose answered,
// 2 a grab.
static int kf_hit_effect(int* at, const u8* attack, int kind, int mark)
{
    const unsigned int e = attack[6];
    int result = 0;
    bool blood = false;
    unsigned int sound = 0xff;
    switch (e) {
    case 0: break;
    case 1: blood = true; sound = 2; break;
    default: blood = true; sound = 1; break;
    case 0xa: sound = 9; kf_points_for(2); break;
    case 0xb: sound = 0x35; kf_points_for(3); result = 4; break;
    case 0xc: kf_quake(3); kf_flash_new(2); kf_teeth_new(at); sound = 7; break;
    case 0xd: kf_quake(3); kf_flash_new(6); sound = 9; break;
    case 0xe: case 0xf: case 0x10: case 0x11: case 0x12: case 0x13:
        kf_strike_new(at, (int)e - 0xe); kf_quake(5); kf_flash_new(0); sound = 0x1a; break;
    case 0x14: kf_strike_new(at, (int)e - 0xd); kf_quake(7); kf_flash_new(3); sound = 0x47; break;
    case 0x15: KnifeEffect_Blood(0, at);                                // 0x20182f0
        // fall through
    case 0x16: kf_splat_new(0, attack[4]); kf_quake(3); kf_flash_new(7); sound = 0x28; break;
    case 0x17: kf_splat_new(0, attack[4]); kf_quake(3); kf_flash_new(5); result = 2; break;
    case 0x18:
        if (kind == 0x12) { kf_splat_new(1, attack[4]); kf_splat_new(2, attack[4]); kf_quake(0xf); kf_flash_new(4); }
        else kf_blood(kind, at);
        break;
    case 0x19: kf_splat_new(1, attack[4]); kf_quake(0xf); kf_flash_new(8); sound = 0x50; break;
    }
    if (blood) {
        if (kind == 4) {
            if (mark == 0) {
                kf_sword_new(at, (int)e - 1);
                sound = 0x4d;
                kf_quake(3);
                result = 1;
            } else {
                kf_blood(4, at);
            }
        } else if (mark == 0) {
            kf_blood(kind, at);
        } else {
            // two bursts apart, across the cut's line (0x212e3a0)
            static const signed char across[8][2] = {
                { -1, -1 }, { -1, 0 }, { -1, 1 }, { 0, 1 }, { 1, 1 }, { 1, 0 }, { 1, -1 }, { 0, -1 },
            };
            int p[3] = { at[0], at[1], at[2] };
            if (e == 1) p[0] -= 0x180;
            else if (e - 2 < 8) {
                p[1] += across[e - 2][0] * 0x180;
                p[2] += across[e - 2][1] * 0x180;
            }
            const bool nearer = p[2] < at[2];
            p[2] += nearer ? -0x80 : 0x80;
            kf_blood(kind, p);
            const int q[3] = { at[0], at[1], nearer ? at[2] + 0x80 : at[2] - 0x80 };
            kf_blood(kind, q);
            kf_quake(5);
            sound = 3;
        }
    }
    if (sound < 0x51) KnifeSound_At((int)sound, at);
    return result;
}

// The damage of a blow (0x208659c), into the defender's hit-taken record.
static void kf_deal(int ai, int di, const int* at, int effect)
{
    u8* d = s_hitters[di];
    u8* a = s_hitters[ai];
    const short* attack = (const short*)PTR(a, 0xc);
    u8* taken = PTR(d, 0x10);
    float dmg = (float)s_damageTable[attack[1]];
    if (dmg != 0.0f) {
        if (KnifeFight_SystemByte(4) == 0 || U8(a, 5) != 0 || U8(d, 5) != 1) {
            if (attack[0] == 6) dmg *= *(float*)PTR(a, 8);
            else dmg = *(float*)(PTR(d, 8) + 4) * (dmg * *(float*)PTR(a, 8));
        }
        if (dmg < 1.0f) dmg = 1.0f;
    }
    S16(taken, 0) = (short)(int)dmg;
    S16(taken, 2) = attack[0];
    U8(taken, 4) = (u8)attack[2];
    U8(taken, 5) = U8(s_hitResults[di], 6);
    U8(taken, 6) = U8(a, 7);
    U8(taken, 7) = U8(attack, 7);
    I32(taken, 8) = at[0];
    I32(taken, 12) = at[1];
    I32(taken, 16) = at[2];
    const unsigned short type = U16(taken, 2);
    if (U8(a, 7) == 0x12 && KnifePlayer_StabChain() != 0) U16(taken, 2) = (unsigned short)((U16(taken, 2) & 0xfff0) | 5);
    if (U8(a, 7) == 2 && U8(d, 5) == 0 && (type & 0xf) == 3 && U8(taken, 5) == 1) {
        U8(a, 4) |= 4;
        U8(d, 4) |= 8;
    }
    if (effect == 1) U8(a, 0x17) |= 1;
    else if (effect == 2) U8(d, 0x17) |= 2;
    else if (effect == 4) U8(d, 0x17) |= 4;
}

// Deal out the touches (0x2086df0).
static void kf_hits_resolve(void)
{
    kf_stab_nearest();
    for (int i = 0; i < s_hitCount; i++) {
        if ((U16(s_hitResults[i], 0) & 2) == 0) continue;
        const int ai = S8(s_hitResults[i], 7);
        u8* d = s_hitters[i];
        u8* a = s_hitters[ai];
        U8(a, 4) |= 1;
        U8(d, 4) |= 2;
        U8(d, 0x15) = U8(a, 0x14);
        int at[3];
        kf_strike_point(at, a, S8(s_hitResults[ai], 4), d, S8(s_hitResults[i], 6));
        const int effect = kf_hit_effect(at, PTR(a, 0xc), U8(d, 7), U8(PTR(d, 8), 8));
        kf_deal(ai, i, at, effect);
        *(float*)(PTR(d, 0x10) + 0x14) = 1.0f;
        if (U8(a, 5) == 0) {
            if ((U16(PTR(a, 0xc), 0) & 0xf) == 1) S16(a, 0x18) = 0;
            if (effect != 1) {
                u8 mark = U8(PTR(d, 8), 8);
                if (U8(d, 7) == 4 && !kf_pose_answered(U8(PTR(a, 0xc), 4), U8(PTR(d, 0xc), 4))) mark = 0;
                else if (U8(d, 7) == 4) mark = 2;
                if (mark == 2) {
                    KnifeEffect_Critical();                            // 0x2088310
                    kf_points_for(4);
                } else if ((U16(PTR(a, 0xc), 0) & 0xf) == 1) {
                    kf_points_for(1);
                } else if ((U16(PTR(a, 0xc), 0) & 0xf) == 2) {
                    kf_points_for(0);
                }
                kf_count_hit(mark, 1);
                *(float*)(PTR(d, 0x10) + 0x14) = kf_multiplier();
            }
        } else if (U8(a, 5) == 1) {
            S16(a, 0x18) = 0;
        } else if (U8(a, 5) == 2) {
            if (U8(a, 6) == 0) {
                kf_count_hit(effect == 4 ? 1 : 0, 0);
                *(float*)(PTR(d, 0x10) + 0x14) = kf_multiplier();
            } else if (U8(a, 6) == 1) {
                S16(a, 0x18) = 0;
            }
        }
    }
}

// Every update, after the fighters (0x208752c).
static void kf_hits_update(void)
{
    if (s_hitCount > 1) {
        kf_hit_distances();
        if (kf_hit_pairs()) {
            kf_hits_resolve();
            I32(s_fight, 0x18) = 0;                                     // 0x2088438
        }
    }
}

// ---- the player (0x208d64c and below) ------------------------------------------
// The attack frames (0x211fad4, the same for every character; 0x212e710),
// 16 bytes a row: properties row, the frame the blow goes live, the frame
// it is a miss after, what the frames accept (2 slash, 3 combo, 4 stab,
// 5 nothing), two event frames, -, the aim timer, two sound frames,
// -, -, the bite frame, blend frames, mode << 4 | root flags, animation.
static const u8 s_attackRows[17][16] = {
    { 0, 0,  0, 0, 0,  0,  0,  0, 0, 0, 0, 0,  0,  8, 16,  0 },
    { 9, 8, 11, 3, 6, 15, 32, 14, 8, 0, 0, 0,  0,  4,  0,  1 },
    { 5, 8, 11, 3, 6, 15, 32, 15, 8, 0, 0, 0,  0,  4,  0,  2 },
    { 3, 8, 11, 3, 6, 15, 33, 18, 6, 0, 0, 0,  0,  4,  0,  3 },
    { 7, 8, 11, 3, 6, 15, 33, 14, 8, 0, 0, 0,  0,  4,  0,  4 },
    { 2, 8, 11, 3, 6, 15, 32, 15, 8, 0, 0, 0,  0,  4,  0,  5 },
    { 6, 8, 11, 3, 6, 15, 32, 15, 8, 0, 0, 0,  0,  4,  0,  6 },
    { 4, 8, 11, 3, 6, 15, 32, 14, 8, 0, 0, 0,  0,  4,  0,  7 },
    { 8, 8, 11, 3, 6, 15, 32, 15, 8, 0, 0, 0,  0,  4,  0,  8 },
    { 1, 8, 10, 1, 6, 10, 22,  6, 6, 0, 0, 0,  0,  4,  0,  9 },
    { 0, 0,  0, 0, 0,  0, 21,  0, 0, 0, 0, 0,  0,  8,  0, 10 },
    { 0, 0,  0, 0, 0,  0,  0,  0, 0, 0, 0, 0,  0,  1,  0, 11 },
    { 0, 0,  0, 0, 0,  0,  0,  0, 0, 0, 0, 0,  0,  8,  0, 12 },
    { 0, 0,  0, 0, 0,  0,  0,  0, 0, 0, 0, 0, 22,  1,  0, 13 },
    { 0, 0,  0, 0, 0,  0,  0,  0, 0, 0, 0, 0,  7,  1, 16, 14 },
    { 0, 0,  0, 0, 0,  0,  0,  0, 0, 0, 0, 0,  0,  1,  0, 15 },
    { 0, 0,  0, 0, 0,  0, 21,  0, 0, 0, 0, 0,  0, 24,  0, 10 },
};
// The attack properties (0x211fa84), 8 bytes a row: hit type (1 stab, 2
// slash), damage class (0 stab, 1 across, 2 diagonal, 3 up/down), direction
// code, id.
static const short s_attackProps[10][4] = {
    { 0, 0, 0, 0 }, { 1, 0, 0, 1 }, { 2, 2, 1, 2 }, { 2, 3, 2, 3 }, { 2, 2, 3, 4 },
    { 2, 1, 4, 5 }, { 2, 2, 5, 6 }, { 2, 3, 6, 7 }, { 2, 2, 7, 8 }, { 2, 1, 8, 9 },
};
// The reach of attacks 1..9 (0x212e734: men 0x211f9ec, women 0x211f9d8).
static const short s_reach[2][9] = {
    { 1879, 1817, 1802, 1764, 1761, 1779, 1768, 1817, 2190 },
    { 1819, 1828, 1810, 1667, 1483, 1636, 1509, 1820, 2068 },
};
// The arm's turn for attacks 1..9, yaw and pitch (0x212e758: men 0x211fa14,
// women 0x211fa38).
static const short s_aimTurn[2][18] = {
    { 3994, 3994, 140, 3994, 3960, 0, 5, 3889, 3975, 5, 164, 3831, 140, 4030, 3980, 3907, 4025, 0 },
    { 3975, 3990, 188, 4014, 169, 4055, 130, 3781, 3871, 5, 202, 3831, 211, 4075, 106, 3990, 0, 45 },
};
// What may follow each slash in a combo (0x211fa5c).
static const u8 s_combos[8][5] = {
    { 2, 6, 7, 3, 4 }, { 1, 5, 8, 3, 4 }, { 4, 6, 8, 1, 2 }, { 3, 5, 7, 1, 2 },
    { 6, 2, 4, 7, 8 }, { 5, 1, 3, 7, 8 }, { 8, 1, 4, 5, 6 }, { 7, 2, 3, 5, 6 },
};
// The screen directions of attacks 1..8 (0x211f93c), DS screen pixels.
static const int s_cutDirs[8][2] = {
    { 255, 0 }, { -255, 0 }, { 0, -191 }, { 0, 191 },
    { 255, -191 }, { -255, 191 }, { -255, -191 }, { 255, 191 },
};

// Is a stab the 4th or a slash the 2nd of a chain (0x20883a0)?
int KnifePlayer_StabChain(void)
{
    u8* p = fight_player();
    if (U8(p, 0x17b) != 1) return 0;
    if (U8(p, 0x92) == 9) return (U8(p, 0x286) == 4) ? 1 : 0;
    return (U8(p, 0x286) == 2) ? 2 : 0;
}

// The arm's animation row n (0x208ba3c).
static void kf_arm_play(u8* p, int n)
{
    PTR(p, 0x2b4) = (u8*)s_attackRows[n];
    const u8* row = PTR(p, 0x2b4);
    U8(p, 0x98) = (u8)(row[0xd] - 1);
    S16(p, 0x2a2) = (short)(0x1000 / row[0xd]);
    S16(p, 0x2a0) = (short)(row[0xe] >> 4);
    U8(p, 0x2a4) = (u8)(row[0xe] & 0xf);
    U16(p, 0x29e) = row[7];
    S16(p, 0x28a) = 0;
    PTR(p, 0x32c) = (u8*)s_attackProps[row[0]];
    S16(p, 0x338) = 0;
    s_current = p;
    KnifeModel_SetAnimation(p, U8(p, 9) & 1 ? 29 : 28, row[0xf]);
    if (U8(p, 0x91) == 2) KnifeModel_SetFrame(p, 4);
}

// The arm turned toward the cut (0x208b84c): node 1 to (0, +0x28c, -+0x28e).
static void kf_arm_turn(u8* p)
{
    KnifeModel_ArmTurn(p, S16(p, 0x28c), (short)-S16(p, 0x28e));
}

static void kf_knife_spheres(u8* p);

// The arm's next frame (0x208b904): the blow goes live on the row's frame,
// a miss is counted once the frame after passes untouched.
static int kf_arm_animate(u8* p)
{
    if (U8(p, 0x289) != 0) {
        U8(p, 0x289) = (u8)(U8(p, 0x289) - 1);
        if ((U8(p, 0x289) & 1) != 0) return 0;
    }
    s_current = p;
    const int done = KnifeModel_Advance(p, U16(p, 0x2a0) & 0xff, S16(p, 0x2a2), U8(p, 0x2a4));
    kf_arm_turn(p);
    S16(p, 0x28a) = (short)KnifeModel_Frame(p);
    const u8* row = PTR(p, 0x2b4);
    if (row[0] != 0) {
        if (S16(p, 0x338) != 0 && (short)row[2] < S16(p, 0x28a)) {
            S16(p, 0x338) = 0;
            if (U8(p, 0x4bc) == 0) kf_count_miss();
        }
        if (U16(p, 0x28a) == row[1]) {
            S16(p, 0x338) = 1;
            U8(p, 0x334) = kf_hit_serial();
        }
    }
    if (U8(p, 0x90) != 0) {
        for (int i = 0; i < 2; i++) {
            if (row[8 + i * 2] != 0 && U16(p, 0x28a) == row[8 + i * 2]) KnifeSound_At(row[9 + i * 2], (int*)(p + 0x30));
        }
    }
    kf_knife_spheres(p);
    return done;
}

static void kf_player_idle_state(u8* p) { U8(p, 0x91) = 0; U8(p, 0x92) = 0; U8(p, 0x93) = 0; }   // 0x208b3b0

// Past the row's turning-off frame (0x208b7c8)?
static bool kf_arm_past(u8* p)
{
    const unsigned short f = PTR(p, 0x2b4)[6];
    return f != 0 && (short)f <= S16(p, 0x28a);
}

// The arm played on to its end, or to its row's frame 6 (0x208b768).
static bool kf_arm_until(u8* p)
{
    U8(p, 0x2a5) = (u8)kf_arm_animate(p);
    if (U8(p, 0x2a5) == 0) {
        if (kf_arm_past(p)) {
            U8(p, 0x91) = 0; U8(p, 0x92) = 1; U8(p, 0x93) = 0;           // 0x208b398
            return true;
        }
        return false;
    }
    kf_player_idle_state(p);
    return true;
}

// May the next cut come now (0x208b7f4)?
static bool kf_next_cut_open(u8* p)
{
    const u8* row = PTR(p, 0x2b4);
    if ((int)(row[2] + 3) >= S16(p, 0x28a)) return false;
    if (U8(p, 0x4bc) == 0) return false;
    return row[3] != 0 && row[3] != 5;
}

// The cut's two ends to an attack (0x208bb28): the middle the aim (clamped,
// 0x208c730), under 6 pixels a stab, else the nearest of the 8 directions.
static int kf_cut_attack(u8* p)
{
    const int x1 = S16(p, 0x2fc), y1 = S16(p, 0x2fe), x2 = S16(p, 0x300), y2 = S16(p, 0x302);
    short ax = (short)((x1 + x2) / 2), ay = (short)((y1 + y2) / 2);
    if (ay < 0x10) ay = 0x10;
    if (ay > 0xb0) ay = 0xb0;
    if (ax < 0x10) ax = 0x10;
    if (ax > 0xf0) ax = 0xf0;
    S16(p, 0x304) = ax;
    S16(p, 0x306) = ay;
    const float dx = (float)(x2 - x1), dy = (float)(y2 - y1);
    const float len = sqrtf(dx * dx + dy * dy);
    if (len < 6.0f) return 9;
    int best = -1;
    float most = -2.0f;
    for (int i = 0; i < 8; i++) {
        const float cx = (float)s_cutDirs[i][0], cy = (float)s_cutDirs[i][1];
        const float cl = sqrtf(cx * cx + cy * cy);
        const float dot = (cx * dx + cy * dy) / (cl * len);
        if (most < dot) { most = dot; best = i; }
    }
    return best + 1;
}

// What the arm's frame lets through (0x208c014).
static int kf_cut_allowed(u8* p, int attack, int accepts)
{
    if (U8(p, 0x91) != 2) return attack;
    switch (accepts) {
    case 2: return (attack == 9) ? 0 : attack;
    case 3:
        if (attack == 9) return 0;
        for (int i = 0; i < 5; i++) {
            if (attack == s_combos[U8(p, 0x92) - 1][i]) return attack;
        }
        return 0;
    case 4: return (attack != 9) ? 0 : attack;
    case 5: return 0;
    default: return attack;
    }
}

// A ready cut, if the arm takes it (0x208bc58).
static int kf_take_cut(u8* p, int accepts)
{
    if (U8(p, 0x178) == 0 || U8(p, 0x2f8) == 0) return 0;
    const int a = kf_cut_allowed(p, kf_cut_attack(p), accepts);
    if (a != 0) U8(p, 0x2f8) = 0;
    return a;
}

// A diagonal near an edge turns straight (0x208c658).
static void kf_edge_rule(u8* p)
{
    static const u8 straightUp[8]     = { 0, 0, 0, 0, 3, 4, 3, 4 };     // 0x212e6cc, from attack 5
    static const u8 straightAcross[8] = { 0, 0, 0, 0, 1, 2, 2, 1 };     // 0x212e6d0
    const unsigned int a = U8(p, 0x92);
    if (a < 5 || a == 9) return;
    const int byY = (S16(p, 0x306) > 0x2f && S16(p, 0x306) < 0x91) ? 0 : 1;
    const int byX = (S16(p, 0x304) > 0x2f && S16(p, 0x304) < 0xd1) ? 0 : 1;
    const int k = byX + byY * 2;
    if (k == 2) U8(p, 0x92) = straightAcross[a - 1];             // near the top or bottom
    else if (k == 1 || k == 3) U8(p, 0x92) = straightUp[a - 1];  // near a side
}

static void kf_aim_ray(u8* p);

// Start the cut the input asks for (0x208bed8).
static int kf_start_cut(u8* p, int accepts)
{
    const int a = kf_take_cut(p, accepts);
    if (a == 0) return 0;
    if (a == 9) { if (U8(p, 0x287) <= U8(p, 0x286)) return 0; }
    else if (U8(p, 0x288) <= U8(p, 0x286)) return 0;
    U8(p, 0x91) = 2;
    U8(p, 0x92) = (u8)a;
    U8(p, 0x93) = 0;
    kf_edge_rule(p);
    kf_aim_ray(p);
    return a;
}

// The arm's aim eased to +0x290/+0x292 over n frames (0x208c150).
static void kf_aim_ease(u8* p, int n)
{
    U16(p, 0x28c) &= 0xfff;
    U16(p, 0x28e) &= 0xfff;
    int dy = S16(p, 0x290) - S16(p, 0x28c);
    if (dy < -0x800) dy += 0x1000; else if (dy > 0x800) dy -= 0x1000;
    int dp = S16(p, 0x292) - S16(p, 0x28e);
    if (dp < -0x800) dp += 0x1000; else if (dp > 0x800) dp -= 0x1000;
    S16(p, 0x294) = (short)(dy / n);
    S16(p, 0x296) = (short)(dp / n);
    S16(p, 0x298) = 0;
    S16(p, 0x29a) = 0;
    S16(p, 0x29c) = (short)n;
}

// Every update (0x208c0b8).
static void kf_aim_step(u8* p)
{
    if (S16(p, 0x29c) == 0) return;
    S16(p, 0x29c) = (short)(S16(p, 0x29c) - 1);
    if (S16(p, 0x29c) != 0) {
        S16(p, 0x28c) = (short)(S16(p, 0x28c) + S16(p, 0x294));
        S16(p, 0x28e) = (short)(S16(p, 0x28e) + S16(p, 0x296));
        S16(p, 0x294) = (short)(S16(p, 0x294) + S16(p, 0x298));
        S16(p, 0x296) = (short)(S16(p, 0x296) + S16(p, 0x29a));
        U16(p, 0x28c) &= 0xfff;
        U16(p, 0x28e) &= 0xfff;
        return;
    }
    S16(p, 0x28c) = S16(p, 0x290);
    S16(p, 0x28e) = S16(p, 0x292);
}

// The arm's aim at the attack point (0x208c218), less the attack's own turn.
static void kf_aim_at_point(u8* p)
{
    if (I32(p, 0x308) == 0 && I32(p, 0x30c) == 0 && I32(p, 0x310) == 0) {     // 0x208c7f0
        S16(p, 0x290) = 0;
        S16(p, 0x292) = 0;
    } else {
        const int dx = I32(p, 0x308) - I32(p, 0x314);
        const int dy = I32(p, 0x30c) - I32(p, 0x318);
        const int dz = I32(p, 0x310) - I32(p, 0x31c);
        const int flat = (int)KnifeMath_Sqrt((unsigned int)(dx * dx + dz * dz));
        int up = (int)KnifeMath_Sqrt((unsigned int)(dy * dy));
        if ((I32(p, 0x318) < I32(p, 0x30c) && I32(p, 0x308) < I32(p, 0x314)) ||
            (I32(p, 0x30c) < I32(p, 0x318) && I32(p, 0x314) < I32(p, 0x308))) up = -up;
        const int pitch = KnifeMath_Atan2Idx(up, flat);
        int fwd = (int)KnifeMath_Sqrt((unsigned int)(dx * dx + dy * dy));
        int side = (int)KnifeMath_Sqrt((unsigned int)(dz * dz));
        if (I32(p, 0x308) < I32(p, 0x314)) fwd = -fwd;
        if (I32(p, 0x310) < I32(p, 0x31c)) side = -side;
        const int yaw = (short)KnifeMath_Atan2Idx(side, fwd);
        U16(p, 0x290) = (unsigned short)(0xfff & (unsigned short)((int)((unsigned int)(yaw * -0x10000) >> 0x10) >> 4));
        U16(p, 0x292) = (unsigned short)(0xfff & (unsigned short)(pitch >> 4));
    }
    const int a = U8(p, 0x92) - 1;
    const short* turn = s_aimTurn[U8(p, 0x4c4)];
    U16(p, 0x290) = (unsigned short)((S16(p, 0x290) - turn[a * 2]) & 0xfff);
    U16(p, 0x292) = (unsigned short)((S16(p, 0x292) - turn[a * 2 + 1]) & 0xfff);
}

// The cut's attack point (0x208c398): the ray from the camera through the
// cut's middle, from where it crosses the player's plane (x = 0) out to
// where it leaves the attack's reach around the eyes; with no crossing,
// 0x600 straight ahead of the eyes. Worked in the DS's own units (world / 18).
static void kf_aim_ray(u8* p)
{
    const int reach = s_reach[U8(p, 0x4c4)][U8(p, 0x92) - 1];
    float ray[6];
    KnifeView_Ray(S16(p, 0x304), S16(p, 0x306), ray);                   // 0x208af50
    // the ray's point at x = 0 (0x207aa74)
    if (ray[3] != 0.0f) {
        const float t = -ray[0] / ray[3];
        ray[0] = 0.0f;
        ray[1] += t * ray[4];
        ray[2] += t * ray[5];
    }
    const float ex = (float)I32(p, 0x314), ey = (float)I32(p, 0x318), ez = (float)I32(p, 0x31c);
    const float ox = ray[0] - ex, oy = ray[1] - ey, oz = ray[2] - ez;
    const float b = ox * ray[3] + oy * ray[4] + oz * ray[5];
    const float c = ox * ox + oy * oy + oz * oz - (float)reach * (float)reach;
    const float disc = b * b - c;
    if (disc >= 0.0f) {
        const float t = -b + sqrtf(disc);
        for (int k = 0; k < 3; k++) {
            const float w = ray[k] + t * ray[3 + k];
            const int ds = (int)lrintf(w / 18.0f);
            I32(p, 0x308 + k * 4) = ds * 18;
        }
    } else {
        I32(p, 0x308) = I32(p, 0x314) + 0x600;
        I32(p, 0x30c) = I32(p, 0x318);
        I32(p, 0x310) = I32(p, 0x31c);
    }
}

// The knife's spheres and the player's parts, every frame (0x208b428):
// two on the blade, three along the tip's sweep since the last frame,
// radius 130 (men) or 170 (women), 0.85 of that for a stab; the parts a
// body, the hand and the head.
static void kf_knife_spheres(u8* p)
{
    const float m = (U8(p, 0x91) == 2 && U8(p, 0x92) == 9) ? 0.85f : 1.0f;
    const int radius = (int)((U8(p, 0x4c4) == 0 ? 130.0f : 170.0f) * m);
    const int zero[3] = { 0, 0, 0 };
    int tip[3], blade[3], hand[3];
    KnifeModel_NodeWorld(p, 7, zero, tip);
    KnifeModel_NodeWorld(p, 6, zero, blade);
    int* s0 = (int*)PTR(p, 0x398);
    s0[3] = radius;
    s0[0] = (tip[0] + blade[0]) / 2;
    s0[1] = (tip[1] + blade[1]) / 2;
    s0[2] = (tip[2] + blade[2]) / 2;
    int* s1 = (int*)PTR(p, 0x3a0);
    s1[3] = radius;
    s1[0] = (s0[0] + I32(p, 0x4a8)) / 2;
    s1[1] = (s0[1] + I32(p, 0x4ac)) / 2;
    s1[2] = (s0[2] + I32(p, 0x4b0)) / 2;
    I32(p, 0x4a8) = s0[0]; I32(p, 0x4ac) = s0[1]; I32(p, 0x4b0) = s0[2];
    int sweep[3][3];
    int v[3];
    for (int k = 0; k < 3; k++) {
        v[k] = (tip[k] - I32(p, 0x49c + k * 4)) / 3;
        sweep[0][k] = tip[k];
        sweep[1][k] = tip[k] - v[k];
        sweep[2][k] = sweep[1][k] - v[k];
        I32(p, 0x49c + k * 4) = tip[k];
    }
    for (int i = 2; i < S16(p, 0x390); i++) {
        int* s = (int*)PTR(p, 0x398 + i * 8);
        s[3] = radius;
        s[0] = sweep[i - 2][0];
        s[1] = sweep[i - 2][1];
        s[2] = sweep[i - 2][2];
    }
    int* body = (int*)PTR(p, 0x3c0);
    body[3] = 0x208;
    body[0] = I32(p, 0x30);
    body[1] = I32(p, 0x34) - 0x880;
    body[2] = I32(p, 0x38);
    KnifeModel_NodeWorld(p, 5, zero, hand);
    KnifeModel_NodeWorld(p, 6, zero, blade);
    U8(p, 0x3c4) = (S16(p, 0x338) == 0) ? 7 : 0;
    int* hp = (int*)PTR(p, 0x3c8);
    hp[3] = 0x140;
    hp[0] = (hand[0] + blade[0]) / 2;
    hp[1] = (hand[1] + blade[1]) / 2;
    hp[2] = (hand[2] + blade[2]) / 2;
    int* head = (int*)PTR(p, 0x3d0);
    head[3] = 0x17c;
    head[0] = 0x80;
    head[1] = I32(p, 0x34) - 0xa00;
    head[2] = I32(p, 0x38);
    U8(p, 0x3c5) = 7;
}

// The player's hitter (0x208d2a0).
static void kf_player_hitter(u8* p)
{
    PTR(p, 0x320) = p;
    U8(p, 0x324) = 0;
    U8(p, 0x325) = 0;
    U8(p, 0x326) = 0;
    U8(p, 0x327) = 0x12;
    PTR(p, 0x328) = p + 0x36c;
    PTR(p, 0x32c) = NULL;
    PTR(p, 0x330) = p + 0x378;
    S16(p, 0x338) = 0;
    S16(p, 0x350) = 1;
    U8(p, 0x334) = 0;
    U8(p, 0x335) = 0;
    S16(p, 0x33a) = 5;
    S16(p, 0x352) = 3;
    S16(p, 0x390) = 5;
    S16(p, 0x392) = 3;
    for (int i = 0; i < 5; i++) {
        PTR(p, 0x33c + i * 4) = p + 0x394 + i * 8;
        U8(p, 0x394 + i * 8) = 7;
        PTR(p, 0x398 + i * 8) = p + 0x3ec + i * 0x10;
    }
    for (int i = 0; i < 6; i++) {
        PTR(p, 0x354 + i * 4) = p + 0x3bc + i * 8;
        U8(p, 0x3bc + i * 8) = 7;
        PTR(p, 0x3c0 + i * 8) = p + 0x43c + i * 0x10;
    }
    kf_knife_spheres(p);
    *(float*)(p + 0x36c) = (U8(p, 0x4c4) == 0) ? 1.0f : 1.2f;          // the women's knife: x1.2
    *(float*)(p + 0x370) = 1.0f;
}

// ---- the knife's trail (0x209052c and the 0x208fdbc..0x2090288 it uses) ---------
// The player's +0x2a6 names a trail in the DS's pool at 0x2137b98: +0 its
// mode (1 recording, 3 running out, 2 off; drawn while odd), +3 the
// segments kept less one (low nibble) and the quads drawn (high nibble),
// then the segments, 0x1c bytes each: the blade (node 6) and the tip (node
// 7) as they were, newest first, in the DS's drawing units (world << 12 / 18,
// y and z the other way), and a colour and alpha from a gradient. A cut
// records from its row's frame [4] to its frame [5]; the chain lengthens the
// trail and tints it (0x211f8ec). One trail here: the player's.
struct KnifeTrailSegment { int a[3], b[3]; u8 alpha; unsigned short colour; };
static u8                s_trailMode = 2;
static u8                s_trailSizes = 0;
static KnifeTrailSegment s_trail[10];

// Start and end colours by woman and chain (0x211f8ec): 5 bits of alpha at
// the top, then 8 bits each of red, green and blue.
static const unsigned int s_trailColours[2][5][2] = {
    { { 0x80ffffff, 0xffffff }, { 0x80e2e2ff, 0xffffff }, { 0x80c6c6ff, 0xffffff },
      { 0x80a8a8ff, 0xffffff }, { 0x80a0a0ff, 0xffffff } },
    { { 0x80ffffff, 0xffffff }, { 0x80ffd8cc, 0xffffff }, { 0x80ffb09a, 0xffffff },
      { 0x80ff8868, 0xffffff }, { 0x80ff8060, 0xffffff } },
};

// A new trail of 9 + 1 segments, none set (0x209052c(9, 0x10)).
static void kf_trail_create(void)
{
    memset(s_trail, 0, sizeof(s_trail));
    s_trailMode = 2;
    s_trailSizes = 9 | (9 << 4);
}

static void kf_trail_mode(u8 mode) { s_trailMode = mode; }               // 0x2090234

static void kf_trail_length(unsigned int n)                              // 0x2090250
{
    if (n <= s_trailSizes) s_trailSizes = (u8)((s_trailSizes & 0xf) | (n << 4));
}

// The gradient over the drawn segments and one more (0x2090288, colours
// unpacked by 0x2091ab8): alpha in steps of a quad count, the colours of
// one more, each truncated to whole levels.
static void kf_trail_colours(unsigned int from, unsigned int to)
{
    const int n = s_trailSizes >> 4;
    float a = (float)(from >> 27), r = (float)((from >> 19) & 31),
          g = (float)((from >> 11) & 31), b = (float)((from >> 3) & 31);
    const float da = (float)(int)((from >> 27) - (to >> 27)) / (float)n;
    const float dr = (float)(int)(((from >> 19) & 31) - ((to >> 19) & 31)) / (float)(n + 1);
    const float dg = (float)(int)(((from >> 11) & 31) - ((to >> 11) & 31)) / (float)(n + 1);
    const float db = (float)(int)(((from >> 3) & 31) - ((to >> 3) & 31)) / (float)(n + 1);
    for (int i = 0; i < n + 1; i++) {
        s_trail[i].alpha = (u8)(int)a;
        s_trail[i].colour = (unsigned short)((int)r | ((int)b << 10) | ((int)g << 5));
        a -= da; r -= dr; g -= dg; b -= db;
    }
}

// The cut's colours (0x208c840) or a chain's start (0x208cee4/0x208d040).
static void kf_trail_colours_for(u8* p, int chain)
{
    const unsigned int* c = s_trailColours[U8(p, 0x4c4)][chain];
    kf_trail_colours(c[0], c[1]);
}

// In the DS's drawing units (0x208fed8): x 4096 / 18 (its float detour,
// v << 12 plus or minus a half and truncated, gives v << 12 back).
static int kf_trail_units(int v) { return (v << 12) / 18; }

// Every update (0x208d0fc -> 0x2090138(6, 7) -> 0x208fed8): the segments
// move down one, all that are kept (0x208fdbc); the newest is the blade
// and tip now while recording, nothing otherwise.
static void kf_trail_update(u8* p)
{
    for (int i = s_trailSizes & 0xf; i > 0; i--) {
        memcpy(s_trail[i].a, s_trail[i - 1].a, sizeof(s_trail[i].a));
        memcpy(s_trail[i].b, s_trail[i - 1].b, sizeof(s_trail[i].b));
    }
    if (s_trailMode == 1) {
        static const int zero[3] = { 0, 0, 0 };
        int blade[3], tip[3];
        KnifeModel_NodeWorld(p, 6, zero, blade);                        // 0x2091448
        KnifeModel_NodeWorld(p, 7, zero, tip);
        s_trail[0].a[0] = kf_trail_units(blade[0]);
        s_trail[0].a[1] = -kf_trail_units(blade[1]);
        s_trail[0].a[2] = -kf_trail_units(blade[2]);
        s_trail[0].b[0] = kf_trail_units(tip[0]);
        s_trail[0].b[1] = -kf_trail_units(tip[1]);
        s_trail[0].b[2] = -kf_trail_units(tip[2]);
    } else {
        memset(s_trail[0].a, 0, sizeof(s_trail[0].a));
        memset(s_trail[0].b, 0, sizeof(s_trail[0].b));
    }
}

int KnifeFight_TrailQuads(void) { return (s_trailMode & 1) ? (s_trailSizes >> 4) : 0; }   // 0x208fba0

// Quad i, between segments i and i + 1 (0x208f8ec): none unless both have
// a blade point and segment i an alpha. Its corners in ring order (blade,
// tip, next tip, next blade) back in world units; segment i's alpha; the
// colour the DS shades between the two segments' colours, here their mean.
bool KnifeFight_TrailQuad(int i, int* corners, float* rgb, float* alpha)
{
    const KnifeTrailSegment& s = s_trail[i];
    const KnifeTrailSegment& t = s_trail[i + 1];
    if ((s.a[0] | s.a[1] | s.a[2]) == 0 || (t.a[0] | t.a[1] | t.a[2]) == 0 || s.alpha == 0)
        return false;
    const int* from[4] = { s.a, s.b, t.b, t.a };
    for (int k = 0; k < 4; k++) {
        corners[k * 3 + 0] = from[k][0] * 18 / 4096;
        corners[k * 3 + 1] = -from[k][1] * 18 / 4096;
        corners[k * 3 + 2] = -from[k][2] * 18 / 4096;
    }
    rgb[0] = (float)((s.colour & 31) + (t.colour & 31)) / 62.0f;
    rgb[1] = (float)(((s.colour >> 5) & 31) + ((t.colour >> 5) & 31)) / 62.0f;
    rgb[2] = (float)(((s.colour >> 10) & 31) + ((t.colour >> 10) & 31)) / 62.0f;
    *alpha = (float)s.alpha / 31.0f;
    return true;
}

// The player's start (0x208d3e8): Master of Knifing's health (Chris 100,
// Jill 130, refilled every stage), the hitter, the ready animation (row 11).
static void kf_player_start(u8* p, int character)
{
    U8(p, 9) = (u8)character;
    U8(p, 0x179) = 0;                                                   // 0x208c820
    U8(p, 0x17c) = 0;
    I32(p, 0x30) = I32(p, 0x34) = I32(p, 0x38) = 0;
    S16(p, 0x42) = S16(p, 0x44) = S16(p, 0x46) = 0;
    U8(p, 10) = 1;
    U8(p, 0xc1) = 1;
    U8(p, 0xb) = 1;
    U8(p, 0x4c4) = (character == 1 || character == 3) ? 1 : 0;
    S16(p, 0x94) = (character == 1 || character == 3) ? 130 : 100;      // 0x211e0e4, Master's column
    // A Rebirth door fight: the player's own health (0x208d478 leaves it;
    // 0x208d128 takes the game's, 0x2144bc0+0xd8)
    if (g_knifeMode == 2) S16(p, 0x94) = g_playerEntity.health;
    U8(p, 0x289) = 0;
    U8(p, 0x286) = 0;
    U8(p, 0x287) = 4;
    U8(p, 0x288) = 2;
    U8(p, 0x17a) = 0;
    U8(p, 0x178) = 0;
    S16(p, 0x29c) = 0;
    S16(p, 0x28e) = 0;
    S16(p, 0x28c) = 0;
    I32(p, 0x314) = 0;
    I32(p, 0x318) = -2079;                                              // 0x211f9a8
    I32(p, 0x31c) = 0;
    kf_trail_create();                                                  // +0x2a6
    kf_trail_colours(0x80ffffff, 0xffffff);
    kf_trail_mode(2);
    U8(p, 0x2c0) = 0;                                                   // 0x208af20
    U8(p, 0x2c1) = 1;
    U8(p, 0x2c2) = 0;
    U8(p, 0x2f8) = 0;
    kf_player_hitter(p);
    S16(p, 0x4c0) = 0;                                                  // 0x208c640
    S16(p, 0x4c2) = 0;
    U8(p, 0x4be) = 0;
    U8(p, 0x90) = 1;
    U8(p, 0x91) = 0;
    U8(p, 0x92) = 3;
    U8(p, 0x93) = 0;
}

// Dead (0x208cb10).
static void kf_player_dies(u8* p)
{
    U8(p, 0x91) = 1;
    U8(p, 0x92) = 3;
    U8(p, 0x93) = 0;
    S16(p, 0x338) = 0;
    S16(p, 0x350) = 0;
    U8(p, 0x17a) = 1;
}

// A hit taken (0x208cb3c): the damage, a flinch (row 10), or the dog's grab.
static void kf_player_hurt(u8* p)
{
    if (U8(s_fight, 3) != 0 || (U8(p, 0x324) & 10) == 0) return;
    U8(p, 0x179) = 0;                                                   // 0x208c820
    kf_count_damage(S16(p, 0x378));
    if (U8(p, 0x17c) != 0) S16(p, 0x378) = 0;
    S16(p, 0x94) = (short)(S16(p, 0x94) - S16(p, 0x378));
    if (S16(p, 0x94) < 0) {
        kf_player_dies(p);
    } else {
        if ((U8(p, 0x337) & 2) != 0) {
            U8(p, 0x324) = 0;
            U8(p, 0x289) = 4;
            return;
        }
        U8(p, 0x91) = 1;
        U8(p, 0x93) = 0;
        if ((U8(p, 0x324) & 8) == 0) U8(p, 0x92) = 1;
        else U8(p, 0x92) = (U8(PTR(p, 0x330), 6) == 2) ? 2 : 1;
    }
    U8(p, 0x324) = 0;
}

// The mash meters (0x208c540): presses and stick moves fill +0x4c2, the
// stick's sweep +0x4c0, each up to 999.
static void kf_mash(u8* p)
{
    S16(p, 0x4c2) = (short)(S16(p, 0x4c2) + KnifeInput_MashPresses());
    if (S16(p, 0x4c2) > 999) S16(p, 0x4c2) = 999;
    int sweep = KnifeInput_MashSweep();
    if (sweep < 0x10) sweep = 0;
    S16(p, 0x4c0) = (short)(S16(p, 0x4c0) + sweep / 4);
    if (S16(p, 0x4c0) > 999) S16(p, 0x4c0) = 999;
}

// A meter reached n: one more mash (0x208c5fc).
static bool kf_mashed(u8* p, int n)
{
    if (S16(p, 0x4c0) < n && S16(p, 0x4c2) < n) return false;
    S16(p, 0x4c0) = 0;
    S16(p, 0x4c2) = 0;
    U8(p, 0x4be) = (u8)(U8(p, 0x4be) + 1);
    return true;
}

// A bite while grabbed (0x208ca2c): the dog's damage 0x211f724[0x16] / 4.
static bool kf_bitten(u8* p)
{
    U8(p, 0x179) = 0;                                                   // 0x208c820
    kf_quake(3);
    if (U8(s_fight, 3) != 0) return false;
    const int d = (s_damageTable[0x16] / 4) & 0xff;
    kf_count_damage(d);
    if (U8(p, 0x17c) != 0) S16(p, 0x378) = 0;
    S16(p, 0x94) = (short)(S16(p, 0x94) - d);
    if (S16(p, 0x94) < 0) {
        kf_player_dies(p);
        return true;
    }
    if ((kf_random() & 2) != 0) KnifeSound_Voice(0, &I32(p, 0x30));   // 0x20abdb4
    return false;
}

// State 0: ready, waiting for a cut (0x208d040).
static void kf_player_ready(u8* p)
{
    U8(p, 0x4bc) = 0;
    U8(p, 0x286) = 0;
    kf_trail_length(4);
    kf_trail_colours_for(p, 0);
    const u8 sub = U8(p, 0x92);
    if (sub == 2) { if (U8(p, 0x2a5) != 0) kf_player_idle_state(p); return; }
    if (sub == 1 && U8(p, 0x2a5) != 0) kf_player_idle_state(p);
    if (sub == 0 || sub == 1) kf_start_cut(p, 0);
}

// State 2: cutting (0x208c970): the next cut of a combo once the frames
// allow it, the arm back to rest when the aim timer ends.
static void kf_player_cutting(u8* p)
{
    if (U8(p, 0x93) == 0) return;
    if ((U8(p, 0x337) & 1) != 0) {
        U8(p, 0x91) = 1; U8(p, 0x92) = 0; U8(p, 0x93) = 0;
        return;
    }
    if ((U8(p, 0x324) & 1) != 0) U8(p, 0x4bc) = 1;
    if (kf_next_cut_open(p) && kf_start_cut(p, PTR(p, 0x2b4)[3]) != 0)
        U8(p, 0x286) = (u8)(U8(p, 0x286) + 1);
    if (S16(p, 0x29e) != 0) {
        S16(p, 0x29e) = (short)(S16(p, 0x29e) - 1);
        if (S16(p, 0x29e) == 0) {
            S16(p, 0x290) = 0;
            S16(p, 0x292) = 0;
            kf_aim_ease(p, 10);
        }
    }
}

// The arm while cutting (0x208c840).
static void kf_player_cut_anim(u8* p)
{
    U8(p, 0x17b) = 1;
    if (U8(p, 0x92) != 0) {
        if (U8(p, 0x93) == 0) {
            kf_trail_length(U8(p, 0x286) + 4u);
            kf_trail_colours_for(p, U8(p, 0x286));
            I32(p, 0x2a8) = s_reach[U8(p, 0x4c4)][U8(p, 0x92) - 1];
            kf_count_swing();
            U8(p, 0x324) = 0;
            U8(p, 0x4bc) = 0;
            kf_aim_at_point(p);
            kf_aim_ease(p, 4);
            kf_arm_play(p, U8(p, 0x92));
            U8(p, 0x93) = (u8)(U8(p, 0x93) + 1);
            kf_arm_until(p);
        } else if (U8(p, 0x93) == 1) {
            kf_arm_until(p);
        }
    }
    if (U16(p, 0x28a) == PTR(p, 0x2b4)[4]) kf_trail_mode(1);            // 0x208d0ec
    if (U16(p, 0x28a) == PTR(p, 0x2b4)[5]) kf_trail_mode(3);
}

// The arm at rest (0x208cf68): sub 0 the idle, 2 the after-cut, 3 the ready.
static void kf_player_rest_anim(u8* p)
{
    I32(p, 0x2a8) = 0x600;
    kf_trail_mode(3);
    switch (U8(p, 0x92)) {
    case 0:
        if (U8(p, 0x93) == 0) { U8(p, 0x93) = 1; kf_arm_play(p, 0); }
        kf_arm_animate(p);
        break;
    case 1:
        U8(p, 0x2a5) = (u8)kf_arm_animate(p);
        break;
    case 2:
        if (U8(p, 0x93) == 0) { U8(p, 0x93) = 1; kf_arm_play(p, 0xf); }
        U8(p, 0x2a5) = (u8)kf_arm_animate(p);
        break;
    case 3:
        if (U8(p, 0x93) == 0) { U8(p, 0x93) = 1; kf_arm_play(p, 0xb); }
        if (kf_arm_until(p)) {
            U8(p, 0x178) = 1;
            U8(s_fight, 0x23) = 1;                                      // 0x2088540: the enemies come on
        }
        break;
    }
}

// The arm hurt (0x208cc24): sub 0 knocked, 1 flinch, 2 the dog's grab,
// 3 dying.
static void kf_player_hurt_anim(u8* p)
{
    I32(p, 0x2a8) = 0x600;
    kf_trail_mode(3);
    switch (U8(p, 0x92)) {
    case 0:
        U8(p, 0x17b) = 2;
        if (U8(p, 0x93) == 0) {
            U8(p, 0x93) = 1;
            S16(p, 0x290) = 0;
            S16(p, 0x292) = 0;
            kf_aim_ease(p, 8);
            kf_arm_play(p, 0x10);
        }
        kf_arm_until(p);
        break;
    case 1:
        U8(p, 0x17b) = 2;
        if (U8(p, 0x93) == 0) {
            U8(p, 0x93) = 1;
            KnifeSound_Voice(U16(p, 0x37a) >> 14, &I32(p, 0x30));        // 0x2091b70
            kf_arm_play(p, 10);
        }
        kf_arm_until(p);
        break;
    case 2: {
        U8(p, 0x17b) = 4;
        if (U8(p, 0x93) == 0) {
            U8(p, 0x93) = 1;
            KnifeSound_Voice(U16(p, 0x37a) >> 14, &I32(p, 0x30));        // 0x2091b70
            S16(p, 0x4c0) = 0; S16(p, 0x4c2) = 0; U8(p, 0x4be) = 0;     // 0x208c640
            static const u8 needed[4] = { 4, 6, 8, 10 };                // 0x211f8e8
            U8(p, 0x4bd) = (u8)(needed[3 - (KnifeInput_HardwareRandom() & 3)] + (kf_random() & 3));
            kf_arm_play(p, 0xd);
        }
        if (U8(p, 0x93) == 1) {
            U8(p, 0x2a5) = (u8)kf_arm_animate(p);
            if (U16(p, 0x28a) == PTR(p, 0x2b4)[0xc] && kf_bitten(p)) return;
            if (U8(p, 0x2a5) == 0) return;
            U8(p, 0x93) = 2;
            kf_arm_play(p, 0xe);
        }
        U8(p, 0x2a5) = (u8)kf_arm_animate(p);
        if (U16(p, 0x28a) == PTR(p, 0x2b4)[0xc] && kf_bitten(p)) return;
        if (kf_mashed(p, 100)) U8(p, 0x4bd) = (u8)(U8(p, 0x4bd) - 1);
        if (U8(p, 0x2a5) != 0) {
            U8(p, 0x2a5) = 0;
            U8(p, 0x4bd) = (u8)(U8(p, 0x4bd) - 1);
            if (S8(p, 0x4bd) < 1) {
                U8(p, 0x91) = 0; U8(p, 0x92) = 2; U8(p, 0x93) = 0;
                U8(p, 0x17b) = 0;
            }
        }
        break;
    }
    case 3:
        U8(p, 0x179) = 0;                                               // 0x208c820
        U8(p, 0x17b) = 5;
        if (U8(p, 0x93) == 0) {
            U8(p, 0x93) = 1;
            KnifeSound_Voice(3, &I32(p, 0x30));                         // 0x20abdb4
            kf_arm_play(p, 0xc);
        }
        if (U8(p, 0x93) == 1) {
            if (kf_arm_animate(p) == 0) return;
            U8(p, 0x93) = 2;
            s_gameOver = 1;                                             // G+0xf43
        }
        U8(p, 0x17a) = 2;
        break;
    }
}

// State 1: hurt (0x208cee4): the arm's aim back to rest.
static void kf_player_hurting(u8* p)
{
    U8(p, 0x4bc) = 0;
    U8(p, 0x286) = 0;
    kf_trail_length(4);
    kf_trail_colours_for(p, 0);
    if (U8(p, 0x93) == 0) {
        S16(p, 0x28e) = 0;
        S16(p, 0x28c) = 0;
        S16(p, 0x292) = 0;
        S16(p, 0x290) = 0;
        S16(p, 0x29c) = 0;
    }
}

// The player, every update (0x208d64c / 0x208d190).
static void kf_player_update(u8* p)
{
    s_current = p;
    U8(p, 0x179) = 1;                                                   // 0x208c820: Start may pause
    U8(p, 0x17b) = 0;
    if (U8(p, 0x90) != 1) return;
    KnifeInput_Cut(p);                                                  // 0x208ad84
    kf_mash(p);
    kf_player_hurt(p);
    kf_aim_step(p);
    switch (U8(p, 0x91)) {
    case 0: kf_player_ready(p); break;
    case 1: kf_player_hurting(p); break;
    case 2: kf_player_cutting(p); break;
    default: break;
    }
    switch (U8(p, 0x91)) {
    case 1: kf_player_hurt_anim(p); break;
    case 2: kf_player_cut_anim(p); break;
    default: kf_player_rest_anim(p); break;
    }
    KnifeHit_Queue(p + 0x320);
    U8(p, 0x337) = 0;
    kf_trail_update(p);                                                 // 0x208d0fc
    // the arm shakes with the room too once Yawn has shaken it (0x2088480)
    S16(p, 0x4e) = (U8(s_fight, 0xc) == 0) ? 0 : (short)(kf_floor_bob() * 0xc);
    if (kf_over() != 0) {
        U8(p, 0x90) = 3;
        U8(p, 0x91) = 0;
        U8(p, 0x92) = 0;
        U8(p, 0x93) = 0;
    }
}

// ---- the score (0x211fdd4: every value a table T) ------------------------------
static const unsigned int s_T[96] = {
    50, 30, 200, 200, 400, 100, 110, 150, 150, 250, 250, 250, 70, 200, 250, 500,
    3000, 300, 2000, 2000, 4000, 8000, 50000, 100000, 80000, 75000, 70000, 65000, 60000, 55000, 50000, 45000,
    40000, 30000, 10000, 10, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000, 0, 1000,
    52000, 54000, 56000, 58000, 60000, 65000, 70000, 75000, 80000, 100000, 0, 100, 150, 250,
    350, 450, 550, 600, 50000, 51000, 52000, 53000, 54000, 55000, 56000, 57000, 58000, 59000, 60000, 62000,
    64000, 66000, 68000, 70000, 75000, 80000, 85000, 90000, 100000, 700000, 500000, 100000, 30, 130, 330, 1000,
};

// A kill's points (0x208e27c): T[row] x the multiplier the blow carried,
// shown (+0x2c, rounded up to tens) and added.
static void kf_kill_points(int row, float multiplier)
{
    if (row >= 0x60) return;
    const int points = (int)((float)s_T[row] * multiplier);
    I32(s_tally, 0x2c) = ((points + 9) / 10) * 10;                      // 0x2085c9c
    kf_add_points(points);
}

// Which row a kill scores (0x208e158).
void KnifeScore_Kill(u8* slot)
{
    const u8* body = BODY(slot);
    const u8 variant = U8(body, 10);
    int row = -1;
    switch (U8(body, 9)) {
    case 0: case 5: case 7:
        if (variant == 7) row = 0x13;
        else if (variant < 7) row = variant + 5;
        break;
    case 1:
        if (variant == 7) row = 0x14;
        else if (variant == 2) row = 0x12;
        else row = 0x11;
        break;
    case 2:
        switch (variant) {
        case 1: row = 0xe; break;
        case 2: row = 0xf; break;
        case 5: row = 0x10; break;
        default: row = 0xd; break;
        }
        break;
    case 3: row = 0xc; break;
    case 4: row = 0x16; break;
    case 6: row = 0x15; break;
    default: return;
    }
    kf_kill_points(row, *(float*)(PTR(slot, 0x50) + 0x14));
}

// The end of a fight (0x2087e74): 4 quit, 1 the player dead, 2 every enemy
// needed killed and none left, 3 an entry's own end, 0 still fighting.
static int kf_end_code(void)
{
    if (U8(s_fight, 0xe) != 0) return 4;
    u8* p = fight_player();
    if (U8(p, 0x17a) != 0) return 1;
    u8* m = kf_manager();
    if (U16(PTR(m, 0xd4), 6) <= U8(m, 0xe8) && U8(m, 0xe9) == 0) return 2;
    return ((U8(m, 0xea) & 1) != 0) ? 3 : 0;
}

// ---- the run's results (0x208ec54) and its final score ------------------------
static unsigned int kf_time_bonus(unsigned int frames)                  // 0x208e068
{
    static const unsigned int at[12] = { 9000, 9450, 9900, 10350, 10800, 11250, 11700, 12150, 12600, 13500, 14400, 18000 };
    unsigned int u = 0;
    while (u < 12 && at[u] <= frames) u++;
    return s_T[u + 0x17];
}

static unsigned int kf_combo_bonus(void)                                // 0x208e01c
{
    static const unsigned int at[10] = { 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 };
    unsigned int u = 0;
    while (u < 10 && at[u] <= U16(s_tally, 0x16)) u++;
    return U16(s_tally, 0x16) * s_T[u + 0x23];
}

static unsigned int kf_accuracy(void)
{
    if (S16(s_tally, 0x10) == 0) return 0;
    return (u8)(100 - U16(s_tally, 0x14) * 100 / S16(s_tally, 0x10));
}

static unsigned int kf_accuracy_bonus(void)                             // 0x208df64
{
    static const unsigned int at[11] = { 41, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100 };
    if (S16(s_tally, 0x10) == 0) return 0;
    const unsigned int a = kf_accuracy();
    if (a < at[0]) return a * s_T[0xb8 / 4];
    if (a < at[1]) return s_T[0xbc / 4] * (a - (at[0] - 1));
    unsigned int u = 2;
    while (u < 0xb && at[u] <= a) u++;
    return s_T[u + 0x2e];
}

static unsigned int kf_damage_bonus(void)                               // 0x208dec4
{
    static const unsigned int at[28] = {
        350, 300, 250, 200, 225, 150, 125, 100, 95, 90, 85, 80, 75, 70,
        65, 60, 55, 50, 45, 40, 35, 30, 25, 20, 15, 10, 5, 0,
    };
    const unsigned int d = U32(s_tally, 0xc);
    const signed char share = (signed char)(((int)(500 - d) * 100) / 500);
    for (unsigned int u = 0; u < 8; u++) {
        if (at[u] < d) return (unsigned int)(share * (int)s_T[u + 0x3a]);
    }
    unsigned int u = 8;
    while (u < 0x1c && d <= at[u]) u++;
    return s_T[u + 0x3a];
}

static int kf_rank(unsigned int total)                                  // 0x208e11c
{
    if (total < s_T[0x164 / 4]) return 0;               // C
    if (total < s_T[0x160 / 4]) return 1;               // B
    return (total < s_T[0x15c / 4]) ? 2 : 3;            // A, S
}

int KnifeFight_RankOf(unsigned int total) { return kf_rank(total); }

void KnifeFight_Results(KnifeResults* r)
{
    r->frames = U32(s_fight, 0x24);
    r->maxCombo = U16(s_tally, 0x16);
    r->accuracy = kf_accuracy();
    r->damage = U32(s_tally, 0xc);
    r->score = U32(s_tally, 0x1c);
    r->timeBonus = kf_time_bonus(r->frames);
    r->comboBonus = kf_combo_bonus();
    r->accuracyBonus = kf_accuracy_bonus();
    r->damageBonus = kf_damage_bonus();
    unsigned int total = r->score + r->timeBonus + r->comboBonus + r->accuracyBonus + r->damageBonus;
    if (total > 9999999u) total = 9999999u;
    r->total = total;
    r->rank = kf_rank(total);
}

void KnifeFight_Hud(KnifeHud* h)
{
    u8* p = fight_player();
    h->frames = U32(s_fight, 0x24);
    h->score = U32(s_tally, 0x1c);
    h->combo = kf_combo_alive() ? U16(s_tally, 0x20) : 0;
    h->bestCombo = U16(s_tally, 0x16);
    h->multiplier = *(float*)(s_tally + 0x28);
    h->health = (p != NULL) ? S16(p, 0x94) : 0;
    h->maxHealth = (p != NULL && U8(p, 0x4c4) != 0) ? 130 : 100;
    if (g_knifeMode == 2) h->maxHealth = Re1DcFullHealth((g_playerEntity.id & 1) ? 96 : 140);
    h->ended = U8(s_fight, 3);
}

// ---- the DS's maths -------------------------------------------------------------
// FX_AtanIdxTable_ (0x212bbf4).
static const short s_atanTable[129] = {
    0, 81, 163, 244, 326, 407, 489, 570, 651, 732, 813, 894, 975, 1056, 1136, 1217,
    1297, 1377, 1457, 1537, 1617, 1696, 1775, 1854, 1933, 2012, 2090, 2168, 2246, 2324, 2401, 2478,
    2555, 2632, 2708, 2784, 2860, 2935, 3010, 3085, 3159, 3233, 3307, 3380, 3453, 3526, 3599, 3670,
    3742, 3813, 3884, 3955, 4025, 4095, 4164, 4233, 4302, 4370, 4438, 4505, 4572, 4639, 4705, 4771,
    4836, 4901, 4966, 5030, 5094, 5157, 5220, 5282, 5344, 5406, 5467, 5528, 5589, 5649, 5708, 5768,
    5826, 5885, 5943, 6000, 6058, 6114, 6171, 6227, 6282, 6337, 6392, 6446, 6500, 6554, 6607, 6660,
    6712, 6764, 6815, 6867, 6917, 6968, 7018, 7068, 7117, 7166, 7214, 7262, 7310, 7358, 7405, 7451,
    7498, 7544, 7589, 7635, 7679, 7724, 7768, 7812, 7856, 7899, 7942, 7984, 8026, 8068, 8110, 8151,
    8192,
};

// FX_Div (0x20fec4c): a / b in 20.12 fixed point, the divider's 64-bit
// quotient rounded.
static int kf_fx_div(int a, int b)
{
    const long long q = ((long long)a << 32) / b;
    return (int)((q + (1LL << 19)) >> 20);
}

// FX_Atan2Idx (0x20fef58): the angle of (x, y), 0x10000 a turn.
unsigned short KnifeMath_Atan2Idx(int y, int x)
{
    int a, b, c;
    bool positive;
    if (y > 0) {
        if (x > 0) {
            if (x > y)      { a = y; b = x; c = 0;      positive = true; }
            else if (x < y) { a = x; b = y; c = 0x4000; positive = false; }
            else return 0x2000;
        } else if (x < 0) {
            x = -x;
            if (x < y)      { a = x; b = y; c = 0x4000; positive = true; }
            else if (x > y) { a = y; b = x; c = 0x8000; positive = false; }
            else return 0x6000;
        } else {
            return 0x4000;
        }
    } else if (y < 0) {
        y = -y;
        if (x < 0) {
            x = -x;
            if (x > y)      { a = y; b = x; c = -0x8000; positive = true; }
            else if (x < y) { a = x; b = y; c = -0x4000; positive = false; }
            else return (unsigned short)-0x6000;
        } else if (x > 0) {
            if (x < y)      { a = x; b = y; c = -0x4000; positive = true; }
            else if (x > y) { a = y; b = x; c = 0;       positive = false; }
            else return (unsigned short)-0x2000;
        } else {
            return (unsigned short)-0x4000;
        }
    } else {
        return (unsigned short)((x >= 0) ? 0 : 0x8000);
    }
    if (b == 0) return 0;
    const int t = s_atanTable[kf_fx_div(a, b) >> 5];
    return (unsigned short)(positive ? c + t : c - t);
}

// The DS's sine and cosine (FX_SinCosTable_), 4096 = 1.
int KnifeMath_Sin(int a) { return (int)lrintf(sinf((float)(a & 0xfff) * (6.2831853f / 4096.0f)) * 4096.0f); }
int KnifeMath_Cos(int a) { return KnifeMath_Sin(a + 0x400); }

// The square root, rounded down (0x2000072).
unsigned int KnifeMath_Sqrt(unsigned int v)
{
    unsigned int r = 0;
    unsigned int bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit != 0) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

// ---- objects in the list that are not enemies (0x207c868 / 0x207c828) --------
// A free slot of the list and a body with no model, its kind for the caller
// to set (8 and over: the list only runs its routine).
static u8* kf_object_new(void)
{
    u8* m = kf_manager();
    for (int i = 0; i < 0x10; i++) {
        u8* slot = m + 0x130 + i * KF_SLOT_SIZE;
        if (BODY(slot) != NULL) continue;
        BODY(slot) = kf_body_new(0xff, 0);
        if (BODY(slot) == NULL) return NULL;
        u8* body = BODY(slot);
        U8(body, 0x90) = 0;
        U8(body, 0x91) = 0;
        U8(body, 0x92) = 0;
        U8(body, 0x93) = 0;
        U8(slot, 4) = (u8)i;
        S16(body, 0x50) = 0x7fff;
        return slot;
    }
    return NULL;
}

static void kf_object_free(u8* slot)
{
    if (BODY(slot) != NULL) kf_body_free(BODY(slot));
    memset(slot, 0, KF_SLOT_SIZE);
}

// ---- a zombie's bite (kind 10: 0x207cc80, routine 0x207b93c) ------------------
// Sent from the grab toward the player as a blow of its own: a quarter of
// the time (or with the player down or hurt) one bite, 500 across; else
// the hold, 2000 across, biting twice more three updates apart. The
// counter the DS draws that quarter from (0x20b736c, its stream's) is the
// hardware's random number here.
static void kf_bite_sphere(u8* slot, int radius)                        // 0x207b5a0
{
    u8* s = PTR(slot, 0xc0);
    I32(s, 0xc) = radius;
    I32(s, 0) = I32(BODY(slot), 0x30);
    I32(s, 4) = I32(BODY(slot), 0x34);
    I32(s, 8) = I32(BODY(slot), 0x38);
}

static void kf_bite_start(u8* slot)                                     // 0x207b784
{
    u8* body = BODY(slot);
    U8(body, 8) = 1;
    U8(body, 0xb) = 1;
    U8(body, 0x98) = 0;
    PTR(slot, 0x40) = slot;
    U8(slot, 0x44) = 0;
    U8(slot, 0x45) = 2;
    U8(slot, 0x46) = 1;
    U8(slot, 0x47) = U8(body, 9);
    PTR(slot, 0x48) = slot + 0x8c;
    PTR(slot, 0x4c) = slot + 0x98;
    PTR(slot, 0x50) = slot + 0xa0;
    S16(slot, 0x58) = 1;
    S16(slot, 0x70) = 0;
    U8(slot, 0x54) = kf_hit_serial();
    U8(slot, 0x55) = 0;
    S16(slot, 0x5a) = 1;
    S16(slot, 0x72) = 0;
    S16(slot, 0xb8) = 1;
    S16(slot, 0xba) = 0;
    I32(slot, 0x90) = 0x3f800000;           // 1.0
    I32(slot, 0x8c) = I32(slot, 0x90);
    S16(slot, 0x98) = 0;
    U8(slot, 0x9c) = 0;
    U8(slot, 0x9e) = 0xd;
    U8(slot, 0x9f) = 0;
    U16(slot, 0x9a) = U8(body, 10);
    for (int i = 0; i < 5; i++) {
        PTR(slot, 0x5c + i * 4) = slot + 0xbc + i * 8;
        U8(slot, 0xbc + i * 8) = 7;
        PTR(slot, 0xc0 + i * 8) = slot + 0x114 + i * 0x10;
    }
    for (int i = 0; i < 6; i++) {
        PTR(slot, 0x74 + i * 4) = slot + 0xe4 + i * 8;
        U8(slot, 0xe4 + i * 8) = 7;
        PTR(slot, 0xe8 + i * 8) = slot + 0x164 + i * 0x10;
    }
    U8(body, 0x90) = 1;
}

static void kf_bite_blood(void)                                         // 0x207b53c
{
    const int at[3] = { 0x500, ((int)kf_random() - 0x10) * 0x20 - 0x900, ((int)kf_random() - 0x10) * 0x20 };
    KnifeEffect_Blood(0, at);                                           // the DS: 0x10, orange; red here, as all but the Hunter
}

static void kf_bite_update(u8* slot)                                    // 0x207b5c8
{
    u8* body = BODY(slot);
    switch (U8(body, 0x91)) {
    case 0:
        KnifeEnemy_Push(slot, U16(body, 0x44), 0x80);
        if (I32(body, 0x30) < 0x801) U8(body, 0x91) = (u8)(U8(body, 0x91) + 1);
        break;
    case 1:
        KnifeEnemy_Push(slot, U16(body, 0x44), 0x80);
        if ((U8(slot, 0x44) & 1) == 0 && (U8(slot, 0x44) & 4) == 0 && I32(body, 0x30) > 0) {
            const u8 r = (u8)KnifeInput_HardwareRandom();
            const u8 ps = kf_player_state();
            if (ps == 5 || ps == 2 || r < 0x40) {
                kf_bite_sphere(slot, 500);
            } else {
                U8(slot, 0x46) = 0;
                U8(slot, 0x9e) = 10;
                U16(slot, 0x9a) = 4;
                kf_bite_sphere(slot, 2000);
                U8(body, 0x91) = (u8)(U8(body, 0x91) + 1);
                U8(body, 0x92) = 3;
                kf_bite_blood();
            }
            KnifeHit_Queue(slot + 0x40);
        } else {
            U8(body, 0x91) = (u8)(U8(body, 0x91) + 2);
        }
        break;
    case 2:
        kf_bite_sphere(slot, 2000);
        kf_bite_blood();
        KnifeHit_Queue(slot + 0x40);
        U8(body, 0x92) = (u8)(U8(body, 0x92) - 1);
        if (U8(body, 0x92) == 0) {
            U8(body, 0x93) = (u8)(U8(body, 0x93) + 1);
            U8(body, 0x92) = 3;
        }
        if (U8(body, 0x93) > 1) U8(body, 0x91) = (u8)(U8(body, 0x91) + 1);
        break;
    case 3:
        U8(body, 0x90) = 2;
        break;
    }
}

static void kf_bite(u8* slot)                                           // 0x207b93c
{
    s_current = BODY(slot);
    switch (U8(BODY(slot), 0x90)) {
    case 0: kf_bite_start(slot); break;
    case 1: kf_bite_update(slot); break;
    case 2: kf_object_free(slot); break;
    }
}

void KnifeEnemy_Bite(const int* at, short yaw, u8 damage)              // 0x207cc80
{
    u8* slot = kf_object_new();
    if (slot == NULL) return;
    u8* body = BODY(slot);
    U8(body, 9) = 10;
    U8(body, 10) = 0;
    PTR(slot, 0x2c) = (u8*)&kf_bite;
    I32(body, 0x30) = at[0];
    I32(body, 0x34) = at[1];
    I32(body, 0x38) = at[2];
    U16(body, 0x44) = (unsigned short)(yaw & 0xfff);
    U8(body, 10) = damage;
    u8* const saved = s_current;
    s_current = body;
    kf_bite(slot);
    s_current = saved;
}


// ---- the little 3D effects (kinds 8, 0xb..0xe) -------------------------------
// Objects of the list as the bite is. Each plays its model's animation
// (body +0xa2 its frame here) and fades by +0x17 of the slot (of 31);
// KnifeMode.cpp draws them from KFX.BIN. Their FX numbers there:
enum { KF_FX_STRIKE, KF_FX_FEATHER, KF_FX_TEETH, KF_FX_SPLAT, KF_FX_SWORD };
static const u8 s_fxFrames[5] = { 13, 91, 13, 5, 17 };

static bool kf_fx_advance(u8* body, int fx)                             // 0x2090fc4(0, 0x1000, 0)
{
    if (U8(body, 0xa2) + 1 >= s_fxFrames[fx]) return true;
    U8(body, 0xa2)++;
    return false;
}

static void kf_fx_begin(u8* slot, int fx)
{
    u8* body = BODY(slot);
    U8(body, 8) = 1;
    U8(body, 0xb) = 1;
    U8(body, 0x98) = 0;
    U8(body, 0xa2) = 0;
    U8(body, 0xa0) = (u8)fx;
    U8(slot, 0x17) = 0x1f;
    U8(body, 0x90) = 1;
}

static u8* kf_fx_new(int kind, const int* at, void (*routine)(u8*))
{
    u8* slot = kf_object_new();
    if (slot == NULL) return NULL;
    u8* body = BODY(slot);
    U8(body, 9) = (u8)kind;
    PTR(slot, 0x2c) = (u8*)routine;
    if (at != NULL) {
        I32(body, 0x30) = at[0];
        I32(body, 0x34) = at[1];
        I32(body, 0x38) = at[2];
    }
    return slot;
}

static bool kf_fx_fade(u8* slot, int step)
{
    U8(slot, 0x17) = (u8)(U8(slot, 0x17) - step);
    if (U8(slot, 0x17) > 0x1f) U8(slot, 0x17) = 0;
    return U8(slot, 0x17) == 0;
}

static void kf_fx_end(u8* slot)
{
    U8(BODY(slot), 0xb) = 0;
    U8(BODY(slot), 0x90) = 2;
}

// The strike's purple bolt on the lens (kind 8: 0x207afec).
static void kf_strike(u8* slot)
{
    static const short table[8][4] = {                                  // 0x211f174
        { 0, 0, -0x3f0, 0x1800 }, { 0, 0, -0x540, 0x1700 }, { 0, -32, -0x1a0, 0x1700 }, { 0, 0, 0x3f0, 0x1800 },
        { 0, -32, 0x1a0, 0x1700 }, { 0, 0, 0x540, 0x1700 }, { -16, -16, 0x1d0, 0x1900 }, { 16, -16, -0x1d0, 0x1900 },
    };
    u8* body = BODY(slot);
    switch (U8(body, 0x90)) {
    case 0: {                                                           // 0x207aec4
        const short* t = table[U8(body, 10) & 7];
        int at[3];
        KnifeView_Plane(0x7f, 0x5f, 0, at);
        I32(body, 0x30) = at[0];
        I32(body, 0x34) = at[1];
        I32(body, 0x38) = at[2] + t[0];
        S16(body, 0x42) = t[2];
        S16(body, 0x44) = 0;
        S16(body, 0x46) = 0;
        U16(body, 0xae) = (unsigned short)t[3];
        kf_fx_begin(slot, KF_FX_STRIKE);
        break;
    }
    case 1: {                                                           // 0x207ae38
        const bool ended = kf_fx_advance(body, KF_FX_STRIKE);
        if (U8(body, 0x91) == 0) {
            if (U8(body, 0xa2) < 0xc) return;
            U8(body, 0x91) = 1;
        }
        kf_fx_fade(slot, 10);
        if (ended) kf_fx_end(slot);
        break;
    }
    case 2: kf_object_free(slot); break;
    }
}

// A crow's three feathers (kind 0xb: 0x207bab4, 0x207cbb8).
static void kf_feather(u8* slot)
{
    u8* body = BODY(slot);
    switch (U8(body, 0x90)) {
    case 0: kf_fx_begin(slot, KF_FX_FEATHER); break;
    case 1:                                                             // 0x207b998
        kf_fx_advance(body, KF_FX_FEATHER);
        if (U8(body, 0x91) == 0) {
            if (U8(body, 0xa2) < 0x18) return;
            U8(body, 0x91) = 1;
        }
        if (kf_fx_fade(slot, 3)) kf_fx_end(slot);
        break;
    case 2: kf_object_free(slot); break;
    }
}

static void kf_feathers_new(u8* crow)                                   // 0x207cbb8
{
    if (kf_all_die() != 0 || kf_crows() >= 6) return;
    for (int i = 0; i < 3; i++) {
        u8* slot = kf_fx_new(0xb, &I32(BODY(crow), 0x30), kf_feather);
        if (slot == NULL) return;
        U16(BODY(slot), 0x44) = (unsigned short)((i * 0x2aa + 0x800) & 0xfff);
        kf_feather(slot);
    }
}

// The teeth (kind 0xc: 0x207bccc), on the lens where the blow is.
static void kf_teeth(u8* slot)
{
    u8* body = BODY(slot);
    switch (U8(body, 0x90)) {
    case 0: {                                                           // 0x207bb9c
        int sx, sy, at[3];
        KnifeView_Project(&I32(body, 0x30), &sx, &sy);
        KnifeView_Plane(sx, sy, 0, at);
        I32(body, 0x30) = 0;
        I32(body, 0x34) = at[1];
        I32(body, 0x38) = at[2];
        S16(body, 0x42) = 0;
        S16(body, 0x44) = 0x800;
        S16(body, 0x46) = 0;
        U16(body, 0xae) = 0x1400;
        kf_fx_begin(slot, KF_FX_TEETH);
        break;
    }
    case 1: {                                                           // 0x207bb10
        const bool ended = kf_fx_advance(body, KF_FX_TEETH);
        if (U8(body, 0x91) == 0) {
            if (U8(body, 0xa2) < 4) return;
            U8(body, 0x91) = 1;
        }
        kf_fx_fade(slot, 2);
        if (ended) kf_fx_end(slot);
        break;
    }
    case 2: kf_object_free(slot); break;
    }
}

// Blood on the lens (kind 0xd: 0x207bffc), red or by Blood Color green
// (0x212d438), its turn by the blow's direction (0x211f274).
static void kf_splat(u8* slot)
{
    static const struct { unsigned short scale; short y, z; u8 flags, hold; } table[3] = {  // 0x211f280
        { 0x1000, 0x30, 0x40, 0, 0 }, { 0x1e00, 0x30, 0x40, 0x11, 8 }, { 0x1600, 0x40, 0x80, 0x10, 8 },
    };
    static const u8 turns[8] = { 0, 0x80, 0xa0, 0xc0, 0xe0, 0, 0x20, 0x48 };
    u8* body = BODY(slot);
    switch (U8(body, 0x90)) {
    case 0: {                                                           // 0x207be00
        const int v = U8(body, 10) & 3;
        int at[3];
        S16(body, 0xa8) = 0;
        KnifeView_Plane(0x7f, 0x5f, 0, at);
        I32(body, 0x30) = at[0];
        I32(body, 0x34) = at[1] + table[v].y - (table[v].y >> 4) * kf_random();
        I32(body, 0x38) = at[2] + table[v].z - (table[v].z >> 4) * kf_random();
        if ((table[v].flags & 1) == 0) S16(body, 0x42) = (short)(kf_random() << 7);
        else S16(body, 0x42) = (short)(turns[S16(body, 0x42) & 7] << 4);
        S16(body, 0x44) = 0x800;
        S16(body, 0x46) = 0;
        U16(body, 0xae) = table[v].scale;
        S16(body, 0xa6) = table[v].flags & 0x10;
        S16(body, 0x94) = table[v].hold;
        kf_fx_begin(slot, KF_FX_SPLAT);
        U16(body, 0xac) = g_optBloodGreen ? 0x0300 : 0x0018;
        break;
    }
    case 1:                                                             // 0x207bd28
        if (U8(body, 0x91) == 0) {
            if (S16(body, 0xa6) == 0 || U16(body, 0xa8)++ > 0) {
                if (kf_fx_advance(body, KF_FX_SPLAT)) U8(body, 0x91) = 1;
            }
        } else {
            if (U8(body, 0x91) == 1) {
                if (S16(body, 0x94) != 0) { S16(body, 0x94)--; return; }
                U8(body, 0x91) = 2;
            }
            if (kf_fx_fade(slot, 6)) kf_fx_end(slot);
        }
        break;
    case 2: kf_object_free(slot); break;
    }
}

static void kf_splat_new(int variant, int turn)                         // 0x207cac8
{
    u8* slot = kf_fx_new(0xd, NULL, kf_splat);
    if (slot == NULL) return;
    U8(BODY(slot), 10) = (u8)variant;
    S16(BODY(slot), 0x42) = (short)turn;
    kf_splat(slot);
}

// The sword's flash where a blow glances off (kind 0xe: 0x207c1c0).
static void kf_sword(u8* slot)
{
    static const unsigned short pitch[8] = { 0, 0x580, 0x840, 0xa40, 0xbc0, 0xd80, 0xfe0, 0x240 };   // 0x211f298
    u8* body = BODY(slot);
    switch (U8(body, 0x90)) {
    case 0:                                                             // 0x207c0e8
        S16(body, 0x42) = (short)pitch[U8(body, 10) & 7];
        S16(body, 0x44) = 0x800;
        S16(body, 0x46) = 0;
        kf_fx_begin(slot, KF_FX_SWORD);
        break;
    case 1:                                                             // 0x207c058
        kf_fx_advance(body, KF_FX_SWORD);
        if (U8(body, 0x91) == 0) {
            if (U8(body, 0xa2) < 10) return;
            U8(body, 0x91) = 1;
        }
        if (kf_fx_fade(slot, 8)) kf_fx_end(slot);
        break;
    case 2: kf_object_free(slot); break;
    }
}

// What the screen shows of them, for KnifeMode.cpp.
int KnifeFight_Effects(KnifeEffectShown* out, int max)
{
    int n = 0;
    u8* m = kf_manager();
    for (int i = 0; i < 0x10 && n < max; i++) {
        u8* slot = m + 0x130 + i * KF_SLOT_SIZE;
        u8* body = BODY(slot);
        if (body == NULL) continue;
        const int kind = U8(body, 9);
        if (kind != 8 && (kind < 0xb || kind > 0xe)) continue;
        if (U8(body, 0x90) != 1) continue;
        KnifeEffectShown& e = out[n++];
        e.fx = U8(body, 0xa0);
        e.frame = U8(body, 0xa2);
        e.x = I32(body, 0x30);
        e.y = I32(body, 0x34);
        e.z = I32(body, 0x38);
        e.pitch = S16(body, 0x42);
        e.yaw = S16(body, 0x44);
        e.scale = U16(body, 0xae);
        e.alpha = U8(slot, 0x17);
        e.colour = (kind == 0xd) ? U16(body, 0xac) : (kind == 8) ? 0x0c9f : 0x7fff;   // the strike red
        e.hideNode = (kind == 0xe && U8(body, 10) == 0) ? 3 : -1;       // 0x2090a10: mask 0x7f7, else 0x7ff
    }
    return n;
}

// The screen's flash (kind 9: 0x207b4ec, 0x211f1b4): held `hold` updates, a
// duller colour for a moment if `dim`, then running to its end colour over
// `run` updates. A flash takes over only from one of no higher rank (+0xf).
static const struct { u8 run, hold, dim, rank; unsigned int from, to; } s_flashes[11] = {
    { 5, 0, 1, 0, 0x50ff0000u, 0x00800000u }, { 4, 0, 1, 0, 0x60ffffffu, 0x00ffffffu },
    { 4, 3, 1, 0, 0x40c00000u, 0x00c00000u }, { 7, 0, 1, 0, 0x60ff0000u, 0x00800000u },
    { 8, 0, 1, 0, 0x70ff0000u, 0x00000000u }, { 3, 0, 1, 0, 0x30c00000u, 0x00c00000u },
    { 4, 0, 1, 0, 0x60606020u, 0x00606020u }, { 4, 0, 1, 0, 0x40c00000u, 0x00c00000u },
    { 90, 0, 1, 0, 0xff000000u, 0xff000000u },
    { 10, 0, 0, 0, 0xff000000u, 0x00000000u }, { 12, 0, 0, 0, 0xff000000u, 0x00000000u },
};
static int s_flash = -1, s_flashAt = 0;

static void kf_flash_new(int n)                                         // 0x207cd2c
{
    s_flash = n;
    s_flashAt = 0;
}

bool KnifeFight_Flash(float* rgba)
{
    if (s_flash < 0) return false;
    const unsigned int total = s_flashes[s_flash].hold + s_flashes[s_flash].run;
    const int t = s_flashAt - s_flashes[s_flash].hold;
    const float f = (t <= 0) ? 0.0f : (float)t / (float)s_flashes[s_flash].run;
    unsigned int a = s_flashes[s_flash].from;
    const unsigned int b = s_flashes[s_flash].to;
    if (t > 0 && s_flashes[s_flash].dim != 0) a = ((a >> 1) & 0xff000000u) | (a & 0xffffffu);
    for (int k = 0; k < 3; k++) {
        const int sh = 16 - k * 8;
        rgba[k] = ((float)((a >> sh) & 255) * (1.0f - f) + (float)((b >> sh) & 255) * f) / 255.0f;
    }
    rgba[3] = ((float)(a >> 24) * (1.0f - f) + (float)(b >> 24) * f) / 255.0f;
    if (U8(s_fight, 6) != 1 && (unsigned int)++s_flashAt > total) s_flash = -1;
    return true;
}

static void kf_strike_new(const int* at, int variant)                    // 0x207cdcc
{
    u8* slot = kf_fx_new(8, at, kf_strike);
    if (slot == NULL) return;
    U8(BODY(slot), 10) = (u8)variant;
    kf_strike(slot);
}

static void kf_teeth_new(const int* at)                                 // 0x207cb3c
{
    u8* slot = kf_fx_new(0xc, at, kf_teeth);
    if (slot != NULL) kf_teeth(slot);
}

static void kf_sword_new(const int* at, int variant)                    // 0x207ca38
{
    u8* slot = kf_fx_new(0xe, at, kf_sword);
    if (slot == NULL) return;
    U8(BODY(slot), 10) = (u8)variant;
    kf_sword(slot);
}

// ---- the things in Yawn's room ------------------------------------------------
// Six creatures on the floor (kind 0xf, em0a00: 0x207c474) that bolt when he
// shakes the room, and the pool under him (kind 0x10, a shadow only:
// 0x207c738) that spreads as he is hurt.
static void kf_creature_start(u8* slot)                                 // 0x207c398
{
    u8* body = BODY(slot);
    U8(body, 8) = 1;
    U8(body, 0xb) = 1;
    U8(body, 0x98) = 0;
    if (U8(body, 10) == 1 || U8(body, 10) == 2) {
        KnifeModel_SetAnimation(body, 0xc, U8(body, 10));
    } else {
        const u8 r = kf_random();
        KnifeModel_SetAnimation(body, 0xc, 0);
        KnifeModel_SetFrame(body, r & 0xf);
    }
    KnifeModel_Advance(body, 0, 0x1000, 0);
    U8(body, 0x93) = (u8)(kf_random() + 1);
    U8(body, 0x90) = 1;
}

static void kf_creature_update(u8* slot)                                // 0x207c21c
{
    u8* body = BODY(slot);
    switch (U8(body, 0x91)) {
    case 0:
        if (kf_floor_bob() == 0) return;
        U8(body, 0x91)++;
        // fall through
    case 1:
        I32(body, 0x34) = kf_floor_bob() * -0x48;
        if (--U8(body, 0x93) != 0) return;
        U8(body, 0x93) = 0;
        U8(body, 0x91)++;
        // fall through
    case 2:
        if (U8(body, 10) != 0) {
            I32(body, 0x34) = kf_floor_bob() * -0x48;
            KnifeModel_Advance(body, 1, 0x1000, 7);
            if (!kf_anim_ended()) return;
            U16(body, 0x44) = (unsigned short)((U16(body, 0x44) + 0x800) & 0xfff);
            KnifeModel_SetAnimation(body, 0xc, 0);
        }
        U8(body, 0x93) = 0;
        U8(body, 0x91)++;
        // fall through
    case 3: {
        I32(body, 0x34) = kf_floor_bob() * -0x48;
        KnifeModel_Advance(body, 1, 0x1000, 7);
        const u8 n = U8(body, 0x93);
        U8(body, 0x93) = (u8)(n + 1);
        if (n > 0xb3) {
            U8(body, 0xb) = 0;
            U8(body, 0x90) = 2;
        }
        break;
    }
    }
}

static void kf_creature(u8* slot)                                       // 0x207c474
{
    s_current = BODY(slot);
    switch (U8(BODY(slot), 0x90)) {
    case 0: kf_creature_start(slot); break;
    case 1: kf_creature_update(slot); break;
    case 2: kf_object_free(slot); break;
    }
}

// Where the six stand and what they start doing (0x212df08).
static const struct { int x, y, z; short yaw; u8 variant; } s_creatures[6] = {
    { 0x1584, 0,  0x798, 0x170, 1 },
    { 0x1a5e, 0,  0xbd0, 0x940, 0 },
    { 0x20e8, 0,  0xb64, 0x180, 2 },
    { 0x15f0, 0, -0x798, 0x6f0, 0 },
    { 0x1a28, 0, -0xaf8, 0xd10, 2 },
    { 0x1e96, 0, -0x7ce, 0x670, 0 },
};

static void kf_creatures_new(void)                                      // 0x2080918, 0x207c9a0
{
    for (int i = 0; i < 6; i++) {
        u8* slot = kf_object_new();
        if (slot == NULL) return;
        u8* body = BODY(slot);
        U8(body, 9) = 0xf;
        PTR(body, 0) = KnifeModel_New(body, 0xf);
        PTR(slot, 0x2c) = (u8*)&kf_creature;
        I32(body, 0x30) = s_creatures[i].x;
        I32(body, 0x34) = s_creatures[i].y;
        I32(body, 0x38) = s_creatures[i].z;
        S16(body, 0x44) = s_creatures[i].yaw;
        U8(body, 10) = s_creatures[i].variant;
        u8* const saved = s_current;
        s_current = body;
        kf_creature(slot);
        s_current = saved;
    }
}

// How far gone he is, 0..3 (0x20807d8): 0 until four tenths of his HP are
// lost, 2 past that, 3 past 0.85 of it.
static u8 kf_yawn_wounds(u8* slot)
{
    u8* body = BODY(slot);
    if (body == NULL) return 0;
    const int v = U8(body, 10);
    const float full = (float)((v == 1) ? s_yawnStats[0][0] : s_yawnStats[v & 7][0]);
    const float lost = (float)((int)s_yawnStats[v & 7][0] - (int)S16(body, 0x94));
    if (0.25f * full > lost) return 0;
    if (0.4f * full > lost) return 0;
    return (0.85f * full > lost) ? 2 : 3;
}

static bool kf_pool_grow(u8* body, float to)                            // +0x199 a side, until both reach it
{
    I32(body, 0x78) += 0x199;
    I32(body, 0x7c) += 0x199;
    return (float)I32(body, 0x78) >= to && (float)I32(body, 0x7c) >= to;
}

static void kf_pool_update(u8* slot)                                    // 0x207c4d0
{
    u8* body = BODY(slot);
    U8(body, 0x93) = kf_yawn_wounds(kf_manager() + 0x130 + U8(body, 10) * KF_SLOT_SIZE);
    I32(body, 0x34) = kf_floor_bob() * -0x48;
    switch (U8(body, 0x91)) {
    case 0:
        if (U8(body, 0x93) == 0) return;
        U8(body, 0x91)++;
        // fall through
    case 1:
        if (!kf_pool_grow(body, 12288.0f)) return;
        U8(body, 0x91)++;
        // fall through
    case 2:
        if (U8(body, 0x93) <= 1) return;
        U8(body, 0x91)++;
        // fall through
    case 3:
        if (!kf_pool_grow(body, 24576.0f)) return;
        U8(body, 0x91)++;
        // fall through
    case 4:
        if (U8(body, 0x93) <= 2) return;
        U8(body, 0x91)++;
        // fall through
    case 5:
        if (!kf_pool_grow(body, 36864.0f)) return;
        U8(body, 0x91)++;
        break;
    }
}

static void kf_pool(u8* slot)                                           // 0x207c738
{
    u8* body = BODY(slot);
    s_current = body;
    switch (U8(body, 0x90)) {
    case 0:                                                             // 0x207c6c0
        U8(body, 8) = 1;
        U8(body, 0xb) = 1;
        kf_shadow(body, 0.1f, 0.1f);
        U8(body, 0x54 + 0x2f) = 0x1c;
        U16(body, 0x54 + 0x2c) = 5 | 0 << 5 | 9 << 10;
        U8(body, 0x84) = 1;
        U8(body, 0x90) = 1;
        break;
    case 1: kf_pool_update(slot); break;
    case 2: kf_object_free(slot); break;
    }
}

static void kf_pool_new(u8* yawn)                                       // 0x207c910
{
    u8* slot = kf_object_new();
    if (slot == NULL) return;
    u8* body = BODY(slot);
    U8(body, 9) = 0x10;
    PTR(slot, 0x2c) = (u8*)&kf_pool;
    I32(body, 0x30) = 0x1a00;                                           // 0x212de04
    I32(body, 0x34) = 0;
    I32(body, 0x38) = 0;
    U8(body, 10) = U8(yawn, 4);
    u8* const saved = s_current;
    s_current = body;
    kf_pool(slot);
    s_current = saved;
}

static void kf_yawn_room(u8* slot)                                      // the end of 0x2081e7c
{
    if (U8(BODY(slot), 10) < 2) kf_creatures_new();
    kf_pool_new(slot);
}

// The shadows the list's bodies show (0x20758d4), for KnifeMode.cpp to draw.
int KnifeFight_Shadows(KnifeShadow* out, int max)
{
    int n = 0;
    u8* m = kf_manager();
    for (int i = 0; i < 0x10 && n < max; i++) {
        u8* body = BODY(m + 0x130 + i * KF_SLOT_SIZE);
        if (body == NULL || U8(body, 0x82) == 0) continue;
        KnifeShadow& s = out[n++];
        s.x = I32(body, 0x30);
        s.y = (U8(body, 0x84) != 0) ? I32(body, 0x34) : 0;
        s.z = I32(body, 0x38);
        s.width = I32(body, 0x78);
        s.depth = I32(body, 0x7c);
        s.colour = U16(body, 0x80);
        s.alpha = U8(body, 0x83);
    }
    return n;
}

// The sound ids a stage can play (KnifeMode.cpp loads them): the knife's
// (the arm's rows), the blows' (0x2086820) and, by the kinds in the stage,
// those of their animation lists, their voices (slot +6) and their own.
static void kf_sound_list(unsigned char* used, const u8 (*sounds)[8], int n)
{
    for (int i = 0; i < n; i++) {
        if (sounds[i][4] != 0xff) used[sounds[i][6]] = 1;
        if (sounds[i][5] != 0xff) used[sounds[i][7]] = 1;
    }
}

void KnifeFight_SoundIds(unsigned int kinds, unsigned char* used)
{
    memset(used, 0, 0x51);
    for (int r = 0; r < 17; r++) {
        for (int i = 0; i < 2; i++) {
            if (s_attackRows[r][8 + i * 2] != 0 && s_attackRows[r][9 + i * 2] < 0x51) used[s_attackRows[r][9 + i * 2]] = 1;
        }
    }
    static const u8 blows[] = { 1, 2, 3, 7, 9, 0x1a, 0x28, 0x35, 0x47, 0x4d, 0x50 };
    for (unsigned int i = 0; i < sizeof(blows); i++) used[blows[i]] = 1;
    if (kinds & ((1u << 0) | (1u << 5) | (1u << 6) | (1u << 7))) kf_sound_list(used, s_zombieSounds, 20);
    if (kinds & ((1u << 0) | (1u << 6) | (1u << 7))) used[5] = 1;
    if (kinds & (1u << 5)) used[10] = 1;
    if (kinds & (1u << 1)) { kf_sound_list(used, s_hunterSounds, 30); used[0x16] = 1; }
    if (kinds & (1u << 2)) { kf_sound_list(used, s_dogSounds, 26); used[0x25] = 1; used[0x4b] = 1; }
    if (kinds & (1u << 3)) { kf_sound_list(used, s_crowSounds, 21); used[0x35] = 1; used[0x34] = 1; used[0x45] = 1; }
    if (kinds & (1u << 4)) { kf_sound_list(used, s_yawnSounds, 35); used[0x37] = 1; }
}

// ---- not ported yet -------------------------------------------------------------
void  KnifeSound_Death(int, bool) {}
int   KnifeEnemy_WallAhead(u8*, short, int*) { return 0; }
// A critical blow's damage (0x2084184): 250 x the player's attack.
short KnifePlayer_CriticalDamage(void) { return (short)(int)(250.0f * *(float*)PTR(fight_player(), 0x328)); }
// A critical blow: the player's cry (0x2088310).
void  KnifeEffect_Critical(void) { KnifeSound_Critical(&I32(fight_player(), 0x30)); }
// 0x213ad48: [6] is 1 in Master of Knifing (its own health values).
// Not in a REBIRTH MODE door fight (knife mode 2), which plays on the game's
// own health.
int   KnifeFight_SystemByte(int n) { return (n == 6) ? (g_knifeMode == 1 ? 1 : 0) : 0; }

// ---- a fight -----------------------------------------------------------------------
// The record's 0x57 commands give the enemy list its tables: the header
// (57 00), the positions (57 01..04), the spawn points (57 20 / 57 41) and
// the enemy entries (57 81).
void KnifeFight_Start(u8* record, int size, int character, bool newRun)
{
    // the run's clock and tallies go on from stage to stage
    const unsigned int clock = newRun ? 0 : U32(s_fight, 0x24);
    if (newRun) memset(s_tally, 0, sizeof(s_tally));
    memset(s_fight, 0, sizeof(s_fight));
    kf_quake(0);                                    // as each fight ends (0x2088dfc)
    U32(s_fight, 0x24) = clock;
    memset(s_playerObject, 0, sizeof(s_playerObject));
    memset(s_bodyUsed, 0, sizeof(s_bodyUsed));
    s_randomAt = 0;
    s_gameOver = 0;
    s_comboTimer = 0;
    kf_hit_queue_clear();
    u8* p = (u8*)s_playerObject;
    PTR(s_fight, 0x64) = p;
    S16(s_fight, 0x4c) = (short)character;
    // Master of Knifing (0x2087e28) is fight 23; a REBIRTH MODE door fight
    // (knife mode 2) is its own, with the Master flag clear.
    const bool rebirth = (g_knifeMode == 2);
    U8(s_fight, 1) = rebirth ? 0 : 1;
    U8(s_fight, 0x2a) = rebirth ? (u8)Rebirth_Fight() : 0x17;
    PTR(p, 0) = KnifeModel_New(p, 8);               // the arm
    kf_player_start(p, character);
    // A Rebirth fight opens from black (0x2089b2c: flash 9, Master's own
    // start is its banner's)
    if (rebirth) kf_flash_new(9);
    u8* m = kf_manager();
    int at = 0;
    while (at + 1 < size && !(record[at] == 0x57 && record[at + 1] == 0x00)) at++;
    for (; at + 16 <= size && record[at] == 0x57; at += 16) {
        const u8 type = record[at + 1];
        if (type == 0x00) {
            PTR(m, 0xd4) = record + at;
        } else if (type >= 0x01 && type <= 0x04) {
            if (PTR(m, 0xd8) == NULL) PTR(m, 0xd8) = record + at;
        } else if (type == 0x20 || type == 0x41) {
            if (PTR(m, 0xdc) == NULL) PTR(m, 0xdc) = record + at;
            U8(m, 0xe6) = (u8)(U8(m, 0xe6) + 1);
        } else if (type == 0x81) {
            if (PTR(m, 0xe0) == NULL) PTR(m, 0xe0) = record + at;
            U8(m, 0xe7) = (u8)(U8(m, 0xe7) + 1);
        }
    }
    U8(m, 4) = 0;
}

// One update of the fight: the player, the enemies (both queue their
// hitters), then the blows dealt out.
// ---- Start: the pause (0x2089df0 / 0x2089fbc) -----------------------------------
// The fight's bytes: +6 shown, +7 its step (0 opening, 1 choosing, 2 the
// choice blinking, 3 closing), +8 the step begun, +0xd the cursor (0 RETURN
// TO GAME, 1 QUIT GAME), +0xe quit, +0xf paused, +0x3c a count. The fight
// stands still while it shows. The DS's sounds for it (0x20906bc,
// 0x2090700 / 0x2090744 / 0x2090780) and its music turned down (0x2090810,
// 0x20909bc / 0x2090994, 0x20907e8) are not here yet.
static unsigned int s_pauseLit = 0;             // 0x2089e94's colour for the cursor's line

// Start alone, pressed now, with the fight under way (0x2089df0).
static bool kf_pause_asked(unsigned int keys)
{
    return false;       // the game's own pause screen serves here (PauseMenu.cpp)
    if (S8(s_fight, 0x62) != 0 || U8(s_fight, 1) == 0 || U8(s_fight, 0x23) == 0) return false;
    if (U8(s_fight, 3) != 0 || S8(s_fight, 0x10) != 0 || S8(s_fight, 0xe) != 0) return false;
    if (U8(fight_player(), 0x179) == 0) return false;
    return (keys & ~8u) == 0 && (keys & 8) != 0;
}

// A chosen (1) or cancelled (2), from the menu's buttons (0x208e2f0).
static int kf_pause_button(unsigned int keys)
{
    if ((keys & 2) == 0) return (keys & 1) != 0 ? 1 : 0;
    return (keys & 1) == 0 ? 2 : 0;
}

static void kf_pause(unsigned int keys)                                 // 0x2089fbc
{
    static const unsigned int colours[2] = { 0, 3 };                    // 0x212e3b0
    unsigned int blink = 0;
    switch (U8(s_fight, 7)) {
    case 0:
        if (U8(s_fight, 8) == 0) {
            U8(s_fight, 0xf) = 1;
            KnifeSound_Menu(4);                                         // 0x20906bc(0)
            KnifeMusic_Hold(true);                                      // 0x2090810(8), 0x20909bc(8)
            U8(s_fight, 0x23) = 0;                                      // 0x2088540
            I32(s_fight, 0x3c) = 5;
            U8(s_fight, 0xd) = 0;
            U8(s_fight, 8) = (u8)(U8(s_fight, 8) + 1);
        } else {
            I32(s_fight, 0x3c) -= 1;
            if (I32(s_fight, 0x3c) < 1) {
                U8(s_fight, 7) = 1;
                U8(s_fight, 8) = 0;
            }
        }
        break;
    case 1: {
        const int b = kf_pause_button(keys);
        if (b == 1) {
            KnifeSound_Menu(3);                                         // 0x2090700
            U8(s_fight, 7) = 2;
            if (U8(s_fight, 0xd) == 1) U8(s_fight, 0xe) = 1;            // 0x20884a0
        } else if (b == 2) {
            KnifeSound_Menu(2);                                         // 0x2090744
            U8(s_fight, 7) = 2;
            U8(s_fight, 0xd) = 0;
        } else if ((keys & 0xc0) != 0) {
            KnifeSound_Menu(1);                                         // 0x2090780
            U8(s_fight, 0xd) = (u8)((U8(s_fight, 0xd) + 1) & 1);
        }
        break;
    }
    case 2:
        if (U8(s_fight, 8) == 0) {
            I32(s_fight, 0x3c) = 0x13;
            U8(s_fight, 8) = 1;
        } else {
            I32(s_fight, 0x3c) -= 1;
            if (I32(s_fight, 0x3c) < 1) {
                U8(s_fight, 7) = 3;
                U8(s_fight, 8) = 0;
            }
        }
        blink = (unsigned int)(I32(s_fight, 0x3c) / 3) & 1;
        break;
    default:
        if (U8(s_fight, 8) == 0) {
            KnifeSound_Menu(5);                                         // 0x20906bc(1)
            KnifeMusic_Hold(false);                                     // 0x2090994(8), 0x20907e8(8)
            I32(s_fight, 0x3c) = 6;
            U8(s_fight, 8) = (u8)(U8(s_fight, 8) + 1);
        } else {
            I32(s_fight, 0x3c) -= 1;
            if (I32(s_fight, 0x3c) < 1) {
                U8(s_fight, 6) = 0;
                U8(s_fight, 7) = 0;
                U8(s_fight, 8) = 0;
                U8(s_fight, 0x23) = 1;                                  // 0x2088540
                U8(s_fight, 0xf) = 0;
            }
        }
        break;
    }
    s_pauseLit = colours[blink];
}

bool KnifeFight_Pause(int* cursor, bool* lit)
{
    return false;       // the game's own pause screen serves here (PauseMenu.cpp)
    *cursor = U8(s_fight, 0xd);
    *lit = s_pauseLit == 0;
    return true;
}

void KnifeFight_Update(void)
{
    u8* p = PTR(s_fight, 0x64);
    if (p == NULL || PTR(kf_manager(), 0xd4) == NULL) return;
    // Start's pause, or the fight (0x208a2bc's state 1)
    const unsigned int keys = KnifeInput_MenuPresses();
    if (U8(s_fight, 6) == 0 && kf_pause_asked(keys)) {
        U8(s_fight, 6) = 1;
        U8(s_fight, 7) = 0;
        U8(s_fight, 8) = 0;
    }
    if (false) {                                // the DS's pause: not used, +6 also says how the fight ended
        kf_pause(keys);
        kf_quake_step();
        return;
    }
    // the fight's own update (0x2089438): the clock while the enemies come
    if (U8(s_fight, 0x23) != 0) U32(s_fight, 0x24) += 1;
    kf_hit_queue_clear();
    kf_player_update(p);
    KnifeFight_EnemiesUpdate();
    kf_hits_update();
    if (s_comboTimer > 0) s_comboTimer--;
    if (U8(s_fight, 3) == 0) {
        U8(s_fight, 3) = (u8)kf_end_code();
        if (U8(s_fight, 3) != 0) {
            U8(s_fight, 5) = 2;
            U8(s_fight, 6) = U8(s_fight, 3);
            U8(s_fight, 7) = 0;
            U8(p, 0x178) = 0;
            S16(p, 0x350) = 0;
            U8(s_fight, 0x23) = 0;
        }
    }
    kf_quake_step();
}

// How the fight stands: 0 going on, 1 the player dead, 2 cleared, 3, 4 quit.
int KnifeFight_End(void) { return U8(s_fight, 3); }

// The player has finished moving after the end (0x208b3c4 == 4 in the DS's
// wait): back at rest, or the dying animation done.
bool KnifeFight_PlayerSettled(void)
{
    u8* p = fight_player();
    return p == NULL || U8(p, 0x91) == 0 || U8(p, 0x17a) == 2;
}

// Leave the fight (0x2088dfc: the fight's +2): everything stops.
void KnifeFight_Leave(void)
{
    U8(s_fight, 2) = 1;
    if (PTR(s_fight, 0x64) != NULL) kf_manager_end(kf_manager());
}

#endif
