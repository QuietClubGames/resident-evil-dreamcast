// ============================================================================
// RebirthWasp.inc - REBIRTH MODE: Deadly Silence's wasp (DS 0x203113c-
// 0x20333dc, update 0x2033298). Included at the end of Wasp.cpp; entered from
// wasp_update while DSW is true (one hook: the DS has its own state and
// behaviour tables, 0x211c7b0 / 0x211c7c0, the PC routines are not touched).
// Research/DS_Rebirth/wasp_diff.md lists each DS routine against its PC twin.
//
// The DS wasp is the PC wasp's program with these changes:
//  - its move is the animation number (0x20559cc), one frame an update,
//    looping (0x2075738 mode 1); the wings are not flickered by the code;
//  - the DS add-speed (0x1ffd504) everywhere the PC has Add_speedXZ;
//  - the nest tests bits 0x30 of the kind, where the PC tests the high nibble;
//    bits 4 and 8 of the kind are the DS's own (below);
//  - the sting and the pin do 4 (8 for the big one) and 8, with no second-
//    game increase; both ask "is the player free" (0x20ad804), not only the
//    hit flag;
//  - the pin: the wasp is put ON the player, turned the other way, and moves
//    by its move's root motion (0x209109c, flags 5); afterwards it is not
//    killed outright but goes down (state 2) with the "it stung" byte set;
//  - shot down, it falls with gravity, rolling, then lies in its pool for
//    1000 updates, blinks and goes (or is squashed sooner); the PC's drops
//    straight and lies for ever. Its death flag is set as soon as it goes
//    down (unless kind bit 8 says it was already);
//  - a kind with bit 4 does not come back from the nest: its body is removed;
//  - the shadow keeps its set-up size (the PC resizes it by height);
//  - the room's action zones of type 0x11 (flags 0x40, not 0x80) stop it in x
//    (0x203113c), and room 0xd03 keeps it out of one corner (the update).
//
// The DS body's fields sit 0x10 above the PC's (the WA_ names: +0x186 bob,
// +0x188 distance ...); its own three are below. DS nodes: 0 the wasp, 1 obj1
// (part 0), 2 obj10 (part 9), 3-10 obj2-obj9 (parts 1-8); so node 9 is part 7
// and nodes 3-6 parts 1-4, the wings.
// ============================================================================

// DS +0x42 / +0x46: the turn about x and about z (ours 0x72, 0x76); +0x4a the
// speed's y (ours 0x7a).
#define DSW_ROT_X   (*(short*)        ((char*)ENTITY + 0x72))
#define DSW_ROT_Z   (ENTITY->angle_z)
// DS +0x196: set by the pin, the wasp then goes down without the roll and the
// first spray. DS +0x198: the count before the lying body goes (1000), 0 when
// not counting; while it counts the pool's "shown" byte (+0xb, ours
// has_enter_switch_zone) is the blink's. (DS +0x19a, "gone by the count: no
// spray", is the PC's sound latch byte, WA_SND_LATCH.)
#define DSW_STUNG   (*(unsigned char*) ((char*)ENTITY + 0x186))
#define DSW_FADE    (*(unsigned short*)((char*)ENTITY + 0x188))

static void dsw_state_init(void);       // 0x20333dc -> 0x2031214
static void dsw_state_run(void);        // 0x2032fe4
static void dsw_state_damaged(void);    // 0x2031acc
static void dsw_state_death(void);      // 0x20315b4
static void dsw_behavior_nest(void);    // 0x2032d60
static void dsw_behavior_takeoff(void); // 0x2032c9c
static void dsw_behavior_hover(void);   // 0x2032968
static void dsw_behavior_sting(void);   // 0x20327e8
static void dsw_behavior_victory(void); // 0x20325dc
static void dsw_behavior_grab(void);    // 0x2032118
static void dsw_behavior_emerge(void);  // 0x20324cc

// The pin: set by the wasp (dsw_behavior_grab) when it puts the player in
// state 5 / 7; RebirthWasp_PlayerStung answers only while it is set.
bool g_rebirthWaspSting = false;

// 0x20ad804, as the zombie's dsz_player_free (RebirthZombie3.inc): the player
// not hit, alive, in its control state, no scene or menu flag.
// Not mapped: two bytes at 0x2147cc0 + 0x542 / + 0x543 the DS also wants 0.
static bool dsw_player_free(void)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return false;
    if (g_playerEntity.health < 0) return false;
    if (g_playerEntity.animationId != 1) return false;
    return (g_main_state_flags & 0x01000900) == 0;
}

// 0x20559cc -> 0x20a0490: the animation number is the move; another one
// starts it from frame 0.
static void dsw_move(int move)
{
    if (ENTITY->animationId == (unsigned char)move) return;
    ENTITY->animationId = (unsigned char)move;
    RebirthEnemy_Force(move);
}

// 0x20311c0(node, group): billboard type 0 at a DS node (0x209fbf0), the
// offset whatever is in the place scratch. The DS's 0x20182bc ors the kind's
// blood colour into the group; the PC wasp's calls carry it as 0x10, kept.
static void dsw_billboard(int node, int group)
{
    static const signed char part[11] = { -1, 0, 9, 1, 2, 3, 4, 5, 6, 7, 8 };
    void* m = (void*)&ENTITY->scaMatrixData.localMatrix;
    if (node > 0 && node < 11 && part[node] < ENTITY->jointCount) m = (void*)&ENTITY->jointsStructs[part[node]].world;
    Effect_CreateBillboard(0, (unsigned char)(0x10 | (group & 7)), 0, m, &g_playerPosScratch, 0);
}

// The DS wasp's sounds are numbers of its enemy sound archive: 0x42 the
// wings and 0x43 the squash, where the PC plays its sounds 0 and 2 (matched
// by use, not by a table); 0xc6, the sting of the pin, has no PC twin and is
// read from the disc (RebirthEnemy_SoundLoad; silent when it is not there).
static void dsw_snd(int se)
{
    if (se == 0x42) Snd_em(0);
    else if (se == 0x43) Snd_em(2);
    else RebirthEnemy_Sound(se);
}

// 0x2032448 (wasp_animate): the move looped, one frame an update; the
// result ("it came round") kept for the sting.
static void dsw_animate(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state       = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->death_timer        = 0;
        ENTITY->blend_counter      = 3;
    } else if (ENTITY->action_state != 1) {
        return;
    }
    WA_ANIM_DONE = (unsigned short)RebirthEnemy_Step(1, 0x400);
}

// ----------------------------------------------------------------------------
// 0x2031214 (wasp_state_init; 0x20333dc, the state table's entry, first puts
// the player's handler in 0x213af30 [7], sets the model up and sizes the
// shadow - g_rebirthWaspSting and the PC's quad stand for those).
// As the PC's, with: no move loaded yet (+0xa1 = 0xff, then 0x20559cc - its
// argument is lost in the listing; move 0, the nest's, is what the first
// behaviour asks for anyway); the turns about x and z cleared; +0x50 =
// 0x7fff (ours 0x80, the scene step - no reader in this code); the kind's
// big bit is masked off, not subtracted; +0xb = 1 and the three DS bytes
// cleared. The health is the PC's sum (20 for each size + 2 for each of three
// 0-7 draws; the DS draws four times and drops the first, as the PC).
// ----------------------------------------------------------------------------
static void dsw_state_init(void)
{
    WA_STATE_W = 0x101;
    WA_BEH_W   = 0;
    ENTITY->scaMatrixData.field_00 = 0;
    WA_DWELL   = 0;
    ENTITY->death_timer  = 0;
    ENTITY->hit_state    = 0;
    ENTITY->status_flags = 1;
    ENTITY->animationId  = 0xff;
    dsw_move(0);
    DSW_STUNG = 0;                      // the DS clears +0xec here, a byte nothing in its wasp code sets (see the note)
    WA_TOUCH = 0;
    WA_DRIFT = 0;
    WA_TIMER = 0x5A;
    ResetJointTransforms();             // ours: the PC's, before the first pose
    ENTITY->Sca_info = (unsigned int)(uintptr_t)wasp_sca_info_table[0];     // 0x211c790 -> 0x211c798: the PC's record
    WA_TILT = 0;
    ENTITY->move_step_x = 0x7fff;
    DSW_ROT_X = 0;
    DSW_ROT_Z = 0;
    if (WA_Y == 0) WA_Y = -4000;

    WA_BIG = 0;
    if ((ENTITY->behavior_flags & 2) != 0) {
        WA_TILT = 0x2000;
        ENTITY->behavior_flags &= 0xfd;
        WA_BIG = 1;
    }
    if (ENTITY->behavior_flags == 0x10) {
        WA_DWELL = (short)(((int)((unsigned short)rand() & 9)) * -30 + 800);
    }

    g_svecScratch.z = 0;
    g_svecScratch.y = 0;
    g_svecScratch.x = 0;
    g_animFrameIdSave = 0x606060;
    {
        const short half = (short)((WA_BIG + 1) * 100);
        FUN_004565f0(&g_svecScratch, (SVECTOR*)&ENTITY->pushVelocity, half, half);
    }

    rand();
    const unsigned short ra = (unsigned short)rand();
    const unsigned short rb = (unsigned short)rand();
    const unsigned short rc = (unsigned short)rand();
    ENTITY->health = (short)(((unsigned short)WA_BIG * 10 + (ra & 7) + (rb & 7) + 10 + (rc & 7)) * 2);

    RebirthEnemy_SoundLoad(0xc6);
    ENTITY->has_enter_switch_zone = 1;
    DSW_FADE = 0;
}

// ----------------------------------------------------------------------------
// 0x203113c: the room's action zones of type 0x11 whose flags have 0x40 and
// not 0x80 stop the wasp: inside one, its x goes back to what it was before
// this update (only x).
// ----------------------------------------------------------------------------
static void dsw_zone_stop(void)
{
    for (unsigned char* e = g_RoomActionTable; e <= (unsigned char*)g_RoomActionTail; e += 12) {
        if (e[0] != 0x11 || (e[1] & 0x80) != 0 || (e[1] & 0x40) == 0) continue;
        const unsigned short* zone = *(const unsigned short**)(e + 8);
        if (zone == NULL) continue;
        if ((unsigned int)(WA_X - (int)zone[0]) <= (unsigned int)zone[2] &&
            (unsigned int)(WA_Z - (int)zone[1]) <= (unsigned int)zone[3]) {     // 0x1ffaa3c, the PC's 0x0041b3c0
            WA_X = (int)ENTITY->position.x;
            return;
        }
    }
}

// 0x2032f28 (wasp_behavior_dispatch): as the PC's.
static void dsw_behavior_dispatch(void)
{
    static void (* const table[7])(void) = {                    // 0x211c7c0
        dsw_behavior_nest, dsw_behavior_takeoff, dsw_behavior_hover, dsw_behavior_sting,
        dsw_behavior_victory, dsw_behavior_grab, dsw_behavior_emerge,
    };
    const unsigned char path = (unsigned char)entity_pathfind_update();
    g_animFrameIdSave = path;
    if ((path & 0xFE) == 0) {
        WA_PATH_B = (unsigned char)(WA_PATH_B & 0xFE);
        WA_PATH_W = (unsigned short)(WA_PATH_W | (unsigned short)(g_animFrameIdSave & 1));
    }
    WA_TURN_SLOW = (int)(short)turn_toward_target(WASP_PLAYER_T, 0x100);
    g_entity_bkp = (unsigned int)(int)(short)turn_toward_target(WASP_PLAYER_T, 0x200);
    if (ENTITY->action_behavior < 7) table[ENTITY->action_behavior]();
}

// ----------------------------------------------------------------------------
// 0x2032fe4 (wasp_state_run). As the PC's, with: the place before this
// update kept (+0x3c.. as shorts, ours `position`); the zone stop after the
// behaviour; no resizing of the shadow.
// (0x200176c's range argument is lost in the listing; the PC's 4000.)
// ----------------------------------------------------------------------------
static void dsw_state_run(void)
{
    if (g_playerEntity.health < 0 && ENTITY->action_behavior != 4) {
        WA_BOB   = 0x23;
        WA_CLIMB = 1;
        WA_SPEED = wasp_hover_speed();
        ENTITY->ignore_player_flag = 0;
        WA_BEH_W = 4;
    }
    if (WA_COLL != 0) {
        ENTITY->angle = (short)(ENTITY->angle + (short)turn_toward_target(WASP_PLAYER_T, 0x80));
    }
    WA_DIST = (unsigned short)
              ((unsigned short)abs(g_playerEntity.scaMatrixData.localMatrix.t[2] - WA_Z)
             + (unsigned short)abs(g_playerEntity.scaMatrixData.localMatrix.t[0] - WA_X));
    ENTITY->position.x = (short)WA_X;
    ENTITY->position.y = (short)WA_Y;
    ENTITY->position.z = (short)WA_Z;

    if (ENTITY->ignore_player_flag == 0) {
        WA_DRIFT = (short)(WA_DRIFT + 1);
        WA_SPEED = (short)(WA_SPEED + 2);
        if (WA_DRIFT > 0x1C && (short)turn_toward_target(WASP_PLAYER_T, 0x100) != 0) {
            ENTITY->angle = (short)(ENTITY->angle + (short)turn_toward_target(WASP_PLAYER_T, 0x80));
            WA_SPEED = (short)(WA_SPEED - 8);
        }
        if (WA_SPEED < 0x1E) {
            WA_SPEED = wasp_hover_speed();
            ENTITY->angle = (short)(ENTITY->angle - (short)turn_toward_target(WASP_PLAYER_T, 0x200));
        }
        if (WA_SPEED > 400) WA_SPEED = 400;
        dsw_behavior_dispatch();
        dsw_zone_stop();
    } else if (ENTITY->ignore_player_flag == 1) {
        dsw_behavior_dispatch();
        dsw_zone_stop();
    }

    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1F);
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | ENTITY_STATUS_ALIGNED);
    if (WA_Y < -4000) {
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1F);
        entity_check_alert_range(4000);
    }
    if (WA_Y > -1000) {
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1F);
        entity_check_visual_range(4000);
    }
}

// ----------------------------------------------------------------------------
// 0x2032d60 (wasp_behavior_nest), move 0. The kind is sorted on bits 0x30
// (the PC: the high nibble, and "above 0x1f"), so the DS's own bits 4 and 8
// leave a loose wasp loose - but only kind 0 exactly wakes by distance; any
// other loose kind takes the timer's way, as the PC's.
// ----------------------------------------------------------------------------
static void dsw_behavior_nest(void)
{
    ENTITY->hit_state = 1;
    dsw_move(0);
    dsw_animate();

    const unsigned char kind = ENTITY->behavior_flags;
    if ((kind & 0x30) == 0) {
        bool go = false;
        if (kind == 0) {
            go = WA_DIST < 5000;
        } else {
            const short t = WA_TIMER;
            WA_TIMER = (short)(t - 1);
            go = t != 0;
        }
        if (go) {
            ENTITY->hit_state = 0;
            WA_BEH_W = 1;
            WA_TIMER = 0x5A;
            ENTITY->behavior_flags = (unsigned char)(ENTITY->behavior_flags | 0x20);
            WA_SPEED = 0x32;
        }
    } else if ((kind & 0x20) == 0) {
        if ((kind & 1) == 0) {
            const short dwell = WA_DWELL;
            WA_DWELL = (short)(dwell - 1);
            if (dwell == 0 || WA_DIST < 4000) ENTITY->behavior_flags = 0x11;
        } else {
            WA_BEH_W = 6;
            WA_SPEED = 0x1E;
            WA_DWELL = 0;
            ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 2);
        }
    } else {
        ENTITY->hit_state = 0;
        wasp_enter_hover();
        WA_SPEED = wasp_hover_speed();
    }
}

// 0x2032c9c (wasp_behavior_takeoff), move 1: the PC's, on the DS add-speed.
static void dsw_behavior_takeoff(void)
{
    dsw_move(1);
    WA_SPEED = (short)(WA_SPEED + 1);
    dsw_animate();
    ENTITY->angle = (short)(ENTITY->angle + 0x55);
    RebirthEnemy_AddSpeed((short)(0x800 - (int)ENTITY->animation_frame_id * 0x55));
    if (ENTITY->animation_frame_id == 0x18) wasp_enter_hover();
}

// The bob both the hover and the victory circle do: the step grows, the
// direction turns at the two heights (each with a draw, as the PC's).
static void dsw_bob(bool resetStep)
{
    WA_BOB = (short)(WA_BOB + 1);
    if (WA_BOB > 0x96) WA_BOB = 0x23;
    if ((int)((-7 - ((unsigned int)rand() & 1)) * 500) > WA_Y) {
        WA_CLIMB = 0;
        if (resetStep) WA_BOB = 0x23;
    }
    if ((int)((-3 - ((unsigned int)rand() & 1)) * 500) < WA_Y) {
        WA_CLIMB = 1;
        if (resetStep) WA_BOB = 0x23;
    }
    if (WA_CLIMB != 0) WA_Y = WA_Y - (int)WA_BOB;
    else WA_Y = WA_Y + (int)WA_BOB;
}

// ----------------------------------------------------------------------------
// 0x2032968 (wasp_behavior_hover), move 2. No wing flags; the wing sound
// (0x42) every seventh frame within 1000; the DS add-speed; the attack asks
// "is the player free" (0x20ad804) where the PC asks only the hit flag.
// (0x20d9818, "is the player facing it", is not in the listings - taken as
// the PC's is_facing_toward_entity from its place in the test.)
// ----------------------------------------------------------------------------
static void dsw_behavior_hover(void)
{
    dsw_move(2);
    dsw_animate();
    if (ENTITY->animation_frame_id % 7 == 0 && WA_DIST < 1000) dsw_snd(0x42);
    RebirthEnemy_AddSpeed(0);
    dsw_bob(false);

    if (WA_TOUCH == 0 || WA_DIST >= 1000
        || (short)turn_toward_target(WASP_PLAYER_T, 0x100) != 0
        || (unsigned int)(-2300 - WA_Y) >= 600) {
        return;
    }

    WA_DRIFT = 0;
    wasp_enter_hover();
    WA_SPEED = wasp_hover_speed();
    if (!dsw_player_free() || (WA_PATH_W & 1) == 0) return;

    ENTITY->ignore_player_flag = 1;
    WA_BEH_W = 3;
    if ((char)is_facing_toward_entity(&g_playerEntity) == 0
        && (short)turn_toward_target(WASP_PLAYER_T, 0xC0) == 0
        && WA_BIG == 0) {
        WA_BEH_W = 5;
        ENTITY->angle = (short)getAngleTowardsTarget(
            g_playerEntity.scaMatrixData.localMatrix.t[0],
            g_playerEntity.scaMatrixData.localMatrix.t[2]);
        g_playerEntity.isBeingAttackedFlag = 1;
        ENTITY->hit_state = 1;
    }
}

// ----------------------------------------------------------------------------
// 0x20327e8 (wasp_behavior_sting), move 3. When the move comes round: the
// player free (0x20ad804), within 1500, faced, seen -> hit (flag 1, hurt
// state 100), 4 off the health or 8 for the big one (0x20ad71c; no second-
// game amount). Dead of it: health 1 (0x20ad70c), and the big one kills
// (state 3 / 0 / 200 / 0, health -1) and stays. Then back to the take-off.
// Not ported: the player's voice (0x20abd88).
// ----------------------------------------------------------------------------
static void dsw_behavior_sting(void)
{
    dsw_move(3);
    ENTITY->angle = (short)(ENTITY->angle + (short)turn_toward_target(WASP_PLAYER_T, 0x30));
    dsw_animate();
    if (WA_ANIM_DONE == 0) return;

    if (dsw_player_free()
        && WA_DIST < 0x5DC
        && (short)turn_toward_target(WASP_PLAYER_T, 0x100) == 0
        && (WA_PATH_W & 1) != 0) {
        g_playerEntity.isBeingAttackedFlag = 1;
        g_playerEntity.action_behavior     = 100;
        g_playerEntity.health = (short)(g_playerEntity.health - (short)((WA_BIG + 1) * 4));
        if (g_playerEntity.health < 0) {
            g_playerEntity.health = 1;
            if (WA_BIG != 0) {
                g_playerEntity.animationId     = 3;
                g_playerEntity.animFrameId     = 0;
                g_playerEntity.action_behavior = 200;
                g_playerEntity.action_state    = 0;
                g_playerEntity.health          = -1;
                return;
            }
        }
    }
    WA_SPEED = 100;
    ENTITY->ignore_player_flag = 1;
    WA_BEH_W = 1;
}

// ----------------------------------------------------------------------------
// 0x20325dc (wasp_behavior_victory), move 2: the PC's without the wing
// flags, on the DS add-speed. (The DS's side-step angle is ((health << 11)
// % 2) + 0x400 - always 0x400.)
// ----------------------------------------------------------------------------
static void dsw_behavior_victory(void)
{
    dsw_move(2);
    {
        const short turn = (short)turn_toward_target(WASP_PLAYER_T, 0x10);
        const short gate = (short)(WA_PATH_W & 1);
        ENTITY->angle = (short)(ENTITY->angle + (short)(turn * gate) * 2);
    }
    dsw_animate();
    dsw_bob(true);
    if (WA_DIST < 2000) RebirthEnemy_AddSpeed(0x400);
    else RebirthEnemy_AddSpeed(0);
}

// ----------------------------------------------------------------------------
// 0x2032118 (wasp_behavior_grab), moves 4 (Chris) / 5 (Jill): the pin.
// Start: no blend; the wasp at height 0 ON the player's place, facing the
// way the player faces + 0x800 (the PC: the player's own facing, and its
// place left to the animation's vertex data); both keep the place in their
// +0xaa / +0xac; the player hit and in state 5 / 7.
// Each update: the move stepped with its root motion in x and z (0x209109c
// mode 1, flags 5); at frame 0x17 (Chris) / 0x1a a spray at node 9 and sound
// 0xc6; the room's walls tried, and a turn of up to 0x80 toward the player
// when one pushed; at frame 4 the PC's sound; at frame 0x22 / 0x24 the end.
// End: one draw in two poisons; 8 off the player (never below 1); the wasp
// goes DOWN (state 2) with the "it stung" byte - the PC kills it (health -44,
// state 3).
// ----------------------------------------------------------------------------
static void dsw_behavior_grab(void)
{
    const unsigned char st = ENTITY->action_state;
    if (st == 0) {
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->action_state       = 1;
        ENTITY->blend_counter      = 0;
        ENTITY->angle              = g_playerEntity.directionAngle;
        WA_Y = 0;
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 2);
        dsw_move((g_playerEntity.id & 1) + 4);
        ENTITY->angle = (short)(g_playerEntity.directionAngle + 0x800);
        ENTITY->unk_c6 = (unsigned short)(short)g_playerEntity.scaMatrixData.localMatrix.t[0];
        ENTITY->unk_c8 = (unsigned short)(short)g_playerEntity.scaMatrixData.localMatrix.t[2];
        WA_X = g_playerEntity.scaMatrixData.localMatrix.t[0];
        WA_Z = g_playerEntity.scaMatrixData.localMatrix.t[2];
        g_playerEntity.unk_c6 = (unsigned short)(short)g_playerEntity.scaMatrixData.localMatrix.t[0];
        g_playerEntity.unk_c8 = (unsigned short)(short)g_playerEntity.scaMatrixData.localMatrix.t[2];
        g_playerEntity.isBeingAttackedFlag = 1;
        g_playerEntity.animationId     = 5;
        g_playerEntity.animFrameId     = 7;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state    = 0;
        g_rebirthWaspSting = true;
    } else if (st != 1) {
        if (st != 2) return;
        if (((unsigned int)rand() & 1) != 0) {
            g_playerEntity.pad_174 = 0x96;
            g_playerEntity.healthStatusFlags = (unsigned char)(g_playerEntity.healthStatusFlags | 2);
        }
        g_playerEntity.health = (short)(g_playerEntity.health - 8);
        if (g_playerEntity.health < 0) g_playerEntity.health = 1;
        DSW_STUNG = 1;
        WA_STATE_W = 2;         // state 2, ignore_player_flag 0
        WA_BEH_W   = 0;
        return;
    }

    ENTITY->action_state = (unsigned char)(ENTITY->action_state + (char)RebirthEnemy_StepRoot(1, 0x400, 5));
    ENTITY->death_timer  = (unsigned char)(ENTITY->death_timer + 1);
    if (ENTITY->animation_frame_id == ((g_playerEntity.id == 0) ? 0x17 : 0x1a)) {
        wasp_clear_effect_pos();
        dsw_billboard(9, 1);
        dsw_snd(0xc6);
    }
    WA_COLL = (unsigned short)(unsigned char)check_room_collision(
        (VECTOR*)&ENTITY->scaMatrixData.localMatrix.t[0],
        *(short*)((char*)(uintptr_t)ENTITY->Sca_info + 10));
    if (WA_COLL != 0) {
        ENTITY->angle = (short)(ENTITY->angle + (short)turn_toward_target(WASP_PLAYER_T, 0x80));
    }
    if (ENTITY->animation_frame_id == 4) {
        Play3DSnd(3, 0, 0, (int)g_playerEntity.scaMatrixData.localMatrix.t);
    }
    if ((unsigned char)((g_playerEntity.id & 1) * 2 + 0x22) == ENTITY->animation_frame_id) {
        ENTITY->action_state = 2;
    }
}

// 0x20324cc (wasp_behavior_emerge), move 2: the PC's, on the DS add-speed.
static void dsw_behavior_emerge(void)
{
    dsw_move(2);
    WA_SPEED = (short)(WA_SPEED + 1);
    dsw_animate();
    WA_Y = WA_Y + 0x14;
    if (WA_Y > -0xAF0) {
        WA_Y = WA_Y + 0x14;
        RebirthEnemy_AddSpeed(0);
        WA_DWELL = (short)(WA_DWELL + 1);
        if (WA_DWELL > 0x14) WA_Y = WA_Y - 0x3C;
    }
    if (WA_DWELL > 0x19) {
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0xFD);
        ENTITY->hit_state = 0;
        wasp_enter_hover();
    }
}

// 0x20319fc: the lying body's pool blinks as its count runs out - shown two
// updates in... while 50-100 it is hidden every fifth update, under 51 every
// second.
static void dsw_fade_blink(void)
{
    const unsigned short t = DSW_FADE;
    if (t < 0x65 && t > 0x31) ENTITY->has_enter_switch_zone = (t % 5 == 0) ? 0 : 1;
    else if (t < 0x33) ENTITY->has_enter_switch_zone = (t % 2 == 0) ? 0 : 1;
}

// The squash both lying states end in: health -4, into the death state.
static void dsw_squash(unsigned char deathStep)
{
    ENTITY->hit_state = 1;
    ENTITY->health    = -4;
    WA_STATE_W = 3;             // state 3, ignore_player_flag 0
    ENTITY->action_behavior = 0;
    ENTITY->action_state    = deathStep;
}

// ----------------------------------------------------------------------------
// 0x2031acc (wasp_state_damaged): shot down. All the DS's own:
//  0  the death flag set (0x20b3864) unless kind bit 8, then bit 8; speed 0,
//     behaviour 1, hit state 1; the count of 1000; unless it stung, the fall
//     starts 200 upward (+0x4a = -200) with a spray at the wasp; the big one
//     loses its wings (nodes 3-6 hidden, 0x2031a70) with sound 0x43;
//  1  the fall: 30 more a frame; eight updates rolling about z (-0x80), then
//     turning about x (-0x96) and thrown 80-100 a frame along that turn
//     (0x1ffd504 with the x turn as the angle); on the ground -> 2;
//  2  six more rolls of -0xcd (none after a sting), then the pool: its colour
//     and 30 updates of growing (3);
//  3  the pool grows 8 a frame; after 30 the body lies: kind bit 4 -> 4, else
//     5 (flags 2 | 8); the big one's timer 0x14;
//  4  (kind bit 4) lies for ever; squashed by the player walking within 400
//     - the death then starts at its step 0, or at 3 (the removal, with
//     sound 0x43) for kind bit 4;
//  5  lies while the 1000 count runs (the pool blinking at the end); squashed
//     as above, or gone silently when the count ends.
// The PC's: straight down 200 a frame, 30 updates of pool, then lies until
// squashed.
// Not ported: the DS engine's own squash (0x1ffb134 sets +0x16b when the
// walking player's body meets a wasp in state 2 within 0x1c0 of the player's
// facing) - step 4 here has only the 400 test; and +0xec, a byte this code
// tests everywhere and nothing in the wasp's code sets (taken as 0).
// ----------------------------------------------------------------------------
static void dsw_state_damaged(void)
{
    switch (ENTITY->action_state) {
    case 0:
        if ((ENTITY->behavior_flags & 8) == 0) Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
        ENTITY->behavior_flags |= 8;
        WA_SPEED = 0;
        ENTITY->action_state       = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        WA_DWELL = 0;
        ENTITY->blend_counter   = 3;
        ENTITY->hit_state       = 1;
        ENTITY->action_behavior = 1;
        BillboardAdjSize(&ENTITY->pushVelocity, 0, 0);
        DSW_FADE = 1000;
        if (DSW_STUNG == 0) {
            wasp_clear_effect_pos();
            ENTITY->speed.y = -200;
            dsw_billboard(0, 1);
        }
        if (WA_BIG != 0) {
            g_animFrameIdSave = 4;
            for (int p = 1; p <= 4 && p < ENTITY->jointCount; p++) ENTITY->jointsStructs[p].flags &= 0xFE;
            dsw_snd(0x43);
        }
        // falls into 1
    case 1:
        ENTITY->speed.y = (short)(ENTITY->speed.y + 0x1e);
        WA_Y = WA_Y + (int)ENTITY->speed.y;
        if (WA_DWELL < 8) {
            DSW_ROT_Z = (short)(DSW_ROT_Z - 0x80);
        } else {
            DSW_ROT_X = (short)(DSW_ROT_X - 0x96);
            WA_SPEED = (short)(100 - ((unsigned short)rand() & 0x14));
            const short fall = ENTITY->speed.y;
            // 0x1ffd504 with the x turn as the offset from the facing
            RebirthEnemy_AddSpeed(DSW_ROT_X);
            ENTITY->speed.y = fall;
        }
        WA_DWELL = (short)(WA_DWELL + 1);
        if (WA_Y > 0) {
            WA_Y = 0;
            ENTITY->action_behavior = 0;
            ENTITY->action_state    = 2;
            WA_DWELL = 0;
            WA_SPEED = 0;
        }
        break;

    case 2:
        if (WA_DWELL < 6 && DSW_STUNG != 1) {
            DSW_ROT_Z = (short)(DSW_ROT_Z - 0xcd);
            WA_DWELL = (short)(WA_DWELL + 1);
        } else {
            WA_Y = 0;
            ENTITY->action_state = 3;
            WA_DWELL = 0x1e;
            WA_TIMER = 0x1e;
            DSW_STUNG = 0;
            // 0x2091604 / 0x20555b4: the shadow becomes the pool, in the
            // kind's blood colour - the PC's call
            BillboardSetColor(&ENTITY->pushVelocity, 1, 2, 0xFF3030);
        }
        break;

    case 3: {
        BillboardAdjSize(&ENTITY->pushVelocity, 8, 8);
        const short t = WA_TIMER;
        WA_TIMER = (short)(t - 1);
        if (t == 0) {
            if ((ENTITY->behavior_flags & 4) == 0) {
                ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 2);
                ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | ENTITY_STATUS_DEAD);
                ENTITY->action_state = 5;
            } else {
                ENTITY->action_state = 4;
                DSW_FADE = 0;
            }
            ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1F);
            ENTITY->hit_state    = 0;
            if (WA_BIG != 0) WA_TIMER = 0x14;
        }
        break;
    }

    case 4:
    case 5:
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1F);
        entity_check_visual_range(4000);
        WA_DIST = (unsigned short)
                  ((unsigned short)abs(g_playerEntity.scaMatrixData.localMatrix.t[2] - WA_Z)
                 + (unsigned short)abs(g_playerEntity.scaMatrixData.localMatrix.t[0] - WA_X));
        if (ENTITY->action_state == 4) {
            if (WA_DIST < 400 && g_playerEntity.move_speed_current != 0) {
                ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 2);
                ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | ENTITY_STATUS_DEAD);
                if ((ENTITY->behavior_flags & 4) == 0) {
                    dsw_squash(0);
                } else {
                    dsw_snd(0x43);
                    dsw_squash(3);
                }
            }
            break;
        }
        DSW_FADE = (unsigned short)(DSW_FADE - 1);
        dsw_fade_blink();
        if ((WA_DIST < 400 && g_playerEntity.move_speed_current != 0) || DSW_FADE == 0) {
            if (DSW_FADE == 0) WA_SND_LATCH = 1;        // +0x19a: gone by the count, no spray
            else dsw_snd(0x43);
            DSW_FADE = 0;
            dsw_squash(0);
        }
        break;

    default:
        break;
    }
}

// ----------------------------------------------------------------------------
// 0x20315b4 (wasp_state_death). The DS's:
//  0  the death flag unless kind bit 8; flags 2 | 8. Kind bit 4 -> 3. Else a
//     spray at node 9 (not when it went by the count - that byte is cleared
//     instead) and the shadow sized (its arguments are lost in the listing;
//     the 0, 0 the PC gives it here); the big one, or a strong hit (hit state
//     >> 3 above 6): sound 0x43. Timer 0x14 (the big one's, from the lying
//     state): -> 1 with the tilt 1. Otherwise the shadow to nothing and -> 2,
//     the timer 0x14 for the ordinary death.
//  1  the pool grows 8 a frame until the timer runs out -> 2.
//  2  tilt 1; when the timer runs out the wasp goes back to the nest (kind
//     0x10, the eleventh time with the big bit), placed as the PC places it,
//     and is set up again at once (0x2031214).
//  3  a spray at node 9, the shadow to nothing unless kind bit 8, and the
//     body removed.
// Against the PC: no cry (its sound 1) and no flying parts; the big wasp and
// the strong hit are not ended for good with the death flag here (that was
// set when it went down) - they run on into step 2 with whatever the timer
// holds (after step 1 that is -1: some 65,000 updates before it would come
// back).
// The removal is the DS clearing the body's first word; ours clears the
// status byte, as RebirthCrow.inc does.
// ----------------------------------------------------------------------------
static void dsw_state_death(void)
{
    switch (ENTITY->action_state) {
    case 0:
        if ((ENTITY->behavior_flags & 8) == 0) Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
        WA_SPEED = 0;
        ENTITY->action_state       = 4;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        WA_DWELL = 0x1E;
        ENTITY->blend_counter = 3;
        ENTITY->status_flags  = (unsigned char)(ENTITY->status_flags | 2);
        ENTITY->status_flags  = (unsigned char)(ENTITY->status_flags | ENTITY_STATUS_DEAD);
        if ((ENTITY->behavior_flags & 4) != 0) {
            ENTITY->action_state = 3;
            break;
        }
        if (WA_SND_LATCH == 0) {
            wasp_clear_effect_pos();
            dsw_billboard(9, 1);
        } else {
            WA_SND_LATCH = 0;
        }
        BillboardSetSize(&ENTITY->pushVelocity, 0, 0);
        if (WA_BIG != 0 || ((int)ENTITY->hit_state >> 3) > 6) {
            g_animFrameIdSave = 10;
            dsw_snd(0x43);
        }
        if (WA_TIMER == 0x14) {
            ENTITY->action_state = 1;
            WA_TILT = 1;
        } else {
            BillboardSetSize(&ENTITY->pushVelocity, 0, 0);
            ENTITY->action_state = 2;
            if (WA_BIG == 0 && ((int)ENTITY->hit_state >> 3) < 7) {
                wasp_clear_effect_pos();
                WA_TIMER = 0x14;
            }
        }
        break;

    case 1: {
        BillboardAdjSize(&ENTITY->pushVelocity, 8, 8);
        const short t = WA_TIMER;
        WA_TIMER = (short)(t - 1);
        if (t == 0) ENTITY->action_state = 2;
        break;
    }

    case 2: {
        WA_TILT = 1;
        const short t = WA_TIMER;
        WA_TIMER = (short)(t - 1);
        if (t != 0) break;
        ENTITY->behavior_flags = 0x10;
        if (WA_RESPAWNS > 10) WA_RESPAWNS = 0;
        if (WA_RESPAWNS == 10) ENTITY->behavior_flags |= 2;
        WA_RESPAWNS = (unsigned char)(WA_RESPAWNS + 1);
        ENTITY->angle = 0x400;
        WA_X = 0x4650 - (int)((unsigned int)rand() & 1) * 100;
        WA_Y = -4000 - (int)((unsigned int)rand() & 1) * 100;
        WA_Z = 0x5974 - (int)((unsigned int)rand() & 1) * 100;
        dsw_state_init();
        break;
    }

    case 3:
        ENTITY->action_state = 4;
        wasp_clear_effect_pos();
        dsw_billboard(9, 1);
        if ((ENTITY->behavior_flags & 8) == 0) BillboardSetSize(&ENTITY->pushVelocity, 0, 0);
        ENTITY->status_flags = 0;
        break;

    default:
        break;
    }
}

// ----------------------------------------------------------------------------
// 0x2033298 (wasp_update). The state call (0x211c7b0: four states), the hit
// and wall tests as the PC's, then, DS only: in room 0xd03 a wasp with z
// under 0x1600 is kept at x 0x6200 or more (its place before too). The
// "shown" byte comes from the room's zones only while the lying count is not
// running (it is the blink's then).
// The gate is ours (g_message_flags & 4; the DS's 0x205587c). Kept from
// ours: the shadow quad drawn here (the DS's engine draws its own).
// ----------------------------------------------------------------------------
static void dsw_update(void)
{
    static void (* const states[4])(void) = {                   // 0x211c7b0
        dsw_state_init, dsw_state_run, dsw_state_damaged, dsw_state_death,
    };
    if ((g_message_flags & 4) != 0) {
        if (ENTITY->state < 4) states[ENTITY->state]();
        if (ENTITY->status_flags == 0) return;                  // removed (death step 3)

        if (WA_Y != 0 && ENTITY->action_behavior != 0 && ENTITY->action_behavior != 6) {
            SetEntityScaHitData(ENTITY);
            WA_TOUCH = (short)(unsigned char)ResolveEntityScaCollision((Entity*)&g_playerEntity, ENTITY);
            HandleEnemyPlayerCollisions();
            WA_COLL = (unsigned short)(unsigned char)check_room_collision(
                (VECTOR*)&ENTITY->scaMatrixData.localMatrix.t[0],
                *(short*)((char*)(uintptr_t)ENTITY->Sca_info + 10));
            if (*(unsigned short*)&g_stageId == 0xd03 && WA_Z < 0x1600 && WA_X < 0x6200) {
                WA_X = 0x6200;
                ENTITY->position.x = 0x6200;
            }
        }
    }

    if (DSW_FADE == 0) {
        ENTITY->has_enter_switch_zone = (unsigned char)is_entity_in_switch_zone(
            (VECTOR*)&ENTITY->scaMatrixData.localMatrix.t[0], g_CurrentRdtDataTypePtr);
    }
    if (ENTITY->has_enter_switch_zone != 0) {
        entity_add_fade_sprite((VECTOR*)&ENTITY->scaMatrixData.localMatrix.t[0],
                               (short*)&ENTITY->pushVelocity, 0, ENTITY->angle);
    }
}

// ============================================================================
// RebirthWasp_PlayerStung - 0x2031514, the handler the DS wasp's set-up puts
// in the player's state-5 table (0x213af30 [7]): the player pinned by a wasp.
// One move, the shared 0x8059, played through with blend 3; then back to the
// control state with the hit flag cleared. Nothing else - the wasp does the
// damage and the poison. To be called first thing in the PC routine of that
// slot (player_anim_crawling, 0x0048f060); false: not a DS wasp's pin.
// Not ported: 0x20ad960 (the weapon model put back in the hand) and the
// player's voice (0x20abd9c).
// ============================================================================
bool RebirthWasp_PlayerStung(void)
{
    if (!g_rebirthWaspSting || !Rebirth_PlayerDS()) return false;
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf       = 0;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c       = 3;
        g_playerEntity.move_speed_current = 0;
        g_playerEntity.attackAnim   = 0;
        Rebirth_Play(0x8059);
    } else if (g_playerEntity.action_state != 1) {
        return true;
    }
    if (Rebirth_Step(0, 0x400) != 0) {
        g_playerEntity.animationId     = 1;
        g_playerEntity.animFrameId     = 0;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state    = 0;
        g_playerEntity.isBeingAttackedFlag = 0;
        g_rebirthWaspSting = false;
    }
    return true;
}
