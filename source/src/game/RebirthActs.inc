// ============================================================================
// RebirthActs.inc - REBIRTH MODE: Deadly Silence's own states for the stairs
// (action_behavior 0x0a / 0x11: DS 0x20a92c4), climbing up and jumping down
// (0x0b: 0x20a5d68), bending to an item (0x0c: 0x20a65e4) and pushing (0x10:
// 0x20a967c), included by PlayerAnimations.cpp after RebirthGun.inc. Port
// addition, no original address; the addresses are the DS ARM9 program's.
//
// They are the PC's states (0x00457390, 0x00496480, 0x00495e00, 0x00457230)
// with the DS's own moves, frames and tables; where the PC carries the
// player by hand (the stairs' creep and jump at the end, the climb's) the DS
// lets the move's root motion do it (0x20adce4 with axes 7) - and lands on
// the PC's heights to the unit (women, read from the DS running: stairs
// +6 - 59 x 49 = -0xb45 up, +50 + 63 x 45 = 0xb45 down; the ledge -24 -
// 2676 = -0xa8c up, +27 + 3 x 891 = 0xa8c down). Until 16 Nov
// these four still ran the PC's code with the PC's moves on the DS body.
// The sounds are the PC's, on the DS's frames (the DS's own ids 0x30-0x35,
// 0x48 are its sound driver's).
// ============================================================================
int  Rebirth_StepRoot(unsigned int mode, int blendStep, unsigned int flags);
void Rebirth_WalkMove(int run);
void Rebirth_Footstep(int kind);
int  Rebirth_Position(void);
bool Rebirth_PlayerDS(void);

static void rba_done(void)
{
    g_playerEntity.animationId = 1;
    g_playerEntity.animFrameId = 0;
    g_playerEntity.action_behavior = 0;
    g_playerEntity.action_state = 0;
}

static void rba_keep_position(void)
{
    g_playerEntity.position.x = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
    g_playerEntity.position.y = (short)g_playerEntity.scaMatrixData.localMatrix.t[1];
    g_playerEntity.position.z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
}

// ---- 0x0a / 0x11 (0x20a92c4): the stairs -----------------------------------------
// 0x2122040: the move up / down the stairs of (0x2121f64[stage], room) - the
// DS leaves the row unset for a room not listed (row 0 here).
static const unsigned short s_rbaStairs[9][2] = {
    {0x8012, 0x8028}, {0x8012, 0x8028}, {0x8012, 0x8028}, {0x8030, 0x8013}, {0x8030, 0x8013},
    {0x800e, 0x800f}, {0x800e, 0x800f}, {0x800e, 0x800f}, {0x800e, 0x800f},
};
static const unsigned char s_rbaStageKind[8] = { 0, 1, 2, 3, 4, 0, 1, 0 };          // 0x2121f64
static const signed char s_rbaStairsY[12] = { 54, 24, 0, 13, 17, 16, 15, 24, 31, 50, 38, 6 };   // 0x2121a84

static void rba_stairs_move(int down)       // 0x20adb74
{
    int row = 0;
    const int room = g_roomId;
    switch (s_rbaStageKind[g_stageId & 7]) {
    case 0: if (room == 0x10) row = 0; else if (room == 7) row = 5; else if (room == 0x1b) row = 6; break;
    case 1: if (room == 3) row = 1; else if (room == 7) row = 2; else if (room == 0xe) row = 3; else if (room == 0x15) row = 7; break;
    case 2: if (room == 5) row = 4; break;
    case 4: if (room == 7) row = 8; break;
    default: break;
    }
    Rebirth_Play(s_rbaStairs[row][down]);
}

static void rba_stairs_height(void)         // 0x20a80a4
{
    const int side = Rebirth_Side();
    const int down = (g_playerEntity.zoneFlags & 0x10) != 0;
    int at;
    if ((g_main_state_flags & MSF_DOOR_TRANSITION) != 0) at = down ? 0 : 2;
    else if (g_roomId == 0xe || g_roomId == 5) at = down ? 4 : 6;
    else at = down ? 8 : 10;
    g_playerEntity.scaMatrixData.localMatrix.t[1] += s_rbaStairsY[at + side];
}

static void rba_stair_sound(void)           // 0x20ac19c: the tread of this stage's stairs
{
    Play3DSnd(2, 0x2d, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
}

static void rba_stairs(void)
{
    switch (g_playerEntity.action_state) {
    case 0: {
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.move_speed_current = 0;
        g_playerEntity.attackAnim = 2;
        Rebirth_WalkMove(0);
        Rebirth_Step(0, 0x400);
        unsigned short a = (unsigned short)g_playerEntity.directionAngle;
        const unsigned short step = (unsigned short)((a & 0x3fc) >> 2);
        if ((g_main_state_flags & MSF_DOOR_TRANSITION) == 0) {
            if ((g_main_state_flags2 & MSF2_DOOR_TURN_PENDING) != 0) {
                const bool up = ((g_playerEntity.zoneFlags & 0x40) == 0) ? ((a & 0x400) != 0) : ((a & 0x400) == 0);
                a = (unsigned short)(up ? a + step : a - step);
            }
        } else {
            a = (unsigned short)(((a & 0x200) != 0) ? a + step : a - step);
            g_main_state_flags2 |= MSF2_DOOR_ANGLE_STEP;
        }
        g_playerEntity.directionAngle = (short)a;
        if ((a & 0x3e0) == 0) {
            g_playerEntity.directionAngle = (short)(a & 0xff00);
            g_playerEntity.action_state = 1;
        }
        return;
    }
    case 1:
        g_playerEntity.action_state = 2;
        g_playerEntity.flags |= 4;
        g_playerEntity.isBeingAttackedFlag |= 0x40;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.move_speed_current = 0;
        g_playerEntity.unk_bf = 0;
        if ((g_playerEntity.zoneFlags & 0x10) == 0) {
            g_playerEntity.attackAnim = 0x33;
            rba_stairs_move(0);
        } else {
            g_playerEntity.attackAnim = 0x35;
            rba_stairs_move(1);
        }
        rba_stairs_height();
        // fall through
    case 2: {
        const unsigned char f = g_playerEntity.animation_frame_id;
        const bool down = (g_playerEntity.zoneFlags & 0x10) != 0;
        if ((g_main_state_flags & MSF_DOOR_TRANSITION) == 0) {
            if (!down) {
                if (f == 11 || f == 26 || f == 42) rba_stair_sound();
                else if (f == 58) Rebirth_Footstep(0);          // (0x20a9258: the tread again in the lab's 510 mid-flight)
            } else {
                if (f == 10 || f == 25 || f == 41) rba_stair_sound();
                else if (f == 57) Rebirth_Footstep(0);
            }
        } else {
            g_playerEntity.unk_e0 |= 0x40;      // the PC's upper-floor mark (0x0045787b); the DS's own setter not found
            if (!down) {
                if (f == 12 || f == 28 || f == 40 || f == 48)
                    Play3DSnd(2, 0x23, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
            } else if (f == 10 || f == 24) {
                Play3DSnd(2, 0x23, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
            } else if (f == 36 || f == 48) {
                Rebirth_Footstep(0);
            }
        }
        if (Rebirth_StepRoot(0, 0x400, 7) != 0) g_playerEntity.action_state = 3;
        return;
    }
    case 3:
        g_playerEntity.flags &= 0xfb;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 0;
        g_playerEntity.move_speed_current = 0;
        g_playerEntity.attackAnim++;
        Rebirth_Play(0x8000);
        Rebirth_Step(0, 0x400);
        if ((g_main_state_flags & MSF_DOOR_TRANSITION) != 0) {
            if ((g_playerEntity.zoneFlags & 0x10) != 0) {
                g_main_state_flags &= ~MSF_DOOR_TRANSITION;
                g_playerEntity.unk_e0 = (unsigned short)(g_playerEntity.unk_e0 & 0xffbf);
            }
            g_main_state_flags2 &= ~MSF2_DOOR_ANGLE_STEP;
        }
        rba_keep_position();
        g_playerEntity.posY = (unsigned short)g_playerEntity.scaMatrixData.localMatrix.t[1];
        ((unsigned char*)&g_message_flags)[0] |= 0x40;
        g_main_state_flags2 &= ~MSF2_DOOR_TURN_PENDING;
        g_playerEntity.isBeingAttackedFlag = 0;
        rba_done();
        return;
    default:
        return;
    }
}

// ---- 0x0b (0x20a5d68): up onto a ledge, or down off it -----------------------------
static const signed char s_rbaClimbY[4] = { 27, 28, -20, -24 };             // 0x2121950
static const unsigned char s_rbaClimbSound[4] = { 9, 29, 39, 0 };           // 0x212194c

static void rba_climb(void)
{
    const bool down = (g_playerEntity.zoneFlags & 0x10) != 0;
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.move_speed_current = 0x5d;
        g_playerEntity.attackAnim = 2;
        Rebirth_WalkMove(0);
        // fall through
    case 1: {
        VECTOR target;
        target.x = (int)g_playerEntity.unk_c6;
        target.y = 0;
        target.z = (int)g_playerEntity.unk_c8;
        entity_rotate_toward_target(&target, 0x40);
        Rebirth_Step(0, 0x200);
        rbg_add_speed(0);         // 0x1ffd504 (RebirthGun.inc)
        const int dx = g_playerEntity.scaMatrixData.localMatrix.t[0] - (int)g_playerEntity.unk_c6;
        const int dz = g_playerEntity.scaMatrixData.localMatrix.t[2] - (int)g_playerEntity.unk_c8;
        if (SquareRoot0(dx * dx + dz * dz) < 900) g_playerEntity.action_state = 2;
        return;
    }
    case 2: {
        Rebirth_Step(0, 0x200);
        const unsigned short a = (unsigned short)g_playerEntity.directionAngle;
        const unsigned short step = (unsigned short)((a & 0x3fc) >> 2);
        g_playerEntity.directionAngle = (short)(((a & 0x400) == 0) ? a + step : a - step);
        if ((g_playerEntity.directionAngle & 0x3e0) == 0) g_playerEntity.action_state = 3;
        return;
    }
    case 3:
        g_playerEntity.unk_bf = 0;
        if (!down) {
            g_playerEntity.attackAnim = 0x33;
            Rebirth_Play(0x800d);
        } else {
            g_playerEntity.attackAnim = 0x35;
            Rebirth_Play(0x8010);
        }
        g_playerEntity.action_state = 4;
        g_playerEntity.flags |= 4;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.move_speed_current = 0;
        g_playerEntity.scaMatrixData.localMatrix.t[1] += s_rbaClimbY[Rebirth_Side() + (down ? 0 : 2)];   // 0x20a5690
        // fall through
    case 4: {
        const unsigned char f = g_playerEntity.animation_frame_id;
        if (!down) {
            if (g_playerEntity.move_speed_current < 4 && s_rbaClimbSound[g_playerEntity.move_speed_current] == f) {
                g_playerEntity.move_speed_current++;
                Play3DSnd(2, 0x23, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
            }
            if (f == 0x31) Rebirth_Footstep(0);
        } else {
            if (f == 0x0f) {
                g_playerEntity.posY = 0xa8c;
                g_playerDisplacement = (0x800 < g_playerEntity.directionAngle) ? 0x708 : -1800;
                g_playerEntity.pushVelocity.z += (short)g_playerDisplacement;
            }
            if (f == 0x16) Play3DSnd(2, 0x17, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
        }
        if (Rebirth_StepRoot(0, 0x400, 7) != 0) g_playerEntity.action_state = 5;
        return;
    }
    case 5:
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 0;
        g_playerEntity.move_speed_current = 0;
        g_playerEntity.attackAnim++;
        rba_keep_position();
        g_playerEntity.pushVelocity.x = 0;
        g_playerEntity.posY = (unsigned short)g_playerEntity.scaMatrixData.localMatrix.t[1];
        g_playerEntity.pushVelocity.z = 0;
        if (down) {
            g_playerEntity.action_state = 8;
            Rebirth_Play(0x8000);
            Rebirth_Step(0, 0x400);
            return;
        }
        // fall through
    case 6:
        g_playerEntity.action_state = 7;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.attackAnim = 2;
        g_playerEntity.move_speed_current = 0x3c;
        g_playerEntity.attackDirection = 0xf;
        g_playerEntity.flags |= 4;
        Rebirth_Play(0x8002);
        Rebirth_Step(0, 0x400);
        return;
    case 7: {
        if (g_playerEntity.animation_frame_id == 8) Rebirth_Footstep(0);
        Rebirth_Step(0, 0x400);
        rbg_add_speed(0);         // 0x1ffd504 (RebirthGun.inc)
        const short was = (short)g_playerEntity.attackDirection;
        g_playerEntity.attackDirection = (unsigned short)(was - 1);
        if (was == 0) {
            g_playerEntity.action_state = 8;
            g_playerEntity.flags &= 0xfb;
            Rebirth_Footstep(0);
        }
        return;
    }
    case 8:
        g_playerEntity.flags &= 0xfb;
        g_playerEntity.zoneFlags &= 0xef;
        g_main_state_flags &= ~MSF_LADDER_DOWN;
        ((unsigned char*)&g_message_flags)[0] |= 0x40;
        g_playerEntity.isBeingAttackedFlag = 0;
        rba_done();
        return;
    default:
        return;
    }
}

// ---- 0x0c (0x20a65e4): bending to an item, and up again (the move run back) --------
static void rba_interact(void)
{
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.attackAnim = 4;
        Rebirth_Play(0x8008);
    } else if (g_playerEntity.action_state != 1) {
        if (g_playerEntity.action_state != 2) return;
        if (Rebirth_Step(2, 0x400) == 0) return;
        g_playerEntity.animFrameId = 0;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 0;
        return;
    }
    if (Rebirth_Step(0, 0x400) != 0) {
        if (*(char*)g_pRoomActionEntry == 0x0d) g_main_state_flags |= MSF_PICKUP_SCREEN;
        else g_main_state_flags |= MSF_MENU_MODE_ITEM_VIEW;
        g_playerEntity.action_state = 2;
        g_playerEntity.unk_8c = 0;
        ((unsigned char*)&g_message_flags)[0] |= 0x40;
        g_playerEntity.healthStatusFlags &= 0x7f;
    }
}

// ---- 0x10 (0x20a967c): pushing - one move: into it (to frame 16), the push
// (16-36, round again while the object is held), and out of it (from 32) -------------
static void rba_push(void)
{
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.unk_bf = 0;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.attackAnim = 0x30;
        Rebirth_Play(0x800c);
        // fall through
    case 1:
        Rebirth_Step(0, 0x400);
        if (g_playerEntity.animation_frame_id < 0x10) {
            if (g_playerEntity.animation_frame_id == 10) Rebirth_Footstep(0);
        } else {
            g_playerEntity.unk_bf = 0;
            g_playerEntity.action_state = 2;
            g_playerEntity.unk_8c = 3;
            g_playerEntity.move_speed_current = 0;
            g_playerEntity.attackAnim++;
        }
        return;
    case 2:
        if ((g_main_state_flags & MSF_OBJECT_PUSH) == 0) {
            g_playerEntity.unk_bf = 0;
            g_playerEntity.action_state = 3;
            g_playerEntity.unk_8c = 0;
            g_playerEntity.move_speed_current = 0;
            g_playerEntity.attackAnim++;
            if (Rebirth_Position() < 0x20000) {
                g_playerEntity.unk_8c = 3;
                g_playerEntity.animation_frame_id = 0x20;
                Rebirth_SetFrame(0x20);
            }
            Rebirth_Step(0, 0x400);
            return;
        }
        if (g_playerEntity.animation_frame_id == 0x10) {      // 0x20ac0e4: the object's scrape, as the PC's
            const unsigned char sndId = (unsigned char)(0x17 - ((*(unsigned char*)(DAT_00ae9ee8 + 1) & 0x40) == 0));
            Play3DSnd(2, sndId, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
        }
        Rebirth_Step(0, 0x400);
        if (0x24 < g_playerEntity.animation_frame_id) {
            g_playerEntity.animation_frame_id = 0x10;
            Rebirth_SetFrame(0x10);
            g_playerEntity.unk_8c = 3;
        }
        if (g_playerEntity.animation_frame_id < 0x1c) {
            g_playerEntity.move_speed_current = 0x32;
            rbg_add_speed(0);         // 0x1ffd504 (RebirthGun.inc)
        }
        return;
    case 3:
        if (Rebirth_Step(0, 0x200) != 0) {
            ((unsigned char*)&g_message_flags)[0] |= 0x40;
            rba_done();
        }
        return;
    default:
        return;
    }
}

// player_ctrl_frame1's states that are the DS's own in REBIRTH MODE.
static bool Rebirth_PlayerActs(void)
{
    if (!Rebirth_PlayerDS()) return false;
    switch (g_playerEntity.action_behavior) {
    case 0x0a: case 0x11: rba_stairs(); return true;
    case 0x0b: rba_climb(); return true;
    case 0x0c: rba_interact(); return true;
    case 0x10: rba_push(); return true;
    default: return false;
    }
}
