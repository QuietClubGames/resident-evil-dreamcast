// ============================================================================
// RebirthNeptune.inc - REBIRTH MODE: Deadly Silence's sharks (DS kinds 0x0b
// and 0x19, update 0x2042c3c, code 0x203fec8-0x2042d94 in
// Research/DS_Master_of_Knife/enemies_201e400.c and neptune_2042000.c).
// Included at the end of Neptune.cpp; entered from neptune_update while DSN
// is true (one hook: the DS has its own state, behaviour and action tables,
// 0x211cb1c / 0x211cb64 / 0x211caf0..0x211cb94; the PC routines are not
// touched). Research/DS_Rebirth/neptune_diff.md lists each DS routine
// against its PC twin.
//
// The DS shark is the PC shark's program with these changes:
//  - its move is the animation number (0x20559cc), stepped one frame an
//    update by 0x2075738 / 0x209109c with the DS's modes (some moves stop at
//    their end where the PC's loop); blends are the DS's (3, 0x1f, 0);
//  - the DS add-speed (0x1ffd504) everywhere the PC has Add_speedXZ;
//  - the swallow (behaviour 4): the shark is put 3000 behind the player
//    along its own facing (0x203fec8), the player turned to face it
//    (facing + 0x800); there is no reach test at frame 15 (no missed grab:
//    the spit and its recovery are never reached), no drag matrix and no
//    parts hidden by the shark - the player's own handler (0x20401a0) hides
//    its nodes at its move's frames 0x12 / 0x13 and then the whole body;
//  - the bite (behaviour 5): the reach is at node 2's place (no 200 offset),
//    radius 300; on the catch the shark is put 1700 behind the player
//    (0x204006c), the player faces it; the player's handler (0x20402c0)
//    plays the DS's moves 0x805a / 0x806d / 0x806e and lets itself go - the
//    shark only steps the player's state (2, 4); the hold is the DS's
//    struggle (0x20554f8(2): 1, 2 or 3 an update, not 1 or 8); 7 off the
//    health whatever the game (no 30 for the second game); the shake's
//    clamps step with root motion (0x209109c);
//  - the swim starts at speed 100 (the PC: 0x78, 100 in the second game);
//    the lunge picks its move by the DS's random draw, plays its sounds at
//    set frames (none at the start);
//  - the ordinary death's thrash moves by its move's root motion on x and z
//    (no 0x800 add-speed, no hit-latch reset), the sink does not turn;
//  - the boss death has more sounds (the charges' frames 12 / 25, the
//    beach's frames 10 / 17 and its fall).
// DS field places (its body +0x10 on the PC's from 0x16c): +0x17c the
// struggle (ours 0x16C), +0x17e the wall result (0x16E), +0x180 the turn
// (0x170), +0x181 the effect count (0x171), +0x182 the swim cue (0x172),
// +0x183 (0x173), +0x184 the wall byte (0x174), +0x185 the bob (0x175),
// +0x176 / +0x178 the way point (0x166 / 0x168). DS nodes: the model's list
// EM0B00, obj1..obj13 (em0b01 the same), so node n is our part n - 1.
// ============================================================================

int  Rebirth_StepRoot(unsigned int mode, int blendStep, unsigned int flags);   // 0x20adce4 (RebirthPlayer.cpp)

static void dsn_state_init(void);       // 0x2042940
static void dsn_state_run(void);        // 0x2042868
static void dsn_state_death(void);      // 0x2040ab8
static void dsn_state_none(void) { }    // 0x20403e8 / 0x20403ec / 0x20403f0: bx lr

// A DS shark has the player in its jaws (set where it puts the player in
// state 6 / 7 with 0x0b): RebirthNeptune_PlayerBitten / _PlayerEaten answer
// only while it is set.
bool g_rebirthSharkHold = false;

// ---- helpers ---------------------------------------------------------------

// 0x20559cc -> 0x20a0490: another number is another move, from its frame 0;
// the same number again is left alone.
static void dsn_move(int n)
{
    if (ENTITY->animationId != (unsigned char)n) {
        ENTITY->animationId = (unsigned char)n;
        RebirthEnemy_Force(n);
    }
}

// move, +0xa2 / +0xa3 cleared and the blend, as every DS routine writes them
static void dsn_set(int n, int blend)
{
    dsn_move(n);
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control     = 0;
    ENTITY->blend_counter      = (unsigned char)blend;
}

static inline int dsn_step(unsigned int mode, int blendStep) { return RebirthEnemy_Step(mode, blendStep); }                // 0x2075738
static inline int dsn_root(unsigned int mode, int blendStep, unsigned int flags) { return RebirthEnemy_StepRoot(mode, blendStep, flags); }   // 0x209109c

// A shark node's matrix (0x209fbf0): node n is part n - 1.
static void* dsn_node(int node)
{
    const int part = node - 1;
    if (part < 0 || part >= ENTITY->jointCount || ENTITY->jointsStructs == NULL) return (void*)NE_MATRIX;
    return (void*)&ENTITY->jointsStructs[part].world;
}

// A DS player node's matrix (0x209fc40 on the player): the DS player model's
// list (mune, L_ude, L_hiji, L_te, R_ude, R_hiji, R_te, atama, koshi, L_momo,
// L_sune, L_asi, R_momo, R_sune, R_asi) on our parts (costume.py PARTS). The
// DS's literal numbers land on other parts than the PC's joint numbers.
static const signed char s_dsnPlayerPart[16] = { -1, 0, 9, 10, 11, 12, 13, 14, 1, 2, 3, 4, 5, 6, 7, 8 };
static void* dsn_player_node(int node)
{
    const int part = (node >= 0 && node < 16) ? s_dsnPlayerPart[node] : -1;
    if (part < 0 || g_playerEntity.jointsStructs == NULL) return (void*)PLAYER_MATRIX;
    return (void*)&g_playerEntity.jointsStructs[part].world;
}

// 0x2040000(type, group, node, light): a billboard at a node, the offset in
// the place scratch (0x2018204; 0x20182f0 is the same with the group & 7).
static void dsn_bb(int type, int group, int node, int light)
{
    Effect_CreateBillboard((unsigned char)type, (unsigned char)group, 0, dsn_node(node), &g_playerPosScratch, (char)light);
}

static inline void dsn_scratch(int x, int y, int z)
{
    g_playerPosScratch.x = x;
    g_playerPosScratch.y = y;
    g_playerPosScratch.z = z;
}

// The bubbles every routine trails (the place scratch from the seed, y -100:
// node 13 group 13; y 0: nodes 7 and 1 group 8) - the PC's helper's three.
static void dsn_bubbles(void)
{
    neptune_seed_from_dead_move();
    g_playerPosScratch.y = -100;
    dsn_bb(0x17, 0xd, 0xd, 0);
    g_playerPosScratch.y = 0;
    dsn_bb(0x17, 8, 7, 0);
    dsn_bb(0x17, 8, 1, 0);
}

// The blood cloud at the shark's own matrix (+0x1c): two puffs, the second
// in `second` (9 in the swallow and the spit, 8 in the carry).
static void dsn_blood_cloud(int second)
{
    g_playerPosScratch.x = (int)(rand() & 0x3ff) - 300;
    g_playerPosScratch.y = -1500;
    g_playerPosScratch.z = (int)(rand() & 0x3ff) - 750;
    Effect_CreateBillboard(0x17, 10, 0, NE_MATRIX, &g_playerPosScratch, 0);
    g_playerPosScratch.y = -1500;
    g_playerPosScratch.x = (int)(rand() & 0x3ff) - 1450;
    g_playerPosScratch.z = (int)(rand() & 0x3ff) - 750;
    Effect_CreateBillboard(0x17, (unsigned char)second, 0, NE_MATRIX, &g_playerPosScratch, 0);
}

// The billboard at the player's own matrix (0x2144c20): (0, -1500, 0), group 13.
static void dsn_player_splash(void)
{
    dsn_scratch(0, -1500, 0);
    Effect_CreateBillboard(0x17, 0xd, 0, PLAYER_MATRIX, &g_playerPosScratch, 0);
}

// 0x20b8110(n, 0): a sound of the DS enemy archive. The DS shark's are 0x70,
// 0x71, 0x73, 0x74 and 0xd1; each is the PC sound the PC routine plays at
// the same place (INFERRED from use, no table read): 0xd1 the swim cue (0),
// 0x70 the bite's clamp and let-go (1), 0x71 the swallow's seize and the
// death turn (2), 0x73 the lunge and the boss death (4), 0x74 the lunge's
// frame 25 (5).
static void dsn_snd(int se)
{
    switch (se) {
    case 0xd1: Snd_em(0); break;
    case 0x70: Snd_em(1); break;
    case 0x71: Snd_em(2); break;
    case 0x73: Snd_em(4); break;
    case 0x74: Snd_em(5); break;
    }
}

// 0x20554f8(2): what the held player takes off the hold this update - 1,
// plus (c0 * 4 + c1 * 3 + c2 * 4) / 40 (table 0x211e31c, entry 2 of every
// row; at least 1 when the sum is not 0). c0 = 18 with a direction, c1 = 10
// with a button, c2 the touch screen's (Master of Knifing only: 0 here). The
// pad bits as RebirthCrow.inc dsc_struggle takes them.
static int dsn_struggle(void)
{
    const int c0 = (((g_PlayerPadHeld >> 8) & 0xF0) != 0) ? 0x12 : 0;
    const int c1 = ((g_PlayerPadHeld & 0xF0) != 0) ? 10 : 0;
    int sum = (c0 * 4 + c1 * 3) & 0xffff;
    if (sum != 0) {
        sum = (sum / 40) & 0xffff;
        if (sum == 0) sum = 1;
    }
    return (sum + 1) & 0xffff;
}

// 0x1ff9efc + 0x209fd64 + 0x20d95c4: node 2's place (the place scratch the
// routine filled is not read by these) and the player within `radius` of it
// on both floor axes, the sums cut to 16 bits.
static bool dsn_reach(int radius)
{
    const MATRIX* m = (const MATRIX*)dsn_node(2);
    if ((unsigned int)(radius << 1) < ((unsigned int)(radius + (PLAYER_T->x - m->t[0])) & 0xffffu)) return false;
    return ((unsigned int)(radius + (PLAYER_T->z - m->t[2])) & 0xffffu) <= (unsigned int)(radius << 1);
}

// 0x203fec8 (dist 3000, the facing + 0x800, added) / 0x204006c (dist 1700,
// the facing, taken off): the shark put at the player's place (x, y and z)
// moved by (dist, 0, 0) turned by the angle (MTX_RotY33 of the DS's table at
// -angle, then MultVec33), in floats: place +/- v / 4096, cut to an int. Both
// come to the player's place less `dist` along the shark's facing.
static int dsn_fadd(int p, int v) { return (int)((float)p + (float)v / 4096.0f); }
static int dsn_fsub(int p, int v) { return (int)((float)p - (float)v / 4096.0f); }
static void dsn_place_behind(int dist, bool turned)
{
    const int a = turned ? (ENTITY->angle + 0x800) : ENTITY->angle;
    const int c = RebirthEnemy_Cos(a), s = RebirthEnemy_Sin(a);
    const int vx = dist * c;                    // (dist << 12) * cos >> 12
    const int vz = dist * s;                    // (dist << 12) * -sin(-a) >> 12
    if (turned) {
        NE_POS->x = dsn_fadd(PLAYER_T->x, vx);
        NE_POS->y = dsn_fsub(PLAYER_T->y, 0);
        NE_POS->z = dsn_fsub(PLAYER_T->z, vz);
    } else {
        NE_POS->x = dsn_fsub(PLAYER_T->x, vx);
        NE_POS->y = dsn_fadd(PLAYER_T->y, 0);
        NE_POS->z = dsn_fadd(PLAYER_T->z, vz);
    }
}

// ============================================================================
// Behaviour 0: the swim - 0x204258c, actions 0x211caf0
// ============================================================================

// 0x2042548 (neptune_swim_begin): move 0, blend 3; speed 100 always (the PC:
// 0x78, 100 in the second game).
static void dsn_swim_begin(void)
{
    dsn_set(0, 3);
    ENTITY->action_state++;
    ENTITY->move_speed_current = 100;
    NE_SWIM_CUE = 3;
}

// 0x2042504 / 0x20424bc (neptune_swim_far / _near): the PC's.
static void dsn_swim_far(void)
{
    if (g_playerDisplacement > 10000 && g_playerEntity.action_behavior == 0xD) {
        ENTITY->action_state++;
        ENTITY->move_speed_current = 0x82;
    }
}
static void dsn_swim_near(void)
{
    if (g_playerDisplacement < 6000 || g_playerEntity.action_behavior != 0xD) {
        ENTITY->action_state--;
        ENTITY->move_speed_current = 100;
    }
}

// 0x204258c (neptune_behavior_swim): the PC's shape; the move looped by the
// DS (mode 1); the cue is DS sound 0xd1; the wake's billboards at nodes 7, 2,
// 13 and 4 (the PC's joints 6, 1, 12, 3). (Two of the wake's calls leave
// their light argument to whatever the draw left in the register; the PC's
// 0 is taken.)
static void dsn_behavior_swim(void)
{
    static void (* const acts[3])(void) = { dsn_swim_begin, dsn_swim_far, dsn_swim_near };     // 0x211caf0
    if (ENTITY->action_state < 3) acts[ENTITY->action_state]();
    NE_SWIM_CUE = (signed char)(NE_SWIM_CUE + (signed char)dsn_step(1, 0x400));
    if (NE_SWIM_CUE == 3) {
        dsn_snd(0xd1);
        NE_SWIM_CUE = 0;
    }
    RebirthEnemy_AddSpeed(0);
    if ((ENTITY->behavior_flags & 2) != 0) return;
    ENTITY->move_timer--;
    if (ENTITY->move_timer != 0) return;
    dsn_scratch(500, 0, 0);
    dsn_bb(0x17, 8, 7, 0);
    if ((rand() & 1) == 0) {
        g_playerPosScratch.x = 400;
        dsn_bb(0x17, 8, 2, 0);
    }
    dsn_scratch(-100, -400, 0);
    dsn_bb(0x17, 8, 0xd, 0);
    if ((rand() & 3) == 0) {
        g_playerPosScratch.y = 500;
        dsn_bb(0x17, 8, 4, 0);
    }
    ENTITY->move_timer = 4;
}

// ============================================================================
// Behaviour 1: the lunge - 0x204231c (neptune_behavior_lunge)
// The move (2 or 3) by the DS's random draw (the PC: its LFSR), blend 0x1f,
// no sound at the start; move 2 sounds 0x73 at frame 12 and 0x74 at 25, move
// 3 0x73 at 11 and 22; the move stops at its end (mode 0, blend step 0x80),
// then the counter is cleared and the next update picks again. The burst,
// the 0x400 bias and the turn of 4 as the PC's, on the DS add-speed.
// ============================================================================
static void dsn_behavior_lunge(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->move_speed_current = 0x32;
        dsn_set((rand() & 1) + 2, 0x1f);
    } else if (ENTITY->action_state != 1) {
        return;
    }
    if (ENTITY->animationId == 2) {
        if (ENTITY->animation_frame_id == 0xc) dsn_snd(0x73);
        if (ENTITY->animation_frame_id == 0x19) dsn_snd(0x74);
    }
    if (ENTITY->animationId == 3 && (ENTITY->animation_frame_id == 0xb || ENTITY->animation_frame_id == 0x16)) {
        dsn_snd(0x73);
    }
    if (dsn_step(0, 0x80) != 0) {
        ENTITY->action_state--;
        ENTITY->animation_frame_id = 0;
    }
    RebirthEnemy_AddSpeed((short)(rand() & 0xfff));
    ENTITY->angle = (short)(ENTITY->angle - 0x400);
    entity_rotate_toward_target(PLAYER_T, 4);
    ENTITY->angle = (short)(ENTITY->angle + 0x400);
}

// ============================================================================
// Behaviour 2: the retreat - 0x20422f4, actions 0x211cadc (two)
// ============================================================================

// 0x20422a8 (neptune_retreat_begin): move 6, blend 3.
static void dsn_retreat_begin(void)
{
    ENTITY->action_state++;
    ENTITY->move_speed_current = 0x96;
    dsn_set(6, 3);
    dsn_move(6);
}

// 0x204225c (neptune_retreat_run): the move stops at its end (mode 0); at
// frame 23 state 1 and the frame counter cleared.
static void dsn_retreat_run(void)
{
    dsn_step(0, 0x400);
    if (ENTITY->animation_frame_id == 0x17) {
        NE_STATE_BLOCK = 1;
        ENTITY->animation_frame_id = 0;
    }
    RebirthEnemy_AddSpeed(0);
}

static void dsn_behavior_retreat(void)
{
    static void (* const acts[2])(void) = { dsn_retreat_begin, dsn_retreat_run };              // 0x211cadc
    if (ENTITY->action_state < 2) acts[ENTITY->action_state]();
}

// ============================================================================
// Behaviour 3: the circle - 0x2042220, actions 0x211cafc
// ============================================================================

// 0x2042180 (neptune_circle_begin): move 0, blend 3 (set twice, the second a
// no-op); the PC's timer and bob.
static void dsn_circle_begin(void)
{
    dsn_set(0, 3);
    dsn_move(0);
    ENTITY->action_state++;
    ENTITY->move_speed_current = 100;
    ENTITY->action_ticks_counter = (unsigned short)((rand() & 0x1f) + 0x5a);
    ENTITY->bob_speed = 0x20;
}

// 0x20420d8 / 0x2042030 (neptune_circle_left / _right): the PC's.
static void dsn_circle_left(void)
{
    entity_update_wander_turn(NE_ROOM_HIT, &ENTITY->splatter_flag, &ENTITY->angle_turn_delta, 0x20, 0x3c);
    ENTITY->action_ticks_counter--;
    if (ENTITY->action_ticks_counter == 0) {
        ENTITY->action_state++;
        ENTITY->action_ticks_counter = (unsigned short)((rand() & 0x1f) + 0x1e);
    }
}
static void dsn_circle_right(void)
{
    entity_update_wander_turn(NE_ROOM_HIT, &ENTITY->splatter_flag, &ENTITY->angle_turn_delta, 0xffe0, 0x3c);
    ENTITY->action_ticks_counter--;
    if (ENTITY->action_ticks_counter == 0) {
        ENTITY->action_state--;
        ENTITY->action_ticks_counter = (unsigned short)((rand() & 0x1f) + 0x5a);
    }
}

// 0x2042220 (neptune_behavior_circle): the move stops at its end (mode 0).
static void dsn_behavior_circle(void)
{
    static void (* const acts[3])(void) = { dsn_circle_begin, dsn_circle_left, dsn_circle_right }; // 0x211cafc
    if (ENTITY->action_state < 3) acts[ENTITY->action_state]();
    dsn_step(0, 0x400);
    RebirthEnemy_AddSpeed(0);
}

// ============================================================================
// Behaviour 4: the swallow - 0x2041f50, actions 0x211cb94 (seven)
// ============================================================================

// 0x2041ea0 (neptune_devour_seize): as the PC's (move 6, blend 3; sound
// 0x71), and the player into state 7 / 0x0b with flags 6 - facing the shark
// (its facing + 0x800; the PC: the shark's own facing) - and the shark put
// 3000 behind the player along its facing, at the player's height
// (0x203fec8).
static void dsn_devour_seize(void)
{
    entity_rotate_toward_target(PLAYER_T, 0x100);
    dsn_set(6, 3);
    ENTITY->action_state++;
    ENTITY->status_flags |= 2;
    ENTITY->move_speed_current = 0x96;
    dsn_snd(0x71);
    ENTITY->status_flags |= 2;
    g_playerEntity.animationId     = 7;         // +0x90 = 0x0b07
    g_playerEntity.animFrameId     = 0x0b;
    g_playerEntity.action_behavior = 0;
    g_playerEntity.action_state    = 0;
    g_playerEntity.flags |= 6;
    g_playerEntity.directionAngle = (short)(ENTITY->angle + 0x800);
    g_rebirthSharkHold = true;                  // the DS's handler for it (RebirthNeptune_PlayerEaten)
    dsn_place_behind(3000, true);
}

// 0x2041c3c (neptune_devour_carry): the move stopping at its end; at frame
// 15 on to the bite - no reach test, no miss (the DS works node 2's place out
// there and does not look at it); the blood cloud (its second puff group 8)
// before frame 3; at frame 4 group 8 at node 13 and group 13 at node 11,
// 500 up (the PC: 13 and 13).
static void dsn_devour_carry(void)
{
    dsn_step(0, 0x400);
    neptune_seed_from_dead_move();
    g_playerPosScratch.x = 200;
    if (ENTITY->animation_frame_id == 0xf) ENTITY->action_state++;
    if (ENTITY->animation_frame_id < 3) dsn_blood_cloud(8);
    if (ENTITY->animation_frame_id > 3 && ENTITY->animation_frame_id < 5) {
        neptune_seed_from_dead_move();
        g_playerPosScratch.y = 500;
        dsn_bb(0x17, 8, 0xd, 0);
        dsn_bb(0x17, 0xd, 0xb, 0);
    }
    RebirthEnemy_AddSpeed(0);
}

// 0x2041be0 (neptune_devour_bite): at frame 19 on, and the player's state
// stepped (its handler hides the body) with its +0xec | 0x40 (taken as the
// PC's zoneFlags 0x40, written at the same point). No drag matrix and no
// parts hidden here.
static void dsn_devour_bite(void)
{
    dsn_step(0, 0x400);
    if (ENTITY->animation_frame_id == 0x13) {
        ENTITY->action_state++;
        g_playerEntity.action_state++;
        g_playerEntity.zoneFlags |= 0x40;
    }
}

// 0x20417bc (neptune_devour_swallow): the PC's effects and health -1
// (0x20ad70c); no drag and no parts hidden.
static void dsn_devour_swallow(void)
{
    ENTITY->action_state = (unsigned char)(ENTITY->action_state + (unsigned char)dsn_step(0, 0x400));
    g_playerEntity.health = -1;
    const unsigned char frame = ENTITY->animation_frame_id;
    if (frame < 0x38) {
        if (frame > 2 && frame < 5) dsn_blood_cloud(9);
        if ((ENTITY->animation_frame_id & 7) == 0 && ENTITY->animation_frame_id > 7) {
            neptune_seed_from_dead_move();
            g_playerPosScratch.y = 200;
            g_playerPosScratch.x = (int)(rand() & 0x1ff) - 0x100;
            g_playerPosScratch.z = (int)(rand() & 0x1ff) - 0x100;
            dsn_bb(0x17, 10, 6, 0);
            neptune_seed_from_dead_move();
            dsn_bb(0x17, 9, 2, 0);
        }
        if ((ENTITY->animation_frame_id & 7) == 0 && ENTITY->animation_frame_id > 10) {
            neptune_seed_from_dead_move();
            g_playerPosScratch.y = 200;
            g_playerPosScratch.x = (int)(rand() & 0x1ff) - 0x100;
            g_playerPosScratch.z = (int)(rand() & 0x1ff) - 0x100;
            dsn_bb(0x17, 10, 0xd, 0);
        }
    } else if ((frame & 3) == 0) {
        dsn_bubbles();
    }
    if ((ENTITY->animation_frame_id % 5) == 0 && ENTITY->animation_frame_id > 1) {
        neptune_seed_from_dead_move();
        dsn_bb(0, 0, 2, 0);
    }
}

// 0x2041794 (neptune_devour_finish): the PC's.
static void dsn_devour_finish(void)
{
    ENTITY->status_flags &= 0xFD;
    NE_STATE_BLOCK = 1;
}

// 0x2041470 (neptune_devour_spit): the PC's with blend 3. Not reached on
// the DS (its carry never misses).
static void dsn_devour_spit(void)
{
    dsn_step(0, 0x400);
    if (ENTITY->animation_frame_id == 0x17) {
        ENTITY->action_state++;
        ENTITY->action_ticks_counter = 0x1e;
        ENTITY->status_flags &= 0xFD;
        dsn_set(0, 3);
    }
    if (ENTITY->animation_frame_id > 2 && ENTITY->animation_frame_id < 5) dsn_blood_cloud(9);
    if (ENTITY->animation_frame_id > 4 && (ENTITY->animation_frame_id & 3) == 0) {
        neptune_seed_from_dead_move();
        g_playerPosScratch.y = 200;
        dsn_bb(0x17, 8, 1, 0);
        g_playerPosScratch.x = 800 - (int)(rand() & 0x3ff);
        dsn_bb(0x17, 0xd, 0xd, 0);
    }
    if ((ENTITY->animation_frame_id & 7) == 0) {
        dsn_bubbles();
        dsn_player_splash();
    }
}

// 0x204138c (neptune_devour_recover): the PC's, the move looped (mode 1).
static void dsn_devour_recover(void)
{
    dsn_step(1, 0x400);
    ENTITY->action_ticks_counter--;
    if (ENTITY->action_ticks_counter == 0) {
        NE_STATE_BLOCK = 0x01000001;
        ENTITY->move_speed_current = 0x78;
    }
    RebirthEnemy_AddSpeed(0);
    ENTITY->move_timer--;
    if (ENTITY->move_timer == 0) {
        dsn_bubbles();
        ENTITY->move_timer = 0xb;
    }
}

// 0x2041f50 (neptune_behavior_devour): the PC's wall push of the pair.
static void dsn_behavior_devour(void)
{
    static void (* const acts[7])(void) = {                                             // 0x211cb94
        dsn_devour_seize, dsn_devour_carry, dsn_devour_bite, dsn_devour_swallow,
        dsn_devour_finish, dsn_devour_spit, dsn_devour_recover,
    };
    if (ENTITY->action_state < 7) acts[ENTITY->action_state]();
    const int beforeX = NE_POS->x;
    const int beforeZ = NE_POS->z;
    check_room_collision(NE_POS, 500);
    g_playerDisplacement = NE_POS->x - beforeX;
    player_distance_z    = NE_POS->z - beforeZ;
    ENTITY->unk_c6 = (unsigned short)(ENTITY->unk_c6 + (short)g_playerDisplacement);
    ENTITY->unk_c8 = (unsigned short)(ENTITY->unk_c8 + (short)player_distance_z);
    g_playerEntity.unk_c6 = (unsigned short)(g_playerEntity.unk_c6 + (short)g_playerDisplacement);
    g_playerEntity.unk_c8 = (unsigned short)(g_playerEntity.unk_c8 + (short)player_distance_z);
    ENTITY->position.x = (short)(ENTITY->position.x + (short)g_playerDisplacement);
    ENTITY->position.z = (short)(ENTITY->position.z + (short)player_distance_z);
    g_playerEntity.position.x = (short)(g_playerEntity.position.x + (short)g_playerDisplacement);
    g_playerEntity.position.z = (short)(g_playerEntity.position.z + (short)player_distance_z);
}

// ============================================================================
// Behaviour 5: the bite - 0x2041364, actions 0x211cb7c (six)
// ============================================================================

// 0x204131c (neptune_bite_begin): move 7, blend 0 (the PC: 0x1f).
static void dsn_bite_begin(void)
{
    ENTITY->action_state++;
    ENTITY->move_speed_current = 100;
    dsn_set(7, 0);
    ENTITY->status_flags |= 2;
}

// 0x20410f4 (neptune_bite_close): the move stopping at its end (blend step
// 0x1000) gives up as the PC's (blend 0); the wake as the PC's (node 2,
// nodes 13 / 7 / 1). The reach: node 2's place, 300 (dsn_reach). Caught:
// move 8, blend 0; both +0xaa / +0xac on the shark's place; the player
// facing the shark (+ 0x800), state 6 / 0x0b, flags 2; and the shark put
// 1700 behind the player (0x204006c).
static void dsn_bite_close(void)
{
    if (dsn_step(0, 0x1000) != 0) {
        ENTITY->action_state = 5;
        ENTITY->status_flags &= 0xFD;
        ENTITY->action_ticks_counter = 0x1e;
        dsn_set(0, 0);
        return;
    }
    const unsigned char frame = ENTITY->animation_frame_id;
    if (frame < 0x1e) {
        if ((frame & 1) == 0) {
            dsn_scratch(500, 200, 0);
            dsn_bb(0x17, 8, 2, 0);
        }
    } else if ((frame & 1) == 0) {
        dsn_bubbles();
    }
    entity_rotate_toward_target(PLAYER_T, 0x20);
    neptune_seed_from_dead_move();
    g_playerPosScratch.x = 200;
    if (dsn_reach(300)) {
        ENTITY->action_state++;
        dsn_set(8, 0);
        ENTITY->unk_c6 = (unsigned short)(short)NE_POS->x;
        ENTITY->unk_c8 = (unsigned short)(short)NE_POS->z;
        g_playerEntity.unk_c6 = (unsigned short)(short)NE_POS->x;
        g_playerEntity.unk_c8 = (unsigned short)(short)NE_POS->z;
        g_playerEntity.directionAngle = (short)(ENTITY->angle + 0x800);
        g_playerEntity.animationId     = 6;     // +0x90 = 0x0b06
        g_playerEntity.animFrameId     = 0x0b;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state    = 0;
        g_playerEntity.flags |= 2;
        g_rebirthSharkHold = true;              // the DS's handler for it (RebirthNeptune_PlayerBitten)
        dsn_place_behind(1700, false);
    }
    RebirthEnemy_AddSpeed(0);
}

// 0x204100c (neptune_bite_seize): the move stepped with its root motion on
// z (0x209109c flags 4, blend step 0x1000); at its end move 9 (blend 0),
// sound 0x70, the player's state to 2 (its handler's hold) with +0xa1 1,
// +0xa2 / +0xa3 0, +0x98 3; the struggle 0x5a.
static void dsn_bite_seize(void)
{
    if (dsn_root(0, 0x1000, 4) != 0) {
        ENTITY->action_state++;
        g_playerEntity.action_state = 2;
        dsn_snd(0x70);
        dsn_set(9, 0);
        g_playerEntity.attackAnim         = 1;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf             = 0;
        g_playerEntity.unk_8c             = 3;
        NE_STRUGGLE = 0x5a;
    }
    if ((ENTITY->animation_frame_id & 3) == 0) dsn_player_splash();
}

// 0x2040d18 (neptune_bite_shake): the struggle by 0x20554f8(2); the move
// stepped by 0x209109c (mode 1, no root axis: a step, and another at a
// loop's end); each time round 7 off the player (0x20ad71c; no second-game
// 30), floored at 1 (0x20ad70c); the blood: node 13 group 10, node 7 group
// 13, the player's node 12 group 13 (the PC: joint 6 group 8 and the
// player's part 11 group 8). Every 16th frame as the PC's, the player's node
// 2. The timed effect: only the type-0 one, at node 2, offset (1, 1, 1) (the
// PC: two at the shark's matrix). Let go: move 10, blend 0, the player's
// state to 4 with +0xa1 2, +0xa2 / +0xa3 / +0x98 0, sound 0x70.
static void dsn_bite_shake(void)
{
    NE_STRUGGLE = (short)(NE_STRUGGLE - dsn_struggle());
    if (dsn_root(1, 0x1000, 0) != 0) {
        g_playerEntity.health = (short)(g_playerEntity.health - 7);
        if ((ENTITY->animation_frame_id & 3) == 0) {
            neptune_seed_from_dead_move();
            g_playerPosScratch.y = -100;
            dsn_bb(0x17, 10, 0xd, 0);
            g_playerPosScratch.y = 0;
            dsn_bb(0x17, 0xd, 7, 0);
            Effect_CreateBillboard(0x17, 0xd, 0, dsn_player_node(12), &g_playerPosScratch, 0);
        }
        if (g_playerEntity.health < 0) g_playerEntity.health = 1;
    }
    if ((ENTITY->animation_frame_id & 0xf) == 0) {
        neptune_seed_from_dead_move();
        g_playerPosScratch.y = -100;
        dsn_bb(0x17, 0xd, 0xd, 0);
        g_playerPosScratch.y = 0;
        g_playerPosScratch.x = 200;
        Effect_CreateBillboard(0x17, 0xd, 0, dsn_player_node(2), &g_playerPosScratch, 0);
        dsn_player_splash();
    }
    ENTITY->move_timer--;
    if (ENTITY->move_timer == 0) {
        dsn_scratch(1, 1, 1);
        dsn_bb(0, 0, 2, 0);
        ENTITY->move_timer = 0xb;
    }
    if (NE_STRUGGLE < 0) {
        ENTITY->action_state++;
        ENTITY->move_speed_current = 100;
        dsn_set(10, 0);
        g_playerEntity.action_state       = 4;
        g_playerEntity.attackAnim         = 2;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf             = 0;
        g_playerEntity.unk_8c             = 0;
        dsn_snd(0x70);
    }
}

// 0x2040bf4 (neptune_bite_release): the move stepped plainly (0x209109c,
// no axis, blend step 0x1000); at its end blend 0. The player is let go by
// its own handler, not here; no add-speed.
static void dsn_bite_release(void)
{
    entity_rotate_toward_target(PLAYER_T, 0xFFF0);
    if (dsn_root(0, 0x1000, 0) != 0) {
        ENTITY->action_state++;
        ENTITY->action_ticks_counter = 0x1e;
        ENTITY->status_flags &= 0xFD;
        dsn_set(0, 0);
    }
    if ((ENTITY->animation_frame_id & 7) == 0) {
        dsn_bubbles();
        dsn_player_splash();
    }
}

// 0x2040b00 (neptune_bite_recover): the PC's, the move looped (mode 1).
static void dsn_bite_recover(void)
{
    entity_rotate_toward_target(PLAYER_T, 0xFFE0);
    dsn_step(1, 0x1000);
    ENTITY->action_ticks_counter--;
    if (ENTITY->action_ticks_counter == 0) {
        NE_STATE_BLOCK = 0x01000001;
        ENTITY->move_speed_current = 0x78;
    }
    RebirthEnemy_AddSpeed(0);
    ENTITY->move_timer--;
    if (ENTITY->move_timer == 0) {
        dsn_bubbles();
        ENTITY->move_timer = 0xf;
    }
}

static void dsn_behavior_bite(void)
{
    static void (* const acts[6])(void) = {                                             // 0x211cb7c
        dsn_bite_begin, dsn_bite_close, dsn_bite_seize, dsn_bite_shake, dsn_bite_release, dsn_bite_recover,
    };
    if (ENTITY->action_state < 6) acts[ENTITY->action_state]();
}

// ============================================================================
// State 1: the run - 0x2042868, the attack choice 0x204276c, the behaviour
// call 0x2042744 (table 0x211cb64)
// ============================================================================

// 0x204276c (neptune_choose_attack): the PC's.
static void dsn_choose_attack(void)
{
    g_playerPosScratch.x = (int)ENTITY->player_pos_x;
    g_playerPosScratch.z = (int)ENTITY->player_pos_z;
    entity_update_wander_turn(NE_ROOM_HIT, &ENTITY->splatter_flag, &ENTITY->angle_turn_delta, 0x20, 0x3c);
    if (g_playerEntity.isBeingAttackedFlag != 0) return;
    if ((ENTITY->behavior_flags & 2) != 0) return;
    if ((short)turn_toward_target(PLAYER_T, 0x300) != 0) return;
    if (g_playerEntity.health < 0x1a) {
        if (g_playerDisplacement < 0xdac) {
            ENTITY->ignore_player_flag = 1;
            ENTITY->action_behavior = 4;
            ENTITY->action_state = 0;
        }
    } else if (g_playerDisplacement < 0xbb8) {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 5;
        ENTITY->action_state = 0;
    }
}

// 0x2042868 (neptune_state_run): the PC's.
static void dsn_state_run(void)
{
    static void (* const behaviours[6])(void) = {                                       // 0x211cb64
        dsn_behavior_swim, dsn_behavior_lunge, dsn_behavior_retreat,
        dsn_behavior_circle, dsn_behavior_devour, dsn_behavior_bite,
    };
    zone_path_find(PLAYER_T->x, PLAYER_T->z, (int*)&ENTITY->player_pos_x, (int*)&ENTITY->player_pos_z);
    const int dz = PLAYER_T->z - NE_POS->z;
    const int dx = PLAYER_T->x - NE_POS->x;
    g_playerDisplacement = (dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz);
    ENTITY->status_flags &= 0x1F;
    if ((ENTITY->behavior_flags & 1) == 0 && g_playerDisplacement < 10000) ENTITY->status_flags |= 0x40;
    entity_check_visual_range(4000);
    if (ENTITY->ignore_player_flag == 0) dsn_choose_attack();
    if (ENTITY->action_behavior < 6) behaviours[ENTITY->action_behavior]();
}

// ============================================================================
// State 0: the set-up - 0x2042940 (neptune_state_init)
// As the PC's, with: no move yet (+0xa1 = 0xff, then move 0, blend 3; the
// boss move 2, blend 3); the first step the DS's. DS only, not ours: the
// model set-up 0x20558c0(e, 0x10 for kind 0x0b, else 0x11 - em0b00 / em0b01),
// the player's handlers put in 0x213aee4 [11] (0x20402c0) and 0x213ae98 [11]
// (0x20401a0) - here RebirthNeptune_PlayerBitten / _PlayerEaten behind
// g_rebirthSharkHold - and the shadow (0x2091624(2.2, 1.6); 0x2091514 600 x
// 2500 and 0x20915d4(-300, 0), the small one 300 x 1000): ours keeps the
// PC's quad. Ours, not the DS's: the small one's 0x800 scale (+0xCA; the DS
// draws its own smaller model em0b01 instead, about 0.41 of em0b00, ours has
// em0b00's mesh) and ResetJointTransforms before the first pose.
// ============================================================================
static void dsn_state_init(void)
{
    NE_STATE_BLOCK = 1;
    NE_SCA_FIELD00 = 0;
    ENTITY->animationId = 0xff;
    NE_UNK_C1 = 0;
    ENTITY->action_ticks_counter = 0xf;
    ENTITY->hit_state = 0;
    ResetJointTransforms();
    g_svecScratch.x = 0;
    g_svecScratch.y = 0;
    g_svecScratch.z = 0;
    g_animFrameIdSave = 0x404040;
    if ((ENTITY->behavior_flags & 2) == 0) {
        FUN_004565f0(&g_svecScratch, (SVECTOR*)&ENTITY->pushVelocity, 2000, 300);
        ENTITY->Sca_info = (unsigned int)(uintptr_t)neptune_sca_info_big;          // 0x211cb34: the PC's
    } else {
        FUN_004565f0(&g_svecScratch, (SVECTOR*)&ENTITY->pushVelocity, 1000, 150);
        NE_PITCH = 0x0800;                                                          // ours (see above)
        ENTITY->Sca_info = (unsigned int)(uintptr_t)neptune_sca_info_small;        // 0x211cb4c: the PC's
    }
    rand();
    const unsigned short r1 = (unsigned short)rand();
    const unsigned short r2 = (unsigned short)rand();
    const unsigned short r3 = (unsigned short)rand();
    ENTITY->health = (short)((r1 & 7) + (r2 & 7) + 0x28 + (r3 & 7));
    dsn_set(0, 3);
    if ((ENTITY->behavior_flags & 1) != 0) {
        dsn_set(2, 3);
        NE_STATE_BLOCK = 0x00010101;
    }
    dsn_step(0, 0x400);
    ENTITY->move_timer = 7;
    ENTITY->move_max_steps = 5;
    ENTITY->splatter_flag = 0;
    ENTITY->angle_turn_delta = 0;
    neptune_seed_from_dead_move();
    g_playerPosScratch.x = 1000;
    RotMatrix(NE_ROT, &g_matrixScratch);
    RebirthEnemy_ApplyInPlace(&g_matrixScratch, &g_playerPosScratch);       // 0x2042940: one vector in and out
    ENTITY->position.x = (short)(ENTITY->position.x + (short)g_playerPosScratch.x);
    ENTITY->position.z = (short)(ENTITY->position.z + (short)g_playerPosScratch.z);
    if (ENTITY->behavior_flags == 2) ENTITY->status_flags |= 2;
}

// ============================================================================
// State 2: the death - 0x2040ab8, kinds 0x211cad4
// ============================================================================

// 0x20408a0 (neptune_death_thrash): the move with its root motion on x and z
// (0x209109c flags 5) in place of the PC's 0x800 add-speed; at its end move
// 0, blend 0, the half-turn (not masked) and one more step (blend step
// 0x1000). No hit-latch reset.
static void dsn_death_thrash(void)
{
    if (dsn_root(0, 0x400, 5) != 0) {
        ENTITY->action_behavior++;
        ENTITY->move_speed_current = 0x78;
        dsn_set(0, 0);
        ENTITY->angle = (short)(ENTITY->angle + 0x800);
        dsn_step(0, 0x1000);
    }
}

// 0x204090c (neptune_death_turn): the PC's (move 1, blend 3, sound 0x71; the
// burst at nodes 13, 3 and 10 with light 0x1e).
static void dsn_death_turn(void)
{
    ENTITY->action_behavior++;
    ENTITY->move_speed_current = 0x50;
    ENTITY->action_ticks_counter = 0x1e;
    if ((short)turn_toward_target(PLAYER_T, 0x400) != 0) {
        ENTITY->action_behavior = 2;
        ENTITY->move_speed_current = 0x78;
        return;
    }
    dsn_set(1, 3);
    dsn_snd(0x71);
    ENTITY->move_timer = 7;
    neptune_seed_from_dead_move();
    g_playerPosScratch.y = -100;
    dsn_bb(0x17, 0xd, 0xd, 0x1e);
    g_playerPosScratch.y = 0;
    dsn_bb(0x17, 8, 3, 0x1e);
    dsn_bb(0x17, 8, 10, 0x1e);
    dsn_death_thrash();
}

// 0x2040840 (neptune_death_sink): the add-speed, the move looped; no turn
// toward the player and no hit-latch reset; the PC's end.
static void dsn_death_sink(void)
{
    RebirthEnemy_AddSpeed(0);
    dsn_step(1, 0x400);
    ENTITY->action_ticks_counter--;
    if (ENTITY->action_ticks_counter == 0) {
        NE_STATE_BLOCK = 1;
        ENTITY->blend_counter = 0x3f;
        ENTITY->hit_state = 0;
    }
}

// 0x2040a00 (neptune_death_normal): the PC's.
static void dsn_death_normal(void)
{
    static void (* const stages[3])(void) = { dsn_death_turn, dsn_death_thrash, dsn_death_sink };    // 0x211cae4
    if (ENTITY->action_behavior < 3) stages[ENTITY->action_behavior]();
    if ((ENTITY->behavior_flags & 2) != 0) return;
    ENTITY->move_timer--;
    if (ENTITY->move_timer == 0) {
        ENTITY->move_timer = 7;
        dsn_bubbles();
    }
}

// ---- the boss's death: 0x2040818, stages 0x211cb08 --------------------------

// 0x2040648 (neptune_boss_death_charge): the PC's (blend 3), and sound 0x73
// at the end and at frame 12, 0x74 at frame 25.
static void dsn_boss_charge(void)
{
    entity_rotate_toward_target(PLAYER_T, 0xFFF8);
    if (dsn_step(0, 0x400) != 0) {
        ENTITY->action_behavior++;
        dsn_set(3, 3);
        ENTITY->move_speed_current = 100;
        dsn_snd(0x73);
    }
    if (ENTITY->animation_frame_id > 0xc && ENTITY->animation_frame_id < 0x19) {
        ENTITY->angle = (short)(ENTITY->angle + 0x400);
        const int aligned = turn_toward_target(PLAYER_T, 0x400);
        ENTITY->angle = (short)(ENTITY->angle - 0x400);
        RebirthEnemy_AddSpeed(((short)aligned == 0) ? 0xc00 : 0x400);
    }
    if (ENTITY->animation_frame_id == 0xc) dsn_snd(0x73);
    if (ENTITY->animation_frame_id == 0x19) dsn_snd(0x74);
}

// 0x204073c (neptune_boss_death_begin): the PC's (move 2, blend 3, sound
// 0x73; the burst at node 8 - 0x20182bc, in the kind's blood colour).
static void dsn_boss_begin(void)
{
    Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);                           // 0x20b3864
    ENTITY->action_behavior++;
    ENTITY->move_speed_current = 0x96;
    neptune_seed_from_dead_move();
    g_playerPosScratch.x = -100;
    Effect_CreateBillboard(0, 0, 3, dsn_node(8), &g_playerPosScratch, 0);
    ENTITY->action_ticks_counter = 0x2d;
    dsn_set(2, 3);
    dsn_snd(0x73);
    dsn_boss_charge();
}

// 0x2040584 (neptune_boss_death_charge2): the PC's (blend 3), sound 0x73 at
// frame 12.
static void dsn_boss_charge2(void)
{
    entity_rotate_toward_target(PLAYER_T, 0xFFF8);
    if (dsn_step(0, 0x400) != 0) {
        ENTITY->action_behavior++;
        dsn_set(4, 3);
        ENTITY->move_speed_current = 0;
        ENTITY->action_ticks_counter = 0x2d;
    }
    ENTITY->angle = (short)(ENTITY->angle + 0x400);
    const int aligned = turn_toward_target(PLAYER_T, 0x400);
    ENTITY->angle = (short)(ENTITY->angle - 0x400);
    RebirthEnemy_AddSpeed(((short)aligned == 0) ? 0xc00 : 0x400);
    if (ENTITY->animation_frame_id == 0xc) dsn_snd(0x73);
}

// 0x2040454 (neptune_boss_death_beach): the PC's (blend 3), the move looped
// (mode 1); DS: sound 0x74 as it lands, 0x73 at frames 10 and 17; the
// shadow's colour 0x20555b4 (ours the PC's BillboardSetColor).
static void dsn_boss_beach(void)
{
    if (ENTITY->action_state == 0) {
        if (ENTITY->animation_frame_id == 0) dsn_snd(0x73);
        ENTITY->action_ticks_counter--;
        if ((short)ENTITY->action_ticks_counter < 0 && ENTITY->animation_frame_id == 8) {
            ENTITY->action_state++;
            dsn_set(5, 3);
            ENTITY->action_ticks_counter = 0x46;
        }
    } else if (ENTITY->action_state == 1) {
        ENTITY->action_behavior++;
        ENTITY->action_state = 0;
        dsn_set(5, 3);
        BillboardSetColor(&ENTITY->pushVelocity, 1, 2, 0x00FFFF50);
        BillboardAdjSize(&ENTITY->pushVelocity, -100, -100);
        dsn_snd(0x74);
        ENTITY->status_flags |= 2;
        ENTITY->action_ticks_counter = 0x5a;
    }
    dsn_step(1, 0x400);
    if (ENTITY->animation_frame_id == 10 || ENTITY->animation_frame_id == 0x11) dsn_snd(0x73);
}

// 0x20403f4 (neptune_boss_death_fade): the PC's.
static void dsn_boss_fade(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->health = -1;
        BillboardAdjSize(&ENTITY->pushVelocity, 6, 6);
        ENTITY->action_ticks_counter--;
        if (ENTITY->action_ticks_counter == 0) ENTITY->action_state++;
    }
    dsn_step(0, 0x400);
}

static void dsn_death_boss(void)
{
    static void (* const stages[5])(void) = {                                           // 0x211cb08
        dsn_boss_begin, dsn_boss_charge, dsn_boss_charge2, dsn_boss_beach, dsn_boss_fade,
    };
    if (ENTITY->action_behavior < 5) stages[ENTITY->action_behavior]();
}

// 0x2040ab8 (neptune_state_death): the PC's.
static void dsn_state_death(void)
{
    if (ENTITY->ignore_player_flag == 0) {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 0;
    }
    if ((ENTITY->behavior_flags & 1) == 0) dsn_death_normal();                     // 0x211cad4
    else dsn_death_boss();
}

// ============================================================================
// 0x2042c3c (neptune_update): the PC's. (The touch result the DS keeps in
// +0x198 has no reader in this code; ours keeps the PC's shadow quad drawn
// here - the DS's engine draws its own; the gate is ours, the DS's
// 0x205587c.)
// ============================================================================
static void dsn_update(void)
{
    static void (* const states[6])(void) = {                                           // 0x211cb1c
        dsn_state_init, dsn_state_run, dsn_state_death, dsn_state_none, dsn_state_none, dsn_state_none,
    };
    if (ENTITY->state != 0 && (ENTITY->behavior_flags & 0x80) != 0) return;
    if ((g_message_flags & 4) != 0) {
        if (ENTITY->state < 6) states[ENTITY->state]();
        SetEntityScaHitData(ENTITY);
        ResolveEntityScaCollision((Entity*)&g_playerEntity, ENTITY);
        HandleEnemyPlayerCollisions();
        VECTOR probe;
        const int* seed = (const int*)((char*)g_deadMoveValue + 0x14);
        probe.y   = seed[1];
        probe.z   = seed[2];
        probe.pad = seed[3];
        probe.x   = 800;
        RotMatrix(NE_ROT, &g_matrixScratch);
        RebirthEnemy_ApplyInPlace(&g_matrixScratch, &probe);                // 0x2042c3c: one vector in and out
        NE_POS->x += probe.x;
        NE_POS->z += probe.z;
        ENTITY->splatter_flag |= check_room_collision(NE_POS, 600);
        NE_ROOM_HIT = (unsigned short)(uintptr_t)g_tempVar;
        NE_POS->x -= probe.x;
        NE_POS->z -= probe.z;
    }
    ENTITY->has_enter_switch_zone = (unsigned char)is_entity_in_switch_zone(NE_POS, g_CurrentRdtDataTypePtr);
    if (ENTITY->has_enter_switch_zone != 0) {
        entity_add_fade_sprite(NE_POS, (short*)&ENTITY->pushVelocity, 0, ENTITY->angle);
    }
}

// ============================================================================
// RebirthNeptune_PlayerBitten - 0x20402c0, the handler the DS shark's set-up
// puts in the player's state-6 table (0x213aee4 [11]): the player in the
// jaws (state 6 / 0x0b). Call it first in the PC routine of that slot
// (g_playerAnimFunctions[0x1e], player_anim_poison_death 0x004401c0); false:
// not a DS shark's hold, the PC's runs.
//   0: +0xa1 / +0xa2 / +0xa3 / speed 0, +0x98 3, the hit flag 1, the PC's
//      sound (0x20b8210(3, 0)), the DS move 0x805a; then as 1;
//   1: the move with its root motion on z (0x20adce4 flags 4), to its end -
//      the shark's clamp moves the player on to 2;
//   2: the move 0x806d (3: looped, root motion on z) - held until the shark
//      lets go (4);
//   4: the move 0x806e, +0x98 3 (5: to its end) - then the control state,
//      the hit flag 0, flags without 2.
// Not ported: the player's voice 0 (0x20abd88(0)).
// ============================================================================
bool RebirthNeptune_PlayerBitten(void)
{
    if (!g_rebirthSharkHold || !Rebirth_PlayerDS()) return false;
    if (g_playerEntity.animationId != 6 || g_playerEntity.animFrameId != 0x0b) return false;
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.action_state       = 1;
        g_playerEntity.attackAnim         = 0;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf             = 0;
        g_playerEntity.unk_8c             = 3;
        g_playerEntity.move_speed_current = 0;
        g_playerEntity.isBeingAttackedFlag = 1;
        Play3DSnd(3, 0, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
        Rebirth_Play(0x805a);
        // falls into 1
    case 1:
        Rebirth_StepRoot(0, 0x400, 4);
        break;
    case 2:
        g_playerEntity.action_state = 3;
        Rebirth_Play(0x806d);
        break;
    case 3:
        Rebirth_StepRoot(1, 0x400, 4);
        break;
    case 4:
        Rebirth_Play(0x806e);
        g_playerEntity.action_state = 5;
        g_playerEntity.unk_8c       = 3;
        break;
    case 5:
        if (Rebirth_StepRoot(0, 0x400, 4) != 0) {
            g_playerEntity.animationId     = 1;
            g_playerEntity.animFrameId     = 0;
            g_playerEntity.action_behavior = 0;
            g_playerEntity.action_state    = 0;
            g_playerEntity.isBeingAttackedFlag = 0;
            g_playerEntity.flags &= 0xfd;
            g_rebirthSharkHold = false;
        }
        break;
    }
    return true;
}

// ============================================================================
// RebirthNeptune_PlayerEaten - 0x20401a0, the handler the DS shark's set-up
// puts in the player's state-7 table (0x213ae98 [11]): the player swallowed
// (state 7 / 0x0b). Call it first in the PC routine of that slot
// (g_playerAnimFunctions[0x31], player_anim_death_billboard 0x00440230);
// false: not a DS shark's, the PC's runs.
//   0: +0xa1 3, +0xa2 / +0xa3 / +0x98 0, the hit flag 1, the DS move 0x805b;
//   1: the move stepped (0x20adce4, no axis); at its frame 0x12 the player's
//      nodes 1-8 hidden (0x209fbcc: chest, arms, head), at 0x13 nodes 10, 11
//      and 15 (left thigh and shin, right foot) and 16 (the model has no
//      node 16: nothing here) - the shark's bite moves it on to 2;
//   2: the player's model switched off (its draw bit cleared, scaled to
//      1/4096) - ours: every part hidden, as RebirthYawn.inc does. Not
//      ported: the DS's +6 and +8 (flags) cleared with it.
// The PC's (the drag matrix) does not run.
// ============================================================================
bool RebirthNeptune_PlayerEaten(void)
{
    if (!g_rebirthSharkHold || !Rebirth_PlayerDS()) return false;
    if (g_playerEntity.animationId != 7 || g_playerEntity.animFrameId != 0x0b) return false;
    JointStruct* const pj = g_playerEntity.jointsStructs;
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.action_state       = 1;
        g_playerEntity.attackAnim         = 3;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf             = 0;
        g_playerEntity.unk_8c             = 0;
        g_playerEntity.isBeingAttackedFlag = 1;
        Rebirth_Play(0x805b);
        // falls into 1
    case 1:
        Rebirth_StepRoot(0, 0x400, 0);
        if (pj != NULL) {
            if (g_playerEntity.animation_frame_id == 0x12) {
                for (int n = 1; n < 9; n++) pj[s_dsnPlayerPart[n]].flags &= 0xFE;
            }
            if (g_playerEntity.animation_frame_id == 0x13) {
                pj[s_dsnPlayerPart[10]].flags &= 0xFE;
                pj[s_dsnPlayerPart[11]].flags &= 0xFE;
                pj[s_dsnPlayerPart[15]].flags &= 0xFE;
            }
        }
        break;
    case 2:
        if (pj != NULL) {
            for (int i = 0; i < 15; i++) pj[i].flags &= 0xFE;
        }
        // The DS clears the player's whole flag byte here (+8 = 0). Its bit 1 is
        // the "held: nothing pushes against me" bit the seize set, so from here
        // the body blocks again: when the shark's own bit clears at the end of
        // the swallow it is pushed back off the spot (28750 -> 28030 in the DS
        // run of 25 Nov 2026) and stays held there. Only that bit is cleared
        // here: ours keeps bit 0 for the death that follows.
        g_playerEntity.flags &= 0xFD;
        break;
    }
    return true;
}
