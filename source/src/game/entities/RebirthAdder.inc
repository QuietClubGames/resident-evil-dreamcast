// ============================================================================
// RebirthAdder.inc - REBIRTH MODE: Deadly Silence's adder (DS 0x203e2a4-
// 0x203fec8, update 0x203fda0). Included at the end of Adder.cpp; entered from
// adder_update while DSA is true (one hook: the DS has its own state,
// behaviour and decide tables, 0x211ca80 / 0x211ca90 / 0x211caac, the PC
// routines are not touched). Research/DS_Rebirth/adder_diff.md lists each DS
// routine against its PC twin.
//
// The DS adder is the PC adder's program with these changes:
//  - its move is the animation number (0x20559cc); six moves where the PC has
//    five - move 5 is the DS's own flinch;
//  - the slither, the coil, the strike, the victory strike and the flinch move
//    by their moves' root motion (0x209109c) where the PC slides the snake by
//    its speed (Add_speedXZ); the drop, the emerge and the writhe keep a
//    speed step - the DS's (0x1ffd504);
//  - the coil (turn away) is only taken for a blocked path on certain frames
//    of the slither (the +0x192 latch, 1-5 / 31-35 / 59-61);
//  - the fall is ticks * (ticks + 1) * 8 a frame (the PC: ticks * ticks * 8);
//  - the strike also asks "is the player free" (0x20ad804), its blood is at the
//    snake (node 0), not on the player, and it hisses again at frame 24;
//  - the flinch is move 5 on root motion, hides nothing and ends at once (the
//    PC: the strike move, the tail hidden, then a 16-47 frame wait);
//  - the death by the bazooka is six blood billboards and the body removed (the
//    PC: gore on all eleven joints, a corpse); the retreat hides no joints,
//    its tilt stops at 1, and it sets itself up again at once;
//  - the shadow's sizes, the pool's growth and the tilt (0x1000) are the DS's;
//  - most moves start with no blend (+0x98 = 0) where the PC blends over 3.
// DS nodes: 0 the model (em0a00), 1-11 obj1-obj11 = parts 0-10 (node n is
// part n - 1, by the list and by use).
// ============================================================================

// DS +0x192 (ours 0x182): the slither's "may coil now" latch, set from its
// frame counter each update; only the decide layer reads it. Nothing in the
// DS code clears it at the set-up.
#define DSA_TURN_OK   (*(short*)((char*)ENTITY + 0x182))

static void dsa_state_init(void);           // 0x203fe98 -> 0x203e430
static void dsa_state_run(void);            // 0x203fc3c
static void dsa_state_damaged(void);        // 0x203fba0
static void dsa_state_death(void);          // 0x203fb5c
static void dsa_decide_ground(void);        // 0x203f8f0
static void dsa_decide_ceiling_near(void);  // 0x203f898
static void dsa_decide_ceiling_ambush(void);// 0x203f748
static void dsa_decide_hidden(void);        // 0x203f6ec
static void dsa_behavior_chase(void);       // 0x203f4c4
static void dsa_behavior_drop(void);        // 0x203f360
static void dsa_behavior_turn_away(void);   // 0x203f1e8
static void dsa_behavior_bite(void);        // 0x203ef3c
static void dsa_behavior_victory(void);     // 0x203ee9c
static void dsa_behavior_idle(void);        // 0x203ee98
static void dsa_behavior_emerge(void);      // 0x203eda4
static void dsa_damaged_flinch(void);       // 0x203ecc4
static void dsa_death_writhe(void);         // 0x203e914
static void dsa_death_retreat(void);        // 0x203e704

// 0x20ad804, as the zombie's dsz_player_free (RebirthZombie3.inc): the player
// not hit, alive, in its control state, no scene or menu flag.
// Not mapped: two bytes at 0x2147cc0 + 0x542 / + 0x543 the DS also wants 0.
static bool dsa_player_free(void)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return false;
    if (g_playerEntity.health < 0) return false;
    if (g_playerEntity.animationId != 1) return false;
    return (g_main_state_flags & 0x01000900) == 0;
}

// 0x20559cc -> 0x20a0490: the animation number is the move; another one
// starts it from frame 0.
static void dsa_move(int move)
{
    if (ENTITY->animationId == (unsigned char)move) return;
    ENTITY->animationId = (unsigned char)move;
    RebirthEnemy_Force(move);
}

// 0x203e2a4(n, 0): the adder's sound n - DS archive 0x7e / 0x7f / 0x80, or
// 0x81 / 0x82 / 0x83 in the rooms of the second sound bank (0x20b6b5c; table
// 0x212cb50), at volume n * 100 = 0 every time. n is the PC's Snd_em number
// (0 the strike, 1 the bite landing, 2 the hiss - matched by where the PC
// plays them), so the PC's sound plays.
static void dsa_snd(int n)
{
    Snd_em((unsigned char)n);
}

// 0x20d95c4: the square reach test at a place - FUN_0048ae00's two compares,
// with no offset from the node (as RebirthDog.inc's dsd_reach).
static int dsa_reach(const int* place, int reach)
{
    const unsigned int dx = (unsigned int)(reach + (g_playerEntity.scaMatrixData.localMatrix.t[0] - place[0])) & 0xffffu;
    if ((unsigned int)(reach << 1) < dx) return 0;
    const unsigned int dz = (unsigned int)(reach + (g_playerEntity.scaMatrixData.localMatrix.t[2] - place[2])) & 0xffffu;
    return dz <= (unsigned int)(reach << 1);
}

// A DS node's world matrix (0x209fbf0): node 0 is the model itself - the
// snake's own matrix, as RebirthChimera.inc's dsk_node(0) - and node n is
// part n - 1.
static void* dsa_node(int node)
{
    const int part = node - 1;
    if (part < 0 || part >= ENTITY->jointCount) return (void*)&ENTITY->scaMatrixData.localMatrix;
    return (void*)&ENTITY->jointsStructs[part].world;
}

// 0x203e314(node, group): blood at a node, aimed back along the player's
// facing (the PC's two calls in adder_death_retreat). The DS keeps the node
// in +0x190 - nothing reads it, not kept. 0x20182bc ors the kind's blood
// colour in: the adder's row (0x211d02a) gives 0, so the group is the PC's.
static void dsa_spray(int node, int group)
{
    Effect_CreateBillboard(0, (unsigned char)group,
                           (short)(g_playerEntity.directionAngle - ENTITY->angle + 0x800),
                           dsa_node(node), &g_playerPosScratch, 0);
}

// The shadow's height: DS node 0's world y (0x209fc68 + 0x1ff8078), the
// model's place - ours the snake's own (the PC reads joint 0, the head).
static int dsa_node0_y(void)
{
    return ((MATRIX*)dsa_node(0))->t[1];
}

// ----------------------------------------------------------------------------
// 0x203e430 (adder_state_init; 0x203fe98, the state table's entry, first sets
// the model up - 0x20558c0(e, 0x4f), 0x2075eac - not ours to do).
// As the PC's, with: no move loaded first (+0xa1 = 0xff), then move 0 by
// 0x20559cc and its pose (0x2075738(0, 0x40)); the tilt 0x1000 (PC 0x3000);
// +0x50 = 0x7fff (ours move_step_x, as RebirthWasp.inc - no reader here).
// The shadow quad is built inline on the DS (+0x80..0x84, then 0x2091514(0,
// 0)) - ours is the PC's builder with the same colour and size. The health
// is the PC's sum (four draws, the first dropped: ((a&7)+(b&7)+5+(c&7))*2).
// Ours keeps the PC's ResetJointTransforms (the DS has none) for the engine.
// ----------------------------------------------------------------------------
static void dsa_state_init(void)
{
    AD_STATE_W = 1;                          // state 1, ignore_player_flag 0
    AD_BEH_W   = 0;
    ENTITY->scaMatrixData.field_00 = 0;
    AD_UNK_C1  = 0;
    ENTITY->action_ticks_counter = 0;
    ENTITY->hit_state    = 0;
    ENTITY->status_flags = 1;
    ENTITY->animationId  = 0xff;
    ResetJointTransforms();                  // ours: the PC's, before the first pose

    g_svecScratch.z = 0;
    g_svecScratch.y = 0;
    g_svecScratch.x = 0;
    g_animFrameIdSave = 0x202020;
    FUN_004565f0(&g_svecScratch, (SVECTOR*)&ENTITY->pushVelocity, 0, 0);

    rand();
    const unsigned short h0 = (unsigned short)rand() & 7;
    const unsigned short h1 = (unsigned short)rand() & 7;
    const unsigned short h2 = (unsigned short)rand() & 7;
    ENTITY->health = (short)((h0 + h1 + 5 + h2) * 2);

    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control     = 0;
    dsa_move(0);
    RebirthEnemy_Step(0, 0x40);

    ENTITY->Sca_info = (unsigned int)(uintptr_t)adder_sca_info_table[0];   // 0x212cb48 -> 0x211ca68: the PC's record
    AD_TILT = 0x1000;
    ENTITY->move_step_x = 0x7fff;
    AD_STUCK  = 0;
    AD_ACTIVE = 1;

    if (ENTITY->behavior_flags != 0) {
        ENTITY->action_ticks_counter = (unsigned short)(((unsigned short)rand() & 6) * -10 + 0xf0);
        AD_ROT_X = 0;
        AD_SPIN  = 0x800;
        if (AD_Y == 0) AD_Y = -8120;
    }
    if (ENTITY->behavior_flags == 3) {
        AD_SPIN   = 0;
        AD_Y      = 0;
        AD_ACTIVE = 0;
        ENTITY->hit_state = 1;
    }
}

// ----------------------------------------------------------------------------
// 0x203fa38 (adder_decide_action): the PC's - |dx| + |dz| as a short, 4999
// for a player off the floor - then the decide table 0x211caac by the kind.
// ----------------------------------------------------------------------------
static void dsa_decide_action(void)
{
    static void (* const table[4])(void) = {                    // 0x211caac
        dsa_decide_ground, dsa_decide_ceiling_near, dsa_decide_ceiling_ambush, dsa_decide_hidden,
    };
    if (g_playerEntity.scaMatrixData.localMatrix.t[1] == 0) {
        int dz = g_playerEntity.scaMatrixData.localMatrix.t[2] - ENTITY->scaMatrixData.localMatrix.t[2];
        if (dz < 0) dz = -dz;
        int dx = g_playerEntity.scaMatrixData.localMatrix.t[0] - ENTITY->scaMatrixData.localMatrix.t[0];
        if (dx < 0) dx = -dx;
        AD_DIST = (unsigned short)(dx + dz);
    } else {
        AD_DIST = 4999;
    }
    if (ENTITY->behavior_flags < 4) table[ENTITY->behavior_flags]();
}

// ----------------------------------------------------------------------------
// 0x203f8f0 (adder_decide_ground; not in the decompiled listing - read from
// the disassembly). The PC's, except that the blocked-path coil also needs
// the slither's latch (+0x192).
// ----------------------------------------------------------------------------
static void dsa_decide_ground(void)
{
    if (AD_DIST < 10000 && (AD_PATH_W & 1) == 0 && DSA_TURN_OK != 0) {
        ENTITY->ignore_player_flag = 1;
        AD_BEH_W = 2;
    }
    if ((AD_DIST < 2000 && AD_TURN_SLOW == 0) || AD_TOUCH != 0) {
        ENTITY->ignore_player_flag = 1;
        AD_BEH_W = 3;
        AD_TOUCH = 0;
        return;
    }
    if (AD_STUCK > 0x3c) {
        ENTITY->ignore_player_flag = 1;
        AD_BEH_W = 2;
        AD_STUCK = 0;
    }
    if (g_playerEntity.health < 0) {
        ENTITY->ignore_player_flag = 1;
        AD_BEH_W = 4;
    }
}

// 0x203f898 (adder_decide_ceiling_near; from the disassembly): the PC's.
static void dsa_decide_ceiling_near(void)
{
    AD_BEH_W = 5;
    if (AD_DIST < 3000) {
        ENTITY->ignore_player_flag = 1;
        AD_BEH_W = 1;
    }
}

// 0x203f748 (adder_decide_ceiling_ambush): the PC's - the player's door pose
// (behaviour 0x14, state 0) within 5000, or the fuse out; then put within 100
// of the player and dropped.
static void dsa_decide_ceiling_ambush(void)
{
    AD_BEH_W = 5;
    bool drop;
    if (g_playerEntity.action_behavior == 0x14 && g_playerEntity.action_state == 0 && AD_DIST < 5000) {
        drop = true;
    } else {
        const short ticks = (short)ENTITY->action_ticks_counter;
        ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
        drop = (ticks == 0);
    }
    if (drop) {
        ENTITY->scaMatrixData.localMatrix.t[0] = (int)((unsigned int)rand() & 1) * 100 + g_playerEntity.scaMatrixData.localMatrix.t[0];
        ENTITY->scaMatrixData.localMatrix.t[2] = (int)((unsigned int)rand() & 1) * 100 + g_playerEntity.scaMatrixData.localMatrix.t[2];
        ENTITY->ignore_player_flag = 1;
        AD_BEH_W = 1;
    }
}

// 0x203f6ec (adder_decide_hidden; from the disassembly): the PC's.
static void dsa_decide_hidden(void)
{
    AD_BEH_W = 5;
    if (AD_DIST < 0x1194) {
        ENTITY->ignore_player_flag = 1;
        AD_BEH_W = 6;
    }
}

// ----------------------------------------------------------------------------
// 0x203fad4 (adder_behavior_dispatch): the PC's - the path bit kept only when
// no other bit is set (the DS tests the whole word, path >> 1 == 0; the PC
// the low byte), then the behaviour table 0x211ca90.
// ----------------------------------------------------------------------------
static void dsa_behavior_dispatch(void)
{
    static void (* const table[7])(void) = {                    // 0x211ca90
        dsa_behavior_chase, dsa_behavior_drop, dsa_behavior_turn_away, dsa_behavior_bite,
        dsa_behavior_victory, dsa_behavior_idle, dsa_behavior_emerge,
    };
    const int path = entity_pathfind_update();                  // 0x20d9650
    g_animFrameIdSave = (unsigned int)path;
    if ((path >> 1) == 0) {
        AD_PATH_W = (unsigned short)(AD_PATH_W & 0xfffe);
        AD_PATH_W = (unsigned short)(AD_PATH_W | ((unsigned short)g_animFrameIdSave & 1));
    }
    if (ENTITY->action_behavior < 7) table[ENTITY->action_behavior]();
}

// ----------------------------------------------------------------------------
// 0x203fc3c (adder_state_run). As the PC's, with the shadow sized from DS
// node 0's height: (y >> 4) + 500 (300 when below 0) by that + 300 - the PC
// gives (s + 500, s) from the head joint.
// ----------------------------------------------------------------------------
static void dsa_state_run(void)
{
    AD_TURN_SLOW = (int)(short)turn_toward_target(ADDER_PLAYER_T, 0x100);
    g_entity_bkp = (unsigned int)(int)(short)turn_toward_target(ADDER_PLAYER_T, 0x200);

    if (ENTITY->ignore_player_flag == 0) {
        dsa_decide_action();
        dsa_behavior_dispatch();
    } else if (ENTITY->ignore_player_flag == 1) {
        dsa_behavior_dispatch();
    }

    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1f);
    if (AD_Y == 0 && g_playerEntity.scaMatrixData.localMatrix.t[1] == 0) {
        entity_check_visual_range(5000);                        // 0x20017cc(5000)
    }
    if (AD_Y > -4000) {
        g_collPushDepthZHi = (dsa_node0_y() >> 4) + 500;
        if (g_collPushDepthZHi < 0) g_collPushDepthZHi = 300;
        BillboardSetSize(&ENTITY->pushVelocity, (short)g_collPushDepthZHi, (short)(g_collPushDepthZHi + 300));
    }
    if (AD_COLL != 0) AD_STUCK = (unsigned short)(AD_STUCK + 1);
    else AD_STUCK = 0;
}

// 0x203fba0 (adder_state_damaged): the flinch for behaviour 0, then the
// shadow - (y >> 4) + 400 (200 when below 0) by that + 300; the PC's is
// (s + 400, s) from the head joint.
static void dsa_state_damaged(void)
{
    if (ENTITY->action_behavior == 0) dsa_damaged_flinch();
    g_collPushDepthZHi = (dsa_node0_y() >> 4) + 400;
    if (g_collPushDepthZHi < 0) g_collPushDepthZHi = 200;
    BillboardSetSize(&ENTITY->pushVelocity, (short)g_collPushDepthZHi, (short)(g_collPushDepthZHi + 300));
}

// 0x203fb5c (adder_state_death): the PC's.
static void dsa_state_death(void)
{
    if (ENTITY->action_behavior == 0) dsa_death_writhe();
    else if (ENTITY->action_behavior == 3) dsa_death_retreat();
}

// ----------------------------------------------------------------------------
// 0x203f4c4 (adder_behavior_chase), move 0. As the PC's - the speed and the
// turn rate rolled, the same steering and wobble - with: no blend at the
// start; the move's own root motion carries it (0x209109c mode 1, 0x1000,
// flags 5: x and z), there is no speed step; and the latch +0x192 is set
// while the frame counter is 1-5, 31-35 or 59-61, cleared otherwise.
// (The speed +0xa6 is still rolled; nothing in this code uses it after.)
// ----------------------------------------------------------------------------
static void dsa_behavior_chase(void)
{
    const char st = (char)ENTITY->action_state;
    if (st == 0) {
        ENTITY->action_state       = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        dsa_move(0);
        ENTITY->blend_counter      = 0;
        ENTITY->move_speed_current   = (unsigned short)(short)(0x32 - (rand() & 0xf));
        ENTITY->action_ticks_counter = (unsigned short)((rand() & 0xf) + 0x10);
    } else if (st != 1) {
        return;
    }

    if (AD_DIST < 8000) {
        const short turn = (short)turn_toward_target(ADDER_PLAYER_T, (short)ENTITY->action_ticks_counter);
        ENTITY->angle = (short)(ENTITY->angle + (short)((AD_PATH_W & 1) * turn));
    } else {
        entity_rotate_toward_target(ADDER_PLAYER_T, 0x40);     // 0x1ffd214
    }
    {
        short wobble = (short)(rand() & 0xf);
        wobble = (short)(wobble + (short)(rand() & 0xf));
        ENTITY->angle = (short)(ENTITY->angle + wobble);
    }

    RebirthEnemy_StepRoot(1, 0x1000, 5);
    const unsigned char f = ENTITY->animation_frame_id;
    if ((f >= 1 && f <= 5) || (f >= 0x1f && f <= 0x23) || (f >= 0x3b && f <= 0x3d)) DSA_TURN_OK = 1;
    else DSA_TURN_OK = 0;
}

// ----------------------------------------------------------------------------
// 0x203f360 (adder_behavior_drop), move 0, stepped looping (0x2075738(1,
// 0x400)). As the PC's, but the fall each frame is ticks * (ticks + 1) * 8
// (the counter is counted up first and the product taken with the old value;
// the PC: ticks * ticks * 8).
// ----------------------------------------------------------------------------
static void dsa_behavior_drop(void)
{
    const char st = (char)ENTITY->action_state;
    if (st == 0) {
        ENTITY->action_state       = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->blend_counter      = 3;
        dsa_move(0);
        ENTITY->action_ticks_counter = 0;
        if (AD_Y < -8120) AD_Y = -8120;
        ENTITY->behavior_flags = 0;
    } else if (st != 1) {
        if (st != 2) return;
        dsa_snd(2);
        ENTITY->ignore_player_flag = 0;
        AD_BEH_W = 0;
        return;
    }

    const short t = (short)ENTITY->action_ticks_counter;
    ENTITY->action_ticks_counter = (unsigned short)(t + 1);
    AD_Y += ((int)(short)ENTITY->action_ticks_counter * (int)t) << 3;

    AD_SPIN = (short)(AD_SPIN - 0x55);
    if (AD_SPIN < 0) AD_SPIN = 0;

    if (AD_Y >= 0) {                         // the sign bit of the altitude clear
        AD_Y    = 0;
        AD_SPIN = 0;
        ENTITY->action_state = 2;
    }
    RebirthEnemy_Step(1, 0x400);
}

// ----------------------------------------------------------------------------
// 0x203f1e8 (adder_behavior_turn_away), move 1 or 2 (rolled, as the PC's).
// No blend; the move's root motion (0x209109c mode 0, 0x1000, flags 5). When
// it ends: the 180-degree snap as the PC's, then - DS only - move 0 put on
// with no blend and posed at once (0x2075738(0, 0x1000)).
// ----------------------------------------------------------------------------
static void dsa_behavior_turn_away(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state       = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        dsa_move((rand() & 1) + 1);
        ENTITY->action_ticks_counter = (unsigned short)(rand() & 0x3f);
        ENTITY->blend_counter      = 0;
    } else if (ENTITY->action_state != 1) {
        return;
    }

    if (RebirthEnemy_StepRoot(0, 0x1000, 5) != 0) {
        ENTITY->angle = (short)(ENTITY->angle + 0x800);
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        dsa_move(0);
        ENTITY->blend_counter = 0;
        RebirthEnemy_Step(0, 0x1000);
        ENTITY->ignore_player_flag = 0;
        AD_BEH_W = 0;
    }
}

// ----------------------------------------------------------------------------
// 0x203ef3c (adder_behavior_bite), move 3. As the PC's, with: no blend; the
// move's root motion in x, y and z (0x209109c mode 0, 0x1000, flags 7), no
// speed step; the reach is DS node 2 (part 1, the PC's joint) with no offset
// (0x20d95c4, 900); the hit also needs the player free (0x20ad804); 6 off
// the health through 0x20ad71c (the main game: no scaling); the blood
// billboard is at the snake's own place (DS node 0 - 0x209fbf0's argument is
// 0 in the disassembly) 520 up, the PC's at the player; and at frame 24 the
// hiss (sound 2) - DS only.
// Not ported: 0x20ad960 (the weapon model put back in the hand).
// ----------------------------------------------------------------------------
static void dsa_behavior_bite(void)
{
    const char st = (char)ENTITY->action_state;
    if (st == 0) {
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->death_timer        = 0;
        dsa_move(3);
        ENTITY->blend_counter      = 0;
        ENTITY->action_state       = 1;
        ENTITY->move_speed_current = 0x32;
        dsa_snd(0);
    } else if (st != 1) {
        if (st != 2) return;
        ENTITY->ignore_player_flag = 1;
        AD_BEH_W = 2;
        return;
    }

    adder_seed_effect_pos();                 // the DS's copy 0x27e0090 -> 0x27e0054 (no reader before the hit)
    g_collPushDepthZLo = dsa_reach(((MATRIX*)dsa_node(2))->t, 900);
    ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)RebirthEnemy_StepRoot(0, 0x1000, 7));

    if (ENTITY->animation_frame_id == 0xb && g_entity_bkp == 0 && g_collPushDepthZLo != 0
        && dsa_player_free() && (AD_PATH_W & 1) != 0) {
        dsa_snd(1);
        const unsigned int c0 = (unsigned int)rand() & 1;
        const unsigned int c1 = (unsigned int)rand() & 1;
        if (c0 * c1 != 0) {
            g_playerEntity.pad_174 = 0x96;
            g_playerEntity.healthStatusFlags |= 2;
        }
        g_playerEntity.health = (short)(g_playerEntity.health - 6);       // 0x20ad71c(id, 6)
        g_playerEntity.isBeingAttackedFlag = 1;
        g_playerEntity.action_behavior     = 100;
        Play3DSnd(3, 0, 0, (int)g_playerEntity.scaMatrixData.localMatrix.t);   // 0x20abd88(0), the player's voice 0
        g_playerPosScratch.y = -520;
        g_playerPosScratch.x = 0;
        g_playerPosScratch.z = 0;
        Effect_CreateBillboard(0, 1, g_playerEntity.directionAngle, dsa_node(0), &g_playerPosScratch, 0);   // 0x20182f0
    }
    if (ENTITY->animation_frame_id == 0x18) dsa_snd(2);
}

// 0x203ee9c (adder_behavior_victory), move 3 with blend 3, the strike sound;
// then the move ONCE on its root motion (0x209109c mode 0, 0x1000, flags 7) -
// it holds at the end; the PC's loops the strike and slides by its speed.
static void dsa_behavior_victory(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->death_timer        = 0;
        dsa_move(3);
        ENTITY->blend_counter      = 3;
        ENTITY->action_state       = 1;
        ENTITY->move_speed_current = 0x32;
        dsa_snd(0);
    } else if (ENTITY->action_state != 1) {
        return;
    }
    RebirthEnemy_StepRoot(0, 0x1000, 7);
}

// 0x203ee98 (adder_behavior_idle): a bare return, as the PC's.
static void dsa_behavior_idle(void)
{
}

// 0x203eda4 (adder_behavior_emerge), move 0: the PC's, stepped looping
// (0x2075738(1, 0x400)) on the DS add-speed (0x1ffd504).
static void dsa_behavior_emerge(void)
{
    const char st = (char)ENTITY->action_state;
    if (st == 0) {
        ENTITY->action_state       = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        dsa_move(0);
        ENTITY->blend_counter      = 3;
        ENTITY->move_speed_current   = 0x1e;
        ENTITY->action_ticks_counter = 0x3c;
        ENTITY->behavior_flags       = 0;
    } else if (st != 1) {
        return;
    }
    RebirthEnemy_Step(1, 0x400);
    RebirthEnemy_AddSpeed(0);
    const short ticks = (short)ENTITY->action_ticks_counter;
    ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
    if (ticks == 0) {
        ENTITY->hit_state = 0;
        AD_ACTIVE = 1;
        ENTITY->ignore_player_flag = 0;
        AD_BEH_W = 0;
    }
}

// ----------------------------------------------------------------------------
// 0x203ecc4 (adder_damaged_flinch): the DS's own move 5, no blend, played
// once on its root motion (0x209109c mode 0, 0x1000, flags 7); when it ends,
// straight back to state 1 with the hit cleared. The PC plays the strike
// (move 3) blended, hides the four tail joints, cancels on a heavy weapon
// (zombie_check_special_weapon) and then waits 16-47 frames: none of that
// here. (The DS leaves 4 in the 0x27e0024 scratch, the PC loop's leftover.)
// ----------------------------------------------------------------------------
static void dsa_damaged_flinch(void)
{
    const char st = (char)ENTITY->action_state;
    if (st == 0) {
        dsa_move(5);
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->death_timer        = 0;
        ENTITY->blend_counter      = 0;
        ENTITY->action_state       = 1;
        g_animFrameIdSave = 4;
    } else if (st != 1) {
        if (st != 2) return;
        AD_STATE_W = 1;                      // state 1, ignore_player_flag 0
        AD_BEH_W   = 0;
        ENTITY->hit_state = 0;
        return;
    }
    ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)RebirthEnemy_StepRoot(0, 0x1000, 7));
}

// ----------------------------------------------------------------------------
// 0x203e914 (adder_death_writhe), move 4 from the counter 0x1e (the DS's
// +0xa2 is a frame counter, not the move's place: the move starts at its
// frame 0, as on the DS). As the PC's fork on the weapon (hit_state >> 3:
// 7 the bazooka, 2 and up a gun, else the writhe), with:
//  - no blend;
//  - the bazooka: six blood billboards at the snake (DS node 0: type 3 group 0
//    at 0, type 4 groups 0 / 1 / 2 / 4 / 2 at 0x800 / 0x5e8 / 0x9f4 / 0xb84 /
//    0xdb8), the shadow to nothing, the death flag, and the body removed (+8,
//    the status byte, = 0) at sub-state 3 - the PC: gore on all eleven
//    joints and behaviour 4, a corpse. (Sub-state 3 then hides node 0 by its
//    scale each DS update; ours removed is not updated any more.);
//  - the pool (0x20555b4: its colour - the PC's call - and the height 0) grows
//    13 by 28 a frame (PC 22 by 11).
// ----------------------------------------------------------------------------
static void dsa_death_writhe(void)
{
    switch (ENTITY->action_state) {
    case 0: {
        dsa_move(4);
        ENTITY->animation_frame_id = 0x1e;
        ENTITY->timing_control     = 0;
        ENTITY->death_timer        = 0;
        ENTITY->blend_counter      = 0;
        ENTITY->action_state       = 1;
        ENTITY->status_flags |= 2;
        ENTITY->status_flags |= ENTITY_STATUS_DEAD;
        ENTITY->move_speed_current   = 0x28;
        ENTITY->action_ticks_counter = (unsigned short)((rand() & 0xf) + 0x10);
        const int weapon = (int)ENTITY->hit_state >> 3;
        if (weapon == 7) {
            g_playerPosScratch.z = 0;
            g_playerPosScratch.y = 0;
            g_playerPosScratch.x = 0;
            void* const m = dsa_node(0);
            Effect_CreateBillboard(3, 0, 0,     m, &g_playerPosScratch, 0);
            Effect_CreateBillboard(4, 0, 0x800, m, &g_playerPosScratch, 0);
            Effect_CreateBillboard(4, 1, 0x5e8, m, &g_playerPosScratch, 0);
            Effect_CreateBillboard(4, 2, 0x9f4, m, &g_playerPosScratch, 0);
            Effect_CreateBillboard(4, 4, 0xb84, m, &g_playerPosScratch, 0);
            Effect_CreateBillboard(4, 2, 0xdb8, m, &g_playerPosScratch, 0);
            BillboardSetSize(&ENTITY->pushVelocity, 0, 0);
            ENTITY->action_state = 3;
            Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);    // 0x20b3864
            ENTITY->status_flags = 0;
            return;
        }
        if (weapon > 1) {
            BillboardSetSize(&ENTITY->pushVelocity, 0, 0);
            ENTITY->action_behavior = 3;
            return;
        }
    }
        // falls into 1
    case 1:
        if (RebirthEnemy_Step(0, 0x400) != 0) {
            BillboardSetColor(&ENTITY->pushVelocity, 1, 2, 0x00FFFF50);   // 0x20555b4 (the DS: the kind's blood colour)
            AD_Y = 0;                                                      // 0x20555b4 puts the height to 0
            BillboardSetSize(&ENTITY->pushVelocity, 0x14, 10);
            ENTITY->action_state = 2;
        }
        if (ENTITY->timing_control < 0x23) RebirthEnemy_AddSpeed(0);
        break;

    case 2: {
        BillboardAdjSize(&ENTITY->pushVelocity, 0xd, 0x1c);
        const short ticks = (short)ENTITY->action_ticks_counter;
        ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
        if (ticks == 0) {
            ENTITY->action_behavior = 4;
            Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
        }
        break;
    }

    default:                                 // 3: the removed body (see above)
        break;
    }
}

// ----------------------------------------------------------------------------
// 0x203e704 (adder_death_retreat), move 4. As the PC's - two sprays (nodes 1
// and 6 = parts 0 and 5), the tilt wound down, parked at -20000 for 210-241
// frames, then a ceiling snake again (kind 2, 1 in room x01) - with: no
// blend; the tilt stops at 1 (when it passes 0xfff unsigned); NO joints are
// hidden or shown again (the DS writes only the loop counter's 0xb into the
// 0x27e0024 scratch); and the set-up (0x203e430) is run at once, where the PC
// clears the state word for it to run next update.
// ----------------------------------------------------------------------------
static void dsa_death_retreat(void)
{
    switch (ENTITY->action_state) {
    case 0:
        dsa_move(4);
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->death_timer        = 0;
        ENTITY->blend_counter      = 0;
        ENTITY->action_state       = 1;
        ENTITY->action_ticks_counter = (unsigned short)((rand() & 0x1f) + 0x10);
        g_playerPosScratch.z = 0;
        g_playerPosScratch.y = 0;
        g_playerPosScratch.x = 0;
        dsa_spray(1, 7);
        dsa_spray(6, 7);
        // falls into 1
    case 1:
        AD_TILT = (short)(AD_TILT - 0xf5);
        if ((unsigned short)AD_TILT > 0xfff) AD_TILT = 1;
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)RebirthEnemy_Step(0, 0x400));
        return;

    case 2:
        g_animFrameIdSave = 0xb;
        ENTITY->action_state = 3;
        ENTITY->action_ticks_counter = (unsigned short)((rand() & 0x1f) + 0xd2);
        return;

    case 3:
        AD_Y = -20000;
        ENTITY->action_state = 4;
        // falls into 4
    case 4: {
        const short ticks = (short)ENTITY->action_ticks_counter;
        ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
        if (ticks == 0) {
            g_animFrameIdSave = 0xb;
            ENTITY->behavior_flags = 2;
            if (g_roomId == ROOM_WATER_GATE) ENTITY->behavior_flags = 1;    // 0x213ad98 + 1 (the room) == 1
            dsa_state_init();
        }
        return;
    }

    default:
        return;
    }
}

// ----------------------------------------------------------------------------
// 0x203fda0 (adder_update). The PC's: the state call (0x211ca80: four
// states), the hit and wall tests while +0x184 (ours AD_ACTIVE) is set, the
// switch-zone byte cleared for any kind but 0. The gate is ours
// (g_message_flags & 4; the DS's 0x205587c). Kept from ours: the shadow quad
// drawn here (the DS's engine draws its own). Not ported: 0x203e398, which
// puts the turns about x and z (+0x42 / +0x46) into the model's root node -
// our draw already turns the snake by them (rotation 0x72 / 0x76).
// ----------------------------------------------------------------------------
static void dsa_update(void)
{
    static void (* const states[4])(void) = {                   // 0x211ca80
        dsa_state_init, dsa_state_run, dsa_state_damaged, dsa_state_death,
    };
    if ((g_message_flags & 4) != 0) {
        if (ENTITY->state < 4) states[ENTITY->state]();
        if (AD_ACTIVE != 0) {
            SetEntityScaHitData(ENTITY);                                        // 0x20a3084
            AD_TOUCH = (short)(unsigned char)ResolveEntityScaCollision(
                (Entity*)&g_playerEntity, ENTITY);                              // 0x1ffabf8
            HandleEnemyPlayerCollisions();                                      // 0x1ffd5dc
            AD_COLL = (unsigned short)check_room_collision(
                (VECTOR*)&ENTITY->scaMatrixData.localMatrix.t[0],
                *(short*)((char*)(uintptr_t)ENTITY->Sca_info + 10));            // 0x1ffbe38
        }
    }

    ENTITY->has_enter_switch_zone = (unsigned char)is_entity_in_switch_zone(
        (VECTOR*)&ENTITY->scaMatrixData.localMatrix.t[0], g_CurrentRdtDataTypePtr);   // 0x200ea0c
    if (ENTITY->behavior_flags != 0) ENTITY->has_enter_switch_zone = 0;
    if (ENTITY->has_enter_switch_zone != 0) {
        entity_add_fade_sprite((VECTOR*)&ENTITY->scaMatrixData.localMatrix.t[0],
                               (short*)&ENTITY->pushVelocity, 0, ENTITY->angle);
    }
}
