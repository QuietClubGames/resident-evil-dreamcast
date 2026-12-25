// ============================================================================
// RebirthTyrant.inc - REBIRTH MODE: Deadly Silence's Tyrant (DS 0x2042d94-
// 0x2048200 and its scripted half 0x20481b8-0x2049d38; update 0x2047108,
// kinds 0x0c and 0x10 of table 0x211d024, moves em0c00 for both). Included
// at the end of Tyrant.cpp; tyrant_update hands the whole enemy to
// dstr_update while s_dstr is true (its DS moves, REBIRTH/RBTYRANT.ANM, are
// read - RebirthEnemy.cpp), so the DS's own state, behaviour, think, death
// and scene tables run and the PC routines above are left alone, but for the
// few drawing helpers named below. Research/DS_Rebirth/tyrant_diff.md lists
// every routine against its PC twin.
//
// DS body -> ours. The usual shifts: +0x90..0x93 = our 0x84..0x87, +0x94
// health, +0x96 hit_state, +0x98 blend_counter, +0xa1 animationId, +0xa2
// animation_frame_id, +0xa3 timing_control, +0xa6 move_speed_current, +0xa8
// action_ticks_counter, +0xaa / +0xac unk_c6 / unk_c8, +0xb0..0xb8
// scd_pos_x/y/z, +0xbc lookAtFlags, +0xbd / +0xbe the look-at steps, +0xbf
// scd_anim_param, +0xc0 collisionFlags, +0xc1 lookAtJointIdx, +0x176 / +0x178
// player_pos_x / _z. The Tyrant's own block at +0x17c (0x2137370) is our
// 0x16c on, byte for byte the PC's layout: +0 room hit, +1 rumble phase, +2
// hit mask, +3 look-at countdown, +8 state-word backup, +0xc, +0xd flags,
// +0x10 step word, +0x12 wander latch, +0x13 attack wait, +0x14 rocket seen,
// +0x15 rise wait, +0x16 near count, +0x17 near latch - the PC's 0x16c..0x183.
// The DS leaves +4..+7 alone, which is where ours keeps the heart's copy
// (0x170). Its +0x17a / +0x17b (the move's hit frames) and +0x194.. (the
// move's two sound frames and sounds) are the playing move's row of table
// 0x212cc58, kept as the row number in s_dstrRow.
//
// DS node numbers go through the Tyrant's own part -> node table 0x211cbe4
// (01 08 0a 0b 0c 0d 0e 0f 10 02 03 04 05 06 07 09) over the model's node
// list (EM0C00, obj1, obj10..obj15, obj2, obj16, obj3..obj9): part k is objK+1,
// so a DS part number IS our part number. Part 15 is obj16, the exposed heart,
// which no DS move turns: ours draws it as the PC draws its heart, the mesh
// past the skeleton riding part 1 (tyrant_draw_heart) - here at obj16's own
// rest place and with the DS's beat (dstr_heart_tick) instead of the PC's
// wobble. Part 8 (obj9) is the claw, grown along its length by the DS
// (dstr_claw_tick): ours scales that joint's matrix the same way.
//
// Not ported (each marked where it would be):
//  - the pad rumble (0x2042d90 with the 30-entry tables 0x212cb88 /
//    0x212cbd8 - the PC's own is a bare RET); the phase byte still ticks;
//  - every Master of Knifing branch (0x213ad48 + 4), 0x2095764, 0x2094d6c;
//  - 0x20558c0 (the DS model set-up; ours keeps the PC's model and calls the
//    PC's ResetJointTransforms) and the DS shadow's sizes (0x2091624 4.0 /
//    3.0, 0x20915f0 0x80) - ours draws the PC's shadow quad when the DS shows
//    its shadow (0x209161c);
//  - the lab Tyrant's trail (the DS makes one for both kinds; ours has the
//    PC's ribbon, which only the roof Tyrant has, and the DS's colours
//    0xffffff00 / 0xffff for the lab one were not decoded);
//  - the trail's far point (0x20900e0 with (0, 0, -claw length)): ours keeps
//    the PC's ribbon points on the claw;
//  - 0x2017f68(1, 1, ...) at the glass's shatter (the DS's crack billboards,
//    type 1, taken away): no twin found;
//  - the roof Tyrant's death music (0x20b842c(0, 0x11)) and its
//    g_message_flags &= ~0x102 behind the unidentified byte 0x2088648;
//  - the voice 0x29e at the eruption's frame 0x2d (no PC voice there);
//  - the byte 0x2143cc0 + 0xf43 the player's death sets.
// ============================================================================
#include <math.h>

bool Rebirth_PlayerDS(void);
void Rebirth_Play(int move);                                                    // 0x20adad0
int  Rebirth_Step(unsigned int mode, int blendStep);                            // 0x20adcf8
int  Rebirth_StepRoot(unsigned int mode, int blendStep, unsigned int flags);    // 0x2091014
bool RebirthTyrant_PlayerHit(void);
bool RebirthTyrant_PlayerKilled(void);

// Set by a DS Tyrant's blow or grab: the player's state 6 / 7 handlers for
// slot 0x0c are the DS's (its set-up writes them into 0x213aee4 / 0x213ae98).
bool g_rebirthTyrantHit = false;

// ---- the Tyrant's block (ENTITY + 0x16c, the DS's +0x17c) ------------------
#define DSTR_COLL    eub(ENTITY, 0x16c)    // +0: room hit
#define DSTR_RUMBLE  eub(ENTITY, 0x16d)    // +1: rumble phase 0..0x1d
#define DSTR_MASK    eub(ENTITY, 0x16e)    // +2: hit mask
#define DSTR_LOOK    eub(ENTITY, 0x16f)    // +3: look-at countdown
#define DSTR_BACKUP  eu(ENTITY, 0x174)     // +8: the state word, for the hit
#define DSTR_C       eub(ENTITY, 0x178)    // +0xc
#define DSTR_FLAGS   eub(ENTITY, 0x179)    // +0xd: 1 shadow (unread), 2 look-at, 4 hit sound, 8 dead body
#define DSTR_STEPW   ew(ENTITY, 0x17c)     // +0x10: the step word (g_tempVar)
#define DSTR_LATCH   eub(ENTITY, 0x17e)    // +0x12: the wander latch
#define DSTR_WAIT    eub(ENTITY, 0x17f)    // +0x13: attack wait
#define DSTR_ROCKET  eub(ENTITY, 0x180)    // +0x14: 0x80 = the rocket launcher seen
#define DSTR_RISE    eub(ENTITY, 0x181)    // +0x15: rise wait
#define DSTR_NEAR    eub(ENTITY, 0x182)    // +0x16: updates near the player
#define DSTR_HOT     eub(ENTITY, 0x183)    // +0x17: near too long

#define DSTR_X   (ENTITY->scaMatrixData.localMatrix.t[0])
#define DSTR_Y   (ENTITY->scaMatrixData.localMatrix.t[1])
#define DSTR_Z   (ENTITY->scaMatrixData.localMatrix.t[2])
#define DSTR_POS ((VECTOR*)ENTITY->scaMatrixData.localMatrix.t)
#define DSTR_PLAYER_POS ((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t)

// ---- the DS's globals (one Tyrant at a time, as on the DS) -----------------
static unsigned char s_dstrRow[30];        // the playing move's row of 0x212cc58 (+0x17a, +0x17b, +0x194..)
static bool s_dstrTrail = false;           // 0x2137364: the trail made (roof: the PC's ribbon)
static bool s_dstrTrailOn = false;         // its emitting state (0x2090234 1 / 3)
static unsigned char s_dstrNoColl = 0;     // 0x2137368: no collisions
static bool s_dstrShadow = true;           // the shadow's +0x2e (0x209161c)
// The DS body's colour word (+0x50, set by 0x20d95b4(e, r, g, b): five bits a
// channel, 0x10 0x10 0x10 the plain one). The DS's draw (0x20a0400) writes a
// colour that is not the plain one into every material of the model as both
// its diffuse (0x20f8630) and its emission (0x20f8558), so the model shows
// at colour / 0x10 of its usual brightness (all but the materials' ambient
// share of the lights, which was not read). The Tyrant's one use is the
// rocket death: 8, 8, 8 as it breaks up (0x2048f74), half. Ours: that share
// as the PC's own whole-model colour scale on every part (the multipliers
// TmdObjectTintSet writes, applied to the lit colour - CmdFunctions.cpp).
// Halving the lights instead was tried first and hid in a bright room: the
// lit colour is cut off at full before it reaches the screen.
extern void TmdObjectScaleSet(void* modelObj, float r, float g, float b);
static void dstr_colour(int r, int g, int b)
{
    JointStruct* joints = ENTITY->jointsStructs;
    if (joints == nullptr) return;
    for (int j = 0; j < (int)(unsigned int)ENTITY->jointCount; j++)
        TmdObjectScaleSet(joints[j].anim_object, (float)r / 16.0f, (float)g / 16.0f, (float)b / 16.0f);
}
static short s_dstrClawScale = 300;        // 0x212cb68 - written, read nowhere (the PC's claw-ghost scale)
static MATRIX* s_dstrSmoke = nullptr;      // 0x21373a0: five node matrices (the room data buffer)
static unsigned long long s_dstrRand = 0;  // 0x27e0064: the DS's generator (its start value unknown)
static struct { unsigned char state; short timer; int step; int len; } s_dstrClaw;          // 0x2137374
static struct { unsigned char state, on; short rate, count, dur, target, d[3]; int cur[3]; } s_dstrHeart;   // 0x2137380

static inline int dstr_slot(void)
{
    const int i = (int)(ENTITY - g_EnemiesList);
    return (i >= 0 && i < 30) ? i : 0;
}

// ---- tables read from arm9.bin ----------------------------------------------
// 0x212cc58: per move id (the DS's +0xa1) - the DS move (file order in
// em0c00), the trail's on / off frames (0x2137360 / 0x213736c), the hit
// window (+0x17a / +0x17b), two sound frames and their sounds.
static const unsigned char dstr_move_tbl[16][8] = {
    //  move id  on   off  lo   hi   frA  frB   (sounds below)
    {  0,  0,  0,  0,  0,  0,  0,  0 },
    {  1,  1,  0,  0,  0,  0, 25, 50 },
    {  2,  2,  0,  0,  0,  0,  3, 15 },
    { 14,  3,  1, 10,  1,  7,  4,  0 },
    {  4,  4,  5, 15,  8, 13,  7,  0 },
    {  7,  5,  4, 12,  6, 10,  2,  0 },
    { 12,  6,  0,  0,  0,  0,  0,  0 },
    {  5,  7,  8, 21, 10, 17, 12,  0 },
    {  3,  8,  0,  0,  0,  0, 17, 39 },
    {  6,  9,  4, 12,  5,  9,  7, 13 },
    { 11, 10,  0,  0,  0,  0,  0,  0 },
    { 10, 11,  7, 16,  8, 13, 10,  0 },
    {  9, 12, 18, 28,  0,  0, 40,  0 },
    { 13, 13,  0,  0,  0,  0,  0,  0 },
    {  8, 14, 83, 92,  0,  0,  0, 95 },
    { 15, 15,  0,  0,  0,  0,  0,  0 },
};
static const unsigned char dstr_move_snd[16][2] = {
    { 0, 0 }, { 0, 0 }, { 0, 0 }, { 1, 0 }, { 1, 0 }, { 1, 0 }, { 0, 0 }, { 1, 0 },
    { 6, 6 }, { 5, 1 }, { 0, 0 }, { 1, 0 }, { 1, 0 }, { 0, 0 }, { 0, 7 }, { 0, 0 },
};
// 0x212cba8: the sound of a number, lab / roof (SEQ_SE_ENEMY numbers).
static const unsigned char dstr_snd_tbl[12][2] = {
    { 169, 180 }, { 170, 181 }, { 171, 182 }, { 172, 183 }, { 173, 184 }, { 174, 185 },
    { 175, 175 }, { 176, 187 }, { 177, 177 }, { 178, 178 }, { 179, 179 }, { 186, 186 },
};
static const signed char dstr_dmg_tbl[5] = { 10, 12, 16, 12, 20 };        // 0x212cb74 (0x2048110)
static const short dstr_heart_tbl[6][3] = {                              // 0x211cc18: lab 0..2, roof 3..5
    { 3584, 3840, 3712 }, { 3584, 4352, 4864 }, { 4096, 4096, 4096 },
    { 3584, 3968, 3840 }, { 4224, 4480, 4992 }, { 4096, 4096, 4096 },
};
static const unsigned char dstr_burst_tbl[11][3] = {                      // 0x212cc14 (the PC's own eleven)
    { 24, 3, 15 }, { 24, 5, 20 }, { 24, 5, 15 }, { 25, 6, 25 }, { 25, 6, 10 }, { 25, 6, 15 },
    { 25, 6, 10 }, { 24, 3, 20 }, { 25, 6, 10 }, { 25, 6, 5 }, { 24, 3, 5 },
};
static const unsigned char dstr_smoke_parts[5] = { 2, 4, 7, 10, 12 };    // 0x212cd18
static const unsigned char dstr_puff_tbl[6][2] = {                        // 0x212cd2c (the PC's kPuffs)
    { 9, 5 }, { 9, 21 }, { 9, 21 }, { 14, 1 }, { 14, 17 }, { 14, 1 },
};

// ---- helpers ------------------------------------------------------------------

// 0x27e0064: the DS's 64-bit generator, x * 0x5d588b656c078965 + 0x269ec3,
// its high word the number.
static unsigned int dstr_rand(void)
{
    s_dstrRand = s_dstrRand * 0x5d588b656c078965ULL + 0x269ec3ULL;
    return (unsigned int)(s_dstrRand >> 32);
}

static inline void dstr_state(int s, int ignore, int behaviour, int sub)
{
    ENTITY->state = (unsigned char)s;
    ENTITY->ignore_player_flag = (unsigned char)ignore;
    ENTITY->action_behavior = (unsigned char)behaviour;
    ENTITY->action_state = (unsigned char)sub;
}

// A DS part's world matrix (0x209fbf0(0x211cbe4[part]) -> 0x27e009c). Part
// 15, the heart, is not one of our joints: the part it rides (1).
static void* dstr_part(int part)
{
    if (part == 15) part = 1;
    if (ENTITY->jointsStructs == nullptr || part >= ENTITY->jointCount) return (void*)&ENTITY->scaMatrixData.localMatrix;
    return (void*)&ENTITY->jointsStructs[part].world;
}

// 0x20b8110(0x212cba8[n * 2 + (id == 0x10)], 0) - FUN_02048144. Numbers 0-7
// are the PC Tyrant's own sounds at the same places (steps 0, swings 1, the
// killing blow 2, a blow 3, the grab 4, 6 the fall, 7 the grab's end - as
// the Hunter's port, the number is the PC's Snd_em number); 8-11 (the pod,
// the player's two blows, the rocket) have no PC twin and are the DS's own
// sounds from the disc, silent when not there. In the player's handlers
// ENTITY is the player, whose id is never 0x10 (the lab column), as on the DS.
static void dstr_snd(int n)
{
    if (n < 0 || n >= 12) return;
    if (n < 8) { Snd_em((unsigned char)n); return; }
    RebirthEnemy_Sound(dstr_snd_tbl[n][ENTITY->id == 0x10 ? 1 : 0]);
}

// 0x20abd88(k): the player's voice k - Play3DSnd(3, k, ...) as the zombie
// and dog ports play it.
static void dstr_voice(int k)
{
    Play3DSnd(3, k, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
}

// 0x20ad71c(id, n): n off the player's health (no scaling in the main game);
// true when that killed them.
static bool dstr_hurt(int n)
{
    g_playerEntity.health = (short)(g_playerEntity.health - n);
    return g_playerEntity.health < 0;
}

static inline bool dstr_player_alive(void) { return ((unsigned short)g_playerEntity.health & 0x8000) == 0; }

// The playing move's row (0x212cc58) and its hit window (+0x17a <= +0xa2 <= +0x17b).
static inline const unsigned char* dstr_row(void) { return dstr_move_tbl[s_dstrRow[dstr_slot()] & 0xf]; }
static inline bool dstr_in_window(void)
{
    const unsigned char* r = dstr_row();
    return r[4] <= ENTITY->animation_frame_id && ENTITY->animation_frame_id <= r[5];
}
#define DSTR_WIN_HI (dstr_row()[5])

// 0x2090234(trail, 1 / 3): the trail emits / stops; nothing without one.
static void dstr_trail(int mode)
{
    if (!s_dstrTrail) return;
    if (mode == 1) s_dstrTrailOn = true;
    else if (mode == 3) s_dstrTrailOn = false;
}

// 0x2047ff0(e, id, 0): the move of id (the first row when id is not in the
// table) loaded afresh (0x2055948), its row (trail frames, hit window,
// sounds), the trail stopped. Every Tyrant call passes frame 0 (read from the
// disassembly), so the frame part is not here.
static void dstr_anim(int id)
{
    int i = 0;
    while (i < 16 && dstr_move_tbl[i][1] != id) i++;
    if (i == 16) i = 0;
    RebirthEnemy_Force(dstr_move_tbl[i][0]);
    s_dstrRow[dstr_slot()] = (unsigned char)i;
    dstr_trail(3);
}
#define DSTR_ANIM() dstr_anim(ENTITY->animationId)

// The claw (part 8) scaled along its length by the DS's node scale, as the
// DS's node record +0xc: our joint's own matrix, its z column set to that
// length (the matrix rebuilt by every pose, so set, not multiplied).
static void dstr_claw_apply(void)
{
    if (ENTITY->jointsStructs == nullptr || ENTITY->jointCount <= 8) return;
    const int target = (s_dstrClaw.len << 12) / 0x580;
    short (*m)[3] = ENTITY->jointsStructs[8].transform.m;
    const int len = SquareRoot0(m[0][2] * m[0][2] + m[1][2] * m[1][2] + m[2][2] * m[2][2]);
    if (len <= 0) return;
    for (int r = 0; r < 3; r++) {
        int v = (m[r][2] * target) / len;
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        m[r][2] = (short)v;
    }
}

// 0x20478e0 / 0x20478fc / 0x204791c / 0x2047960: the claw's length block.
static void dstr_claw_reset(void) { s_dstrClaw.state = 0; s_dstrClaw.len = 0x580; }

// 0x2047970: the claw grows (8 updates, +0xb0 each, to double), holds 180,
// shrinks 120 (-0xb each) and is reset; at the end the trail stops when the
// frame is outside the move's trail frames. Then its node's scale.
static void dstr_claw_tick(void)
{
    switch (s_dstrClaw.state) {
    case 1:
        s_dstrClaw.state = 2;
        s_dstrClaw.len = 0x580;
        s_dstrClaw.timer = 8;
        s_dstrClaw.step = 0xb0;
        // falls into 2
    case 2:
        s_dstrClaw.timer--;
        s_dstrClaw.len += s_dstrClaw.step;
        if (s_dstrClaw.timer > 0) break;
        s_dstrClaw.state = 3;
        s_dstrClaw.timer = 0xb4;
        s_dstrClaw.len = 0xb00;
        // falls into 3
    case 3:
        s_dstrClaw.timer--;
        if (s_dstrClaw.timer > 0) break;
        s_dstrClaw.state = 4;
        s_dstrClaw.timer = 0x78;
        s_dstrClaw.step = 0xb;
        s_dstrClaw.len -= 0x580 % 0xb;          // the divide's remainder (0x211851c): 0
        // falls into 4
    case 4: {
        s_dstrClaw.timer--;
        s_dstrClaw.len -= s_dstrClaw.step;
        if (s_dstrClaw.timer > 0) break;
        s_dstrClaw.state = 0;
        s_dstrClaw.len = 0x580;
        const unsigned char* r = dstr_row();
        if ((r[2] != 0 || r[3] != 0) && (ENTITY->animation_frame_id < r[2] || r[3] < ENTITY->animation_frame_id))
            dstr_trail(3);
        break;
    }
    default:
        break;
    }
    dstr_claw_apply();
}

// 0x2047930: the claw's length as a factor (float len / 1408.0f).
static inline float dstr_claw_factor(void) { return (float)s_dstrClaw.len / 1408.0f; }

// 0x209fbf0(part 8) + 0x20d95c4(place, (int)(r * factor), player): the
// player within the radius of the claw on both floor axes (the sums cut to 16
// bits - the Hunter's dsh_reach).
static bool dstr_reach(float r)
{
    if (ENTITY->jointsStructs == nullptr || ENTITY->jointCount <= 8) return false;
    const int radius = (int)(r * dstr_claw_factor());
    const int* t = ENTITY->jointsStructs[8].world.t;
    const int* p = g_playerEntity.scaMatrixData.localMatrix.t;
    if ((unsigned int)(radius << 1) < ((unsigned int)(radius + (p[0] - t[0])) & 0xffffu)) return false;
    return ((unsigned int)(radius + (p[2] - t[2])) & 0xffffu) <= (unsigned int)(radius << 1);
}

// 0x2047eb0(e, mode, blend, axes): the step with the move's root motion
// (0x209109c), the row's two sounds at their frames, the claw started at the
// rise's trail frame, the claw's tick, the trail on / off at the row's frames
// and on while the claw is out, then the look-at turn when alive (0x20a840c;
// 0x20a835c puts it on its joint - ours at the draw, EntityApplyLookAtRotation).
static int dstr_step(unsigned int mode, int blend, unsigned int axes)
{
    const int done = RebirthEnemy_StepRoot(mode, blend, axes);
    const int row = s_dstrRow[dstr_slot()] & 0xf;
    const unsigned char* r = dstr_move_tbl[row];
    const unsigned char f = ENTITY->animation_frame_id;
    if (r[6] != 0 && r[6] == f) dstr_snd(dstr_move_snd[row][0]);
    if (r[7] != 0 && r[7] == f) dstr_snd(dstr_move_snd[row][1]);
    if (ENTITY->animationId == 0xc && f == r[2]) s_dstrClaw.state = 1;     // 0x204791c
    dstr_claw_tick();
    if (f == r[2]) dstr_trail(1);
    if (f == r[3]) dstr_trail(3);
    if (s_dstrClaw.state != 0) dstr_trail(1);
    if (((unsigned short)ENTITY->health & 0x8000) == 0) EntityUpdateLookAtAngles();
    return done;
}

// 0x2047b5c: the heart's rate from the health - health / 24 + 1 (roof: / 66),
// at most 8; 9 when dead.
static void dstr_heart_rate(void)
{
    if (ENTITY->health < 0) { s_dstrHeart.rate = 9; return; }
    int h = ENTITY->health / (ENTITY->id == 0x10 ? 0x42 : 0x18) + 1;
    if (h > 8) h = 8;
    s_dstrHeart.rate = (short)h;
}

// 0x2047bc8 / 0x2047bb8.
static void dstr_heart_reset(void)
{
    s_dstrHeart.state = 0;
    s_dstrHeart.on = 0;
    s_dstrHeart.rate = 0;
    s_dstrHeart.cur[0] = s_dstrHeart.cur[1] = s_dstrHeart.cur[2] = 0x1000;
}

// 0x2047bf4(target, updates): towards row `target` of 0x211cc18.
static void dstr_heart_to(int target, int dur)
{
    s_dstrHeart.target = (short)target;
    s_dstrHeart.count = 0;
    s_dstrHeart.dur = (short)dur;
    for (int k = 0; k < 3; k++) s_dstrHeart.d[k] = (short)((dstr_heart_tbl[target][k] - s_dstrHeart.cur[k]) / dur);
}

// 0x2047c94: the beat - in over rate + 1 updates (((rate - 1) * 5 + 10) / 5),
// out over 4 * rate - 2 ((rate - 1) * 20 + 10) / 5), then again; dead: to
// the rest row over 0x32 and stop. The scale goes on the heart's node: ours
// tyrant_draw_heart, through s_dstrHeartScale.
static void dstr_heart_tick(void)
{
    if (s_dstrHeart.state == 9 || s_dstrHeart.on == 0) return;
    const int base = (ENTITY->id == 0x10) ? 3 : 0;
    switch (s_dstrHeart.state) {
    case 0:
        if (s_dstrHeart.rate == 0) break;
        // falls into 1
    case 1:
        if (s_dstrHeart.rate > 8) dstr_heart_to(2 + base, 0x32);
        else dstr_heart_to(0 + base, ((s_dstrHeart.rate - 1) * 5 + 10) / 5);
        s_dstrHeart.state = 2;
        break;
    case 2:
    case 4:
        s_dstrHeart.count++;
        if (s_dstrHeart.count < s_dstrHeart.dur) {
            for (int k = 0; k < 3; k++) s_dstrHeart.cur[k] += s_dstrHeart.d[k];
        } else {
            for (int k = 0; k < 3; k++) s_dstrHeart.cur[k] = dstr_heart_tbl[s_dstrHeart.target][k];
            if (s_dstrHeart.rate > 8) s_dstrHeart.state = 9;
            else s_dstrHeart.state = (s_dstrHeart.state == 2) ? 3 : 1;
        }
        break;
    case 3:
        if (s_dstrHeart.rate > 8) dstr_heart_to(2 + base, 0x32);
        else dstr_heart_to(1 + base, ((s_dstrHeart.rate - 1) * 0x14 + 10) / 5);
        s_dstrHeart.state = 4;
        break;
    default:
        break;
    }
    s_dstrHeartScale.x = s_dstrHeart.cur[0];
    s_dstrHeartScale.y = s_dstrHeart.cur[1];
    s_dstrHeartScale.z = s_dstrHeart.cur[2];
}

// 0x1ffbe38 with the place kept: the room hit at the place, the place back.
static int dstr_room_hit(void)
{
    const int x = DSTR_X, y = DSTR_Y, z = DSTR_Z;
    const int hit = check_room_collision(DSTR_POS, *(short*)((char*)(uintptr_t)ENTITY->Sca_info + 10));
    DSTR_X = x; DSTR_Y = y; DSTR_Z = z;
    return hit;
}

// 0x1ffd214 / 0x1ffd2c4 on the player's place (the DS angle: g_rebirthDsAngle).
static inline void dstr_turn(int step) { entity_rotate_toward_target(DSTR_PLAYER_POS, (unsigned short)step); }
static inline int dstr_facing(int step) { return (short)turn_toward_target(DSTR_PLAYER_POS, (short)step); }

// The blow lands: the player in state 6 / 0xc / behaviour / 0 and the DS's
// handlers answer. Then (after any knock-back, which turns the player) the
// attacker latched, its facing turned by the bias for the side (0x20d9818):
// tyrant_latch_player_attacker.
static void dstr_blow(int behaviour)
{
    g_playerEntity.animationId = 6;
    g_playerEntity.animFrameId = 0xc;
    g_playerEntity.action_behavior = (unsigned char)behaviour;
    g_playerEntity.action_state = 0;
    g_rebirthTyrantHit = true;
}

// ============================================================================
// The behaviours (state 1, table 0x211cc3c, no skew: the PC's 0x004ba310)
// ============================================================================

// 0x2046708 - 0 (PC tyrant_behavior_pause). DS: the step loops with root
// motion (1, 0x80, 5).
static void dstr_pause(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->animationId = 0;
        ENTITY->action_ticks_counter = 0x3c;
        ENTITY->blend_counter = 0x1f;
        DSTR_ANIM();
    } else if (ENTITY->action_state != 1) {
        return;
    }
    dstr_step(1, 0x80, 5);
    const short t = (short)ENTITY->action_ticks_counter;
    ENTITY->action_ticks_counter = (unsigned short)(t - 1);
    if (t == 0) dstr_state(ENTITY->state, 0, 1, 0);
}

// 0x20465f0 - 1 (PC tyrant_behavior_walk). DS: the wander turn the PC's; the
// step loops with root motion (1, 0x200, 5) - no add-speed, no root-motion
// extractor; the steps are the row's (frames 25 and 50); +0xa6 = 0x3c unread.
static void dstr_walk(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 1;
        ENTITY->move_speed_current = 0x3c;
        DSTR_ANIM();
    } else if (ENTITY->action_state != 1) {
        return;
    }
    g_playerPosScratch.x = ENTITY->player_pos_x;
    g_playerPosScratch.y = 0;
    g_playerPosScratch.z = ENTITY->player_pos_z;
    entity_update_wander_turn((unsigned int)(unsigned short)DSTR_STEPW, &DSTR_COLL, &DSTR_LATCH, 0x28, 0x28);
    if (DSTR_HOT != 0) {
        DSTR_HOT--;
        entity_update_wander_turn((unsigned int)(unsigned short)DSTR_STEPW, &DSTR_COLL, &DSTR_LATCH, 0x28, 0x28);
    }
    dstr_step(1, 0x200, 5);
}

// 0x20461f8 - 3, the swipe (PC tyrant_behavior_claw_swipe). DS: the claw's
// reach 1300 x the claw factor; the blow hurts at once (10); a player under 6
// and turned away is grabbed there and then (behaviour 7, health 1, sound 4),
// else the hit sound once and the voice; the sound and trail are the row's.
static void dstr_swipe(void)
{
    switch (ENTITY->action_state) {
    case 0:
        DSTR_FLAGS &= 0xfb;
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 5;
        ENTITY->move_speed_current = 200;
        DSTR_ANIM();
        DSTR_WAIT = 10;
        DSTR_NEAR = (unsigned char)(DSTR_NEAR + 0x14);
        // falls into 1
    case 1:
        if (dstr_step(0, 0x200, 5) != 0) ENTITY->action_state = 3;
        if (ENTITY->move_speed_current != 0) {
            dstr_turn(0x10);
            if (DSTR_HOT != 0) dstr_turn(0x10);
        }
        if (dstr_in_window() && dstr_reach(1300.0f) && dstr_player_alive()) {
            ENTITY->action_state = 2;
            tyrant_load_fx_anchor(800);
            Effect_CreateBillboard(0, 3, 0, dstr_part(8), &g_playerPosScratch, 0);
            dstr_blow(1);
            tyrant_latch_player_attacker(0);
            DSTR_MASK |= 1;
            dstr_hurt(dstr_dmg_tbl[0]);
            if (g_playerEntity.health < 6 && (char)is_facing_toward_entity(&g_playerEntity) == 0) {
                dstr_state(1, 1, 7, 0);
                dstr_snd(4);
                g_playerEntity.health = 1;                  // 0x20ad70c(1)
                ENTITY->move_speed_current = 0;
            } else {
                if ((DSTR_FLAGS & 4) == 0) {
                    dstr_snd(2);
                    DSTR_FLAGS |= 4;
                }
                dstr_voice(1);
            }
        }
        break;
    case 2:
        if (dstr_step(0, 0x200, 5) != 0) ENTITY->action_state = 3;
        break;
    case 3:
        dstr_state(1, 0, 1, 0);
        DSTR_MASK &= 0x74;
        break;
    }
    ENTITY->move_speed_current = (unsigned short)(ENTITY->move_speed_current + ENTITY->animation_frame_id * -5);
    if ((short)ENTITY->move_speed_current < 0) ENTITY->move_speed_current = 0;
    RebirthEnemy_AddSpeed(0);
}

// 0x2045cb0 - 4, the slash (PC tyrant_behavior_claw_slash). DS: reach 1500;
// the knock-back for the roof Tyrant while 12 would not kill (the PC: health
// over 12 / 18 by play-through); the damage at the window's last frame; a
// killing slash rolls into the backhand at frame 0x11 as the PC's.
static void dstr_slash(void)
{
    switch (ENTITY->action_state) {
    case 0:
        DSTR_FLAGS &= 0xfb;
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 4;
        DSTR_ANIM();
        DSTR_WAIT = 0xf;
        break;
    case 1:
    case 2:
        break;
    case 3: {
        dstr_state(1, 0, 1, 0);
        tyrant_player_distance();
        if (ENTITY->id == 0x10 && g_playerDisplacement > 0x1388 && (DSTR_MASK & 2) != 0 && (dstr_rand() & 1) != 0)
            dstr_state(1, 1, 10, 0);
        DSTR_MASK &= 0x75;
        return;
    }
    default:
        return;
    }
    if (dstr_step(0, 0x200, 5) != 0) ENTITY->action_state = 3;
    dstr_turn(8);
    if (DSTR_HOT != 0) dstr_turn(0x28);
    if (dstr_in_window() && ENTITY->action_state == 1 && dstr_reach(1500.0f) && dstr_player_alive()) {
        ENTITY->action_state = 2;
        dstr_voice(0);
        dstr_blow(1);
        if (ENTITY->id == 0x10 && g_playerEntity.health - dstr_dmg_tbl[1] > 0) {
            tyrant_set_player_knockback((short)0xc00, 0);   // 0xc00 base, no +1 on dx == 0
            DSTR_RISE = 0xd2;
        }
        tyrant_latch_player_attacker(0x400);
        DSTR_MASK |= 2;
        if ((DSTR_FLAGS & 4) == 0) DSTR_FLAGS |= 4;
    }
    if (ENTITY->animation_frame_id == DSTR_WIN_HI && (DSTR_MASK & 2) != 0) {
        dstr_hurt(dstr_dmg_tbl[1]);
        if (dstr_player_alive()) {
            dstr_snd(3);
        } else {
            g_playerEntity.health = 1;
            DSTR_MASK |= 0x80;
            dstr_snd(2);
        }
    }
    if ((DSTR_MASK & 0x82) == 0x82 && ENTITY->animation_frame_id == 0x11) {
        ENTITY->action_behavior = 6;
        ENTITY->action_state = 0;
        dstr_turn(0x20);
    }
}

// 0x2045824 - 5, the thrust (PC tyrant_behavior_claw_thrust). DS: reach
// 1500; the half turn at frame 0x17 (the PC: at the move's end); no
// root-motion extractor - the step's root motion carries it.
static void dstr_thrust(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 7;
        DSTR_ANIM();
        DSTR_WAIT = 0xf;
        break;
    case 1:
    case 2:
        break;
    case 3:
        dstr_state(1, 0, 1, 0);
        tyrant_player_distance();
        if (ENTITY->id == 0x10 && g_playerDisplacement > 0x1388 && (DSTR_MASK & 4) != 0 && (dstr_rand() & 1) != 0)
            dstr_state(1, 1, 10, 0);
        DSTR_MASK &= 0xfb;
        return;
    default:
        return;
    }
    if (dstr_step(0, 0x200, 5) != 0) ENTITY->action_state = 3;
    if (ENTITY->animation_frame_id == 0x17) ENTITY->angle = (short)(ENTITY->angle + 0x800);
    if (dstr_in_window() && ENTITY->action_state == 1 && dstr_reach(1500.0f) && dstr_player_alive()) {
        ENTITY->action_state = 2;
        dstr_voice(1);
        dstr_blow(1);
        if (g_playerEntity.health - dstr_dmg_tbl[2] > 0) tyrant_set_player_knockback(0x400, 1);
        DSTR_RISE = 0xd2;
        tyrant_latch_player_attacker(0x400);
        DSTR_MASK |= 4;
    }
    if (ENTITY->animation_frame_id == DSTR_WIN_HI && (DSTR_MASK & 4) != 0)
        dstr_snd(dstr_hurt(dstr_dmg_tbl[2]) ? 2 : 3);
}

// 0x204548c - 6, the backhand (PC tyrant_behavior_backhand). DS: reach 1200;
// a killing backhand leaves the player on 1; at frame 0xc a weak, held player
// is swiped (behaviour 3 - the PC: the grab).
static void dstr_backhand(void)
{
    switch (ENTITY->action_state) {
    case 0:
        DSTR_FLAGS &= 0xfb;
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 3;
        ENTITY->move_speed_current = 300;
        DSTR_ANIM();
        dstr_turn(0x30);
        break;
    case 1:
    case 2:
        break;
    case 3:
        dstr_state(1, 0, 1, 0);
        DSTR_MASK &= 0x75;
        // falls through
    default:
        RebirthEnemy_AddSpeed(0);
        return;
    }
    if (dstr_step(0, 0x200, 5) != 0) ENTITY->action_state = 3;
    if (dstr_in_window() && ENTITY->action_state == 1 && dstr_reach(1200.0f) && dstr_player_alive()) {
        ENTITY->action_state = 2;
        dstr_voice(0);
        dstr_blow(0);
        tyrant_latch_player_attacker(-0x400);
        DSTR_MASK |= 8;
        if ((DSTR_FLAGS & 4) == 0) {
            dstr_snd(2);
            DSTR_FLAGS |= 4;
        }
    }
    if (ENTITY->animation_frame_id == DSTR_WIN_HI && (DSTR_MASK & 8) != 0) {
        dstr_hurt(dstr_dmg_tbl[3]);
        if (!dstr_player_alive() && (DSTR_MASK & 0x82) == 0x82) g_playerEntity.health = 1;
    }
    ENTITY->move_speed_current = (unsigned short)(ENTITY->move_speed_current + ENTITY->animation_frame_id * -3);
    if ((short)ENTITY->move_speed_current < 0) ENTITY->move_speed_current = 0;
    if ((DSTR_MASK & 0x8a) == 0x8a && ENTITY->animation_frame_id == 0xc &&
        g_playerEntity.isBeingAttackedFlag != 0 && g_playerEntity.health < 0x10) {
        dstr_turn(0x20);
        ENTITY->action_behavior = 3;
        ENTITY->action_state = 0;
    }
    RebirthEnemy_AddSpeed(0);
}

// 0x20451b0 - 7, the grab (PC tyrant_behavior_impale). DS: the player put
// 0x759 ahead of it, facing it, in state 7 (RebirthTyrant_PlayerKilled);
// blood at the claw at frames 5 and 0x5c and every seventh frame below 0x61;
// no add-speed.
static void dstr_impale(void)
{
    switch (ENTITY->action_state) {
    case 0: {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 0xe;
        ENTITY->move_speed_current = 200;
        DSTR_ANIM();
        dstr_step(0, 0x200, 5);
        ENTITY->hit_state = 1;
        ENTITY->status_flags |= 2;
        g_playerEntity.directionAngle = (short)((ENTITY->angle + 0x800) & 0xfff);     // 0x2090b0c
        // 0x1ff8020 + 0x1ff829c: the facing's turn on (0x759, 0, 0)
        g_playerEntity.scaMatrixData.localMatrix.t[0] = DSTR_X + (RebirthEnemy_Cos(ENTITY->angle) * 0x759) / 0x1000;
        g_playerEntity.scaMatrixData.localMatrix.t[1] = DSTR_Y;
        g_playerEntity.scaMatrixData.localMatrix.t[2] = DSTR_Z + (-RebirthEnemy_Sin(ENTITY->angle) * 0x759) / 0x1000;
        g_playerEntity.animationId = 7;
        g_playerEntity.animFrameId = 0xc;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 0;
        g_playerEntity.unk_b8 = (unsigned int)(uintptr_t)ENTITY;
        g_rebirthTyrantHit = true;
        break;
    }
    case 1: {
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + dstr_step(0, 0x200, 5));
        const unsigned char f = ENTITY->animation_frame_id;
        if (f == 5 || f == 0x5c) {
            tyrant_load_fx_anchor(-800);
            Effect_CreateBillboard(0, 3, 0, dstr_part(8), &g_playerPosScratch, 0);
        }
        if (f < 0x61 && f % 7 == 0) {
            tyrant_load_fx_anchor(-800);
            Effect_CreateBillboard(0, 0, 0, dstr_part(8), &g_playerPosScratch, 0);
        }
        if (ENTITY->move_speed_current != 0) dstr_turn(0x10);
        break;
    }
    case 2:
        ENTITY->ignore_player_flag = 0;
        ENTITY->action_behavior = 1;
        ENTITY->action_state = 0;
        DSTR_MASK &= 0xf8;
        ENTITY->status_flags &= 0xfd;
        break;
    }
}

// 0x2044c64 - 8, the charge (PC tyrant_behavior_charge). DS: the run ends
// within 5000 and in the 0x80 cone, or out of the 900 one, or at a wall;
// reach 1800; 20 off; the two puffs off the claw at frames 7-9.
static void dstr_charge(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = (unsigned char)(ENTITY->animation_frame_id >> 1);
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 2;
        DSTR_ANIM();
        ENTITY->move_speed_current = (Flg_ck((int)g_SysFlags, 0x1e) == 0) ? 400 : 300;
        DSTR_WAIT = 0xf;
        // falls into 1
    case 1:
        dstr_turn(Flg_ck((int)g_SysFlags, 0x1e) == 0 ? 0x20 : 0x30);
        dstr_step(1, 0x200, 5);
        tyrant_player_distance();
        if ((g_playerDisplacement < 0x1388 && dstr_facing(0x80) == 0) || dstr_facing(900) != 0)
            ENTITY->action_state = 2;
        g_playerDisplacement = dstr_room_hit();
        if (g_playerDisplacement != 0) ENTITY->action_state = 2;
        goto add_speed;
    case 2:
        ENTITY->action_state = 3;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 9;
        ENTITY->move_speed_current = (unsigned short)((short)ENTITY->move_speed_current / 2);
        DSTR_ANIM();
        break;
    case 3:
    case 4:
        break;
    case 5:
        dstr_state(1, 0, 1, 0);
        DSTR_MASK &= 0xf7;
        // falls through
    default:
        goto add_speed;
    }
    if (dstr_step(0, 0x200, 5) != 0) ENTITY->action_state = 5;
    if (dstr_in_window() && ENTITY->action_state == 3 && dstr_reach(1800.0f) && dstr_player_alive()) {
        ENTITY->action_state = 4;
        dstr_voice(1);
        dstr_blow(0);
        tyrant_latch_player_attacker(-0x400);
        DSTR_MASK |= 8;
        DSTR_RISE = 0xd2;
    }
    if (ENTITY->animation_frame_id == DSTR_WIN_HI && (DSTR_MASK & 8) != 0) {
        dstr_hurt(dstr_dmg_tbl[4]);
        dstr_snd(2);
    }
    if (6 < ENTITY->animation_frame_id && ENTITY->animation_frame_id < 10) {
        tyrant_load_fx_anchor(-1000);
        Effect_CreateBillboard(0x11, 4, 0, dstr_part(8), &g_playerPosScratch, 0);
        g_playerPosScratch.y = -900;
        Effect_CreateBillboard(0x11, 4, 0, dstr_part(8), &g_playerPosScratch, 0);
    }
    ENTITY->move_speed_current = (unsigned short)(ENTITY->move_speed_current - ENTITY->animation_frame_id);
    if ((short)ENTITY->move_speed_current < 0) ENTITY->move_speed_current = 0;
add_speed:
    if (ENTITY->action_state != 1) RebirthEnemy_AddSpeed(0);
}

// 0x20444a4 - 9, the eruption (PC tyrant_behavior_erupt). DS: the body put
// at (-0x361, +0x1104, +0xb96) from its place and risen by the move's root
// motion (axes 7) - no fixed lifts; the generator seeded with 0xb23 as the
// PC's srand; the debris's heights from the body's own; the voice 0x177 (the
// PC's 0x2d at the same place; the PC's sound 0x1c has no DS call); the shadow
// back at frame 0x36.
static void dstr_erupt(void)
{
    // 0x1ff84ac(angle, matrix): the facing into the body's matrix, the debris's frame
    RotMatrix(reinterpret_cast<SVECTOR*>(&ENTITY->position.pad), &ENTITY->scaMatrixData.localMatrix);
    switch (ENTITY->action_state) {
    case 0:
        DSTR_X -= 0x361;
        DSTR_Y += 0x1104;
        DSTR_Z += 0xb96;
        ENTITY->action_state = 1;
        s_dstrShadow = false;                               // 0x209161c(shadow, 0); +7 = part 0's node
        ENTITY->action_ticks_counter = 0x3c;
        play_sound_and_voice_effect(1, 0x2d);               // 0x20b6820(0x177)
        g_main_state_flags |= MSF_VOICE_PLAYING;
        s_dstrRand = 0xb23;
        // falls into 1
    case 1: {
        ENTITY->action_ticks_counter = (unsigned short)(ENTITY->action_ticks_counter - 1);
        const short t = (short)ENTITY->action_ticks_counter;
        if (t == 0) { ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1); break; }
        void* root = &ENTITY->scaMatrixData.localMatrix;     // 0x201839c: the model's root node
        if (0x19 < t && t < 0x21 && (t & 1) == 0) {
            for (int i = 0; i < 11; i++) {
                g_playerPosScratch.x = (int)(dstr_rand() & 0x7ff) - 4500;
                g_playerPosScratch.y = -DSTR_Y - (int)(dstr_rand() & 0x1ff);
                g_playerPosScratch.z = -(int)(dstr_rand() & 0x7ff);
                const short rot = (short)(dstr_rand() & 0xfff);
                Effect_CreateBillboard(dstr_burst_tbl[i][0], dstr_burst_tbl[i][1], rot, root, &g_playerPosScratch, (char)dstr_burst_tbl[i][2]);
            }
        }
        if (0x25 < t && t < 0x37) {
            if ((t & 1) != 0) {
                g_playerPosScratch.x = (int)(dstr_rand() & 0xfff) - 3000;
                g_playerPosScratch.y = -DSTR_Y - (int)(dstr_rand() & 0x1ff);
                g_playerPosScratch.z = (int)(dstr_rand() & 0x7ff);
                Effect_CreateBillboard(9, 5, 0, root, &g_playerPosScratch, 0x1e);
            }
            g_playerPosScratch.x = (int)(dstr_rand() & 0xfff) - 3000;
            g_playerPosScratch.y = -DSTR_Y - (int)(dstr_rand() & 0x1ff);
            g_playerPosScratch.z = -(int)(dstr_rand() & 0x7ff);
            Effect_CreateBillboard(9, 5, 0, root, &g_playerPosScratch, 0x1e);
        }
        break;
    }
    case 2:
        dstr_step(0, 0x200, 7);
        if (ENTITY->animation_frame_id == 0x21) {
            ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1);
            ENTITY->action_ticks_counter = 1;
        }
        break;
    case 3: {
        ENTITY->action_ticks_counter = (unsigned short)(ENTITY->action_ticks_counter - 1);
        if ((short)ENTITY->action_ticks_counter >= 1) break;
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + dstr_step(0, 0x200, 7));
        // frame 0x2d: 0x20b6820(0x29e), a voice the PC has no twin for - not ported
        const unsigned char f = ENTITY->animation_frame_id;
        if (0x23 < f && f < 0x5a && (f & 3) == 0) {
            for (int k = 0; k < 2; k++) {
                const int part = (int)(dstr_rand() & 0xf);
                g_playerPosScratch.x = 0;
                g_playerPosScratch.y = -(int)(dstr_rand() & 0x1ff);
                g_playerPosScratch.z = 0;
                Effect_CreateBillboard(9, 1, 0, dstr_part(part), &g_playerPosScratch, 0x14);
            }
        }
        if (ENTITY->animation_frame_id == 0x36) {
            DSTR_FLAGS |= 1;
            s_dstrShadow = true;                            // +7 = 0; 0x209161c(shadow, 1)
        }
        break;
    }
    case 4:
        ENTITY->ignore_player_flag = 0;
        ENTITY->action_behavior = 1;
        ENTITY->action_state = 0;
        DSTR_FLAGS |= 2;
        DSTR_Y = 0;
        s_dstrNoColl = 0;
        break;
    }
}

// 0x2043c7c - 10, the rush (PC tyrant_behavior_rush). DS: the run (loop,
// 0x80 turn) gives up within 6000 in the 0x200 cone, at a wall or after 60
// updates, then the rise if it has waited (10 / 2); the swing (move id 0xb)
// reaches 1200; 20 off; the knock-back while 20 would not kill.
static void dstr_rush(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = (unsigned char)(ENTITY->animation_frame_id >> 1);
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 2;
        ENTITY->action_ticks_counter = 0x3c;
        DSTR_ANIM();
        ENTITY->move_speed_current = (Flg_ck((int)g_SysFlags, 0x1e) == 0) ? 400 : 300;
        DSTR_WAIT = 0xd;
        // falls into 1
    case 1: {
        dstr_turn(0x80);
        dstr_step(1, 0x200, 5);
        tyrant_player_distance();
        if (g_playerDisplacement < 0x1770 && dstr_facing(0x200) == 0) {
            dstr_state(1, 0, 1, 0);
            if (DSTR_RISE == 0) dstr_state(1, 1, 10, 2);
            DSTR_RISE = 0xd2;
        }
        g_playerDisplacement = dstr_room_hit();
        if (ENTITY->action_ticks_counter != 0) ENTITY->action_ticks_counter--;
        if (g_playerDisplacement != 0 || ENTITY->action_ticks_counter == 0) {
            dstr_state(1, 0, 1, 0);
            if (DSTR_RISE == 0) dstr_state(1, 1, 10, 2);
            DSTR_RISE = 0xd2;
        }
        goto add_speed;
    }
    case 2:
        DSTR_FLAGS &= 0xfb;
        ENTITY->action_state = 3;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 0xb;
        DSTR_ANIM();
        DSTR_WAIT = 0xf;
        break;
    case 3:
    case 4:
        break;
    case 5:
        s_dstrClawScale = 3000;                             // 0x212cb68 = 0x212cb6c
        dstr_state(1, 0, 1, 0);
        if (ENTITY->id == 0x10 && (DSTR_MASK & 2) != 0 && (dstr_rand() & 1) != 0) {
            dstr_state(1, 1, 10, 0);
            dstr_state(1, 1, 5, 0);
        }
        DSTR_MASK &= 0x75;
        // falls through
    default:
        goto add_speed;
    }
    if (dstr_step(0, 0x400, 5) != 0) ENTITY->action_state = 5;
    dstr_turn(8);
    if (ENTITY->animation_frame_id < 3) ENTITY->move_speed_current = (unsigned short)(ENTITY->move_speed_current + 0x1e);
    if (dstr_in_window() && ENTITY->action_state == 3 && dstr_reach(1200.0f) && dstr_player_alive()) {
        ENTITY->action_state = 4;
        dstr_voice(1);
        dstr_blow(1);
        if (g_playerEntity.health - dstr_dmg_tbl[4] > 0) tyrant_set_player_knockback(0x400, 1);
        tyrant_latch_player_attacker(0x400);
        DSTR_MASK |= 2;
        if ((DSTR_FLAGS & 4) == 0) DSTR_FLAGS |= 4;
    }
    if (s_dstrClawScale > 5000 && ENTITY->animation_frame_id > 0x12) s_dstrClawScale = (short)(s_dstrClawScale - 800);
    if (ENTITY->animation_frame_id == DSTR_WIN_HI && (DSTR_MASK & 2) != 0) {
        dstr_hurt(dstr_dmg_tbl[4]);
        if (dstr_player_alive()) {
            dstr_snd(3);
        } else {
            g_playerEntity.health = 1;
            DSTR_MASK |= 0x80;
            dstr_snd(2);
        }
    }
    if ((DSTR_MASK & 2) == 0 && ENTITY->animation_frame_id < 0x11) dstr_turn(0x40);
    if (ENTITY->move_speed_current != 0 && ENTITY->animation_frame_id > 8) {
        ENTITY->move_speed_current = (unsigned short)(ENTITY->move_speed_current - ENTITY->animation_frame_id);
        if ((short)ENTITY->move_speed_current < 0) ENTITY->move_speed_current = 0;
    }
add_speed:
    if (ENTITY->action_state != 1) RebirthEnemy_AddSpeed(0);
}

// 0x2043b94 - 11, the rise (PC tyrant_behavior_rise). DS: the claw's growth
// is the row's (frame 0x12, dstr_step); the 0x212cb68 count is the PC's
// unread claw-ghost one; root motion (0, 0x80, 5); then the rush.
static void dstr_rise(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0x1f;
        ENTITY->animationId = 0xc;
        DSTR_ANIM();
    }
    if (ENTITY->animation_frame_id > 0x28 && s_dstrClawScale < 0x2328) s_dstrClawScale = (short)(s_dstrClawScale + 1000);
    if (dstr_step(0, 0x80, 5) != 0) dstr_state(1, 1, 10, 0);
}

static void dstr_ret(void)              // 0x20465ec / 0x2046e58 / 0x2047104
{
}

// ============================================================================
// The two thinks (0x211cbc8 by (id >> 2) - 3) and the state routines
// ============================================================================

// 0x2046b0c (PC tyrant_think_lab). DS: no +4 (the PC's grab of a weak player
// turned away - the DS swipe grabs instead), and no return after the hot slash.
static void dstr_think_lab(void)
{
    if (DSTR_WAIT != 0) DSTR_WAIT--;
    DSTR_RISE = 0;
    if (DSTR_WAIT != 0) return;
    if (g_playerDisplacement < 0xa8c && dstr_facing(0x340) == 0) dstr_state(1, 1, 4, 0);
    if (DSTR_HOT == 0 || g_playerDisplacement >= 0xa8c || dstr_facing(0x340) != 0) {
        if (g_playerDisplacement < 2000 && dstr_facing(0x200) == 0) dstr_state(1, 1, 3, 0);
    } else {
        dstr_state(1, 1, 4, 0);
        DSTR_MASK |= 0x80;
    }
}

// 0x20467dc (PC tyrant_think_roof). DS: no +4 on the swipe; the player's
// weapon (0x2143cc0 + 0xf4e) is our equippedWeaponId.
static void dstr_think_roof(void)
{
    if (DSTR_WAIT != 0) DSTR_WAIT--;
    if (g_playerEntity.equippedWeaponId == 10) DSTR_ROCKET |= 0x80;
    if (DSTR_RISE != 0) DSTR_RISE--;
    if (DSTR_WAIT == 0) {
        if (g_playerDisplacement > 0x2ee0 && dstr_facing(0x40) == 0) dstr_state(1, 1, 8, 0);
        if (DSTR_HOT != 0 && g_playerDisplacement < 0xa8c && dstr_facing(0x340) == 0) {
            dstr_state(1, 1, 4, 0);
            DSTR_MASK |= 0x80;
            return;
        }
        if (g_playerDisplacement < 0xa8c && dstr_facing(0x340) == 0) dstr_state(1, 1, 4, 0);
        if (g_playerDisplacement < 2000 && dstr_facing(0x200) == 0) dstr_state(1, 1, 3, 0);
        if (g_playerDisplacement < 0x1b58 && dstr_facing(0x4c8) != 0) dstr_state(1, 1, 5, 0);
        if (DSTR_RISE == 0) dstr_state(1, 1, 0xb, 0);
    }
    if (Flg_ck((int)g_SysFlags, 0x1e) != 0 && g_playerDisplacement < 0xa8c && dstr_facing(0x200) == 0)
        dstr_state(1, 1, 7, 0);
}

// 0x2046c9c (PC tyrant_think): SAME.
static void dstr_think(void)
{
    if (!dstr_player_alive()) { dstr_state(1, 1, 0, 0); return; }
    if (ENTITY->health < 0x3c) DSTR_MASK |= 0x80;
    tyrant_player_distance();
    if (g_playerDisplacement < 4000) {
        DSTR_NEAR++;
        if (DSTR_NEAR > 0x78) {
            DSTR_HOT = 0x3c;
            DSTR_MASK |= 0x80;
        }
    } else {
        DSTR_NEAR = 0;
    }
    if (ENTITY->id == 0x10) dstr_think_roof();
    else dstr_think_lab();
}

static void (*const dstr_behaviours[12])(void) = {                // 0x211cc3c
    dstr_pause, dstr_walk, dstr_ret, dstr_swipe, dstr_slash, dstr_thrust,
    dstr_backhand, dstr_impale, dstr_charge, dstr_erupt, dstr_rush, dstr_rise
};

// 0x2046de0 (PC tyrant_act): SAME but the table has no skew.
static void dstr_act(void)
{
    g_animFrameIdSave = (unsigned int)entity_pathfind_update();
    zone_path_find(g_playerEntity.scaMatrixData.localMatrix.t[0], g_playerEntity.scaMatrixData.localMatrix.t[2],
                   reinterpret_cast<int*>(&ENTITY->player_pos_x), reinterpret_cast<int*>(&ENTITY->player_pos_z));
    if (ENTITY->action_behavior < 12) dstr_behaviours[ENTITY->action_behavior]();
}

// 0x204702c - state 1 (PC tyrant_state1): SAME.
static void dstr_state1(void)
{
    ENTITY->status_flags &= 0x1f;
    ENTITY->status_flags |= 0x40;
    entity_check_visual_range(4000);
    entity_check_alert_range(4000);
    if (ENTITY->ignore_player_flag == 0) dstr_think();
    else if (ENTITY->ignore_player_flag != 1) return;
    dstr_act();
}

// 0x2046ef0 - state 2, a hit (PC tyrant_state_hit). DS: the facing put into
// the body's matrix first (0x1ff8020), and the blood's group is the angle to
// the player & 7 with no turn (the DS's registers: 0x20182bc(e, 0, angle &
// 0xff, 0, ...) - the PC passes the angle as the turn).
static void dstr_state_hit(void)
{
    if (ENTITY->ignore_player_flag != 0) return;
    eu(ENTITY, 0x84) = DSTR_BACKUP;
    if (DSTR_LOOK == 0) DSTR_LOOK = 8;
    if (DSTR_RISE != 0) DSTR_RISE = 0xd2;
    tyrant_load_fx_anchor(-2100);
    RotMatrix(reinterpret_cast<SVECTOR*>(&ENTITY->position.pad), &ENTITY->scaMatrixData.localMatrix);
    const unsigned short yaw = getAngleTowardsTarget(g_playerEntity.scaMatrixData.localMatrix.t[0],
                                                     g_playerEntity.scaMatrixData.localMatrix.t[2]);
    player_distance_z = (int)(short)yaw;
    Effect_CreateBillboard(0, (unsigned char)(yaw & 7), 0, &ENTITY->scaMatrixData.localMatrix, &g_playerPosScratch, 0);
}

// 0x2043a18 - state 3 behaviour 0, the death (PC tyrant_behavior_restrained).
// DS: status |= 10 at the start too; the health to -1 only when it is not
// below 0; the step (0, 0x100, 5); the trail freed at its end; the fall's
// sounds both the row's (frames 0x11 / 0x27) and its own at the same frames.
// Kept from ours: room 15's first Tyrant down (Battle Mode; never in Rebirth).
static void dstr_death(void)
{
    const unsigned char sub = ENTITY->action_state;
    if (sub == 0) {
        ENTITY->status_flags |= 10;
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0xf;
        ENTITY->animationId = 8;
        if (ENTITY->health >= 0) ENTITY->health = -1;
        DSTR_ANIM();
        Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
    } else if (sub != 1) {
        if (sub == 2) {
            ENTITY->status_flags |= 10;
            Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
            Re1DcFirstTyrantDown();
        }
        return;
    }
    if (dstr_step(0, 0x100, 5) != 0) {
        ENTITY->action_state++;
        s_dstrTrail = false;                                // 0x2090450
        s_dstrTrailOn = false;
    }
    if (ENTITY->animation_frame_id == 0x11) dstr_snd(6);
    if (ENTITY->animation_frame_id == 0x27) dstr_snd(6);
}

// 0x20438c4 - state 3 behaviour 1, the roof Tyrant down (PC
// tyrant_behavior_yield_to_scd). DS: move id 10 stepped once, the look-at and
// trail off, health 1, the claw reset, then state 8 behaviour 0 sub 1. Its
// music and the message bits behind 0x2088648 are not ported.
static void dstr_yield(void)
{
    Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
    ENTITY->behavior_flags |= 0x40;
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control = 0;
    ENTITY->animationId = 10;
    ENTITY->blend_counter = 0;
    ENTITY->move_speed_current = 0;
    DSTR_FLAGS &= 0xfd;
    ENTITY->lookAtFlags = 0;
    s_dstrTrail = false;
    s_dstrTrailOn = false;
    ENTITY->health = 1;
    dstr_claw_reset();
    DSTR_ANIM();
    dstr_step(0, 0x1000, 5);
    dstr_state(8, 0, 0, 1);
}

// 0x2046e5c - state 3 (PC tyrant_state_forced): SAME.
static void dstr_state_forced(void)
{
    if (ENTITY->ignore_player_flag == 0) {
        dstr_state(3, 1, 0, 0);
        if (ENTITY->id == 0x10) ENTITY->action_behavior = 1;
    }
    if (ENTITY->action_behavior == 0) dstr_death();
    else if (ENTITY->action_behavior == 1) dstr_yield();
}

// ============================================================================
// State 8: the scene's behaviours (0x2049c98, table 0x211cc6c - the state-1
// table's [12] on, as the PC's 0x004c10c8 overlaps). Flag bank 11
// (0x213db04, which the DS's own scripts wait on and ours always reads set)
// is written as the PC writes it: g_SysFlags, which our room scripts read.
// ============================================================================
static Entity* s_dstrVictim = nullptr;                     // 0x213739c

static void dstr_scd_done(void) { Flg_on((int)g_SysFlags, ENTITY->scd_anim_param); }

// 0x2049c18 - 0, hold (PC em_scd_behavior_idle). DS: the step loops (1, 0x80, 7).
static void dstr_scd_idle(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->animationId = 0;
        ENTITY->blend_counter = 0x1f;
        DSTR_ANIM();
    }
    dstr_step(1, 0x80, 7);
}

// 0x2049a68 - 2, walk to the point (PC em_scd_behavior_walk_to). DS: the
// step every second (or every) update loops with root motion (1, 0x80, 7) -
// no extractor, no add-speed, the steps are the row's.
static void dstr_scd_walk(void)
{
    const char sub = (char)ENTITY->action_state;
    if (sub == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0x1f;
        ENTITY->animationId = 1;
        DSTR_ANIM();
        ENTITY->action_ticks_counter = ((ENTITY->behavior_flags & 1) == 0) ? 2 : 1;
    } else if (sub != 1) {
        if (sub != 2) return;
        dstr_scd_done();
        if ((ENTITY->collisionFlags & 0x80) == 0) {
            ENTITY->action_behavior = 0;
            ENTITY->action_state = 0;
        } else {
            ENTITY->action_state = 1;
        }
        return;
    }
    g_playerPosScratch.x = (int)ENTITY->unk_c6;
    g_playerPosScratch.y = 0;
    g_playerPosScratch.z = (int)ENTITY->unk_c8;
    entity_rotate_toward_target(&g_playerPosScratch, 0x28);
    ENTITY->action_ticks_counter = (unsigned short)(ENTITY->action_ticks_counter - 1);
    if (ENTITY->action_ticks_counter == 0) {
        dstr_step(1, 0x80, 7);
        ENTITY->action_ticks_counter = ((ENTITY->behavior_flags & 1) == 0) ? 2 : 1;
    }
    const int dz = DSTR_Z - (int)ENTITY->unk_c8;
    const int dx = DSTR_X - (int)ENTITY->unk_c6;
    if ((unsigned int)SquareRoot0(dx * dx + dz * dz) < 0x5dc) ENTITY->action_state++;
}

// 0x2049684 - 10, out of the glass (PC em_scd_behavior_break_glass). DS:
// its own frames - the first blow 0x38, the shatter 0x6d (its 53 shards are
// the PC's table and order; the DS's generator), the shadow 0xa7, the
// collisions back 0xac, the steps 0xac / 0xae; the body at -1548 while it
// plays, 0 after; the step (0, 0x80, 7). The sounds are the PC's at the same
// places (0x9e -> room 0x19, 0xa2 -> 0x1a and 0x1b, the voice 0x275 -> 0xb3).
static void dstr_scd_glass(void)
{
    const char sub = (char)ENTITY->action_state;
    if (sub == 0) {
        ENTITY->action_state = 1;
        DSTR_Y = -1548;
    } else if (sub != 1) {
        if (sub != 2) return;
        dstr_scd_done();
        DSTR_Y = 0;
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 0;
        return;
    }
    ENTITY->action_state = (unsigned char)(ENTITY->action_state + dstr_step(0, 0x80, 7));
    const unsigned char f = ENTITY->animation_frame_id;
    if (f == 0x38) {
        g_playerPosScratch.x = 0x2a30;
        g_playerPosScratch.y = -4100;
        g_playerPosScratch.z = 5000;
        Effect_CreateBillboard(1, 0, 0, nullptr, &g_playerPosScratch, 0);
        Play3DSnd(2, 0x19, 0, (int)&g_playerPosScratch);           // 0x20b818c(0x9e, place, 0)
    }
    if (f == 0x6d) {
        g_playerPosScratch.x = 0x2a30;
        g_playerPosScratch.y = -4100;
        g_playerPosScratch.z = 5000;
        Play3DSnd(2, 0x1a, 0, (int)&g_playerPosScratch);           // 0x20b818c(0xa2, place, 0)
        Play3DSnd(2, 0x1b, 0, (int)&g_playerPosScratch);
        play_sound_and_voice_effect(1, 0xb3);                       // 0x20b6820(0x275)
        g_main_state_flags |= MSF_VOICE_PLAYING;
        for (int i = 0; i < 53; i++) {
            const TyrantShard& s = s_tyrantGlassShards[i];
            const short rot = (short)(s.rotBase + (int)(dstr_rand() & 0x1ff));
            g_playerPosScratch.y = -2600 - (int)(dstr_rand() & 0xfff);
            g_playerPosScratch.x = s.xBase + (int)(dstr_rand() & s.xzMask);
            g_playerPosScratch.z = s.zBase + (int)(dstr_rand() & s.xzMask);
            Effect_CreateBillboard(0x15, s.variant, rot, (void*)(uintptr_t)g_deadMoveValue,
                                   &g_playerPosScratch, (char)s.life);
        }
        // 0x2017f68(1, 1, 0, 0, 0): the first blow's crack taken away - not ported
    }
    if (f == 0xa7) {
        DSTR_FLAGS |= 1;
        s_dstrShadow = true;
    }
    if (f == 0xac) s_dstrNoColl = 0;                              // and +7 = 0
    if (f == 0xac || f == 0xae) dstr_snd(0);
}

// 0x20494bc - 11, in the pod (PC em_scd_behavior_pod). DS: no move of its
// own (the set-up's pose); the body 200 up from where it stands, then
// bobbing a unit every second update between -1748 and -1898; released to
// -1548 by 4 an update; the shadow off and sound 8 at the start (the PC: y =
// -200 / -350 by 5, StMask in the lab).
static void dstr_scd_pod(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state++;
        DSTR_Y -= 200;
        ENTITY->action_ticks_counter = 5;
        s_dstrShadow = false;                                      // +7 = part 0's node
        dstr_snd(8);
        // falls into 1
    case 1:
        ENTITY->action_ticks_counter = (unsigned short)(ENTITY->action_ticks_counter - 1);
        if (ENTITY->action_ticks_counter == 0) {
            ENTITY->action_ticks_counter = 2;
            DSTR_Y -= 1;
            if (DSTR_Y < -1898) ENTITY->action_state++;
        }
        break;
    case 2:
        ENTITY->action_ticks_counter = (unsigned short)(ENTITY->action_ticks_counter - 1);
        if (ENTITY->action_ticks_counter == 0) {
            ENTITY->action_ticks_counter = 2;
            DSTR_Y += 1;
            if (-1748 < DSTR_Y) ENTITY->action_state--;
        }
        break;
    case 3:
        DSTR_Y += 4;
        if (-1548 < DSTR_Y) {
            dstr_scd_done();
            ENTITY->action_state++;
            DSTR_Y = -1548;
        }
        break;
    }
    if (Flg_ck((int)g_SysFlags, 0x1f) != 0) ENTITY->action_state = 3;
}

// 0x2049170 (+ 0x204936c) - 12, the scripted grab (PC em_scd_behavior_impale).
// DS: no texture set dropped; the victim's state at frame 5 (unless it is
// already in behaviour 3); sound 4 at frame 8; blood at the claw at 8 and
// 0x52, and every seventh frame of 11..0x58; move id 0xe from frame 0xb; the
// step (0, 0x400, root motion from frame 0xc); no add-speed (the speed added
// to the targets is whatever the body last had).
// 0x20d9854: the PC's snap_player_to_grab_position (0x00489ee0) WITHOUT its
// first step - the DS does not take the move's root place
// (entity_extract_anim_vertex): it turns whatever the scratch vector
// (0x27e0028, ours g_svecScratch) holds by the facing (0x1ff84ac, 0x1ff834c)
// and puts the place less that into +0xaa / +0xac of the body and of the
// target. The PC's step measured the PC move, which Rebirth's model does not
// carry, and pinned Wesker on the Tyrant's own spot (DS, running 22 Nov
// 2026: 900 ahead of it).
static void dstr_snap(Entity* target)
{
    g_matrixScratch = g_identityMatrixData;
    RotMatrixY(ENTITY->angle, &g_matrixScratch);
    ApplyMatrixSV(&g_matrixScratch, &g_svecScratch, &g_svecScratch);
    ENTITY->unk_c6 = (unsigned short)((short)ENTITY->scaMatrixData.localMatrix.t[0] - g_svecScratch.x);
    ENTITY->unk_c8 = (unsigned short)((short)ENTITY->scaMatrixData.localMatrix.t[2] - g_svecScratch.z);
    target->unk_c6 = ENTITY->unk_c6;
    target->unk_c8 = ENTITY->unk_c8;
}

static void dstr_scd_impale(void)
{
    Entity* victim = s_dstrVictim;
    const char sub = (char)ENTITY->action_state;
    if (sub == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 5;
        DSTR_ANIM();
        // 0x20d9854 turns "whatever the scratch vector holds" (0x27e0028). On
        // the DS that is what Wesker's own scene code left there, a vector
        // 900 long: measured on the DS running (23 Nov 2026, 100.94 s into
        // room 513) the Tyrant at 8441 7940 facing 1388 pins itself and
        // Wesker on 9014 7246, which is (-285, ?, -854) before the turn. The
        // DS routine that writes it was not found (Wesker's update chain,
        // 0x20bc954 and its callees, never names the address), so the
        // measured vector is set here. Ours used to take whatever
        // g_svecScratch last held: harmless on 22 Nov, by 25 Nov a value that
        // sent Wesker 40,000 units off and left the Tyrant and the player at
        // garbage places after the scene. The scene is scripted: the Tyrant
        // stands on that spot at that facing every time.
        g_svecScratch.x = -285;
        g_svecScratch.y = 0;
        g_svecScratch.z = -854;
        dstr_snap(victim);                                         // 0x20d9854
        ENTITY->status_flags |= 2;
        entity_rotate_toward_target((VECTOR*)victim->scaMatrixData.localMatrix.t, 0x400);
        victim->status_flags |= 6;
        return;
    }
    if (sub == 2) {
        Flg_on((int)g_SysFlags, 0x1e);
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 0;
        DSTR_MASK &= 0xf8;
        ENTITY->status_flags &= 0xfd;
        return;
    }
    if (sub != 1) return;
    if (victim->action_behavior != 3 && ENTITY->animation_frame_id == 5) {
        victim->state = 1;
        victim->ignore_player_flag = 0;
        victim->action_behavior = 3;
        victim->action_state = 0;
    }
    if (ENTITY->animation_frame_id == 8) dstr_snd(4);
    if (ENTITY->animation_frame_id == 8 || ENTITY->animation_frame_id == 0x52) {
        tyrant_load_fx_anchor(-400);
        Effect_CreateBillboard(0, 3, 0, dstr_part(8), &g_playerPosScratch, 0);
    }
    const unsigned char f = ENTITY->animation_frame_id;
    if (f < 0x59 && 10 < f && f % 7 == 0) {
        tyrant_load_fx_anchor(-400);
        Effect_CreateBillboard(0, 0, 0, dstr_part(8), &g_playerPosScratch, 0);
    }
    ENTITY->action_state = (unsigned char)(ENTITY->action_state +
        dstr_step(0, 0x400, ENTITY->animation_frame_id < 0xc ? 0 : 5));
    if (ENTITY->animation_frame_id == 0xb && ENTITY->animationId == 5) {
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 0xe;
        DSTR_ANIM();
    }
    ENTITY->unk_c6 = (unsigned short)(ENTITY->unk_c6 + ENTITY->speed.x);
    ENTITY->unk_c8 = (unsigned short)(ENTITY->unk_c8 + ENTITY->speed.z);
    victim->unk_c6 = (unsigned short)(victim->unk_c6 + ENTITY->speed.x);
    victim->unk_c8 = (unsigned short)(victim->unk_c8 + ENTITY->speed.z);
}

// 0x2048608 - 13, the rocket death (PC em_scd_behavior_rocket_death). DS: no
// limbs flung and no heart dropped - the body plays move id 0 to frame 0x5c
// (or its end), then move id 0xf; the smoke rides five matrices kept at the
// start (parts 2, 4, 7, 10, 12) and the body's own; seeded with 1534 as the
// PC's srand; the body 0x2000 up at frame 0x10, the shadow off there and the
// shadow bit at the streak's end; after 0x1c updates of move 0xf, health -1
// and the scene told. The body's dark colour (0x20d95b4(e, 8, 8, 8) with
// move 0xf) is dstr_colour, above.
static void dstr_scd_rocket(void)
{
    const char sub = (char)ENTITY->action_state;
    if (sub == 0) {
        DSTR_FLAGS |= 8;
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        DSTR_FLAGS &= 0xfd;
        ENTITY->lookAtFlags = 0;
        ENTITY->action_ticks_counter = 0;
        s_dstrRand = 0x5fe;
        const int* cam = (const int*)((char*)g_RdtPointer[1].lights + (unsigned int)g_roomCameraId * 0x2c - 4);
        ENTITY->speed.x = (short)((cam[0] - DSTR_X) / 0x32);
        ENTITY->speed.y = (short)((short)cam[1] - (short)((DSTR_Y - 1000) / 0x32));
        ENTITY->speed.z = (short)((cam[2] - DSTR_Z) / 0x32);
        if (s_dstrSmoke != nullptr && ENTITY->jointsStructs != nullptr) {
            for (int i = 0; i < 5; i++) s_dstrSmoke[i] = *(MATRIX*)dstr_part(dstr_smoke_parts[i]);
        }
        dstr_snd(0xb);
        // falls into the blast's first update
    } else if (sub == 2) {
        dstr_step(0, 0x1000, 7);
        if ((short)ENTITY->action_ticks_counter > 0x1c) {
            ENTITY->action_state = 3;
            ENTITY->health = -1;
            dstr_scd_done();
        }
        ENTITY->action_ticks_counter++;
        if ((ENTITY->action_ticks_counter & 3) == 0) {
            g_playerPosScratch.x = (int)(dstr_rand() & 0x7ff) - 1000;
            g_playerPosScratch.y = 0;
            g_playerPosScratch.z = (int)(dstr_rand() & 0x7ff) - 1000;
            Effect_CreateBillboard(9, 0xd, 0, &ENTITY->scaMatrixData.localMatrix, &g_playerPosScratch, 0x1e);
        }
        if ((ENTITY->action_ticks_counter & 7) != 0) return;
        g_playerPosScratch.x = 0;
        g_playerPosScratch.y = -1000;
        g_playerPosScratch.z = 0;
        if (s_dstrSmoke != nullptr)
            for (int i = 0; i < 5; i++) Effect_CreateBillboard(9, 0xd, 0, &s_dstrSmoke[i], &g_playerPosScratch, 0x1e);
        return;
    } else if (sub != 1) {
        return;
    }
    unsigned char f = ENTITY->animation_frame_id;
    if (f == 0x10) {
        s_dstrShadow = false;
        DSTR_Y = -0x2000;
    }
    f = ENTITY->animation_frame_id;
    if (f < 0xe && (f & 1) != 0) {
        const short t = (short)ENTITY->action_ticks_counter;
        VECTOR head;
        head.x = DSTR_X + (t * 0xe7a) / 0xc;
        head.y = DSTR_Y + (t * -0xfb0) / 0xc - 2500;
        head.z = DSTR_Z + (t * -2478) / 0xc;
        head.pad = 0;
        g_playerPosScratch = head;
        Effect_CreateBillboard(0xe, 3, 0, nullptr, &head, 10);
        g_playerPosScratch.x = (head.x + 0x40) - (int)(dstr_rand() & 0x7f);
        g_playerPosScratch.y = (head.y + 0x40) - (int)(dstr_rand() & 0x7f);
        g_playerPosScratch.z = (head.z + 0x40) - (int)(dstr_rand() & 0x7f);
        Effect_CreateBillboard(0xe, 3, 0, nullptr, &g_playerPosScratch, 0x14);
        ENTITY->action_ticks_counter++;
        const short u = (short)ENTITY->action_ticks_counter;
        if (10 < u && (u & 1) != 0) {
            ENTITY->action_ticks_counter = 10;
            g_playerPosScratch.x = (head.x + 0x100) - (int)(dstr_rand() & 0x1ff);
            g_playerPosScratch.y = (head.y + 0x40) - (int)(dstr_rand() & 0x7f);
            g_playerPosScratch.z = (head.z + 0x100) - (int)(dstr_rand() & 0x1ff);
            Effect_CreateBillboard(0xe, 3, 0, nullptr, &g_playerPosScratch, 0xf);
            g_playerPosScratch.x = (head.x + 0x100) - (int)(dstr_rand() & 0x1ff);
            g_playerPosScratch.y = (head.y + 0x40) - (int)(dstr_rand() & 0x7f);
            g_playerPosScratch.z = (head.z + 0x100) - (int)(dstr_rand() & 0x1ff);
            Effect_CreateBillboard(0xe, 0xb, 0, nullptr, &g_playerPosScratch, 10);
            DSTR_FLAGS &= 0xfe;
        }
    }
    f = ENTITY->animation_frame_id;
    if ((f < 10 && (f & 7) == 0) || (0x12 < f && ((f + 1) & 7) == 0)) {
        g_playerPosScratch.x = (int)(dstr_rand() & 0x3ff) - 500;
        g_playerPosScratch.y = (int)(dstr_rand() & 0x3ff);
        g_playerPosScratch.z = (int)(dstr_rand() & 0x3ff) - 500;
        if (s_dstrSmoke != nullptr)
            for (int i = 0; i < 5; i++) Effect_CreateBillboard(9, 0xd, 0, &s_dstrSmoke[i], &g_playerPosScratch, 0x1e);
    }
    f = ENTITY->animation_frame_id;
    if (0x10 < f && f < 0x13) {
        for (int i = f & 1; i < 6; i += 2) {
            g_playerPosScratch.x = (int)(dstr_rand() & 0x7ff) - 1000;
            g_playerPosScratch.y = -1000 - (int)(dstr_rand() & 0x7ff);
            g_playerPosScratch.z = (int)(dstr_rand() & 0x7ff) - 1000;
            Effect_CreateBillboard(dstr_puff_tbl[i][0], dstr_puff_tbl[i][1], 0, &ENTITY->scaMatrixData.localMatrix,
                                   &g_playerPosScratch, 0x1e);
        }
    }
    if (dstr_step(0, 0x1000, 7) != 0 || 0x5b < ENTITY->animation_frame_id) {
        ENTITY->action_state = 2;
        ENTITY->action_ticks_counter = 0;
        ENTITY->blend_counter = 0;
        ENTITY->animationId = 0xf;
        DSTR_ANIM();
        dstr_colour(8, 8, 8);                               // 0x20d95b4(e, 8, 8, 8)
        DSTR_Y = 0;
        dstr_step(0, 0x1000, 7);
    }
}

// 0x2048514 - 14, a move to its end (PC em_scd_behavior_anim). DS: no set-up
// - it steps the move the body has, reports, then plays move id 0xf through
// once more and reports again.
static void dstr_scd_anim(void)
{
    if (ENTITY->action_state == 0) {
        if (dstr_step(0, 0x1000, 7) != 0) {
            dstr_scd_done();
            ENTITY->action_state++;
            ENTITY->blend_counter = 0;
            ENTITY->animationId = 0xf;
            DSTR_ANIM();
        }
    } else if (ENTITY->action_state == 1 && dstr_step(0, 0x1000, 7) != 0) {
        ENTITY->action_state++;
        dstr_scd_done();
        DSTR_ANIM();
    }
}

// 0x2048334 - 15, face the player (PC em_scd_behavior_face_player). DS: the
// DS's generator; the step (0, 0x80) with no root motion; the steps the row's.
static void dstr_scd_face(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0x1f;
        ENTITY->hit_state = 0;
        if (dstr_facing(0x400) != 0) ENTITY->animationId = 1;
        DSTR_ANIM();
        ENTITY->action_ticks_counter = (unsigned short)((dstr_rand() & 0x3f) + 0x28);
    }
    const int turn = dstr_facing(((ENTITY->behavior_flags & 1) == 0) ? 0x28 : 0x14);
    g_animFrameIdSave = (unsigned int)turn;
    const short prev = (short)ENTITY->action_ticks_counter;
    ENTITY->action_ticks_counter = (unsigned short)(prev - 1);
    if (prev == 0 || turn == 0) {
        dstr_scd_done();
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 0;
        ENTITY->player_pos_x = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
        ENTITY->player_pos_z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
    } else {
        dstr_step(0, 0x80, 0);
        ENTITY->angle = (short)(ENTITY->angle + (short)turn);
    }
}

// 0x20481b8 - 16, the scripted swing (PC em_scd_behavior_strike). DS: the
// step (0, 0x200, 7); the sound and trail the row's; no tint.
static void dstr_scd_strike(void)
{
    const char sub = (char)ENTITY->action_state;
    if (sub == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->animationId = 4;
        ENTITY->blend_counter = 7;
        DSTR_ANIM();
    } else if (sub != 1) {
        if (sub != 2) return;
        Flg_on((int)g_SysFlags, 0x1e);
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 0;
        return;
    }
    ENTITY->action_state = (unsigned char)(ENTITY->action_state + dstr_step(0, 0x200, 7));
    if (ENTITY->animation_frame_id == 0xb) {
        s_dstrVictim->state = 1;
        s_dstrVictim->ignore_player_flag = 0;
        s_dstrVictim->action_behavior = 1;
        s_dstrVictim->action_state = 0;
        tyrant_load_fx_anchor(-800);
        Effect_CreateBillboard(0, 3, 0, dstr_part(8), &g_playerPosScratch, 0);
        dstr_snd(2);
    }
}

static void (*const dstr_scd_table[17])(void) = {             // 0x211cc6c
    dstr_scd_idle, nullptr, dstr_scd_walk, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
    dstr_scd_glass, dstr_scd_pod, dstr_scd_impale, dstr_scd_rocket, dstr_scd_anim, dstr_scd_face, dstr_scd_strike
};

// 0x2049c98 - state 8 (PC tyrant_state_scd). DS: the collisions back on as
// the scene lets it go.
static void dstr_state_scd(void)
{
    s_dstrVictim = &g_EnemiesList[0];                              // 0x2053e90(0)
    if ((ENTITY->behavior_flags & 0x40) == 0) {
        dstr_state(1, 0, 1, 0);
        DSTR_FLAGS |= 2;
        s_dstrNoColl = 0;
        return;
    }
    const unsigned char b = ENTITY->action_behavior;
    if (b < 17 && dstr_scd_table[b] != nullptr) dstr_scd_table[b]();
}

// ============================================================================
// 0x2047538 - state 0, the set-up (PC tyrant_init). DS: no y for the lab
// Tyrant (the roof one at 800, behaviour 9 with move id 0xd); the heart and
// the claw blocks; the collisions off until the eruption's or the glass's end;
// the trail for both (ours: the roof Tyrant's PC ribbon); its handlers in the
// player's tables. Ours keeps, for the engine: ResetJointTransforms (for the
// DS's model set-up 0x20558c0), the PC's shadow quad (the DS's sizes are its
// engine's), the heart's copy (tyrant_clone_entity - placed at obj16's own
// rest offset, (363, -925, -260) from part 1, not the PC's (312, -760, -287)),
// and the five smoke matrices out of the room data buffer.
// ============================================================================
static void dstr_init(void)
{
    ResetJointTransforms();
    ENTITY->scaMatrixData.field_00 = 0;
    ENTITY->hit_state = 0;
    // The DS's body starts with no speed (+0x48: 0 through the whole lab
    // scene, read running 22 Nov 2026) and nothing in the scene sets one, so
    // the impale adds nothing to Wesker's +0xaa / +0xac. Our slot kept the
    // last enemy's speed: Wesker was carried ~15,000 off and the scene after
    // the impale left the Tyrant and the player at garbage places.
    ENTITY->speed.x = ENTITY->speed.y = ENTITY->speed.z = 0;
    s_dstrNoColl = 1;
    g_svecScratch = { 0, 0, 0, 0 };
    FUN_004565f0(&g_svecScratch, (SVECTOR*)&ENTITY->pushVelocity, 1000, 1000);
    s_dstrShadow = true;
    ENTITY->health = (ENTITY->id == 0x10) ? 600 : 0xdc;
    ENTITY->Sca_info = (unsigned int)(uintptr_t)s_tyrantScaInfo;   // 0x212cb7c: the same record
    dstr_claw_reset();
    dstr_heart_reset();
    s_dstrHeart.on = 1;
    s_dstrHeartScale.x = s_dstrHeartScale.y = s_dstrHeartScale.z = 0x1000;
    g_rebirthTyrantHit = false;

    tyrant_clone_entity(1, 5000, ENTITY->jointCount, &eu(ENTITY, 0x170));
    Entity* heart = reinterpret_cast<Entity*>(static_cast<uintptr_t>(eu(ENTITY, 0x170)));
    ew(heart, 0x72) = 0;
    ew(heart, 0x74) = 0;
    ew(heart, 0x76) = 0;
    ei(heart, 0x34) = 363;
    ei(heart, 0x38) = -925;
    ei(heart, 0x3c) = -260;

    s_dstrTrail = false;
    s_dstrTrailOn = false;
    s_dstrSmoke = nullptr;                      // the roof Tyrant's alone (below): not an earlier room's
    if (ENTITY->id == 0x10) {
        g_tyTrailBlock = g_loadDataDestPointer;
        tyrant_trail_alloc(9, g_loadDataDestPointer, 0x70);
        g_tyTrailTimer = 0;
        s_dstrTrail = true;
        s_dstrSmoke = (MATRIX*)(((uintptr_t)g_loadDataDestPointer + 3) & ~(uintptr_t)3);
        g_loadDataDestPointer = (void*)(s_dstrSmoke + 5);
    }

    DSTR_RUMBLE = 0;
    DSTR_MASK = 0;
    DSTR_LOOK = 3;
    DSTR_C = 3;
    DSTR_FLAGS = 0;
    DSTR_WAIT = 0;
    DSTR_ROCKET = 0;
    DSTR_RISE = 0xd2;
    DSTR_COLL = 0;
    DSTR_LATCH = 0;
    DSTR_NEAR = 0;
    DSTR_HOT = 0;
    ENTITY->lookAtJointIdx = 2;                     // 0x211cbe4[2]: part 2
    ENTITY->lookAtFlags = 2;
    ENTITY->lookAtYawStep = 0xa0;
    ENTITY->lookAtPitchStep = 0x60;
    // +0xc2 / +0xc4 = 0: the look-at's turns (ours on the joint, cleared by ResetJointTransforms)
    ENTITY->animationId = 0;
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control = 0;
    ENTITY->blend_counter = 0;
    if (ENTITY->id == 0x10) {
        dstr_state(1, 1, 9, 0);
        ENTITY->animationId = 0xd;
        DSTR_Y = 800;
    } else {
        dstr_state(8, 0, 0xb, 0);
        ENTITY->animationId = 6;
    }
    DSTR_ANIM();
    dstr_step(0, 0x1000, 7);
    if (ENTITY->id != 0x0c) DSTR_WAIT = 0x5a;
    for (int n = 8; n < 12; n++) RebirthEnemy_SoundLoad(dstr_snd_tbl[n][0]);
}

static void (*const dstr_states[9])(void) = {                   // 0x211cbf4
    dstr_init, dstr_state1, dstr_state_hit, dstr_state_forced, dstr_ret, nullptr, dstr_ret, nullptr, dstr_state_scd
};

// The DS trail (its engine's) as the PC's ribbon: emitting keeps the ribbon
// alive, a stop lets it fade over its eight segments.
static void dstr_trail_tick(void)
{
    if (!s_dstrTrail || g_tyTrailBlock == nullptr) return;
    if (s_dstrTrailOn) {
        if (g_tyTrailTimer == 0) g_tyTrailTimer = 0x8000 | 0x100;
        else g_tyTrailTimer = (unsigned short)((g_tyTrailTimer & 0x8000) | 0x100);
    } else if ((g_tyTrailTimer & 0x7fff) > 8) {
        g_tyTrailTimer = (unsigned short)((g_tyTrailTimer & 0x8000) | 8);
    }
    tyrant_trail_tick();
}

// ============================================================================
// dstr_update - 0x2047108 (PC tyrant_update). DS: the heart's rate and beat
// every update; the collisions only while +0x92 is not 9 and 0x2137368 is
// clear; the look-at as the PC's; the look-at's own turn after each step
// (dstr_step), not here; no claw copies; the trail and the heart as above;
// status bit 8 set at the end. Kept from ours: the gate (g_message_flags &
// 4, the DS's 0x205587c), the shadow quad when the DS shows its shadow, and
// the heart drawn as the PC draws it (its lighting the PC's, every update).
// ============================================================================
static void dstr_update(void)
{
    if (ENTITY->state != 0 && (ENTITY->behavior_flags & 0x40) != 0) ENTITY->state = 8;
    if (ENTITY->state != 0 && (ENTITY->behavior_flags & 0x80) != 0) return;

    if ((g_message_flags & 4) != 0) {
        if (ENTITY->state < 9 && dstr_states[ENTITY->state] != nullptr) dstr_states[ENTITY->state]();
        dstr_heart_rate();
        dstr_heart_tick();
        if (ENTITY->action_behavior != 9 && s_dstrNoColl == 0) {
            ResolveEntityScaCollision(reinterpret_cast<Entity*>(&g_playerEntity), ENTITY);
            HandleEnemyPlayerCollisions();
            DSTR_COLL |= check_room_collision(DSTR_POS, *(short*)((char*)(uintptr_t)ENTITY->Sca_info + 10));
            DSTR_STEPW = (short)(unsigned int)(uintptr_t)g_tempVar;
        }
        // 0x2042d90(0x212cb88[phase], 0x212cbd8[phase]): the rumble - not ported
        DSTR_RUMBLE++;
        if (DSTR_RUMBLE > 0x1d) DSTR_RUMBLE = 0;
        if ((DSTR_FLAGS & 2) != 0) {
            const unsigned char mode = DSTR_LOOK;
            if (mode == 0) {
                ENTITY->lookAtFlags = 0x13;
                JointStruct* pj = g_playerEntity.jointsStructs;     // 0x211f9b4[1]: the player's part 1
                if (pj != nullptr) {
                    ENTITY->scd_pos_x = pj[1].world.t[0];
                    ENTITY->scd_pos_y = pj[1].world.t[1];
                    ENTITY->scd_pos_z = pj[1].world.t[2];
                }
            } else if (mode < 4) {
                DSTR_LOOK = (unsigned char)(mode - 1);
                ENTITY->lookAtFlags = 0;
                ENTITY->hit_state = 0;
            } else {
                DSTR_LOOK = (unsigned char)(mode - 1);
                ENTITY->lookAtFlags = 0x33;
                ENTITY->scd_pos_x = 400;
                ENTITY->scd_pos_y = 0xe0c;
            }
        }
        DSTR_BACKUP = eu(ENTITY, 0x84);
    }

    dstr_claw_apply();                                             // the claw's scale over the last pose
    tyrant_draw_heart();                                           // 0x2042d94 (the lighting) and the heart node
    ENTITY->has_enter_switch_zone = (unsigned char)is_entity_in_switch_zone(DSTR_POS, g_CurrentRdtDataTypePtr);
    dstr_trail_tick();                                             // 0x209018c / 0x20900e0
    if (s_dstrShadow && ENTITY->has_enter_switch_zone != 0)
        entity_add_fade_sprite(DSTR_POS, (short*)&ENTITY->pushVelocity, 0, ENTITY->angle);

    if ((DSTR_FLAGS & 8) == 0 && ENTITY->id == 0x10 && ENTITY->health < 0xc9) {
        Flg_on((int)g_SysFlags, 0x1f);                             // 0x20b3a24(0x213be18 - bank 4, SYSTEM)
        ENTITY->health = 200;
    }
    update_player_position(reinterpret_cast<PlayerEntity*>(ENTITY), 2);
    // ENTITY + 8 |= 8 (the DS's status byte): on ours bit 3 is "dead"
    // (ENTITY_STATUS_DEAD) - not ported, its DS meaning not traced
}

// ============================================================================
// The player's side (the DS's set-up puts these in the player's tables:
// 0x213aee4 [0x0c] / [0x10] = 0x2043728, 0x213ae98 [0x0c] / [0x10] = 0x2043750).
// ============================================================================

// 0x1ffd504 with ENTITY the player: their speed along their facing + offset.
static void dstr_player_add_speed(int offset)
{
    const int a = g_playerEntity.directionAngle + offset;
    const int v = (short)g_playerEntity.move_speed_current;
    g_playerEntity.speed.x = (short)((RebirthEnemy_Cos(a) * v) / 0x1000);
    g_playerEntity.speed.y = 0;
    g_playerEntity.speed.z = (short)((-RebirthEnemy_Sin(a) * v) / 0x1000);
    g_playerEntity.scaMatrixData.localMatrix.t[0] += g_playerEntity.speed.x;
    g_playerEntity.scaMatrixData.localMatrix.t[2] += g_playerEntity.speed.z;
}

static inline bool dstr_women(void) { return g_playerEntity.id == 1 || g_playerEntity.id == 3; }    // 0x20ad9a8

static void dstr_player_free(void)
{
    g_playerEntity.animationId = 1;
    g_playerEntity.animFrameId = 0;
    g_playerEntity.action_behavior = 0;
    g_playerEntity.action_state = 0;
    g_playerEntity.isBeingAttackedFlag = 0;
    g_rebirthTyrantHit = false;
}

// 0x20434fc (behaviour 0) / 0x20432cc (1): the blow's stagger (PC
// player_tyrant_stagger). DS: its own moves (men 99 / 0x5a, women 0x60 / 0x57
// by the side the blow came from, which then stands in the hit byte); one
// blood billboard at the player (y -1300 / -1500) for frames 0-3 (the DS
// works the claw's place out and does not use it); sound 9 at frame 3 (the
// PC: the player's voice); the add-speed the DS's.
static void dstr_player_stagger(short startSpeed, int decay, int bloodY, int pushBias)
{
    Entity* attacker = reinterpret_cast<Entity*>(static_cast<uintptr_t>(g_playerEntity.unk_b8));
    const unsigned char sub = g_playerEntity.action_state;
    if (sub == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.move_speed_current = (unsigned short)startSpeed;
        g_playerEntity.isBeingAttackedFlag = 1;
        // 0x2144bc0 + 0x48 (the DS player's +4) = 0: no twin identified - not written
        int move;
        if (!dstr_women()) move = (g_playerEntity.attackAnim == 0) ? 99 : 0x5a;
        else               move = (g_playerEntity.attackAnim == 0) ? 0x60 : 0x57;
        g_playerEntity.attackAnim = (unsigned char)move;
        Rebirth_Play(move);
    } else if (sub != 1) {
        if (sub == 2) dstr_player_free();
        goto decay;
    }
    // sub-states 0 and 1
    if (g_playerEntity.health < 0x1f && attacker != nullptr) {
        g_rebirthDsAngle = true;
        entity_rotate_toward_target((VECTOR*)attacker->scaMatrixData.localMatrix.t, 0x40);
        g_rebirthDsAngle = false;
    }
    if (g_playerEntity.animation_frame_id == 3) dstr_snd(9);
    if (g_playerEntity.animation_frame_id < 4) {
        tyrant_load_fx_anchor(bloodY);
        Effect_CreateBillboard(0, 0, 0, &g_playerEntity.scaMatrixData.localMatrix, &g_playerPosScratch, 0);
    }
    g_playerEntity.action_state = (unsigned char)(g_playerEntity.action_state + Rebirth_Step(0, 0x400));
decay:
    g_playerEntity.move_speed_current = (unsigned short)(g_playerEntity.move_speed_current + g_playerEntity.animation_frame_id * decay);
    if ((short)g_playerEntity.move_speed_current < 0) g_playerEntity.move_speed_current = 0;
    if (attacker != nullptr) dstr_player_add_speed((short)((attacker->angle + pushBias) - g_playerEntity.directionAngle));
}

// 0x2042de0 (behaviour 2): the knock-back (PC player_tyrant_hit_02). DS: its
// own moves (men 0x59 / 0x5a / 0x56, women 0x56 / 0x57 / 0x53); sound 9 as it
// lands, 10 at a wall (the PC: room sounds 0x1f / 0x20 and the voice); no x
// shift on the wall's blood; and no get-up - the wall's move ends it (7).
static void dstr_player_knockback(void)
{
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.action_state = 1;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 4;
        g_playerEntity.move_speed_current = 900;
        g_playerEntity.isBeingAttackedFlag = 1;
        g_playerEntity.attackAnim = (unsigned char)(dstr_women() ? 0x56 : 0x59);
        Rebirth_Play(g_playerEntity.attackAnim);
        // falls into 1
    case 1: {
        g_playerEntity.move_speed_current = (unsigned short)(g_playerEntity.move_speed_current + g_playerEntity.animation_frame_id * -0xc);
        g_playerEntity.action_state = (unsigned char)(g_playerEntity.action_state + Rebirth_Step(0, 0x400));
        dstr_player_add_speed(0x800);
        int* t = g_playerEntity.scaMatrixData.localMatrix.t;
        const int x = t[0], y = t[1], z = t[2];
        const unsigned int w = *(unsigned int*)&g_playerEntity.scaMatrixData.worldMatrix.m[0][0];
        g_playerDisplacement = (int)check_room_collision((VECTOR*)t, *(short*)((char*)(uintptr_t)g_playerEntity.Sca_info + 10));
        t[0] = x; t[1] = y; t[2] = z;
        *(unsigned int*)&g_playerEntity.scaMatrixData.worldMatrix.m[0][0] = w;
        if (g_playerDisplacement != 0) {
            g_playerEntity.action_state = 5;
            g_playerEntity.isBeingAttackedFlag = 0;
        }
        return;
    }
    case 2:
        g_playerEntity.action_state = 3;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.attackAnim = (unsigned char)(dstr_women() ? 0x57 : 0x5a);
        dstr_snd(9);
        Rebirth_Play(g_playerEntity.attackAnim);
        // falls into 3
    case 3: {
        if ((g_playerEntity.animation_frame_id & 1) == 0 && g_playerEntity.animation_frame_id < 10) {
            g_playerPosScratch = *reinterpret_cast<VECTOR*>(static_cast<uintptr_t>(g_deadMoveValue) + 0x14);
            JointStruct* j = g_playerEntity.jointsStructs;
            Effect_CreateBillboard(9, 0x16, 0, &j[5].world, &g_playerPosScratch, 0);
            Effect_CreateBillboard(9, 0x16, 0, &j[8].world, &g_playerPosScratch, 0);
        }
        g_playerEntity.action_state = (unsigned char)(g_playerEntity.action_state + Rebirth_Step(0, 0x400));
        dstr_player_add_speed(0x800);
        const short v = (short)(g_playerEntity.move_speed_current - 0xc);
        g_playerEntity.move_speed_current = (unsigned short)(v < 0 ? 0 : v);
        return;
    }
    case 4:
        dstr_player_free();
        return;
    case 5: {
        g_playerEntity.action_state = 6;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.attackAnim = (unsigned char)(dstr_women() ? 0x53 : 0x56);
        Rebirth_Play(g_playerEntity.attackAnim);
        dstr_snd(10);
        g_playerPosScratch = *reinterpret_cast<VECTOR*>(static_cast<uintptr_t>(g_deadMoveValue) + 0x14);
        JointStruct* j = g_playerEntity.jointsStructs;
        Effect_CreateBillboard(9, 0x16, 0, &j[5].world, &g_playerPosScratch, 0);
        Effect_CreateBillboard(9, 0x16, 0, &j[8].world, &g_playerPosScratch, 0);
        Effect_CreateBillboard(9, 0x11, 0, &j[0].world, &g_playerPosScratch, 0);
        Effect_CreateBillboard(9, 0x11, 0, &j[3].world, &g_playerPosScratch, 0);
        Effect_CreateBillboard(9, 0x11, 0, &j[6].world, &g_playerPosScratch, 0);
    }
        // falls into 6
    case 6:
        g_playerEntity.action_state = (unsigned char)(g_playerEntity.action_state + Rebirth_Step(0, 0x400));
        return;
    case 7:
        dstr_player_free();
        g_playerEntity.flags &= 0xfd;
        return;
    default:
        return;
    }
}

// 0x2043728: the player's state 6 handler for a Tyrant - 0x211cbd8 by their
// behaviour. Called first in player_anim_limb_physics (PlayerAnimations.cpp,
// the PC's 0x004ba360 dispatch); false: not a DS Tyrant's blow.
bool RebirthTyrant_PlayerHit(void)
{
    if (!g_rebirthTyrantHit || !Rebirth_PlayerDS()) return false;
    switch (g_playerEntity.action_behavior) {
    case 0: dstr_player_stagger(600, -0x28, -1300, 0xdf4); break;
    case 1: dstr_player_stagger(500, -0x1e, -1500, 500); break;
    case 2: dstr_player_knockback(); break;
    default: break;
    }
    return true;
}

// 0x2043750: the player's state 7 handler for a Tyrant, the grab's death (PC
// player_anim_enemy_interact). DS: its own move (men 0x67, women 100) run on
// six steps at once, then one an update with root motion on all axes; the
// voice 3 at once (the PC: at frame 8, with its tints); blood at the player
// below frame 9 and above 0x5f; health -1 at the end.
bool RebirthTyrant_PlayerKilled(void)
{
    if (!g_rebirthTyrantHit || !Rebirth_PlayerDS()) return false;
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.action_state = 1;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.attackAnim = 0x4d;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.isBeingAttackedFlag = 0x80;
        g_playerEntity.flags |= 6;
        dstr_voice(3);                                  // 0x20abd9c(3)
        Rebirth_Play(dstr_women() ? 100 : 0x67);
        for (int i = 0; i < 6; i++) Rebirth_StepRoot(0, 0x400, 7);
        // falls into 1
    case 1:
        g_playerEntity.action_state = (unsigned char)(g_playerEntity.action_state + Rebirth_StepRoot(0, 0x400, 7));
        if (g_playerEntity.animation_frame_id < 9) {
            tyrant_load_fx_anchor(-1500);
            Effect_CreateBillboard(0, 0, 0, &g_playerEntity.scaMatrixData.localMatrix, &g_playerPosScratch, 0);
        }
        if (0x5f < g_playerEntity.animation_frame_id) {
            g_playerPosScratch = *reinterpret_cast<VECTOR*>(static_cast<uintptr_t>(g_deadMoveValue) + 0x14);
            Effect_CreateBillboard(0, 0, 0, &g_playerEntity.scaMatrixData.localMatrix, &g_playerPosScratch, 0);
        }
        return true;
    case 2:
        // 0x2143cc0 + 0xf43 = 1: not identified - not ported
        g_playerEntity.health = -1;
        return true;
    default:
        return true;
    }
}
