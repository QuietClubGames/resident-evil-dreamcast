// ============================================================================
// RebirthCrow.inc - REBIRTH MODE: Deadly Silence's crow (DS 0x2029340-
// 0x202bb3c, update 0x202b8c8). Included at the end of Crow.cpp; every routine
// here is the DS twin of the PC routine of the same name, entered from
// crow_update while DSC is true. Research/DS_Rebirth/crow_diff.md lists each
// difference with the DS code.
//
// What the DS changes, in short:
//  - Its own moves (em0500, 21 of them; the code plays 0..12, the same
//    numbers as the PC's animations), one frame an update, every one looping
//    (0x2075738 mode 1) - a move's end is the 1 the loop returns.
//  - The whole flight is 450 LOWER in numbers: the set-up adds 450 to the
//    height and the hit record's point is 450 up, so the ground is 0 where the
//    PC's is -450, head height -2050 where the PC's is -2500, and so on.
//  - The room hit radius is 600 (the PC: 200).
//  - The distance to the player is the straight one (square root), not
//    |dx| + |dz|.
//  - No path finder: the glide and the climb steer every update.
//  - The climb ends in the approach (behaviour 8) on a random timer, the
//    approach in the level-out.
//  - Vertical speed tops out at 200 (the PC: over 500 back to 200).
//  - A crow over a hole in the floor (floor step under -2000) dies when hit
//    and bursts when killed; the dive becomes the dive attack there.
//  - The peck costs 6, the pecks of a hold 3 (no harder setting); the hold is
//    shaken off by the DS's weighted struggle (class 3).
//  - The held player plays the DS's own moves (0x8064, 0x806f) through the
//    DS's handler (RebirthCrow_PlayerHeld, 0x20295d8).
//
// DS body offsets against ours (the CR_ names of Crow.cpp):
//   +0x34 height CR_Y · +0x44 angle · +0x46 angle_z · +0x94 health ·
//   +0x96 hit_state · +0x98 blend_counter · +0x9a CR_FLOOR_STEP ·
//   +0xa0 death_timer · +0xa1 animationId · +0xa2 animation_frame_id ·
//   +0xa3 timing_control · +0xa6 move_speed_current · +0xa8
//   action_ticks_counter · +0xaa / +0xac CR_HOME_X / Z · +0x17c CR_TURN_RATE ·
//   +0x180 CR_TOUCH · +0x182 CR_FLOOR_LIMIT · +0x184 CR_CEIL_LIMIT ·
//   +0x186 CR_VY · +0x188 CR_DIST · +0x18a CR_COLL · +0x18c CR_STUCK ·
//   +0x18e CR_PHASE · +0x192 CR_SWERVE · +0x194 CR_SWERVE_LATCH ·
//   +0x196 CR_STRUGGLE · +0x19a CR_ALT_BIAS.
// ============================================================================

// The DS player's calls (RebirthPlayer.cpp).
bool Rebirth_PlayerDS(void);
int  Rebirth_Side(void);                                            // 0x20ad9a8: 1 the women
void Rebirth_Play(int move);                                        // 0x20adad0
int  Rebirth_StepRoot(unsigned int mode, int blendStep, unsigned int flags);   // 0x20adce4
void Rebirth_SetFrame(int f);

// Set by the DS crow's peck when it puts the player in the hold (state 6,
// frame id 5); RebirthCrow_PlayerHeld answers only while it is set.
bool g_rebirthCrowHold = false;

// 0x211c56c: the DS crow's hit record - the point 450 up, radius 600.
static const short dsc_sca_info[6] = {
    (short)0x8000, 0, -450, 0, 180, 600
};

// 0x211e31c row 3 {w0, w1, w2, divisor}: the crow's struggle weights.
static const unsigned char dsc_struggle_w[4] = { 4, 4, 4, 40 };

// DS node numbers of em0500 (em0500, obj1, obj10..obj13, obj2..obj9) as our
// joints: objK is part K - 1; node 0 is the crow itself.
static const signed char dsc_node_part[14] = { -1, 0, 9, 10, 11, 12, 1, 2, 3, 4, 5, 6, 7, 8 };

// 0x20559cc -> 0x20a0490: another animation number is another move, from its
// frame 0; the same number again is left alone. (The crow's numbers ARE its
// move numbers.)
static void dsc_anim(int n)
{
    if (ENTITY->animationId != (unsigned char)n) {
        ENTITY->animationId = (unsigned char)n;
        RebirthEnemy_Force(n);
    }
}

// 0x20b8110(n): the DS's sounds 0x58..0x5d are the PC's crow sounds 0..5, in
// order (death, caw, hurt, peck, take-off, flap) - matched use for use.
static void dsc_snd(int ds)
{
    Snd_em(ds - 0x58);
}

// 0x2029340(e, n): n feather puffs (0, 1 or 2) - the PC's, the second a
// quarter turn on.
static void dsc_feathers(int n)
{
    if (n == 0) return;
    crow_seed_effect_pos();
    Effect_CreateBillboard(0x1c, 0, ENTITY->angle,
                           &ENTITY->scaMatrixData.localMatrix, &g_playerPosScratch, 0);
    if (n > 1) {
        Effect_CreateBillboard(0x1c, 0, (short)(ENTITY->angle + 0x400),
                               &ENTITY->scaMatrixData.localMatrix, &g_playerPosScratch, 0);
    }
}

// 0x20ad804: the player can be caught - not being attacked, alive, in the
// control state, and the state flags (0x213bdcc + 0x44) & 0x1000900 clear.
// (As entities/RebirthZombie3.inc dsz_player_free; the two bytes at
// 0x2147cc0 + 0x542 / + 0x543 the DS also wants 0 are not mapped.)
static bool dsc_player_free(void)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return false;
    if (g_playerEntity.health < 0) return false;
    if (g_playerEntity.animationId != 1) return false;
    return (g_main_state_flags & 0x01000900) == 0;
}

// 0x20554f8(3): what the held player takes off the hold this update - 1,
// plus (c0 * w0 + c1 * w1 + c2 * w2) / divisor (at least 1 when the sum is
// not 0). c0 = 18 with a direction in the pad word, c1 = 10 with a button,
// c2 the touch screen's (Master of Knifing only: 0 here). The pad bits are
// taken as RebirthZombie2.inc dsz2_struggle takes them.
static int dsc_struggle(void)
{
    const int c0 = (((g_PlayerPadHeld >> 8) & 0xF0) != 0) ? 0x12 : 0;
    const int c1 = ((g_PlayerPadHeld & 0xF0) != 0) ? 10 : 0;
    int sum = (c0 * dsc_struggle_w[0] + c1 * dsc_struggle_w[1]) & 0xffff;
    if (sum != 0) {
        sum = (sum / dsc_struggle_w[3]) & 0xffff;
        if (sum == 0) sum = 1;
    }
    return (sum + 1) & 0xffff;
}

// The climb speed the DS works out in five places: (dist / 100 + 200) * 2600
// / dist, never over 200. (The PC: over 500 becomes 200.) The DS divides by
// the distance unguarded; a distance of 0 is skipped here as the PC port
// skips it.
static void dsc_exit_climb(void)
{
    const unsigned short dist = CR_DIST;
    if (dist == 0) return;
    CR_VY = (short)((((int)dist / 100) + 200) * 0xa28 / (int)dist);
    if (CR_VY > 200) {
        CR_VY = 200;
    }
}

// The peel-off the DS repeats three times: speed dist / 100 + 200, or 50 less
// on a coin; nose up; a half turn on a second coin; 100 up.
static void dsc_peel_off(void)
{
    ENTITY->move_speed_current =
        (unsigned short)((short)(CR_DIST / 100) + 200 - (short)((rand() & 1) * 0x32));
    ENTITY->angle_z = (short)0xff00;
    ENTITY->angle   = (short)(ENTITY->angle + (short)((rand() & 1) * 0x800));
    CR_Y -= 100;
}

// ============================================================================
// The four move helpers. All step with 0x2075738(1, 0x400): the move loops,
// and the 1 it returns at the wrap is the PC's "animation finished".
// ============================================================================

// 0x2029f30 (crow_anim_hold)
static void dsc_anim_hold(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state        = 1;
        ENTITY->animation_frame_id  = 0;
        ENTITY->timing_control      = 0;
        ENTITY->death_timer         = 0;
        ENTITY->blend_counter       = 3;
    } else if (ENTITY->action_state != 1) {
        return;
    }
    RebirthEnemy_Step(1, 0x400);
}

// 0x2029ebc (crow_anim_step)
static void dsc_anim_step(void)
{
    const char st = (char)ENTITY->action_state;
    if (st == 0) {
        ENTITY->action_state        = 1;
        ENTITY->animation_frame_id  = 0;
        ENTITY->timing_control      = 0;
        ENTITY->death_timer         = 0;
        ENTITY->blend_counter       = 3;
    } else if (st != 1) {
        if (st != 2) {
            return;
        }
        ENTITY->ignore_player_flag = 0;
        CR_BEH_W = 0;
        return;
    }
    ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)RebirthEnemy_Step(1, 0x400));
}

// 0x2029d78 (crow_anim_turn)
static void dsc_anim_turn(void)
{
    const char st = (char)ENTITY->action_state;
    if (st == 0) {
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->death_timer        = 0;
        ENTITY->blend_counter      = 3;
        ENTITY->action_state       = 1;
        ENTITY->action_ticks_counter = (unsigned short)(((rand() & 0x1f) * 2) + 0x50);
    } else if (st != 1) {
        if (st != 2) {
            return;
        }
        crow_set_state(1, 0, 0, 0);
        ENTITY->player_pos_x = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
        ENTITY->player_pos_z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
        return;
    }

    g_animFrameIdSave =
        (unsigned int)(int)(short)turn_toward_target(CROW_PLAYER_T, CR_TURN_RATE);

    const short ticks = (short)ENTITY->action_ticks_counter;
    ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
    if (ticks == 0 || (int)g_animFrameIdSave == 0) {
        ENTITY->action_state = 2;
    }
    RebirthEnemy_Step(1, 0x400);
    ENTITY->angle = (short)(ENTITY->angle + (short)g_animFrameIdSave);
}

// 0x2029acc (crow_anim_grab). DS: the struggle is 0x20554f8(3); the hold ends
// on the struggle OR on the distance (over 1500 straight and not lined up) in
// one test; the peck is a blood billboard of group 0 at (100, -2420, 0), one
// feather puff, 3 off the player's health (0x20ad71c - no harder setting in
// the main game) and sound 0x5b; hit_state is cleared at the release.
static void dsc_anim_grab(void)
{
    const char st = (char)ENTITY->action_state;
    if (st == 0) {
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->death_timer        = 0;
        ENTITY->blend_counter      = 3;
        ENTITY->action_state       = 1;
        CR_STRUGGLE                = 100;
    } else if (st != 1) {
        if (st != 2) {
            return;
        }
        dsc_peel_off();
        ENTITY->hit_state = 0;
        crow_set_state(1, 1, 6, 0);
        return;
    }

    RebirthEnemy_Step(1, 0x400);

    if (g_playerEntity.health < 0) {
        crow_set_state(1, 1, 12, 0);
        g_playerEntity.animationId     = 3;
        g_playerEntity.animFrameId     = 0;
        g_playerEntity.action_behavior = 200;
        g_playerEntity.action_state    = 0;
        return;
    }

    CR_STRUGGLE = (signed char)(CR_STRUGGLE - (char)dsc_struggle());

    if ((CR_STRUGGLE < 0 && g_playerEntity.action_state == 3)
        || (CR_DIST > 0x5dc && (short)turn_toward_target(CROW_PLAYER_T, 0x100) != 0)) {
        ENTITY->action_state        = 2;
        g_playerEntity.action_state = 4;
        return;
    }

    // A peck every 20 of the player's frames (the player's +0xa2).
    if (g_playerEntity.animation_frame_id % 0x14 == 0) {
        g_playerPosScratch.x = 100;
        g_playerPosScratch.y = -2420;
        g_playerPosScratch.z = 0;
        Effect_CreateBillboard(0, 0, 0x200,
                               &g_playerEntity.scaMatrixData.localMatrix,
                               &g_playerPosScratch, 0);
        dsc_feathers(1);
        g_playerEntity.health = (short)(g_playerEntity.health - 3);     // 0x20ad71c(id, 3)
        dsc_snd(0x5b);
    }
}

// ============================================================================
// The behaviours (table 0x211c59c).
// ============================================================================

// 0 - perched, 0x2029864 (through the thunk 0x202ae60). DS: one random number
// picks animation 0xb (bit 0 clear); else a second picks 0xc (bit 1 clear) or
// 2 with the caw. In rooms 0x1201 / 0x1206 (the terrace, stage 1 and 6) the
// caw is one of the DS's sounds 0x5e / 0x5f - not on our disc: the PC's caw
// plays there too.
static void dsc_beh_perch(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->death_timer        = 0;
        ENTITY->blend_counter      = 3;
        ENTITY->action_state       = 1;
        ENTITY->action_ticks_counter = (unsigned short)(((rand() & 0x1f) * 2) + 0x28);
        // falls into 1
    case 1: {
        const short ticks = (short)ENTITY->action_ticks_counter;
        ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
        if (ticks == 0 || g_playerEntity.health < 0) {
            ENTITY->action_state = 2;
        }
        return;
    }
    case 2:
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->death_timer        = 0;
        ENTITY->blend_counter      = 3;
        ENTITY->action_state       = 3;
        if ((rand() & 1) == 0) {
            dsc_anim(0xb);
        } else if ((rand() & 2) == 0) {
            dsc_anim(0xc);
        } else {
            dsc_anim(2);
            const unsigned short room = *(unsigned short*)&g_stageId;
            if (room == 0x1201 || room == 0x1206) {
                rand();             // the DS's coin between 0x5e and 0x5f
            }
            dsc_snd(0x59);
        }
        // falls into 3
    case 3:
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)RebirthEnemy_Step(1, 0x400));
        return;
    case 4:
        crow_set_state(1, 0, 0, 0);
        return;
    }
}

// 1 - wingbeat, 0x202ad40. DS: ends under -1050 (the PC: -1500), the strike
// run under -350 (-800).
static void dsc_beh_wingbeat(void)
{
    dsc_anim(1);
    ENTITY->move_speed_current = (unsigned short)(((rand() & 1) * 0x10) + 0x32);
    dsc_anim_step();
    RebirthEnemy_AddSpeed(0);
    CR_Y -= 30;
    if (ENTITY->animation_frame_id > 8) {
        CR_VY = (short)(ENTITY->animation_frame_id + 0x34);
        CR_Y += (int)CR_VY;
    }
    ENTITY->angle_z = (short)(ENTITY->angle_z + 0x15);

    if (ENTITY->ignore_player_flag == 0 || CR_Y > -1050) {
        ENTITY->angle_z = 0x100;
        crow_set_state(1, 1, 5, 0);
        if (CR_Y > -350) {
            crow_set_state(1, 1, 7, 0);
        }
    }
}

static void dsc_beh_dive_attack(void);

// 2 - dive, 0x202ac18. DS: over a hole in the floor (floor step under -2000)
// it is the dive attack instead; the ground is 0 (the PC: -450).
static void dsc_beh_dive(void)
{
    if (CR_FLOOR_STEP < -2000) {
        crow_set_state(1, 1, 7, 0);
        dsc_beh_dive_attack();
        return;
    }
    dsc_anim(4);
    dsc_anim_step();
    ENTITY->move_speed_current =
        (unsigned short)(200 - (unsigned short)ENTITY->animation_frame_id * 6);
    if ((short)ENTITY->move_speed_current > 0) {
        RebirthEnemy_AddSpeed(0);
    }
    CR_Y -= (int)CR_CEIL_LIMIT / 0x28;
    ENTITY->angle_z = (short)(ENTITY->angle_z - 6);

    if (ENTITY->ignore_player_flag == 0 || CR_Y > 0) {
        ENTITY->move_speed_current = 0;
        ENTITY->angle_z            = 0;
        CR_Y                       = 0;
        crow_set_state(1, 1, 3, 0);
        if (g_entity_bkp == 0) {
            crow_set_state(1, 1, 4, 0);
        }
        if (g_playerEntity.health < 0) {
            CR_BEH_W = 0;
        }
    }
}

// 3 - banking turn, 0x202ab1c. As the PC's.
static void dsc_beh_bank_turn(void)
{
    dsc_anim(3);
    const int r1 = rand();
    const int r2 = rand();
    CR_TURN_RATE = (short)(((r1 & 1) * 0x20) + 0x80 - ((r2 & 1) * 0x40));
    dsc_anim_turn();

    if (ENTITY->ignore_player_flag == 0) {
        crow_set_state(1, 1, 3, 0);
        if (g_entity_bkp == 0) {
            crow_set_state(1, 1, 4, 0);
        }
        if (g_playerEntity.health < 0) {
            CR_BEH_W = 0;
        }
    }
}

// 4 - strike run, 0x202aa48. DS: the climb speed tops at 200; two sounds at
// the hand-over, 0x5c (the take-off's) and 0x5a (the hurt cry's) - the PC
// plays the one.
static void dsc_beh_strike_run(void)
{
    dsc_anim(7);
    dsc_anim_step();
    ENTITY->angle_z = (short)(ENTITY->angle_z - 0x19);

    if (ENTITY->animation_frame_id > 8) {
        dsc_exit_climb();
        ENTITY->move_speed_current = (unsigned short)((CR_DIST / 100) + 200);
        ENTITY->angle_z = (short)0xff00;
        crow_set_state(1, 1, 6, 0);
        dsc_snd(0x5c);
        dsc_snd(0x5a);
    }
}

// 5 - descending glide, 0x202a81c. DS: steers every update (no path finder);
// speed tops at 200; the bound is -1050 less 1000 on a coin plus twice the
// bias; the scripted crow (flag 1) works out its climb speed here; the dive
// wants the floor step not negative as well; the peck from within 1600 at
// head height -2050.
static void dsc_beh_descend(void)
{
    dsc_anim(0);
    const short turn = (short)turn_toward_target(CROW_PLAYER_T, 0x10);
    ENTITY->angle = (short)(ENTITY->angle + (short)(turn * 2));

    if (CR_DIST < 2000 && ENTITY->animation_frame_id % 9 == 0) {
        dsc_snd(0x5d);
    }
    dsc_anim_hold();
    RebirthEnemy_AddSpeed(0);

    CR_VY = (short)(CR_VY + 1);
    if (CR_VY > 200) {
        CR_VY = 200;
    }
    CR_Y += (int)CR_VY;

    CR_CEIL_LIMIT = (short)(-1050 + ((rand() & 1) * -1000) + CR_ALT_BIAS * 2);

    if ((int)CR_CEIL_LIMIT < CR_Y || CR_Y > -1050) {
        crow_set_state(1, 1, 7, 0);
        if ((ENTITY->behavior_flags & 1) != 0) {
            dsc_exit_climb();
        }
        if (g_entity_bkp != 0 && (ENTITY->behavior_flags & 1) == 0 && CR_FLOOR_STEP >= 0) {
            crow_set_state(1, 1, 2, 0);
        }
    }
    if (CR_DIST < 0x640
        && (short)turn_toward_target(CROW_PLAYER_T, 0x100) == 0
        && (unsigned int)(-2050 - CR_Y) < 300) {
        crow_set_state(1, 1, 9, 0);
    }
}

// 6 - climb out, 0x202a658. DS: the bound is the bias less 4050, or 5050 on
// a coin; past it the crow goes to the APPROACH (8) with a random 0..63
// updates on its timer (the PC: straight to the level-out).
static void dsc_beh_ascend(void)
{
    dsc_anim(5);
    const short turn = (short)turn_toward_target(CROW_PLAYER_T, 0x10);
    ENTITY->angle = (short)(ENTITY->angle + (short)(turn * 2));

    if (CR_DIST < 2000 && ENTITY->animation_frame_id % 9 == 0) {
        dsc_snd(0x5d);
    }
    dsc_anim_hold();
    RebirthEnemy_AddSpeed(0);

    CR_VY = (short)(CR_VY + 1);
    if (CR_VY > 200) {
        CR_VY = 200;
    }
    CR_Y -= (int)CR_VY;

    CR_FLOOR_LIMIT = (short)(CR_ALT_BIAS - (((rand() & 1) * 1000) + 0xfd2));

    if (CR_Y < (int)CR_FLOOR_LIMIT) {
        crow_set_state(1, 1, 8, 0);
        ENTITY->action_ticks_counter = (unsigned short)(rand() & 0x3f);
    }
    if (CR_DIST < 0x640
        && (short)turn_toward_target(CROW_PLAYER_T, 0x100) == 0
        && (unsigned int)(-2050 - CR_Y) < 300) {
        crow_set_state(1, 1, 9, 0);
    }
}

// 7 - dive attack, 0x202a4b4. As the PC's but for the climb speed's top.
static void dsc_beh_dive_attack(void)
{
    dsc_anim(7);
    dsc_anim_step();
    ENTITY->move_speed_current =
        (unsigned short)((short)(CR_DIST / 100) + 200 - (short)((rand() & 1) * 0x32));
    RebirthEnemy_AddSpeed(0);
    ENTITY->angle_z = (short)(ENTITY->angle_z - 0x19);

    if (ENTITY->animation_frame_id > 0x12
        || (g_playerEntity.isBeingAttackedFlag & 1) != 0) {

        if ((g_playerEntity.isBeingAttackedFlag & 1) != 0
            && g_playerEntity.action_state == 4) {
            CR_Y -= 50;
            ENTITY->angle = (short)(ENTITY->angle + (short)((rand() & 1) * 0x800));
        }
        ENTITY->angle_z = (short)0xff00;
        crow_set_state(1, 1, 6, 0);

        if ((ENTITY->behavior_flags & 1) != 0) {
            dsc_exit_climb();
        }
    }
}

// 8 - approach, 0x202a3f0. DS: runs on the timer the climb gave it, then the
// level-out (the PC: past frame 8, the climb).
static void dsc_beh_approach(void)
{
    dsc_anim(5);
    entity_rotate_toward_target(CROW_PLAYER_T, 0x40);
    dsc_anim_hold();
    RebirthEnemy_AddSpeed(0);
    ENTITY->action_ticks_counter = (unsigned short)(ENTITY->action_ticks_counter - 1);
    if ((short)ENTITY->action_ticks_counter < 0) {
        crow_set_state(1, 1, 10, 0);
        if ((ENTITY->behavior_flags & 1) != 0) {
            dsc_exit_climb();
        }
    }
}

// 9 - peck, 0x202a18c. DS: the bite from within 1900 straight (the PC: 1500
// of |dx| + |dz|) with the player free to be caught (0x20ad804; no path
// test); it costs 6; the blood is group 0 at height -2520; the player goes
// to the DS's hold (g_rebirthCrowHold).
static void dsc_beh_peck(void)
{
    dsc_anim(8);
    entity_rotate_toward_target(CROW_PLAYER_T, 0x30);
    dsc_anim_step();

    if ((g_playerEntity.isBeingAttackedFlag & 1) != 0
        && g_playerEntity.action_state > 3) {
        crow_set_state(1, 1, 6, 0);
        dsc_peel_off();
    }

    if (ENTITY->action_state == 0) {
        ENTITY->angle_z = 0x100;
        crow_set_state(1, 1, 7, 0);
        dsc_feathers(1);

        if (CR_DIST < 0x76c
            && (short)turn_toward_target(CROW_PLAYER_T, 0x100) == 0) {
            CR_BEH_W = 9;
            if (dsc_player_free()) {
                g_playerEntity.health = (short)(g_playerEntity.health - 6);    // 0x20ad71c(id, 6)
                g_playerEntity.isBeingAttackedFlag = 1;
                g_playerEntity.animationId     = 6;
                g_playerEntity.animFrameId     = 5;
                g_playerEntity.action_behavior = 0;
                g_playerEntity.action_state    = 0;
                g_rebirthCrowHold = true;
                // 0x20abd88(0), the player's voice 0: the PC's cry here
                Play3DSnd(3, 0, 0,
                          (int)(intptr_t)&g_playerEntity.scaMatrixData.localMatrix.t[0]);

                crow_seed_effect_pos();
                g_playerPosScratch.y = -2520;
                Effect_CreateBillboard(0, 0, g_playerEntity.directionAngle,
                                       &g_playerEntity.scaMatrixData.localMatrix,
                                       &g_playerPosScratch, 0);
                ENTITY->hit_state = 1;
                ENTITY->angle_z   = 0;
                crow_set_state(1, 1, 0xb, 0);
            }
        }
    }
}

// 10 - level out, 0x202a0b0. DS: 25 up while the nose is level or down, 25
// down while it is up; the scripted crow works out its climb speed at the end.
static void dsc_beh_level_out(void)
{
    dsc_anim(5);
    dsc_anim_step();
    if (ENTITY->angle_z < 1) {
        CR_Y -= 25;
    } else {
        CR_Y += 25;
    }
    RebirthEnemy_AddSpeed(0);
    ENTITY->angle_z = (short)(ENTITY->angle_z + 0x19);

    if (ENTITY->ignore_player_flag == 0) {
        ENTITY->angle_z = 0x100;
        crow_set_state(1, 1, 5, 0);
        if ((ENTITY->behavior_flags & 1) != 0) {
            dsc_exit_climb();
        }
    }
}

// 11 - latched on, 0x202a024. As the PC's.
static void dsc_beh_grab(void)
{
    dsc_anim(8);
    entity_rotate_toward_target(CROW_PLAYER_T, 0x80);
    ENTITY->move_speed_current = 0x32;
    dsc_anim_grab();
    RebirthEnemy_AddSpeed((short)(((unsigned int)rand() & 1) * 0x800 + 0x400));
}

// 12 - victory circle, 0x2029f94. DS: down to -2550 (the PC: -3000).
static void dsc_beh_victory_descend(void)
{
    dsc_anim(0);
    entity_rotate_toward_target(CROW_PLAYER_T, 0x80);
    dsc_anim_hold();
    ENTITY->move_speed_current = 200;
    RebirthEnemy_AddSpeed(0);
    CR_VY = (short)(CR_VY + 1);
    CR_Y += (int)CR_VY;
    if (CR_Y > -2550) {
        crow_set_state(1, 1, 2, 0);
    }
}

// 13 - take off, 0x2029748 (through the thunk 0x2029f88). As the PC's.
static void dsc_beh_takeoff(void)
{
    const char st = (char)ENTITY->action_state;
    if (st == 0) {
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->death_timer        = 0;
        ENTITY->blend_counter      = 3;
        ENTITY->action_state       = 1;
        const int r1 = rand();
        const int r2 = rand();
        ENTITY->action_ticks_counter =
            (unsigned short)(((r1 & 1) * 3) + ((r2 & 1) * 8));
        ENTITY->ignore_player_flag = 1;
        ENTITY->behavior_flags |= 0x10;
    } else if (st != 1) {
        if (st != 2) {
            return;
        }
        crow_set_state(1, 1, 1, 0);
        dsc_snd(0x5c);
        dsc_feathers(2);
        return;
    }

    const short ticks = (short)ENTITY->action_ticks_counter;
    ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
    if (ticks == 0) {
        ENTITY->action_state = 2;
    }
}

// 0x202ae6c (crow_behavior_dispatch). DS: no path finder call - only the two
// turns kept in the scratch words (0x27e0010 / 0x27e0014), then the table.
static void dsc_behavior_dispatch(void)
{
    g_tempVar    = (void*)(int)(short)turn_toward_target(CROW_PLAYER_T, 0x100);
    g_entity_bkp = (unsigned int)(int)(short)turn_toward_target(CROW_PLAYER_T, 0x200);

    switch (ENTITY->action_behavior) {
    case 0:  dsc_beh_perch();           break;
    case 1:  dsc_beh_wingbeat();        break;
    case 2:  dsc_beh_dive();            break;
    case 3:  dsc_beh_bank_turn();       break;
    case 4:  dsc_beh_strike_run();      break;
    case 5:  dsc_beh_descend();         break;
    case 6:  dsc_beh_ascend();          break;
    case 7:  dsc_beh_dive_attack();     break;
    case 8:  dsc_beh_approach();        break;
    case 9:  dsc_beh_peck();            break;
    case 10: dsc_beh_level_out();       break;
    case 11: dsc_beh_grab();            break;
    case 12: dsc_beh_victory_descend(); break;
    case 13: dsc_beh_takeoff();         break;
    default: break;
    }
}

// ============================================================================
// dsc_state_init - 0x202b674 (crow_state_init). DS: the extras cleared; the
// animation number 0xff then 2 (move 2, posed once, no blend); health
// ((r & 7) + (r & 7) + (r & 7) + 5) * 2 from three random numbers; the hit
// record 0x211c56c; and 450 added to the height the room gave. The player's
// hold handler goes in the state-6 table ([5] of 0x213aee4) - ours is called
// from the PC's routine of that slot (RebirthCrow_PlayerHeld).
// Kept from ours: the ground shadow's quad (the DS engine has its own,
// +0x54, sized 1.0 here).
// ============================================================================
static void dsc_state_init(void)
{
    crow_set_state(1, 0, 0, 0);
    memset((char*)ENTITY + 0x16C, 0, 0x20);         // 0x2106070(0, e + 0x17c, 0x20)
    ENTITY->blend_counter          = 0;
    ENTITY->animationId            = 0xff;
    dsc_anim(2);
    ResetJointTransforms();
    RebirthEnemy_Step(1, 0x1000);
    ENTITY->scaMatrixData.field_00 = 0;
    CR_UNK_C1                      = 0;
    ENTITY->action_ticks_counter   = 0;
    ENTITY->death_timer            = 0;
    ENTITY->hit_state              = 0;
    ENTITY->collisionFlags |= 4;

    {
        const unsigned short ra = (unsigned short)rand();
        const unsigned short rb = (unsigned short)rand();
        const unsigned short rc = (unsigned short)rand();
        ENTITY->health = (short)(((ra & 7) + (rb & 7) + 5 + (rc & 7)) * 2);
    }

    if ((ENTITY->behavior_flags & 0x10) != 0) {
        CR_VY = 200;
        ENTITY->move_speed_current = (unsigned short)(((rand() & 1) << 4) + 0x32);
        ENTITY->angle_z            = 0x100;
        crow_set_state(1, 1, 5, 0);
        dsc_anim(0);
    }
    if ((ENTITY->behavior_flags & 2) != 0) {
        crow_set_state(8, 0, 0, 0);
        dsc_anim(0);
    }

    CR_STUCK        = 0;
    CR_PHASE        = 100;
    CR_SWERVE_LATCH = 0;
    CR_ALT_BIAS     = 0;
    if ((ENTITY->behavior_flags & 1) != 0) {
        ENTITY->health = 0;
        CR_ALT_BIAS    = -400;
    }

    g_svecScratch.x = 0;
    g_svecScratch.y = 0;
    g_svecScratch.z = 0;
    g_animFrameIdSave = 0x808080;
    FUN_004565f0(&g_svecScratch, (SVECTOR*)&ENTITY->pushVelocity, 200, 200);

    ENTITY->Sca_info = (unsigned int)(uintptr_t)dsc_sca_info;
    CR_Y += 0x1c2;
}

// ============================================================================
// dsc_state_run - 0x202b238 (crow_state_run). DS:
//  - touching the player counts while the player is free to be caught
//    (0x20ad804), and the ram needs only the speed (no facing test);
//  - against the room for over 30 updates, again with the player free: the
//    ram, or a turn toward the player AND the swerve;
//  - the distance is the straight one;
//  - the take-off cue is the player's state word 0x140301 only;
//  - the status bits by height: above -1050 "seen" (0x20) within 5000; down
//    to -3050 "aligned" (0x40) and "alert" (0x80) within 2000; down to -4550
//    "alert" within 5000.
// ============================================================================
static void dsc_state_run(void)
{
    const unsigned char bflags = ENTITY->behavior_flags;
    if ((bflags & 0x80) != 0) {
        return;
    }

    if ((bflags & 0x10) != 0) {
        if (CR_TOUCH != 0 && dsc_player_free() && ENTITY->action_behavior != 9) {
            if ((bflags & 1) != 0) {
                if ((unsigned int)(-2050 - CR_Y) > 300) {
                    CR_Y = -2050;
                }
                crow_set_state(1, 1, 9, 0);
                return;
            }
            if ((short)ENTITY->move_speed_current > 300) {
                crow_set_state(2, 0, 0, 0);
                g_playerEntity.isBeingAttackedFlag = 1;
                g_playerEntity.action_behavior     = 100;
                return;
            }
        }

        if (CR_COLL != 0) {
            CR_STUCK = (unsigned short)(CR_STUCK + 1);
            if (CR_STUCK > 5 && (ENTITY->behavior_flags & 1) != 0) {
                ENTITY->angle = (short)(ENTITY->angle
                                        + (short)turn_toward_target(CROW_PLAYER_T, 0x40));
            }
            if (CR_STUCK > 0x1e && dsc_player_free()) {
                CR_STUCK = 0;
                if ((short)ENTITY->move_speed_current > 300
                    && dsc_player_free()
                    && (ENTITY->behavior_flags & 1) == 0) {
                    crow_set_state(2, 0, 0, 0);
                    return;
                }
                ENTITY->angle = (short)(ENTITY->angle
                                        + (short)turn_toward_target(CROW_PLAYER_T, 0x40));
                g_playerPosScratch.x = g_playerEntity.scaMatrixData.localMatrix.t[0];
                g_playerPosScratch.y = g_playerEntity.scaMatrixData.localMatrix.t[1];
                g_playerPosScratch.z = g_playerEntity.scaMatrixData.localMatrix.t[2];
                g_animFrameIdSave = 4;
                // 0x20d9a28: read against entity_swerve_around_obstacle - the same
                ENTITY->angle = (short)(ENTITY->angle
                    + entity_swerve_around_obstacle(0x40, (char)(CR_COLL & 0xff),
                                                    &CR_SWERVE, &CR_SWERVE_LATCH));
            }
        }

        if (g_playerEntity.isBeingAttackedFlag != 0) {
            ENTITY->angle = (short)(ENTITY->angle
                                    + (short)turn_toward_target(CROW_PLAYER_T, 0x40));
            if (g_playerEntity.action_state > 3) {
                ENTITY->angle = (short)(ENTITY->angle
                    + ((short)turn_toward_target(CROW_PLAYER_T, 0x80) == 0 ? 1 : 0));
            }
            if (g_playerEntity.health < 0 && g_playerEntity.action_behavior == 200
                && ENTITY->action_behavior == 9) {
                crow_set_state(1, 1, 6, 0);
            }
        }
    }

    {
        const int dz = g_playerEntity.scaMatrixData.localMatrix.t[2]
                       - ENTITY->scaMatrixData.localMatrix.t[2];
        const int dx = g_playerEntity.scaMatrixData.localMatrix.t[0]
                       - ENTITY->scaMatrixData.localMatrix.t[0];
        CR_DIST = (unsigned short)SquareRoot0(dx * dx + dz * dz);
    }

    bool dispatch = true;
    if (ENTITY->ignore_player_flag == 0) {
        const unsigned int playerState = *(unsigned int*)((char*)&g_playerEntity + 0x84);
        if (playerState == 0x140301 && (ENTITY->behavior_flags & 0x10) == 0) {
            ENTITY->angle = (short)(ENTITY->angle + (short)((rand() & 1) * 0x40));
            crow_set_state(1, 1, 13, 0);
        }
    } else if (ENTITY->ignore_player_flag != 1) {
        dispatch = false;
    }
    if (dispatch) {
        dsc_behavior_dispatch();
    }

    ENTITY->status_flags &= 0x1f;
    if (CR_Y > -1050) {
        if (CR_DIST < 5000) {
            ENTITY->status_flags |= 0x20;
        }
    } else if (CR_Y > -3050) {
        ENTITY->status_flags |= 0x40;
        if (CR_DIST < 2000) {
            ENTITY->status_flags |= 0x80;
        }
    } else if (CR_Y > -4550 && CR_DIST < 5000) {
        ENTITY->status_flags |= 0x80;
    }
}

// ============================================================================
// dsc_state_recoil - 0x202b10c (crow_state_recoil). DS: over a hole in the
// floor (floor step under -2000) the hit crow simply dies; the ground is 0.
// ============================================================================
static void dsc_state_recoil(void)
{
    if (CR_FLOOR_STEP < -2000) {
        ENTITY->move_speed_current = 0;
        crow_set_state(3, 0, 0, 0);
        return;
    }
    if (ENTITY->action_behavior == 0) {
        dsc_anim(6);
        dsc_anim_hold();
        ENTITY->move_speed_current = 200;
        CR_Y += 200;
        if (CR_TOUCH != 0) {
            RebirthEnemy_AddSpeed(0x800);
        }
        if (ENTITY->animation_frame_id == 1) {
            dsc_snd(0x5a);
            dsc_feathers(2);
        }
        if (CR_Y > 0) {
            CR_BEH_W = 1;
            CR_Y     = 0;
        }
    } else if (ENTITY->action_behavior == 1) {
        dsc_anim(9);
        dsc_anim_step();
        if (ENTITY->action_state == 0) {
            crow_set_state(1, 1, 3, 0);
            ENTITY->hit_state = 0;
            ENTITY->status_flags &= 0x1f;
            entity_check_visual_range(5000);
        }
    }
}

// ============================================================================
// dsc_state_death - 0x202aec8 (crow_state_death). DS:
//  - 0: over a hole (floor step under -2000) straight to the burst; else it
//    lands where its height passes the floor step turned over (-step), with
//    status bits 0x0a, the height 0, and the death sound again;
//  - 2, the burst: two blood billboards (type 0, group 0) at DS nodes 1 and
//    2 (the body, part 0, and part 9), no sound, and the status byte cleared
//    before the two "dead" bits. (The PC: an effect on every joint and the
//    sound.)
// The landed crow's shadow is 0x20555b4 on the DS; ours keeps the PC's
// yellow quad (as the DS zombie's corpse does).
// ============================================================================
static void dsc_state_death(void)
{
    const short step = CR_FLOOR_STEP;

    switch (ENTITY->action_behavior) {
    case 0:
        Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);        // 0x20b3864
        dsc_anim(6);
        if ((ENTITY->hit_state & 1) == 0) {
            ENTITY->move_speed_current = 200;
            const short turn = (short)turn_toward_target(CROW_PLAYER_T, 0x400);
            RebirthEnemy_AddSpeed((turn == 0) ? 0x800 : 0);
        }
        dsc_anim_hold();
        CR_Y += 200;
        ENTITY->angle_z = (short)(ENTITY->angle_z + 0x80);

        if (ENTITY->animation_frame_id == 1) {
            dsc_snd(0x58);
            dsc_feathers(2);
        }
        if (step < -2000) {
            CR_BEH_W = 2;
        } else if (-(int)CR_FLOOR_STEP < CR_Y) {
            ENTITY->status_flags |= 0x0a;
            CR_BEH_W = 1;
            CR_Y     = 0;
            ENTITY->angle_z = 0;
            dsc_snd(0x58);
            BillboardSetColor(&ENTITY->pushVelocity, 1, 2, 0xffff50);
            BillboardAdjSize(&ENTITY->pushVelocity, -100, -100);    // 0x20914e4
        }
        break;

    case 1:
        dsc_anim(10);
        dsc_anim_step();
        BillboardAdjSize(&ENTITY->pushVelocity, 6, 6);
        if (ENTITY->action_state == 0) {
            CR_BEH_W = 4;
        }
        break;

    case 2: {
        JointStruct* const joints = ENTITY->jointsStructs;
        g_playerPosScratch.x = 0;
        g_playerPosScratch.y = 0;
        g_playerPosScratch.z = 0;
        Effect_CreateBillboard(0, 0, 0, &joints[dsc_node_part[1]].world, &g_playerPosScratch, 0);
        Effect_CreateBillboard(0, 0, 0, &joints[dsc_node_part[2]].world, &g_playerPosScratch, 0);
        ENTITY->status_flags = 0;
        CR_BEH_W = 4;
    }
        // falls into 4 (3 does nothing)
    case 4:
        ENTITY->status_flags |= 2;
        ENTITY->status_flags |= 8;
        break;

    default:
        break;
    }
}

// 0x20293cc (crow_scd_fly_to_target). DS: blend 7; one random number for
// the flap sound (bits 0 and 1 both set); the climb while above -1050.
static void dsc_scd_fly_to_target(void)
{
    const char st = (char)ENTITY->action_state;
    if (st == 0) {
        dsc_anim(5);
        ENTITY->move_speed_current = 200;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->blend_counter      = 7;
        ENTITY->action_state       = (unsigned char)(ENTITY->action_state + 1);
        dsc_snd(0x5c);
    } else if (st != 1) {
        if (st != 2) {
            return;
        }
        CR_BEH_W = 0;
        return;
    }

    {
        const int r = rand();
        if ((r & 1) != 0 && (r & 2) != 0 && ENTITY->animation_frame_id % 9 == 0) {
            dsc_snd(0x5d);
        }
    }

    g_playerPosScratch.x = (int)CR_HOME_X;
    g_playerPosScratch.z = (int)CR_HOME_Z;
    g_playerPosScratch.y = 0;
    entity_rotate_toward_target(&g_playerPosScratch, 0x40);

    RebirthEnemy_Step(1, 0x200);

    ENTITY->move_speed_current = (unsigned short)(ENTITY->move_speed_current + 1);
    if ((short)ENTITY->move_speed_current > 400) {
        ENTITY->move_speed_current = 200;
    }
    RebirthEnemy_AddSpeed(0);
    if (CR_Y > -1050) {
        CR_Y -= 500;
    }

    const int dz = ENTITY->scaMatrixData.localMatrix.t[2] - (int)CR_HOME_Z;
    const int dx = ENTITY->scaMatrixData.localMatrix.t[0] - (int)CR_HOME_X;
    if (SquareRoot0(dx * dx + dz * dz) < 0x96) {
        ENTITY->action_state = (unsigned char)(ENTITY->action_state + 1);
    }
}

// 0x202954c (crow_state_scd). DS: a fourth command, 3 - back to the set-up
// with behaviour flags 0x10 (1 leaves 0x11).
static void dsc_state_scd(void)
{
    if ((ENTITY->behavior_flags & 0x80) != 0) {
        return;
    }
    switch (ENTITY->action_behavior) {
    case 0:
    case 2:
        dsc_scd_fly_to_target();
        break;
    case 1:
        crow_set_state(0, 0, 0, 0);
        ENTITY->behavior_flags = 0x11;
        break;
    case 3:
        crow_set_state(0, 0, 0, 0);
        ENTITY->behavior_flags = 0x10;
        break;
    }
    ENTITY->status_flags &= 0x1f;
}

// ============================================================================
// dsc_update - 0x202b8c8 (crow_update). DS:
//  - the state table 0x211c578 has entries 0-3 and 8 only (4-7 are empty);
//  - the height limits are left alone once the crow is dying (state 3);
//  - the shadow shows unless the floor step is under -2000, and in three
//    places it is hidden by room: on the terrace (rooms 0x1201 / 0x1206)
//    with x under 0x5a01 and z under 0x5c01; in rooms 0x201 / 0x206 inside
//    x 0xe00-0x7700, z 0xf00-0x3400 and in rooms 0x101 / 0x106 inside
//    x 0x1600-0x3600, z 0x2300-0x3400 - and in those two the floor step
//    becomes -2999 (a hole: the crow there dies in the air and bursts).
// The gate is ours (g_message_flags & 4; the DS's 0x205587c also lets a crow
// still in state 0 through). The shadow is drawn from here as the PC's is;
// the DS engine draws its own from the flag at +0x82 - whether it also leaves
// a perched crow's out, as the PC does, was not read (GUESS: it shows).
// ============================================================================
static void dsc_update(void)
{
    if ((g_message_flags & 4) != 0) {
        switch (ENTITY->state) {
        case 0: dsc_state_init();   break;
        case 1: dsc_state_run();    break;
        case 2: dsc_state_recoil(); break;
        case 3: dsc_state_death();  break;
        case 8: dsc_state_scd();    break;
        default: break;
        }

        SetEntityScaHitData(ENTITY);
        CR_TOUCH = (short)(unsigned char)ResolveEntityScaCollision(
            (Entity*)&g_playerEntity, ENTITY);
        HandleEnemyPlayerCollisions();
        CR_COLL = (unsigned short)check_room_collision(
            (VECTOR*)&ENTITY->scaMatrixData.localMatrix.t[0],
            *(short*)((char*)(uintptr_t)ENTITY->Sca_info + 10));
        CR_FLOOR_STEP = (short)g_animFrameIdSave;
    }

    ENTITY->has_enter_switch_zone = (unsigned char)is_entity_in_switch_zone(
        (VECTOR*)&ENTITY->scaMatrixData.localMatrix.t[0], g_CurrentRdtDataTypePtr);

    if (ENTITY->state != 3) {
        if (CR_Y > 0) {
            CR_VY = 200;
            CR_Y  = -100;
            crow_set_state(1, 1, 7, 0);
        }
        if (CR_Y < -30000) {
            CR_VY = 200;
            CR_Y  = -29000;
            crow_set_state(1, 1, 10, 0);
        }
    }

    g_collPushDepthZHi = (CR_Y >> 4) + 400;
    if (g_collPushDepthZHi < 0) {
        g_collPushDepthZHi = 50;
    }
    BillboardSetSize(&ENTITY->pushVelocity, (short)g_collPushDepthZHi,
                     (short)g_collPushDepthZHi);

    bool shadow = !(CR_FLOOR_STEP < -2000);
    {
        const unsigned short room = *(unsigned short*)&g_stageId;
        const int x = ENTITY->scaMatrixData.localMatrix.t[0];
        const int z = ENTITY->scaMatrixData.localMatrix.t[2];
        if (room == 0x1201 || room == 0x1206) {
            if (x < 0x5a01 && z < 0x5c01) {
                shadow = false;
            }
        } else if (room == 0x201 || room == 0x206) {
            if (x > 0xdff && x < 0x7701 && z > 0xeff && z < 0x3401) {
                shadow = false;
                CR_FLOOR_STEP = -2999;
            }
        } else if (room == 0x101 || room == 0x106) {
            if (x >= 0x1600 && x <= 0x3600 && z >= 0x2300 && z <= 0x3400) {
                shadow = false;
                CR_FLOOR_STEP = -2999;
            }
        }
    }

    if (shadow && ENTITY->has_enter_switch_zone != 0) {
        entity_add_fade_sprite((VECTOR*)&ENTITY->scaMatrixData.localMatrix.t[0],
                               (short*)&ENTITY->pushVelocity, 0, ENTITY->angle);
    }
}

// ============================================================================
// RebirthCrow_PlayerHeld - 0x20295d8, the handler the DS crow's set-up puts
// in the player's state-6 table ([5] of 0x213aee4): the player with a crow
// on them. Called at the top of the PC's routine of that slot
// (player_anim_multi_attack, PlayerAnimations.cpp); false: not a DS crow's
// hold, the PC's runs.
//   0 / 1: the DS move 0x8064 with its root motion on x and z (0x20adce4
//          flags 5), to past frame 0x1d;
//   2 / 3: the same move on, and at each end back to frame 0xf (the women)
//          or 0xe (the men) - the flailing loop the crow's pecks count on;
//   4 / 5: (the crow lets go: it writes 4) the move 0x806f to its end, then
//          the control state with the attacked flag cleared.
// Unlike the PC's it never touches the weapon joint.
// ============================================================================
bool RebirthCrow_PlayerHeld(void)
{
    if (!g_rebirthCrowHold || !Rebirth_PlayerDS()) return false;
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf             = 0;
        g_playerEntity.attackAnim         = 0;
        g_playerEntity.action_state       = 1;
        g_playerEntity.unk_8c             = 3;
        g_playerEntity.move_speed_current = 0;
        Rebirth_Play(0x8064);
        // falls into 1
    case 1:
        Rebirth_StepRoot(0, 0x400, 5);
        if (g_playerEntity.animation_frame_id > 0x1d) {
            g_playerEntity.action_state = 2;
        }
        return true;
    case 2:
        g_playerEntity.attackAnim   = 1;
        g_playerEntity.action_state = 3;
        g_playerEntity.unk_bf       = 0;
        // falls into 3
    case 3:
        if (Rebirth_StepRoot(0, 0x400, 5) != 0) {
            const int f = (Rebirth_Side() != 0) ? 0xf : 0xe;
            g_playerEntity.animation_frame_id = (unsigned char)f;
            Rebirth_SetFrame(f);
        }
        return true;
    case 4:
        g_playerEntity.attackAnim         = 2;
        g_playerEntity.action_state       = 5;
        g_playerEntity.unk_bf             = 0;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_8c             = 3;
        Rebirth_Play(0x806f);
        // falls into 5
    case 5:
        if (Rebirth_StepRoot(0, 0x400, 5) != 0) {
            g_playerEntity.animationId         = 1;
            g_playerEntity.animFrameId         = 0;
            g_playerEntity.action_behavior     = 0;
            g_playerEntity.action_state        = 0;
            g_playerEntity.isBeingAttackedFlag = 0;
            g_rebirthCrowHold = false;
        }
        return true;
    default:
        return true;
    }
}
