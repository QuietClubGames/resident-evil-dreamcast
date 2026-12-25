// ============================================================================
// RebirthZombie2.inc - REBIRTH MODE: Deadly Silence's zombie, the routines at
// DS 0x2019e34-0x201c328 (the get-up, the magnum push, the fall, eating,
// vomiting, the crawl, the turn after a kill, bending down to eat, the lying
// idle, the turn to the player, the attack, the walk and the slow walk).
// Included at the end of Zombie.cpp. Each routine is the PC routine of the
// same name with every difference of the DS program applied
// (Research/DS_Rebirth/zombie_diff_2.md; the case structure checked in the
// disassembly). DS modes for dsz_joint / dsz_root: 0 forward and stop, 1
// loop, 2 backward, 3 backward loop.
// ============================================================================

void Rebirth_Play(int move);                // RebirthPlayer.cpp: the player's DS move (0x205584c)

// ---- tables (DS addresses) ---------------------------------------------------
// 0x211c048 [direction]: the zombie's animationId, the player's +0xa1, the
// head-bite frame (0x211c04a), the head-off frame (0x211c04b).
static const unsigned char dsz_attack_tbl[4][4] = {
    { 0x11, 0, 0x00, 0 }, { 0x14, 3, 0x00, 0 }, { 0x17, 6, 0x15, 3 }, { 0x1a, 9, 0x0e, 2 },
};
// 0x211c058 / 0x211c068 / 0x211c08c [direction]: the zombie's move, the
// player's shared move - wind-up, hold, release (directions 4 and 5: the
// standing grab ended by the counter).
static const unsigned short dsz_attack_windup[4][2] = {
    { 0x0d, 0x8049 }, { 0x0d, 0x804a }, { 0x0a, 0x804b }, { 0x0a, 0x804c },
};
static const unsigned short dsz_attack_hold[4][2] = {
    { 0x0e, 0x8065 }, { 0x0e, 0x8067 }, { 0x0b, 0x8069 }, { 0x0b, 0x806b },
};
static const unsigned short dsz_attack_release_tbl[6][2] = {
    { 0x06, 0x8066 }, { 0x06, 0x8068 }, { 0x0c, 0x806a }, { 0x0c, 0x806c }, { 0x06, 0x8070 }, { 0x06, 0x8071 },
};
// 0x211bfb4 [direction] -> the player's +0xa8: all 0.
static const unsigned short dsz_attack_dir_offset[4] = { 0, 0, 0, 0 };
// 0x211bfcc [behaviour]: a bite's damage (the PC's normal table; the DS has
// no second one). 12-15 are the bytes that follow it.
static const unsigned char dsz_bite_damage[16] = {
    10, 10, 6, 6, 10, 10, 10, 10, 10, 0, 0, 0, 0, 0, 0xc1, 0x01
};
// 0x211bffc [women][direction]: updates the release is held on its frame 0.
static const unsigned char dsz_release_wait[2][6] = {
    { 0x0b, 0x06, 0x14, 0x0b, 0x0c, 0x0c },     // men (player id 0, 2)
    { 0x0a, 0x09, 0x10, 0x0b, 0x0b, 0x0e },     // women (player id 1, 3)
};
// 0x211c078 [direction]: the turn after a kill - add-speed angle, updates,
// turn a frame. (Row 3 is the start of the next table, as on the DS.)
static const short dsz_turn_tbl[4][3] = {
    { 0x0018, 0x0020, 0x0020 }, { 0x0018, 0x0055, 0x000c }, { 0x0cc8, 0x0029, -0x0020 }, { 0x0000, 0x0006, (short)0x8066 },
};
// 0x211e31c [class]: the struggle's weights for the three inputs, and the
// divisor (the main game's rows; Master of Knifing has others).
static const unsigned char dsz_struggle_tbl[8][4] = {
    { 1, 1, 1, 10 }, { 2, 1, 2, 20 }, { 4, 3, 4, 40 }, { 4, 4, 4, 40 },
    { 2, 2, 2, 10 }, { 2, 2, 2, 10 }, { 3, 3, 2, 15 }, { 2, 2, 1, 10 },
};
// 0x211c1f4: the Sca record a zombie has once it got up from behaviour 11.
static const short dsz_sca_info_got_up[8] = {
    (short)0x8001, 0, (short)0xfa06, 0, 0x05fa, 222, 0, 0
};

// ---- small helpers -------------------------------------------------------------
// A DS node's world matrix (0x209fbf0): node 0 is the model's root - the
// enemy's own matrix, as the PC passes for the same effects.
static void* dsz2_matrix(int node)
{
    if (node == 0) return (void*)&ENTITY->scaMatrixData.localMatrix;
    return (void*)&dsz_node(node)->world;
}

// The effect place the DS keeps at 0x27e0054 (ours g_playerPosScratch).
static void dsz2_place(int x, int y, int z)
{
    g_playerPosScratch.x = x;
    g_playerPosScratch.y = y;
    g_playerPosScratch.z = z;
    g_playerPosScratch.pad = 0;
}

// The four words the DS copies from 0x27e0090 (ours g_deadMoveValue + 0x14).
static void dsz2_place_spawn(void)
{
    const int* spawn = (const int*)((char*)g_deadMoveValue + 0x14);
    g_playerPosScratch.x   = spawn[0];
    g_playerPosScratch.y   = spawn[1];
    g_playerPosScratch.z   = spawn[2];
    g_playerPosScratch.pad = spawn[3];
}

// |dx| + |dz| to the player, kept where the DS keeps it (0x27e0018).
static int dsz2_player_distance(void)
{
    int dz = g_playerEntity.scaMatrixData.localMatrix.t[2] - ENTITY->scaMatrixData.localMatrix.t[2];
    int dx = g_playerEntity.scaMatrixData.localMatrix.t[0] - ENTITY->scaMatrixData.localMatrix.t[0];
    if (dz < 0) dz = -dz;
    if (dx < 0) dx = -dx;
    g_playerDisplacement = dx + dz;
    return dx + dz;
}

// 0x201840c: the struggle class of this zombie (main game).
static void dsz2_struggle_class(void)
{
    if (ENTITY->id == 0 || ENTITY->id == 0x11) DSZ_CLASS = 5;
    else if (ENTITY->id == 1) DSZ_CLASS = 6;
    else if (ENTITY->id == 0x16) DSZ_CLASS = 7;
    if ((ENTITY->behavior_flags & 0xf) == 0xe) DSZ_CLASS = 7;
}

// 0x20554f8: what the held player takes off the hold this update: 1, plus
// (c0 * w0 + c1 * w1 + c2 * w2) / divisor (at least 1 when the sum is not 0).
// The counters are filled each update by 0x2055400 from the pad word at
// 0x213ad30 + 2: c0 = 18 when a direction is in it (& 0xf0), c1 = 10 when a
// button is (& 0x2f0f); c2 comes from the touch screen and only in Master of
// Knifing (0x213ad48 + 4) - in the main game it is always 0. The pad word is
// taken here from the bits the PC's reduce_attack_time_by_btn_press reads
// (whether the DS word is "held" or "newly pressed" was not settled).
static int dsz2_struggle(int* third)
{
    const unsigned char* w = dsz_struggle_tbl[DSZ_CLASS & 7];
    const int c0 = (((g_PlayerPadHeld >> 8) & 0xF0) != 0) ? 0x12 : 0;
    const int c1 = ((g_PlayerPadHeld & 0xF0) != 0) ? 10 : 0;
    const int c2 = 0;               // the touch screen's, Master of Knifing only
    *third = c2;
    int sum = (c0 * w[0] + c1 * w[1] + c2 * w[2]) & 0xffff;
    if (sum != 0) {
        sum = (sum / w[3]) & 0xffff;
        if (sum == 0) sum = 1;
    }
    return (sum + 1) & 0xffff;
}

// ============================================================================
// dsz_get_up (0x2019e34) - behaviour 11, the zombie lying until it is told to
// get up. DS: lies in move 0x12 (no roar at frame 0x14, no end of its own);
// action_state 2 - set from outside - starts move 0x11 at frame 10 with no
// blend; at its end the roar, behaviour 0, the 222 record. No sideways shift
// and no quarter turn (the two speeds are written and not used).
// ============================================================================
static void dsz_get_up(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 0x1D;
        dsz_move(0x12);
        ENTITY->action_ticks_counter = (unsigned short)((g_RandSeed & 0xF) + 0x2D);
        // fall through
    case 1:
        dsz_joint(0, 0x400);
        break;
    case 2:
        ENTITY->animationId = 0x1D;
        ENTITY->action_state = 3;
        ENTITY->blend_counter = 0;
        dsz_move(0x11);
        dsz_frame(10);
        // fall through
    case 3:
        if (dsz_joint(0, 0x400) != 0) {
            dsz_snd(4);
            ENTITY->move_speed_current = 0x1E7;
            ENTITY->move_speed_current = 0x3DF;
            ENTITY->behavior_flags = 0;
            ENTITY->Sca_info = (unsigned int)dsz_sca_info_got_up;
            ENTITY->state = 1;
            ENTITY->ignore_player_flag = 1;
            ENTITY->action_behavior = 3;
            ENTITY->action_state = 0;
            ENTITY->status_flags &= 0xFB;
        }
        break;
    default:
        break;
    }
}

// ============================================================================
// dsz_magnum_shot_pushback (0x2019f68). DS: the head is gone from the start
// (parts word bit 0), move 2, the busy bit, sound 6, and the start runs on
// into the walk the same update; blood at node 9 every update; footsteps at
// 0xb / 0x23; the step is the move's root motion (blend 0x200), no add-speed;
// at the end move 7 and the busy bit off.
// ============================================================================
static void dsz_magnum_shot_pushback(void)
{
    if (ENTITY->action_state == 0) {
        DSZ_PARTS |= 1;
        ENTITY->behavior_step |= 0x01;
        ENTITY->move_speed_current = 45;
        ENTITY->action_state++;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 3;
        dsz_move(2);
        ENTITY->behavior_step |= 0x08;
        dsz_snd(6);
    } else if (ENTITY->action_state != 1) {
        return;
    }
    dsz_blood_spray(9);
    entity_rotate_toward_target((VECTOR*)g_playerEntityPointer.scaMatrixData.localMatrix.t, 32);
    if (dsz_at(0xb)) dsz_footstep();
    if (dsz_at(0x23)) dsz_footstep();
    if (dsz_root(0, 0x200, 5) != 0) {
        ENTITY->state = 3;
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 0;
        dsz_move(7);
        ENTITY->behavior_step &= 0xF7;
    }
}

// ============================================================================
// dsz_falldown (0x201a120). DS: the start runs on into the fall (move 7, the
// busy bit); sounds at 0x12 / 0x28; the fall is root motion, no add-speed;
// then move 8 (lying) stepped every update, one update longer; the get-up is
// move 0xf played forward, its test frame 0x2d, and it clears bit 7 of
// action_speed; the add-speed (0x800) is the get-up's only.
// ============================================================================
static void dsz_falldown(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->move_speed_current = 20;
        ENTITY->animationId = 8;
        dsz_move(7);
        dsz_snd(5);
        ENTITY->scaMatrixData.localMatrix.t[1] = 1;
        ENTITY->behavior_step |= 0x08;
        // fall through
    case 1:
        ENTITY->behavior_step &= 0xFB;
        ENTITY->hit_state = 1;
        ENTITY->action_speed |= 0x80;
        if (ENTITY->animation_frame_id < 4) {
            ENTITY->action_speed &= 0x7F;
            ENTITY->behavior_step |= 0x04;
            ENTITY->hit_state = 0;
        }
        if (dsz_at(0x12)) dsz_footstep();
        if (dsz_at(0x28)) dsz_snd(0);
        if (dsz_root(0, 0x200, 5) != 0) {
            ENTITY->hit_state = 0;
            ENTITY->action_ticks_counter =
                (unsigned short)(zombie_recovery_timer_tbl[g_RandSeed & 0x0F] * 30);
            ENTITY->action_state = 2;
            dsz_move(8);
            dsz_joint(1, 0x400);
            ENTITY->behavior_step &= 0xF7;
        }
        break;
    case 2:
        dsz_joint(1, 0x400);
        {
            const short ticks = (short)ENTITY->action_ticks_counter;
            ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
            if (ticks == 0) {
                ENTITY->action_state = 3;
                ENTITY->blend_counter = 0;
                ENTITY->hit_state = 1;
                ENTITY->animation_frame_id = 0;
                dsz_move(0xf);
                ENTITY->behavior_step |= 0x08;
                dsz_snd(5);
            }
        }
        break;
    case 3:
        ENTITY->behavior_step &= 0xFB;
        ENTITY->hit_state = 1;
        ENTITY->action_speed |= 0x80;
        if (ENTITY->animation_frame_id > 0x2d) {
            ENTITY->action_speed &= 0x7F;
            ENTITY->behavior_step |= 0x04;
            ENTITY->hit_state = 0;
        }
        if (dsz_joint(0, 0x200) != 0) {
            if (ENTITY->stagger_timer == 0) {
                ENTITY->stagger_timer = zombie_stagger_tbl[g_RandSeed & 0x1F];
                ENTITY->action_speed &= 0x7F;
            } else {
                ENTITY->action_speed = 0;
            }
            ENTITY->hit_state = 0;
            ENTITY->state = ZOMBIE_STATE_IDLE;
            ENTITY->ignore_player_flag = 1;
            ENTITY->action_behavior = 3;
            ENTITY->action_state = 0;
            ENTITY->behavior_step &= 0xFB;
            ENTITY->scaMatrixData.localMatrix.t[1] = 0;
            ENTITY->behavior_step &= 0xF7;
        }
        dsz_add_speed(0x800);
        break;
    }
}

// ============================================================================
// dsz_eating (0x201a458) - behaviours 5 and 7. DS: counter 0 and status |=
// 0x0a at the start; the loop is move 0x14 three times then move 0x24, by the
// counter; bites at frames 0x14 / 0x23 of move 0x14 and 4 / 0x1a of move
// 0x24; the stand-up is move 0xf from frame 0x19, blend 7 and 0x200, with
// the busy bit.
// ============================================================================
static void dsz_eating(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = (unsigned char)g_RandSeed & 0x1F;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->action_ticks_counter = 0;
        ENTITY->animationId = 0x1E;
        dsz_move(0x14);
        ENTITY->status_flags |= 0x0A;
        // fall through
    case 1:
        if (dsz_joint(1, 0x400) != 0) {
            if ((short)ENTITY->action_ticks_counter == 2) {
                ENTITY->animationId = 0x1D;
                dsz_move(0x24);
                ENTITY->animation_frame_id = 0;
                ENTITY->timing_control = 0;
                ENTITY->action_ticks_counter = 0;
            } else {
                dsz_move(0x14);
                ENTITY->animationId = 0x1E;
                ENTITY->animation_frame_id = 0;
                ENTITY->timing_control = 0;
                ENTITY->action_ticks_counter++;
            }
        }
        if (RebirthEnemy_Move() == 0x14 && (dsz_at(0x14) || dsz_at(0x23))) {
            dsz2_place(800, -300, 0);
            dsz_billboard_at_node(0, 0);
            dsz_snd(3);
        }
        if (RebirthEnemy_Move() == 0x24 && (dsz_at(4) || dsz_at(0x1a))) {
            dsz2_place(800, -300, 0);
            dsz_billboard_at_node(0, 0);
            dsz_snd(3);
        }
        if (dsz2_player_distance() < 3000) {
            ENTITY->action_state++;
        }
        break;
    case 2:
        ENTITY->action_state = 3;
        ENTITY->action_ticks_counter = (unsigned short)((g_RandSeed & 0xF) + 0x2D);
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->animationId = 0x0D;
        dsz_move(0xf);
        dsz_frame(0x19);
        ENTITY->blend_counter = 7;
        ENTITY->status_flags &= 0xF5;
        ENTITY->behavior_step |= 0x08;
        // fall through
    case 3:
        if (dsz_joint(0, 0x200) != 0) {
            ENTITY->behavior_flags = 0;
            if (*(unsigned short*)&g_stageId == (STAGE_LABORATORY | (ROOM_LAB_B3_O_PASSAGE << 8))) {
                ENTITY->behavior_flags = 4;
            }
            ENTITY->scaMatrixData.localMatrix.t[1] = 0;
            ENTITY->state              = ZOMBIE_STATE_IDLE;
            ENTITY->ignore_player_flag = 1;
            ENTITY->action_behavior    = 3;
            ENTITY->action_state       = 0;
            ENTITY->behavior_step &= 0xF7;
        }
        break;
    }
}

// ============================================================================
// dsz_vomiting (0x201a758). DS: move 0x10; the effect comes at frame 0x11,
// at (1000, -2000, 0) on node 0, with sound 10 and the busy bit; afterwards
// move 0 looped at 0x200 with blend 7.
// ============================================================================
static void dsz_vomiting(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->animationId = 5;
        dsz_move(0x10);
        // fall through
    case 1:
        ENTITY->action_state += (char)dsz_joint(0, 0x400);
        if (dsz_at(0x11)) {
            dsz2_place(1000, -2000, 0);
            Effect_CreateBillboard(0x20, 0, 0, dsz2_matrix(0), &g_playerPosScratch, 0);
            dsz_snd(10);
            ENTITY->behavior_step |= 0x08;
        }
        return;
    case 2:
        ENTITY->action_state = 3;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->animationId = 0;
        dsz_move(0);
        ENTITY->behavior_step &= 0xF7;
        ENTITY->action_ticks_counter = (unsigned short)((g_RandSeed & 0x1F) + 0x14);
        ENTITY->blend_counter = 7;
        // fall through
    case 3:
        dsz_joint(1, 0x200);
        if (--ENTITY->action_ticks_counter == 0) {
            ENTITY->ignore_player_flag = 0;
            ENTITY->action_behavior = 0;
            ENTITY->action_state = 0;
        }
        break;
    }
}

// ============================================================================
// dsz_pushback_stagger (0x201a8cc) - the crawl. DS: move 9, the start runs on
// into the first step; every step is root motion (mode 1), no add-speed, no
// body-part physics, no stop for a lost leg; drag sounds at 0xb / 0x20; the
// turn is toward the PLAYER's place (the waypoint is only copied to the
// scratch place); no branch on dir_control_flags; state 3 counts down and
// goes back to 2, clearing dir_control_flags bit 7.
// ============================================================================
static void dsz_pushback_stagger(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 0x0E;
        dsz_move(9);
        // fall through
    case 1:
        dsz_root(1, 0x400, 5);
        if (dsz_at(5)) {
            ENTITY->action_state = 2;
            ENTITY->blend_counter = 3;
            ENTITY->move_speed_current = 20;
            ENTITY->action_ticks_counter = 1;
        }
        break;
    case 2:
        if (dsz_at(0xb) || dsz_at(0x20)) {
            dsz_snd(2);
        }
        dsz_root(1, 0x400, 5);
        dsz2_place((int)ENTITY->player_pos_x, 0, (int)ENTITY->player_pos_z);
        ZOMBIE_TURN_DELTA(ENTITY) = (short)turn_toward_target(
            (VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, ZOMBIE_FAST(ENTITY) == 2 ? 0x20 : 8);
        ENTITY->angle = ENTITY->angle + ZOMBIE_TURN_DELTA(ENTITY);
        break;
    case 3:
        if (dsz_at(0xb) || dsz_at(0x20)) {
            dsz_snd(2);
        }
        dsz_root(1, 0x400, 5);
        ENTITY->angle = ENTITY->angle + ZOMBIE_TURN_DELTA(ENTITY);
        {
            const short ticks = (short)ENTITY->action_ticks_counter;
            ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
            if (ticks == 0) {
                ENTITY->dir_control_flags &= 0x7F;
                ENTITY->action_state = 2;
            }
        }
        break;
    }
    if ((ENTITY->collisionFlags & 8) != 0) {
        ENTITY->behavior_flags++;
    }
}

// ============================================================================
// dsz_turn_towards_player (0x201aaf4) - the walk round after a kill. DS:
// speed 0xf, move 2, the DS table (0x211c078); footsteps at 0xb / 0x23; the
// step is root motion (mode 1); the first add-speed's vector is still added
// every update.
// ============================================================================
static void dsz_turn_towards_player(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->move_speed_current = 0xf;
        ENTITY->animationId = 3;
        dsz_move(2);
        dsz_add_speed(dsz_turn_tbl[ENTITY->attacking_direction & 3][0]);
        ENTITY->action_ticks_counter = (unsigned short)dsz_turn_tbl[ENTITY->attacking_direction & 3][1];
    }
    if (dsz_at(0xb)) dsz_footstep();
    if (dsz_at(0x23)) dsz_footstep();
    ENTITY->angle = ENTITY->angle - dsz_turn_tbl[ENTITY->attacking_direction & 3][2];
    dsz_root(1, 0x400, 5);
    {
        const short ticks = (short)ENTITY->action_ticks_counter;
        ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
        if (ticks == 0) {
            ENTITY->ignore_player_flag = 1;
            ENTITY->action_behavior = 4;
            ENTITY->action_state = 0;
        }
    }
    ENTITY->scaMatrixData.localMatrix.t[0] += (int)ENTITY->speed.x;
    ENTITY->scaMatrixData.localMatrix.t[1] += (int)ENTITY->speed.y;
    ENTITY->scaMatrixData.localMatrix.t[2] += (int)ENTITY->speed.z;
}

// ============================================================================
// dsz_benddown_and_eat (0x201acc8) - eating the fallen player. DS: stands in
// move 0 for 60 updates first; the bend is move 0xf (the stand-up) played
// backwards for 0x22 updates, no blend; the eating loop is move 0x14 at
// 0x200 with blend 7; the two extra blood marks at frame 0xe are at the
// zombie's nodes 1 and 3, no tints; sound 4 when the 120 updates are over,
// and no new move for the last stage.
// ============================================================================
static void dsz_benddown_and_eat(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state++;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->animationId = 0;
        ENTITY->action_ticks_counter = 0x3c;
        ENTITY->blend_counter = 3;
        dsz_move(0);
        break;
    case 1:
        dsz_joint(0, 0x400);
        if (--ENTITY->action_ticks_counter == 0) {
            ENTITY->action_state++;
        }
        break;
    case 2:
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->action_state++;
        ENTITY->blend_counter = 0;
        ENTITY->animationId = 0x0B;
        dsz_move(0xf);
        dsz_joint(3, 0x400);
        ENTITY->action_ticks_counter = 0x22;
        // fall through
    case 3:
        dsz_joint(3, 0x400);
        if (--ENTITY->action_ticks_counter == 0) {
            ENTITY->action_state++;
        }
        ENTITY->angle = ENTITY->angle + (short)turn_toward_target(
            (VECTOR*)g_playerEntityPointer.scaMatrixData.localMatrix.t, 0x20);
        break;
    case 4:
        ENTITY->action_state++;
        ENTITY->animationId++;
        ENTITY->timing_control = 0;
        ENTITY->action_ticks_counter = 0x78;
        dsz_move(0x14);
        ENTITY->blend_counter = 7;
        // fall through
    case 5:
        dsz_joint(1, 0x200);
        if ((ENTITY->animation_frame_id & 7) == 0) {
            dsz2_place(800, -300, 0);
            Effect_CreateBillboard(0, 0, 0, dsz2_matrix(0), &g_playerPosScratch, 0);
            dsz_snd(3);
        }
        if (dsz_at(0x0E)) {
            dsz2_place(100, -700, 0);
            Effect_CreateBillboard(0, 0, 0, dsz2_matrix(1), &g_playerPosScratch, 0);
            Effect_CreateBillboard(0, 0, 0, dsz2_matrix(3), &g_playerPosScratch, 0);
        }
        {
            const short ticks = (short)ENTITY->action_ticks_counter;
            ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
            if (ticks == 0) {
                ENTITY->action_state++;
                ENTITY->animationId++;
                ENTITY->animation_frame_id = 0;
                ENTITY->timing_control = 0;
                ENTITY->blend_counter = 3;
                dsz_snd(4);
            }
        }
        break;
    case 6:
        if (dsz_joint(0, 0x400) != 0) {
            ENTITY->state = ZOMBIE_STATE_IDLE;
            ENTITY->ignore_player_flag = 0;
            ENTITY->action_behavior = 0;
            ENTITY->action_state = 0;
        }
        break;
    }
}

// ============================================================================
// dsz_pushback_idle (0x201afa8) - lying still. DS: move 8, looped (mode 1).
// ============================================================================
static void dsz_pushback_idle(void)
{
    ENTITY->animationId = 9;
    dsz_move(8);
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
    }
    dsz_joint(1, 0x400);
}

// ============================================================================
// dsz_fast_player_facing (0x201b000) - turning to the player. DS: hit_state 1
// at the start when action_speed bit 7 is set; move 2; the zombie WALKS while
// it turns (root motion, mode 1), with footsteps at 0xb / 0x23.
// ============================================================================
static void dsz_fast_player_facing(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->hit_state = 0;
        if ((ENTITY->action_speed & 0x80) != 0) {
            ENTITY->hit_state = 1;
        }
        turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x400);
        ENTITY->action_state = 1;
        ENTITY->action_ticks_counter = (unsigned short)((g_RandSeed & 0x3F) + 0x1E);
        ENTITY->animationId = 3;
        dsz_move(2);
    }
    const int step = turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t,
                                        ZOMBIE_FAST(ENTITY) == 2 ? 0xa8 : 0x54);
    g_animFrameIdSave = (unsigned int)step;
    const short ticks = (short)ENTITY->action_ticks_counter;
    ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
    if (ticks == 0 || step == 0) {
        ENTITY->state              = ZOMBIE_STATE_IDLE;
        ENTITY->ignore_player_flag = 0;
        ENTITY->action_behavior    = 2;
        ENTITY->action_state       = 2;
        ENTITY->player_pos_x = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
        ENTITY->player_pos_z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
        return;
    }
    dsz_root(1, 0x400, 5);
    ENTITY->angle = ENTITY->angle + (short)step;
    if (dsz_at(0xb)) dsz_footstep();
    if (dsz_at(0x23)) dsz_footstep();
}

// ============================================================================
// dsz_attack (0x201b224) - the grab. DS throughout:
//  c0  no status change, blend 0; the struggle class; the zombie's wind-up
//      move and the PLAYER's (0x8049-4c); the player turned to face the
//      zombie for a grab from the front (as the zombie faces from behind);
//      the ZOMBIE put 1150 from the player (1800 / 1600 when it lies); the
//      busy bit; and on into c1 the same update.
//  c1  the wind-up by root motion (blend 0x1000), no anim vertex anywhere.
//  c2  the hold's moves for both, the player's action_state 2; timer 0x65
//      (0x28 and a later start while the player's attackTimer runs); on
//      into c3.
//  c3  the hold loops (0x200); a bite when the zombie's counter is 1 or 0xe
//      after the step, one damage table; the struggle by class; the timer
//      out goes straight on into c4.
//  c4  the release: blend 0xf, hit_state 0, the moves for both, the player's
//      action_state 4, a per-direction, per-sex wait on frame 0.
//  c5  standing: root motion (0x100), walls, and back to idle at the end -
//      not into long_push_back.
//  c6 / c8  the lying zombie's two ends, by sex and direction the other way
//      round from the PC; the head is hidden by the parts word.
//  No case 10.
// ============================================================================
static void dsz_attack_release(void)        // c5, 0x201b800
{
    const int done = dsz_root(0, 0x100, 5);
    if ((short)ENTITY->action_ticks_counter != 0) {
        ENTITY->action_ticks_counter--;
        dsz_frame(0);
    }
    check_room_collision((VECTOR*)ENTITY->scaMatrixData.localMatrix.t, *(short*)(ENTITY->Sca_info + 10));
    if (ENTITY->attacking_direction > 3 && dsz_at(2)) {     // the counter's kill
        dsz_snd(6);
        dsz2_place_spawn();
        dsz_billboard_at_node(9, 0);
    }
    if (done != 0) {
        ENTITY->state = 1;
        ENTITY->ignore_player_flag = 0;
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 0;
        ENTITY->hit_state = 0;
        ENTITY->status_flags &= 0xF5;
        ENTITY->behavior_step &= 0xF7;
    }
}

static void dsz_attack_head_bite(void)      // c6, 0x201b8e0
{
    if ((short)ENTITY->action_ticks_counter == 0) {
        if (dsz_root(0, 0x100, 5) != 0) {
            ENTITY->action_state = 7;
        }
    } else {
        ENTITY->action_ticks_counter--;
        dsz_joint(0, 0x100);
        RebirthEnemy_SetPosition(0);        // the frame position only: +0xa2 is left (DS)
    }
    if (ENTITY->animation_frame_id == dsz_attack_tbl[ENTITY->attacking_direction & 3][2]) {
        DSZ_PARTS |= 1;
        dsz2_place_spawn();
        Effect_CreateBillboard(3, 0, 0, dsz2_matrix(9), &g_playerPosScratch, 0);
        g_playerPosScratch.x += 500;
        Effect_CreateBillboard(4, 0, 0x800, dsz2_matrix(0), &g_playerPosScratch, 0);
        Effect_CreateBillboard(4, 1, 0x5E8, dsz2_matrix(0), &g_playerPosScratch, 0);
        Effect_CreateBillboard(4, 2, 0x9F4, dsz2_matrix(0), &g_playerPosScratch, 0);
        Effect_CreateBillboard(4, 4, 0xB84, dsz2_matrix(0), &g_playerPosScratch, 0);
        Effect_CreateBillboard(4, 2, 0xDB8, dsz2_matrix(0), &g_playerPosScratch, 0);
        dsz_snd(6);
    }
}

static void dsz_attack_head_off(void)       // c8, 0x201bb40
{
    if ((short)ENTITY->action_ticks_counter == 0) {
        if (dsz_root(0, 0x100, 5) != 0) {
            ENTITY->action_state = 9;
        }
    } else {
        ENTITY->action_ticks_counter--;
        dsz_joint(0, 0x100);
        dsz_frame(0);
    }
    if (ENTITY->animation_frame_id == dsz_attack_tbl[ENTITY->attacking_direction & 3][3]) {
        dsz2_place_spawn();
        dsz_billboard_at_node(0, 0);
        dsz_snd(7);
        DSZ_PARTS |= 1;
        dsz_head_throw();                   // 0x20184bc (RebirthZombie1.inc)
    }
}

static void dsz_attack_headless(bool flagFirst)     // c7 0x201bad8 / c9 0x201bbfc
{
    // DS: 0x20555b4() and FUN_020915f0(shadow, 900, 0) - the corpse's
    // shadow, where the PC sets the shadow quad's colour.
    BillboardSetColor(&ENTITY->pushVelocity, 1, 2, 0x00ffff50);
    if (flagFirst) Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
    ENTITY->death_timer = 0x46;
    ENTITY->state              = ZOMBIE_STATE_DIE;
    ENTITY->ignore_player_flag = 1;
    ENTITY->action_behavior    = 2;
    ENTITY->action_state       = 3;
    if (!flagFirst) Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
    ENTITY->status_flags |= 0x0E;
    if (ENTITY->health >= 0) ENTITY->health = -1;
    ENTITY->hit_state = 1;
}

static void dsz_attack(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->action_state = 1;
        ENTITY->blend_counter = 0;
        DSZ_COUNTER = 0;
        dsz2_struggle_class();
        dsz_snd(4);

        ENTITY->attacking_direction =
            (ENTITY->behavior_flags & ZOMBIE_FLAG_LAYING_DOWN)
            + (unsigned char)is_facing_toward_entity(&g_playerEntity);
        ENTITY->animationId = dsz_attack_tbl[ENTITY->attacking_direction][0];
        dsz_move(dsz_attack_windup[ENTITY->attacking_direction][0]);
        g_playerEntity.attackDirection = dsz_attack_dir_offset[ENTITY->attacking_direction];

        ENTITY->hit_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;

        // 0x20d9854: the scratch vector turned by the zombie's facing, taken
        // off its place, into both bodies' +0xaa / +0xac (ours unk_c6 /
        // unk_c8). The DS does not fetch an animation vertex first, and
        // nothing of the DS grab reads the result.
        g_matrixScratch = g_identityMatrixData;
        RotMatrixY(ENTITY->angle, &g_matrixScratch);
        ApplyMatrixSV(&g_matrixScratch, &g_svecScratch, &g_svecScratch);
        *(short*)((char*)ENTITY + 0xC6) = (short)ENTITY->scaMatrixData.localMatrix.t[0] - g_svecScratch.x;
        *(short*)((char*)ENTITY + 0xC8) = (short)ENTITY->scaMatrixData.localMatrix.t[2] - g_svecScratch.z;
        *(short*)((char*)&g_playerEntity + 0xC6) = *(short*)((char*)ENTITY + 0xC6);
        *(short*)((char*)&g_playerEntity + 0xC8) = *(short*)((char*)ENTITY + 0xC8);

        g_playerEntity.isBeingAttackedFlag = 1;
        g_playerEntity.animationId = 5;
        g_playerEntity.animFrameId = 0;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 0;
        g_rebirthZombieGrab = true;         // the player's update runs the DS grabbed handler (0x2018ff4)
        // 0x20ad960: when the weapon in the player's hand (+0xa) is 0 or 1
        // and is not the equipped one, the equipped one is put back in the
        // hand (0x20ad928(1)) - the quick knife put away. Ours:
        // Rebirth_PlayerPrepare does this every update the player is not in
        // the knife state, so nothing is needed here.
        g_playerEntity.attackAnim = dsz_attack_tbl[ENTITY->attacking_direction][1];
        Rebirth_Play(dsz_attack_windup[ENTITY->attacking_direction][1]);

        switch (ENTITY->attacking_direction) {
        case 0:
            g_playerEntity.directionAngle = (short)(ENTITY->angle + 0x800);
            dsz_place_from_player(0x47e);
            break;
        case 1:
            g_playerEntity.directionAngle = ENTITY->angle;
            dsz_place_from_player(0x47e);
            break;
        case 2:
            g_playerEntity.directionAngle = (short)(ENTITY->angle + 0x800);
            dsz_place_from_player(0x708);
            break;
        case 3:
            g_playerEntity.directionAngle = ENTITY->angle;
            dsz_place_from_player(0x640);
            break;
        }
        ENTITY->behavior_step |= 0x08;
        // fall through
    case 1:
        if (dsz_root(0, 0x1000, 5) != 0) {
            ENTITY->action_state = 2;
        }
        break;

    case 2:
        ENTITY->action_state = 3;
        ENTITY->animationId = ENTITY->animationId + 1;
        ENTITY->blend_counter = 7;
        dsz_move(dsz_attack_hold[ENTITY->attacking_direction & 3][0]);
        ENTITY->timing_control = 0;
        // DS: +0xa2 = 5 and the frame position = the raw 5 (5 / 4096 of a
        // frame, not frame 5): the hold starts at its frame 0 with the
        // counter five ahead.
        ENTITY->animation_frame_id = 5;
        RebirthEnemy_SetPosition(0);
        ENTITY->action_ticks_counter = 0;
        ATTACK_TIMER = 0x65;
        if (g_playerEntity.attackTimer != 0) {
            // The Rebirth game's branch (0x213be14 & 0x20000); the plain
            // game's is ATTACK_TIMER = 0x1e.
            ENTITY->animation_frame_id = 8;
            RebirthEnemy_SetPosition(0);
            ATTACK_TIMER = 0x28;
        }
        g_playerEntity.action_state = 2;
        g_playerEntity.attackAnim++;
        g_playerEntity.unk_bf = 0;
        Rebirth_Play(dsz_attack_hold[ENTITY->attacking_direction & 3][1]);
        // fall through
    case 3:
        dsz_joint(1, 0x200);
        if (ENTITY->animation_frame_id == 1 || ENTITY->animation_frame_id == 0x0e) {
            dsz_snd(3);
            Effect_CreateBillboard(0, 0, g_playerEntity.directionAngle + 0x800,
                (void*)g_deadMoveValue, (void*)dsz_node(9)->world.t, 0);
            g_playerEntity.health -= dsz_bite_damage[ENTITY->behavior_flags & 0x0F];   // 0x20ad71c
            if (g_playerEntity.health < 0 && (ENTITY->attacking_direction & 2) != 0) {
                g_playerEntity.health = 1;                                              // 0x20ad70c(1)
            }
        }
        if (g_playerEntity.health < 0) {
            DSZ_EATWAIT = 0x3c;
            Effect_CreateBillboard(0, 0, 0x200,
                (void*)g_deadMoveValue, (void*)dsz_node(9)->world.t, 0);
            ENTITY->state = ZOMBIE_STATE_IDLE;
            ENTITY->ignore_player_flag = 1;
            ENTITY->action_behavior = 5;
            ENTITY->action_state = 0;
            ENTITY->action_behavior +=
                (((int)ENTITY->behavior_flags & ZOMBIE_FLAG_LAYING_DOWN) ? -5 : 0);
            g_playerEntity.animationId = 1;
            g_playerEntity.action_behavior = 200;
            g_playerEntity.attackDirection = 0;
            break;
        }
        {
            int third = 0;
            ATTACK_TIMER = (unsigned char)(ATTACK_TIMER - dsz2_struggle(&third));
            if (third == 0) {
                DSZ_COUNTER--;
                if (DSZ_COUNTER < 0) DSZ_COUNTER = 0;
            } else {
                DSZ_COUNTER = 10;
            }
        }
        if ((char)ATTACK_TIMER >= 0) {
            break;
        }
        if (ENTITY->attacking_direction < 2 && DSZ_COUNTER != 0) {
            // The counter (the third input within the last 10 updates): the
            // standing grab ends in directions 4 / 5 and the zombie dies.
            ENTITY->attacking_direction += 4;
            if (ENTITY->health >= 0) {
                ENTITY->health = -1;
                ENTITY->behavior_step |= 0x10;
                Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);    // 0x20b3864
            }
        }
        ENTITY->action_state = 4;
        // fall through
    case 4:
        {
            ENTITY->action_state = 5;
            ENTITY->animation_frame_id = 0;
            ENTITY->timing_control = 0;
            ENTITY->blend_counter = 0xf;
            const int women = (g_playerEntity.id == 1 || g_playerEntity.id == 3) ? 1 : 0;
            const int dir = ENTITY->attacking_direction < 6 ? ENTITY->attacking_direction : 0;
            ENTITY->action_ticks_counter = dsz_release_wait[women][dir];
            ENTITY->animationId = ENTITY->animationId + 1;
            ENTITY->hit_state = 0;
            dsz_move(dsz_attack_release_tbl[dir][0]);
            g_playerEntity.action_state = 4;
            g_playerEntity.attackAnim++;
            g_playerEntity.animation_frame_id = 0;
            g_playerEntity.unk_bf = 0;
            Rebirth_Play(dsz_attack_release_tbl[dir][1]);
            ENTITY->status_flags &= 0xF5;

            if ((ENTITY->behavior_flags & ZOMBIE_FLAG_LAYING_DOWN) == 0) {
                dsz_attack_release();
            } else if (women || ENTITY->attacking_direction == 3) {
                ENTITY->action_state = 8;
                dsz_attack_head_off();
            } else {
                ENTITY->action_state = 6;
                dsz_attack_head_bite();
            }
        }
        break;

    case 5:
        dsz_attack_release();
        break;
    case 6:
        dsz_attack_head_bite();
        break;
    case 7:
        dsz_attack_headless(true);
        break;
    case 8:
        dsz_attack_head_off();
        break;
    case 9:
        dsz_attack_headless(false);
        break;
    }
}

// ============================================================================
// dsz_chase_walk (0x201bce8). DS: no start move - move 2, the walk, from the
// first update, by root motion (mode 1); footsteps at 0xb / 0x23; a second
// step only for the fast flag 1; fixed timers 0x28 and 0x1c; +0xa2 reset at
// the walk's start; move_speed kept over 45 whatever the game; no add-speed
// at all.
// ============================================================================
static void dsz_chase_walk(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->move_speed_current = 0;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 2;
        dsz_move(2);
        // fall through
    case 1:
        if (dsz_root(1, 0x400, 5) != 0) {
            ENTITY->action_state = 2;
        }
        if (dsz_at(0xb)) dsz_footstep();
        if (dsz_at(0x23)) dsz_footstep();
        if (ZOMBIE_FAST(ENTITY) == 1) {
            dsz_root(1, 0x400, 5);
            if (dsz_at(0xb) || dsz_at(0x23)) dsz_snd(1);
        }
        break;

    case 2:
        ENTITY->move_speed_current = (unsigned short)ENTITY->move_speed;
        ENTITY->action_state = 3;
        ENTITY->timing_control = 0;
        ENTITY->animation_frame_id = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 3;
        dsz_move(2);
        ENTITY->action_ticks_counter = 0x28;
        ENTITY->next_turn_timer = 0;
        // fall through
    case 3:
        dsz_root(1, 0x400, 5);
        if (dsz_at(0xb)) dsz_footstep();
        if (dsz_at(0x23)) dsz_footstep();
        {
            const short ticks = (short)ENTITY->action_ticks_counter;
            ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
            if (ticks == 0) {
                ENTITY->next_turn_timer = 0x1c;
                ENTITY->action_ticks_counter =
                    (unsigned short)((short)ENTITY->next_turn_timer + (g_RandSeed & 0x7F));
            }
        }
        if (ZOMBIE_FAST(ENTITY) == 1) {
            dsz_root(1, 0x400, 5);
            if (dsz_at(0xb) || dsz_at(0x23)) dsz_snd(1);
        }
        ENTITY->move_speed_current = 45;
        if (ENTITY->move_speed > 45) {
            ENTITY->move_speed_current = ENTITY->move_speed;
        }
        if ((short)ENTITY->next_turn_timer != 0) {
            g_animFrameIdSave = 7;
            entity_update_wander_turn(*(unsigned short*)((char*)ENTITY + 0x17a),
                                      &ENTITY->dir_control_flags,
                                      (unsigned char*)((char*)ENTITY + 0x179),
                                      (unsigned short)(ENTITY->turn_speed * -2), 60);
            ENTITY->move_speed_current = 10;
            ENTITY->next_turn_timer = (unsigned short)((short)ENTITY->next_turn_timer - 1);
        }
        {
            const int distance = dsz2_player_distance();
            if (g_playerEntity.isBeingAttackedFlag != 0 && distance < 800) {
                ENTITY->ignore_player_flag = 1;
                ENTITY->action_state = 4;
                ENTITY->action_ticks_counter = 0x3c;
                ENTITY->animation_frame_id = 0;
                ENTITY->timing_control = 0;
                ENTITY->blend_counter = 3;
                ENTITY->move_speed_current = 0;
                ENTITY->animationId = 0;
                dsz_move(0);
            }
        }
        break;

    case 4:
        dsz_root(1, 0x400, 5);
        if (ZOMBIE_FAST(ENTITY) == 1) {
            dsz_root(1, 0x400, 5);
        }
        if (--ENTITY->action_ticks_counter == 0) {
            ENTITY->ignore_player_flag = 0;
            ENTITY->action_state = 0;
        }
        break;
    }
}

// ============================================================================
// dsz_slow_walk (0x201c164). DS: counter 315; move 1; sounds at 0x15
// (footstep) and 0x2d (drag); the step is root motion (mode 1); the
// add-speed after frame 15 is kept on top of it.
// ============================================================================
static void dsz_slow_walk(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->move_speed_current = 20;
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->action_ticks_counter = 0x13b;

        memcpy(&g_matrixScratch, (const void*)g_deadMoveValue, 32);
        g_svecScratch.x = 5000;
        g_svecScratch.y = 0;
        g_svecScratch.z = 0;
        RotMatrixY(ENTITY->angle + 8, &g_matrixScratch);
        ApplyMatrixSV(&g_matrixScratch, &g_svecScratch, &g_svecScratch);
        ENTITY->player_pos_x = (short)((short)ENTITY->scaMatrixData.localMatrix.t[0] + g_svecScratch.x);
        ENTITY->player_pos_z = (short)((short)ENTITY->scaMatrixData.localMatrix.t[2] + g_svecScratch.z);
        ENTITY->animationId = 1;
        dsz_move(1);
    }
    if (dsz_at(0x15)) dsz_footstep();
    if (dsz_at(0x2d)) dsz_snd(2);
    dsz_root(1, 0x400, 5);
    if (--ENTITY->action_ticks_counter == 0) {
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 2;
    }
    g_animFrameIdSave = 7;
    entity_update_wander_turn(*(unsigned short*)&((unsigned char*)&ENTITY->subpixel_pos_x)[2],
                     &ENTITY->dir_control_flags,
                     &((unsigned char*)&ENTITY->subpixel_pos_x)[1],
                     ENTITY->turn_speed, 60);
    if (ENTITY->animation_frame_id > 15) {
        dsz_add_speed(0);
    }
}
