// ============================================================================
// RebirthScene.inc - REBIRTH MODE: the player in scenes (the player's state 8)
// as Deadly Silence plays it. Included in PlayerAnimations.cpp before the PC's
// ten scene behaviours (player_scd_behavior_00..09, table 0x004beca0); each DS
// twin below is entered from the top of its PC routine and returns false when
// the PC routine must run after all.
//
// The DS has no room animations (Research/DS_Rebirth/DS_SCENES.md): a pose
// command (0x84 / 0x85) gives the player a move of its own list, parked until
// the player's update (0x20a7eb0), and the ten behaviours - table 0x2121e90:
// 20ad480 20acff8 20acde4 20acb28 20ac970 20ac7dc 20ac6c0 20ac5f0 20ac550
// 20ac488 - are the PC's line for line except that each steps the one DS move
// (0x20ac39c) where the PC picks among four animation lists, the walks play
// the shared moves 0x8002 / 0x8003 / 0x8004 / 0x8005 / 0x8000, the footsteps
// are the DS's frames and floors (0x20ac214), and a walk that arrives goes
// through one more stage that plays the last tread.
//
// The dispatcher (0x20ad570) is the PC's player_state_08: the handler, again
// when the scene flags' bit 1 is set, the hand refresh on bit 2. (Its first
// line, 0x20ad928(1) when +10 == 1, copies the equipped item's number for the
// knife; and 0x20a840c / 0x20b51f0 after the handler are the head-turn and
// collision the PC's update does elsewhere. None has a line here.)
//
// What the pose command must leave (RoomEvents.cpp): g_rebirthScenePending =
// the DS move (0x8000 + n shared, or a move of the side's list), or -1 when
// the command has no DS pairing; and, when it has one, the DS scene number in
// attackAnim (as the DS's own script byte is) - behaviour 1 sorts on it.
// ============================================================================
#ifdef RE1DC_DIRECT_OPENING_TEST
#include <math.h>

void Rebirth_Play(int move);                                        // RebirthPlayer.cpp (0x20adad0)
void Rebirth_SetFrame(int f);
void Rebirth_SetEnd(void);
void Rebirth_Footstep(int kind);                                    // 0x20ac214
int  Rebirth_Side(void);
int  Rebirth_MoveNow(void);                                         // the DS move playing (+4), -1 none
void Rebirth_Forget(void);                                          // +4 = 0x7fff: the next Rebirth_Play starts its move again
int  Rebirth_StepPlain(unsigned int mode, int blendStep);           // 0x2075738 as it is (no 0x80: a loop wraps to frame 0)
int  Rebirth_StepRootPlain(unsigned int mode, int blendStep, unsigned int flags);  // 0x2090fc4 -> 0x2090c30(.., 0)

#define RBS_TAKEN (-2)                      // g_rebirthScenePending once the player's update has taken it
static int s_rbsMove = -1;                  // the pose command's DS move, -1: it has none (the PC animation plays)

static bool rbs_active(void)
{
    return Rebirth_PlayerDS();
}

// 0x20a7eb0, the part for a parked pose command: play the move (0x20adad0),
// the frame position = +0xa2 << 12, or the move's end when the scene flags
// say backwards. (The state bytes it also copies are already the player's:
// our event command writes them straight.)
static void rbs_pending(void)
{
    if (g_rebirthScenePending == RBS_TAKEN) return;
    s_rbsMove = g_rebirthScenePending;
    g_rebirthScenePending = RBS_TAKEN;
    if (s_rbsMove < 0) return;
    if (g_rebirthSceneForce != 0) {         // 0x84 with operand byte 3 & 0x80: +4 = 0x7fff first
        g_rebirthSceneForce = 0;
        Rebirth_Forget();
    }
    Rebirth_Play(s_rbsMove);
    Rebirth_SetFrame(g_playerEntity.animation_frame_id);
    if ((g_playerEntity.unk_e0 & 1) != 0) Rebirth_SetEnd();
}

// 0x20ac39c: one step of the move playing - with its root motion on all
// three axes (0x2090fc4, flags 7) when 0x2059ab0 finds the move in the
// side's list 0x212d010 (men 0x211d570, women 0x211d584), else plain
// (0x2075738). Then 0x20adf5c(0), the DS's own placing of the model in the
// hand - no twin, the PC's weapon joint does that for us.
static int rbs_step(unsigned int mode, int blendStep)
{
    static const short rootMoves[2][9] = {
        { 0x13, 0x51, 0x52, 0x53, 0x54, 0x5b, 0x67, 0xb4, 0x8e },      // 0x211d570
        { 0x14, 0x4e, 0x4f, 0x50, 0x51, 0x58, 0x9d, 0x64, 0x7e },      // 0x211d584
    };
    const int move = Rebirth_MoveNow();
    const short* list = rootMoves[Rebirth_Side() != 0 ? 1 : 0];
    for (int k = 0; k < 9; k++) {
        if (list[k] == move) return Rebirth_StepRootPlain(mode, blendStep, 7);
    }
    return Rebirth_StepPlain(mode, blendStep);
}

// The step's mode in the walks and the idle (loop; backwards when the scene
// flags' bit 0 is set) and in the poses (once; back to the start).
static unsigned int rbs_loop(void) { return (g_playerEntity.unk_e0 & 1) != 0 ? 3u : 1u; }
static unsigned int rbs_once(void) { return (g_playerEntity.unk_e0 & 1) != 0 ? 2u : 0u; }

// 0x1ffd504, the DS's add-speed on the player: (move_speed_current, 0, 0)
// turned by the facing plus the offset (0x1ff84ac), each product divided by
// 0x1000 toward zero (0x1ff834c), kept as the speed and added to the place.
// (As entities/RebirthZombie1.inc dsz_add_speed: the PC's Add_speedXZ comes
// out one short along an axis.)
static int rbs_sin(int a) { return (int)lrintf(sinf((float)(a & 0xfff) * (6.2831853f / 4096.0f)) * 4096.0f); }
static void rbs_add_speed(int angleOffset)
{
    Entity* const e = (Entity*)&g_playerEntity;
    const int a = g_playerEntity.directionAngle + angleOffset;
    const int v = (short)g_playerEntity.move_speed_current;
    e->speed.x = (short)((rbs_sin(a + 0x400) * v) / 0x1000);
    e->speed.y = 0;
    e->speed.z = (short)((-rbs_sin(a) * v) / 0x1000);
    g_playerEntity.scaMatrixData.localMatrix.t[0] += e->speed.x;
    g_playerEntity.scaMatrixData.localMatrix.t[1] += e->speed.y;
    g_playerEntity.scaMatrixData.localMatrix.t[2] += e->speed.z;
}

// The scripted target, where the DS and the PC both keep it for the turns.
static void rbs_target(void)
{
    g_playerPosScratch.x = (int)g_playerEntity.unk_c6;
    g_playerPosScratch.z = (int)g_playerEntity.unk_c8;
    g_playerPosScratch.y = 0;
}

static int rbs_distance(void)
{
    const int dz = g_playerEntity.scaMatrixData.localMatrix.t[2] - (int)g_playerEntity.unk_c8;
    const int dx = g_playerEntity.scaMatrixData.localMatrix.t[0] - (int)g_playerEntity.unk_c6;
    return SquareRoot0(dx * dx + dz * dz);
}

// Back to the control state (the four state bytes 1 / 0 / 0 / 0).
static void rbs_release(void)
{
    g_playerEntity.animationId     = 1;
    g_playerEntity.animFrameId     = 0;
    g_playerEntity.action_behavior = 0;
    g_playerEntity.action_state    = 0;
}

// 0x20ac360 / 0x20ac324 / 0x20ac2e8: the tread of the walk (frames 7 and
// 0x15), the run (7 and 0x11, the run's sound) and the walk back (8 and 0x16).
static void rbs_tread_walk(void)
{
    if (g_playerEntity.animation_frame_id == 7 || g_playerEntity.animation_frame_id == 0x15) Rebirth_Footstep(0);
}
static void rbs_tread_run(void)
{
    if (g_playerEntity.animation_frame_id == 7 || g_playerEntity.animation_frame_id == 0x11) Rebirth_Footstep(1);
}
static void rbs_tread_back(void)
{
    if (g_playerEntity.animation_frame_id == 8 || g_playerEntity.animation_frame_id == 0x16) Rebirth_Footstep(0);
}

// The turn on the spot that opens behaviours 2 and 3 (their stages 0 and 1):
// the walk's tread, the turn by the script's step, a step of the move, and
// on to stage 2 once the target is within 0x16a.
static void rbs_turn_to_target(void)
{
    rbs_tread_walk();
    rbs_target();
    g_playerEntity.directionAngle = (short)((g_playerEntity.directionAngle +
        (short)turn_toward_target(&g_playerPosScratch, (short)g_playerEntity.unk_de)) & 0xfff);
    rbs_step(rbs_loop(), 0x400);
    if (turn_toward_target(&g_playerPosScratch, 0x16a) == 0) {
        g_playerEntity.action_state = 2;
    }
}

// ----------------------------------------------------------------------------
// 0x20ad480 - behaviour 0 (player_scd_behavior_00): the stand.
// DS: move 0x8000, looped (backwards on flag bit 0) - the PC plays animation
// 0 of the body list; stages 2-5 only go to 6 with one more step of the move
// playing (the PC reloads the weapon's animations and steps one of four
// lists); the frame counter is not cleared at the start.
// ----------------------------------------------------------------------------
static bool rbs_behavior_00(void)
{
    rbs_pending();
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.unk_bf       = 0;
        g_playerEntity.attackAnim   = 0;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c       = 3;
        Rebirth_Play(0x8000);
        // fall through
    case 1:
        rbs_step(rbs_loop(), 0x400);
        break;
    case 2:
    case 3:
    case 4:
    case 5:
        g_playerEntity.action_state = 6;
        rbs_step(0, 0x400);
        break;
    default:
        break;
    }
    return true;
}

// 0x20ac400: a pose that ends with the script's turn still set leaves the
// player on the last frame of move 0x95 (men) / 0x7f (women), no blend.
static void rbs_pose_finish(void)
{
    if (g_playerEntity.unk_de == 0) return;
    Rebirth_Play(Rebirth_Side() != 0 ? 0x7f : 0x95);
    Rebirth_SetEnd();
    g_playerEntity.unk_8c = 0;
    rbs_step(0, 0x1000);
}

// ----------------------------------------------------------------------------
// 0x20acff8 - behaviour 1 (player_scd_behavior_01): the pose.
// DS: stages 1-4 all step the one move the command gave (blend step 0x200;
// once, or back to the start on flag bit 0) where the PC steps four lists;
// the end adds the script's turn (masked) and runs 0x20ac400; a repeat (flag
// 0x10) restarts on the move's frame of 0x2059b70; a scene number of 0x3e
// and up plays 0x8028; and, DS only, move 0xc is held in stages 7-9 (in to
// frame 0x10, then frames 0x10..0x24 looping). The frame counter is not
// cleared at the start. False (the PC's animation) when the command has no
// DS pairing.
// ----------------------------------------------------------------------------
static bool rbs_behavior_01(void)
{
    rbs_pending();
    if (s_rbsMove < 0) return false;

    // (0x20ad9a8, called here, only works out men / women.)
    if (g_playerEntity.action_state == 0 && Rebirth_MoveNow() == 0xc) {
        g_playerEntity.action_state = 7;
    }

    const unsigned char stage = g_playerEntity.action_state;
    switch (stage) {
    case 0:
        g_playerEntity.move_speed_current = 0;
        g_playerEntity.unk_8c             = 7;
        g_playerEntity.unk_bf             = 0;
        g_playerEntity.action_state       = 1;
        if ((g_playerEntity.unk_e0 & 0x20) != 0) {
            g_playerEntity.unk_8c = 0;
        }
        if (g_playerEntity.attackAnim < 0x3e) {
            if (g_playerEntity.attackAnim < 0x10) {
                const unsigned int idx = g_playerEntity.attackAnim;     // 0x2121e70, the PC's g_ScdAnimRemap
                g_playerEntity.action_state = g_ScdAnimRemap[idx * 2] + 1;
                g_playerEntity.attackAnim   = g_ScdAnimRemap[idx * 2 + 1];
            } else {
                g_playerEntity.action_state = 3;
            }
        } else {
            g_playerEntity.action_state = 4;
            g_playerEntity.attackAnim   = g_playerEntity.attackAnim - 0x3e;
            Rebirth_Play(0x8028);
        }
        g_playerEntity.attackDirection = 1;
        break;

    case 1:
    case 2:
    case 3:
    case 4:
        {
            // flag 0x80: every other update only
            bool step = (g_playerEntity.unk_e0 & 0x80) == 0;
            if (!step) {
                const short was = (short)g_playerEntity.attackDirection;
                g_playerEntity.attackDirection = (unsigned short)(was - 1);
                step = was != 0;
            }
            if (!step) {
                g_playerEntity.attackDirection = 1;
                break;
            }
            if (rbs_step(rbs_once(), 0x200) != 0) {
                g_playerEntity.action_state = 5;
                g_playerEntity.directionAngle =
                    (short)((g_playerEntity.directionAngle + (short)g_playerEntity.unk_de) & 0xfff);
                if (stage == 2) g_playerEntity.attackAnim = g_playerEntity.attackAnim + 5;
                if (stage == 4) g_playerEntity.attackAnim = g_playerEntity.attackAnim + 0x3e;
                rbs_pose_finish();
            }
        }
        break;

    case 5:
        Flg_on((int)g_SysFlags, g_playerEntity.scd_anim_param);
        g_playerEntity.unk_de = 0;
        if ((g_playerEntity.unk_e0 & 0x10) != 0) {
            const int move = Rebirth_MoveNow();
            g_playerEntity.action_state = 0;
            const int frame = Rebirth_SceneRepeatFrame(move, Rebirth_Side() != 0 ? 1 : 0);
            if (frame >= 0) {
                g_playerEntity.animation_frame_id = (unsigned char)frame;
                Rebirth_SetFrame(frame);
            }
        }
        break;

    case 7:
        g_playerEntity.action_state = 8;
        g_playerEntity.unk_8c       = 3;
        // fall through
    case 8:
        rbs_step(rbs_once(), 0x400);
        if (g_playerEntity.animation_frame_id > 0xf) {
            g_playerEntity.unk_bf             = 0;
            g_playerEntity.action_state       = 9;
            g_playerEntity.unk_8c             = 3;
            g_playerEntity.move_speed_current = 0;
        }
        break;

    case 9:
        rbs_step(rbs_once(), 0x400);
        if (g_playerEntity.animation_frame_id > 0x24) {
            g_playerEntity.animation_frame_id = 0x10;
            Rebirth_SetFrame(0x10);
            g_playerEntity.unk_8c = 3;
        }
        break;

    default:        // 6: nothing
        break;
    }
    return true;
}

// ----------------------------------------------------------------------------
// 0x20acde4 - behaviour 2 (player_scd_behavior_02): turn to the target, walk
// to it.
// DS: move 0x8002 for the turn and the walk; the tread on frames 7 and 0x15
// in both (the PC: 8 and 0x16, the walk only); the turn's sum masked; within
// 150 the flag, and - unless the hold bit (0x80) is set - a stage 4 that
// plays the last tread and hands the player back (the PC hands back at once).
// ----------------------------------------------------------------------------
static bool rbs_behavior_02(void)
{
    rbs_pending();
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.unk_bf       = 0;
        g_playerEntity.attackAnim   = 2;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c       = 3;
        Rebirth_Play(0x8002);
        rbs_turn_to_target();
        break;
    case 1:
        rbs_turn_to_target();
        break;

    case 2:
        g_playerEntity.unk_bf       = 0;
        g_playerEntity.attackAnim   = 2;
        g_playerEntity.action_state = 3;
        g_playerEntity.unk_8c       = 3;
        Rebirth_Play(0x8002);
        // fall through
    case 3:
        rbs_tread_walk();
        entity_apply_walk_speed(0x5d);                  // 0x20552f0
        rbs_target();
        entity_rotate_toward_target(&g_playerPosScratch, g_playerEntity.unk_de);
        rbs_step(rbs_loop(), 0x400);
        rbs_add_speed(0);
        if (rbs_distance() > 0x95) break;
        Flg_on((int)g_SysFlags, g_playerEntity.scd_anim_param);
        if ((g_playerEntity.healthStatusFlags & 0x80) != 0) break;
        g_playerEntity.action_state = 4;
        break;

    case 4:
        Rebirth_Footstep(0);
        rbs_release();
        break;

    default:
        break;
    }
    return true;
}

// ----------------------------------------------------------------------------
// 0x20acb28 - behaviour 3 (player_scd_behavior_03): turn, run to the target,
// slow to a stop.
// DS: the turn on move 0x8002 (with the walk's tread), the run on 0x8005 with
// the run's tread on frames 7 and 0x11 (the PC: 0 and 10), the stop on
// 0x8000; the last stage plays a run tread before it hands back.
// ----------------------------------------------------------------------------
static bool rbs_behavior_03(void)
{
    rbs_pending();
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.unk_bf       = 0;
        g_playerEntity.attackAnim   = 2;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c       = 3;
        Rebirth_Play(0x8002);
        rbs_turn_to_target();
        break;
    case 1:
        rbs_turn_to_target();
        break;

    case 2:
        g_playerEntity.move_speed_current = 0xd2;
        g_playerEntity.unk_bf             = 0;
        g_playerEntity.attackAnim         = 3;
        g_playerEntity.action_state       = 3;
        g_playerEntity.unk_8c             = 3;
        Rebirth_Play(0x8005);
        // fall through
    case 3:
        rbs_tread_run();
        rbs_target();
        entity_rotate_toward_target(&g_playerPosScratch, g_playerEntity.unk_de);
        rbs_step(rbs_loop(), 0x400);
        rbs_add_speed(0);
        if (rbs_distance() > 0xf9) break;
        if ((g_playerEntity.healthStatusFlags & 0x80) != 0) {
            Flg_on((int)g_SysFlags, g_playerEntity.scd_anim_param);
            break;
        }
        g_playerEntity.action_state = 4;
        break;

    case 4:
        g_playerEntity.unk_bf          = 0;
        g_playerEntity.attackAnim      = 0;
        g_playerEntity.action_state    = 5;
        g_playerEntity.unk_8c          = 3;
        g_playerEntity.attackDirection = 0;
        Rebirth_Play(0x8000);
        // fall through
    case 5:
        rbs_step(rbs_loop(), 0x400);
        g_playerEntity.attackDirection = (unsigned short)(g_playerEntity.attackDirection + 1);
        if ((short)g_playerEntity.attackDirection > 3) {
            g_playerEntity.action_state = 6;
        }
        *(short*)&g_playerEntity.move_speed_current -= 0x1e;
        rbs_add_speed(0);
        break;

    case 6:
        Rebirth_Footstep(1);
        rbs_release();
        Flg_on((int)g_SysFlags, g_playerEntity.scd_anim_param);
        break;

    default:
        break;
    }
    return true;
}

// The walk backwards of behaviours 4 and 5: the tread, the facing turned
// about for the turn to the target and turned back (both masked on the DS),
// a step, the speed added backwards, and within 100 the flag and - unless
// the hold bit is set - stage 2.
static void rbs_walk_back(void)
{
    rbs_target();
    g_playerEntity.directionAngle = (short)((g_playerEntity.directionAngle + 0x800) & 0xfff);
    entity_rotate_toward_target(&g_playerPosScratch, g_playerEntity.unk_de);
    g_playerEntity.directionAngle = (short)((g_playerEntity.directionAngle - 0x800) & 0xfff);
    rbs_step(rbs_loop(), 0x400);
    rbs_add_speed(0x800);
    if (rbs_distance() < 100) {
        Flg_on((int)g_SysFlags, g_playerEntity.scd_anim_param);
        if ((g_playerEntity.healthStatusFlags & 0x80) == 0) {
            g_playerEntity.action_state = 2;
        }
    }
}

// ----------------------------------------------------------------------------
// 0x20ac970 - behaviour 4 (player_scd_behavior_04): walk backwards to the
// target.
// DS: move 0x8003; the tread on frames 8 and 0x16; the speed is 0x3c and
// then + 4 (the same always-true test as the PC's, which ends on 0x40 too);
// arriving goes to a stage 2 that plays a tread and hands back.
// ----------------------------------------------------------------------------
static bool rbs_behavior_04(void)
{
    rbs_pending();
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf             = 0;
        g_playerEntity.action_state       = 1;
        g_playerEntity.unk_8c             = 3;
        g_playerEntity.attackAnim         = 3;
        Rebirth_Play(0x8003);
    } else if (g_playerEntity.action_state != 1) {
        if (g_playerEntity.action_state == 2) {
            Rebirth_Footstep(0);
            rbs_release();
        }
        return true;
    }
    rbs_tread_back();
    g_playerEntity.move_speed_current = 0x3c;
    if (g_playerEntity.animation_frame_id > 4 || g_playerEntity.animation_frame_id < 8) {
        g_playerEntity.move_speed_current = (unsigned short)(g_playerEntity.move_speed_current + 4);
    }
    rbs_walk_back();
    return true;
}

// ----------------------------------------------------------------------------
// 0x20ac7dc - behaviour 5 (player_scd_behavior_05): the slow walk backwards.
// DS: move 0x8004, speed 0x1d; the tread on frames 8 and 0x16 (the PC: 7 and
// 0x1b, on the frame's second tick); the stage 2 with its tread.
// ----------------------------------------------------------------------------
static bool rbs_behavior_05(void)
{
    rbs_pending();
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf             = 0;
        g_playerEntity.action_state       = 1;
        g_playerEntity.unk_8c             = 3;
        g_playerEntity.attackAnim         = 2;
        g_playerEntity.move_speed_current = 0x1d;
        Rebirth_Play(0x8004);
    } else if (g_playerEntity.action_state != 1) {
        if (g_playerEntity.action_state == 2) {
            Rebirth_Footstep(0);
            rbs_release();
        }
        return true;
    }
    rbs_tread_back();
    rbs_walk_back();
    return true;
}

// ----------------------------------------------------------------------------
// 0x20ac6c0 - behaviour 6 (player_scd_behavior_06): turn on the spot to the
// target.
// DS: move 0x8002 with the walk's tread; the end plays a tread before it
// hands back. The 0x38 a frame and the closing test are the PC's.
// ----------------------------------------------------------------------------
static bool rbs_behavior_06(void)
{
    rbs_pending();
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.unk_bf       = 0;
        g_playerEntity.attackAnim   = 2;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c       = 3;
        Rebirth_Play(0x8002);
    } else if (g_playerEntity.action_state != 1) {
        if (g_playerEntity.action_state == 2) {
            Rebirth_Footstep(0);
            rbs_release();
            Flg_on((int)g_SysFlags, g_playerEntity.scd_anim_param);
        }
        return true;
    }
    rbs_tread_walk();
    rbs_target();
    entity_rotate_toward_target(&g_playerPosScratch, 0x38);
    rbs_step(rbs_loop(), 0x400);
    if (turn_toward_target(&g_playerPosScratch, (short)g_playerEntity.unk_de) == 0) {
        g_playerEntity.action_state = 2;
    }
    return true;
}

// ----------------------------------------------------------------------------
// 0x20ac5f0 - behaviour 7 (player_scd_behavior_07): a pose played once with
// the script's turn added every update.
// DS: the command's move (once, or back to the start on flag bit 0); the
// flag is raised once, when the move ends (the PC raises it every update of
// stage 2); the turn's sum masked. False when the command has no DS pairing.
// ----------------------------------------------------------------------------
static bool rbs_behavior_07(void)
{
    rbs_pending();
    if (s_rbsMove < 0) return false;
    bool step = g_playerEntity.action_state == 1;
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.unk_bf       = 0;
        g_playerEntity.attackAnim   = g_playerEntity.attackAnim - 5;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c       = 3;
        step = true;
    }
    if (step && rbs_step(rbs_once(), 0x400) != 0) {
        g_playerEntity.action_state = 2;
        Flg_on((int)g_SysFlags, g_playerEntity.scd_anim_param);
    }
    g_playerEntity.directionAngle =
        (short)((g_playerEntity.directionAngle + (short)g_playerEntity.unk_de) & 0xfff);
    return true;
}

// ----------------------------------------------------------------------------
// 0x20ac550 - behaviour 8 (player_scd_behavior_08): a pose played once.
// DS: the command's move, forward; stage 2 raises the flag once and goes to
// a stage 3 that does nothing (the PC raises it every update). False when
// the command has no DS pairing.
// ----------------------------------------------------------------------------
static bool rbs_behavior_08(void)
{
    rbs_pending();
    if (s_rbsMove < 0) return false;
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.unk_bf       = 0;
        g_playerEntity.attackAnim   = g_playerEntity.attackAnim - 5;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c       = 3;
        // fall through
    case 1:
        if (rbs_step(0, 0x400) != 0) {
            g_playerEntity.action_state = 2;
        }
        break;
    case 2:
        g_playerEntity.action_state = 3;
        Flg_on((int)g_SysFlags, g_playerEntity.scd_anim_param);
        break;
    default:
        break;
    }
    return true;
}

// ----------------------------------------------------------------------------
// 0x20ac488 - behaviour 9 (player_scd_behavior_09): a pose played backwards,
// then the player handed back.
// DS: the command's move put on its end and run back to the start (mode 2).
// False when the command has no DS pairing.
// ----------------------------------------------------------------------------
static bool rbs_behavior_09(void)
{
    rbs_pending();
    if (s_rbsMove < 0) return false;
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.unk_bf       = 0;
        g_playerEntity.attackAnim   = g_playerEntity.attackAnim - 5;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c       = 3;
        Rebirth_SetEnd();
    } else if (g_playerEntity.action_state != 1) {
        if (g_playerEntity.action_state == 2) {
            rbs_release();
            Flg_on((int)g_SysFlags, g_playerEntity.scd_anim_param);
        }
        return true;
    }
    g_playerEntity.action_state = (unsigned char)(g_playerEntity.action_state + rbs_step(2, 0x400));
    return true;
}

#endif // RE1DC_DIRECT_OPENING_TEST
