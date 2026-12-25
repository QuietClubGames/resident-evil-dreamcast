// ============================================================================
// RebirthChimera.inc - REBIRTH MODE: Deadly Silence's chimera (DS 0x2039d10-
// 0x203e2a4, update 0x203dcc8, kind 9, moves em0900). Included at the end of
// Chimera.cpp; chimera_update hands the whole enemy to dsk_update while DSK
// is true, so the DS's own state, behaviour, hit and death tables run and
// the PC routines above are left alone. Research/DS_Rebirth/chimera_diff.md
// lists every routine against its PC twin.
//
// Fields: the DS body's bytes sit where ours do, moved by the usual amounts
// (+0x90..0x93 = our 0x84..0x87, +0x94 health, +0x96 hit_state, +0x98
// blend_counter, +0xa0 death_timer, +0xa1 animationId, +0xa2
// animation_frame_id, +0xa3 timing_control, +0xa6 C_SPEED_W, +0xa8 C_TICKS,
// +0xaa / +0xac unk_c6 / unk_c8, +0x176 / +0x178 player_pos_x / _z, +0x17c
// C_TURN_STEP, +0x17e C_PATH_LATCH, +0x180 C_TOUCH_LATCH, +0x182 C_REPAUSE,
// +0x184 C_FADE_FREEZE, +0x186 C_WALL_HIT, +0x188 C_WALL_FRAMES, +0x18a
// C_FAR_LATCH, +0x18c C_GRAB_MASH, +0x18e C_HARD_MODE). Two words have no
// twin and live in a table beside the enemy list: +0x190, the count the dive
// reads its speed table with, and +0x192, the parts blown off.
//
// The chimera's +0xa1 IS its move number (0x20559cc -> 0x20a0490), unlike the
// zombie's.
//
// DS node numbers: this routine's node n is our part n - 1 (node 0 the
// chimera itself). That is NOT the order of the model's own node list (EM0900,
// obj1, obj12..obj17, obj2..obj11), which the zombie port follows; it is taken
// here because four of the DS's uses then land on the PC's joints exactly -
// the shadow's height from node 4 (the PC: joint 3), the claws' reach at
// nodes 7 and 0xb (joints 6 and 10) and the bite's blood at node 7 (joint 6).
// A GUESS all the same until seen on the DS running; s_dskNodePart is the one
// place to change.
//
// Not ported (each marked where it would be):
//  - the player's voice (0x20abd88) - the PC's cry stands in where the PC has
//    one at the same place;
//  - the DS's own chimera sounds (archive 0x4f-0x57, 0xcc): played as the
//    PC's chimera sounds, matched by where each is used (dsk_snd);
//  - the byte 0x2143cc0 + 0xf43 the bite sets when it kills (not identified);
//  - 0x20558c0 / 0x2091624 (the DS model and shadow set-up; ours keeps the
//    PC's), 0x2094d6c / 0x20937bc and every other Master of Knifing branch;
//  - the body's +0xae = 0x1000 at the set-up (no twin found; ours leaves the
//    PC's zeros).
// ============================================================================
#include <math.h>

// The DS player's calls (RebirthPlayer.cpp).
bool Rebirth_PlayerDS(void);
void Rebirth_Play(int move);                                        // 0x20adad0
int  Rebirth_Step(unsigned int mode, int blendStep);                // 0x20adcf8
int  Rebirth_StepRoot(unsigned int mode, int blendStep, unsigned int flags);   // 0x20adce4
void Rebirth_SetFrame(int f);

// Set by the DS chimera's grab when it puts the player in the hold (state 6,
// frame id 9); RebirthChimera_PlayerHeld answers only while it is set.
bool g_rebirthChimeraGrab = false;

// ---- helpers ---------------------------------------------------------------

// A DS node as our joint matrix (see the note above): node 0 the chimera.
// (17 Nov, after the fork's note: the node number is the model's node LIST
// order - EM0900, obj1, obj12..obj17, obj2..obj11 - as the Hunter's own part ->
// node table 0x211c604 shows for its model; so the DS's literal nodes here,
// each the PC's joint number plus one, land on other parts than the PC's.
// That is what the DS does; not yet seen on the DS running.)
static const signed char s_dskNodePart[18] = { -1, 0, 11, 12, 13, 14, 15, 16, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
static void* dsk_node(int node)
{
    const int part = s_dskNodePart[node];
    if (part < 0 || part >= ENTITY->jointCount) return (void*)C_LOCAL_MATRIX;
    return (void*)&ENTITY->jointsStructs[part].world;
}

// 0x20559cc -> 0x20a0490: another number is another move, from its frame 0;
// the same number again is left alone.
static void dsk_anim(int n)
{
    if (ENTITY->animationId != (unsigned char)n) {
        ENTITY->animationId = (unsigned char)n;
        RebirthEnemy_Force(n);
    }
}

static inline int dsk_step(unsigned int mode, int blendStep) { return RebirthEnemy_Step(mode, blendStep); }             // 0x2075738
static inline int dsk_root(unsigned int mode, int blendStep, unsigned int flags) { return RebirthEnemy_StepRoot(mode, blendStep, flags); }   // 0x209109c

// 0x20b8110(n): a sound of the DS enemy archive. The DS chimera's are 0x4f-
// 0x57 and the landing 0xcc; our disc has the PC's nine, so each is the PC
// sound the PC routine plays at the same place (INFERRED from use, no table):
// 0x4f steps and the crouch (0), 0x50 the leaps (1), 0x51 / 0xcc a landing
// (4), 0x52 the spit's start and the swipe's hit (5), 0x53 the bite and the
// spit's hit (6), 0x54 the stagger (7), 0x55 the death and the knocked-down
// cry (8), 0x56 the swipe and the dive (3), 0x57 the fall when the player is
// thrown (8).
static void dsk_snd(int se)
{
    switch (se) {
    case 0x4f: Snd_em(0); break;
    case 0x50: Snd_em(1); break;
    case 0x51: case 0xcc: Snd_em(4); break;
    case 0x52: Snd_em(5); break;
    case 0x53: Snd_em(6); break;
    case 0x54: Snd_em(7); break;
    case 0x55: Snd_em(8); break;
    case 0x56: Snd_em(3); break;
    case 0x57: Snd_em(8); break;
    }
}

// The landing: sound 0x51 in stage 4 (the room word's low byte), 0xcc elsewhere.
static void dsk_snd_land(void) { dsk_snd(g_stageId == 4 ? 0x51 : 0xcc); }

// 0x20ad804: the player can be caught (as entities/RebirthZombie3.inc
// dsz_player_free; the two bytes at 0x2147cc0 + 0x542 / + 0x543 the DS also
// wants 0 are not mapped).
static bool dsk_player_free(void)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return false;
    if (g_playerEntity.health < 0) return false;
    if (g_playerEntity.animationId != 1) return false;
    return (g_main_state_flags & 0x01000900) == 0;
}

// 0x203d1d0: the player in view (0x20d98fc: the turn within the half angle and
// the STRAIGHT distance - the PC's is a wedge and |dx| + |dz|), nothing in
// the way (0x20d9764) and not being attacked.
static bool dsk_view(int halfAngle, int distance)
{
    if (!RebirthEnemy_View(halfAngle, distance, CH_PLAYER_T_INT[0], CH_PLAYER_T_INT[2])) return false;
    if (check_line_of_sight(CH_PLAYER_T) != 0) return false;
    return g_playerEntityPointer.isBeingAttackedFlag == 0;
}

static inline void dsk_scratch(int x, int y, int z)
{
    g_playerPosScratch.x = x;
    g_playerPosScratch.y = y;
    g_playerPosScratch.z = z;
}

// 0x2039f2c(5, 0): the hit's billboard (type 0, group 0) at node 5, the offset
// whatever the caller left in the place scratch. (The PC: joint 3.)
static void dsk_spark(void)
{
    Effect_CreateBillboard(0, 0, 0, dsk_node(5), &g_playerPosScratch, 0);
}

// 0x203a014: the acid - five type 0x1d billboards (groups 5..1) round the
// chimera itself at (100, -1500, 0), fanned away from the player's facing.
// The PC has four, and two more on the torso first; the DS has neither.
static void dsk_acid_burst(void)
{
    dsk_scratch(100, -1500, 0);
    for (int g = 5; g != 0; g--) {
        const short yaw = (short)((g_playerEntityPointer.directionAngle - ENTITY->angle) + 0x600 + (g - 1) * 0x100);
        Effect_CreateBillboard(0x1d, (unsigned char)g, yaw, C_LOCAL_MATRIX, &g_playerPosScratch, 0);
    }
}

// 0x20d9c80(speed, a, b, floor): a thrown body - `speed` along the facing
// (every caller passes 0), the height falls by a + b * death_timer, and the
// count goes up until the floor.
static void dsk_ballistic(int speed, int a, int b, int floor)
{
    if (speed != 0) {
        ENTITY->scaMatrixData.localMatrix.t[0] += (RebirthEnemy_Cos(ENTITY->angle) * speed) / 0x1000;
        ENTITY->scaMatrixData.localMatrix.t[2] += (-RebirthEnemy_Sin(ENTITY->angle) * speed) / 0x1000;
    }
    C_Y -= (short)(b * ENTITY->death_timer + a);
    if (floor < C_Y) {
        C_Y = floor;
    } else {
        ENTITY->death_timer = (unsigned char)(ENTITY->death_timer + 1);
    }
}

// 0x20554f8(0): what a held player takes off the hold this update - 1, plus
// (c0 * 1 + c1 * 1 + c2 * 1) / 10 (table 0x211e31c row 0; at least 1 when the
// sum is not 0). c0 = 18 with a direction in the pad word, c1 = 10 with a
// button, c2 the touch screen's (Master of Knifing only: 0 here). The pad
// bits as entities/RebirthCrow.inc dsc_struggle takes them.
static int dsk_struggle(void)
{
    const int c0 = (((g_PlayerPadHeld >> 8) & 0xF0) != 0) ? 0x12 : 0;
    const int c1 = ((g_PlayerPadHeld & 0xF0) != 0) ? 10 : 0;
    int sum = c0 + c1;
    if (sum != 0) {
        sum /= 10;
        if (sum == 0) sum = 1;
    }
    return sum + 1;
}

// 0x20ad71c(kind, n): n off the player's health (the main game: no scaling).
static void dsk_hurt_player(int n)
{
    g_playerEntityPointer.health = (short)(g_playerEntityPointer.health - n);
}

// The hit the DS gives the player with a blow: 0x20d9818 picks the side
// (taken as the PC's is_facing_toward_entity), the attacked flag is side + 1
// and the player's state side + 0x66.
static unsigned int dsk_hit_side(void)
{
    const unsigned int facing = is_facing_toward_entity(&g_playerEntityPointer) & 0xff;
    g_scaled_down_dist = facing;
    g_playerEntityPointer.isBeingAttackedFlag = (unsigned char)(facing + 1);
    g_playerEntityPointer.action_behavior = (unsigned char)(facing + 0x66);
    return facing;
}

static inline void dsk_set(int ignore, int behavior, int state)
{
    ENTITY->ignore_player_flag = (unsigned char)ignore;
    ENTITY->action_behavior = (unsigned char)behavior;
    ENTITY->action_state = (unsigned char)state;
}

static inline void dsk_control(void)       // +0x90..0x93 = 1, 0, 0, 0
{
    ENTITY->state = 1;
    dsk_set(0, 0, 0);
}

// The corpse's shadow as the dissolve starts: 0x20555b4 (the colour, and the
// height put to 0), then the quad shrunk to nothing.
static void dsk_corpse_shadow(void)
{
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 2);
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 8);
    C_FADE_FREEZE = 1;
    BillboardSetColor(C_QUAD, 1, 2, 0x00ffff50);
    C_Y = 0;
    BillboardSetSize(C_QUAD, 0, 0);
}

// The steps' sound (0x4f) by the move and its frame: move 2 at 1 and 7, move
// 3 at 1 and 12, and - the walk only - move 9 at 1 and 15.
static void dsk_step_sounds(bool walk)
{
    const unsigned char f = ENTITY->animation_frame_id;
    if (ENTITY->animationId == 2 && (f == 1 || f == 7)) dsk_snd(0x4f);
    if (ENTITY->animationId == 3 && (f == 1 || f == 0xc)) dsk_snd(0x4f);
    if (walk && ENTITY->animationId == 9 && (f == 1 || f == 0xf)) dsk_snd(0x4f);
}

// ---- state 1's behaviours (table 0x211ca24) ---------------------------------

// 0x203cab8 - idle, the floor kinds (and brain slots 3 and 4): the kind's own
// move looping. DS: the step's blend argument is 0x14, not 0x400.
static void dsk_idle_floor(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        dsk_anim(ENTITY->behavior_flags);
        ENTITY->blend_counter = 3;
    } else if (ENTITY->action_state != 1) {
        return;
    }
    dsk_step(1, 0x14);
}

// 0x203c9ac - idle on the ceiling (and brain slot 5): move 1 looping for a
// random time, shorter once a way to the player is known.
static void dsk_idle_ceiling(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        dsk_anim(1);
        C_TICKS = (short)((rand() & 0x3f) + 0x50 - (C_PATH_LATCH & 1) * 0x50);
        ENTITY->blend_counter = 3;
    } else if (ENTITY->action_state != 1) {
        return;
    }
    dsk_step(1, 0x400);
    const short prev = C_TICKS;
    C_TICKS = (short)(C_TICKS - 1);
    if (prev == 0) dsk_set(0, 0, 0);
}

// 0x203cb34 - behaviour 0, by kind (table 0x211c9f0).
static void dsk_behavior_idle(void)
{
    if (ENTITY->behavior_flags < 2) dsk_idle_floor();
    else if (ENTITY->behavior_flags == 2) dsk_idle_ceiling();
}

// 0x203c704 - the walk's and the flee's timer. DS: the move loops (mode 1,
// or 3 - backwards - while the player's attacked flag has bit 0).
static void dsk_walk_timeout(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        C_TICKS = (short)((unsigned short)ENTITY->action_behavior * (rand() & 0x1f));
        if ((ENTITY->action_behavior >> 1) == 0) {
            C_TICKS = (short)(C_TICKS + 0x50);
        }
    } else if (ENTITY->action_state != 1) {
        return;
    }
    dsk_step(((g_playerEntityPointer.isBeingAttackedFlag & 1) << 1) | 1, 0x400);
    const short prev = C_TICKS;
    C_TICKS = (short)(C_TICKS - 1);
    if (prev == 0) dsk_set(0, 0, 0);
}

// 0x203c820 - behaviour 1, the walk. DS: the add-speed is its own, the steps
// sound at set frames of each move (the PC: every 6 / 10 / 15 frames).
static void dsk_behavior_walk(void)
{
    if ((C_PATH_LATCH & 1) == 0) {
        const int turn = turn_toward_target(CH_PLAYER_T, 0x10);
        ENTITY->angle = (short)(ENTITY->angle + (short)turn * (int)(C_PATH_LATCH & 1));
    } else {
        zone_path_find((short)CH_PLAYER_T_INT[0], (short)CH_PLAYER_T_INT[2],
                       (int*)&ENTITY->player_pos_x, (int*)&ENTITY->player_pos_z);
        dsk_scratch(ENTITY->player_pos_x, 0, ENTITY->player_pos_z);
        entity_rotate_toward_target(&g_playerPosScratch, 0x40);
    }
    dsk_walk_timeout();
    RebirthEnemy_AddSpeed(0);
    dsk_step_sounds(true);
}

// 0x203c570 - behaviour 2, the timed turn to the player. DS: the move loops.
static void dsk_behavior_turn(void)
{
    const unsigned char state = ENTITY->action_state;
    if (state == 0) {
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->action_state = 1;
        C_TICKS = (short)((rand() & 0x1f) + 0x50);
    } else if (state != 1) {
        if (state != 2) return;
        dsk_set(0, 0, 0);
        if ((C_PATH_LATCH & 1) != 0) C_FAR_LATCH = 1;
        ENTITY->player_pos_x = (short)CH_PLAYER_T_INT[0];
        ENTITY->player_pos_z = (short)CH_PLAYER_T_INT[2];
        return;
    }
    const int turn = turn_toward_target(CH_PLAYER_T, C_TURN_STEP);
    const short prev = C_TICKS;
    C_TICKS = (short)(C_TICKS - 1);
    if (prev == 0 || turn == 0) ENTITY->action_state = 2;
    dsk_step(1, 0x400);
    ENTITY->angle = (short)(ENTITY->angle + (short)turn);
}

// 0x203c288 - behaviour 3, the two-claw swipe (move 8). DS: the claws are
// nodes 7 and 0xb; the player must be free to be caught (0x20ad804); the hit
// is 20, one billboard at the CHIMERA's own place (0, +2520, 0) - the PC's is
// on the player at -2520 - and no claw billboards or tints; sound 0x56 at the
// start, 0x52 at the hit.
static void dsk_behavior_swipe(void)
{
    const unsigned char state = ENTITY->action_state;
    if (state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        dsk_anim(8);
        ENTITY->blend_counter = 3;
        dsk_snd(0x56);
    } else if (state != 1) {
        if (state != 2) return;
        dsk_set(0, 0, 0);
        C_REPAUSE = 0x3c;
        return;
    }

    chimera_seed_from_dead_move();
    g_playerPosScratch.x = 100;
    player_distance_z = FUN_0048ae00((MATRIX*)dsk_node(7), &g_playerPosScratch, 800, CH_PLAYER_T_INT);
    const int other = FUN_0048ae00((MATRIX*)dsk_node(0xb), &g_playerPosScratch, 800, CH_PLAYER_T_INT);

    if (check_line_of_sight(CH_PLAYER_T) == 0 && dsk_player_free() &&
        (player_distance_z != 0 || other != 0) &&
        (unsigned char)(ENTITY->animation_frame_id - 7) < 6) {
        dsk_scratch(0, 0x9d8, 0);
        Effect_CreateBillboard(0, 0, 0x200, dsk_node(0), &g_playerPosScratch, 0);
        dsk_hurt_player(0x14);
        dsk_hit_side();
        // 0x20abd88(0), the player's voice 0: not ported
        Play3DSnd(3, g_playerEntityPointer.isBeingAttackedFlag, 0, (int)CH_PLAYER_T);
        dsk_snd(0x52);
        chimera_seed_from_dead_move();
    }

    if (dsk_step(0, 0x400) != 0) ENTITY->action_state = 2;
}

// 0x2039dcc: the chimera put on the player's place, then 900 back along its
// own facing (the vector (-900, 0, 0) through MTX_RotY of -angle; x plus,
// y and z minus - as RebirthZombie1.inc dsz_place_from_player works it out).
static void dsk_place_on_player(void)
{
    const int px = CH_PLAYER_T_INT[0], py = CH_PLAYER_T_INT[1], pz = CH_PLAYER_T_INT[2];
    const long long d = (long long)(-900) << 12;
    const int vx = (int)((d * RebirthEnemy_Cos(ENTITY->angle)) >> 12);
    const int vz = (int)((d * RebirthEnemy_Sin(ENTITY->angle)) >> 12);
    ENTITY->scaMatrixData.localMatrix.t[0] = (int)((float)px + (float)vx / 4096.0f);
    ENTITY->scaMatrixData.localMatrix.t[1] = py;
    ENTITY->scaMatrixData.localMatrix.t[2] = (int)((float)pz - (float)vz / 4096.0f);
}

// 0x203bfb0 - behaviour 4, the grab (move 5). DS: the chimera is placed 900
// behind the player (0x2039dcc) and the move's own root motion carries it
// (the PC: the animation's vertex motion); the bite at frame 0x22 is always
// 10, one billboard on the player at (800, -1820, 0) and one at node 7, no
// tint; the hold wears off by 0x20554f8(0) each update - at least 1 with no
// input, where the PC's only falls while a button is down.
static void dsk_behavior_grabhold(void)
{
    const unsigned char state = ENTITY->action_state;
    if (state == 0) {
        ENTITY->animation_frame_id = 10;
        ENTITY->timing_control = 0;
        ENTITY->action_state = 1;
        ENTITY->blend_counter = 0;
        ENTITY->angle = g_playerEntityPointer.directionAngle;
        C_Y = 0;
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 2);
        C_GRAB_MASH = 0x5a;
        dsk_anim(5);
        ENTITY->unk_c6 = (unsigned short)CH_PLAYER_T_INT[0];
        ENTITY->unk_c8 = (unsigned short)CH_PLAYER_T_INT[2];
        g_playerEntityPointer.unk_c6 = (unsigned short)CH_PLAYER_T_INT[0];
        g_playerEntityPointer.unk_c8 = (unsigned short)CH_PLAYER_T_INT[2];
        ENTITY->hit_state = 1;
        g_playerEntityPointer.isBeingAttackedFlag = 1;
        g_playerEntityPointer.animationId = 6;          // the word 0x906
        g_playerEntityPointer.animFrameId = 9;
        g_playerEntityPointer.action_behavior = 0;
        g_playerEntityPointer.action_state = 0;
        g_rebirthChimeraGrab = true;                    // the DS's handler for it (RebirthChimera_PlayerHeld)
        dsk_place_on_player();
    } else if (state != 1) {
        if (state != 2) return;
        ENTITY->hit_state = 0;
        ENTITY->behavior_flags = 1;
        dsk_set(1, 7, 0);
        if (C_HARD_MODE == 0) return;
        ENTITY->action_behavior = 5;
        ENTITY->action_state = 0;
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0xfd);
        C_REPAUSE = 0x5a;
        return;
    }

    if (dsk_root(0, 0x400, 7) != 0) ENTITY->action_state = 2;
    ENTITY->death_timer = (unsigned char)(ENTITY->death_timer + 1);

    if (ENTITY->animation_frame_id == 0x22) {
        dsk_scratch(800, -1820, 0);
        Effect_CreateBillboard(0, 0, 0x200, &g_playerEntityPointer.scaMatrixData.localMatrix,
                               &g_playerPosScratch, 0);
        dsk_snd(0x53);
        chimera_seed_from_dead_move();
        Effect_CreateBillboard(0, 0, 0, dsk_node(7), &g_playerPosScratch, 0);
        dsk_hurt_player(10);
        // 0x20abd88(0), the player's voice 0: the PC's cry at the bite
        Play3DSnd(3, 1, 0, (int)CH_PLAYER_T);
        // (the DS: with the player's health below 0 here, 0x2143cc0 + 0xf43 = 1 - not ported)
    }

    C_GRAB_MASH = (short)(C_GRAB_MASH - dsk_struggle());
    g_playerEntityPointer.attackDirection = (unsigned short)C_GRAB_MASH;
    if (C_GRAB_MASH < 0) {
        C_GRAB_MASH = 0;
        g_playerEntityPointer.attackDirection = 0;
    }
}

// 0x203bda0 - behaviour 5, the floor kinds changing over (crouch move 4, the
// kind swapped, landing move 7 with dust). DS: the crouch runs backwards for
// kind 1 and its step's blend argument is 0x14; the dust is at (200, -1620,
// 0); +0xa1 is cleared so move 7 always starts again.
static void dsk_behavior_toggle(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        if (ENTITY->behavior_flags != 0) {
            ENTITY->action_state = 3;
            return;
        }
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        dsk_anim(4);
        dsk_snd(0x4f);
        // falls into 1
    case 1:
        if (dsk_step((ENTITY->behavior_flags & 0x7f) << 1, 0x14) != 0) {
            ENTITY->action_state = 2;
        }
        return;
    case 2:
        dsk_snd(0x4f);
        ENTITY->behavior_flags = (unsigned char)((ENTITY->behavior_flags + 1) % 2);
        ENTITY->action_state = 3;
        // falls into 3
    case 3:
        ENTITY->action_state = 4;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 0xff;
        dsk_anim(7);
        dsk_scratch(200, -1620, 0);
        Effect_CreateBillboard(0, 0x1f, 0, dsk_node(0), &g_playerPosScratch, 0);
        C_FAR_LATCH = 0;
        // falls into 4
    case 4:
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + dsk_step(0, 0x400));
        return;
    case 5:
        ENTITY->action_state = 0;
        if (C_REPAUSE == 0) dsk_control();
        return;
    }
}

// The dive's speeds (0x212cb06, 33 shorts): 150 for counts 18-27.
static const short s_dskDiveSpeed[33] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    150, 150, 150, 150, 150, 150, 150, 150, 150, 150,
    0, 0, 0, 0, 0
};
static short dsk_dive_speed(int i) { return (i >= 0 && i < 33) ? s_dskDiveSpeed[i] : 0; }

// 0x203ba74 - behaviour 6, the drop from the ceiling. DS: no height table -
// move 0x10 is run BACKWARDS (mode 3) with its own root motion, the first
// step on all three axes from height 0, then on y; the count at +0x190 reads
// the speed table backwards; the catch is tried at frame 0x11 (the PC: 0x19)
// with the DS's view test; landing sound at counts 18 and 19; the drop ends
// at frame 0x14.
static void dsk_behavior_drop(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0;
        dsk_anim(0x10);
        C_TICKS = 0;
        ENTITY->hit_state = 1;
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 2);
        ENTITY->death_timer = 0;
        DSK_ARC = 0;
        ENTITY->action_state = 2;
        return;
    case 1:
        ENTITY->action_state = 2;
        return;
    case 2:
        ENTITY->action_state = 3;
        ENTITY->blend_counter = 0;
        ENTITY->behavior_flags = 1;
        ENTITY->timing_control = 1;
        dsk_snd(0x56);
        C_Y = 0;
        dsk_root(3, 0x400, 7);
        DSK_ARC = (short)(DSK_ARC + 1);
        // falls into 3
    case 3:
        ENTITY->angle = (short)(ENTITY->angle + (short)turn_toward_target(CH_PLAYER_T, 0x20));
        dsk_root(3, 0x400, 2);
        DSK_ARC = (short)(DSK_ARC + 1);
        if ((unsigned short)(DSK_ARC - 0x12) < 2) dsk_snd_land();
        if (ENTITY->animation_frame_id == 0x14) {
            C_Y = 0;
            ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1);
        }
        if (ENTITY->animation_frame_id == 0x11 && dsk_view(0x400, 2000) &&
            is_facing_toward_entity(&g_playerEntityPointer) != 0) {
            ENTITY->action_behavior = 4;
            ENTITY->action_state = 0;
            ENTITY->angle = (short)getAngleTowardsTarget(CH_PLAYER_T_INT[0], CH_PLAYER_T_INT[2]);
            g_playerEntityPointer.isBeingAttackedFlag = 1;
            ENTITY->hit_state = 1;
            return;
        }
        C_SPEED_W = (unsigned short)dsk_dive_speed(0x20 - DSK_ARC);
        RebirthEnemy_AddSpeed(0x800);
        return;
    case 4:
        ENTITY->hit_state = 0;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        dsk_anim(3);
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0xfd);
        C_Y = 0;
        dsk_set(0, 0, 0);
        DSK_ARC = 0;
        return;
    }
}

// 0x203b8a4 - behaviour 7, the leap back to the ceiling. DS: move 0x10 with
// its root motion on y; once it has ended the height goes up 50 an update to
// -6120, then move 1 and kind 2. The count at +0x190 is never moved here, so
// the speed read from the table stays its first entry, 0.
static void dsk_behavior_swoop(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0;
        dsk_anim(0x10);
        C_TICKS = 0;
        ENTITY->hit_state = 1;
        DSK_ARC = 0;
        dsk_snd(0x50);
        // falls into 1
    case 1:
        C_SPEED_W = (unsigned short)dsk_dive_speed(DSK_ARC);
        RebirthEnemy_AddSpeed(0);
        if (dsk_root(0, 0x400, 2) != 0) {
            C_Y = C_Y - 0x32;
            if (C_Y <= -6120) {
                ENTITY->action_state = 2;
                C_Y = -6120;
                dsk_anim(1);
            }
        }
        return;
    case 2:
        ENTITY->action_state = 3;
        ENTITY->blend_counter = 0;
        ENTITY->behavior_flags = 2;
        dsk_step(0, 0x400);
        // falls into 3
    case 3:
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1);
        return;
    case 4:
        ENTITY->hit_state = 0;
        C_REPAUSE = 0x5a;
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0xfd);
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        DSK_ARC = 0;
        dsk_set(0, 0, 0);
        return;
    }
}

// 0x203b6bc - behaviour 8, the spit (move 0xe). DS: the hit is tried on frame
// 8 only (the PC: 10-12) with the DS's view test, is always 15, and shows one
// billboard at the CHIMERA's own place (0, -2520, 0); no head billboard, no
// tint; sound 0x52 at the start, 0x53 at the hit.
static void dsk_behavior_spit(void)
{
    const unsigned char state = ENTITY->action_state;
    if (state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        dsk_anim(0xe);
        ENTITY->blend_counter = 3;
        dsk_snd(0x52);
    } else if (state != 1) {
        if (state != 2) return;
        if (C_HARD_MODE != 0) C_REPAUSE = 0x28;
        ENTITY->behavior_flags = 0;
        dsk_control();
        return;
    }

    if (dsk_view(0x200, 2000) && ENTITY->animation_frame_id == 8) {
        dsk_scratch(0, -2520, 0);
        Effect_CreateBillboard(0, 0, 0x200, dsk_node(0), &g_playerPosScratch, 0);
        dsk_hurt_player(0xf);
        dsk_hit_side();
        // 0x20abd88(0), the player's voice 0: not ported
        Play3DSnd(3, 1, 0, (int)CH_PLAYER_T);
        dsk_snd(0x53);
        chimera_seed_from_dead_move();
    }

    if (dsk_step(0, 0x400) != 0) ENTITY->action_state = 2;
}

// 0x203b57c - behaviour 9, the ceiling kind backing off. DS: the move (3, or
// 2 with the far latch) is set through 0x20559cc, the add-speed is its own,
// the steps sound at set frames.
static void dsk_behavior_flee(void)
{
    if (C_FAR_LATCH == 0) {
        dsk_anim(3);
        C_SPEED_W = 100;
    } else {
        dsk_anim(2);
        C_SPEED_W = 200;
    }
    ENTITY->angle = (short)(ENTITY->angle + 0x800);
    const int turn = turn_toward_target(CH_PLAYER_T, 0x10);
    ENTITY->angle = (short)(ENTITY->angle + (short)turn * (int)(C_PATH_LATCH & 1));
    ENTITY->angle = (short)(ENTITY->angle - 0x800);

    dsk_walk_timeout();
    RebirthEnemy_AddSpeed(0x800);
    dsk_step_sounds(false);
}

// 0x203b398 - behaviour 10, the timed turn away. DS: the move loops, the
// steps sound.
static void dsk_behavior_turn_back(void)
{
    const unsigned char state = ENTITY->action_state;
    if (state == 0) {
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->action_state = 1;
        C_TICKS = 0x50;
    } else if (state != 1) {
        if (state != 2) return;
        dsk_set(0, 0, 0);
        ENTITY->player_pos_x = (short)CH_PLAYER_T_INT[0];
        ENTITY->player_pos_z = (short)CH_PLAYER_T_INT[2];
        return;
    }

    ENTITY->angle = (short)(ENTITY->angle + 0x800);
    const int turn = turn_toward_target(CH_PLAYER_T, C_TURN_STEP);
    const short prev = C_TICKS;
    C_TICKS = (short)(C_TICKS - 1);
    if (prev == 0 || turn == 0) ENTITY->action_state = 2;
    dsk_step(1, 0x400);
    dsk_step_sounds(false);
    ENTITY->angle = (short)(ENTITY->angle + (short)turn);
    ENTITY->angle = (short)(ENTITY->angle - 0x800);
}

// 0x203b294 - behaviour 11, the quick change of kind (move 4). DS: the first
// update steps too; kind 1 runs the move backwards.
static void dsk_behavior_toggle_short(void)
{
    const unsigned char state = ENTITY->action_state;
    if (state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        dsk_anim(4);
        ENTITY->blend_counter = 3;
        dsk_snd(0x4f);
    } else if (state != 1) {
        if (state != 2) return;
        dsk_snd(0x4f);
        ENTITY->behavior_flags = (unsigned char)((ENTITY->behavior_flags + 1) % 2);
        dsk_control();
        return;
    }
    if (dsk_step((ENTITY->behavior_flags & 0x7f) << 1, 0x400) != 0) {
        ENTITY->action_state = 2;
    }
}

// 0x203afa4 - behaviour 12, the leaping claw (move 10). DS: the move's root
// motion on y, the DS add-speed; the landing sounds at frames 0x11 and 0x15;
// the catch at frame 10 uses the DS's view test; kind 5 (a room's own leap,
// set up at 0x149e, 0x216d) does not turn, sounds 0x55 at frame 1 and 0x4f at
// the landing, and ends as kind 1 with the hard latch; the hard kind's touch
// at frame 10 is always 5 and needs the player free.
static void dsk_behavior_claw(void)
{
    const unsigned char state = ENTITY->action_state;
    if (state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        dsk_anim(10);
        ENTITY->blend_counter = 3;
        dsk_snd(0x50);
    } else if (state != 1) {
        if (state != 2) return;
        if (ENTITY->behavior_flags == 5) C_HARD_MODE = 1;
        ENTITY->behavior_flags = 1;
        dsk_control();
        return;
    }

    if (ENTITY->behavior_flags != 5) {
        ENTITY->angle = (short)(ENTITY->angle +
                                (short)turn_toward_target(CH_PLAYER_T, 0x20) * (int)(C_PATH_LATCH & 1));
    }
    if (dsk_root(0, 0x400, 2) != 0) ENTITY->action_state = 2;
    if (ENTITY->animation_frame_id == 0x11 || ENTITY->animation_frame_id == 0x15) {
        if (ENTITY->behavior_flags == 5) dsk_snd(0x4f);
        else dsk_snd_land();
    }
    if (ENTITY->behavior_flags == 5 && ENTITY->animation_frame_id == 1) dsk_snd(0x55);
    RebirthEnemy_AddSpeed(0);

    if (ENTITY->animation_frame_id == 10 && dsk_view(0x200, 2000) &&
        is_facing_toward_entity(&g_playerEntityPointer) != 0) {
        ENTITY->collisionFlags = (unsigned char)(ENTITY->collisionFlags & 8);
        if (ENTITY->collisionFlags == 0) {
            ENTITY->action_behavior = 4;
            ENTITY->action_state = 0;
            ENTITY->angle = (short)getAngleTowardsTarget(CH_PLAYER_T_INT[0], CH_PLAYER_T_INT[2]);
            g_playerEntityPointer.isBeingAttackedFlag = 1;
            ENTITY->hit_state = 1;
            return;
        }
    }

    if (C_HARD_MODE != 0 && C_TOUCH_LATCH != 0 && ENTITY->animation_frame_id == 10 && dsk_player_free()) {
        dsk_hurt_player(5);
        dsk_hit_side();
        // 0x20abd88(0), the player's voice 0: the PC's cry here
        Play3DSnd(3, 0, 0, (int)CH_PLAYER_T);
    }
}

// 0x203af04 - behaviour 13, down while the player is thrown. DS: the move by
// kind is 0 / 6 / 6 (table 0x211c9d8; the PC: 6 / 6 / 0), and the step's mode
// is the player's attacked flag doubled, as a byte.
static void dsk_hit_fall(void)
{
    static const unsigned char move[3] = { 0, 6, 6 };
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        dsk_anim(move[ENTITY->behavior_flags < 3 ? ENTITY->behavior_flags : 0]);
        dsk_snd(0x57);
    } else if (ENTITY->action_state != 1) {
        return;
    }
    dsk_step((g_playerEntityPointer.isBeingAttackedFlag << 1) & 0xff, 0x400);
}

static void (*const s_dskBehavior[14])(void) = {                    // 0x211ca24
    dsk_behavior_idle, dsk_behavior_walk, dsk_behavior_turn, dsk_behavior_swipe,
    dsk_behavior_grabhold, dsk_behavior_toggle, dsk_behavior_drop, dsk_behavior_swoop,
    dsk_behavior_spit, dsk_behavior_flee, dsk_behavior_turn_back, dsk_behavior_toggle_short,
    dsk_behavior_claw, dsk_hit_fall,
};

// ---- the brains (table 0x211c9e4, by kind) ----------------------------------

// The player has been thrown (attacked flag bit 7): go down with them.
static void dsk_brain_thrown(void)
{
    if ((g_playerEntityPointer.isBeingAttackedFlag & 0x80) != 0) dsk_set(1, 0xd, 0);
}

// 0x203d238 - kind 0. As the PC's but for the DS's view test.
static void dsk_brain_a(void)
{
    const unsigned char prev = ENTITY->action_behavior;
    const unsigned char savedState = ENTITY->action_state;

    if ((C_PATH_LATCH & 1) != 0) {
        ENTITY->ignore_player_flag = 0;
        ENTITY->action_behavior = 1;
        if (prev != 1) {
            dsk_anim(9);
            C_SPEED_W = 0xb4;
            ENTITY->action_state = 0;
        }
    }

    if (!dsk_view(0x200, 0x5dc)) {
        if (((C_PATH_LATCH & 1) == 0 && g_playerDisplacement < 6000) || 0x14 < C_WALL_FRAMES) {
            dsk_set(1, 0xb, 0);
            C_WALL_FRAMES = 0;
        }
        if (g_playerEntityPointer.action_behavior == 0x14 && 2000 < g_playerDisplacement &&
            is_facing_toward_entity(&g_playerEntityPointer) == 0 &&
            g_playerEntityPointer.action_state == 0) {
            dsk_set(1, (rand() & 1) * 4 + 7, 0);
            if (C_HARD_MODE != 0) dsk_set(1, 0xb, 0);
        }
        dsk_brain_thrown();
        return;
    }

    dsk_set(1, 7, 0);
    if (C_HARD_MODE == 0) {
        if (is_facing_toward_entity(&g_playerEntityPointer) != 0) dsk_set(1, 0xc, 0);
        return;
    }
    dsk_set(1, 0xc, 0);
    if (C_REPAUSE != 0) {
        ENTITY->action_behavior = 5;
        ENTITY->action_state = savedState;
        if (prev != 5) ENTITY->action_state = 0;
    }
}

// 0x203ce1c - kind 1. DS: with the player in view and facing, the claw is
// chosen and the routine ends at once (the far latch is left as it is).
static void dsk_brain_b(void)
{
    const unsigned char prev = ENTITY->action_behavior;
    const unsigned char savedState = ENTITY->action_state;

    if ((C_PATH_LATCH & 1) != 0) {
        ENTITY->ignore_player_flag = 0;
        ENTITY->action_behavior = 1;
        if (prev != 1) {
            ENTITY->action_state = 0;
            if (5000 < g_playerDisplacement) C_FAR_LATCH = 1;
            dsk_anim(3);
            C_SPEED_W = 100;
            if (C_FAR_LATCH != 0) {
                dsk_anim(2);
                C_SPEED_W = 200;
            }
        }
    }

    if (dsk_view(0x200, 0x5dc) && (rand() & 1) != 0) {
        dsk_set(1, 8, 0);
        if (is_facing_toward_entity(&g_playerEntityPointer) != 0) {
            dsk_set(1, 0xc, 0);
            return;
        }
        if (C_HARD_MODE != 0) {
            if (C_REPAUSE == 0) {
                if (C_TOUCH_LATCH != 0) dsk_set(1, 8, 0);
            } else {
                ENTITY->action_behavior = 5;
                ENTITY->action_state = savedState;
                if (prev != 5) ENTITY->action_state = 0;
            }
        }
        C_FAR_LATCH = 0;
        return;
    }

    if (((C_PATH_LATCH & 1) == 0 && g_playerDisplacement < 8000) || 0x14 < C_WALL_FRAMES) {
        dsk_set(1, 2, 0);
        dsk_anim(3);
        C_TURN_STEP = 0x20;
        if (g_playerDisplacement < 4000 || C_FAR_LATCH != 0) {
            dsk_anim(2);
            C_TURN_STEP = 0x40;
        }
        C_WALL_FRAMES = 0;
        C_FAR_LATCH = 0;
    }

    if ((C_PATH_LATCH & 1) != 0 &&
        is_facing_toward_entity(&g_playerEntityPointer) == 0 &&
        6000 < g_playerDisplacement &&
        turn_toward_target(CH_PLAYER_T, 0x40) == 0 &&
        g_playerEntityPointer.action_behavior == 0x13) {
        dsk_set(1, 0xb, 0);
        C_FAR_LATCH = 0;
    }

    dsk_brain_thrown();
}

// 0x203cb68 - kind 2, on the ceiling, worked out with the facing turned
// about. DS: the swipe / drop needs the player free to be caught.
static void dsk_brain_c(void)
{
    const unsigned char prev = ENTITY->action_behavior;

    ENTITY->angle = (short)(ENTITY->angle + 0x800);

    if ((C_PATH_LATCH & 1) == 0) {
        ENTITY->ignore_player_flag = 0;
        ENTITY->action_behavior = 9;
        if (prev != 9) {
            ENTITY->action_state = 0;
            if (3000 < g_playerDisplacement) C_FAR_LATCH = 1;
        }
    }

    if ((C_PATH_LATCH & 1) != 0 || 0x1e < C_WALL_FRAMES) {
        dsk_set(1, 10, 0);
        dsk_anim(3);
        C_TURN_STEP = 0x20;
        if (g_playerDisplacement < 4000 || C_FAR_LATCH != 0) {
            dsk_anim(2);
            C_TURN_STEP = 0x40;
        }
        C_WALL_FRAMES = 0;
        C_FAR_LATCH = 0;
    }

    if (C_REPAUSE == 0 && g_playerDisplacement < 2000 && dsk_player_free()) {
        dsk_set(1, 3, 0);
        if (is_facing_toward_entity(&g_playerEntityPointer) != 0) dsk_set(1, 6, 0);
        C_FAR_LATCH = 0;
    }

    if (15000 < g_playerDisplacement && turn_toward_target(CH_PLAYER_T, 0x200) == 0) {
        dsk_set(1, 6, 0);
        C_FAR_LATCH = 0;
    }

    dsk_brain_thrown();

    ENTITY->angle = (short)(ENTITY->angle - 0x800);
}

// 0x203d4fc: |dx| + |dz| to the player, then the kind's brain. The table's
// slots 3 and 4 are the floor idle and 5 the ceiling idle (kind 5 is in its
// leap until it becomes kind 1).
static void dsk_variant_ai(void)
{
    const int dz = CH_PLAYER_T_INT[2] - C_POS_T[2];
    const int dx = CH_PLAYER_T_INT[0] - C_POS_T[0];
    g_playerDisplacement = (unsigned int)((dz < 0 ? -dz : dz) + (dx < 0 ? -dx : dx));
    switch (ENTITY->behavior_flags) {
    case 0: dsk_brain_a(); break;
    case 1: dsk_brain_b(); break;
    case 2: dsk_brain_c(); break;
    case 3: case 4: dsk_idle_floor(); break;
    case 5: dsk_idle_ceiling(); break;
    }
}

// 0x203d56c: the path finder's answer kept, then the behaviour.
static void dsk_behavior_dispatch(void)
{
    const unsigned char path = (unsigned char)entity_pathfind_update();
    g_animFrameIdSave = path;
    if ((path >> 1) == 0) {
        C_PATH_LATCH = (unsigned short)(C_PATH_LATCH & 0xfffe);
        C_PATH_LATCH = (unsigned short)(C_PATH_LATCH | (path & 1));
    }
    if (ENTITY->action_behavior < 14) s_dskBehavior[ENTITY->action_behavior]();
}

// 0x203db48 - state 1. As the PC's.
static void dsk_state_run(void)
{
    if ((ENTITY->behavior_flags & 0x80) != 0) return;

    if (ENTITY->ignore_player_flag == 0) {
        dsk_variant_ai();
        dsk_behavior_dispatch();
    } else if (ENTITY->ignore_player_flag == 1) {
        dsk_behavior_dispatch();
    }

    ENTITY->status_flags = (unsigned char)((ENTITY->status_flags & 0x1f) | 0x40);
    entity_check_visual_range(4000);
    if (ENTITY->behavior_flags != 0 && ENTITY->action_behavior == 0) {
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1f);
        entity_check_visual_range(4000);
    }
    if ((ENTITY->behavior_flags & 2) != 0) {
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1f);
        entity_check_alert_range(5000);
    }

    if (C_REPAUSE != 0) C_REPAUSE = (short)(C_REPAUSE - 1);

    if (C_WALL_HIT == 0) C_WALL_FRAMES = 0;
    else C_WALL_FRAMES = (short)(C_WALL_FRAMES + 1);
    // (Master of Knifing: health below 0 with no hit -> state 3; not here)
}

// ---- state 2, hit (table 0x211c9dc by +0x91) ---------------------------------

// 0x203a974 - hit behaviour 0: knocked off the ceiling (move 0xb or 0x11 with
// its root motion on y), lying a moment, then up (move 0x14). DS: no height
// table; lying is 5 updates (the PC: by health); on the way up, at frame
// 0x19, the hit state and the move number are cleared; then a coin for the
// leap back up.
static void dsk_hit_knockdown(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0;
        C_TICKS = 0;
        ENTITY->behavior_flags = 1;
        C_Y = 0;
        // falls into 1
    case 1:
        dsk_root(0, 0x400, 2);
        ENTITY->action_state = 2;
        return;
    case 2:
        ENTITY->action_state = 3;
        ENTITY->blend_counter = 0;
        C_TICKS = 5;
        dsk_scratch(0, 0, 0);
        dsk_spark();
        if (C_HEALTH < 0x1e && (ENTITY->hit_state & 1) == 0) dsk_acid_burst();
        // falls into 3
    case 3:
        if (0 < C_Y) {
            C_Y = 0;
            if (1 < ENTITY->hit_state) ENTITY->hit_state = 1;
        }
        if (dsk_root(0, 0x1000, 2) != 0) {
            C_Y = 0;
            ENTITY->action_state = 4;
        }
        if (ENTITY->animation_frame_id == 0x15 || ENTITY->animation_frame_id == 0x2d) dsk_snd_land();
        return;
    case 4: {
        const short prev = C_TICKS;
        C_TICKS = (short)(C_TICKS - 1);
        if (prev == 0) ENTITY->action_state = 5;
        return;
    }
    case 5:
        ENTITY->action_state = 6;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        C_TICKS = 0;
        dsk_anim(0x14);
        // falls into 6
    case 6:
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + dsk_step(0, 0x400));
        if (ENTITY->animation_frame_id == 0x19) {
            ENTITY->hit_state = 0;
            ENTITY->animationId = 0xff;
            ENTITY->status_flags = (unsigned char)((ENTITY->status_flags & 0x1f) | 0x40);
            entity_check_visual_range(4000);
        }
        return;
    case 7:
        ENTITY->hit_state = 0;
        ENTITY->behavior_flags = 1;
        dsk_control();
        if ((rand() & 2) != 0) dsk_set(1, 7, 0);
        return;
    }
}

// 0x203ace4 - hit behaviour 1: the stagger (move 0xc / 0xd, or 0xf / 0x12 for
// the heavier hits) with its root motion on x and z, then move 0 blended in
// for 8 frames. DS: no add-speed; the acid needs health under 30 always; the
// follow-up is not taken by a ceiling kind and is on bit 1 of the random.
static void dsk_hit_stagger(void)
{
    const unsigned char state = ENTITY->action_state;
    if (state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        C_SPEED_W = 0xa0;
        dsk_snd(0x54);
        dsk_scratch(0, 0, 0);
        dsk_spark();
        if (C_HEALTH < 0x1e && (ENTITY->hit_state & 1) == 0) dsk_acid_burst();
    } else if (state != 1) {
        if (state != 2) return;
        dsk_step(0, 0x200);
        if (ENTITY->animation_frame_id != 8) return;
        ENTITY->hit_state = 0;
        dsk_control();
        if ((rand() & 2) == 0) return;
        if (ENTITY->behavior_flags == 2) return;
        dsk_set(1, 7, 0);
        if (C_HARD_MODE == 0) return;
        dsk_set(1, 0xc, 0);
        return;
    }

    if (dsk_root(0, 0x400, 5) != 0) {
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1);
        dsk_anim(0);
        ENTITY->blend_counter = 7;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
    }
    if (ENTITY->animation_frame_id == 10) {
        dsk_scratch(0, 0, 0);
        dsk_spark();
    }
}

// 0x203a730 - hit behaviour 2 (DS only): hit in the leaping claw past its
// fifth frame - thrown back from height -1000 (move 0x18, falling 50 - 15 a
// count), landing (move 0x19 with its root on y, sliding back to a stop) and
// up (move 0x14).
static void dsk_hit_in_leap(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        C_SPEED_W = 100;
        ENTITY->hit_state = 1;
        ENTITY->death_timer = 0;
        C_Y = -1000;
        dsk_snd(0x55);
        dsk_scratch(0, 0, 0);
        dsk_spark();
        if (C_HEALTH < 0x1e && (ENTITY->hit_state & 1) == 0) dsk_acid_burst();
        // falls into 1
    case 1:
        dsk_ballistic(0, 0x32, -15, 0);
        RebirthEnemy_AddSpeed(0x800);
        if (dsk_step(0, 0x400) != 0 && -1 < C_Y) {
            ENTITY->action_state = 2;
            C_Y = 0;
            dsk_anim(0x19);
            ENTITY->blend_counter = 0;
            ENTITY->animation_frame_id = 0;
            ENTITY->timing_control = 0;
        }
        return;
    case 2:
        if (dsk_root(0, 0x1000, 2) != 0) {
            ENTITY->action_state = 3;
            ENTITY->blend_counter = 7;
            ENTITY->animation_frame_id = 0;
            ENTITY->timing_control = 0;
            dsk_anim(0x14);
        }
        C_SPEED_W = (unsigned short)((short)C_SPEED_W - 3);
        if ((short)C_SPEED_W < 0) C_SPEED_W = 0;
        RebirthEnemy_AddSpeed(0x800);
        return;
    case 3:
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + dsk_step(0, 0x200));
        return;
    case 4:
        ENTITY->hit_state = 0;
        dsk_control();
        return;
    }
}

// 0x203d9b4 - the hit's first update: only the choice (the reaction starts on
// the next). In the leaping claw (move 10) past frame 4: behaviour 2, move
// 0x18. A ceiling kind: behaviour 0, move 0xb facing the player, else 0x11.
// The rest: behaviour 1, with the move by the hit's class (hit_state >> 3 of
// 1, 2 or 6: 0x12 facing, else 0xf; any other: 0xd facing, else 0xc).
static void dsk_hit_choose(void)
{
    ENTITY->ignore_player_flag = 1;
    const int cls = ENTITY->hit_state >> 3;
    if (ENTITY->animationId == 10) {
        if (4 < ENTITY->animation_frame_id) {
            ENTITY->action_behavior = 2;
            dsk_anim(0x18);
            return;
        }
        C_Y = 0;
    }
    const bool facing = turn_toward_target(CH_PLAYER_T, 0x400) == 0;
    if ((ENTITY->behavior_flags & 2) == 0) {
        ENTITY->action_behavior = 1;
        if (cls == 1 || cls == 2 || cls == 6) dsk_anim(facing ? 0x12 : 0xf);
        else dsk_anim(facing ? 0xd : 0xc);
    } else {
        ENTITY->action_behavior = 0;
        dsk_anim(facing ? 0xb : 0x11);
    }
}

// 0x203db14 / 0x203d960 - state 2.
static void dsk_hit_dispatch(void)
{
    if (ENTITY->ignore_player_flag == 0) {
        dsk_hit_choose();
        return;
    }
    if (ENTITY->ignore_player_flag != 1) return;
    switch (ENTITY->action_behavior) {
    case 0: dsk_hit_knockdown(); break;
    case 1: dsk_hit_stagger(); break;
    case 2: dsk_hit_in_leap(); break;
    }
}

// ---- state 3, death (0x203d5f4) ---------------------------------------------

// 0x203a558 - the death on the ground (moves 0x13, 0x17): the move with its
// root motion on x and z, then the shadow dissolve. DS: the room's flag is
// set at the start as well as the end; no add-speed; steps of move 0x13 sound
// at frames 0x14 and 0x24; the shadow grows by 0x16.
static void dsk_death_dissolve(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        C_SPEED_W = 0xa0;
        C_TICKS = 0x3c;
        dsk_scratch(0, 0, 0);
        dsk_spark();
        dsk_snd(0x55);
        Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
        dsk_acid_burst();
        // falls into 1
    case 1:
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + dsk_root(0, 0x400, 5));
        if (9 < ENTITY->animation_frame_id) C_SPEED_W = 0x3c;
        if (ENTITY->animationId == 0x13 &&
            (ENTITY->animation_frame_id == 0x14 || ENTITY->animation_frame_id == 0x24)) {
            dsk_snd(0x4f);
        }
        return;
    case 2:
        ENTITY->action_state = 3;
        dsk_corpse_shadow();
        // falls into 3
    case 3: {
        BillboardAdjSize(C_QUAD, 0x16, 0x16);
        const short prev = C_TICKS;
        C_TICKS = (short)(C_TICKS - 1);
        if (prev == 0) {
            ENTITY->action_state = 4;
            Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
        }
        return;
    }
    }
}

// 0x203a30c - the death off the ceiling (moves 0xb, 0x11): down with the
// move's root motion on y, then the dissolve. DS: no height table; the room's
// flag at the start too; landing sounds at frames 0x15 and 0x2d.
static void dsk_death_drop_dissolve(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0;
        C_TICKS = 0x3c;
        dsk_acid_burst();
        ENTITY->behavior_flags = 1;
        C_Y = 0;
        dsk_snd(0x55);
        Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
        // falls into 1
    case 1:
        dsk_root(0, 0x400, 2);
        ENTITY->action_state = 2;
        return;
    case 2:
        ENTITY->action_state = 3;
        ENTITY->blend_counter = 3;
        ENTITY->behavior_flags = 1;
        dsk_scratch(0, 0, 0);
        dsk_spark();
        // falls into 3
    case 3:
        if (0 < C_Y) {
            C_Y = 0;
            if (1 < ENTITY->hit_state) ENTITY->hit_state = 1;
        }
        if (dsk_root(0, 0x400, 2) != 0) {
            C_Y = 0;
            ENTITY->action_state = 4;
            dsk_corpse_shadow();
        }
        if (ENTITY->animation_frame_id == 0x15 || ENTITY->animation_frame_id == 0x2d) dsk_snd_land();
        return;
    case 4: {
        BillboardAdjSize(C_QUAD, 0x18, 0x18);
        const short prev = C_TICKS;
        C_TICKS = (short)(C_TICKS - 1);
        if (prev == 0) {
            ENTITY->action_state = 5;
            Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
        }
        return;
    }
    }
}

// 0x2039d68(node): a type 3 billboard at a node, the offset 0.
static void dsk_stump(int node)
{
    dsk_scratch(0, 0, 0);
    Effect_CreateBillboard(3, 0, 0, dsk_node(node), &g_playerPosScratch, 0);
}

// 0x203d5f4 - state 3. DS: a blast (hit class 7 or 10) takes nodes 0xc and
// 0xe off, with a spray of seven type 4 billboards at node 5; a death in the
// leaping claw is behaviour 2 (move 0x17, thrown: falling 50 - 15 a count)
// from the next update; on the ground, facing the player, the heavier hit
// classes (1, 2, 6) are behaviour 0 and the rest 2, not facing 1; a ceiling
// kind 3 facing, 4 not.
static void dsk_death_dispatch(void)
{
    if (ENTITY->ignore_player_flag == 0) {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_state = 0;
        const int cls = ENTITY->hit_state >> 3;
        if (cls == 7 || cls == 10) {
            DSK_PARTS |= 1;
            DSK_PARTS |= 2;
            dsk_stump(0xc);
            dsk_stump(0xe);
            void* const m = dsk_node(5);
            static const struct { unsigned char group; short yaw; } spray[7] = {
                { 0, 0x800 }, { 1, 0x5e8 }, { 2, 0x9f4 }, { 4, 0xb84 }, { 2, 0xdb8 }, { 2, 0xf48 }, { 2, 0x1074 }
            };
            for (int k = 0; k < 7; k++) {
                Effect_CreateBillboard(4, spray[k].group, spray[k].yaw, m, &g_playerPosScratch, 0);
            }
        }
        if (ENTITY->animationId == 10) {
            ENTITY->action_behavior = 2;
            ENTITY->death_timer = 0;
            return;
        }
        if (turn_toward_target(CH_PLAYER_T, 0x400) == 0) {
            ENTITY->action_behavior = (cls == 1 || cls == 2 || cls == 6) ? 0 : 2;
        } else {
            ENTITY->action_behavior = 1;
        }
        if ((ENTITY->behavior_flags & 2) != 0) {
            ENTITY->action_behavior = (turn_toward_target(CH_PLAYER_T, 0x400) == 0) ? 3 : 4;
        }
    }

    switch (ENTITY->action_behavior) {
    case 0:
    case 1:
        dsk_anim(0x13);
        dsk_death_dissolve();
        break;
    case 2:
        dsk_anim(0x17);
        dsk_death_dissolve();
        dsk_ballistic(0, 0x32, -15, 0);
        break;
    case 3:
        dsk_anim(0xb);
        dsk_death_drop_dissolve();
        break;
    case 4:
        dsk_anim(0x11);
        dsk_death_drop_dissolve();
        break;
    }
}

// ---- set-up and update -------------------------------------------------------

// 0x203ded8 - state 0. DS: the move number starts cleared (0xff) and the
// first move is the kind's number; the ceiling is -6120 (the PC: -6008) and
// only kind 2 hangs there (the PC: every kind over 1); kind 5 is a room's own
// chimera, put at (0x149e, 0, 0x216d) facing 0xa78 and sent straight into the
// leaping claw; the hanging model is turned over by the update, not by the
// body's z turn. The health is the PC's sum.
static void dsk_state_init(void)
{
    *dsk_x() = DskExtra();
    ENTITY->state = 1;
    dsk_set(0, 0, 0);
    *(int*)&ENTITY->scaMatrixData.field_00 = 0;
    ENTITY->pad_c0[1] = 0;
    C_TICKS = 0;
    ENTITY->death_timer = 0;
    ENTITY->hit_state = 0;
    ENTITY->animationId = 0xff;
    C_HARD_MODE = 0;                    // (the DS only ever sets it; a body starts cleared)

    if (ENTITY->behavior_flags == 3) {
        C_HARD_MODE = 1;
        ENTITY->behavior_flags = (unsigned char)(rand() & 1);
    }
    if (ENTITY->behavior_flags < 2) {
        ((SVECTOR*)((char*)ENTITY + 0x72))->x = 0;
        ENTITY->angle_z = 0;
        C_Y = 0;
    }
    if (ENTITY->behavior_flags == 2) {
        ((SVECTOR*)((char*)ENTITY + 0x72))->x = 0;
        C_Y = -6120;
    }
    if (ENTITY->behavior_flags == 5) {
        ENTITY->scaMatrixData.localMatrix.t[0] = 0x149e;
        C_Y = 0;
        ENTITY->scaMatrixData.localMatrix.t[2] = 0x216d;
        ENTITY->angle = 0xa78;
        C_SPEED_W = 0xaa;
        dsk_set(1, 0xc, 0);
    }

    // Ours, where the DS's engine does it its own way (0x20558c0, 0x2091624
    // with 2.2 and 1.6): the joints and the shadow quad as the PC sets them.
    ResetJointTransforms();
    g_svecScratch.x = 0;
    g_svecScratch.y = 0;
    g_svecScratch.z = 0;
    g_animFrameIdSave = 0x808080;
    FUN_004565f0(&g_svecScratch, C_QUAD, 0, 0);

    rand();
    const int r1 = rand();
    const int r2 = rand();
    const int r3 = rand();
    C_HEALTH = (short)((((unsigned)r1 & 7) + ((unsigned)r2 & 7) + 0x28 + ((unsigned)r3 & 7)) * 2);

    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control = 0;
    dsk_anim(ENTITY->behavior_flags);
    dsk_step(0, 0x40);
    ENTITY->Sca_info = (unsigned int)(uintptr_t)chimera_sca_info_a;        // 0x211ca0c: the same record
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1f);
    C_REPAUSE = 0;
    C_FADE_FREEZE = 0;
    C_WALL_FRAMES = 0;
    C_FAR_LATCH = 0;
}

// The update's last step (0x2039d10 for each bit of the parts word): bit 0
// hides node 0xc, bit 1 node 0xe. The DS hides by a tiny scale, which the
// nodes below inherit; ours clears the drawn bit of the part and of the parts
// below it in its limb.
static void dsk_hide_parts(void)
{
    static const unsigned char chainEnd[17] = { 0, 1, 2, 3, 6, 6, 6, 10, 10, 10, 10, 13, 13, 13, 16, 16, 16 };
    static const unsigned char node[2] = { 0xc, 0xe };
    for (int k = 0; k < 2; k++) {
        if ((DSK_PARTS & (1 << k)) == 0) continue;
        const int part = s_dskNodePart[node[k]];
        for (int p = part; p <= chainEnd[part] && p < ENTITY->jointCount; p++) {
            ENTITY->jointsStructs[p].flags &= 0xFE;
        }
    }
}

// 0x203dcc8 - the update. The state call, the hit data and the collisions are
// the PC's. DS: the shadow's size comes from node 4's height, and above -6100
// it is 450 (the PC: 200 less); a hanging kind is turned over here, every
// update (0x2039f80 puts a half turn about z on the model's own matrix);
// blown-off parts are hidden.
// Kept from ours: the shadow is drawn from here (the DS's engine draws its
// own), and the gate is ours (g_message_flags & 4; the DS's 0x205587c).
static void dsk_update(void)
{
    if ((g_message_flags & 4) != 0) {
        switch (ENTITY->state) {                        // 0x211c9fc
        case 0: dsk_state_init(); break;
        case 1: dsk_state_run(); break;
        case 2: dsk_hit_dispatch(); break;
        case 3: dsk_death_dispatch(); break;
        }

        SetEntityScaHitData(ENTITY);
        C_TOUCH_LATCH = (short)ResolveEntityScaCollision((Entity*)&g_playerEntityPointer, ENTITY);
        HandleEnemyPlayerCollisions();
        ENTITY->collisionFlags = (unsigned char)(ENTITY->collisionFlags & 0xf7);
        C_WALL_HIT = (short)check_room_collision(
            (VECTOR*)C_POS_T, *(short*)(uintptr_t)(ENTITY->Sca_info + 10));
    }

    ENTITY->has_enter_switch_zone =
        (unsigned char)is_entity_in_switch_zone((VECTOR*)C_POS_T, g_CurrentRdtDataTypePtr);
    if (ENTITY->has_enter_switch_zone != 0) {
        if (C_FADE_FREEZE == 0) {
            const int y = ((MATRIX*)dsk_node(4))->t[1];
            int size = (y >> 4) + 800;
            if ((unsigned int)(-2200 - y) < 2000u) size = 600;
            if (C_Y < -6100) size = 0x1c2;
            BillboardSetSize(C_QUAD, (short)(size + 0x32), (short)(size + 200));
        }
        entity_add_fade_sprite((VECTOR*)C_POS_T, (short*)C_QUAD, 0, ENTITY->angle);
    }

    ENTITY->angle_z = ((ENTITY->behavior_flags & 2) != 0) ? 0x800 : 0;
    dsk_hide_parts();
}

// ============================================================================
// RebirthChimera_PlayerHeld - 0x203a0b4, the handler the DS chimera's set-up
// puts in the player's state-6 table ([9] of 0x213aee4): the player caught
// and bitten. Called at the top of the PC's routine of that slot
// (player_anim_dispatch_4c10b0, PlayerAnimations.cpp); false: not a DS
// chimera's hold, the PC's runs.
//   0 / 1: the DS move 0x8058 with its root motion on x and z, to its end;
//   2 / 3: the move 0x8053 to frame 0x19 - there, dead, on to the dissolve
//          (7), else held (4);
//   4:     held on frame 0x19 while the count the chimera writes each update
//          (+0xa8, our attackDirection) is worn off by 0x20554f8(0);
//   5:     the move to its end;
//   6:     free again (the control state), or dead (7);
//   7 / 8: the dissolve - the shadow grown by 0x14 for 0x5a updates - then 10.
// Unlike the PC's: one move through (the PC's has three more, 5, 4 backwards),
// no vertex motion, no add-speed.
// ============================================================================
bool RebirthChimera_PlayerHeld(void)
{
    if (!g_rebirthChimeraGrab || !Rebirth_PlayerDS()) return false;
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf             = 0;
        g_playerEntity.action_state       = 1;
        g_playerEntity.attackAnim         = 2;
        g_playerEntity.unk_8c             = 3;
        g_playerEntity.move_speed_current = 200;
        Rebirth_Play(0x8058);
        // (0x20ad960, the quick knife put away: Rebirth_PlayerPrepare does it)
        // falls into 1
    case 1:
        if (Rebirth_StepRoot(0, 0x400, 5) != 0) {
            // 0x20abd88(1), the player's voice 1: the PC handler's cry of this point
            Play3DSnd(3, 2, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
            PlayEntitySnd(2);           // 0x2091aec(2, 0)
            g_playerEntity.action_state = 2;
        }
        return true;
    case 2:
        g_playerEntity.animation_frame_id  = 0;
        g_playerEntity.unk_bf              = 0;
        g_playerEntity.action_state        = 3;
        g_playerEntity.attackAnim          = 3;
        g_playerEntity.unk_8c              = 0;
        g_playerEntity.isBeingAttackedFlag = 2;
        Rebirth_Play(0x8053);
        // falls into 3
    case 3:
        Rebirth_Step(0, 0x1000);
        if (1 < g_playerEntity.isBeingAttackedFlag && 3 < g_playerEntity.animation_frame_id) {
            g_playerEntity.isBeingAttackedFlag = 1;
        }
        if (g_playerEntity.health < 0) {
            if (g_playerEntity.animation_frame_id == 0x19) g_playerEntity.action_state = 7;
            // (frame 8: 0x20abd88(3), the player's voice 3 - not ported)
        } else if (g_playerEntity.animation_frame_id == 0x19) {
            g_playerEntity.action_state = 4;
        }
        return true;
    case 4:
        Rebirth_Step(0, 0x1000);
        g_playerEntity.attackDirection = (unsigned short)((short)g_playerEntity.attackDirection - dsk_struggle());
        Rebirth_SetFrame(0x19);
        if ((short)g_playerEntity.attackDirection < 0) g_playerEntity.action_state = 5;
        return true;
    case 5:
        g_playerEntity.action_state = (unsigned char)(g_playerEntity.action_state + Rebirth_Step(0, 0x1000));
        return true;
    case 6:
        if (g_playerEntity.health < 0) {
            g_playerEntity.action_state = 7;
        } else {
            g_playerEntity.animationId         = 1;
            g_playerEntity.animFrameId         = 0;
            g_playerEntity.action_behavior     = 0;
            g_playerEntity.action_state        = 0;
            g_playerEntity.isBeingAttackedFlag = 0;
            g_rebirthChimeraGrab = false;
        }
        return true;
    case 7:
        Play3DSnd(3, 3, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);     // 0x20b8210(3, 3, place, 0)
        g_playerEntity.action_state    = 8;
        g_playerEntity.attackDirection = 0x5a;
        BillboardSetColor(&g_playerEntity.pushVelocity, 1, 2, 0x00ffff50);        // 0x20555b4
        g_playerEntity.scaMatrixData.localMatrix.t[1] = 0;
        BillboardSetSize(&g_playerEntity.pushVelocity, 0, 0);
        // falls into 8
    case 8: {
        BillboardAdjSize(&g_playerEntity.pushVelocity, 0x14, 0x14);
        const short prev = (short)g_playerEntity.attackDirection;
        g_playerEntity.attackDirection = (unsigned short)(prev - 1);
        if (prev == 0) g_playerEntity.action_state = 10;
        return true;
    }
    default:
        return true;
    }
}
