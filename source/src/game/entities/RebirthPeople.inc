// ============================================================================
// RebirthPeople.inc - REBIRTH MODE: the scene people (ids 0x20-0x2f: Barry,
// Wesker, the partner ...) run as Deadly Silence runs them. Included at the
// end of CharacterNpc.cpp; each routine is the DS twin of the PC routine it
// is entered from, while Rebirth_PersonDS() says the person has the DS's
// moves in this room (RebirthScene.cpp, REBIRTH/SNsrrp.BIN).
// Research/DS_Rebirth/people_diff.md lists every routine with the DS code.
//
// The DS's people play the PLAYER's moves (the men's list or the women's,
// table 0x211d560) through 0x20bb6ec and step them with 0x20bb780 - one frame
// an update, a few of them with their root motion. Its update is 0x20bc954:
// the state table 0x2124908 (0 set-up 0x20bc89c, 1 idle 0x20bc160, 8 scene
// 0x2055390, 9 following 0x20bb498), then the head-turn and the collision
// the PC's update also does.
//
//   scene behaviours, table 0x211cff0 (0x2055390 calls the one in +0x92, and
//   again when the scene flags' bit 1 is set - the PC's driver):
//     0 205525c  1 20550c8  2 2054ea4  3 2054ba8  4 20549e0  5 2054840
//     6 205471c  7 2054644  8 2054194  9 20540c8  10 2053ff8
//   following behaviours, table 0x2124870: 20bb2b8 20bb1e8 20bb0bc 20baf58
//
// Field for field the DS body is ours: +0x92 / +0x93 action_behavior /
// action_state, +0xa1 animationId (a number to the routines; the move is
// beside it), +0xa2 animation_frame_id, +0xa3 timing_control, +0x98
// blend_counter, +0xa6 move_speed_current, +0xa8 the tick word (our +0xc4),
// +0xaa / +0xac the scripted target (unk_c6 / unk_c8), +0xbf scd_anim_param,
// +0xc0 collisionFlags, +0xc6 the script's turn (scd_timer, +0xde), +0xec
// scd_entity_flags.
//
// Not ported, each still the PC's routine:
// - the set-up's first pose (0x20bb594: the move of the scene number the DS
//   ROOM's enemy command gives, at its frame): our rooms' enemy commands
//   carry the PC's animation numbers and nothing pairs them, so a person
//   stands in the PC model's pose until its first DS move;
// - the idle's own animation for the bodies (0x20bc094, ids 0x25 0x26 0x29)
//   - it goes on with that first move;
// - the three scripted deaths (idle 1-3: 0x20bbeb0 moves 0x8d / 0x8e,
//   0x20bbc58 move 0x58, 0x20bba24 move 0x67), with their blood;
// - behaviour 8's own effect tables (0x2121b14 / 0x2121b80 / 0x2121c10) and
//   its test for the weapon that only plays (the DS tests +10 == 6 where the
//   PC tests weapon 3): the PC routine runs, on the DS pose when paired;
// - the step's floor: 0x20ac214 looks the floor up under the PERSON; ours
//   (Rebirth_Footstep) under the player, the only look-up the game exports.
// ============================================================================
#ifdef RE1DC_DIRECT_OPENING_TEST

void Rebirth_Footstep(int kind);                    // RebirthPlayer.cpp (0x20ac214)

static unsigned int dsp_loop(void) { return (ENTITY->scd_entity_flags & 1) != 0 ? 3u : 1u; }
static unsigned int dsp_once(void) { return (ENTITY->scd_entity_flags & 1) != 0 ? 2u : 0u; }

static void dsp_target(void)
{
    g_playerPosScratch.x = (int)ENTITY->unk_c6;
    g_playerPosScratch.z = (int)ENTITY->unk_c8;
    g_playerPosScratch.y = 0;
}

static unsigned int dsp_distance(void)
{
    const int dz = ENTITY->scaMatrixData.localMatrix.t[2] - (int)ENTITY->unk_c8;
    const int dx = ENTITY->scaMatrixData.localMatrix.t[0] - (int)ENTITY->unk_c6;
    return (unsigned int)SquareRoot0(dz * dz + dx * dx);
}

// 0x2053fbc / 0x2053f80 / 0x2053f44 / 0x2053efc: the tread of the walk
// (frames 7 and 0x15), the run (7 and 0x11, the run's sound), the walk back
// (8 and 0x16) and the slow walk back (7 and 0x1b, on the update +0xa3 is 2).
static void dsp_tread_walk(void)
{
    if (ENTITY->animation_frame_id == 7 || ENTITY->animation_frame_id == 0x15) Rebirth_Footstep(0);
}
static void dsp_tread_run(void)
{
    if (ENTITY->animation_frame_id == 7 || ENTITY->animation_frame_id == 0x11) Rebirth_Footstep(1);
}
static void dsp_tread_back(void)
{
    if (ENTITY->animation_frame_id == 8 || ENTITY->animation_frame_id == 0x16) Rebirth_Footstep(0);
}
static void dsp_tread_back_slow(void)
{
    if ((ENTITY->animation_frame_id == 7 || ENTITY->animation_frame_id == 0x1b) && ENTITY->timing_control == 2) {
        Rebirth_Footstep(0);
    }
}

// The turn on the spot that opens behaviours 2 and 3 (their stages 0 and 1).
static void dsp_turn_to_target(void)
{
    dsp_tread_walk();
    dsp_target();
    ENTITY->angle = (short)((ENTITY->angle + (short)turn_toward_target(&g_playerPosScratch, (short)ENTITY->scd_timer)) & 0xfff);
    Rebirth_PersonStep(dsp_loop(), 0x200);
    if ((short)turn_toward_target(&g_playerPosScratch, 0x16a) == 0) {
        ENTITY->action_state = 2;
    }
}

// ----------------------------------------------------------------------------
// 0x205525c - behaviour 0 (npc_scd_00): the stand. DS: move 0x8000, looped
// (backwards on flag bit 0) where the PC plays animation 0 once through.
// ----------------------------------------------------------------------------
static bool dsp_scd_00(void)
{
    if (ENTITY->action_state == 0) {
        Rebirth_PersonCounter(0);
        ENTITY->timing_control = 0;
        ENTITY->animationId    = 0;
        ENTITY->action_state   = 1;
        ENTITY->blend_counter  = 7;
        Rebirth_PersonPlay(0x8000);
    } else if (ENTITY->action_state != 1) {
        return true;
    }
    Rebirth_PersonStep(dsp_loop(), 0x200);
    return true;
}

// 0x20bb670: a pose that ends with the script's turn still set leaves the
// person on the last frame of move 0x95 (men) / 0x7f (women), no blend.
static void dsp_pose_finish(void)
{
    if (ENTITY->scd_timer == 0) return;
    Rebirth_PersonPlay(Rebirth_PersonSide() != 0 ? 0x7f : 0x95);
    Rebirth_PersonSetEnd();
    ENTITY->blend_counter = 0;
    Rebirth_PersonStep(0, 0x1000);
}

// ----------------------------------------------------------------------------
// 0x20550c8 - behaviour 1 (npc_scd_01): the pose. The move is the one the
// pose command started (0x2059058 -> 0x20bb6ec; RebirthScene.cpp). DS: the
// frame counter is not cleared at the start; the end is two stages - 2 adds
// the script's turn (masked), runs 0x20bb670 and raises the flag, 3 clears
// the turn and, on a repeat (flag 0x10), restarts on the move's frame of
// 0x2059b70. False (the PC's animation): the command has no DS pairing.
// ----------------------------------------------------------------------------
static bool dsp_scd_01(void)
{
    if (!Rebirth_PersonPosed()) {
        Rebirth_PersonForget();
        return false;
    }
    short* const hold = (short*)((char*)ENTITY + 0xc4);
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->timing_control     = 0;
        ENTITY->action_state       = 1;
        ENTITY->blend_counter      = 7;
        ENTITY->move_speed_current = 0;
        if ((ENTITY->scd_entity_flags & 0x20) != 0) {
            ENTITY->blend_counter = 0;
        }
        *hold = 1;
        // fall through
    case 1:
        {
            bool step = (ENTITY->scd_entity_flags & 0x80) == 0;     // flag 0x80: every other update only
            if (!step) {
                const short was = *hold;
                *hold = (short)(was - 1);
                step = was != 0;
            }
            if (!step) {
                *hold = 1;
                break;
            }
            if (Rebirth_PersonStep(dsp_once(), 0x200) != 0) {
                ENTITY->action_state = 2;
            }
        }
        break;
    case 2:
        ENTITY->angle = (short)((ENTITY->angle + (short)ENTITY->scd_timer) & 0xfff);
        dsp_pose_finish();
        Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
        ENTITY->action_state = 3;
        break;
    case 3:
        ENTITY->scd_timer = 0;
        if ((ENTITY->scd_entity_flags & 0x10) != 0) {
            ENTITY->action_state = 0;
            const int frame = Rebirth_SceneRepeatFrame(Rebirth_PersonMove(), Rebirth_PersonSide());
            if (frame >= 0) Rebirth_PersonSetFrame(frame);
        }
        break;
    default:
        break;
    }
    return true;
}

// ----------------------------------------------------------------------------
// 0x2054ea4 - behaviour 2 (npc_scd_02): turn to the target, walk to it.
// DS: move 0x8002 for both parts; the DS's treads (frames 7 / 0x15, in the
// turn too); the turn's result is masked; the arrival goes through a stage
// 4 that plays one more tread and then clears the behaviour (the PC clears
// it on the arriving update).
// ----------------------------------------------------------------------------
static bool dsp_scd_02(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->timing_control = 0;
        ENTITY->animationId    = 7;
        ENTITY->action_state   = 1;
        ENTITY->blend_counter  = 7;
        Rebirth_PersonPlay(0x8002);
        // fall through
    case 1:
        dsp_turn_to_target();
        break;
    case 2:
        ENTITY->timing_control = 0;
        ENTITY->animationId    = 7;
        ENTITY->action_state   = 3;
        ENTITY->blend_counter  = 7;
        Rebirth_PersonPlay(0x8002);
        // fall through
    case 3:
        dsp_tread_walk();
        entity_apply_walk_speed(0x5d);                  // 0x20552f0, the PC's
        dsp_target();
        entity_rotate_toward_target(&g_playerPosScratch, ENTITY->scd_timer);
        Rebirth_PersonStep(dsp_loop(), 0x200);
        RebirthEnemy_AddSpeed(0);
        if (dsp_distance() > 0x95) break;
        Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
        if ((ENTITY->collisionFlags & 0x80) != 0) break;
        ENTITY->action_state = 4;
        break;
    case 4:
        Rebirth_Footstep(0);
        ENTITY->action_behavior = 0;
        ENTITY->action_state    = 0;
        break;
    default:
        break;
    }
    return true;
}

// ----------------------------------------------------------------------------
// 0x2054ba8 - behaviour 3 (npc_scd_03): turn to the target, run to it, slow
// to a stop. DS: the turn plays 0x8002 with the walk's treads, the run
// 0x8005 (treads 7 / 0x11), the stop 0x8000 looped; the last stage plays the
// run's tread once more.
// ----------------------------------------------------------------------------
static bool dsp_scd_03(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->timing_control = 0;
        ENTITY->animationId    = 8;
        ENTITY->action_state   = 1;
        ENTITY->blend_counter  = 7;
        Rebirth_PersonPlay(0x8002);
        // fall through
    case 1:
        dsp_turn_to_target();
        break;
    case 2:
        ENTITY->move_speed_current = 0xd2;
        ENTITY->timing_control     = 0;
        ENTITY->animationId        = 8;
        ENTITY->action_state       = 3;
        ENTITY->blend_counter      = 7;
        Rebirth_PersonPlay(0x8005);
        // fall through
    case 3:
        dsp_tread_run();
        dsp_target();
        entity_rotate_toward_target(&g_playerPosScratch, ENTITY->scd_timer);
        Rebirth_PersonStep(dsp_loop(), 0x200);
        RebirthEnemy_AddSpeed(0);
        if (dsp_distance() > 0xf9) break;
        ENTITY->action_state = 4;
        if ((ENTITY->collisionFlags & 0x80) != 0) {
            ENTITY->action_state = 3;
            Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
        }
        break;
    case 4:
        ENTITY->timing_control       = 0;
        ENTITY->animationId          = 0;
        ENTITY->action_state         = 5;
        ENTITY->blend_counter        = 7;
        ENTITY->action_ticks_counter = 0;
        Rebirth_PersonPlay(0x8000);
        // fall through
    case 5:
        Rebirth_PersonStep(dsp_loop(), 0x200);
        ENTITY->action_ticks_counter = (unsigned short)((short)ENTITY->action_ticks_counter + 1);
        if ((short)ENTITY->action_ticks_counter > 3) {
            ENTITY->action_state = 6;
        }
        *(short*)&ENTITY->move_speed_current = (short)(*(short*)&ENTITY->move_speed_current - 0x1e);
        RebirthEnemy_AddSpeed(0);
        break;
    case 6:
        Rebirth_Footstep(1);
        ENTITY->action_behavior = 0;
        ENTITY->action_state    = 0;
        Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
        break;
    default:
        break;
    }
    return true;
}

// The walk back's update, shared by behaviours 4 and 5 (the PC's
// npc_walk_backward_step): both turns masked; on arriving within 100 the
// flag, and stage 2 - which plays a tread and clears the behaviour an
// update later.
static void dsp_walk_back_step(void)
{
    dsp_target();
    ENTITY->angle = (short)((ENTITY->angle + 0x800) & 0xfff);
    entity_rotate_toward_target(&g_playerPosScratch, ENTITY->scd_timer);
    ENTITY->angle = (short)((ENTITY->angle - 0x800) & 0xfff);
    Rebirth_PersonStep(dsp_loop(), 0x200);
    RebirthEnemy_AddSpeed(0x800);
    if (dsp_distance() < 100) {
        Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
        if ((ENTITY->collisionFlags & 0x80) == 0) {
            ENTITY->action_state = 2;
        }
    }
}

// ----------------------------------------------------------------------------
// 0x20549e0 - behaviour 4 (npc_scd_04): the walk back, move 0x8003, speed
// 0x40 (the DS has the PC's always-true frame test too), treads 8 / 0x16.
// ----------------------------------------------------------------------------
static bool dsp_scd_04(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->timing_control = 0;
        ENTITY->action_state   = 1;
        ENTITY->blend_counter  = 7;
        ENTITY->animationId    = 3;
        Rebirth_PersonPlay(0x8003);
    } else if (ENTITY->action_state != 1) {
        if (ENTITY->action_state == 2) {
            Rebirth_Footstep(0);
            ENTITY->action_behavior = 0;
            ENTITY->action_state    = 0;
        }
        return true;
    }
    dsp_tread_back();
    ENTITY->move_speed_current = 0x3c;
    if (ENTITY->animation_frame_id > 4 || ENTITY->animation_frame_id < 8) {
        *(short*)&ENTITY->move_speed_current = (short)(*(short*)&ENTITY->move_speed_current + 4);
    }
    dsp_walk_back_step();
    return true;
}

// ----------------------------------------------------------------------------
// 0x2054840 - behaviour 5 (npc_scd_05): the slow walk back, move 0x8004,
// speed 0x1d, treads 7 / 0x1b on the update +0xa3 is 2.
// ----------------------------------------------------------------------------
static bool dsp_scd_05(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->timing_control     = 0;
        ENTITY->action_state       = 1;
        ENTITY->blend_counter      = 7;
        ENTITY->animationId        = 2;
        ENTITY->move_speed_current = 0x1d;
        Rebirth_PersonPlay(0x8004);
    } else if (ENTITY->action_state != 1) {
        if (ENTITY->action_state == 2) {
            Rebirth_Footstep(0);
            ENTITY->action_behavior = 0;
            ENTITY->action_state    = 0;
        }
        return true;
    }
    dsp_tread_back_slow();
    dsp_walk_back_step();
    return true;
}

// ----------------------------------------------------------------------------
// 0x205471c - behaviour 6 (npc_scd_06): turn to the target on the spot.
// DS: move 0x8002 with the walk's treads; the last stage plays a tread.
// ----------------------------------------------------------------------------
static bool dsp_scd_06(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->timing_control = 0;
        ENTITY->animationId    = 7;
        ENTITY->action_state   = 1;
        ENTITY->blend_counter  = 7;
        Rebirth_PersonPlay(0x8002);
    } else if (ENTITY->action_state != 1) {
        if (ENTITY->action_state == 2) {
            Rebirth_Footstep(0);
            ENTITY->action_behavior = 0;
            ENTITY->action_state    = 0;
            Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
        }
        return true;
    }
    dsp_tread_walk();
    dsp_target();
    entity_rotate_toward_target(&g_playerPosScratch, ENTITY->scd_timer);
    Rebirth_PersonStep(dsp_loop(), 0x200);
    if ((short)turn_toward_target(&g_playerPosScratch, 0x28) == 0) {
        ENTITY->action_state = 2;
    }
    return true;
}

// ----------------------------------------------------------------------------
// 0x2054644 - behaviour 7 (npc_scd_07): a pose to its end, then the flag.
// DS: the flag is raised once, on the update the move ends (the PC raises it
// every update of stage 2); the turn at the tail is masked. False: the
// command has no DS pairing.
// ----------------------------------------------------------------------------
static bool dsp_scd_07(void)
{
    if (!Rebirth_PersonPosed()) {
        Rebirth_PersonForget();
        return false;
    }
    if (ENTITY->action_state == 0) {
        Rebirth_PersonCounter(0);
        ENTITY->timing_control = 0;
        ENTITY->action_state   = 1;
        ENTITY->blend_counter  = 7;
    }
    if (ENTITY->action_state == 1) {
        if (Rebirth_PersonStep(dsp_once(), 0x200) != 0) {
            ENTITY->action_state = 2;
            Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
        }
    }
    ENTITY->angle = (short)((ENTITY->angle + (short)ENTITY->scd_timer) & 0xfff);
    return true;
}

// ----------------------------------------------------------------------------
// 0x20540c8 - behaviour 9 (npc_scd_09): a pose played backwards from its
// END (the DS puts the frame position on the move's last frame first), then
// the behaviour cleared and the flag. False: no DS pairing.
// ----------------------------------------------------------------------------
static bool dsp_scd_09(void)
{
    if (!Rebirth_PersonPosed()) {
        Rebirth_PersonForget();
        return false;
    }
    if (ENTITY->action_state == 0) {
        Rebirth_PersonCounter(0);
        ENTITY->timing_control = 0;
        ENTITY->action_state   = 1;
        ENTITY->blend_counter  = 3;
        Rebirth_PersonSetEnd();
    } else if (ENTITY->action_state != 1) {
        if (ENTITY->action_state == 2) {
            ENTITY->action_behavior = 0;
            ENTITY->action_state    = 0;
            Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
        }
        return true;
    }
    if (Rebirth_PersonStep(2, 0x400) != 0) {
        ENTITY->action_state = 2;
    }
    return true;
}

// ----------------------------------------------------------------------------
// 0x2053ff8 - behaviour 10 (npc_scd_10). DS: not a pose - the stand, move
// 0x8000, stepped once through (back on flag bit 0) with the flag raised
// each time it ends; it never leaves stage 1 by itself (stage 2, if a script
// puts it there, goes back to 0 on flag 0x10).
// ----------------------------------------------------------------------------
static bool dsp_scd_10(void)
{
    if (ENTITY->action_state == 0) {
        Rebirth_PersonCounter(0);
        ENTITY->timing_control     = 0;
        ENTITY->action_state       = 1;
        ENTITY->blend_counter      = 7;
        ENTITY->move_speed_current = 0;
        Rebirth_PersonPlay(0x8000);
    } else if (ENTITY->action_state != 1) {
        if (ENTITY->action_state == 2 && (ENTITY->scd_entity_flags & 0x10) != 0) {
            ENTITY->action_state = 0;
        }
        return true;
    }
    if (Rebirth_PersonStep(dsp_once(), 0x400) != 0) {
        Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
    }
    return true;
}

// ----------------------------------------------------------------------------
// The following partner (state 9, 0x20bb498). The DS's driver and its four
// behaviours are the PC's (npc_state9_pathfind; the path helpers 0x20bac80 /
// 0x20baafc / 0x20baa74 / 0x20baa00 and the look-at 0x20ba6f4 / 0x20ba93c /
// 0x20ba630 read the same as ours, the swap tables 0x2124858 / 0x2124860
// hold the PC's numbers) but for the move beside each animation number, the
// treads, and behaviour 0's second move, which restarts on frame 0x14.
// Not checked against the DS: 0x20a2198, the turn of the walked distance
// (ours is the PC's npc_walk_advance_xz).
// ----------------------------------------------------------------------------

// ----------------------------------------------------------------------------
// 0x20bba24 - idle 3 (npc_idle_walk_03, state 1 table 0x21248f8 [3]): the
// person run through by the Tyrant (Wesker, lab room 513).
// DS: the facing is the constant 0xc83 (the PC copies enemy 1's - the
// Tyrant's); the move is the men's 0x67, stepped by 0x20bb780 with its root
// motion on all three axes (0x67 is in the list 0x212d010), so the body is
// carried from where it stands - the PC's vertex-animation pass put it on the
// pin target instead and it came to rest 1,350 units from the DS's spot
// (measured 25 Nov 2026: DS 9570 7991, ours 10670 7196). Blood from frame 2
// to 10 and on the odd frames past 0x5f (the PC: below 9, every frame past
// 0x5f); stage 2 does not clear the status bit; no stage past 3.
// Not ported: 0x2072dc8 at frame 2 (it queues a load keyed by the person's
// id - the wounded look; ours keeps the PC's red tint of five parts at frame
// 8), the DS shadow's size / colour / offset calls at the move's end (ours
// keeps the PC's quad calls), and the blood's anchor is the body's matrix
// (the DS's node 0). False: the room's file has not got the move - the PC's
// routine runs.
// ----------------------------------------------------------------------------
static bool dsp_idle_03(void)
{
    const int* deadPos = (const int*)((char*)g_deadMoveValue + 0x14);
    const unsigned char st = ENTITY->action_state;
    if (st == 0) {
        if (!Rebirth_PersonPlay(0x67)) return false;
        ENTITY->action_state         = 1;
        ENTITY->animation_frame_id   = 0;
        ENTITY->timing_control       = 0;
        ENTITY->blend_counter        = 0;
        ENTITY->action_ticks_counter = 0xFA;
        ENTITY->hit_state            = 0x80;
        ENTITY->status_flags        |= 6;
        ENTITY->angle                = 0xc83;
    } else if (st != 1) {
        if (st != 2) return true;
        ENTITY->health = -1;
        BillboardAdjSize((short*)((char*)ENTITY + 0xE4), 6, 6);
        ENTITY->action_ticks_counter = (unsigned short)((short)ENTITY->action_ticks_counter - 1);
        if ((short)ENTITY->action_ticks_counter == 0) ENTITY->action_state = 3;
        return true;
    }
    const unsigned char f = ENTITY->animation_frame_id;
    if (f == 8) {
        char* joints = (char*)ENTITY->jointsStructs;
        JointApplyColorTint((JointStruct*)joints,           0x30, 0x80820, (void*)0x606060);
        JointApplyColorTint((JointStruct*)(joints + 0x7C),  0x30, 0x80820, (void*)0x606060);
        JointApplyColorTint((JointStruct*)(joints + 0xF8),  0x30, 0x80820, (void*)0x606060);
        JointApplyColorTint((JointStruct*)(joints + 0x45C), 0x30, 0x80820, (void*)0x606060);
        JointApplyColorTint((JointStruct*)(joints + 0x5D0), 0x30, 0x80820, (void*)0x606060);
    }
    if (1 < f && f < 0xb) {
        g_playerPosScratch.x   = deadPos[0];
        g_playerPosScratch.z   = deadPos[2];
        g_playerPosScratch.pad = deadPos[3];
        g_playerPosScratch.y   = -1500;
        Effect_CreateBillboard(0, 0, 0, &ENTITY->scaMatrixData.localMatrix, &g_playerPosScratch, 0);
    }
    if (0x5f < f && (f & 1) != 0) {
        g_playerPosScratch.x   = deadPos[0];
        g_playerPosScratch.y   = deadPos[1];
        g_playerPosScratch.z   = deadPos[2];
        g_playerPosScratch.pad = deadPos[3];
        Effect_CreateBillboard(0, 0, 0, &ENTITY->scaMatrixData.localMatrix, &g_playerPosScratch, 0);
    }
    if (Rebirth_PersonStep(0, 0x400) != 0) {
        ENTITY->action_state = 2;
        short* quad = (short*)((char*)ENTITY + 0xE4);
        BillboardSetColor(quad, 1, 2, 0x00FFFF50);
        BillboardAdjSize(quad, (short)-100, (short)-100);
    }
    return true;
}

// 0x20bb2b8 - behaviour 0 (npc_walk_behavior_00): the stand 0x8000 for the
// random wait, then 0x8017, then 0x8001 from frame 0x14 round and round.
static void dsp_walk_00(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state   = 1;
        ENTITY->animationId    = 0;
        Rebirth_PersonCounter(0);
        ENTITY->timing_control = 0;
        ENTITY->blend_counter  = 7;
        Rebirth_PersonPlay(0x8000);
        ENTITY->texBank = (unsigned char)((g_RandSeed & 0x38) + 0x40);
        npc_walk_reset_lookat();
        return;
    case 1:
        ENTITY->texBank = (unsigned char)((char)ENTITY->texBank - 1);
        if ((char)ENTITY->texBank != 0) {
            FUN_00472330(0);
            return;
        }
        ENTITY->action_state   = 2;
        ENTITY->animationId    = 5;
        Rebirth_PersonCounter(0);
        ENTITY->timing_control = 0;
        ENTITY->blend_counter  = 7;
        Rebirth_PersonPlay(0x8017);
        npc_walk_reset_lookat();
        // fall through
    case 2:
        if ((ENTITY->attacking_direction & 1) == 0) return;
        ENTITY->action_state   = 3;
        ENTITY->animationId    = 6;
        Rebirth_PersonCounter(0);
        ENTITY->timing_control = 0;
        ENTITY->blend_counter  = 7;
        Rebirth_PersonPlay(0x8001);
        // fall through
    case 3:
        FUN_00472330((char)(~(unsigned int)ENTITY->id & 1));
        if (ENTITY->attacking_direction != 0) {
            Rebirth_PersonSetFrame(0x14);
        }
        return;
    default:
        return;
    }
}

// Behaviours 1-3 (0x20bb1e8, 0x20bb0bc, 0x20baf58): the PC's routine, and
// where it changed the animation number the DS's move for the new one - 7
// the walk 0x8002, 8 the run 0x8005, 3 the walk back 0x8003 (the DS plays
// only on such a change).
static void dsp_walk_pc(void (*pc)(void))
{
    const unsigned char before = ENTITY->animationId;
    pc();
    if (ENTITY->animationId == before) return;
    Rebirth_PersonCounter(0);
    if (ENTITY->animationId == 7) Rebirth_PersonPlay(0x8002);
    else if (ENTITY->animationId == 8) Rebirth_PersonPlay(0x8005);
    else if (ENTITY->animationId == 3) Rebirth_PersonPlay(0x8003);
}

// 0x20ba5b4: the treads - the walks (3, 7) on frames 7 and 0x15, the run (8)
// on 7 and 0x11.
static void dsp_walk_tread(void)
{
    const unsigned char f = ENTITY->animation_frame_id;
    if (ENTITY->animationId == 3 || ENTITY->animationId == 7) {
        if (f == 7 || f == 0x15) Rebirth_Footstep(0);
    } else if (ENTITY->animationId == 8) {
        if (f == 7 || f == 0x11) Rebirth_Footstep(1);
    }
}

// 0x20bb498 - state 9 (npc_state9_pathfind).
static void dsp_state9(void)
{
    if (ENTITY->ignore_player_flag == 0) {
        FUN_00471e70();
    }
    entity_pathfind_update();
    FUN_00471e90();
    ENTITY->splatter_flag = (unsigned char)walk_zone_find(
        (short)ENTITY->scaMatrixData.localMatrix.t[0],
        (short)ENTITY->scaMatrixData.localMatrix.t[2]);

    switch (ENTITY->action_behavior) {
    case 0: dsp_walk_00(); break;
    case 1: dsp_walk_pc(npc_walk_behavior_01); break;
    case 2: dsp_walk_pc(npc_walk_behavior_02); break;
    case 3: dsp_walk_pc(npc_walk_behavior_03); break;
    default: break;
    }

    // Ours, not the DS's (which always has a move on the model): a person
    // that comes here from a PC animation gets the move of its number.
    if (Rebirth_PersonMove() < 0) {
        Rebirth_PersonPlay(ENTITY->animationId == 8 ? 0x8005 : ENTITY->animationId == 3 ? 0x8003
                           : ENTITY->animationId == 7 ? 0x8002 : 0x8000);
    }

    ENTITY->attacking_direction = (unsigned char)Rebirth_PersonStep(
        (ENTITY->dir_control_flags & 1) != 0 ? 3u : 1u,
        (short)(0x1000 / (ENTITY->blend_counter + 1)));

    dsp_walk_tread();
    SetEntityScaHitData(ENTITY);
    ResolveEntityScaCollision((Entity*)&g_playerEntity, ENTITY);
    HandleEnemyPlayerCollisions();
    check_room_collision((VECTOR*)ENTITY->scaMatrixData.localMatrix.t,
                         *(short*)((char*)ENTITY->Sca_info + 10));
}

#endif
