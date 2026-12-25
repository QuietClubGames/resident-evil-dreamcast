// ============================================================================
// RebirthEnemy.cpp - REBIRTH MODE's enemies moved as Deadly Silence moves
// them. Port addition, no original address; the addresses in comments are
// the DS ARM9 program's (Research/DS_Rebirth/DS_ZOMBIE.md).
//
// A DS enemy is the PC enemy's code rebuilt: the same state bytes, the same
// animation counter (+0xa1, our animationId) for its logic - but what it
// shows is a DS move of its own list, set beside the counter (0x205597c),
// played one frame an update from its own frame position (0x2075738 /
// 0x2075330), three at a time for the running zombie (0x207544c), and, where
// the code asks, moved by the move's own root motion (0x209109c ->
// 0x2090c30). This file is that player, for the enemy in ENTITY; the moves
// are REBIRTH/RB<kind>.ANM (dreamcast/tools/ds/rebirth_enemies.py), read once
// a room.
//
// Per enemy, in a table beside the enemy list: the DS move (+4 of the DS
// body), its frame position (the DS model's +0x10 [0] >> 12; whole frames
// always) and the frame its root was last posed on.
// ============================================================================
#include "../Globals.h"
#include "FileLoader.h"
#include "../system/AssetPath.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "entities/EntityCommon.h"
#include "../marni/MarniSound.h"
#include <stdint.h>

#ifdef RE1DC_DIRECT_OPENING_TEST

// Kept beside the enemy list, not in it: the Entity has no byte every
// enemy kind leaves alone.
static struct { unsigned char move, pos; signed char root; } s_rbe[30];
static inline int rbe_index(const Entity* e)
{
    const int i = (int)(e - g_EnemiesList);
    return (i >= 0 && i < 30) ? i : 0;
}
#define RBE_MOVE(e) (s_rbe[rbe_index(e)].move)
#define RBE_POS(e)  (s_rbe[rbe_index(e)].pos)
#define RBE_ROOT(e) (s_rbe[rbe_index(e)].root)

// The moves live in the room's data buffer, read after the room's first
// model of the kind (RebirthEnemy_ModelLoaded): the heap has no 164 KB to
// spare (the first try, a malloc, ran the Dreamcast out of memory in the
// dining room), and Rebirth's models of a DS kind come without the PC's
// moves (rebirth_cast.py), so the room holds less than the PC's did.
//
// One set of moves for each enemy kind that has its DS code in the game
// (entities/Rebirth*.inc); a kind whose file is not on the disc stays the
// PC's enemy. The kind is the enemy's id (the DS kind table 0x211d024).
struct RbeKind {
    const char* file;
    unsigned char* anm;
    signed char loaded;                     // this room: 1 read, -1 could not be
    unsigned int emr, edd;
    const unsigned char* over;
    const unsigned char* places;            // 'PLCS': where each move holds the parts (rbe_places), or NULL
};
static RbeKind s_kinds[] = {
    { "rbzombie.anm" },     // 0: ids 0, 1, 0x11, 0x16 (em0000)
    { "rbdog.anm" },        // 1: id 2 (em0200)
    { "rbspider.anm" },     // 2: id 3 (em0300)
    { "rbtiger.anm" },      // 3: id 4 (em0400)
    { "rbcrow.anm" },       // 4: id 5 (em0500)
    { "rbhunter.anm" },     // 5: id 6 (em0600)
    { "rbwasp.anm" },       // 6: id 7 (em0700)
    { "rbplant.anm" },      // 7: id 8 (em0800)
    { "rbchimer.anm" },     // 8: id 9 (em0900)
    { "rbadder.anm" },      // 9: id 0x0a (em0a00)
    { "rbshark.anm" },      // 10: id 0x0b (em0b00)
    { "rbshark2.anm" },     // 11: id 0x19 (em0b01)
    { "rbtyrant.anm" },     // 12: ids 0x0c, 0x10 (em0c00)
    { "rbyawn.anm" },       // 13: id 0x0d (em0d00)
    { "rbyawn2.anm" },      // 14: id 0x12 (em1200)
    { "rbmplant.anm" },     // 15: id 0x0f (em0f00)
};
#define RBE_KINDS ((int)(sizeof(s_kinds) / sizeof(s_kinds[0])))

static int rbe_kind_of(int id)
{
    switch (id) {
    case 0x00: case 0x01: case 0x11: case 0x16: return 0;
    case 0x02: return 1;
    case 0x03: return 2;
    case 0x04: return 3;
    case 0x05: return 4;
    case 0x06: return 5;
    case 0x07: return 6;
    case 0x08: return 7;
    case 0x09: return 8;
    case 0x0a: return 9;
    case 0x0b: return 10;
    case 0x19: return 11;
    case 0x0c: case 0x10: return 12;
    case 0x0d: return 13;
    case 0x12: return 13;       // the second Yawn: the same moves (its kind-table row is 0x0d's)
    case 0x0f: return 15;
    default: return -1;
    }
}

// The kind of the enemy in ENTITY (its moves read), or NULL.
static RbeKind* rbe_kind(void)
{
    int k = rbe_kind_of(ENTITY->id);
    // The DS's enemy set (0x205568c) makes every Neptune whose behaviour has
    // bit 1 its kind 0x19, the small shark, with moves of its own (em0b01);
    // our rooms keep them as 0x0b (rebirth_rooms.py KIND_AS).
    if (k == 10 && (ENTITY->behavior_flags & 2) != 0) k = 11;
    return (k >= 0 && s_kinds[k].loaded > 0) ? &s_kinds[k] : NULL;
}
#define s_anm  (rbe_kind()->anm)
#define s_emr  (rbe_kind()->emr)
#define s_edd  (rbe_kind()->edd)
#define s_over (rbe_kind()->over)

// Has the enemy in ENTITY its DS moves (so its DS code runs)?
bool RebirthEnemy_Ready(void)
{
    extern int g_knifeMode;
    return Rebirth_Active() && g_knifeMode == 0 && rbe_kind() != NULL;
}

// ---- the DS's own enemy sounds ---------------------------------------------
// The DS keeps every enemy's sounds in one archive (SEQ_SE_ENEMY, 210
// sounds); an enemy's code plays a slot of its kind's table (0x2137310), and
// most slots are the PC's sounds again. The ones that are not - Rebirth's
// twelve zombie voice sets, a few floors' steps - are REBIRTH/SEnnn.WAV
// (dreamcast/tools/ds/rebirth_enemy_sounds.py), read when an enemy that
// plays them is set up and dropped with the room.
// Sounds sit in the heap, and the heap is short (about 400 KB spare): one is
// read only while 650 KB is free (a camera change in a busy room asks for
// 256 KB blocks for its textures), else that slot stays the
// PC's sound - ours, not the DS's.
#define RBE_SOUNDS 210
static int s_seBank[RBE_SOUNDS];
static signed char s_seTried[RBE_SOUNDS];
extern volatile uint32_t g_Re1DcHeapFree;
extern void Re1DcSampleHeapAtRoomChange(void);

static void rbe_sounds_free(void)
{
    for (int i = 0; i < RBE_SOUNDS; i++) {
        if (s_seBank[i] != 0) destroySndBank(s_seBank[i]);
        s_seBank[i] = 0;
        s_seTried[i] = 0;
    }
}

// An enemy's set-up: have DS sound `se` ready. False: not on the disc, or no
// room for it.
extern uint32_t Re1DcHeapFreeNow(void);
bool RebirthEnemy_SoundLoadAt(int se, unsigned int minFree)
{
    if (se <= 0 || se >= RBE_SOUNDS) return false;
    if (s_seTried[se] != 0) return s_seBank[se] != 0;
    s_seTried[se] = 1;
    if (Re1DcHeapFreeNow() < minFree) return false;

    char path[64];
    sprintf(path, GAME_DATA_ROOT "rebirth\\se%03d.wav", se);
    s_seBank[se] = loadSndBankFromWav(path);
    return s_seBank[se] != 0;
}

bool RebirthEnemy_SoundLoad(int se)
{
    return RebirthEnemy_SoundLoadAt(se, 650 * 1024);    // room textures need 256 KB blocks at camera changes
}

// DS sound `se` at the enemy in ENTITY, placed as Snd_em places the PC's
// (0x0047fca0). False: not loaded - the caller plays the PC's.
bool RebirthEnemy_Sound(int se)
{
    if (se <= 0 || se >= RBE_SOUNDS || s_seBank[se] == 0) return false;
    Calc3DSndPan((VECTOR*)ENTITY->scaMatrixData.localMatrix.t);
    pan_set(s_seBank[se], (g_snd_pan_right - g_snd_pan_left) * 0x4E);
    SetSndSlot(s_seBank[se], 0);
    return true;
}

// At a room's start: the last room's copies are gone with its buffer.
bool RebirthEnemy_Prepare(void)
{
    rbe_sounds_free();
    for (int k = 0; k < RBE_KINDS; k++) {
        s_kinds[k].loaded = 0;
        s_kinds[k].anm = NULL;
    }
    return false;
}

// LoadEntityEMD's last step: after a model of a kind (Forest, 0x16, is id 0
// by then) its moves are read behind it, once a room.
static void rbe_load_kind(int k);
void RebirthEnemy_ModelLoaded(int id)
{
    rbe_load_kind(rbe_kind_of(id));
    if (id == 0x0b) rbe_load_kind(11);      // a shark room may hold both sizes on the one model
}

static void rbe_load_kind(int k)
{
    extern int g_knifeMode;
    if (!Rebirth_Active() || g_knifeMode != 0 || k < 0 || s_kinds[k].loaded != 0) return;
    RbeKind* const kind = &s_kinds[k];
    kind->loaded = -1;
    unsigned char* at = (unsigned char*)(((uintptr_t)g_loadDataDestPointer + 3) & ~(uintptr_t)3);
    const unsigned char* end = (const unsigned char*)g_DataBuffer + sizeof(g_DataBuffer);
    if (at >= end) return;
    char path[64];
    sprintf(path, GAME_DATA_ROOT "rebirth\\%s", kind->file);
    const unsigned int size = LoadFileBounded(path, at, (unsigned int)(end - at));
    if (size == 0xFFFFFFFFu || size < 20 || memcmp(at, "RBAN", 4) != 0) return;
    kind->anm = at;
    kind->emr = (unsigned int)(uintptr_t)(at + *(unsigned int*)(at + 8));
    kind->edd = (unsigned int)(uintptr_t)(at + *(unsigned int*)(at + 12));
    kind->over = at + *(unsigned int*)(at + 16);
    kind->places = NULL;
    {
        // after the root steps' table: the part places, in the files of the
        // kinds whose moves do not all hold the parts at the skeleton's places
        const unsigned int overAt = *(unsigned int*)(at + 16);
        if (overAt + 4 <= size) {
            const unsigned int plAt = overAt + 4 + *(const unsigned int*)kind->over * 16;
            if (plAt + 8 <= size && memcmp(at + plAt, "PLCS", 4) == 0) kind->places = at + plAt;
        }
    }
    g_loadDataDestPointer = (void*)(at + ((size + 3) & ~3u));
    kind->loaded = 1;
}

static int rbe_frames(int move)
{
    if ((unsigned int)move >= *(unsigned short*)(s_anm + 4)) return 0;
    return *(unsigned short*)(s_edd + (unsigned int)move * 4);
}

int RebirthEnemy_Move(void) { return RBE_MOVE(ENTITY); }
int RebirthEnemy_Frames(void) { return rbe_frames(RBE_MOVE(ENTITY)); }
int RebirthEnemy_Position(void) { return RBE_POS(ENTITY); }

// The move started again whatever was playing (the set-up, 0x20559cc).
void RebirthEnemy_Force(int move)
{
    RBE_MOVE(ENTITY) = (unsigned char)move;
    RBE_POS(ENTITY) = 0;
    RBE_ROOT(ENTITY) = -1;
}

// 0x205597c (0x20a04b8 -> 0x2076f18): another move - a new animation object,
// at frame 0, its root count cleared. The same move again is left alone.
void RebirthEnemy_Play(int move)
{
    if (move == RBE_MOVE(ENTITY)) return;
    RebirthEnemy_Force(move);
}

// The frame position put by hand (**(model + 0x10) = frame << 12).
void RebirthEnemy_SetPosition(int frame)
{
    RBE_POS(ENTITY) = (unsigned char)frame;
}

void RebirthEnemy_SetEnd(void)
{
    RBE_POS(ENTITY) = (unsigned char)rbe_frames(RBE_MOVE(ENTITY));
}

// The root node step into frame f of the playing move (20.12 model units).
static void rbe_frame_speed(int f, int* out)
{
    const int move = RBE_MOVE(ENTITY);
    const int frames = rbe_frames(move);
    if (f >= frames) f = frames - 1;
    if (f < 0 || frames <= 0) { out[0] = out[1] = out[2] = 0; return; }
    const unsigned short* slot = (const unsigned short*)(s_edd + (unsigned int)move * 4);
    const unsigned short* entry = (const unsigned short*)(s_edd + (slot[1] & 0xFFFC) + (unsigned int)f * 4);
    const unsigned short fo = *(unsigned short*)(s_emr + 2);
    const unsigned short size = *(unsigned short*)(s_emr + 6);
    const short* data = (const short*)(s_emr + ((fo + 3) & ~3u) + (unsigned int)entry[0] * size);
    out[0] = data[3];
    out[1] = data[4];
    out[2] = data[5];
    const unsigned int n = *(const unsigned int*)s_over;
    for (unsigned int k = 0; k < n && k < 64; k++) {
        const unsigned char* e = s_over + 4 + k * 16;
        if (*(const unsigned short*)e == (unsigned int)move && *(const unsigned short*)(e + 2) == (unsigned int)f) {
            out[0] = *(const int*)(e + 4);
            out[1] = *(const int*)(e + 8);
            out[2] = *(const int*)(e + 12);
            break;
        }
    }
}

// Where the playing move holds the parts at frame f. The DS keeps a place as
// well as a turn for every node in every frame of a move; the PC's frames
// hold only the hip's place, the other parts' places being the skeleton's.
// Most DS moves hold the parts at one place for the whole move, but not
// every move of an enemy at the same one (16 of the dog's 28 differ, to 48
// units; the chimera's 20 and 22, to 129; Plant 42's 3-8 and 12), and the
// Tyrant's move 15 - blown apart by the rocket - sends them out frame by
// frame. rebirth_enemies.py (km.place_sets) writes the sets after the moves:
// 'PLCS', u16 parts, u16 sets, a u16 for each move (bit 15: a set a frame,
// the number being frame 0's), padded to 4 bytes, then 3 shorts a part a set.
// Part 0's place is the frame's own. Not blended with the last pose (the DS
// blends places with the turns).
static void rbe_places(int move, int f)
{
    const RbeKind* const kind = rbe_kind();
    if (kind == NULL || kind->places == NULL || ENTITY->jointsStructs == NULL) return;
    const unsigned char* const pl = kind->places;
    const int parts = *(const unsigned short*)(pl + 4);
    const int sets = *(const unsigned short*)(pl + 6);
    const int moves = *(const unsigned short*)(kind->anm + 4);
    if (move < 0 || move >= moves) return;
    unsigned int set = *(const unsigned short*)(pl + 8 + move * 2);
    if ((set & 0x8000) != 0) set = (set & 0x7fff) + (unsigned int)(f < 0 ? 0 : f);
    if ((int)set >= sets) return;
    // Set 0 is "the skeleton's own": the places in the enemy's model file
    // (ResetJointTransforms reads them from there), put back after a move
    // that held the parts elsewhere - not the move file's copy, which for
    // Plant 42 (built from two DS models) is not the model's.
    const short* row = (set == 0 && ENTITY->animHeader != 0)
        ? (const short*)(uintptr_t)(ENTITY->animHeader + 8)
        : (const short*)(pl + ((8 + moves * 2 + 3) & ~3) + set * (unsigned int)parts * 6);
    const int n = ENTITY->jointCount < parts ? ENTITY->jointCount : parts;
    for (int i = 1; i < n; i++) {
        JointStruct* const j = &ENTITY->jointsStructs[i];
        j->transform.t[0] = row[i * 3];
        j->transform.t[1] = row[i * 3 + 1];
        j->transform.t[2] = row[i * 3 + 2];
    }
}

// 0x2075608: the pose of the frame the position is on, blended from the
// last pose while blend_counter counts down. Joint_move reads the move from
// animationId - the DS +0xa1, a counter to the enemy code - so the move is
// lent for the call only, as RebirthPlayer.cpp rbp_pose does; and the body
// x and z are blended as the DS blends the whole pose.
static void rbe_pose(int blendStep)
{
    const int frames = rbe_frames(RBE_MOVE(ENTITY));
    if (frames <= 0) return;
    int f = RBE_POS(ENTITY);
    if (f >= frames) f = frames - 1;
    const unsigned char id = ENTITY->animationId;
    const unsigned char frameId = ENTITY->animation_frame_id;
    const unsigned char timing = ENTITY->timing_control;
    ENTITY->animationId = RBE_MOVE(ENTITY);
    ENTITY->animation_frame_id = (unsigned char)f;
    ENTITY->timing_control = 0;
    RBE_ROOT(ENTITY) = (signed char)f;
    JointStruct* const root = ENTITY->jointsStructs;
    const int blend = ENTITY->blend_counter;
    const int ox = root->transform.t[0], oz = root->transform.t[2];
    Joint_move(0, s_emr, s_edd, (short)blendStep);
    rbe_places(RBE_MOVE(ENTITY), f);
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
}

// 0x2075330: one step of the frame position. Mode 1 loops, 2 runs back to
// the start, 3 loops backwards, 0 stops at the end; 0x80 makes the start
// frame 1. The counter (+0xa2) goes up with every step that is not an end.
static int rbe_step(unsigned int mode)
{
    const int start = ((mode & 0x80) != 0) ? 1 : 0;
    mode &= 0x7f;
    const int end = rbe_frames(RBE_MOVE(ENTITY));
    int pos = RBE_POS(ENTITY);
    if (mode == 1) {
        if (end <= pos) { RBE_POS(ENTITY) = (unsigned char)start; ENTITY->animation_frame_id = 0; return 1; }
        pos++;
    } else if (mode == 2) {
        if (pos <= start) { RBE_POS(ENTITY) = (unsigned char)start; return 1; }
        pos--;
    } else if (mode == 3) {
        if (pos <= start) { RBE_POS(ENTITY) = (unsigned char)end; ENTITY->animation_frame_id = 0; return 1; }
        pos--;
    } else {
        if (end <= pos) { RBE_POS(ENTITY) = (unsigned char)end; return 1; }
        pos++;
    }
    RBE_POS(ENTITY) = (unsigned char)pos;
    ENTITY->animation_frame_id++;
    return 0;
}

// The joints' world places from the pose just set and the enemy's place now.
// The DS works a node's place out from the model as it stands when the code
// asks (0x209fbf0 -> 0x209fc68); ours were the last drawn frame's, an update
// behind - a Hunter's swipe landed a frame after the DS's (18 Nov 2026).
// The work is done on the side: the engine's routine also rebuilds the
// enemy's own matrix and marks first-time joints, which the rest of the
// update must still see as they were (the Hunter's walk drifted off the DS's
// when they did not).
static void rbe_joints_now(void)
{
    if (ENTITY->jointsStructs == NULL || ENTITY->animHeader == 0) return;
    const MATRIX keep = ENTITY->scaMatrixData.localMatrix;
    unsigned char flags[32], field[32];
    const int n = ENTITY->jointCount < 32 ? ENTITY->jointCount : 32;
    for (int i = 0; i < n; i++) { flags[i] = ENTITY->jointsStructs[i].flags; field[i] = ENTITY->jointsStructs[i].field_02; }
    EntityComputeJointWorldMatrices(*(unsigned short*)&ENTITY->pad_ca);
    for (int i = 0; i < n; i++) { ENTITY->jointsStructs[i].flags = flags[i]; ENTITY->jointsStructs[i].field_02 = field[i]; }
    ENTITY->scaMatrixData.localMatrix = keep;
}

// 0x2075738: the frame held while +0xa3 counts (unless a blend is starting),
// else the pose and a step.
static int rbe_step_plain(unsigned int mode, int blendStep)
{
    if (ENTITY->timing_control != 0 && 0x1000 / blendStep - 1 != ENTITY->blend_counter) {
        ENTITY->timing_control--;
        return 0;
    }
    rbe_pose(blendStep);
    return rbe_step(mode);
}

int RebirthEnemy_Step(unsigned int mode, int blendStep)
{
    const int done = rbe_step_plain(mode, blendStep);
    rbe_joints_now();
    return done;
}

// 0x207544c: the running zombie step - the pose, the blend two further on,
// and three steps (an end in any of them counts).
static int rbe_step3_plain(unsigned int mode, int blendStep)
{
    if (ENTITY->timing_control != 0) {
        ENTITY->timing_control--;
        return 0;
    }
    rbe_pose(blendStep);
    ENTITY->blend_counter = (ENTITY->blend_counter < 3) ? 0 : (unsigned char)(ENTITY->blend_counter - 2);
    int done = rbe_step(mode);
    done += rbe_step(mode);
    done += rbe_step(mode);
    return done != 0;
}

int RebirthEnemy_Step3(unsigned int mode, int blendStep)
{
    const int done = rbe_step3_plain(mode, blendStep);
    rbe_joints_now();
    return done;
}

static int rbe_one(unsigned int mode, int blendStep, bool three)
{
    return three ? rbe_step3_plain(mode, blendStep) : rbe_step_plain(mode, blendStep);
}

static int rbe_sin(int a) { return (int)lrintf(sinf((float)(a & 0xfff) * (6.2831853f / 4096.0f)) * 4096.0f); }
static int rbe_cos(int a) { return rbe_sin(a + 0x400); }

// 0x209109c: with no axis in `flags` a step, and a second one when a looping
// move ended; else 0x2090c30 (its last argument 0): the step, and the root
// node movement across it - measured before and after (0x20911d0) - on the
// axes named (1 x, 2 y, 4 z, 8 the other way), y and z the other way up,
// turned by the facing, x99 into world units, onto the enemy place. A
// looping move (mode 1) at its end goes back to frame 0 first, its root
// counted from the origin. Flag 0x10 is the running zombie's three steps.
int RebirthEnemy_StepRoot(unsigned int mode, int blendStep, unsigned int flags)
{
    const bool three = (flags & 0x10) != 0;
    if ((flags & 7) == 0) {
        const int done = rbe_one(mode, blendStep, three);
        if (done != 0 && (mode & 1) != 0) rbe_one(mode, blendStep, three);
        rbe_joints_now();
        return done;
    }
    int prev = RBE_ROOT(ENTITY);
    int done = 0;
    bool wrapped = false;
    if ((mode & 1) == 0) {
        done = rbe_one(mode, blendStep, three);
    } else if ((mode & 0x7f) == 1) {
        int end = rbe_frames(RBE_MOVE(ENTITY));
        if (three) end -= 2;
        if (end <= RBE_POS(ENTITY)) {
            RBE_POS(ENTITY) = 0;
            ENTITY->animation_frame_id = 0;
            wrapped = true;
            done = 1;
        }
        rbe_one(mode, blendStep, three);
    } else {
        done = rbe_one(mode, blendStep, three);
        if (done != 0) rbe_one(mode, blendStep, three);
    }
    const int posed = RBE_ROOT(ENTITY);
    int v[3] = { 0, 0, 0 };
    int sp[3];
    if (wrapped) prev = -1;
    for (int f = prev + 1; f <= posed; f++) {
        rbe_frame_speed(f, sp);
        v[0] += sp[0]; v[1] += sp[1]; v[2] += sp[2];
    }
    for (int f = posed + 1; f <= prev; f++) {       // a move run backwards
        rbe_frame_speed(f, sp);
        v[0] -= sp[0]; v[1] -= sp[1]; v[2] -= sp[2];
    }
    v[1] = -v[1];
    v[2] = -v[2];
    if ((flags & 1) == 0) v[0] = 0;
    if ((flags & 2) == 0) v[1] = 0;
    if ((flags & 4) == 0) v[2] = 0;
    if ((flags & 8) != 0) { v[0] = -v[0]; v[1] = -v[1]; v[2] = -v[2]; }
    if (v[0] == 0 && v[1] == 0 && v[2] == 0) { rbe_joints_now(); return done; }
    const int yaw = ENTITY->angle;
    const int c = rbe_cos(yaw), s = rbe_sin(yaw);
    int w[3] = { (c * v[0] + s * v[2]) / 0x1000, v[1], (-s * v[0] + c * v[2]) / 0x1000 };
    for (int k = 0; k < 3; k++) {
        int x = (int)((float)w[k] * 99.0f);
        x = (x < 0) ? x - 0x800 : x + 0x800;
        w[k] = x >> 12;
    }
    ENTITY->scaMatrixData.localMatrix.t[0] += w[0];
    ENTITY->scaMatrixData.localMatrix.t[1] += w[1];
    ENTITY->scaMatrixData.localMatrix.t[2] += w[2];
    rbe_joints_now();
    return done;
}

// ---- the DS engine's helpers every DS enemy shares ---------------------------
int RebirthEnemy_Sin(int a) { return rbe_sin(a); }
int RebirthEnemy_Cos(int a) { return rbe_cos(a); }

// 0x1ffd504, the DS's add-speed for the enemy in ENTITY: (move_speed_current,
// 0, 0) turned by the facing plus the offset (0x1ff84ac: the DS's own table,
// exactly 4096 on an axis), each product divided by 0x1000 toward zero
// (0x1ff834c), kept in `speed` and added to the place. The PC's Add_speedXZ
// comes out one short on an axis (seen on both running, 17 Nov).
void RebirthEnemy_AddSpeed(int angleOffset)
{
    const int a = ENTITY->angle + angleOffset;
    const int v = (short)ENTITY->move_speed_current;
    ENTITY->speed.x = (short)((rbe_cos(a) * v) / 0x1000);
    ENTITY->speed.y = 0;
    ENTITY->speed.z = (short)((-rbe_sin(a) * v) / 0x1000);
    ENTITY->scaMatrixData.localMatrix.t[0] += ENTITY->speed.x;
    ENTITY->scaMatrixData.localMatrix.t[1] += ENTITY->speed.y;
    ENTITY->scaMatrixData.localMatrix.t[2] += ENTITY->speed.z;
}

// 0x20ae45c (-> 0x1ff829c) called with ONE vector as both its input and its
// output, as the DS dog's and shark's "probe ahead of the wall test" and
// their set-up nudges call it (0x201eb90, 0x2021e70, 0x2042940, 0x2042c3c -
// the only four such calls in the DS's enemy code). The routine stores each
// row's result before it works out the next, so y and z are made from the
// NEW x (and z from the new y): for (d, 0, 0) turned by a facing a it gives
// x = d cos a and z = -sin a * x - not -d sin a. The PC's ApplyMatrixLV works
// on copies. Seen on both running, 25 Nov 2026: at facing 640 the DS shark's
// 800 probe is (444, -369), the PC's (444, -665); the old-place shorts the
// wall routine keeps differ by it, and so does where a blocked shark or dog
// is put back. Each product sum is divided by 0x1000 toward zero (0x211851c).
// (The enemies that call it have no x or z turn, so the PC matrix's y sign
// convention does not come into it.)
void RebirthEnemy_ApplyInPlace(const MATRIX* m, VECTOR* v)
{
    v->x = ((int)m->m[0][2] * v->z + (int)m->m[0][0] * v->x + (int)m->m[0][1] * v->y) / 0x1000;
    v->y = ((int)m->m[1][2] * v->z + (int)m->m[1][0] * v->x + (int)m->m[1][1] * v->y) / 0x1000;
    v->z = ((int)m->m[2][2] * v->z + (int)m->m[2][0] * v->x + (int)m->m[2][1] * v->y) / 0x1000;
}

// 0x20d98fc, the DS's view test (where the PC has checkAngularViewAndDistance,
// a wedge of two edges and |dx| + |dz|): the turn from ENTITY's facing to the
// place within the half angle either side, and the STRAIGHT distance (the
// square root, as a short) within the limit. Call with g_rebirthDsAngle set,
// so the angle is the DS's.
bool RebirthEnemy_View(int halfAngle, int distance, int x, int z)
{
    const int dx = x - ENTITY->scaMatrixData.localMatrix.t[0];
    const int dz = z - ENTITY->scaMatrixData.localMatrix.t[2];
    const int toward = getAngleTowardsTarget(x, z);
    if (halfAngle * 2 < ((toward - ENTITY->angle + halfAngle) & 0xfff)) return false;
    return (short)SquareRoot0(dx * dx + dz * dz) <= distance;
}

#endif
