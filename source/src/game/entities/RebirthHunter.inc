// ============================================================================
// RebirthHunter.inc - REBIRTH MODE: Deadly Silence's Hunter (DS 0x202bb88-
// 0x2031140, update 0x202fe98 in kind table 0x211d024). Included at the end
// of Hunter.cpp; entered from hunter_update while DSH is true (the Hunter's
// DS moves, REBIRTH/RBHUNTER.ANM, are read - RebirthEnemy.cpp).
// Research/DS_Rebirth/hunter_diff.md lists every DS routine against the PC's.
//
// The DS Hunter is the PC Hunter rebuilt: the same state bytes, tables and
// decisions, but
// - every animation is a DS move picked from table 0x212ca24 by the PC
//   animation number (dsh_anim, 0x203035c), which also gives the two frames
//   between which that move's claws can hit (+0x17a / +0x17b);
// - every step is 0x209109c with the move's own root motion (flags 5: x and
//   z; 7: the height too) where the PC adds a speed along the facing, so the
//   leaps have no ballistic arc of their own;
// - the reach tests are a box at a part's place, only while the player is
//   free (0x20ad804) and inside that move's frame window;
// - a hit reaction turns the Hunter to the player's back-facing
//   (0x2090b2c), the PC's tints and "recentre on a joint" are gone, and the
//   player's own handler plays the kill (RebirthHunter_PlayerKill, 0x202bb88,
//   which the DS set-up puts in the player's state 7 table at [6]).
// So nothing below calls into the PC routines: the DS tables are whole.
//
// DS body -> ours: the DS keeps the Hunter's own fields in a block at +0x17c
// (0x2137338): +0 partner, +6 path latch, +8 airborne word, +0xa / +0xc leap
// target, +0xe part, +0x10 step, +0x12 room hit, +0x14 pounce latch, +0x15 /
// +0x16 hit counters, +0x17 strafe, +0x19 approach count, +0x1a poise, +0x1b
// re-pause, +0x1c leap flag - the PC's H_* fields; +0x18 (the wander turn
// counter), +0x1d (blown apart) and +0x17a / +0x17b (the hit window) have no
// PC field and live in s_dshExtra. DS part numbers go through table
// 0x211c604 (our part -> DS node), so `part` below is our own part number.
// ============================================================================
#include <math.h>

int  Rebirth_StepRoot(unsigned int mode, int blendStep, unsigned int flags);    // RebirthPlayer.cpp (0x2090c30)

static struct DshExtra {
    unsigned char winLo, winHi;     // +0x17a / +0x17b: the playing move's hit frames (0x212ca24)
    unsigned char turnCount;        // +0x17c + 0x18: entity_update_wander_turn's counter
    unsigned char gib;              // +0x17c + 0x1d: killed by weapon 7 or 10 - parts 4..9 gone
} s_dshExtra[30];
static inline DshExtra* dsh_x(void)
{
    const int i = (int)(ENTITY - g_EnemiesList);
    return &s_dshExtra[(i >= 0 && i < 30) ? i : 0];
}
#define DSH_WIN_LO (dsh_x()->winLo)
#define DSH_WIN_HI (dsh_x()->winHi)
#define DSH_TURN   (dsh_x()->turnCount)
#define DSH_GIB    (dsh_x()->gib)

// A DS Hunter has caught the player (pounce bite): the player's state 7 /
// frame 6 runs the DS handler below, with the DS player's moves.
bool g_rebirthHunterGrab = false;

// ---- 0x212ca24: PC animation number -> DS move (file order in em0600), and
// the frames between which that move can hit ---------------------------------
static const unsigned char dsh_anim_tbl[30][4] = {
    {  0, 0x01,  0,  0 }, {  1, 0x02,  0,  0 }, { 14, 0x03,  0,  0 }, { 15, 0x04,  0,  0 },
    {  4, 0x05,  6,  9 }, { 19, 0x06,  0,  0 }, { 16, 0x07,  0,  0 }, { 17, 0x08,  0,  0 },
    {  5, 0x09, 13, 20 }, {  6, 0x0a,  0,  0 }, {  7, 0x0b,  0,  0 }, {  8, 0x0c, 13, 20 },
    {  9, 0x0d,  0,  0 }, { 10, 0x0e,  0,  0 }, { 18, 0x0f,  0,  0 }, {  2, 0x10,  0,  0 },
    { 16, 0x11,  0,  0 }, { 17, 0x12,  0,  0 }, { 13, 0x13, 28, 30 }, {  3, 0x14,  0,  0 },
    {  0, 0x15,  0,  0 }, { 18, 0x16,  0,  0 }, { 11, 0x17,  0,  0 }, { 12, 0x18,  0,  0 },
    { 12, 0x19,  0,  0 }, { 22, 0x1a,  0,  0 }, { 23, 0x1b,  0,  0 }, { 24, 0x1d,  0,  0 },
    { 25, 0x1e,  0,  0 }, { 26, 0x1f,  0,  0 },
};

// 0x203035c(e, anim, frame): the DS move of a PC animation number (the first
// row when the number is not in the table), loaded afresh with its root
// count cleared (0x2055948 -> 0x20a04b8, 0x2091184), the hit window, and the
// frame counter; a start frame f > 0 puts the move on f - 1 and takes one
// plain step at blend 0x1000.
static void dsh_anim(int anim, int frame)
{
    int i = 0;
    while (i < 30 && anim != dsh_anim_tbl[i][1]) i++;
    if (i == 30) i = 0;
    RebirthEnemy_Force(dsh_anim_tbl[i][0]);
    DSH_WIN_LO = dsh_anim_tbl[i][2];
    DSH_WIN_HI = dsh_anim_tbl[i][3];
    ENTITY->animation_frame_id = (unsigned char)frame;
    if (frame != 0) {
        ENTITY->animation_frame_id = (unsigned char)(frame - 1);
        RebirthEnemy_SetPosition(frame - 1);
        RebirthEnemy_StepRoot(0, 0x1000, 0);
    }
}
#define DSH_ANIM(frame) dsh_anim(ENTITY->animationId, (frame))

static inline int dsh_step(unsigned int mode, int blendStep, unsigned int flags)   // 0x209109c
{
    return RebirthEnemy_StepRoot(mode, blendStep, flags);
}

// 0x20304c8(n, volume): the Hunter's sound n - DS sound 96 + n, or 104 + n
// by the switch 0x20b6b5c (the DS's own sound bank; which setting the switch
// is was not traced). The numbers are the PC's Snd_em numbers, so the PC's
// sound plays.
static void dsh_snd(int n)
{
    Snd_em((unsigned char)n);
}

// 0x20ad804: is the player free to be attacked (as Zombie.cpp's
// dsz_player_free; the DS's two bytes at 0x2147cc0 + 0x542 / + 0x543 are not
// mapped, so that part of the test is not here).
static bool dsh_player_free(void)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return false;
    if (g_playerEntity.health < 0) return false;
    if (g_playerEntity.animationId != 1) return false;
    return (g_main_state_flags & 0x01000900) == 0;
}

// 0x20d95c4 at a part's place (0x209fbf0 -> 0x27e003c): the player within
// `radius` of it on both floor axes, the sums cut to 16 bits - the PC's
// FUN_0048ae00 without its offset.
static bool dsh_reach(int part, int radius)
{
    const int* t = H_JOINTS[part].world.t;
    if ((unsigned int)(radius << 1) < ((unsigned int)(radius + (PLAYER_T_INT[0] - t[0])) & 0xffffu)) return false;
    return ((unsigned int)(radius + (PLAYER_T_INT[2] - t[2])) & 0xffffu) <= (unsigned int)(radius << 1);
}

// In the window of the playing move (+0x17a <= +0xa2 <= +0x17b)?
static bool dsh_in_window(void)
{
    return DSH_WIN_LO <= ENTITY->animation_frame_id && ENTITY->animation_frame_id <= DSH_WIN_HI;
}

// 0x2090b2c: the player's facing turned round - what a hit Hunter faces.
static short dsh_player_back(void)
{
    return (short)((g_playerEntity.directionAngle + 0x800) & 0xfff);
}

// 0x20d9c80, the DS's ballistic step (the PC's entity_ballistic_step with
// the DS's own turn: `fwd` along the facing as 0x1ffd504 does, then the
// height by vy0 + gravity * the air count at death_timer, cut to 16 bits;
// landed when the height passes groundY - the count goes up while it has not).
static int dsh_ballistic(int fwd, int vy0, int gravity, int groundY)
{
    const int a = ENTITY->angle;
    ENTITY->scaMatrixData.localMatrix.t[0] += (short)((RebirthEnemy_Cos(a) * (short)fwd) / 0x1000);
    ENTITY->scaMatrixData.localMatrix.t[2] += (short)((-RebirthEnemy_Sin(a) * (short)fwd) / 0x1000);
    const int vy = (short)(gravity * (int)ENTITY->death_timer + vy0);
    ENTITY->scaMatrixData.localMatrix.t[1] -= vy;
    if (groundY < ENTITY->scaMatrixData.localMatrix.t[1]) {
        ENTITY->scaMatrixData.localMatrix.t[1] = groundY;
        return vy;
    }
    ENTITY->death_timer++;
    return 0;
}

static void dsh_distance(void)      // |dx| + |dz| to the player -> 0x27e0018
{
    const int dz = PLAYER_T_INT[2] - H_POS_T[2];
    const int dx = PLAYER_T_INT[0] - H_POS_T[0];
    g_playerDisplacement = (dz < 0 ? -dz : dz) + (dx < 0 ? -dx : dx);
}

static void dsh_wander(int turnStep)        // 0x1ffd338 on the block's +0x10 / +0x12 / +0x18
{
    entity_update_wander_turn(H_STEP_WORD, (unsigned char*)((char*)ENTITY + 0x180),
                              &DSH_TURN, (unsigned short)turnStep, 0x3C);
}

// The two effects every hit reaction of a scripted Hunter (flag 0x40) makes
// at part 1 (0x209fbf0(0x211c604[1]), then 0x2018204(9,6) and (3,8)).
static void dsh_scripted_hit_effects(void)
{
    hunter_seed_from_dead_move();
    void* const m = (void*)&H_JOINTS[1].world;
    Effect_CreateBillboard(9, 6, 0, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(3, 8, 0, m, &g_playerPosScratch, 0);
}

static void dsh_scd_done(void)      // Flg_on(g_SysFlags, +0xbf); behaviour 0 / 0
{
    Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
    ENTITY->action_behavior = 0;
    ENTITY->action_state = 0;
}

static void dsh_to_state1(int ignore, int behavior)     // +0x90..0x93 = 1, ignore, behavior, 0
{
    ENTITY->state = 1;
    ENTITY->ignore_player_flag = (unsigned char)ignore;
    ENTITY->action_behavior = (unsigned char)behavior;
    ENTITY->action_state = 0;
}

// ============================================================================
// The hit reactions - state 2, table 0x211c6b8
// ============================================================================

// 0x202ccd0 - slots 0 / 1 / 3 (PC hunter_act_swipe). DS: the step carries
// root motion; no zombie_check_special_weapon; the end goes back to
// behaviour 0 (the PC: 1); the "hit twice" back step needs only the second
// count non-zero and bit 3 of g_RandSeed (the PC: the count exactly 2).
static void dsh_act_flinch(void)
{
    ENTITY->animationId = (ENTITY->action_behavior == 0) ? 3 : 4;
    const unsigned char sub = ENTITY->action_state;
    if (sub == 0) {
        ENTITY->action_state = 1;
        H_SPEED_W = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        DSH_ANIM(0);
        dsh_snd(6);
        if ((ENTITY->behavior_flags & 0x40) != 0) dsh_scripted_hit_effects();
    } else if (sub != 1) {
        if (sub != 2) return;
        int turn = turn_toward_target(PLAYER_T, 0x20);
        g_playerDisplacement = turn >> 5;
        if ((rand() & 1) == 0) {
            turn = turn_toward_target(PLAYER_T, 0x80);
            g_playerDisplacement = turn >> 7;
            if (g_playerDisplacement == 0) {
                ENTITY->action_behavior = (unsigned char)(ENTITY->action_behavior + 5);
                ENTITY->ignore_player_flag = 1;
            } else {
                ENTITY->ignore_player_flag = 0;
            }
        }
        if ((ENTITY->behavior_flags & 2) != 0) {
            const unsigned char roll = (unsigned char)(rand() & 1);
            g_playerDisplacement = roll;
            ENTITY->ignore_player_flag = roll;
            ENTITY->action_behavior = (unsigned char)(roll * 4 + 2);
            ENTITY->status_flags &= 0x1F;
        }
        ENTITY->player_pos_x = (short)PLAYER_T_INT[0];
        ENTITY->player_pos_z = (short)PLAYER_T_INT[2];
        ENTITY->hit_state = 0;
        if ((ENTITY->behavior_flags & 0x40) == 0) {
            dsh_to_state1(0, 0);
        } else {
            dsh_scd_done();
        }
        if (H_DEATH_CNT_A == 0) return;
        if (H_DEATH_CNT_B == 0) return;
        if ((g_RandSeed & 8) == 0) return;
        H_DEATH_CNT_A = 0;
        H_DEATH_CNT_B = 0;
        ENTITY->status_flags &= 0x1F;
        dsh_to_state1(1, 10);
        return;
    }
    ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)dsh_step(0, 0x200, 5));
}

// 0x202c5dc - slots 2 / 8 (PC hunter_act_pounce). DS: turned to the
// player's back-facing, blend 0, one move stepped at blend 0x1000 with its
// root motion; none of the PC's speeds, its landing sound or its turns for
// flags 8 / 9.
static void dsh_act_thrown(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->angle = dsh_player_back();
        ENTITY->blend_counter = 0;
        ENTITY->animationId = 7;
        DSH_ANIM(0);
        dsh_snd(6);
    }
    if (dsh_step(0, 0x1000, 5) != 0) {
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        H_TICKS = (short)(((unsigned short)rand() & 0x20) + 0x1E);
        H_SPEED_W = 0;
        ENTITY->animationId = (unsigned char)(ENTITY->animationId + 1);
        DSH_ANIM(0);
        ENTITY->action_behavior = 4;
        ENTITY->action_state = 6;
        if ((ENTITY->behavior_flags & 8) != 0) {
            ENTITY->behavior_flags = 2;
        }
        if ((ENTITY->behavior_flags & 0x40) != 0) dsh_scd_done();
    }
}

// 0x202c76c - slot 4 (PC hunter_act_leapattack): knocked out of the air.
// DS: starts turned to the player's back-facing with speed -256 (so the
// arc's half speed carries it backwards); the landing is animation 8 at
// blend 0x1000; lying is animation 6; the rise (0xf) has root motion and
// none of the PC's turning or sliding; from its frame 0x16 it can be hit
// again.
static void dsh_act_shot_down(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->death_timer = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 7;
        H_SPEED_W = 0xff00;
        ENTITY->angle = dsh_player_back();
        DSH_ANIM(0);
        dsh_snd(6);
        if ((ENTITY->behavior_flags & 0x40) != 0) dsh_scripted_hit_effects();
        // fall through
    case 1:
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)dsh_step(0, 0x200, 0));
        // fall through
    case 2:
        if (dsh_ballistic((short)H_SPEED_W / 2, 0, -50, 0) != 0) {
            ENTITY->action_state = 3;
        }
        break;
    case 3:
        ENTITY->action_state = 4;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0;
        ENTITY->animationId = 8;
        DSH_ANIM(0);
        // fall through
    case 4:
        if (dsh_step(0, 0x1000, 5) != 0) {
            ENTITY->action_state = 5;
            ENTITY->timing_control = 0;
            ENTITY->blend_counter = 3;
            ENTITY->animationId = 6;
            H_TICKS = (short)(((unsigned short)rand() & 0x20) + 0x2D);
            H_SPEED_W = 0;
            ENTITY->hit_state = 0;
            DSH_ANIM(0);
        }
        break;
    case 5:
        ENTITY->status_flags = (unsigned char)((ENTITY->status_flags & 0x1F) | 0x20);
        dsh_step(0, 0x400, 5);
        dsh_distance();
        if (H_TICKS == 3 && (rand() & 1) != 0) {
            ENTITY->action_state = 0;
            ENTITY->action_behavior = 6;
        }
        {
            const short prev = H_TICKS;
            H_TICKS = (short)(H_TICKS - 1);
            if (prev == 0) ENTITY->action_state = 6;
        }
        break;
    case 6:
        ENTITY->action_state = 7;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 0xF;
        ENTITY->hit_state = 1;
        if ((g_RandSeed & 1) != 0 && (ENTITY->behavior_flags & 0xF) != 7) {
            H_LEAP_FLAG |= 1;
        }
        DSH_ANIM(0);
        // fall through
    case 7: {
        const int done = dsh_step(0, 0x400, 5);
        g_playerDisplacement = done;
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)done);
        if (ENTITY->animation_frame_id > 0x15) {
            ENTITY->hit_state = 0;
            ENTITY->status_flags |= 0x40;
        }
        break;
    }
    case 8:
        if ((ENTITY->behavior_flags & 0x40) == 0) {
            dsh_to_state1(0, 2);
            if ((H_LEAP_FLAG & 1) != 0) {
                dsh_to_state1(1, 6);
                H_LEAP_FLAG &= 0xFE;
            }
        } else {
            dsh_scd_done();
        }
        H_GRAB_WORD = 0;
        H_SPEED_W = 0;
        ENTITY->player_pos_x = (short)PLAYER_T_INT[0];
        ENTITY->player_pos_z = (short)PLAYER_T_INT[2];
        ENTITY->hit_state = 0;
        ENTITY->status_flags |= 0x40;
        break;
    }
}

// 0x202c454 - slot 5 (PC hunter_act_flurry). DS: animation 8 from its frame
// 0x18 at blend 1, stepped twice as fast (blend 0x800) with no root motion;
// the blood at part 3 every update (0x20182bc - in the blood colour).
static void dsh_act_writhe(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        H_SPEED_W = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 1;
        ENTITY->animationId = 8;
        DSH_ANIM(0x18);
        dsh_snd(6);
    }
    hunter_seed_from_dead_move();
    Effect_CreateBillboard(0, 0, 0, (void*)&H_JOINTS[3].world, &g_playerPosScratch, 0);
    if (dsh_step(0, 0x800, 0) != 0) {
        ENTITY->action_behavior = 4;
        ENTITY->action_state = 6;
        if ((ENTITY->behavior_flags & 0x40) != 0) dsh_scd_done();
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 6;
        H_TICKS = 9;
        H_SPEED_W = 0;
        ENTITY->hit_state = 0;
        DSH_ANIM(0);
    }
}

// 0x202c35c - slot 6 (PC hunter_act_holdplayer). DS: root motion; from
// frame 0x16 it can be hit again.
static void dsh_act_rise(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        H_SPEED_W = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 0x16;
        ENTITY->hit_state = 1;
        DSH_ANIM(0);
    }
    if (dsh_step(0, 0x200, 5) != 0) {
        dsh_to_state1(0, 2);
        H_SPEED_W = 0;
        ENTITY->hit_state = 0;
    }
    if (ENTITY->animation_frame_id > 0x15) {
        ENTITY->hit_state = 0;
        ENTITY->status_flags |= 0x40;
    }
}

static void (*const dsh_act_table[9])(void) = {     // 0x211c6b8
    dsh_act_flinch, dsh_act_flinch, dsh_act_thrown, dsh_act_flinch, dsh_act_shot_down,
    dsh_act_writhe, dsh_act_rise, NULL, dsh_act_thrown
};

// 0x202fbb4 - state 2 (PC hunter_behavior_dispatch): the same.
static void dsh_state_damaged(void)
{
    if (ENTITY->ignore_player_flag == 0) {
        H_DEATH_CNT_B++;
        if (H_DEATH_CNT_A == 0) H_DEATH_CNT_A = 0x32;
        ENTITY->state = 2;
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_state = 0;
        ENTITY->action_behavior = hunter_behavior_seed_tbl[ENTITY->hit_state & 7];     // 0x212c9c4 [(hit & 7) - 1]
        ENTITY->action_behavior =
            (unsigned char)(ENTITY->action_behavior + ((turn_toward_target(PLAYER_T, 0x400) >> 10) & 1));
        if (H_GRAB_WORD != 0) {
            const unsigned char saved = ENTITY->action_behavior;
            ENTITY->action_behavior = 4;
            if (H_POS_T[1] > -500) {
                H_POS_T[1] = 0;
                H_GRAB_WORD = 0;
                ENTITY->action_behavior = saved;
            }
        }
        if ((ENTITY->status_flags & 0xE0) == 0x20) ENTITY->action_behavior = 5;
        if ((ENTITY->behavior_flags & 8) != 0) ENTITY->action_behavior = 8;
    }
    if (ENTITY->action_behavior < 9 && dsh_act_table[ENTITY->action_behavior] != NULL) {
        dsh_act_table[ENTITY->action_behavior]();
    }
}

// ============================================================================
// The deaths - state 3, table 0x211c638
// ============================================================================

// 0x202c120 (PC hunter_death_fall_driver). DS: turned to the player's
// back-facing; blend 3, steps at 0x400 with root motion (and the PC's
// add-speed behind); the health is made -1 only when it was not below 0;
// the three effects of a scripted Hunter end with the blood colour one.
static void dsh_death_driver(void)
{
    switch (ENTITY->action_state) {
    case 0:
        if (H_HEALTH >= 0) H_HEALTH = -1;
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        H_TICKS = 0x46;
        ENTITY->angle = dsh_player_back();
        DSH_ANIM(0);
        dsh_snd(7);
        if ((ENTITY->behavior_flags & 0x40) != 0) {
            dsh_scripted_hit_effects();
            Effect_CreateBillboard(0, 0, 0, (void*)&H_JOINTS[1].world, &g_playerPosScratch, 0);
        }
        // fall through
    case 1:
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)dsh_step(0, 0x400, 5));
        RebirthEnemy_AddSpeed(0x800);
        break;
    case 2:
        // DS: 0x20555b4(e), its corpse shadow set-up, where the PC colours it.
        BillboardSetColor((short*)((char*)ENTITY + 0xE4), 1, 2, 0x00FFFF50);
        BillboardAdjSize((short*)((char*)ENTITY + 0xE4), -100, -100);
        Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);       // 0x20b3864
        ENTITY->action_state = 3;
        ENTITY->status_flags |= 0x0A;
        H_SPEED_W = 0;
        break;
    case 3:
        BillboardAdjSize((short*)((char*)ENTITY + 0xE4), 12, 12);
        H_TICKS = (short)(H_TICKS - 1);
        if (H_TICKS == 0) ENTITY->action_state = 4;
        break;
    case 4:
        if ((ENTITY->behavior_flags & 0x40) != 0) {
            Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
        }
        break;
    }
}

// 0x202f8f4 - slots 0 / 1 / 3 (PC hunter_death_fall). DS: animation 0x1b;
// no scream latch, no recentring.
static void dsh_death_fall(void)
{
    ENTITY->animationId = 0x1b;
    H_SPEED_W = 0;
    dsh_death_driver();
    if (ENTITY->animation_frame_id == 0x32 || ENTITY->animation_frame_id == 0x24) dsh_snd(7);
    if (ENTITY->animation_frame_id == 0x4B) dsh_snd(4);
}

// 0x202f880 - slot 2 (PC hunter_death_thrash). DS: animation 0x1a; the
// speed is 250 for three frames, then 0 (the PC: 70).
static void dsh_death_thrash(void)
{
    ENTITY->animationId = 0x1a;
    H_SPEED_W = 0;
    if (ENTITY->animation_frame_id < 3) H_SPEED_W = 0xFA;
    dsh_death_driver();
    if (ENTITY->animation_frame_id == 0x0D || ENTITY->animation_frame_id == 0x17) dsh_snd(4);
}

// 0x202bf70 - slot 4 (PC hunter_death_pounce): killed in the air. DS:
// turned to the player's back-facing; blend 3 and steps at 0x400; the
// landing (0x12) has root motion.
static void dsh_death_air(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->death_timer = 0;
        ENTITY->blend_counter = 3;
        H_TICKS = 0x46;
        ENTITY->animationId = 0x11;
        ENTITY->angle = dsh_player_back();
        DSH_ANIM(0);
        dsh_snd(7);
        // fall through
    case 1:
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)dsh_step(0, 0x400, 0));
        // fall through
    case 2:
        if (dsh_ballistic((short)H_SPEED_W / 2, 0, -50, 0) != 0) {
            ENTITY->action_state = 3;
            H_SPEED_W = 0;
            H_GRAB_WORD = 0;
        }
        break;
    case 3:
        ENTITY->action_state = 4;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 0x12;
        DSH_ANIM(0);
        dsh_snd(4);
        // fall through
    case 4:
        if (dsh_step(0, 0x400, 5) != 0) {
            ENTITY->action_behavior = 0;
            ENTITY->action_state = 2;
        }
        break;
    }
}

// 0x202f854 - slot 5 (PC hunter_death_settle). DS: animation 0x1b, no recentring.
static void dsh_death_settle(void)
{
    ENTITY->animationId = 0x1b;
    H_SPEED_W = 0;
    dsh_death_driver();
}

// 0x202f834 -> 0x202be2c - slot 6 (PC hunter_death_collapse): killed lying
// down. DS: its own entry - animation 8 from frame 0x18 - then the driver
// from its step on.
static void dsh_death_collapse(void)
{
    H_SPEED_W = 0;
    if (ENTITY->action_state == 0) {
        if (H_HEALTH >= 0) H_HEALTH = -1;
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        H_TICKS = 0x46;
        ENTITY->animationId = 8;
        DSH_ANIM(0x18);
        dsh_snd(7);
        if ((ENTITY->behavior_flags & 0x40) != 0) {
            dsh_scripted_hit_effects();
            Effect_CreateBillboard(0, 0, 0, (void*)&H_JOINTS[1].world, &g_playerPosScratch, 0);
        }
    }
    dsh_death_driver();
}

static void (*const dsh_death_table[8])(void) = {       // 0x211c638
    dsh_death_fall, dsh_death_fall, dsh_death_thrash, dsh_death_fall, dsh_death_air,
    dsh_death_settle, dsh_death_collapse, NULL
};

// 0x202f974 - state 3 (PC hunter_death_dispatch). DS: a kill by weapon 7 or
// 10 (hit_state bits 3-6) sets the blown-apart flag, and while it is set
// parts 4..9 are hidden every update (their DS nodes scaled to nothing and
// their drawn bit cleared); the PC's scream latch is gone. (The DS's +0x1e,
// set only by Master of Knifing's own kill, would keep slot 6 from being
// chosen - never set here.)
static void dsh_state_death(void)
{
    if (ENTITY->ignore_player_flag == 0) {
        ENTITY->state = 3;
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_state = 0;
        ENTITY->action_behavior = hunter_behavior_seed_tbl[ENTITY->hit_state & 7];
        if ((ENTITY->hit_state & 3) != 2) {
            ENTITY->action_behavior =
                (unsigned char)(ENTITY->action_behavior + ((turn_toward_target(PLAYER_T, 0x400) >> 10) & 1));
        }
        {
            const unsigned int weapon = (ENTITY->hit_state >> 3) & 0xf;
            if (weapon == 7 || weapon == 10) DSH_GIB = 1;
        }
        if (H_GRAB_WORD != 0) {
            const unsigned char saved = ENTITY->action_behavior;
            ENTITY->action_behavior = 4;
            if (H_POS_T[1] > -500) {
                H_POS_T[1] = 0;
                H_GRAB_WORD = 0;
                ENTITY->action_behavior = saved;
            }
        }
        if ((ENTITY->status_flags & 0xE0) == 0x20) ENTITY->action_behavior = 6;
        Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);       // 0x20b3864
    }
    if (ENTITY->action_behavior < 8 && dsh_death_table[ENTITY->action_behavior] != NULL) {
        dsh_death_table[ENTITY->action_behavior]();
    }
    if (DSH_GIB != 0) {
        for (int part = 4; part < 10 && part < ENTITY->jointCount; part++) {
            H_JOINTS[part].flags &= 0xFE;
        }
    }
}

// ============================================================================
// The behaviours - state 1, table 0x211c6dc
// ============================================================================

// 0x202ea88 - PC hunter_idle_stand. DS: loops with root motion.
static void dsh_idle_stand(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->animationId = 0x15;
        H_TICKS = 0x1E;
        ENTITY->blend_counter = 7;
        H_SPEED_W = 0;
        H_JOINT_SEL = 0;
        DSH_ANIM(0);
    }
    dsh_step(1, 0x200, 5);
    const short prev = H_TICKS;
    H_TICKS = (short)(H_TICKS - 1);
    if (prev == 0) {
        if ((ENTITY->behavior_flags & 0x10) == 0) {
            ENTITY->ignore_player_flag = 0;
            ENTITY->action_behavior = 1;
            ENTITY->action_state = 0;
        } else {
            H_TICKS = 200;
        }
    }
}

// 0x202ea00 - PC hunter_idle_walk. DS: loops with root motion.
static void dsh_idle_walk(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->animationId = 1;
        ENTITY->blend_counter = 7;
        H_SPEED_W = 0;
        H_JOINT_SEL = 0;
        DSH_ANIM(0);
    }
    dsh_step(1, 0x200, 5);
}

static void (*const dsh_idle_variant_table[8])(void) = {        // 0x211c674
    dsh_idle_stand, dsh_idle_walk, dsh_idle_stand, NULL,
    dsh_idle_walk, dsh_idle_walk, dsh_idle_walk, dsh_idle_stand
};

static void dsh_behavior_idle(void)         // 0x202eb70
{
    void (*const fn)(void) = dsh_idle_variant_table[ENTITY->behavior_flags & 7];
    if ((ENTITY->behavior_flags & 0xF) < 8 && fn != NULL) fn();
}

// 0x202e888 - behaviour 1 (PC hunter_behavior_chase). DS: the animation,
// the speed word and the height (0) are set on entry only; the walk is the
// move's root motion, looping - no add-speed; step sounds at frames 10 and
// 30 (the PC: 1 and 32).
// The DS takes the wander turn BEFORE it copies the player's place into the
// place scratch (0x27e0054), so its turn aims at whatever the scratch held,
// and holds a turn for the count the path search left in 0x27e0024 (the
// PC: 6). Ours: the count as the DS; the place is the player's (the PC's
// order) - what the DS scratch holds at that point was not traced.
static void dsh_behavior_chase(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 0x10;
        H_SPEED_W = 0x28;
        H_POS_T[1] = 0;
        H_JOINT_SEL = 0;
        DSH_ANIM(0);
    } else if (ENTITY->action_state != 1) {
        return;
    }
    dsh_step(1, 0x400, 5);
    g_playerPosScratch.x = PLAYER_T_INT[0];
    g_playerPosScratch.y = PLAYER_T_INT[1];
    g_playerPosScratch.z = PLAYER_T_INT[2];
    dsh_wander(0x18);
    if (ENTITY->animation_frame_id == 10) dsh_snd(0);
    if (ENTITY->animation_frame_id == 30) dsh_snd(0);
    dsh_distance();
    if (g_playerDisplacement < 2000) {
        entity_rotate_toward_target(PLAYER_T, 0x18);
    }
    g_playerPosScratch.x = PLAYER_T_INT[0];
    g_playerPosScratch.y = PLAYER_T_INT[1];
    g_playerPosScratch.z = PLAYER_T_INT[2];
}

// 0x202d73c - behaviour 2 (PC hunter_behavior_approach): the run. DS: root
// motion, looping; the entry update does not step; it ends when the move
// has come round four times and is on frame 0x10 with bits 2-3 of
// g_RandSeed not both clear (the PC: after 90 updates); sounds at frames 7
// and 0x15; the close turn is 0x40 a frame (the PC: 0x60). The wander turn
// reads the place scratch as it was left (see dsh_behavior_chase).
static void dsh_behavior_run(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 2;
        H_SPEED_W = 0xF0;
        H_JOINT_SEL = 0;
        H_APPROACH_CNT = 0;
        DSH_ANIM(0);
        return;
    }
    if (ENTITY->action_state != 1) return;
    if (dsh_step(1, 0x200, 5) != 0) {
        H_APPROACH_CNT = (unsigned char)(H_APPROACH_CNT + 1);
    }
    if ((signed char)H_APPROACH_CNT > 3 && ENTITY->animation_frame_id == 0x10 && (g_RandSeed & 0xc) != 0) {
        ENTITY->action_behavior = 1;
        ENTITY->action_state = 0;
    }
    if (ENTITY->animation_frame_id == 7) dsh_snd(1);
    if (ENTITY->animation_frame_id == 0x15) dsh_snd(1);
    g_playerPosScratch.x = PLAYER_T_INT[0];
    g_playerPosScratch.y = PLAYER_T_INT[1];
    g_playerPosScratch.z = PLAYER_T_INT[2];
    dsh_wander(0x60);
    dsh_distance();
    if (g_playerDisplacement < 4000) {
        entity_rotate_toward_target(PLAYER_T, 0x40);
    }
}

static void dsh_behavior_nop(void)          // 0x202e884
{
}

// ---- behaviour 4, the claw swipe: table 0x211c624 (no recentring after) -----
static void dsh_atk_start(void)             // 0x202e7f0 (PC hunter_atk_start)
{
    ENTITY->action_state = 1;
    ENTITY->timing_control = 0;
    ENTITY->blend_counter = 7;
    H_SPEED_W = 0;
    ENTITY->animationId = 5;
    DSH_ANIM(0);
}

// 0x202e68c (PC hunter_atk_swing). DS: root motion; the hit needs the
// player free and the move's window (frames 6..9 - the PC: 4..11), and
// takes 10 whatever the playthrough (0x203049c(0) through 0x20ad71c).
static void dsh_atk_swing(void)
{
    if (dsh_step(0, 0x200, 5) == 0) {
        if ((ENTITY->behavior_flags & 0x40) == 0 && dsh_player_free() && dsh_in_window()) {
            const bool hit = dsh_reach(9, 800);
            player_distance_z = hit;
            if (hit) {
                dsh_snd(5);
                g_playerEntity.isBeingAttackedFlag = 1;
                g_playerEntity.animationId = 2;
                g_playerEntity.animFrameId = 0;
                g_playerEntity.action_behavior = 100;
                g_playerEntity.action_state = 0;
                ENTITY->action_state = 2;
                g_playerEntity.health = (short)(g_playerEntity.health - 10);
                // DS: 0x20abd88(0), the player's voice 0 (no twin found).
            }
        }
    } else {
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1);
        if ((ENTITY->behavior_flags & 0x40) == 0) {
            dsh_to_state1(0, 1);
        }
    }
}

// 0x202e5b0 (PC hunter_atk_lunge). DS: the blood sprite sits half way from
// part 9 to the player; no tint.
static void dsh_atk_lunge(void)
{
    H_SPEED_W = 200;
    RebirthEnemy_AddSpeed(0x52C);
    ENTITY->action_state = 3;
    H_TICKS = 4;
    g_matrixScratch = H_JOINTS[9].world;
    g_matrixScratch.t[0] += (PLAYER_T_INT[0] - g_matrixScratch.t[0]) / 2;
    g_matrixScratch.t[2] += (PLAYER_T_INT[2] - g_matrixScratch.t[2]) / 2;
    hunter_seed_from_dead_move();
    Effect_CreateBillboard(0, 0, 0, (void*)&g_matrixScratch, &g_playerPosScratch, 0);
}

static void dsh_atk_recover(void)           // 0x202e530 (PC hunter_atk_recover; root motion)
{
    ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)dsh_step(0, 0x200, 5));
    if (H_TICKS != 0) {
        H_TICKS = (short)(H_TICKS - 1);
        PLAYER_T_INT[0] += (short)ENTITY->speed.x;
        PLAYER_T_INT[2] += (short)ENTITY->speed.z;
    }
}

// 0x202e3fc (PC hunter_atk_finish). DS: the partner test reads bit 7 of the
// partner's health word (ldrsh, ands #0x80) where the PC asks health >= 0.
static void dsh_atk_finish(void)
{
    ENTITY->state = 1;
    ENTITY->ignore_player_flag = 0;
    bool chain = ((unsigned int)rand() & 3) == 0;
    if ((ENTITY->behavior_flags & 0xF) == 0 && (H_PARTNER->health & 0x80) == 0) {
        chain = (rand() & 1) != 0;
    }
    if ((ENTITY->behavior_flags & 0xF) == 7) chain = false;
    g_animFrameIdSave = chain;
    ENTITY->ignore_player_flag = chain;
    ENTITY->action_behavior = (unsigned char)(chain * 5 + 1);
    ENTITY->action_state = 0;
}

static void (*const dsh_attack_sub_table[6])(void) = {      // 0x211c624
    dsh_atk_start, dsh_atk_swing, dsh_atk_lunge, dsh_atk_recover, dsh_atk_finish, NULL
};

static void dsh_behavior_attack(void)       // 0x202e850
{
    if (ENTITY->action_state < 6 && dsh_attack_sub_table[ENTITY->action_state] != NULL) {
        dsh_attack_sub_table[ENTITY->action_state]();
    }
}

// ---- behaviour 5, the leap at the neck: table 0x211c614 ----------------------
// 0x202e284 (PC hunter_pounce_start). DS: speed 0 - the leap is the move's
// root motion (the PC: 300 along the facing).
static void dsh_pounce_start(void)
{
    ENTITY->action_state = 1;
    ENTITY->timing_control = 0;
    ENTITY->blend_counter = 7;
    H_SPEED_W = 0;
    if ((ENTITY->behavior_flags & 0x40) == 0) {
        ENTITY->animationId = (unsigned char)(0xC - ((signed char)H_JOINT_SEL - 6));
    } else {
        ENTITY->animationId = 0xC;
    }
    DSH_ANIM(0);
    dsh_snd(2);
}

// 0x202e0f0 (PC hunter_pounce_bite). DS: steps first, with root motion on
// all three axes; the catch needs the player alive and free and the move's
// window (frames 13..20 - the PC: 7..14, and the head not yet taken); the
// player's hit byte is 1 or 2 by which way they face (0x20d9818), and picks
// their death move (RebirthHunter_PlayerKill); the sprite's offset is 200
// back along the part; no tint.
static void dsh_pounce_bite(void)
{
    ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)dsh_step(0, 0x200, 7));
    if ((ENTITY->behavior_flags & 0x40) == 0 && g_playerEntity.health > 0 && dsh_player_free() && dsh_in_window()) {
        const int part = H_JOINT_SEL & 15;
        const bool hit = dsh_reach(part, 700);
        player_distance_z = hit;
        if (hit) {
            g_playerEntity.isBeingAttackedFlag = (unsigned char)(is_facing_toward_entity(&g_playerEntity) + 1);
            g_playerEntity.animationId = 7;
            g_playerEntity.animFrameId = 6;
            g_playerEntity.action_behavior = 0;
            g_playerEntity.action_state = 0;
            g_rebirthHunterGrab = true;
            ENTITY->action_state = 3;
            H_TICKS = 4;
            hunter_seed_from_dead_move();
            g_playerPosScratch.x = -200;
            Effect_CreateBillboard(0, 3, 0, (void*)&H_JOINTS[part].world, &g_playerPosScratch, 0);
            dsh_snd(5);
        }
    }
}

static void dsh_pounce_end(void)            // 0x202e0ac (PC hunter_pounce_end)
{
    dsh_to_state1(0, 1);
    H_JOINT_SEL = 0;
}

// 0x202e024 (PC hunter_pounce_track + hunter_pounce_to_hold). DS: goes on
// to behaviour 7 when the move ends or passes frame 0x2c; the player's head
// is hidden from here on (0x2090b70: their +0x168, which their own step
// obeys - RebirthHunter_PlayerKill); the PC's carrying of the head by the
// Hunter's hand (hunter_track_player_joint) is an empty routine on the DS
// (0x202bb84).
static void dsh_pounce_track(void)
{
    if (dsh_step(0, 0x400, 7) != 0 || ENTITY->animation_frame_id > 0x2c) {
        ENTITY->action_behavior = 7;
        ENTITY->action_state = 0;
    }
    DAT_004bd2b0 = 1;
}

static void (*const dsh_pounce_sub_table[4])(void) = {      // 0x211c614
    dsh_pounce_start, dsh_pounce_bite, dsh_pounce_end, dsh_pounce_track
};

// The tail the leap shares with its two scripted forms (0x202e320,
// 0x2030bd8, 0x2030a50): up to frame 0xc the Hunter turns to its target
// (no add-speed); to frame 0x19 it counts as airborne; then it is on the
// floor.
static void dsh_pounce_tail(void)
{
    if (ENTITY->animation_frame_id < 0xc) {
        g_playerPosScratch.x = H_TARGET_X;
        g_playerPosScratch.z = H_TARGET_Z;
        g_playerPosScratch.y = 0;
        ENTITY->angle = (short)(ENTITY->angle + (short)turn_toward_target(&g_playerPosScratch, 0x18));
    } else if (ENTITY->animation_frame_id < 0x19) {
        H_GRAB_WORD = 1;
    } else {
        H_GRAB_WORD = 0;
        H_POS_T[1] = 0;
    }
}

static void dsh_behavior_pounce(void)       // 0x202e320 (PC hunter_behavior_pounce)
{
    H_POUNCE_LATCH = 0;
    H_GRAB_WORD = 0;
    if (ENTITY->action_state < 4) dsh_pounce_sub_table[ENTITY->action_state]();
    dsh_pounce_tail();
}

// 0x202db80 - behaviour 6 (PC hunter_behavior_dodge and its five
// sub-states): the jumping slash. DS: one routine; the hop (animation
// 0x13) goes into the air after frame 0xb; in the air the move loops with
// its own root motion on all three axes - no ballistic arc, no add-speed;
// one reach test (part 9, 1200, the window 28..30 - the PC: three rows of
// its table), which takes 15 (0x203049c(1)) and puts the sprite half way
// between the claw and the player; it lands when the frame counter passes
// 0x1e, or - after a hit - 0x36.
static void dsh_behavior_dodge(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->ignore_player_flag = 1;
        ENTITY->timing_control = 0;
        ENTITY->death_timer = 0;
        ENTITY->blend_counter = 7;
        H_SPEED_W = 0x5A;
        ENTITY->animationId = 0x13;
        H_GRAB_WORD = 1;
        H_JOINT_SEL = 0;
        DSH_ANIM(0);
        if ((ENTITY->behavior_flags & 0x40) != 0) H_SPEED_W = 0x3C;
        // fall through
    case 1:
        ENTITY->status_flags &= 0x1F;
        dsh_step(0, 0x200, 5);
        if (ENTITY->animation_frame_id > 0xb) {
            ENTITY->action_state = 2;
            H_SPEED_W = 0x82;
            dsh_snd(2);
        }
        break;
    case 2: {
        dsh_step(1, 0x400, 7);
        ENTITY->status_flags &= 0x1F;
        const unsigned char f = ENTITY->animation_frame_id;
        if (f < 0x1f) {
            if (f > 0xe && f < 0x1d) ENTITY->status_flags |= 0x80;
            if ((ENTITY->behavior_flags & 0x40) == 0 && dsh_player_free() && dsh_in_window() && dsh_reach(9, 0x4b0)) {
                const unsigned char facing = (unsigned char)is_facing_toward_entity(&g_playerEntity);
                g_scaled_down_dist = facing;
                g_playerEntity.isBeingAttackedFlag = (unsigned char)(facing + 2);
                g_playerEntity.action_behavior = (unsigned char)(facing + 0x66);
                const int* t = H_JOINTS[9].world.t;
                g_playerPosScratch.x = (t[0] + PLAYER_T_INT[0]) / 2;
                g_playerPosScratch.y = (t[1] + PLAYER_T_INT[1]) / 2;
                g_playerPosScratch.z = (t[2] + PLAYER_T_INT[2]) / 2;
                Effect_CreateBillboard(0, 0, 0, (void*)g_deadMoveValue, &g_playerPosScratch, 0);
                ENTITY->action_state = 4;
                dsh_snd(3);
                g_playerEntity.health = (short)(g_playerEntity.health - 15);
                // DS: 0x20abd88(1), the player's voice 1 (no twin found).
            }
        } else {
            ENTITY->action_state = 3;
            H_SPEED_W = 0x5A;
            H_POS_T[1] = 0;
            H_GRAB_WORD = 0;
        }
        break;
    }
    case 3:
        if ((ENTITY->behavior_flags & 0x40) == 0) {
            ENTITY->status_flags &= 0x1F;
            if (ENTITY->animation_frame_id < 9 || ENTITY->animation_frame_id > 0x1e) ENTITY->status_flags |= 0x40;
            else ENTITY->status_flags |= 0xC0;
            if (dsh_step(0, 0x400, 5) != 0) {
                ENTITY->ignore_player_flag = 0;
                ENTITY->action_behavior = 2;
                ENTITY->action_state = 0;
            }
        } else if (dsh_step(0, 0x400, 5) != 0) {
            dsh_scd_done();
        }
        break;
    case 4:
        dsh_step(1, 0x400, 7);
        ENTITY->status_flags &= 0x1F;
        if (ENTITY->animation_frame_id < 9 || ENTITY->animation_frame_id > 0x1e) ENTITY->status_flags |= 0x40;
        else ENTITY->status_flags |= 0xC0;
        if (ENTITY->animation_frame_id > 0x36) {
            ENTITY->ignore_player_flag = 0;
            ENTITY->action_behavior = 2;
            ENTITY->action_state = 0;
            H_GRAB_WORD = 0;
            ENTITY->status_flags &= 0x1F;
        }
        break;
    }
    if (ENTITY->action_state == 0) {
        H_POS_T[1] = 0;
    }
}

// 0x202d908 - behaviour 7 (PC hunter_behavior_grabhold): the head taken.
// DS: root motion; the PC's hunter_track_player_joint is empty (0x202bb84);
// at frame 0x16 of the first move the player's health becomes -1
// (0x20ad70c); the second move screams at frame 0x1c and ends the player's
// kill (their state 4) at frame 0x37 or with the move. Sub-states 10 / 11
// are DS only: turned round, a wait of 190 updates, then the chase - what
// a scripted kill (dsh_scd_kill) leaves a Hunter in.
static void dsh_behavior_headtaken(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        H_SPEED_W = 0;
        ENTITY->animationId = (unsigned char)(ENTITY->animationId + 1);
        DSH_ANIM(0);
        // fall through
    case 1:
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)dsh_step(0, 0x200, 5));
        if (ENTITY->animation_frame_id == 0x16) {
            g_playerEntity.health = -1;
        }
        break;
    case 2:
        ENTITY->action_state = 3;
        ENTITY->timing_control = 0;
        H_TICKS = 5;
        ENTITY->animationId = (unsigned char)(ENTITY->animationId + 1);
        DSH_ANIM(0);
        // fall through
    case 3:
        if (dsh_step(0, 0x400, 5) != 0) {
            ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1);
            if (g_playerEntity.animationId != 4) g_playerEntity.animationId = 4;
        }
        if (ENTITY->animation_frame_id == 0x1c) dsh_snd(7);
        if (ENTITY->animation_frame_id == 0x37) g_playerEntity.animationId = 4;
        break;
    case 4:
        dsh_to_state1(0, 1);
        break;
    case 10:
        H_TICKS = 0xbe;
        ENTITY->angle = (short)((ENTITY->angle + 0x800) & 0xfff);
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1);
        // fall through
    case 11:
        H_TICKS = (short)(H_TICKS - 1);
        if (H_TICKS < 1) dsh_to_state1(0, 1);
        break;
    default:
        break;
    }
}

// 0x202d4f0 - behaviour 8 (PC hunter_behavior_ledgejump). DS: animations
// 0x1d / 0x1e / 0x1f (the PC: 0 / 1 / 2 of its list) at blend 3 and steps
// of 0x400; the crouch (0x1d) plays to its end with root motion before the
// drop begins; the drop is the ballistic step with speed 0x5a added along
// the facing; the landing has root motion.
static void dsh_behavior_ledgejump(void)
{
    ENTITY->status_flags &= 0x1F;
    H_GRAB_WORD = 0;
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->death_timer = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 0x1d;
        H_SPEED_W = 0;
        H_JOINT_SEL = 0;
        DSH_ANIM(0);
        // fall through
    case 1:
        if (dsh_step(0, 0x400, 5) == 0) break;
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1);
        ENTITY->animationId = (unsigned char)(ENTITY->animationId + 1);
        ENTITY->blend_counter = 3;
        H_SPEED_W = 0x5A;
        DSH_ANIM(0);
        // fall through
    case 2:
        dsh_step(0, 0x400, 0);
        H_GRAB_WORD = 1;
        if (dsh_ballistic(0, 0, -60, 0) == 0) break;
        dsh_snd(4);
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1);
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        H_SPEED_W = 0;
        ENTITY->animationId = (unsigned char)(ENTITY->animationId + 1);
        DSH_ANIM(0);
        // fall through
    case 3:
        if (dsh_step(0, 0x400, 5) != 0) {
            ENTITY->ignore_player_flag = 0;
            ENTITY->action_behavior = 1;
            ENTITY->action_state = 0;
            ENTITY->status_flags &= 0xFB;
            if ((ENTITY->behavior_flags & 0x40) != 0) dsh_scd_done();
        }
        break;
    default:
        break;
    }
    if (ENTITY->action_state == 2) {
        RebirthEnemy_AddSpeed(0);
    }
}

// 0x202d3dc - behaviour 9 (PC hunter_behavior_scream). DS: no latch on the
// scream; a scripted one is done after frame 0x46.
static void dsh_behavior_scream(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->timing_control = 1;
        ENTITY->death_timer = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = 0x17;
        DSH_ANIM(0);
    } else if (ENTITY->action_state != 1) {
        return;
    }
    if (ENTITY->animation_frame_id == 8) dsh_snd(7);
    if ((ENTITY->behavior_flags & 0x40) != 0 && ENTITY->animation_frame_id > 0x46) dsh_scd_done();
    if (dsh_step(0, 0x200, 5) != 0) {
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 0;
    }
}

// 0x202d2e8 - behaviour 10 (PC hunter_behavior_backstep). DS: animation
// 0x14 put on frame 10 and run BACKWARDS (mode 2) with its root motion at
// blend 3 / 0x400 - no strafe side, no turning, no add-speed; over when the
// frame counter passes 0xf or the move reaches its start.
static void dsh_behavior_backstep(void)
{
    ENTITY->status_flags &= 0x1F;
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->timing_control = 1;
        ENTITY->death_timer = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 0x14;
        DSH_ANIM(10);
    } else if (ENTITY->action_state != 1) {
        return;
    }
    const int done = dsh_step(2, 0x400, 5);
    g_playerDisplacement = done;
    if (ENTITY->animation_frame_id > 0xf || done != 0) {
        dsh_to_state1(0, 2);
    }
}

// 0x202d064 - behaviour 11 (PC hunter_behavior_intro): the scripted
// arrival. DS: the room decides the place, the facing and which of two
// animations (0x18 / 0x19 - both DS move 12), not a table by the flags
// byte; the move's root motion carries it (no per-frame slide); over at the
// move's end or on frame 0x1a; the scream is at frame 0x17 (the PC: 20);
// no facing correction at the end. The room word is stage | room << 8 as
// the DS has it (0x213ad98); its byte 3 is taken to be the camera, as the
// PC's test of the same room reads it.
static void dsh_behavior_intro(void)
{
    if (ENTITY->action_state == 0) {
        const unsigned int room = *(unsigned short*)&g_stageId;
        if (room == 0xc11) {
            H_POS_T[0] = 0x1edc; H_POS_T[2] = 0x4650; ENTITY->angle = 0; ENTITY->animationId = 0x18;
        } else if (room == 0xa02) {
            ENTITY->animationId = 0x18;
        } else if (room == 0x10) {
            H_POS_T[0] = 0x51a4; H_POS_T[2] = 0x300c; ENTITY->angle = 0x800; ENTITY->animationId = 0x19;
        } else if (room == 0x305) {
            H_POS_T[0] = 0x2000; H_POS_T[2] = 0x3800; ENTITY->angle = 0x800; ENTITY->animationId = 0x18;
        } else if (room == 0x905) {
            if (g_AttractMode_RoomCameraId == 10 || g_AttractMode_RoomCameraId == 21) {
                H_POS_T[0] = 0x4f80; H_POS_T[2] = 0x1d80; ENTITY->angle = 0x800; ENTITY->animationId = 0x18;
            } else {
                H_POS_T[0] = 0x2800; H_POS_T[2] = 0x3700; ENTITY->angle = 0; ENTITY->animationId = 0x19;
            }
        }
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1);
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        DSH_ANIM(0);
    } else if (ENTITY->action_state != 1) {
        return;
    }
    if (dsh_step(0, 0x200, 5) == 0 && ENTITY->animation_frame_id != 0x1a) {
        if (ENTITY->animation_frame_id == 0x17) dsh_snd(7);
    } else {
        dsh_to_state1(0, 2);
        ENTITY->behavior_flags = 2;
    }
}

// ============================================================================
// The scripted Hunter - state 8, table 0x211c730
// ============================================================================
static inline unsigned int dsh_scd_mode(void)      // +0xec & 1: the move runs backwards
{
    return (ENTITY->scd_entity_flags & 1) ? 3u : 1u;
}

static void dsh_scd_idle(void)              // 0x203101c (PC hunter_scd_idle)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animationId = 0x15;
        H_SPEED_W = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0x1F;
        DSH_ANIM(0);
    }
    dsh_step(dsh_scd_mode(), 0x80, 0);
}

static bool dsh_scd_arrived(void)
{
    const int dz = H_POS_T[2] - (unsigned short)ENTITY->unk_c8;
    const int dx = H_POS_T[0] - (unsigned short)ENTITY->unk_c6;
    return SquareRoot0(dx * dx + dz * dz) < 0x96;
}

static void dsh_scd_arrive_tail(void)       // sub-state 2 of the two walks
{
    Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
    if ((ENTITY->collisionFlags & 0x80) == 0) {
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 0;
    } else {
        ENTITY->action_state = 1;
    }
}

// 0x2030e54 - slot 2 (PC hunter_scd_walk). DS: the same, with the DS
// add-speed and sounds at frames 10 and 30.
static void dsh_scd_walk(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animationId = 0x10;
        H_SPEED_W = 0x28;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0x1F;
        H_JOINT_SEL = 0;
        DSH_ANIM(0);
        // fall through
    case 1:
        g_playerPosScratch.x = (unsigned short)ENTITY->unk_c6;
        g_playerPosScratch.z = (unsigned short)ENTITY->unk_c8;
        g_playerPosScratch.y = 0;
        entity_rotate_toward_target(&g_playerPosScratch, 0x40);
        dsh_step(dsh_scd_mode(), 0x80, 0);
        RebirthEnemy_AddSpeed(0);
        if (ENTITY->animation_frame_id == 10) dsh_snd(0);
        if (ENTITY->animation_frame_id == 30) dsh_snd(0);
        if (dsh_scd_arrived()) ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1);
        break;
    case 2:
        dsh_scd_arrive_tail();
        break;
    default:
        break;
    }
}

// 0x2030ca8 - slot 3 (PC hunter_scd_run). DS: the same, with the DS add-speed.
static void dsh_scd_run(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0x1F;
        ENTITY->animationId = 2;
        H_SPEED_W = 200;
        DSH_ANIM(0);
        // fall through
    case 1:
        g_playerPosScratch.x = (unsigned short)ENTITY->unk_c6;
        g_playerPosScratch.z = (unsigned short)ENTITY->unk_c8;
        g_playerPosScratch.y = 0;
        dsh_step(dsh_scd_mode(), 0x80, 0);
        if (ENTITY->animation_frame_id == 1) dsh_snd(1);
        if (ENTITY->animation_frame_id == 15) dsh_snd(1);
        entity_rotate_toward_target(&g_playerPosScratch, 0x60);
        RebirthEnemy_AddSpeed(0);
        if (dsh_scd_arrived()) ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1);
        break;
    case 2:
        dsh_scd_arrive_tail();
        break;
    default:
        break;
    }
}

// 0x20306d4 - slot 7 (PC hunter_scd_death): the scripted head-taking. DS:
// blend 7 and steps of 0x200 with root motion; the PC's carrying of the
// victim's head (hunter_scd_track_joint) is an empty routine (0x20306d0);
// when the first move ends the Hunter takes the next animation, sets its
// own flag and goes to sub-state 10 - where it steps on and screams at
// frame 0x14 (and from where, the script over, dsh_behavior_headtaken's 10
// / 11 take it).
static void dsh_scd_kill(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        H_SPEED_W = 0;
        ENTITY->animationId = (unsigned char)(ENTITY->animationId + 1);
        DSH_ANIM(0);
    } else if (ENTITY->action_state != 1) {
        dsh_step(0, 0x200, 5);
        if (ENTITY->animation_frame_id == 0x14) dsh_snd(7);
        return;
    }
    if (dsh_step(0, 0x200, 5) != 0) {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_state = 10;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->animationId = (unsigned char)(ENTITY->animationId + 1);
        DSH_ANIM(0);
    }
}

// ---- slot 11 (0x2030bd8, table 0x211c70c): the scripted leap that misses ----
static void dsh_scd_leap(void)
{
    switch (ENTITY->action_state) {
    case 0: dsh_pounce_start(); break;
    case 1: dsh_pounce_bite(); break;
    case 2: dsh_scd_done(); break;                  // 0x2030b90
    default: break;
    }
    dsh_pounce_tail();
}

// ---- slot 12 (0x2030a50, table 0x211c724): the scripted leap that kills ------
static void dsh_scd_bite_start(void)        // 0x20309ec (PC hunter_scd_lunge_start; the speed is not set)
{
    ENTITY->action_state = 1;
    ENTITY->timing_control = 0;
    ENTITY->blend_counter = 7;
    ENTITY->animationId = 0xC;
    DSH_ANIM(0);
    dsh_snd(2);
}

// 0x203087c (PC hunter_scd_bite_driver). DS: steps first (root motion, all
// three axes); the victim (enemy 0) is caught inside the move's window (13
// ..20), with no test of their head; the sprite sits half way between the
// Hunter's part and the victim's looked-at part; no tint.
static void dsh_scd_bite_driver(void)
{
    ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)dsh_step(0, 0x200, 7));
    if (dsh_in_window()) {
        hunter_scd_target->hit_state = 1;
        *(unsigned int*)((char*)hunter_scd_target + 0x84) = 0x20001;
        ENTITY->action_state = 2;
        H_TICKS = 4;
        const int* a = H_JOINTS[H_JOINT_SEL & 15].world.t;
        const int* b = hunter_scd_target->jointsStructs[hunter_scd_target->lookAtJointIdx].world.t;
        g_playerPosScratch.x = (a[0] + b[0]) / 2;
        g_playerPosScratch.y = (a[1] + b[1]) / 2;
        g_playerPosScratch.z = (a[2] + b[2]) / 2;
        Effect_CreateBillboard(0, 0, 0, (void*)g_deadMoveValue, &g_playerPosScratch, 0);
        dsh_snd(5);
    }
}

// 0x20307fc (PC hunter_scd_bite_end). DS: root motion; the victim's head
// is hidden by their own flag (0x2090b70) - here, as the PC does it, by the
// joint's drawn bit.
static void dsh_scd_bite_end(void)
{
    if (dsh_step(0, 0x200, 7) != 0) {
        Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
        ENTITY->action_behavior = 7;
        ENTITY->action_state = 0;
    }
    hunter_scd_target->jointsStructs[1].flags &= (unsigned char)~0x01;
}

static void dsh_scd_bite(void)
{
    switch (ENTITY->action_state) {
    case 0: dsh_scd_bite_start(); break;
    case 1: dsh_scd_bite_driver(); break;
    case 2: dsh_scd_bite_end(); break;
    default: break;
    }
    dsh_pounce_tail();
}

// ---- slot 13 (0x2030b5c, table 0x211c718): the scripted swipe (no tail) ------
static void dsh_scd_swipe(void)
{
    switch (ENTITY->action_state) {
    case 0: dsh_atk_start(); break;
    case 1: dsh_atk_swing(); break;
    case 2: dsh_scd_done(); break;                  // 0x2030b14 (the PC tints the claw here)
    default: break;
    }
}

// 0x2030538 - slot 22 (PC hunter_scd_stalk_player). DS: the same; the move
// loops (mode 1).
static void dsh_scd_stalk(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0x1F;
        ENTITY->hit_state = 0;
        H_TICKS = (short)((rand() & 0x3F) + 0x1E);
        if ((short)turn_toward_target(PLAYER_T, 0x400) != 0) {
            ENTITY->animationId = 0x10;
        }
        DSH_ANIM(0);
    }
    const short delta = (short)turn_toward_target(PLAYER_T, 100);
    g_animFrameIdSave = (unsigned int)(unsigned short)delta;
    const short ticks = H_TICKS;
    H_TICKS = (short)(ticks - 1);
    if (ticks == 0 || delta == 0) {
        dsh_scd_done();
        ENTITY->player_pos_x = (short)PLAYER_T_INT[0];
        ENTITY->player_pos_z = (short)PLAYER_T_INT[2];
    } else {
        dsh_step(1, 0x80, 0);
        ENTITY->angle = (short)(ENTITY->angle + delta);
    }
}

static void (*const dsh_scd_table[24])(void) = {    // 0x211c730
    dsh_scd_idle, NULL, dsh_scd_walk, dsh_scd_run, NULL, NULL, NULL, dsh_scd_kill,
    NULL, NULL, dsh_behavior_dodge, dsh_scd_leap, dsh_scd_bite, dsh_scd_swipe, dsh_act_flinch, dsh_act_shot_down,
    dsh_act_thrown, dsh_act_writhe, dsh_behavior_scream, dsh_death_fall, dsh_death_collapse, dsh_death_thrash,
    dsh_scd_stalk, dsh_behavior_ledgejump
};

// 0x20310c0 - state 8 (PC hunter_scd_state_dispatch). DS: a Hunter the
// script lets go also clears its sub-state, unless it is 10 (the kill's).
static void dsh_state_scd(void)
{
    if ((ENTITY->behavior_flags & 0x40) == 0) {
        ENTITY->state = 1;
        if (ENTITY->action_state != 10) ENTITY->action_state = 0;
        return;
    }
    hunter_scd_target = g_EnemiesList;
    if (ENTITY->action_behavior < 24 && dsh_scd_table[ENTITY->action_behavior] != NULL) {
        dsh_scd_table[ENTITY->action_behavior]();
    }
}

// The behaviour table, 0x211c6dc: twelve entries, and - a Hunter let go by
// its script keeps its script behaviour - what the DS's jump reads past
// them (the three scripted sub-tables and the script table that follow in
// its data), kept so such a Hunter does what the DS's does.
static void (*const dsh_behavior_table[25])(void) = {
    dsh_behavior_idle, dsh_behavior_chase, dsh_behavior_run, dsh_behavior_nop,
    dsh_behavior_attack, dsh_behavior_pounce, dsh_behavior_dodge, dsh_behavior_headtaken,
    dsh_behavior_ledgejump, dsh_behavior_scream, dsh_behavior_backstep, dsh_behavior_intro,
    dsh_pounce_start, dsh_pounce_bite, dsh_scd_done,            // 0x211c70c
    dsh_atk_start, dsh_atk_swing, dsh_scd_done,                 // 0x211c718
    dsh_scd_bite_start, dsh_scd_bite_driver, dsh_scd_bite_end,  // 0x211c724
    dsh_scd_idle, NULL, dsh_scd_walk, dsh_scd_run               // 0x211c730
};

// ============================================================================
// The decisions - the variants, table 0x211c654
// ============================================================================

// 0x202f19c(side): the leap at the neck chosen (the tails of the PC's
// hunter_variant_0_ai / _2_ai): the same sums with the DS's own turn. The
// target is the way to the player turned 150 to one side; the part is 6 or
// 9 (a hand each).
static void dsh_roll_leap(int side)
{
    const int dx = (short)((short)PLAYER_T_INT[0] - (short)H_POS_T[0]);
    const int dz = (short)((short)PLAYER_T_INT[2] - (short)H_POS_T[2]);
    const int yaw = side * 300 - 0x96;
    g_playerDisplacement = yaw;
    const int c = RebirthEnemy_Cos(yaw), s = RebirthEnemy_Sin(yaw);
    const short rx = (short)((c * dx + s * dz) / 0x1000);
    const short rz = (short)((-s * dx + c * dz) / 0x1000);
    H_JOINT_SEL = (unsigned short)(((yaw + 0x96) / 100) + 6);
    H_TARGET_X = (short)((short)H_POS_T[0] + rx);
    H_TARGET_Z = (short)((short)H_POS_T[2] + rz);
    RebirthEnemy_AddSpeed(0);
    ENTITY->angle = (short)(ENTITY->angle + ((short)H_JOINT_SEL - 6) * -0x14 + 0x20);
    ENTITY->ignore_player_flag = 1;
    ENTITY->action_behavior = 5;
    ENTITY->action_state = 0;
}

static void dsh_to_run(int was)             // "behaviour 2, from its start unless already in it"
{
    if (was != 2) {
        ENTITY->action_state = 0;
        ENTITY->blend_counter = 7;
    }
    ENTITY->action_behavior = 2;
    ENTITY->ignore_player_flag = 0;
}

// 0x202f308 - variant 0 (PC hunter_variant_0_ai). DS: "the player is not
// being hit" is the wider "the player is free" (0x20ad804).
static void dsh_variant_0(void)
{
    if (ENTITY->behavior_flags == 0) {
        ENTITY->behavior_flags = 2;
        return;
    }
    Entity* const partner = H_PARTNER;
    if ((short)partner->health < 0) {
        ENTITY->behavior_flags = 2;
    }
    VECTOR* const partnerPos = (VECTOR*)((char*)partner + 0x34);
    {
        const int pdz = *(int*)((char*)partner + 0x3C) - H_POS_T[2];
        const int pdx = partnerPos->x - H_POS_T[0];
        player_distance_z = (pdz < 0 ? -pdz : pdz) + (pdx < 0 ? -pdx : pdx);
    }
    const int was = ENTITY->action_behavior;
    g_scaled_down_dist = was;
    if (partner->hit_state != 0) dsh_to_run(was);
    if (H_PATH_LATCH != 0 && g_playerDisplacement < 4000) dsh_to_run(was);
    if ((g_playerEntity.isBeingAttackedFlag & 0x80) != 0 && g_playerDisplacement < 3000) {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 9;
        ENTITY->action_state = 0;
    }
    if (!dsh_player_free()) return;
    if (check_line_of_sight((VECTOR*)PLAYER_T_INT) == 0 &&
        g_playerDisplacement < 3000 &&
        turn_toward_target(PLAYER_T, 0x80) == 0) {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 4;
        ENTITY->action_state = 0;
    }
    if (H_PATH_LATCH != 0 && (ENTITY->behavior_flags & 0xF) != 7) {
        if (player_distance_z < g_playerDisplacement &&
            turn_toward_target(PLAYER_T, 0x20) == 0 &&
            player_distance_z < 4000 &&
            turn_toward_target(partnerPos, 0x200) == 0 &&
            (short)partner->move_speed_current < 0x32) {
            ENTITY->ignore_player_flag = 1;
            ENTITY->action_behavior = 6;
            ENTITY->action_state = 0;
            ENTITY->status_flags &= 0x1F;
        }
        if (turn_toward_target(partnerPos, 0x200) == 0 &&
            H_ROOM_HIT != 0 &&
            player_distance_z < 3000) {
            ENTITY->ignore_player_flag = 1;
            ENTITY->action_behavior = 6;
            ENTITY->action_state = 0;
            ENTITY->status_flags &= 0x1F;
        }
    }
    dsh_distance();
    if (g_playerDisplacement < 2000 &&
        turn_toward_target(PLAYER_T, 0x100) == 0 &&
        H_POUNCE_LATCH != 0) {
        dsh_roll_leap(g_RandSeed & 1);
    }
}

// 0x202f10c - variant 1 (PC hunter_variant_1_ai): the same.
static void dsh_variant_1(void)
{
    const int dz = *(int*)((char*)H_PARTNER + 0x3C) - H_POS_T[2];
    const int dx = *(int*)((char*)H_PARTNER + 0x34) - H_POS_T[0];
    player_distance_z = (dz < 0 ? -dz : dz) + (dx < 0 ? -dx : dx);
    if (ENTITY->action_behavior != 8) {
        ENTITY->action_state = 0;
        ENTITY->blend_counter = 7;
    }
    ENTITY->action_behavior = 8;
    ENTITY->ignore_player_flag = 0;
}

// 0x203043c: the player health under which a Hunter goes for the neck -
// table 0x212c9cc { 105, 72, 75, 52 }, [Rebirth * 2 + women]. So Rebirth has
// the Director's Cut Arrange gate: 75 for the men, 52 for the women.
static int dsh_neck_gate(void)
{
    static const short gate[4] = { 105, 72, 75, 52 };
    const int women = (g_playerEntity.id == 1 || g_playerEntity.id == 3) ? 1 : 0;      // 0x20ad9a8
    return gate[2 + women];
}

// 0x202ec78 - variants 2 and 7 (PC hunter_variant_2_ai). DS: the gate
// above; the chance rolls the other way round - health under 0x4f rolls the
// "mid" table and health under 0x28 then rolls the "low" table over it (the
// PC ends on "mid"); "the player is being hit" is "the player is not free";
// a player whose hit byte has bit 6 cancels the leap; the attack and the
// jumping slash are either / or, both only for a free player.
static void dsh_variant_2(void)
{
    dsh_distance();
    const short playerHealth = g_playerEntity.health;
    const int was = ENTITY->action_behavior;
    g_scaled_down_dist = was;
    H_POUNCE_LATCH = 0;
    if ((int)(unsigned short)playerHealth < dsh_neck_gate() && playerHealth > 0) {
        H_POISE = 0;
        if (H_HEALTH < 0x4F) {
            H_POUNCE_LATCH = hunter_pounce_chance_mid[rand() & 0xF];       // 0x212c9e4 [0..15]
        }
        if (H_HEALTH < 0x28) {
            H_POUNCE_LATCH = hunter_pounce_chance_low[rand() & 0xF];       // 0x212c9e4 [16..31]
        }
        if (playerHealth > 0xF && (g_playerDisplacement < 0x157C || !dsh_player_free())) {
            H_POUNCE_LATCH = 0;
        }
    }
    if (H_REPAUSE != 0) H_POUNCE_LATCH = 0;
    if ((g_playerEntity.isBeingAttackedFlag & 0x40) != 0) H_POUNCE_LATCH = 0;

    if (turn_toward_target(PLAYER_T, 0x2C8) == 0 &&
        g_playerDisplacement < 0x1900 &&
        H_POUNCE_LATCH != 0) {
        dsh_roll_leap(rand() & 1);
        return;
    }
    if (H_PATH_LATCH != 0 && g_playerDisplacement < 6000) dsh_to_run(was);
    if ((g_playerEntity.isBeingAttackedFlag & 0x80) != 0 && g_playerDisplacement < 3000) {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 9;
        ENTITY->action_state = 0;
    }
    if (!dsh_player_free()) return;
    if (check_line_of_sight((VECTOR*)PLAYER_T_INT) == 0 &&
        g_playerDisplacement < 3000 &&
        turn_toward_target(PLAYER_T, 0x80) == 0) {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 4;
        ENTITY->action_state = 0;
    } else if (H_PATH_LATCH != 0 && (ENTITY->behavior_flags & 0xF) != 7 &&
               g_playerDisplacement > 0x1900 &&
               turn_toward_target(PLAYER_T, 0x20) == 0 &&
               (g_playerEntity.action_behavior == 0x12 ||
                (g_playerEntity.action_behavior == 0x13 && (g_RandSeed & 1) != 0)) &&
               is_facing_toward_entity(&g_playerEntity) == 0) {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 6;
        ENTITY->action_state = 0;
        ENTITY->status_flags &= 0x1F;
    }
}

// 0x202ec14 - variants 4-6 (PC hunter_variant_4_ai): the same.
static void dsh_variant_4(void)
{
    ENTITY->status_flags &= 0x1F;
    if (g_playerDisplacement < 4000) {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 8;
        ENTITY->action_state = 0;
        ENTITY->behavior_flags = (unsigned char)(ENTITY->behavior_flags - 4);
    }
}

// 0x202eba8 - PC hunter_coward_ai: the same.
static void dsh_coward(void)
{
    if (H_PATH_LATCH != 0 && g_playerDisplacement < 9000) ENTITY->behavior_flags &= 0xEF;
    if (g_playerDisplacement < 4000) ENTITY->behavior_flags &= 0xEF;
}

static void (*const dsh_variant_table[8])(void) = {     // 0x211c654
    dsh_variant_0, dsh_variant_1, dsh_variant_2, NULL,
    dsh_variant_4, dsh_variant_4, dsh_variant_4, dsh_variant_2
};

static void dsh_variant_dispatch(void)      // 0x202f6cc
{
    dsh_distance();
    if ((ENTITY->behavior_flags & 0x10) != 0) {
        dsh_coward();
        return;
    }
    void (*const fn)(void) = dsh_variant_table[ENTITY->behavior_flags & 7];
    if ((ENTITY->behavior_flags & 0xF) < 8 && fn != NULL) fn();
}

// 0x202f750 - PC hunter_behavior_update: the same.
static void dsh_behavior_update(void)
{
    const unsigned int path = entity_pathfind_update();
    g_animFrameIdSave = path;
    if (H_PATH_LATCH == 0) {
        if (((int)path >> 1) == 0) {
            H_PATH_LATCH = (short)(path & 1);
        }
        if (H_PATH_LATCH != 0) H_REPAUSE = 0x3C;
    }
    zone_path_find(PLAYER_T_INT[0], PLAYER_T_INT[2],
                   (int*)&ENTITY->player_pos_x, (int*)&ENTITY->player_pos_z);
    if (ENTITY->action_behavior < 25 && dsh_behavior_table[ENTITY->action_behavior] != NULL) {
        dsh_behavior_table[ENTITY->action_behavior]();
    }
}

// 0x202fd34 - state 1 (PC hunter_state_run): the same. (The DS's tail for
// Master of Knifing - a Hunter with health below 0 dies from here - is that
// mode's own.)
static void dsh_state_run(void)
{
    if ((ENTITY->behavior_flags & 0x80) != 0) return;
    ENTITY->status_flags = (unsigned char)((ENTITY->status_flags & 0x1F) | 0x40);
    entity_check_visual_range(4000);
    const int dy = PLAYER_T_INT[1] - H_POS_T[1];
    g_playerDisplacement = dy;
    if (dy != 0) {
        ENTITY->status_flags &= 0x1F;
        if (dy < 0) ENTITY->status_flags |= 0x20;
        else        ENTITY->status_flags |= 0x80;
    }
    if (H_REPAUSE != 0) H_REPAUSE--;
    if (ENTITY->ignore_player_flag == 0) dsh_variant_dispatch();
    dsh_behavior_update();
}

// 0x202fff8 - state 0 (PC hunter_state_init). DS: the Hunter stands in
// animation 0x15 (DS move 0) and takes one plain step; the player's state 7
// table gets the kill handler at [6] (0x213ae98 + 0x18 = 0x202bb88 - ours:
// RebirthHunter_PlayerKill, called from the PC handler of that slot); the
// health roll, the two hit volumes, the partner and the variant fix-ups are
// the PC's. Kept from ours: the shadow's set-up (the DS sizes its own,
// 0x2091624 / 0x20915f0) and ResetJointTransforms. Not mapped: two words
// the DS clears beside the player (0x2144cc0 + 6 / + 8).
static void dsh_state_init(void)
{
    *dsh_x() = DshExtra();

    H_STATE_BLOCK = 1;
    ENTITY->scaMatrixData.field_00 = 0;
    ENTITY->pad_c0[1] = 0;
    H_TICKS = 0;
    ENTITY->hit_state = 0;
    ENTITY->animationId = 0x15;
    ENTITY->timing_control = 0;
    ENTITY->blend_counter = 0;
    ResetJointTransforms();
    DSH_ANIM(0);
    dsh_step(0, 0x200, 0);

    g_svecScratch.x = 0;
    g_svecScratch.y = 0;
    g_svecScratch.z = 0;
    g_animFrameIdSave = 0x808080;
    FUN_004565f0(&g_svecScratch, (SVECTOR*)((char*)ENTITY + 0xE4), 1000, 1000);

    H_HEALTH = (short)hunter_health_tbl[rand() & 0xF];             // 0x212c9d4

    ENTITY->Sca_info = (unsigned int)(uintptr_t)hunter_sca_info_a; // 0x211c5f8 [0]
    if ((ENTITY->behavior_flags & 0x20) != 0) {
        ENTITY->Sca_info = (unsigned int)(uintptr_t)hunter_sca_info_b;     // [2]
    }
    if (g_stageId > 4) {
        ENTITY->Sca_info = (unsigned int)(uintptr_t)hunter_sca_info_b;
    }

    if ((ENTITY->behavior_flags & 0xF) < 2) {
        H_PARTNER = g_EnemiesList;
        if (H_PARTNER == ENTITY) H_PARTNER = &g_EnemiesList[1];
        if ((H_PARTNER->status_flags & 1) == 0) {
            ENTITY->behavior_flags = 2;
        }
    }
    if ((ENTITY->behavior_flags & 0xF) == 0) {
        ENTITY->behavior_flags |= 2;
    }

    H_PATH_LATCH = 0;
    H_GRAB_WORD = 0;
    H_JOINT_SEL = 0;
    H_POUNCE_LATCH = 0;
    H_POISE = 0;
    H_REPAUSE = 0;
    ENTITY->lookAtJointIdx = 2;         // 0x211c604 [2], the DS node of our part 2
    H_DEATH_CNT_A = 0;
    H_DEATH_CNT_B = 0;

    if ((ENTITY->behavior_flags & 8) != 0) {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 0xB;
    }
}

static void dsh_state_ret(void)             // 0x202f830 / 0x202fe94
{
}

static void (*const dsh_state_table[9])(void) = {       // 0x211c694
    dsh_state_init, dsh_state_run, dsh_state_damaged, dsh_state_death, dsh_state_ret,
    NULL, dsh_state_ret, NULL, dsh_state_scd
};

// ============================================================================
// dsh_update - 0x202fe98 (PC hunter_update): the same but for the tables.
// Kept from ours: the gate (g_message_flags & 4; the DS's 0x205587c) and the
// shadow in a switch zone (the DS's engine draws its own).
// ============================================================================
static void dsh_update(void)
{
    if (ENTITY->state != 0 && (ENTITY->behavior_flags & 0x40) != 0) {
        ENTITY->state = 8;
    }

    H_DEATH_CNT_A = (unsigned char)(H_DEATH_CNT_A - 1);
    if ((signed char)H_DEATH_CNT_A < 0) {
        H_DEATH_CNT_A = 0;
        H_DEATH_CNT_B = 0;
    }

    if ((g_message_flags & 4) != 0) {
        if (ENTITY->state < 9 && dsh_state_table[ENTITY->state] != NULL) {
            dsh_state_table[ENTITY->state]();
        }
        if (ENTITY->state != 5) {
            SetEntityScaHitData(ENTITY);
            ResolveEntityScaCollision((Entity*)&g_playerEntity, ENTITY);
            HandleEnemyPlayerCollisions();
            const unsigned char hit = check_room_collision(
                H_POS, *(short*)(uintptr_t)(ENTITY->Sca_info + 10));
            H_ROOM_HIT = (unsigned char)(H_ROOM_HIT | hit);
            H_STEP_WORD = (unsigned short)(uintptr_t)g_tempVar;
        }
    }

    ENTITY->has_enter_switch_zone =
        (unsigned char)is_entity_in_switch_zone(H_POS, g_CurrentRdtDataTypePtr);
    if (ENTITY->has_enter_switch_zone != 0) {
        entity_add_fade_sprite(H_POS, (short*)((char*)ENTITY + 0xE4), 0, ENTITY->angle);
    }
}

// ============================================================================
// RebirthHunter_PlayerKill - 0x202bb88, the player's side of the Hunter's
// kill (their state 7, frame 6; the PC's is player_anim_dispatch_4c2ac8,
// 0x004196d0, which must call this first and return when it answers true).
// The player's hit byte, set by the bite (1 or 2 by their facing), picks the
// death move: men 0x5b / 0x51, women 0x58 / 0x4e (raw move numbers of the
// DS player's lists). The move is stepped with its root motion (0x2091014,
// flags 5); blood at the head on the first update and every fourth after,
// the body's sound at frame 0x2a; then the shadow shrinks 200 and grows 16
// an update. Unlike the PC's it does not set the health (the Hunter does, at
// its frame 0x16), makes no tints, and does not end itself: the Hunter puts
// the player in state 4 (dsh_behavior_headtaken). The head is hidden while
// the player's +0x168 is set (0x2090b70, from the Hunter's dsh_pounce_track;
// 0x2091014 -> 0x2091118 on the part at +0xc1) - here by the head joint's
// drawn bit, every update of sub-state 1.
// Not from the DS's routine: the DS writes the head's node into the
// player's +7 and calls 0x20555b4 (its corpse shadow set-up) in sub-state 2.
// ============================================================================
bool RebirthHunter_PlayerKill(void)
{
    if (!g_rebirthHunterGrab || !Rebirth_PlayerDS()) return false;
    JointStruct* const head = &g_playerEntity.jointsStructs[1];
    switch (g_playerEntity.action_state) {
    case 0: {
        g_playerEntity.action_state = 1;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        const bool women = (g_playerEntity.id == 1 || g_playerEntity.id == 3);     // 0x20ad9a8
        int move;
        if (!women) move = (g_playerEntity.isBeingAttackedFlag == 1) ? 0x5b : 0x51;
        else        move = (g_playerEntity.isBeingAttackedFlag == 1) ? 0x58 : 0x4e;
        g_playerEntity.attackAnim = (unsigned char)move;
        g_playerEntity.unk_bc = 0xb4;
        g_message_flags &= 0xffbf;
        g_playerEntity.unk_8c = 3;
        Rebirth_Play(move);
        g_playerEntity.action_state = (unsigned char)(g_playerEntity.action_state + (char)Rebirth_Step(0, 0x400));
        const int* dead = (const int*)g_deadMoveValue;
        g_playerPosScratch.x = dead[5];
        g_playerPosScratch.y = dead[6];
        g_playerPosScratch.z = dead[7];
        g_playerPosScratch.pad = dead[8];
        Effect_CreateBillboard(0, 3, 0, (void*)&head->world, &g_playerPosScratch, 0);
        Effect_CreateBillboard(0, 3, 0, (void*)g_deadMoveValue, (void*)head->world.t, 0);
        return true;
    }
    case 1:
        g_playerEntity.action_state = (unsigned char)(g_playerEntity.action_state + (char)Rebirth_StepRoot(0, 0x400, 5));
        if (DAT_004bd2b0 != 0) head->flags &= 0xFE;
        if ((g_playerEntity.animation_frame_id & 3) == 0) {
            const int* dead = (const int*)g_deadMoveValue;
            g_playerPosScratch.x = dead[5];
            g_playerPosScratch.y = 100;
            g_playerPosScratch.z = dead[7];
            g_playerPosScratch.pad = dead[8];
            Effect_CreateBillboard(0, 3, 0, (void*)&head->world, &g_playerPosScratch, 0);
            Effect_CreateBillboard(0, 3, 0, (void*)g_deadMoveValue, (void*)head->world.t, 0);
        }
        if (g_playerEntity.animation_frame_id == 0x2a) {
            PlayEntitySnd(2);       // 0x2091aec(2, 0): the PC handler's sound at the same frame
        }
        return true;
    case 2:
        BillboardAdjSize(&g_playerEntity.pushVelocity, -200, -200);
        g_playerEntity.action_state = 3;
        g_playerEntity.isBeingAttackedFlag = 0x80;
        return true;
    case 3:
        BillboardAdjSize(&g_playerEntity.pushVelocity, 0x10, 0x10);
        return true;
    case 4:
        g_playerEntity.animationId = 4;
        return true;
    default:
        return true;
    }
}
