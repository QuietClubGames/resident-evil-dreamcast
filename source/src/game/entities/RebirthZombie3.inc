// ============================================================================
// RebirthZombie3.inc - REBIRTH MODE: Deadly Silence's zombie, the routines of
// DS 0x201c358-0x201e2d0 (idle, the two walk deciders, die, damaged, the three
// chase tests, the state check, the update, the set-up and the SCD actions).
// Included at the end of Zombie.cpp. Each routine is our PC routine with every
// difference of Research/DS_Rebirth/zombie_diff_3.md put in, re-read against
// Research/DS_Master_of_Knife/zombie_2018000.c.
//
// Left out everywhere here: Master of Knifing's branches (0x213ad48 + 4 != 0;
// that mode has its own enemies, KnifeFight.cpp).
// ============================================================================

// 0x211bff0: the first move by behaviour (after 12-15 were turned into 0 / 1 /
// 0 / 0). The DS writes this one value to +0xa1 AND as the move, so after the
// set-up animationId holds a DS move number (8 lying, 20 eating, 17 Forest's).
static const unsigned char dsz_init_move_tbl[16] = {
    0, 0, 8, 8, 0, 12, 8, 20, 0, 0, 8, 17, 11, 6, 20, 11
};

// 0x211c1e8: the Sca record of a zombie lying in behaviour 11. The DS's second
// short is 200 (the Director's Cut's, zombie_sca_info_lying, has 1000).
static const short dsz_sca_info_lying[8] = {
    (short)0x8001, 200, (short)0xfa06, 0x0000, 0x05fa, 1000, 0x0000, 0x0000
};

// 0x20ad804: may a zombie start walking at the player? The player not held
// (+0x96), alive (+0x94 >= 0), in its control state (+0x90 == 1), and main
// state flags (0x213bdcc + 0x44) & 0x1000900 clear.
// Not mapped: the DS also wants two bytes at 0x2147cc0 + 0x542 / + 0x543 to be
// 0 - what they are was not found, so that test is not here.
static bool dsz_player_free(void)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return false;
    if (g_playerEntity.health < 0) return false;
    if (g_playerEntity.animationId != 1) return false;
    return (g_main_state_flags & 0x01000900) == 0;
}

// 0x201d45c: the test the three chase routines share.
static bool dsz_can_attack(short halfAngle, short distance)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return false;
    // 0x20d98fc - the DS's own view test, not the PC's wedge of two edges and
    // |dx| + |dz|: the turn to the player within the half angle either side,
    // and the straight distance (the square root, as a short) within the
    // limit. Seen on the DS running: a grab from 919 straight (849 + 353).
    {
        const int dx = g_playerEntity.scaMatrixData.localMatrix.t[0] - ENTITY->scaMatrixData.localMatrix.t[0];
        const int dz = g_playerEntity.scaMatrixData.localMatrix.t[2] - ENTITY->scaMatrixData.localMatrix.t[2];
        const int toward = getAngleTowardsTarget(g_playerEntity.scaMatrixData.localMatrix.t[0],
                                                 g_playerEntity.scaMatrixData.localMatrix.t[2]);
        if (halfAngle * 2 < ((toward - ENTITY->angle + halfAngle) & 0xfff)) return false;
        if ((short)SquareRoot0(dx * dx + dz * dz) > distance) return false;
    }
    return !check_line_of_sight((VECTOR*)&g_playerEntity.scaMatrixData.localMatrix.t);
}

static void dsz_begin_attack(void)
{
    ENTITY->angle = getAngleTowardsTarget(
        g_playerEntity.scaMatrixData.localMatrix.t[0],
        g_playerEntity.scaMatrixData.localMatrix.t[2]);
    ENTITY->state = ZOMBIE_STATE_ATTACK;
    ENTITY->ignore_player_flag = 0;
    ENTITY->action_state = 0;
    dsz_attack();
}

// ----------------------------------------------------------------------------
// dsz_idle - 0x201c358 (zombie_idle). Move 0 beside animation 0; the counters
// are fixed (100 / 12 / 12 / 8 / 12 / 8) where the PC's are random; the turn
// starts with blend 7 and its first leg steps with blend 0x200.
// ----------------------------------------------------------------------------
static void dsz_idle(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->action_ticks_counter = 100;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 0;
        dsz_move(0);
        // falls into 1
    case 1:
        dsz_joint(1, 0x400);
        if (--ENTITY->action_ticks_counter == 0) {
            ENTITY->action_behavior = 1;
            ENTITY->action_state = 0;
        }
        break;
    case 2:
        ENTITY->action_state = 3;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 7;
        ENTITY->action_ticks_counter = 0xc;
        ENTITY->animationId = 0;
        dsz_move(0);
        // falls into 3
    case 3:
        dsz_joint(1, 0x200);
        if (zombie_tick_expired()) {
            ENTITY->action_state = 4;
            ENTITY->action_ticks_counter = 0xc;
        }
        ENTITY->angle = ENTITY->angle + 0xc;
        break;
    case 4:
        dsz_joint(1, 0x400);
        if (zombie_tick_expired()) {
            ENTITY->action_state = 5;
            ENTITY->action_ticks_counter = 8;
        }
        ENTITY->angle = ENTITY->angle - 0x18;
        break;
    case 5:
        dsz_joint(1, 0x400);
        if (zombie_tick_expired()) {
            ENTITY->action_state = 6;
            ENTITY->action_ticks_counter = 0xc;
        }
        ENTITY->angle = ENTITY->angle - 0x20;
        break;
    case 6:
        dsz_joint(1, 0x400);
        if (zombie_tick_expired()) {
            ENTITY->action_state = 7;
            ENTITY->action_ticks_counter = 8;
        }
        ENTITY->angle = ENTITY->angle + 0x18;
        break;
    case 7:
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 0;
        break;
    }
}

// ----------------------------------------------------------------------------
// dsz_walk2 - 0x201c528 (zombie_walk2). The hand-over to the walk asks
// 0x20ad804 (dsz_player_free) where the PC asks only that the player is not
// held; the "player is being eaten" block waits for the +0x19a countdown (set
// to 0x3c by the attack when the player dies in the hold).
// ----------------------------------------------------------------------------
static void dsz_walk2(void)
{
    g_playerPosScratch.x = (int)ENTITY->player_pos_x;
    g_playerPosScratch.y = 0;
    g_playerPosScratch.z = (int)ENTITY->player_pos_z;

    g_animFrameIdSave = 6;
    g_tempVar = (void*)(unsigned int)ENTITY->action_behavior;

    if (*(unsigned short*)&ENTITY->is_moving == 0) {
        unsigned int result = entity_pathfind_update();
        g_entity_bkp = result;
        if ((result & 0xFE) == 0) {
            ENTITY->is_moving &= 0xFE;
            *(unsigned short*)&ENTITY->is_moving |= (unsigned short)(g_entity_bkp & 1);
        }
    }

    if (ENTITY->action_behavior != 0 && ENTITY->action_behavior != 1) {
        g_animFrameIdSave = 7;
        entity_update_wander_turn(*(unsigned short*)((char*)ENTITY + 0x17a),
                         &ENTITY->dir_control_flags,
                         (unsigned char*)((char*)ENTITY + 0x179),
                         ENTITY->turn_speed, 60);
    }

    if ((ENTITY->action_speed & 0x80) != 0) {
        ENTITY->state              = ZOMBIE_STATE_IDLE;
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior    = 7;
        ENTITY->action_state       = 0;
        return;
    }

    if (g_playerDisplacement < 3000
        && (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x400) != 0)
    {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 3;
        ENTITY->action_state = 0;
        return;
    }

    if ((ENTITY->collisionFlags & 8) != 0 && g_playerDisplacement < 2000
        && (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x200) == 0)
    {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 6;
        ENTITY->action_state = 0;
        if (g_playerEntity.isBeingAttackedFlag != 0) {
            ENTITY->action_state = 2;
        }
        return;
    }

    if (*(unsigned short*)&ENTITY->is_moving != 0 && dsz_player_free()) {
        if (g_tempVar != (void*)2) {
            ENTITY->action_state = 0;
            ENTITY->blend_counter = 3;
        }
        ENTITY->action_behavior = 2;
        ENTITY->ignore_player_flag = 0;
    }

    // The countdown runs only while the player is being eaten.
    if ((g_playerEntity.isBeingAttackedFlag & 0x80) != 0 && --DSZ_EATWAIT == 0) {
        if ((g_entity_bkp & 1) != 0) {
            if (g_tempVar != (void*)2) {
                ENTITY->action_state = 0;
                ENTITY->blend_counter = 3;
            }
            ENTITY->action_behavior = 2;
            ENTITY->ignore_player_flag = 0;
        }
        if ((ENTITY->collisionFlags & 8) == 0 && g_playerDisplacement < 0x4b0
            && (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x2c8) == 0)
        {
            ENTITY->ignore_player_flag = 1;
            ENTITY->action_behavior = 4;
            ENTITY->action_state = 0;
        }
    }
}

// ----------------------------------------------------------------------------
// dsz_walk1 - 0x201c9c8 (zombie_walk1). As dsz_walk2: dsz_player_free and the
// +0x19a countdown. The running zombie's wander turn is doubled (ours already).
// A DS oddity kept: the entry behaviour is saved at 0x27e0008 (our
// g_collPushDepthZLo) and the first "was it 2" test reads it, but the second
// reads 0x27e0010 - our g_tempVar, what the room collision last left there.
// ----------------------------------------------------------------------------
static void dsz_walk1(void)
{
    g_playerPosScratch.x = (int)ENTITY->player_pos_x;
    g_playerPosScratch.y = 0;
    g_playerPosScratch.z = (int)ENTITY->player_pos_z;
    g_animFrameIdSave = 6;
    g_collPushDepthZLo = (int)ENTITY->action_behavior;

    if (*(unsigned short*)&ENTITY->is_moving == 0) {
        unsigned int result = entity_pathfind_update();
        g_entity_bkp = result;
        if ((result & 0xFE) == 0) {
            ENTITY->is_moving &= 0xFE;
            *(unsigned short*)&ENTITY->is_moving |= (unsigned short)(g_entity_bkp & 1);
        }
    }

    if ((ENTITY->action_speed & 0x80) != 0) {
        ENTITY->state              = ZOMBIE_STATE_IDLE;
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior    = 7;
        ENTITY->action_state       = 0;
        return;
    }

    if (ENTITY->action_behavior != 0 && ENTITY->action_behavior != 1) {
        g_animFrameIdSave = 7;
        entity_update_wander_turn(*(unsigned short*)((char*)ENTITY + 0x17a),
                                  &ENTITY->dir_control_flags,
                                  (unsigned char*)((char*)ENTITY + 0x179),
                                  (unsigned short)(ZOMBIE_FAST(ENTITY) == 2 ? ENTITY->turn_speed * 2
                                                                            : ENTITY->turn_speed),
                                  60);
    }

    if (g_playerDisplacement < 3000
        && (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x400) != 0)
    {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 3;
        ENTITY->action_state = 0;
        return;
    }

    if (*(unsigned short*)&ENTITY->is_moving != 0 && dsz_player_free()) {
        if (g_collPushDepthZLo != 2) {
            ENTITY->action_state = 0;
            ENTITY->blend_counter = 3;
        }
        ENTITY->action_behavior = 2;
        ENTITY->ignore_player_flag = 0;
    }

    if ((g_playerEntity.isBeingAttackedFlag & 0x80) != 0 && --DSZ_EATWAIT == 0) {
        if ((g_entity_bkp & 1) != 0) {
            if (g_tempVar != (void*)2) {            // 0x27e0010, not the saved value
                ENTITY->action_state = 0;
                ENTITY->blend_counter = 3;
            }
            ENTITY->action_behavior = 2;
            ENTITY->ignore_player_flag = 0;
        }
        if (g_playerDisplacement < 0x4b0
            && (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x2c8) == 0)
        {
            ENTITY->ignore_player_flag = 1;
            ENTITY->action_behavior = 4;
            ENTITY->action_state = 0;
        }
    }
}

// The falls' sounds, by the move playing (0x201cd98 cases 0 and 1): move 0x13
// at frames 0xc and 0x15; move 7 at 0x12 (a footstep) and 0x28. No timing test.
static void dsz_die_sounds(void)
{
    const int move = RebirthEnemy_Move();
    if (move == 0x13 && (dsz_at(0xc) || dsz_at(0x15))) {
        dsz_snd(0);
    }
    if (move == 7) {
        if (dsz_at(0x12)) dsz_footstep();
        if (dsz_at(0x28)) dsz_snd(0);
    }
}

// ----------------------------------------------------------------------------
// dsz_die - 0x201cd98 (zombie_die). The player's weapon in hand (DS player
// +0x0a = our equippedWeaponId, the item number: 7 the bazooka with explosive
// rounds, 8 / 9 its acid and flame rounds, 10 the rocket launcher): 10 - no
// death moan; 7-10 - no getting up again; 7 or 10 - parts blown off by kind,
// each with a blood spray, and when the zombie faces the player the blown-back
// move 0x13 (action 0) in place of the fall, move 7. Lying / out of poise /
// behaviour 5 is tested LAST (the PC tests it first). No magnum pick of
// action 3 here. The sounds go by the move; case 1 has no add-speed.
// ----------------------------------------------------------------------------
static void dsz_die(void)
{
    if (ENTITY->ignore_player_flag == 0) {
        const unsigned char weapon = g_playerEntity.equippedWeaponId;
        const bool blast = (weapon == 10 || weapon == 7);
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 0;
        if (weapon == 10) {
            ENTITY->behavior_step |= 1;
        }
        if ((unsigned char)(weapon - 7) < 4) {
            ENTITY->behavior_step |= 0x10;
        }
        if (blast) {
            if (ENTITY->id == 0) {
                DSZ_PARTS |= 1;
                DSZ_PARTS |= 0x10;
                DSZ_PARTS |= 0x80;
                dsz_blood_spray(9);
                dsz_blood_spray(10);
                dsz_blood_spray(0xe);
            } else if (ENTITY->id == 1) {
                DSZ_PARTS |= 0x10;
                DSZ_PARTS |= 0x40;
                dsz_blood_spray(10);
                dsz_blood_spray(0xd);
            } else if (ENTITY->id == 0x11) {
                DSZ_PARTS |= 1;
                DSZ_PARTS |= 0x20;
                DSZ_PARTS |= 0x40;
                dsz_blood_spray(9);
                dsz_blood_spray(0xb);
                dsz_blood_spray(0xd);
            }
        }
        if ((ENTITY->hit_state & 7) == 4
            && (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x400) == 0)
        {
            ENTITY->action_behavior = 1;
        }
        if (blast
            && (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x400) == 0)
        {
            dsz_move(0x13);
            ENTITY->action_behavior = 0;
        } else {
            dsz_move(7);
        }
        if ((ENTITY->behavior_flags & ZOMBIE_FLAG_LAYING_DOWN) != 0
            || (ENTITY->action_speed & 0x80) != 0
            || ENTITY->behavior_flags == ZOMBIE_BEH_5)
        {
            ENTITY->action_behavior = 2;
        }
        ENTITY->behavior_step &= 0xfb;
        Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);        // 0x20b3864
    }

    switch (ENTITY->action_behavior) {
    case 0:
        ENTITY->animationId = 8;
        ENTITY->move_speed_current = 0x14;
        dsz_die_sounds();
        dsz_dead_animation();
        dsz_add_speed(0);
        return;
    case 1:
        ENTITY->animationId = 10;
        ENTITY->move_speed_current = 0x14;
        dsz_die_sounds();
        if (ENTITY->animation_frame_id < 5) {
            ENTITY->move_speed_current = (unsigned short)(ENTITY->move_speed_current + 0x5a);
        }
        dsz_dead_animation();
        return;                             // no add-speed on the DS (the PC: dsz_add_speed(2048))
    case 2:
        ENTITY->animationId = 0x10;
        dsz_move(0xc);
        dsz_dead_animation();
        return;
    case 3:
        dsz_magnum_shot_pushback();
        return;
    }
}

// ----------------------------------------------------------------------------
// dsz_damaged - 0x201d1d8 (zombie_damaged). With behavior_step & 4 a bullet
// hit also moves the frame counter (under 5 -> 5, else 0) and leaves hit_state
// 1. Out of poise: frame 0, move 0xf, behavior_step |= 8. The new hit
// threshold is always the normal table's. The counter (+0xa8) is set to 0x19
// (bullet or out of poise) or 10 - short_push_back counts it down.
// ----------------------------------------------------------------------------
static void dsz_damaged(void)
{
    if (ENTITY->ignore_player_flag == 0) {
        unsigned char behType = ENTITY->behavior_flags & 0x0F;

        if ((ENTITY->behavior_step & 0x04) != 0) {
            *(unsigned int*)(&ENTITY->state) = *(unsigned int*)(&ENTITY->state_mirror);
            if ((ENTITY->hit_state & 0x78) == 8) {
                if (ENTITY->animation_frame_id < 5) {
                    ENTITY->animation_frame_id = 5;
                } else {
                    ENTITY->animation_frame_id = 0;
                }
                ENTITY->hit_state = 1;
                return;
            }
            ENTITY->hit_state = 0;
            return;
        }

        if ((ENTITY->action_speed & 0x80) != 0) {
            ENTITY->state              = ZOMBIE_STATE_IDLE;
            ENTITY->ignore_player_flag = 1;
            ENTITY->action_behavior    = 7;
            ENTITY->action_state       = 3;
            ENTITY->blend_counter = 0;
            ENTITY->animation_frame_id = 0;
            ENTITY->hit_state = 1;
            dsz_move(0xf);
            ENTITY->behavior_step |= 8;
            if ((ENTITY->behavior_step & 1) == 0) {
                dsz_snd(9);
            }
            return;
        }

        if ((ENTITY->hit_state & 0x78) == 0x08) {
            ENTITY->action_speed++;
            if ((signed char)ENTITY->hit_threshold <= (signed char)ENTITY->action_speed
                && (ENTITY->behavior_flags & ZOMBIE_FLAG_LAYING_DOWN) == 0)
            {
                ENTITY->action_speed = 0x80;
                ENTITY->hit_threshold = zombie_hit_threshold_normal_tbl[g_RandSeed & 0x1F];
            }
        }

        if ((ENTITY->hit_state & 0x78) == 0x10
            && ENTITY->action_state == 0
            && --ENTITY->stagger_timer == 0
            && (ENTITY->behavior_flags & ZOMBIE_FLAG_LAYING_DOWN) == 0)
        {
            ENTITY->action_speed = 0x80;
        }

        if ((ENTITY->hit_state & 0x78) == 8 || (ENTITY->action_speed & 0x80) != 0) {
            ENTITY->action_ticks_counter = 0x19;
        } else {
            ENTITY->action_ticks_counter = 10;
        }

        // 0x211bfe4[(hit_state & 7) - 1 + lying * 6]: our table with its
        // leading 0, so the same entry.
        ENTITY->action_behavior = zombie_damage_action_tbl[
            (ENTITY->hit_state & 7)
            + (unsigned)(ENTITY->behavior_flags & ZOMBIE_FLAG_LAYING_DOWN) * 3];

        if ((((ENTITY->hit_state & 7) - 1) & 0x02) != 0) {
            unsigned int angle = turn_toward_target(
                (VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x400);
            ENTITY->action_behavior += ((angle >> 10) & 1);
        }

        if (behType == 7 || behType == 5) {
            ENTITY->action_behavior = 7;
            if (ENTITY->animationId == 13) {
                ENTITY->action_state = 1;
            }
        }

        ENTITY->ignore_player_flag = 1;
    }

    // 0x211c0a4, eight entries as ours' first eight; each enters its DS twin.
    ((void(*)())zombie_damage_behavior_tbl[ENTITY->action_behavior])();
}

// ----------------------------------------------------------------------------
// dsz_random_chase - 0x201d4c4: the grab starts within 950 (the PC: 1500).
// ----------------------------------------------------------------------------
static void dsz_random_chase(void)
{
    if ((ENTITY->behavior_step & 0x04) == 0
        && (ENTITY->action_speed & 0x80) == 0
        && (ENTITY->collisionFlags & 0x08) == 0
        && dsz_can_attack(700, 0x3b6))
    {
        dsz_begin_attack();
        return;
    }
    if (ENTITY->ignore_player_flag == 0) {
        zombie_update_player_distance();
    }
    update_zombie_action();
}

// ----------------------------------------------------------------------------
// dsz_pushed_back - 0x201d568: the lying zombie's grab within 1200 (the PC: 2200).
// ----------------------------------------------------------------------------
static void dsz_pushed_back(void)
{
    if (dsz_can_attack(0x200, 0x4b0)) {
        dsz_begin_attack();
        return;
    }
    if (ENTITY->ignore_player_flag == 0) {
        zombie_update_player_distance();
    }
    zombie_pushback_action();
}

// ----------------------------------------------------------------------------
// dsz_chase_player - 0x201d5e0: the grab starts within 950 (the PC: 1500).
// ----------------------------------------------------------------------------
static void dsz_chase_player(void)
{
    if ((ENTITY->behavior_step & 0x04) == 0
        && (ENTITY->action_speed & 0x80) == 0
        && dsz_can_attack(700, 0x3b6))
    {
        dsz_begin_attack();
        return;
    }
    if (ENTITY->ignore_player_flag == 0) {
        zombie_update_player_distance();
    }
    update_zombie_action();
}

// ----------------------------------------------------------------------------
// dsz_state_check - 0x201d678 (zombie_state_check). First, DS only: a zombie
// here with health below 0 dies at once - state 3 with the die routine's entry
// already taken (so none of its weapon / headshot choices), on move 7; while
// behavior_step bit 3 is set (a busy move) only once the move is 0xf. The rest
// is the PC's.
// ----------------------------------------------------------------------------
static void dsz_state_check(void)
{
    if ((ENTITY->behavior_flags & ZOMBIE_FLAG_SCD_CONTROLLED) != 0) {
        return;
    }

    if (ENTITY->health < 0
        && ((ENTITY->behavior_step & 8) == 0 || RebirthEnemy_Move() == 0xf))
    {
        ENTITY->state = ZOMBIE_STATE_DIE;
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 0;
        dsz_move(7);
        if ((ENTITY->behavior_flags & ZOMBIE_FLAG_LAYING_DOWN) != 0
            || (ENTITY->action_speed & 0x80) != 0
            || ENTITY->behavior_flags == ZOMBIE_BEH_5)
        {
            ENTITY->action_behavior = 2;
        }
        ENTITY->behavior_step &= 0xfb;
        Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);        // 0x20b3864
        return;
    }

    // 0x211c1a0: as ours (the DS has no behaviour 9); each enters its DS twin.
    ((void(*)())zombie_behavior_tbl[ENTITY->behavior_flags & 0x0F])();

    ENTITY->status_flags &= 0x1F;

    if (((ENTITY->behavior_flags & ZOMBIE_FLAG_LAYING_DOWN) == 0) &&
        ((ENTITY->action_speed & 0x80) == 0))
    {
        ENTITY->status_flags |= ENTITY_STATUS_ALIGNED;
        entity_check_alert_range(3000);
    }

    entity_check_visual_range(4500);

    g_playerDisplacement =
        (int)g_playerEntity.scaMatrixData.localMatrix.t[1] -
        (int)ENTITY->scaMatrixData.localMatrix.t[1];

    if ((g_playerDisplacement < -100) || (g_playerDisplacement > 100)) {
        ENTITY->status_flags &= 0x1F;
        if (g_playerDisplacement < 0) {
            ENTITY->status_flags |= ENTITY_STATUS_PLAYER_ABOVE;
        } else {
            ENTITY->status_flags |= ENTITY_STATUS_PLAYER_BELOW;
        }
    }

    if ((ENTITY->behavior_flags == (ZOMBIE_FLAG_LAYING_DOWN | 0x05)) ||
        (ENTITY->behavior_flags == ZOMBIE_BEH_5))
    {
        ENTITY->status_flags &= 0x1F;
        entity_check_visual_range(4000);
    }

    if ((ENTITY->behavior_step & 0x04) != 0) {
        ENTITY->status_flags |= ENTITY_STATUS_ALIGNED;
    }
}

// ----------------------------------------------------------------------------
// dsz_update - 0x201d830 (zombie_update). The state call, the mirrors, the
// timer and the collisions are the PC's. Then, DS only: every part named in
// the parts-gone word is hidden, every update (dsz_hide_parts).
// Not on the DS, so not here: blood_splatter_physics on the splatter word (the
// PC's flying head; the DS's is a separate object, 0x20184bc), the second fade
// sprite at the hand joint, and the port's GRAB ESCAPE moves (GAME OPTIONS do
// not apply in Rebirth).
// Kept from ours: the ground shadow (entity_add_fade_sprite on pushVelocity).
// The DS zombie has a shadow too (+0x54, sized 1.6 by the set-up) but its
// engine draws it; ours draws it from here.
// The gate is ours (g_message_flags & 4); the DS's 0x205587c also lets a
// zombie still in state 0 through.
// ----------------------------------------------------------------------------
static void dsz_update(void)
{
    SVECTOR bodyEndFront = { 600, 0, 0, 0 };
    SVECTOR bodyEndBack  = { -600, 0, 0, 0 };

    if ((g_message_flags & 0x0004) != 0) {
        ((void(*)())zombie_states_table[ENTITY->state])();

        ENTITY->state_mirror = ENTITY->state;
        ENTITY->ignore_player_flag_mirror = ENTITY->ignore_player_flag;
        ENTITY->action_behavior_mirror = ENTITY->action_behavior;
        ENTITY->attack_behavior_mirror = ENTITY->action_state;

        if (ENTITY->internal_timer != 0) {
            ENTITY->internal_timer--;
        }

        if (ENTITY->state != ZOMBIE_STATE_ATTACK) {
            if ((ENTITY->behavior_flags & 0xF) != 11) {
                SetEntityScaHitData(ENTITY);
                ResolveEntityScaCollision((Entity*)&g_playerEntity, ENTITY);
                HandleEnemyPlayerCollisions();
            }

            ENTITY->collisionFlags &= ~0x08;

            unsigned char collisionResult = check_room_collision(
                (VECTOR*)&ENTITY->scaMatrixData.localMatrix.t,
                *(short*)(ENTITY->Sca_info + 10));
            ENTITY->dir_control_flags |= collisionResult;
            *(unsigned short*)((char*)ENTITY + 0x17a) = (unsigned short)(unsigned int)g_tempVar;

            if ((ENTITY->behavior_flags & ZOMBIE_FLAG_LAYING_DOWN) != 0) {
                unsigned char floorResult = check_room_collision_two_point(&bodyEndBack, &bodyEndFront);
                ENTITY->dir_control_flags |= floorResult;
            }
        }
    }

    ENTITY->has_enter_switch_zone = (unsigned char)is_entity_in_switch_zone(
        (VECTOR*)&ENTITY->scaMatrixData.localMatrix.t,
        g_CurrentRdtDataTypePtr);

    if (ENTITY->has_enter_switch_zone != 0) {
        entity_add_fade_sprite(
            (VECTOR*)&ENTITY->scaMatrixData.localMatrix.t,
            (short*)&ENTITY->pushVelocity,
            0,
            *(unsigned short*)&ENTITY->angle);
    }

    dsz_head_step();                        // the thrown head (0x2014908's object update)
    dsz_hide_parts();
}

// ----------------------------------------------------------------------------
// dsz_init - 0x201da4c (zombie_init).
// DS: the hit threshold is always the normal table's; behaviour 5 does not
// start at action_state 2 (only zombie number 0x1c does, on frame 20 of move
// 0xf); behaviour 11's Sca record has 200 for its second short and its hit
// data is set here; the first move is table 0x211bff0's value, written to
// animationId too; Forest (id 0x16) starts on move 0x11; the dead zombie
// (behaviour 6) on move 8; a behaviour-0 zombie of Rebirth's room 0x1806
// starts already going down (damage action 5, step 1, move 7). No attract-
// demo or behaviour-9 health, no behaviour-10 block.
// Kept because our engine needs them where the DS's does it its own way: the
// data buffer and the two shadow quads (sca_data_ptr, set_next_entity_data_
// buffer, FUN_004565f0 - the DS sizes its own shadow, 0x2091624 with 1.6) and
// ResetJointTransforms.
// Not ported: 0x20558c0 (the DS model set-up), the grab handler's slot
// (g_rebirthZombieGrab stands for it), 0x2094d6c and the other Master of
// Knifing hooks. 0x2018bd4 (the voice set and the room's zombie sounds) is
// dsz_voice_setup (RebirthZombie1.inc).
// ----------------------------------------------------------------------------
static void dsz_init(void)
{
    *dsz_x() = DszExtra();
    RebirthEnemy_Force(0);                  // 0x20558c0 leaves move 0 loaded
    dsz_voice_setup();                      // 0x2018bd4

    ENTITY->state = ZOMBIE_STATE_IDLE;
    ENTITY->ignore_player_flag = 0;
    ENTITY->action_behavior = 0;
    ENTITY->action_state = 0;

    *(int*)(&ENTITY->scaMatrixData) = 0;

    ENTITY->pad_c0[1] = 0;
    ENTITY->action_ticks_counter = 0;
    ENTITY->death_timer = 0;
    ENTITY->hit_state = 0;

    ENTITY->Sca_info = (unsigned int)g_pZombieScaInfo[0];

    g_svecScratch.x = 0;
    g_svecScratch.y = 0;
    g_svecScratch.z = 0;

    ENTITY->sca_data_ptr = (unsigned int)g_loadDataDestPointer;
    set_next_entity_data_buffer(2);
    g_animFrameIdSave = 0x00ffff50;
    FUN_004565f0(&g_svecScratch, *(SVECTOR**)&ENTITY->sca_data_ptr, 400, 400);
    ResetJointTransforms();
    g_animFrameIdSave = 0x00808080;
    FUN_004565f0(&g_svecScratch, (SVECTOR*)&ENTITY->pushVelocity, 700, 900);

    {
        unsigned int randVal = rand();
        unsigned char health_base = zombie_health_tbl[randVal & 0xF];
        randVal = rand();
        ENTITY->health = (short)(health_base - (unsigned short)(randVal % 22));
    }

    if ((ENTITY->behavior_flags & 0xF) == ZOMBIE_BEH_5) {
        dsz_move(0xf);
    }

    if ((ENTITY->behavior_flags & 0xF) == 11) {
        ENTITY->status_flags |= 0x04;
        ENTITY->Sca_info = (unsigned int)dsz_sca_info_lying;
        SetEntityScaHitData(ENTITY);
    }

    if (ENTITY->id == ENEMY_ID_NAKED_ZOMBIE) {
        ENTITY->Sca_info = (unsigned int)g_pZombieScaInfo[1];
    }

    ENTITY->is_moving = 0;
    ENTITY->move_max_steps = 0;
    ENTITY->bob_speed = 0;
    ((unsigned char*)&ENTITY->reaction_timer)[0] = 0;
    ENTITY->splatter_flag = 0;
    ENTITY->dir_control_flags = 0;
    ((unsigned char*)&ENTITY->subpixel_pos_x)[1] = 0;
    ENTITY->action_speed = 0;

    ENTITY->hit_threshold = zombie_hit_threshold_normal_tbl[g_RandSeed & 0x1F];
    ENTITY->stagger_timer = zombie_stagger_tbl[g_RandSeed & 0x1F];
    ((unsigned char*)&ENTITY->subpixel_pos_x)[0] = 0;
    ENTITY->behavior_step = 0;
    ENTITY->move_speed = 45;
    ENTITY->turn_speed = 24;
    ENTITY->action_counter = 0;
    ENTITY->internal_timer = 0;

    ZOMBIE_FAST(ENTITY) = 0;
    if ((ENTITY->behavior_flags & 0xF) == 12) {
        ZOMBIE_FAST(ENTITY) = 1;
        ENTITY->behavior_flags &= 0xF0;
    }
    if ((ENTITY->behavior_flags & 0xF) == 13) {
        ZOMBIE_FAST(ENTITY) = 1;
        ENTITY->behavior_flags &= 0xF1;
    }
    if ((ENTITY->behavior_flags & 0xF) == 14) {
        ZOMBIE_FAST(ENTITY) = 1;
        ENTITY->behavior_flags &= 0xF0;
        ENTITY->health = (short)(ENTITY->health + 100);
    }
    if ((ENTITY->behavior_flags & 0xF) == 15) {
        ZOMBIE_FAST(ENTITY) = 2;
        ENTITY->behavior_flags &= 0xF0;
    }

    ENTITY->blend_counter = 0;
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control = 0;
    ENTITY->animationId = dsz_init_move_tbl[ENTITY->behavior_flags & 0xF];
    dsz_move(dsz_init_move_tbl[ENTITY->behavior_flags & 0xF]);

    // Zombie number 0x1c, eating: already part of the way up.
    if ((ENTITY->behavior_flags & 0xF) == ZOMBIE_BEH_5 && ENTITY->death_event_id == 0x1c) {
        dsz_move(0xf);
        dsz_frame(0x14);
        ENTITY->action_state = 2;
    }

    if (ENTITY->id == 0x16) {
        dsz_move(0x11);
    }

    if ((ENTITY->behavior_flags & ZOMBIE_FLAG_LAYING_DOWN) != 0) {
        ENTITY->scaMatrixData.localMatrix.t[1] = 1;
    }

    if (ENTITY->behavior_flags == ZOMBIE_BEH_6) {
        ENTITY->status_flags |= 0x0A;
        ENTITY->health = -1;
        ENTITY->state = ZOMBIE_STATE_DIE;
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 4;
        ENTITY->action_state = 0;
        dsz_move(8);
    }

    // Rebirth's room 0x1806 (the room word: stage in the low byte, room in the
    // high one): its behaviour-0 zombies start already falling.
    if (*(unsigned short*)&g_stageId == 0x1806 && ENTITY->behavior_flags == 0) {
        ENTITY->state = ZOMBIE_STATE_DAMAGED;
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 5;
        ENTITY->action_state = 1;
        ENTITY->death_timer = 0x46;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->hit_state = 1;
        ENTITY->move_speed_current = 0x14;
        ENTITY->animationId = 8;
        dsz_move(7);
        if (ENTITY->internal_timer == 0) {
            ENTITY->internal_timer = 0x96;
        }
        ENTITY->scaMatrixData.localMatrix.t[1] = 1;
    }

    if ((ENTITY->behavior_flags & ZOMBIE_FLAG_VOMITING) != 0) {
        ENTITY->state = ZOMBIE_STATE_ACTION_UPDATE;
    }

    dsz_joint(0, 0x400);
}

// ----------------------------------------------------------------------------
// dsz_scd_vomiting_common - 0x201df6c (thunks 0x201e004 / 0x201dff4). The
// argument arrives as ours passes it, 4 or 5; the DS's are 3 and 4, and at
// the start only (action_state 0) that number becomes animationId AND the
// move (0x20559cc -> 0x20a0490 loads it whatever was playing). Then the short
// push back, which leaves an SCD zombie's (0x40) animation and move alone.
// ----------------------------------------------------------------------------
static void dsz_scd_vomiting_common(unsigned char animId)
{
    if (ENTITY->action_state == 0) {
        const unsigned char n = (unsigned char)(animId - 1);
        ENTITY->animationId = n;
        RebirthEnemy_Force(n);
    }
    dsz_short_push_back();
    if ((ENTITY->action_state & 2) != 0) {
        Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 0;
    }
}

// ----------------------------------------------------------------------------
// dsz_scd_dying - 0x201e014 (zombie_scd_dying). The head is marked gone every
// call; no move is set here. The sound at frame 0x12 is the DS's id 0x1e, at
// the zombie's place (ours: Snd_em(2), the PC's there).
// ----------------------------------------------------------------------------
static void dsz_scd_dying(void)
{
    ENTITY->animationId = 10;
    ENTITY->move_speed_current = 0x14;
    DSZ_PARTS |= 1;

    if (ENTITY->animation_frame_id == 0x12) {
        Snd_em(2);                          // DS sound 0x1e
    }
    if (ENTITY->animation_frame_id < 5) {
        ENTITY->move_speed_current = (unsigned short)(ENTITY->move_speed_current + 0x5a);
    }

    dsz_dead_animation();
    dsz_add_speed(0x800);
}

// ----------------------------------------------------------------------------
// dsz_headshot - 0x201e0ac (zombie_headshot). Move 7; the head marked gone
// every call (the PC: joint_setup_attack_effect on the head joint). The five
// billboards are all at the head node (DS node 9) with fixed yaws 0, 0, 0x400,
// 0x800, 0xc00 and the last one's group 4 (the PC: away from the player, at
// fixed offsets, group 3). The sounds at frames 8 and 0x28 (the PC: 8, 26).
// The billboards' offset is the DS's scratch vector 0x27e0090, taken here as
// no offset (it is read, never written, in the zombie's code - not confirmed
// on the running game).
// ----------------------------------------------------------------------------
static void dsz_headshot(void)
{
    ENTITY->animationId = 8;
    ENTITY->move_speed_current = 0x14;
    dsz_move(7);
    DSZ_PARTS |= 1;

    if (ENTITY->action_state == 0) {
        void* const head = (void*)&dsz_node(9)->world;
        g_playerPosScratch.x = 0;
        g_playerPosScratch.y = 0;
        g_playerPosScratch.z = 0;
        Effect_CreateBillboard(3, 0, 0, head, &g_playerPosScratch, 0);
        Effect_CreateBillboard(0, 3, 0, head, &g_playerPosScratch, 0);
        Effect_CreateBillboard(4, 0, 0x400, head, &g_playerPosScratch, 0);
        Effect_CreateBillboard(4, 2, 0x800, head, &g_playerPosScratch, 0);
        Effect_CreateBillboard(4, 4, 0xc00, head, &g_playerPosScratch, 0);
        Snd_em(6);                          // DS sound 0x20
    }

    if (ENTITY->animation_frame_id == 8)    Snd_em(1);   // DS sound 0x1f
    if (ENTITY->animation_frame_id == 0x28) Snd_em(0);   // DS sound 0x1e

    dsz_dead_animation();
    dsz_add_speed(0);
}

// ----------------------------------------------------------------------------
// dsz_aggresive_roar - 0x201e2d0 (zombie_aggresive_roar). The roar and the
// walk are one DS move, 2 (45 frames): animation 2 then 3 beside it, the move
// not started again. Stepped with 0x2075738 straight (never the runner's
// three frames); the walk runs backwards when scd_entity_flags bit 0 is set.
// ----------------------------------------------------------------------------
static void dsz_aggresive_roar(void)
{
    switch ((char)ENTITY->action_state) {
    case 0:
        ENTITY->action_state++;
        ENTITY->move_speed_current = 0;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->animationId = 2;
        ENTITY->blend_counter = 3;
        dsz_move(2);
        Snd_em(4);                          // DS sound 0x34
        // falls into 1
    case 1:
        if (dsz_plain(1, 0x400) != 0) {
            ENTITY->action_state++;
            ENTITY->move_speed_current = 0x23;
            ENTITY->animation_frame_id = 0;
            ENTITY->timing_control = 0;
            ENTITY->animationId = 3;
            ENTITY->blend_counter = 3;
            dsz_move(2);
        }
        break;

    case 2:
        g_playerPosScratch.x = (int)ENTITY->unk_c6;
        g_playerPosScratch.y = 0;
        g_playerPosScratch.z = (int)ENTITY->unk_c8;
        entity_rotate_toward_target(&g_playerPosScratch, 0x40);

        if (ENTITY->animation_frame_id == 8)    Snd_em(1);   // DS sound 0x1f
        if (ENTITY->animation_frame_id == 0x1D) Snd_em(1);   // DS sound 0x1f

        dsz_plain((ENTITY->scd_entity_flags & 1) ? 3 : 1, 0x400);
        {
            int dz = ENTITY->scaMatrixData.localMatrix.t[2] - (int)ENTITY->unk_c8;
            int dx = ENTITY->scaMatrixData.localMatrix.t[0] - (int)ENTITY->unk_c6;
            if (SquareRoot0(dz * dz + dx * dx) < 150) {
                ENTITY->action_state++;
            }
        }
        break;

    case 3:
        Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
        if ((ENTITY->collisionFlags & 0x80) == 0) {
            ENTITY->action_behavior = 0;
            ENTITY->action_state = 0;
        } else {
            ENTITY->action_state = 2;
        }
        break;
    }

    dsz_add_speed(0);
}
