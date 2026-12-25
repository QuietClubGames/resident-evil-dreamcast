// ============================================================================
// RebirthPlayer.cpp - REBIRTH MODE's player as Deadly Silence plays it. Port
// addition, no original address; the addresses in comments are the DS ARM9
// program's (Research/DS_Rebirth/DS_PLAYER.md has the whole of it).
//
// The DS player is the PC player's code rebuilt: the same state bytes
// (DS +0x90..+0x93 = animationId, animFrameId, action_behavior,
// action_state), the same input switch, the same control states - but its
// moves are its own (one list each for men and women, 0x20adad0), played with
// the DS's frame stepping and moved by the moves' own root motion
// (0x2091014 / 0x2090c30) instead of the PC's speed tables. This file is
// those states, on g_playerEntity, with the moves taken from
// REBIRTH/RBMEN.ANM / RBWOMEN.ANM (dreamcast/tools/ds/rebirth_players.py).
//
// Field map, DS player (0x2144c04) -> ours: +0x44 directionAngle, +0x92
// action_behavior, +0x93 action_state, +0x96 isBeingAttackedFlag, +0x98
// blend_counter (0x8C), +0xa0 unk (a step counter), +0xa1 attackAnim,
// +0xa2 animation_frame_id, +0xa3 timing (0xBF), +0xa6 move_speed_current,
// +0xa8 attackDirection; +9 the character, +10 the equipped weapon (item id).
//
// Done so far: the standing, walking, turning-on-the-spot, walking-back
// (with the DS's quick turn) and running states. Everything else is still
// the PC player's, on the same DS model; Rebirth_PlayerPrepare puts the PC's
// own move pointers back for those.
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

#ifdef RE1DC_DIRECT_OPENING_TEST

// ---- the moves ---------------------------------------------------------------
// The DS's shared move numbers (0x8000 + n) -> each side's own move
// (0x21221a0: men, women; -1 = that side has none, nothing is played).
static const short s_movePairs[][2] = {
    {0,0},{1,1},{2,2},{3,3},{4,4},{5,5},{6,6},{7,7},{8,8},{9,-1},{10,9},{11,10},{12,12},{13,13},{14,14},
    {15,15},{16,16},{17,-1},{18,17},{19,20},{20,22},{21,70},{22,23},{23,21},{24,24},{25,25},{26,26},
    {27,27},{28,29},{29,30},{30,31},{31,32},{32,33},{33,34},{34,35},{35,36},{36,40},{37,37},{38,38},
    {39,39},{40,19},{41,41},{42,42},{43,43},{44,44},{45,64},{46,65},{47,66},{48,18},{49,46},{50,47},
    {51,48},{52,49},{53,50},{54,51},{55,52},{56,53},{57,54},{58,55},{59,56},{60,57},{61,58},{62,59},
    {63,60},{64,61},{65,62},{66,63},{67,67},{68,68},{69,69},{70,28},{72,72},{71,73},{77,74},{78,75},
    {79,76},{80,77},{81,78},{82,79},{83,80},{84,81},{85,82},{86,83},{87,84},{88,85},{89,86},{90,87},
    {91,88},{92,89},{93,90},{94,91},{95,92},{96,93},{97,94},{98,95},{99,96},{100,97},{101,98},
    {102,99},{103,100},{104,101},{105,102},{106,103},{107,104},{108,105},{109,106},{110,107},
    {111,108},{112,109},{113,110},{114,111},{115,112},{116,113},{117,114},{118,115},{119,-1},
};
#define MOVE_PAIRS ((int)(sizeof(s_movePairs) / sizeof(s_movePairs[0])))

// The moves' buffer, sized for the side's own file: RBMEN.ANM is 875,172
// bytes, RBWOMEN.ANM 690,456 (16 Nov 2026), each with a few KB to spare. One
// size for both (0xE0000) kept 221 KB of the women's unused, and Rebirth's
// heavier rooms run within a few hundred KB of a full heap.
static unsigned int rbp_anm_bytes(int side) { return side ? 0xAA000u : 0xD8000u; }
static unsigned char* s_anm = NULL;
static unsigned int s_anmBytes = 0;         // the size s_anm was allocated at
static int s_anmSide = -1;                  // which side's moves are in s_anm
static unsigned int s_emr = 0, s_edd = 0;   // the moves' skeleton frames and table
static const unsigned char* s_over = NULL;  // root steps too big for a frame's 16 bits: u32 count, then u16 move, u16 frame, s32 x, y, z
static unsigned int s_pcMoves0 = 0, s_pcMoves1 = 0;     // the PC moves' pointers, kept
static int s_move = -1;                     // the DS move playing (body +4)
static int s_moveAs = -1;                   // the number written over it by hand (rbp_number), -1 none
static int s_state = 0;                     // the DS frame position, 20.12 (the model's +0x10 [0])
static int s_frames = 0;                    // the playing move's frame count
static int s_rootFrame = 0;                 // the frame the model was last posed on (where its root stands)
static unsigned short s_padNow = 0, s_padBefore = 0;   // the DS's control bits, this update and the last

// Men or women (0x20ad9a8): Jill and Rebecca are women.
static int rbp_side(void)
{
    return (g_playerEntity.id == 1 || g_playerEntity.id == 3) ? 1 : 0;
}

static bool rbp_load(void)
{
    const int side = rbp_side();
    if (s_anm != NULL && s_anmSide == side) return true;
    if (s_anm != NULL && s_anmBytes != rbp_anm_bytes(side)) {     // the other side's buffer
        free(s_anm);
        s_anm = NULL;
    }
    if (s_anm == NULL) {
        s_anmBytes = rbp_anm_bytes(side);
        s_anm = (unsigned char*)malloc(s_anmBytes);
    }
    if (s_anm == NULL) return false;
    s_anmSide = -1;
    char path[64];
    sprintf(path, GAME_DATA_ROOT "rebirth\\%s", side ? "rbwomen.anm" : "rbmen.anm");
    if (LoadFileBounded(path, s_anm, s_anmBytes) == 0xFFFFFFFFu || memcmp(s_anm, "RBAN", 4) != 0) return false;
    s_emr = (unsigned int)(uintptr_t)(s_anm + *(unsigned int*)(s_anm + 8));
    s_edd = (unsigned int)(uintptr_t)(s_anm + *(unsigned int*)(s_anm + 12));
    s_over = (*(unsigned int*)(s_anm + 8) >= 20) ? s_anm + *(unsigned int*)(s_anm + 16) : NULL;
    s_anmSide = side;
    s_move = -1; s_moveAs = -1;
    return true;
}

// Is the DS player running the game's player? Rebirth, its moves on the disc.
bool Rebirth_PlayerDS(void)
{
    return Rebirth_Active() && g_knifeMode == 0 && rbp_load();
}

static unsigned int rbp_move_count(void) { return *(unsigned short*)(s_anm + 4); }

// The move NUMBER the DS body holds (+4). It is the move shown, except after
// the DS writes another number there by hand (the dog's bite, 0x20201xx:
// 0x805e / 0x805f is played, then +4 is made 0x8061's, so the hit state's own
// start of 0x8061 does nothing) - Rebirth_MoveAs, until the next move starts.

static int rbp_number(void) { return s_moveAs >= 0 ? s_moveAs : s_move; }

// 0x20adad0: play a move. A shared number (0x8000 + n) goes through the
// pair table; a move already playing is left as it is.
static void rbp_play(int move)
{
    const int side = rbp_side();
    if (move >= 0x8000) {
        const int k = move - 0x8000;
        if (k >= MOVE_PAIRS) return;
        move = s_movePairs[k][side];
        if (move < 0) return;
    }
    if ((unsigned int)move >= rbp_move_count() || move == rbp_number()) return;
    s_move = move;                                      // body +4
    s_moveAs = -1;
    g_playerEntity.animation_frame_id = 0;              // +0xa2
    s_frames = *(unsigned short*)(s_edd + (unsigned int)move * 4);
    s_state = 0x1000;           // the DS starts every move at its frame 1 (0x20adad0: the position = 0x1000)
    s_rootFrame = -1;           // the root counted from the origin (the ledge jump: its first update is -1, of frame 0s 0.004)
}

// Is move `shared` (0x8000 + n) the one playing (the DS compares body +4)?
static bool rbp_playing(int shared)
{
    const int k = shared - 0x8000;
    return k >= 0 && k < MOVE_PAIRS && s_movePairs[k][rbp_side()] == rbp_number();
}

// The playing move's root motion into frame f (its frame's speed words).
static void rbp_frame_speed(int f, int* out)
{
    if (f >= s_frames) f = s_frames - 1;
    if (f < 0 || s_frames <= 0) { out[0] = out[1] = out[2] = 0; return; }
    const unsigned short* slot = (const unsigned short*)(s_edd + (unsigned int)s_move * 4);
    const unsigned short* entry = (const unsigned short*)(s_edd + (slot[1] & 0xFFFC) + (unsigned int)f * 4);
    const unsigned short fo = *(unsigned short*)(s_emr + 2);
    const unsigned short size = *(unsigned short*)(s_emr + 6);
    const short* data = (const short*)(s_emr + ((fo + 3) & ~3u) + (unsigned int)entry[0] * size);
    out[0] = data[3];
    out[1] = data[4];
    out[2] = data[5];
    if (s_over != NULL) {       // a step over 8 model units (the jump off a ledge: 9 a frame)
        const unsigned int n = *(const unsigned int*)s_over;
        for (unsigned int k = 0; k < n && k < 64; k++) {
            const unsigned char* e = s_over + 4 + k * 16;
            if (*(const unsigned short*)e == (unsigned int)s_move && *(const unsigned short*)(e + 2) == (unsigned int)f) {
                out[0] = *(const int*)(e + 4);
                out[1] = *(const int*)(e + 8);
                out[2] = *(const int*)(e + 12);
                break;
            }
        }
    }
}

// The pose of the frame the DS position is on, blended from the last pose
// while blend_counter counts down (0x2075608). The move posed is the one
// playing (the DS's body +4): Joint_move reads its entry from attackAnim,
// which is the DS's own +0xa1 to the states (a sub-step counter the gun
// states set to 5..0xf) - so it is lent for the call only. Posing from the
// counter put the player in moves 5..0xf (crouching, picking up) while aiming
// and turning (12 Nov, the owner's hardware test as Jill).
static void rbp_pose(int blendStep)
{
    Entity* const saved = ENTITY;
    ENTITY = (Entity*)&g_playerEntity;
    int f = s_state >> 12;
    if (f >= s_frames) f = s_frames - 1;
    if (f < 0) f = 0;
    const unsigned char frameId = g_playerEntity.animation_frame_id;
    const unsigned char timing = g_playerEntity.unk_bf;
    const unsigned char counter = g_playerEntity.attackAnim;
    g_playerEntity.animation_frame_id = (unsigned char)f;
    g_playerEntity.unk_bf = 0;
    g_playerEntity.attackAnim = (unsigned char)s_move;
    s_rootFrame = f;
    // The DS blends the whole pose; the PC's Joint_move blends the turns and
    // the body's height but puts its x and z straight on the new frame's. So
    // those two are blended here the same way (read from the DS running, 17
    // Nov: the chest 36 forward on the first update of the aim, between the
    // stand's 39 and the new frame's 26).
    JointStruct* const root = g_playerEntity.jointsStructs;
    const int blend = g_playerEntity.unk_8c;         // the blend counter (0x8C)
    const int ox = root->transform.t[0], oz = root->transform.t[2];
    Joint_move(0, s_emr, s_edd, (short)blendStep);
    if (blend != 0 && blendStep != 0) {
        const int inv = 0x1000 / blendStep - blend;
        const int nx = root->transform.t[0] * inv * blendStep, cx = ox * blend * blendStep;
        const int nz = root->transform.t[2] * inv * blendStep, cz = oz * blend * blendStep;
        root->transform.t[0] = ((nx + ((nx >> 31) & 0xFFF)) >> 12) + ((cx + ((cx >> 31) & 0xFFF)) >> 12);
        root->transform.t[2] = ((nz + ((nz >> 31) & 0xFFF)) >> 12) + ((cz + ((cz >> 31) & 0xFFF)) >> 12);
    }
    g_playerEntity.animation_frame_id = frameId;
    g_playerEntity.unk_bf = timing;
    g_playerEntity.attackAnim = counter;
    ENTITY = saved;
}

// 0x2075330: one step of the frame position. Mode 1 loops, 2 runs back to
// the start, 3 loops backwards, 0 stops at the end; 0x80 restarts at frame 1.
static int rbp_step(unsigned int mode)
{
    const int start = ((mode & 0x80) != 0) ? 0x1000 : 0;
    mode &= 0x7f;
    const int end = s_frames * 0x1000;
    if (mode == 1) {
        if (end <= s_state) { s_state = start; g_playerEntity.animation_frame_id = 0; return 1; }
        s_state += 0x1000;
    } else if (mode == 2) {
        if (s_state <= start) { s_state = start; return 1; }
        s_state -= 0x1000;
    } else if (mode == 3) {
        if (s_state <= start) { s_state = end; g_playerEntity.animation_frame_id = 0; return 1; }
        s_state -= 0x1000;
    } else {
        if (end <= s_state) { s_state = end; return 1; }
        s_state += 0x1000;
    }
    g_playerEntity.animation_frame_id++;
    return 0;
}

// 0x2075738 (0x20adcf8): the frame held by +0xa3, else the pose and a step.
static int rbp_move(unsigned int mode, int blendStep)
{
    mode |= 0x80;               // 0x20adcf8 hands 0x2075738 its mode | 0x80: every wrap goes back to frame 1
    if (s_move < 0) return 0;
    if (g_playerEntity.unk_bf != 0 && 0x1000 / blendStep - 1 != g_playerEntity.unk_8c) {
        g_playerEntity.unk_bf--;
        return 0;
    }
    rbp_pose(blendStep);
    return rbp_step(mode);
}

// The DS's sine and cosine, 4096 = 1 (as KnifeMode.cpp's).
static int rbp_sin(int a) { return (int)lrintf(sinf((float)(a & 0xfff) * (6.2831853f / 4096.0f)) * 4096.0f); }
static int rbp_cos(int a) { return rbp_sin(a + 0x400); }

// 0x2091014 / 0x2090c30 (0x20adce4): a step, and the move's root motion on
// the axes `flags` names (1 x, 2 y, 4 z, 8 the other way) - the root's move
// in model units, y and z the other way, turned by the facing, x99 into
// world units - onto the player's position. The DS measures the root before
// the update's pose and after it (0x20911d0 either side of 0x2075738): the
// step is the one INTO the frame this update shows, from the frame shown
// before - and a looping move that wraps counts from the move's origin. (Until
// 16 Nov this took the step into the NEXT frame: every step one update early
// and a move's first one never - the DS's stairs down, 63 steps of 45, came
// 45 short. Read from the DS running, update by update.)
static bool s_rootPlain = false;        // 0x2090fc4's call: no 0x80, a loop goes back to frame 0
static int rbp_move_root(unsigned int mode, int blendStep, unsigned int flags)
{
    if (!s_rootPlain) mode |= 0x80;     // 0x20adce4, as 0x20adcf8
    if (s_move < 0) return 0;
    if ((flags & 7) == 0) {
        const int done = rbp_move(mode, blendStep);
        if (done != 0 && (mode & 1) != 0) rbp_move(mode, blendStep);
        return done;
    }
    if (g_playerEntity.unk_bf != 0 && 0x1000 / blendStep - 1 != g_playerEntity.unk_8c) {
        g_playerEntity.unk_bf--;
        return 0;
    }
    // 0x2090c30: a looping move (mode 1) at its end goes back to frame 1
    // first - its root counted from the start again - and then poses and
    // steps like any other update, so no frame is shown twice at the seam
    // (the DS's walk: positions 2..29, then 2 again; read from its memory,
    // 16 Nov). Mode 3 steps again when it wraps; modes 0 and 2 once.
    int prev = s_rootFrame;
    int done = 0;
    bool wrapped = false;
    if ((mode & 0x7f) == 1) {
        if (s_frames * 0x1000 <= s_state) {
            s_state = s_rootPlain ? 0 : 0x1000;
            g_playerEntity.animation_frame_id = 0;
            wrapped = true;
            done = 1;
        }
        rbp_pose(blendStep);
        rbp_step(mode);
    } else {
        rbp_pose(blendStep);
        done = rbp_step(mode);
        if (done != 0 && (mode & 1) != 0) { rbp_pose(blendStep); rbp_step(mode); }
    }
    const int posed = s_rootFrame;
    int v[3] = { 0, 0, 0 };
    int sp[3];
    if (wrapped) prev = -1;                 // from the origin: frame 0's own offset too
    for (int f = prev + 1; f <= posed; f++) {
        rbp_frame_speed(f, sp);
        v[0] += sp[0]; v[1] += sp[1]; v[2] += sp[2];
    }
    for (int f = posed + 1; f <= prev; f++) {   // a move run backwards
        rbp_frame_speed(f, sp);
        v[0] -= sp[0]; v[1] -= sp[1]; v[2] -= sp[2];
    }
    v[1] = -v[1];
    v[2] = -v[2];
    if ((flags & 1) == 0) v[0] = 0;
    if ((flags & 2) == 0) v[1] = 0;
    if ((flags & 4) == 0) v[2] = 0;
    if ((flags & 8) != 0) { v[0] = -v[0]; v[1] = -v[1]; v[2] = -v[2]; }
    const int yaw = g_playerEntity.directionAngle;
    const int c = rbp_cos(yaw), s = rbp_sin(yaw);
    int w[3] = { (c * v[0] + s * v[2]) / 0x1000, v[1], (-s * v[0] + c * v[2]) / 0x1000 };
    for (int k = 0; k < 3; k++) {
        int x = (int)((float)w[k] * 99.0f);
        x = (x < 0) ? x - 0x800 : x + 0x800;
        w[k] = x >> 12;
    }
    // (Nothing else is written: 0x2090c30 only moves the position. The step was
    // once kept in `speed` too - whose .x is really the model's roll, the
    // rotation's z at +0x76 - and the player was drawn leaning by it.)
    g_playerEntity.scaMatrixData.localMatrix.t[0] += w[0];
    g_playerEntity.scaMatrixData.localMatrix.t[1] += w[1];
    g_playerEntity.scaMatrixData.localMatrix.t[2] += w[2];
    return done;
}

// ---- the pad, as the DS's control bits (0x2073c00, control type 0) -----------
// DS: 4 forward, 8 right, 0x10 back, 0x20 left, 0x40 R (aim), 0x80 L,
// 0x100 run (B), 0x400 action (A/Y), 0x800 B again (the quick turn's).
// The PC's bits are the same directions two places lower; its run is 0x200,
// aim 0x100, action 0x80. With the DS's clean-up: forward clears back and
// 0x800, back clears run.
// While aiming: 0x1000 / 0x2000 aim up / down (the PC's 0x10 / 0x20), 0x200
// fire (A - the PC's 0x40 there), 0x4000 B, the DS's reload while aiming
// (with the port's reload button too). L (0x80) is the left trigger under
// control types A and B (the owner: L is the quick knife in Rebirth, as on
// the DS; its map shortcut is off there).
static unsigned short rbp_bits(unsigned int pc)
{
    unsigned short ds = (unsigned short)((pc & 0xf) << 2);
    if (pc & 0x100) ds |= 0x40;
    if (pc & 0x200) ds |= 0x100 | 0x800 | 0x4000;
    if (pc & 0x80) ds |= 0x400 | 0x200;
    if (pc & 0x40) ds |= 0x200;
    if (pc & 0x10) ds |= 0x1000;
    if (pc & 0x20) ds |= 0x2000;
    if (g_optControlType < 2 && (g_pMasterInputState.joysticks[0].currPress & PAD_HW_LTRIG) != 0) ds |= 0x80;
    if (g_PlayerReloadPressed != 0) ds |= 0x4000;
    if (ds & 4) ds &= ~0x810;
    if (ds & 0x10) ds &= ~0x100;
    return ds;
}
static unsigned short rbp_read_pad(void) { return rbp_bits((unsigned int)g_PlayerDpadHeld); }
static unsigned short rbp_held(void) { return s_padNow; }

static bool rbp_slow(void) { return (g_main_state_flags2 & MSF2_EFFECT_ZONE) != 0; }   // 0x213bdcc+0x48 & 1

// ----------------------------------------------------------------------------
// The DS's footsteps (0x20ac214). The DS numbers each floor of its rooms by
// material, 1..47 across the game (the PC numbers them as offsets into the
// room's own sound table), so its zones come with the sounds:
// REBIRTH/RBSTEPS.BIN and FTnnn.WAV (dreamcast/tools/ds/rebirth_steps.py).
// The floor under the player (0x2073e4c, the zones in order, the first that
// holds the spot) picks a row of three sounds: walking (0), running (1) and
// a third step (2). In an effect zone's water it is row 16 whatever the floor.
// A room's rows are loaded as it is entered.
// ----------------------------------------------------------------------------
static const unsigned char s_stepRow[47] = {                        // 0x2121d40
    0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 5, 6, 6, 7, 7, 7, 8,
    8, 8, 9, 9, 9, 10, 10, 10, 11, 11, 11, 12, 12, 13, 13, 13, 14, 14, 14, 15, 15, 16, 16,
};
static const unsigned char s_stepSound[17][3] = {                   // 0x2121e08
    { 1, 2, 3 }, { 4, 5, 6 }, { 7, 8, 9 }, { 10, 11, 12 }, { 13, 14, 15 }, { 16, 17, 18 },
    { 19, 19, 20 }, { 21, 22, 23 }, { 24, 25, 26 }, { 27, 28, 29 }, { 30, 31, 32 },
    { 33, 34, 35 }, { 36, 37, 40 }, { 38, 39, 40 }, { 41, 42, 43 }, { 44, 45, 44 }, { 46, 47, 47 },
};
#define RBP_WATER_ROW 16
static unsigned char* s_stepFile = NULL;            // RBSTEPS.BIN
static const unsigned short* s_stepZones = NULL;    // this room's: x, z, width, depth, floor
static int s_stepZoneCount = 0;
static int s_stepBank[0x30];

static void rbp_steps_free(void)
{
    for (int i = 0; i < 0x30; i++) {
        if (s_stepBank[i] != 0) destroySndBank(s_stepBank[i]);
        s_stepBank[i] = 0;
    }
    s_stepZones = NULL;
    s_stepZoneCount = 0;
}

static void rbp_steps_row(int row)
{
    for (int k = 0; k < 3; k++) {
        const int id = s_stepSound[row][k];
        if (s_stepBank[id] != 0) continue;
        char path[64];
        sprintf(path, GAME_DATA_ROOT "rebirth\\ft%03d.wav", id);
        s_stepBank[id] = loadSndBankFromWav(path);
    }
}

// The room's floors and their sounds (Rebirth_RoomPlace, as a room is entered).
void Rebirth_StepsRoom(void)
{
    rbp_steps_free();
    if (!Rebirth_Active()) return;
    if (s_stepFile == NULL) {
        s_stepFile = (unsigned char*)malloc(0x8000);
        if (s_stepFile == NULL) return;
        if (LoadFileBounded(GAME_DATA_ROOT "rebirth\\rbsteps.bin", s_stepFile, 0x8000) == 0xFFFFFFFFu ||
            memcmp(s_stepFile, "RBST", 4) != 0) {
            free(s_stepFile);
            s_stepFile = NULL;
            return;
        }
    }
    const int rooms = *(unsigned short*)(s_stepFile + 4);
    for (int i = 0; i < rooms; i++) {
        const unsigned char* e = s_stepFile + 8 + i * 8;
        if (e[0] != g_stageId || e[1] != g_roomId) continue;
        s_stepZones = (const unsigned short*)(s_stepFile + *(const unsigned int*)(e + 4));
        s_stepZoneCount = e[2];
        break;
    }
    for (int z = 0; z < s_stepZoneCount; z++) {
        const int v = s_stepZones[z * 5 + 4] & 0xff;
        if (v >= 1 && v <= 47) rbp_steps_row(s_stepRow[v - 1]);
    }
    rbp_steps_row(RBP_WATER_ROW);
}

static void rbp_footstep(int kind)
{
    int row = -1;
    if (rbp_slow()) {
        row = RBP_WATER_ROW;
    } else {
        const int x = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
        const int z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
        for (int k = 0; k < s_stepZoneCount; k++) {                 // 0x2073e4c
            const unsigned short* zone = s_stepZones + k * 5;
            if ((unsigned int)(x - zone[0]) < zone[2] && (unsigned int)(z - zone[1]) < zone[3]) {
                const int v = zone[4] & 0xff;
                if (v >= 1 && v <= 47) row = s_stepRow[v - 1];
                break;
            }
        }
    }
    const int bank = (row >= 0 && kind >= 0 && kind < 3) ? s_stepBank[s_stepSound[row][kind]] : 0;
    if (bank == 0) {
        PlayEntitySnd((unsigned char)kind);     // no DS floor here (or its sound missing): the PC's step
        return;
    }
    // positioned as the PC's steps are (PlayEntitySnd, 0x0047fbf0)
    Calc3DSndPan((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t);
    set_volume(bank, CalcPanVolume(g_snd_pan_right, g_snd_pan_left));
    SetSndSlot(bank, 0);
}

// 0x20adc50: the walk (0) or run (1) of the weapon held - the long guns
// (shotgun 3, the flamethrower and launchers 6-9) and the rocket launcher
// (10) have their own.
static void rbp_walk_move(int run)
{
    switch (g_playerEntity.equippedWeaponId) {
    case 3: case 6: case 7: case 8: case 9:
        rbp_play(run ? 0x8016 : 0x8014); return;
    case 10:
        rbp_play(run ? 0x8032 : 0x8031); return;
    default:
        rbp_play(run ? 0x8005 : 0x8002); return;
    }
}

// ---- the states ------------------------------------------------------------------
// 0x20a6f3c: standing. Settles into move 0x17, then the stand of the weapon
// held (0x2121fdc), held at its frame while the countdown runs.
static const unsigned short s_standOfWeapon[11] = {
    0x8001, 0x8001, 0x8001, 0x8015, 0x8001, 0x8001, 0x8015, 0x8015, 0x8015, 0x8015, 0x8001,
};
static const short s_standOfCharacter[8][2] = {     // 0x212198c: (move, frame) for 0x8001
    {1, 20}, {1, 20}, {74, 20}, {71, 120}, {73, 16}, {74, 20}, {75, 16}, {75, 16},
};

static void rbp_stand(void)
{
    const int side = rbp_side();
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.attackDirection = 0x82;
        g_playerEntity.isBeingAttackedFlag = 0;
        g_playerEntity.move_speed_current = 0;
        g_playerEntity.attackAnim = 0;
        g_playerEntity.unk_8c = (rbp_playing(0x8000 + 0x17) || rbp_playing(0x8000)) ? 0 : 3;
        rbp_play(0x8017);
    }
    if (g_playerEntity.action_state == 1) {
        const unsigned int w = g_playerEntity.equippedWeaponId;
        unsigned int stand = (w < 11) ? s_standOfWeapon[w] : 0x8001;
        int move, frame;
        if (stand == 0x8001) {
            const int c = g_playerEntity.id & 7;
            move = s_standOfCharacter[c][0];
            frame = s_standOfCharacter[c][1];
        } else if (side == 1 && stand == 0x8015) {
            move = 0x46; frame = 0x28;
        } else if (side == 0 && g_playerEntity.id != 0 && stand == 0x8015) {
            move = 0x4c; frame = 0x10;
        } else {
            move = s_movePairs[stand - 0x8000][side];
            frame = 0x14;
        }
        if (g_playerEntity.attackDirection == 0) {
            // (0x20a522c, the DS's look towards a nearby enemy, is not in yet)
            if (rbp_move(0, 0x400) != 0) {
                if (move == s_move) {
                    g_playerEntity.animation_frame_id = (unsigned char)frame;
                    s_state = frame << 12;
                } else {
                    g_playerEntity.unk_bf = 0;
                    g_playerEntity.unk_8c = 3;
                    rbp_play(move);
                }
            }
        } else {
            if ((g_message_flags & 0x100) != 0) g_playerEntity.attackDirection--;
            if (g_playerEntity.attackDirection == 0) {
                g_playerEntity.unk_bf = 0;
                g_playerEntity.unk_8c = 3;
                g_playerEntity.attackAnim = 0;
                rbp_play(move);
            }
            rbp_move(1, 0x400);
        }
    } else {
        if (rbp_move(0, 0x400) != 0) g_playerEntity.action_state = 0;
    }
}

// 0x20a6dc8: walking forward (1-3).
static void rbp_walk(void)
{
    const unsigned short held = rbp_held();
    if ((held & 4) == 0) g_playerEntity.action_state = 2;
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.unk_bf = 0;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.attackDirection = 0;
        g_playerEntity.move_speed_current = 0x5d;
        g_playerEntity.attackAnim = 2;
        rbp_walk_move(0);
        if (rbp_slow()) rbp_footstep(0);
    } else if (g_playerEntity.action_state != 1) {
        if (g_playerEntity.action_state != 2) return;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 0;
        rbp_footstep(0);
        return;
    }
    if ((held & 0x100) != 0) {          // (0x213bb18+0x1fc bit 15, the DS's no-running flag, is not in yet)
        g_playerEntity.animFrameId = 1;
        g_playerEntity.action_behavior = 0xd;
        g_playerEntity.action_state = 0;
    }
    if (g_playerEntity.attackDirection == 0 &&
        (g_playerEntity.animation_frame_id == 7 || g_playerEntity.animation_frame_id == 0x15)) {
        rbp_footstep(0);
    }
    if (!rbp_slow()) {
        rbp_move_root(1, 0x400, 5);
        g_playerEntity.attackDirection = 0;
    } else {
        const short was = (short)g_playerEntity.attackDirection;
        g_playerEntity.attackDirection = (unsigned short)(was - 1);
        if (was == 0) {
            rbp_move_root(1, 0x400, 5);
            g_playerEntity.attackDirection = 1;
        }
    }
}

// 0x20a6c38: turning on the spot (4-5) - the walk, played in place.
static void rbp_turn(void)
{
    if ((rbp_held() & 0x28) == 0) g_playerEntity.action_state = 2;
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.unk_bf = 0;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.isBeingAttackedFlag = 0;
        g_playerEntity.move_speed_current = 1;
        g_playerEntity.attackAnim = 2;
        rbp_walk_move(0);
        if (rbp_slow()) rbp_footstep(0);
    } else if (g_playerEntity.action_state != 1) {
        if (g_playerEntity.action_state != 2) return;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 0;
        if ((g_main_state_flags & MSF_DOOR_TRANSITION) == 0) rbp_footstep(0);
        return;
    }
    if (g_playerEntity.animation_frame_id == 7 || g_playerEntity.animation_frame_id == 0x15) rbp_footstep(0);
    if (rbp_move(1, 0x400) != 0) rbp_step(1);       // at the seam a step more (0x2075330(1)): no frame twice
}

// 0x20a67c0: the quick turn's frame - 128 a frame over frames 1-16 (Chris
// and Jill, 0x21219fc), steps at 4 and 14; any input from frame 16 ends it.
static const unsigned char s_quickTurn[8][7] = {
    {1, 16, 128, 0, 16, 4, 14}, {1, 16, 128, 0, 16, 4, 14}, {1, 22, 93, 2, 23, 5, 21}, {1, 12, 170, 8, 13, 3, 11},
    {1, 19, 107, 15, 20, 5, 18}, {1, 11, 186, 2, 12, 3, 10}, {1, 16, 128, 0, 16, 4, 14}, {1, 16, 128, 0, 16, 4, 14},
};
static const int s_quickTurnSpeed[8] = { 0, 0, -0x4cc, 0x333, -0x333, 0x666, 0, 0 };   // 0x21219b0

static int rbp_quick_turn_frame(void)
{
    const int c = g_playerEntity.id & 7;
    const unsigned char* t = s_quickTurn[c];
    s_state += s_quickTurnSpeed[c];
    if (s_frames * 0x1000 <= s_state) s_state = s_frames * 0x1000;
    const unsigned int f = (unsigned char)(g_playerEntity.animation_frame_id + 1);
    int done = rbp_move(0, 0x400);
    g_playerEntity.animation_frame_id = (unsigned char)f;
    if (f < t[0] || t[1] < f) {
        if (t[1] + 1u == f) g_playerEntity.directionAngle = (short)((g_playerEntity.directionAngle + t[3]) & 0xfff);
    } else {
        g_playerEntity.directionAngle = (short)((g_playerEntity.directionAngle + t[2]) & 0xfff);
    }
    if (t[5] == f || t[6] == f) rbp_footstep(0);
    if (t[4] <= f && rbp_held() != 0) done = 1;
    return done;
}

// 0x20a690c: walking back (6-8), and the quick turn (back and B, 0x810).
static void rbp_back(void)
{
    const unsigned short held = rbp_held();
    if (g_playerEntity.action_state < 2) {
        if ((held & 0x83c) == 0x810) {
            g_playerEntity.animFrameId = 2;
            g_playerEntity.action_behavior = 8;
            g_playerEntity.action_state = 3;
        }
        if ((held & 0x10) == 0) g_playerEntity.action_state = 2;
    }
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.unk_bf = 0;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.isBeingAttackedFlag = 0;
        g_playerEntity.attackDirection = 0;
        if (rbp_slow()) rbp_footstep(0);
        break;
    case 1:
        break;
    case 2:
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 0;
        rbp_footstep(0);
        return;
    case 3:
        g_playerEntity.action_state = 4;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.move_speed_current = 1;
        rbp_play(0x8006);
        // fall through
    case 4:
        if (rbp_quick_turn_frame() != 0) {
            g_playerEntity.animFrameId = 0;
            g_playerEntity.action_behavior = 0;
            g_playerEntity.action_state = 0;
            g_playerEntity.move_speed_current = 0;
            g_playerEntity.attackAnim = 0;
            rbp_play(0x8000);
            rbp_move(0, 0x400);
        }
        return;
    default:
        return;
    }
    // A live enemy close in front (0x200 either side, 8000 away): the guarded
    // step back (0x8004) instead of the plain one (0x8003).
    unsigned char guarded = 0;
    {
        Entity* e = g_EnemiesList;
        char remaining = (char)g_enemy_count;
        for (int slot = 0; remaining != 0 && slot < 30; slot++, e++) {
            if ((e->status_flags & 1) == 0) continue;
            if ((short)e->health >= 0 && (e->behavior_flags & 0x80) == 0) {
                guarded |= checkAngularViewAndDistance(0x200, 8000, (VECTOR*)e->scaMatrixData.localMatrix.t);
            }
            remaining--;
        }
    }
    if (!guarded) {
        if (!rbp_playing(0x8003)) {
            g_playerEntity.unk_bf = 0;
            g_playerEntity.unk_8c = 3;
            g_playerEntity.attackAnim = 3;
            rbp_play(0x8003);
        }
        if (g_playerEntity.attackDirection == 0 &&
            (g_playerEntity.animation_frame_id == 8 || g_playerEntity.animation_frame_id == 0x16)) rbp_footstep(0);
    } else {
        if (!rbp_playing(0x8004)) {
            g_playerEntity.unk_bf = 0;
            g_playerEntity.unk_8c = 3;
            g_playerEntity.attackAnim = 2;
            rbp_play(0x8004);
        }
        if (g_playerEntity.attackDirection == 0 &&
            (g_playerEntity.animation_frame_id == 7 || g_playerEntity.animation_frame_id == 0x1b)) rbp_footstep(0);
    }
    g_playerEntity.move_speed_current = 0x3c;
    if (!rbp_slow()) {
        rbp_move_root(1, 0x400, 5);
        g_playerEntity.attackDirection = 0;
    } else {
        const short was = (short)g_playerEntity.attackDirection;
        g_playerEntity.attackDirection = (unsigned short)(was - 1);
        if (was == 0) {
            rbp_move_root(1, 0x400, 5);
            g_playerEntity.attackDirection = 1;
        }
    }
}

// 0x20a6160: running (0xd-0xf), turning with left and right as it goes.
static void rbp_run(void)
{
    const unsigned short held = rbp_held();
    if ((g_main_state_flags & MSF_OBJECT_PUSH) != 0) {
        g_playerEntity.animFrameId = 1;
        g_playerEntity.action_behavior = 0x10;
        g_playerEntity.action_state = 0;
        return;
    }
    // (the DS's action button checks while running - doors, objects, ladders -
    // come with the next piece; the PC's input step still runs before this)
    if (g_playerEntity.action_state < 2) {
        if ((held & 4) == 0) g_playerEntity.action_state = 2;
        if ((held & 0x40) != 0 && g_playerEntity.equippedWeaponId != 0) g_playerEntity.action_state = 2;
        if ((held & 0x80) != 0) g_playerEntity.action_state = 2;
    }
    if ((held & 8) != 0) {
        g_playerEntity.directionAngle = (short)((g_playerEntity.directionAngle + 0x28) & 0xfff);
    } else if ((held & 0x20) != 0) {
        g_playerEntity.directionAngle = (short)((g_playerEntity.directionAngle - 0x28) & 0xfff);
    }
    switch (g_playerEntity.action_state) {
    case 0: {
        if ((held & 0x100) == 0) {
            g_playerEntity.animFrameId = 0;
            g_playerEntity.action_behavior = 1;
            g_playerEntity.action_state = 1;
            return;
        }
        g_playerEntity.action_state = 1;
        g_playerEntity.move_speed_current = 0xd2;
        g_playerEntity.unk_bf = 1;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.isBeingAttackedFlag = 0;
        // into the run at the walk's matching foot (frames 10-24 -> run frame 11)
        const unsigned int f = g_playerEntity.animation_frame_id;
        const int start = (f < 10 || 0x18 < f) ? 0 : 0xb;
        g_playerEntity.attackDirection = 0;
        g_playerEntity.attackAnim = 3;
        rbp_walk_move(1);
        s_state = start << 12;
        g_playerEntity.animation_frame_id = (unsigned char)start;
        rbp_pose(0x400);
        rbp_footstep(1);
        break;
    }
    case 1:
        break;
    case 2:
        g_playerEntity.unk_bf = 0;
        g_playerEntity.action_state = 3;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.unk_bc = 0;
        g_playerEntity.attackAnim = 0;
        rbp_play(0x8000);
        // fall through
    case 3:
        rbp_move(1, 0x400);
        g_playerEntity.unk_bc++;
        if (3 < g_playerEntity.unk_bc) {
            g_playerEntity.animFrameId = 0;
            g_playerEntity.action_behavior = 0;
            g_playerEntity.action_state = 0;
            rbp_footstep(1);
        }
        return;
    default:
        return;
    }
    if (g_playerEntity.attackDirection == 0 &&
        (g_playerEntity.animation_frame_id == 7 || g_playerEntity.animation_frame_id == 0x11)) rbp_footstep(1);
    if ((held & 0x100) == 0) {
        // back to the walk at the matching foot
        g_playerEntity.animFrameId = 0;
        g_playerEntity.action_behavior = 1;
        g_playerEntity.action_state = 1;
        const unsigned int f = g_playerEntity.animation_frame_id;
        const int start = (f == 0 || 10 < f) ? 0xb : 0x1a;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.attackAnim = 2;
        rbp_walk_move(0);
        s_state = start << 12;
        g_playerEntity.animation_frame_id = (unsigned char)(start - 1);
        rbp_move(0, 0x400);
    } else if (!rbp_slow()) {
        rbp_move_root(1, 0x400, 5);
        g_playerEntity.attackDirection = 0;
    } else {
        const short was = (short)g_playerEntity.attackDirection;
        g_playerEntity.attackDirection = (unsigned short)(was - 1);
        if (was == 0) {
            rbp_move_root(1, 0x400, 5);
            g_playerEntity.attackDirection = 1;
        }
    }
}

// ---- for the DS's weapon states (PlayerAnimations.cpp) ---------------------------
int  Rebirth_Side(void) { return rbp_side(); }
void Rebirth_Play(int move) { rbp_play(move); }
void Rebirth_MoveAs(int shared)
{
    const int k = shared - 0x8000;
    if (k >= 0 && k < MOVE_PAIRS && s_movePairs[k][rbp_side()] >= 0) s_moveAs = s_movePairs[k][rbp_side()];
}
bool Rebirth_Playing(int shared) { return rbp_playing(shared); }
int  Rebirth_Step(unsigned int mode, int blendStep) { return rbp_move(mode, blendStep); }
int  Rebirth_StepRoot(unsigned int mode, int blendStep, unsigned int flags) { return rbp_move_root(mode, blendStep, flags); }
// The playing move's frame position set to frame f (the DS writes the
// model's +0x10 [0] = f << 12), or to its end.
void Rebirth_SetFrame(int f) { s_state = f << 12; }
void Rebirth_SetEnd(void) { s_state = s_frames << 12; }
int  Rebirth_Position(void) { return s_state; }
int  Rebirth_StepRootPlain(unsigned int mode, int blendStep, unsigned int flags)     // 0x2090fc4 -> 0x2090c30(.., 0)
{
    s_rootPlain = true;
    const int done = rbp_move_root(mode, blendStep, flags);
    s_rootPlain = false;
    return done;
}
int  Rebirth_MoveNow(void) { return s_move; }
// A shared move number (0x8000 + n) as a side's own move (0x21221a0), -1 none.
int  Rebirth_PairMove(int shared, int women)
{
    const int k = shared - 0x8000;
    if (k < 0 || k >= MOVE_PAIRS) return -1;
    return s_movePairs[k][women ? 1 : 0];
}                  // the DS move playing (body +4), -1 none
int  Rebirth_FramesNow(void) { return s_frames; }
void Rebirth_Forget(void) { s_move = -1; s_moveAs = -1; }                     // +4 = 0x7fff: the next play restarts the move
// 0x2075738 as the scene code calls it - without 0x20adcf8's 0x80, so a
// looping or backward move goes to frame 0, not 1.
int  Rebirth_StepPlain(unsigned int mode, int blendStep)
{
    if (s_move < 0) return 0;
    if (g_playerEntity.unk_bf != 0 && 0x1000 / blendStep - 1 != g_playerEntity.unk_8c) {
        g_playerEntity.unk_bf--;
        return 0;
    }
    rbp_pose(blendStep);
    return rbp_step(mode);
}
void Rebirth_WalkMove(int run) { rbp_walk_move(run); }
void Rebirth_Footstep(int kind) { rbp_footstep(kind); }
unsigned short Rebirth_PadHeld(void) { return s_padNow; }
unsigned short Rebirth_PadPressed(void) { return (unsigned short)(s_padNow & ~s_padBefore); }
static unsigned short rbp_read_pad(void);
void Rebirth_HandShow(int knife);    // EntityModelLoader.cpp
bool Rebirth_QuickKnifeHeld(void) { return (s_padNow & 0x80) != 0; }   // 0x20a57c8

// ---- hooks --------------------------------------------------------------------
static bool rbp_ds_behavior(int b)
{
    return (b >= 0 && b <= 8) || (b >= 0xd && b <= 0xf);
}

// Before the player's update (update_player_anim): the DS's moves for the
// states that are the DS's, the PC's own for the rest.
void Rebirth_PlayerPrepare(void)
{
    if (!Rebirth_PlayerDS()) return;
    s_padBefore = s_padNow;
    s_padNow = rbp_read_pad();
    const int b = g_playerEntity.action_behavior;
    const bool ds = g_playerEntity.animationId == 1 &&
                    (((g_playerEntity.animFrameId == 0 || g_playerEntity.animFrameId == 2) && rbp_ds_behavior(b)) ||
                     (g_playerEntity.animFrameId == 1 && b >= 0xa && b <= 0x11) ||
                     (g_playerEntity.animFrameId == 3 && b >= 0x12 && b <= 0x1b) ||
                     (g_playerEntity.animFrameId == 4 && b >= 0x12 && b <= 0x16)) ||
                    (g_playerEntity.animationId == 2 && b >= 0x64 && b <= 0x68) ||
                    // a hit an enemy dealt in its own update: this update turns it into
                    // state 2 (player_state_01_control) - the move the enemy started for it
                    // (the DS dog's bite: 0x805e / 0x805f, numbered as 0x8061) must live on
                    (g_playerEntity.animationId == 1 && (g_playerEntity.isBeingAttackedFlag & 0x3f) != 0 && b >= 0x64 && b <= 0x68) ||
                    (g_playerEntity.animationId == 3 && g_playerEntity.action_state <= 1) ||
                    (g_playerEntity.animationId == 5 && g_rebirthZombieGrab) ||
                    (g_playerEntity.animationId == 7 && (g_rebirthDogMaul || g_rebirthHunterGrab)) ||
                    (g_playerEntity.animationId == 5 && g_playerEntity.animFrameId == 7 && g_rebirthWaspSting) ||
                    (g_playerEntity.animationId == 6 && g_playerEntity.animFrameId == 0x0f && g_rebirthMPlantHold) ||
                    ((g_playerEntity.animationId == 6 || g_playerEntity.animationId == 7) && g_playerEntity.animFrameId == 0x0b && g_rebirthSharkHold) ||
                    (g_playerEntity.animationId == 6 && g_playerEntity.animFrameId == 9 && g_rebirthChimeraGrab) ||
                    (g_playerEntity.animationId == 7 && g_playerEntity.animFrameId == 0x0d && g_rebirthYawnHold) ||
                    ((g_playerEntity.animationId == 6 || g_playerEntity.animationId == 7) && g_playerEntity.animFrameId == 8 && g_rebirthPlantHold) ||
                    (g_playerEntity.animationId == 6 && g_playerEntity.animFrameId == 5 && g_rebirthCrowHold) ||
                    // a scene (state 8): the DS's behaviours (RebirthScene.inc) - the poses
                    // (1, 7, 8, 9) only when the DS room pairs the command, else the PC's
                    (g_playerEntity.animationId == 8 && (b == 0 || (b >= 2 && b <= 6) || (b <= 9 && g_rebirthScenePaired)));
    if (g_playerEntity.animationId != 5) { g_rebirthZombieGrab = false; g_rebirthWaspSting = false; }
    if (g_playerEntity.animationId != 6) { g_rebirthChimeraGrab = false; g_rebirthMPlantHold = false; }
    if (g_playerEntity.animationId != 6 && g_playerEntity.animationId != 7) g_rebirthSharkHold = false;
    if (g_playerEntity.animationId != 7) g_rebirthYawnHold = false;
    if (g_playerEntity.animationId != 6 && g_playerEntity.animationId != 7) g_rebirthPlantHold = false;
    if (g_playerEntity.animationId != 7) { g_rebirthDogMaul = false; g_rebirthHunterGrab = false; }
    if (!(g_playerEntity.animationId == 1 && g_playerEntity.animFrameId == 4)) Rebirth_HandShow(0);
    if (g_playerEntity.jointMoveData0 != s_emr) {
        s_pcMoves0 = g_playerEntity.jointMoveData0;
        s_pcMoves1 = g_playerEntity.jointMoveData1;
    }
    if (ds) {
        g_playerEntity.jointMoveData0 = s_emr;
        g_playerEntity.jointMoveData1 = s_edd;
    } else if (g_playerEntity.jointMoveData0 == s_emr && s_pcMoves0 != 0) {
        g_playerEntity.jointMoveData0 = s_pcMoves0;
        g_playerEntity.jointMoveData1 = s_pcMoves1;
        s_move = -1; s_moveAs = -1;
    }
}

// The control states, action_behavior under animFrameId 0/2 (`frame1`
// false: 0x20a76e4, the DS's turn for the state from 0x2121954 / 0x2144d80 -
// the PC's amounts, but walking back turns the other way - then its routine)
// or 1 (0x20a7688: running, no turn first; 0xe/0xf do nothing there). False:
// not one of the DS's (yet) - the PC's runs.
bool Rebirth_PlayerControl(bool frame1)
{
    if (!Rebirth_PlayerDS()) return false;
    const int b = g_playerEntity.action_behavior;
    if (frame1) {
        if (b < 0xd || b > 0xf) return false;
        g_playerEntity.jointMoveData0 = s_emr;
        g_playerEntity.jointMoveData1 = s_edd;
        if (b == 0xd) rbp_run();
        return true;
    }
    if (!rbp_ds_behavior(b)) return false;
    g_playerEntity.jointMoveData0 = s_emr;
    g_playerEntity.jointMoveData1 = s_edd;
    static const short turn[16] = { 0, 0, 0x28, -0x28, 0x60, -0x60, -0x28, 0x28, 0, 0, 0, 0, 0, 0, 0x30, -0x30 };
    if (turn[b] != 0) g_playerEntity.directionAngle = (short)((g_playerEntity.directionAngle + turn[b]) & 0xfff);
    switch (b) {
    case 0: rbp_stand(); break;
    case 1: case 2: case 3: rbp_walk(); break;
    case 4: case 5: rbp_turn(); break;
    case 6: case 7: case 8: rbp_back(); break;
    default: rbp_run(); break;
    }
    return true;
}

// ============================================================================
// 0x2018ff4: the player held by a DS zombie (the player's state 5; the DS
// zombie's set-up puts this in the table its state 5 calls, 0x213af30 [0]).
// It only steps the move the ZOMBIE's code gave the player (entities/
// RebirthZombie2.inc dsz_attack: 0x8049-0x804c caught, 0x8065 / 67 / 69 / 6b
// held, 0x8066 / 68 / 6a / 6c let go, 0x8070 / 71 the counter): the hold
// loops; the let-go ends with the move, or - standing - from a set frame
// on as soon as a direction is held. Unlike the PC's (player_anim_attack_
// recoil) it never moves or turns the player. False: not a DS zombie's hold.
// ============================================================================
bool g_rebirthZombieGrab = false;

static void rbp_grab_end(void)
{
    g_playerEntity.animationId = 1;                 // +0x90
    g_playerEntity.animFrameId = 0;
    g_playerEntity.action_behavior = 0;
    g_playerEntity.action_state = 0;
    g_playerEntity.flags &= 0xfd;
    g_playerEntity.isBeingAttackedFlag = 0;
    rbp_play(0x8002);
    if (g_playerEntity.attackTimer == 0) g_playerEntity.attackTimer = 0x96;
    g_rebirthZombieGrab = false;
}

bool Rebirth_PlayerGrabbed(void)
{
    if (!g_rebirthZombieGrab || !Rebirth_PlayerDS()) return false;
    g_playerEntity.jointMoveData0 = s_emr;
    g_playerEntity.jointMoveData1 = s_edd;
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 0;
        // 0x20abd88(0), the player's voice 0: the PC's caught cry here
        Play3DSnd(3, 0, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
        rbp_move(0, 0x400);
        return true;
    case 1:
        rbp_move(0, 0x400);
        return true;
    case 2:
        rbp_move(1, 0x400);
        return true;
    case 3:
    case 4: {
        // By the move playing: the frame of the DS's sound 0x26 (0x20b81b8 at
        // the player's place - not on our disc, so nothing plays), and the
        // frame from which a direction held ends it.
        int escape = 0xff;
        if (rbp_side() != 0) {
            if (s_move == 0x67 || s_move == 0x69 || s_move == 0x71) escape = 0x21;
            else if (s_move == 0x72) escape = 0x2a;
        } else {
            if (s_move == 0x6a || s_move == 0x6c || s_move == 0x74) escape = 0x22;
            else if (s_move == 0x75) escape = 0x25;
        }
        const int f = s_state / 0x1000;
        if (escape <= f && (s_padNow & 0x3c) != 0) rbp_grab_end();
        if (rbp_move(0, 0x400) != 0) rbp_grab_end();    // (the DS steps once more after an early end too)
        return true;
    }
    default:
        return true;
    }
}

// ============================================================================
// The player who dies wears the DS's blood-streaked copy of their model
// (0x2072dc8, from tables 0x211da7c red / 0x211daac green - the Blood Color
// option): the same mesh, so only the texture changes. The outfit's folder
// has it as CHAR1xR.TIM / CHAR1xG.TIM (dreamcast/tools/ds/rebirth_players.py).
// It stays until the model is read again (a continue reloads the room).
// ============================================================================
void Rebirth_BloodyBody(void)
{
    extern bool Re1DcCostumePlayerFile(const char* file, char* out);
    extern void Re1DcStorePlayerBodyTexture(unsigned char* tim);
    extern unsigned char g_rebirthNoBlood;
    if (g_rebirthNoBlood) return;                       // a death with no blood (0x2072dc8 tests 0x2144cc0+0xe3)
    const int block = g_playerEntity.id & 3;
    char file[16], path[260];
    sprintf(file, "%s%c.tim", block == 1 ? "char11" : block == 3 ? "char13" : "char10", g_optBloodGreen ? 'g' : 'r');
    if (!Re1DcCostumePlayerFile(file, path)) return;
    unsigned char* tim = (unsigned char*)malloc(0x11000);          // 8 + 1036 + 65548 bytes
    if (tim == NULL) return;
    if (LoadFileBounded(path, tim, 0x11000) != 0xFFFFFFFFu && *(unsigned int*)tim == 0x10) {
        Re1DcStorePlayerBodyTexture(tim);
    }
    free(tim);
}

// ============================================================================
// The DS's gas (0x20b5550). While bit 0x3E of bank C (ours g_rebirthBank12)
// is set - room 411's alarm event sets it, the valve puzzle clears it, and
// every room change clears it (0x20af1e0, which also sets the count to
// 0x2c0 and the light to white) - a count runs down one an update. Above 0
// it fades the light from white (0x7fff) to 0x3c6c by count / 22 (0x200e408);
// from 0 the player is poisoned (status bit 2, the poison timer 0x96) and
// every 40 updates loses 2 (0x20ad71c(0xff, 2): no scaling), the count held
// between -120 and -160. A death to it keeps the plain model (bit 0 of
// 0x2144cc0+0xe3, ours g_rebirthNoBlood). The game runs it each gameplay
// update while 0x101 of the message flags are up (0x20b5728, from the
// gameplay state 0x2071844); the valve screen runs it itself (0x20d1fc0),
// and with the touch screen up the DS drains the poison there too (0x20a51b0)
// as its player's update is not running - ours still runs the PC's drain
// under the puzzle, so that is not repeated.
// The light colours the room's water, which is the gas (Rebirth_GasTint
// below). Not ported: on a death the DS also
// stops the controls at once (0x213b890+3 = 4, flags 0x1000000 / ~0x100) -
// ours dies through the PC's own fall.
// ============================================================================
extern unsigned int g_rebirthBank12[4];         // Rebirth.cpp: the DS's bank C
bool Rebirth_PuzzleShowing(void);               // RebirthPuzzle.cpp
unsigned char g_rebirthNoBlood = 0;
static short s_gasCount = 0x2c0;
static unsigned short s_gasLight = 0x7fff;

void Rebirth_GasRoomChange(void)                // 0x20af1e0
{
    s_gasCount = 0x2c0;
    s_gasLight = 0x7fff;
    g_rebirthBank12[1] &= ~(0x80000000u >> (0x3e & 31));
    g_rebirthNoBlood = 0;
}

unsigned short Rebirth_GasLight(void) { return s_gasLight; }

static unsigned short rb_blend555(unsigned int a, unsigned int b, int k)       // 0x200e408
{
    const int j = 0x20 - k;
    return (unsigned short)((((a & 0x7c00) * k + (b & 0x7c00) * j) >> 5 & 0x7c00) |
                            (((a & 0x3e0) * k + (b & 0x3e0) * j) >> 5 & 0x3e0) |
                            (((a & 0x1f) * k + (b & 0x1f) * j) >> 5 & 0x1f));
}

static void rb_gas(void)
{
    if ((g_rebirthBank12[1] & (0x80000000u >> (0x3e & 31))) == 0) return;
    if (--s_gasCount >= 1) {
        s_gasLight = rb_blend555(0x7fff, 0x3c6c, s_gasCount / 0x16);
        return;
    }
    if ((g_playerEntity.healthStatusFlags & 2) == 0) {
        g_playerEntity.healthStatusFlags |= 2;
        g_playerEntity.pad_174 = 0x96;
    }
    const unsigned int n = (unsigned short)(-s_gasCount);
    if (n % 0x28 != 0) return;
    if ((unsigned char)(n / 0x28) > 3) s_gasCount = (short)0xff88;
    g_playerEntity.health -= 2;
    if (g_playerEntity.health < 0) g_rebirthNoBlood = 1;
}

// Each gameplay update (GameLoop.cpp): not while a puzzle's screen is up -
// that is the touch screen's state, which runs it itself - nor once the
// player is falling dead or at the death screen (states 3 / 4): the DS's
// death takes the controls' flag 0x100 away, which stops it.
void Rebirth_GasUpdate(void)
{
    if (!Rebirth_Active() || Rebirth_PuzzleShowing() || (g_message_flags & 0x101) != 0x101) return;
    if (g_playerEntity.animationId == 3 || g_playerEntity.animationId == 4) return;
    rb_gas();
}

// The light's use: room 411's water (its one room object, slot 0) is the
// DS's gas, lit by this light. Poking the light on the running DS (white,
// black, each channel full, 0x3c6c, 0x4210) moves each channel of the
// water's pixels in a straight line with that channel of the light, from
// what is behind it at 0 to its full look at 31 - so its colour times
// light / 31, channel by channel (TmdRenderer.cpp's RoomObjectRender and
// flush). Nothing else in the room moved: not the player, not the console.
bool Rebirth_GasTint(int pass, int slot, float rgb[3])
{
    if (!Rebirth_Active() || pass != 0 || slot != 0 || s_gasLight == 0x7fff ||
        g_stageId != STAGE_GUARDHOUSE || g_roomId != ROOM_CONTROL_ROOM) return false;
    rgb[0] = (float)(s_gasLight & 0x1f) / 31.0f;
    rgb[1] = (float)((s_gasLight >> 5) & 0x1f) / 31.0f;
    rgb[2] = (float)((s_gasLight >> 10) & 0x1f) / 31.0f;
    return true;
}

// The valve screen's update (RebirthPuzzle.cpp, 0x20d1fc0).
void Rebirth_GasPuzzle(void)
{
    if (Rebirth_Active()) rb_gas();
}


#endif // RE1DC_DIRECT_OPENING_TEST
