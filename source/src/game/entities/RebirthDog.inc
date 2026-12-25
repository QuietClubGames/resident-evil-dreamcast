// ============================================================================
// RebirthDog.inc - REBIRTH MODE: Deadly Silence's dog (Cerberus, id 2; DS
// 0x201e4e0-0x2022258, update 0x202211c). Included at the end of
// Cerberus.cpp; cerberus_update enters dsd_state() in place of the PC's state
// table while DSD is true, so every routine below is the DS's own - the DS
// dog is the PC dog rebuilt, with other moves (group em0200, 28 of them),
// one frame an update, root motion where the PC adds speed, seven hit
// sub-states for the PC's five, and its own catch.
// Research/DS_Rebirth/dog_diff.md lists each DS function against its PC twin.
//
// On the DS the dog's +0xa1 (animationId) IS the move: 0x20559cc writes it
// and loads that animation of the pack (unlike the zombie, whose +0xa1 is
// only a counter) - dsd_anim.
//
// DS body -> ours: +0x17c..+0x19a are our +0x16c..+0x18a (CB_DIST ..
// CB_REPAUSE, the PC's own fields - the DS dog has none of its own); +0x186
// is the gravity word (our reaction_timer, +0x176); +0xa0 the air ticks.
//
// DS node numbers (0x209fbf0) are the model's node list - EM0200, obj1,
// obj10..obj15, obj2..obj9 - and objK is our part K - 1 (s_dsdNodePart):
// node 4 = part 11, 0xc = part 5, 9 / 10 = parts 2 / 3, 13 = 6, 15 = 8.
// NOT CHECKED against the DS running: the PC's twins of nodes 4 and 0xc are
// joints 3 (head) and 4 (jaw), which this list does not give - see the note
// in dog_diff.md.
//
// Left out everywhere: Master of Knifing's branches (0x213ad48 + 4 != 0) -
// its doubled damage table, kill counting and the death test at the end of
// the run / hit states.
// ============================================================================
#include <math.h>

void Rebirth_Play(int move);                                    // RebirthPlayer.cpp: 0x20adad0 / 0x205584c
int  Rebirth_Step(unsigned int mode, int blendStep);            // 0x20adcf8
int  Rebirth_StepRoot(unsigned int mode, int blendStep, unsigned int flags);   // 0x2091014
void Rebirth_Footstep(int kind);                                // 0x20b6874
int  Rebirth_Side(void);                                        // 0x20ad9a8: 1 = the women's moves
void Rebirth_MoveAs(int shared);                                // NEEDED in RebirthPlayer.cpp - see dsd_bite_player

// ---- helpers ------------------------------------------------------------------

// 0x20559cc (0x20a0490): another move - +0xa1 and the animation, from frame
// 0; the same number again is left alone.
static void dsd_anim(int n)
{
    if (n != ENTITY->animationId) {
        ENTITY->animationId = (unsigned char)n;
        RebirthEnemy_Force(n);
    }
}

// 0x2075738 / 0x209109c.
static inline int dsd_step(unsigned int mode, int blendStep) { return RebirthEnemy_Step(mode, blendStep); }
static inline int dsd_root(unsigned int mode, int blendStep, unsigned int flags) { return RebirthEnemy_StepRoot(mode, blendStep, flags); }

// 0x20b8110(5, id, place): the dog's sounds are DS ids 0x44-0x4d, used one
// for one where the PC plays Snd_em 0-9 (bite 3 = 0x47, yelp 8 = 0x4c ...).
// 0x4e is an eleventh, DS only: the paw step everywhere but room 0x008
// (0x213ad98 == 0x800 plays 0x4d). Not on our disc - the PC's step, 9.
static void dsd_snd(int id)
{
    int n = id - 0x44;
    if (n > 9) n = 9;
    Snd_em((unsigned char)n);
}
static void dsd_paw_step(void)
{
    dsd_snd(0x4d);
}

// 0x20abd88(k): the player's voice k (0x20abdfc) - as RebirthPlayer.cpp plays
// the zombie's catch.
static void dsd_player_voice(int k)
{
    Play3DSnd(3, k, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
}

static void* dsd_node_matrix(int node)
{
    const int part = s_dsdNodePart[node & 15];
    if (part < 0) return (void*)&ENTITY->scaMatrixData.localMatrix;
    return (void*)&ENTITY->jointsStructs[part].world;
}

// 0x201e514: the blood spray at a node (the zombie's 0x2018708, word for word).
static void dsd_blood_spray(int node)
{
    const int* spawn = (const int*)((char*)g_deadMoveValue + 0x14);
    g_playerPosScratch.x   = spawn[0];
    g_playerPosScratch.y   = spawn[1];
    g_playerPosScratch.z   = spawn[2];
    g_playerPosScratch.pad = spawn[3];
    void* const m = dsd_node_matrix(node);
    Effect_CreateBillboard(3, 0, 0,     m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 0, 0x800, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 1, 0x5e8, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 2, 0x9f4, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 4, 0xb84, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 2, 0xdb8, m, &g_playerPosScratch, 0);
}

// 0x201e67c, from the update while CB_AIFLAGS has 0x40 (a dog killed by a
// blast - dsd_die_begin): nodes 9, 13 and 15 are scaled to nothing, every
// update. The DS's scale is inherited by the nodes below; ours clears the
// drawn bit of the part and of the parts below it (2-3-4 the neck, head and
// jaw; 5-6 and 7-8 the front legs).
static void dsd_hide_parts(void)
{
    static const unsigned char nodes[3] = { 9, 13, 15 };
    static const unsigned char chainEnd[15] = { 0, 1, 4, 4, 4, 6, 6, 8, 8, 11, 11, 11, 14, 14, 14 };
    for (int k = 0; k < 3; k++) {
        const int part = s_dsdNodePart[nodes[k]];
        for (int p = part; p <= chainEnd[part] && p < ENTITY->jointCount; p++)
            ENTITY->jointsStructs[p].flags &= 0xFE;
    }
}

// 0x201e72c: the dog put on the player's place, and the PLAYER moved `dist`
// along the dog's facing (the zombie's 0x2018e68 moves the zombie, along its
// facing + 0x800): the vector (dist, 0, 0) in 20.12 through MTX_RotY33 of
// -angle, then player x += v.x / 4096, y -= v.y / 4096, z -= v.z / 4096 in
// floats.
static void dsd_place_at_player(int dist)
{
    ENTITY->scaMatrixData.localMatrix.t[0] = g_playerEntity.scaMatrixData.localMatrix.t[0];
    ENTITY->scaMatrixData.localMatrix.t[1] = g_playerEntity.scaMatrixData.localMatrix.t[1];
    ENTITY->scaMatrixData.localMatrix.t[2] = g_playerEntity.scaMatrixData.localMatrix.t[2];
    const int t = ENTITY->angle;
    const long long d = (long long)dist << 12;
    const int vx = (int)((d * RebirthEnemy_Cos(t)) >> 12);
    const int vz = (int)((d * RebirthEnemy_Sin(t)) >> 12);
    g_playerEntity.scaMatrixData.localMatrix.t[0] =
        (int)((float)g_playerEntity.scaMatrixData.localMatrix.t[0] + (float)vx / 4096.0f);
    g_playerEntity.scaMatrixData.localMatrix.t[2] =
        (int)((float)g_playerEntity.scaMatrixData.localMatrix.t[2] - (float)vz / 4096.0f);
}

// 0x201e8b4: the fall alone - entity_ballistic_step (0x20d9c80) without its
// step forward.
static void dsd_fall(short vy0, short gravity, int groundY)
{
    const int d = (short)((int)gravity * (int)CB_AIRTICKS + (int)vy0);
    ENTITY->scaMatrixData.localMatrix.t[1] -= d;
    if (groundY < ENTITY->scaMatrixData.localMatrix.t[1]) {
        ENTITY->scaMatrixData.localMatrix.t[1] = groundY;
    } else {
        CB_AIRTICKS++;
    }
}

// 0x201eb38: cerberus_probe_turn with the DS's add-speed (0x201eb90, the
// probe itself, is cerberus_probe_ahead to the letter).
static unsigned char dsd_probe_turn(short angleDelta, short speedMul)
{
    const short savedPosZ  = ENTITY->position.z;
    const int   savedX     = ENTITY->scaMatrixData.localMatrix.t[0];
    const short savedSpeed = (short)ENTITY->move_speed_current;
    const int   savedZ     = ENTITY->scaMatrixData.localMatrix.t[2];
    const short savedPosX  = ENTITY->position.x;

    ENTITY->move_speed_current = (unsigned short)(short)(savedSpeed * speedMul);
    RebirthEnemy_AddSpeed((int)angleDelta);
    const unsigned char blocked = cerberus_probe_ahead();

    ENTITY->scaMatrixData.localMatrix.t[0] = savedX;
    ENTITY->scaMatrixData.localMatrix.t[2] = savedZ;
    ENTITY->position.x = savedPosX;
    ENTITY->position.z = savedPosZ;
    ENTITY->move_speed_current = (unsigned short)savedSpeed;
    return blocked;
}

// 0x201eac8.
static char dsd_probe_both_turns(short speedMul, char bothBlocked)
{
    const char left  = (char)dsd_probe_turn(0x400, speedMul);
    const char right = (char)-(char)dsd_probe_turn((short)0xFC00, speedMul);
    if (left != 0 && right != 0) return bothBlocked;
    return (char)(right + left);
}

// 0x201e904.
static unsigned char dsd_probe_toward_player(short speedMul)
{
    const short toPlayer = (short)getAngleTowardsTarget(
        g_playerEntity.scaMatrixData.localMatrix.t[0],
        g_playerEntity.scaMatrixData.localMatrix.t[2]);
    return dsd_probe_turn((short)(toPlayer - ENTITY->angle), speedMul);
}

// 0x201ea18: the lean. The DS's three bytes (0x211c25c: 0x10, 2, 0xf) are
// the PC's the other way round - a turn below 0 leans with move 0x10, above
// with 0xf.
static void dsd_set_turn_anim(short turn)
{
    static const unsigned char tbl[3] = { 0x10, 2, 0x0f };
    const int sign = (turn == 0) ? 0 : (turn < 1 ? -1 : 1);
    if (ENTITY->animationId != tbl[sign + 1]) {
        dsd_anim(tbl[sign + 1]);
        ENTITY->timing_control = 0;
        if (ENTITY->blend_counter < 4) ENTITY->blend_counter = 7;
    }
}

// 0x201e954: cerberus_head_track without the turning of the neck joints (no
// DS routine turns a joint): the place is node 4's, ADDED to the dog's own.
static unsigned char dsd_head_track(void)
{
    const int part = s_dsdNodePart[4];
    const short savedAngle = ENTITY->angle;
    const int   savedX     = ENTITY->scaMatrixData.localMatrix.t[0];
    const int   savedZ     = ENTITY->scaMatrixData.localMatrix.t[2];

    ENTITY->scaMatrixData.localMatrix.t[0] = savedX + ENTITY->jointsStructs[part].world.t[0];
    ENTITY->scaMatrixData.localMatrix.t[2] = savedZ + ENTITY->jointsStructs[part].world.t[2];
    ENTITY->angle = (short)(ENTITY->angle + CB_SWERVE + (CB_SWERVE >> 1));

    CB_SWERVE = (short)(CB_SWERVE + (short)turn_toward_target(
        (VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 8));

    const bool low = CB_SWERVE < -0x100;
    if (low) CB_SWERVE = -0x100;
    const bool high = CB_SWERVE > 0x100;
    if (high) CB_SWERVE = 0x100;

    ENTITY->scaMatrixData.localMatrix.t[0] = savedX;
    ENTITY->scaMatrixData.localMatrix.t[2] = savedZ;
    ENTITY->angle = savedAngle;
    return (unsigned char)(high || low);
}

// 0x201ec54: one blood billboard a frame at a node of `owner` while CB_BLOOD
// counts (cerberus_spawn_blood, the joint from the DS's node).
static void dsd_spawn_blood(void* owner, int part, unsigned char depthGroup)
{
    cerberus_spawn_blood(owner, (unsigned char)part, depthGroup);
}

// 0x20ad804: can the player be caught (the zombie's dsz_player_free; the two
// bytes at 0x2147cc0 + 0x542 / 0x543 the DS also wants 0 are not mapped).
static bool dsd_player_free(void)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return false;
    if (g_playerEntity.health < 0) return false;
    if (g_playerEntity.animationId != 1) return false;
    return (g_main_state_flags & 0x01000900) == 0;
}

// 0x20d95c4: the square reach test at a place (FUN_0048ae00's two compares,
// with no offset from the joint).
static short dsd_reach(const int* place, int reach)
{
    const unsigned int dx = (unsigned int)(reach + (g_playerEntity.scaMatrixData.localMatrix.t[0] - place[0])) & 0xffffu;
    if ((unsigned int)(reach << 1) < dx) return 0;
    const unsigned int dz = (unsigned int)(reach + (g_playerEntity.scaMatrixData.localMatrix.t[2] - place[2])) & 0xffffu;
    return (short)(dz <= (unsigned int)(reach << 1));
}

// ============================================================================
// The player's side of the catch.
// 0x201f21c - what the dog's set-up (0x2021e70) puts in the player's state-7
// table (0x213ae98 [2]): the player on the floor under the dog. The dog sets
// the player's state bytes to 7 / 2 / 0 / 0 (dsd_maul_begin; 7 / 2 / 0 / 2
// from the bite, which waits there for the maul to begin). Sub-state 0
// (0x201f1c8) starts the DS's move 0x8060 and the voice; 1 (0x201f180) steps
// it with its root motion, the body's thud at frame 0xf (0x20b6874(2)).
// Called from the player's state 7 (player_state_anim_window2) before the
// PC's table; false: not a DS dog's.
// ============================================================================
bool g_rebirthDogMaul = false;

bool RebirthDog_PlayerMauled(void)
{
    if (!g_rebirthDogMaul || g_playerEntity.animationId != 7 || g_playerEntity.animFrameId != 2) return false;
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.attackAnim = 2;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.move_speed_current = 0;
        Rebirth_Play(0x8060);
        Play3DSnd(3, 0, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);      // 0x20abd88(0)
    } else if (g_playerEntity.action_state == 1) {
        if (g_playerEntity.animation_frame_id == 0x0f) Rebirth_Footstep(2);
        if (Rebirth_StepRoot(0, 0x400, 5) != 0) g_playerEntity.action_state = 2;
    }
    return true;
}

// ============================================================================
// 0x201ece0 - cerberus_consider_attack. DS: the gate is 0x20ad804 (the PC:
// only that the player is not being attacked); the low-health threshold is
// 0xd whatever the play-through; the run-down's own step is one frame
// (0x2075738).
// ============================================================================
static void dsd_consider_attack(void)
{
    const short playerHealth = g_playerEntity.health;
    if (CB_DIST >= 5000 || !dsd_player_free()) return;

    if ((short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x100) == 0) {
        const short chance = (g_playerEntity.healthStatusFlags & 8) == 0 ? (short)0x7e : (short)100;
        if (playerHealth < 0x0d
            && (char)is_facing_toward_entity(&g_playerEntity) != 0
            && (unsigned int)(rand() & 0x7f) < (unsigned int)(int)chance) {
            ENTITY->ignore_player_flag = 0;
            ENTITY->behavior_flags = 9;
            dsd_step(0, 0x100);
            return;
        }
        ENTITY->ignore_player_flag = 0;
        ENTITY->behavior_flags = 5;
        CB_AIFLAGS |= CB_AI_ACTIVE;
        CB_SWERVE = 0;
        return;
    }

    if (CB_SWERVE < 10) {
        CB_SWERVE++;
        if (CB_SWERVE > 9) {
            CB_SWERVE = (short)(CB_SWERVE + (rand() & 7) + 0x1e);
            DSD_GRAV = 0;
        }
    }
    if ((short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x400) == 0) {
        CB_AIFLAGS |= CB_AI_LOCKED_ON;
        return;
    }
    if ((CB_AIFLAGS & 3) == CB_AI_LOCKED_ON) {
        if ((rand() & 0x40) > 0x38) {
            CB_AIFLAGS = (short)((CB_AIFLAGS & ~CB_AI_LOCKED_ON) | (CB_AI_REPROBE | CB_AI_SKID));
        }
    }
}

// ============================================================================
// 0x201ef08 - cerberus_bite_player. DS:
// - a weak player (health < 0xd, always) turned away: the dog goes STRAIGHT
//   to the maul (behaviour 6, sub-state 0) - the PC waits for the leap's
//   peak - with collisionFlags |= 0x10 (DS +0xc0; no reader of that bit was
//   found in our engine) and the player's state bytes 7 / 2 / 0 / 2
// - else the bite: the tumble is move 0x11 with blend 3 (the PC: 0xf) and
//   status &= ~2 too; the player's hit state is asked for as the PC does
//   (behaviour 0x66 / 0x67, the attacked flag 1 / 2), and the DS starts the
//   PLAYER's move itself - 0x805e facing away, 0x805f facing - then writes
//   the player's move number (+4) as that of 0x8061 (0x65 men, 0x62 women),
//   so the hit state's own start of 0x8061 finds it "playing" and leaves the
//   dog's move on (Rebirth_MoveAs)
// - 12 off the player (0x20ad71c), sound 0x47, the player's voice 0
// Returns CB_AGGRO's low byte, as the PC's.
// ============================================================================
static unsigned char dsd_bite_player(void)
{
    ENTITY->hit_state = 0;

    if (g_playerEntity.health < 0x0d && (char)is_facing_toward_entity(&g_playerEntity) == 0) {
        CB_AGGRO = 2;
        ENTITY->status_flags |= 2;
        ENTITY->collisionFlags |= 0x10;
        ENTITY->move_speed_current = 0;
        ENTITY->ignore_player_flag = 6;
        ENTITY->action_behavior = 0;
        ENTITY->hit_state = 1;
        g_playerEntity.directionAngle = (short)((ENTITY->angle + 0x800) & 0xFFF);
        g_playerEntity.flags |= 2;
        g_playerEntity.isBeingAttackedFlag = 1;
        g_playerEntity.animationId = 7;
        g_playerEntity.animFrameId = 2;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 2;
        g_rebirthDogMaul = true;
        return (unsigned char)CB_AGGRO;
    }

    ENTITY->unk_c6 = (unsigned short)(short)g_playerEntity.scaMatrixData.localMatrix.t[0];
    ENTITY->unk_c8 = (unsigned short)(short)g_playerEntity.scaMatrixData.localMatrix.t[2];
    if (ENTITY->behavior_flags != 6) {
        ENTITY->action_behavior = 4;
        dsd_anim(0x11);
        ENTITY->animation_frame_id = 1;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->status_flags &= 0xFB;
        ENTITY->status_flags &= 0xFD;
        ENTITY->move_speed_current = (unsigned short)((short)ENTITY->move_speed_current >> 2);
    }
    g_playerEntity.unk_c6 = (unsigned short)(short)g_playerEntity.scaMatrixData.localMatrix.t[0];
    g_playerEntity.unk_c8 = (unsigned short)(short)g_playerEntity.scaMatrixData.localMatrix.t[2];

    if ((char)is_facing_toward_entity(&g_playerEntity) == 0) {
        g_playerEntity.isBeingAttackedFlag = 1;
        g_playerEntity.action_behavior = 0x66;
        g_playerEntity.action_state = 0;
        Rebirth_Play(0x805e);
    } else {
        g_playerEntity.isBeingAttackedFlag = 2;
        g_playerEntity.action_behavior = 0x67;
        g_playerEntity.action_state = 0;
        Rebirth_Play(0x805f);
    }
    Rebirth_MoveAs(0x8061);             // body + 4 = 0x65 (men) / 0x62 (women)
    g_playerEntity.health = (short)(g_playerEntity.health - 0x0c);

    CB_TURN_DELTA = 0x200;
    CB_SWERVE = 0;
    CB_BLOOD  = 3;
    CB_PHASE  = 0;
    dsd_snd(0x47);
    dsd_player_voice(0);
    return (unsigned char)CB_AGGRO;
}

// ============================================================================
// State 3 - the death (0x201f4dc, table 0x211c2c8). DS:
// - both falls are move 0xb (the PC: 0xb in the air, 0xc on the ground) with
//   blend 3, stepped one frame an update; the PC's second move (+1) is gone -
//   the body lies at the end of 0xb
// - a hit whose hit_state >> 3 is 7 or 10 (a blast - what our weapon code
//   leaves there was NOT checked against the DS's) sets CB_AIFLAGS 0x40 and
//   sprays blood at nodes 10, 13 and 15; the update then hides nodes 9, 13
//   and 15 for good
// - the air fall has no arc (no ballistic step): it ends when the move does
//   with the dog on or under the floor; thud 0x45 at frame 0x11 and the end
// ============================================================================
static void dsd_die_shadow(void)
{
    // 0x20555b4 + 0x20914e4(-90, -90): the corpse's shadow, where the PC has
    // BillboardSetColor (0x20555b4 also puts the dog on the floor).
    BillboardSetColor(&ENTITY->pushVelocity, 1, 2, 0x00FFFF50);
    ENTITY->scaMatrixData.localMatrix.t[1] = 0;
    BillboardAdjSize(&ENTITY->pushVelocity, -90, -90);
}

static void dsd_die_begin(void)         // 0x201f3b4
{
    Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control = 0;
    ENTITY->blend_counter = 7;
    ENTITY->action_behavior = 0;
    CB_TURN_DELTA = (short)((g_playerEntity.directionAngle & 0xFFF) - (ENTITY->angle & 0xFFF));

    const int weapon = (int)ENTITY->hit_state >> 3;
    if (weapon == 7 || weapon == 10) {
        CB_AIFLAGS |= 0x40;
        dsd_blood_spray(10);
        dsd_blood_spray(0x0d);
        dsd_blood_spray(0x0f);
    }

    if (ENTITY->behavior_flags == 4 || (CB_ALERT & 0x7F) == 0) {
        ENTITY->ignore_player_flag = 2;
        dsd_anim(0x0b);
        ENTITY->blend_counter = 3;
        ENTITY->move_speed_current = 0xF0;
    } else {
        ENTITY->ignore_player_flag = 1;
        ENTITY->blend_counter = 3;
        dsd_anim(0x0b);
        ENTITY->move_speed_current = (unsigned short)((short)ENTITY->move_speed_current >> 1);
    }
    dsd_step(0, 0x400);
    dsd_snd(0x48);
}

static void dsd_die_air(void)           // 0x201f318
{
    RebirthEnemy_AddSpeed((int)CB_TURN_DELTA);
    if (dsd_step(0, 0x400) != 0 && ENTITY->scaMatrixData.localMatrix.t[1] >= 0) {
        ENTITY->ignore_player_flag = 3;
        ENTITY->scaMatrixData.localMatrix.t[1] = 0;
        ENTITY->action_ticks_counter = 0x46;
        ENTITY->status_flags |= 10;
        dsd_die_shadow();
        dsd_snd(0x45);
    }
    if (ENTITY->animation_frame_id == 0x11) dsd_snd(0x45);
}

static void dsd_die_ground(void)        // 0x201f29c
{
    RebirthEnemy_AddSpeed((int)CB_TURN_DELTA);
    cerberus_slow_down(10, 0);
    if (dsd_step(0, 0x400) != 0) {
        ENTITY->ignore_player_flag = 3;
        ENTITY->status_flags |= 10;
        ENTITY->move_speed_current = 0;
        ENTITY->action_ticks_counter = 0x46;
        dsd_die_shadow();
    }
}

static void dsd_die_fade(void)          // 0x201f258
{
    if ((short)ENTITY->action_ticks_counter == 0) {
        ENTITY->ignore_player_flag++;
        return;
    }
    BillboardAdjSize(&ENTITY->pushVelocity, 6, 6);
    ENTITY->action_ticks_counter--;
}

static void dsd_die(void)               // 0x201f4dc
{
    switch (ENTITY->ignore_player_flag) {
    case 0: dsd_die_begin(); break;
    case 1: dsd_die_air(); break;
    case 2: dsd_die_ground(); break;
    case 3: dsd_die_fade(); break;
    default: break;
    }
}

// ============================================================================
// State 2 - the hit (0x201fab8, table 0x211c318: seven sub-states for the
// PC's five). DS:
// - no zombie_check_special_weapon at the end
// - 0: CB_ALERT is cleared FIRST, so the "(CB_ALERT & 0x7f) == 0" test below
//   it is always true and the knock-down is always the one on the ground
//   (3) - the air one (2) only for a dog off the floor (y < 0), whatever the
//   rest chose; a leaping dog (behaviour 5) whose move is not 6 goes down
//   too; both falls are move 0xb, blend 3; the flinch (9) zeroes the speed
// - 1: the flinch then the hop back, both on root motion (0x209109c flags
//   5); the hop adds no speed of its own
// - 2: the air fall keeps its arc (0x20d9c80), ends when the move does with
//   the dog down, then move 0xd from sub-state 4; thuds 0x45
// - 3: the ground slide, then move 0xd from sub-state 4
// - 4: the lie (0xd) to its end: up facing the player with move 3
//   (sub-state 5), or the hop back (sub-state 1, move 10)
// - 5: the getting up, growl 0x46 at frame 10, bark 0x4a at the end
// - 6: as 5 with no growl, adding speed (nothing sets 6)
// ============================================================================
static void dsd_damaged_begin(void)     // 0x201f8c4
{
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control = 0;
    ENTITY->blend_counter = 3;
    ENTITY->action_behavior = 0;
    CB_ALERT = 0;
    CB_AIFLAGS |= CB_AI_HURT;

    const unsigned char beh = ENTITY->behavior_flags;
    if ((beh < 4 || beh > 7) && beh != 9 && (ENTITY->hit_state & 1) != 0) {
        ENTITY->ignore_player_flag = 1;
        dsd_anim(9);
        ENTITY->move_speed_current = 0;
    } else {
        CB_TURN_DELTA = (short)((g_playerEntity.directionAngle & 0xFFF) - (ENTITY->angle & 0xFFF));
        CB_TURN_DELTA = (short)(CB_TURN_DELTA + cerberus_recoil_angle_tbl[rand() & 7]);
        if (beh == 4 || (CB_ALERT & 0x7F) == 0 || (beh == 5 && ENTITY->animationId != 6)) {
            ENTITY->ignore_player_flag = 3;
            ENTITY->blend_counter = 3;
            ENTITY->move_speed_current = 0xF0;
            dsd_anim(0x0b);
        } else {
            ENTITY->ignore_player_flag = 2;
            ENTITY->move_speed_current = (unsigned short)((short)ENTITY->move_speed_current >> 1);
            ENTITY->blend_counter = 3;
            CB_ALERT |= 0x80;
            dsd_anim(0x0b);
        }
    }
    if (ENTITY->scaMatrixData.localMatrix.t[1] < 0) {
        ENTITY->ignore_player_flag = 2;
        dsd_anim(0x0b);
        ENTITY->move_speed_current = (unsigned short)((short)ENTITY->move_speed_current >> 1);
        ENTITY->blend_counter = 3;
        CB_ALERT |= 0x80;
    }
    dsd_step(0, 0x400);
    dsd_snd(0x4c);
}

static void dsd_damaged_flinch(void)    // 0x201f898: 0x201f834 / 0x201f7c8
{
    if (ENTITY->action_behavior == 0) {
        if (dsd_root(0, 0x400, 5) != 0 && ENTITY->animationId == 9) {
            ENTITY->action_behavior++;
            dsd_anim(10);
            ENTITY->timing_control = 0;
            ENTITY->move_speed_current = 0x82;
        }
        RebirthEnemy_AddSpeed(0);
        return;
    }
    if (ENTITY->animation_frame_id > 7) cerberus_slow_down(0x20, 0x28);
    entity_rotate_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x40);
    if (dsd_root(0, 0x400, 5) != 0) {
        ENTITY->state = 1;
        ENTITY->ignore_player_flag = 0;
        ENTITY->behavior_flags = 4;
        ENTITY->hit_state = 0;
    }
}

static void dsd_damaged_air(void)       // 0x201f6d8
{
    RebirthEnemy_AddSpeed((int)CB_TURN_DELTA);
    entity_ballistic_step(0, CB_LAUNCH_VY, DSD_GRAV, 0);
    if (dsd_step(0, 0x400) != 0 && ENTITY->scaMatrixData.localMatrix.t[1] >= 0) {
        ENTITY->ignore_player_flag = 4;
        ENTITY->scaMatrixData.localMatrix.t[1] = 0;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0;
        dsd_anim(0x0d);
        dsd_snd(0x45);
        if (ENTITY->state == 3) {
            ENTITY->ignore_player_flag = 3;
            ENTITY->action_ticks_counter = 0x46;
            ENTITY->status_flags |= 10;
            dsd_die_shadow();
            // 0x20915d4(shadow, 0x14, 0): a shadow call with no twin here - not ported.
        }
    }
    if (ENTITY->animation_frame_id == 0x11) dsd_snd(0x45);
}

static void dsd_damaged_ground(void)    // 0x201f670
{
    RebirthEnemy_AddSpeed((int)CB_TURN_DELTA);
    cerberus_slow_down(10, 0);
    if (dsd_step(0, 0x400) != 0) {
        ENTITY->ignore_player_flag = 4;
        ENTITY->hit_state = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        dsd_anim(0x0d);
    }
}

static void dsd_damaged_lie(void)       // 0x201f5dc
{
    if (dsd_step(0, 0x400) == 0) return;
    CB_AIFLAGS &= ~CB_AI_HURT;
    ENTITY->status_flags &= 0xFD;
    if ((short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x200) == 0) {
        ENTITY->ignore_player_flag++;
        dsd_anim(3);
    } else {
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior = 1;
        dsd_anim(10);
        ENTITY->move_speed_current = 0x82;
    }
}

static void dsd_damaged_up(bool growl)  // 0x201f56c (5) / 0x201f50c (6)
{
    ENTITY->behavior_flags = 4;
    if (growl && ENTITY->animation_frame_id == 10) dsd_snd(0x46);
    if (dsd_step(0, 0x400) != 0) {
        ENTITY->state = 1;
        ENTITY->ignore_player_flag = 0;
        ENTITY->hit_state = 0;
        CB_ALERT &= 0x7F;
        dsd_snd(0x4a);
    }
    if (!growl) RebirthEnemy_AddSpeed(0);
}

static void dsd_damaged(void)           // 0x201fab8
{
    ENTITY->status_flags &= 0x1F;
    if ((CB_AIFLAGS & CB_AI_HURT) == 0) ENTITY->status_flags |= 0x40;
    entity_check_visual_range(5000);

    switch (ENTITY->ignore_player_flag) {
    case 0: dsd_damaged_begin(); break;
    case 1: dsd_damaged_flinch(); break;
    case 2: dsd_damaged_air(); break;
    case 3: dsd_damaged_ground(); break;
    case 4: dsd_damaged_lie(); break;
    case 5: dsd_damaged_up(true); break;
    case 6: dsd_damaged_up(false); break;
    default: break;
    }
}

// ============================================================================
// The wall-follow (0x201fda4, table 0x211c2d8). DS: the step count is not
// run - CB_PHASE is put to 15 every call from the chase and the stalk (the
// only callers), so "the player is in reach" ends it at once, and nothing
// restarts the sub-state on a limit (the first argument is not read). The
// pick's fallback turn takes the SIGN of the angle to the player.
// ============================================================================
static short dsd_wall_step_wait(void)   // 0x201fcb4
{
    short result = 0;
    if ((CB_PROBE & 1) != 0) {
        ENTITY->action_state++;
        result = CB_TURN_DELTA;
    }
    if (CB_PHASE > 8) CB_PHASE = 8;
    return result;
}

static short dsd_wall_step_pick(short step)     // 0x201fcf0
{
    ENTITY->action_state++;
    CB_PHASE = 0;
    CB_TURN_DELTA = (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, step);
    if (CB_TURN_DELTA == 0) {
        const int a = (int)getAngleTowardsTarget(g_playerEntity.scaMatrixData.localMatrix.t[0],
                                                 g_playerEntity.scaMatrixData.localMatrix.t[2]);
        const short sign = (a == 0) ? 0 : (a < 1 ? -1 : 1);
        CB_TURN_DELTA = (short)(sign * step);
    }
    CB_AIFLAGS &= ~CB_AI_WALL;
    return dsd_wall_step_wait();
}

static short dsd_wall_step_slide(void)  // 0x201fc34
{
    if ((CB_PROBE & 0xF) == 0) {
        ENTITY->action_state++;
        ENTITY->action_ticks_counter = 0;
        CB_TURN_STEP = (short)dsd_probe_both_turns(2, 1);
        if (CB_TURN_STEP == 0) CB_TURN_STEP = -1;
    }
    ENTITY->angle = (short)(ENTITY->angle + CB_TURN_DELTA);
    if (CB_PHASE > 8) CB_PHASE = 8;
    return CB_TURN_DELTA;
}

static short dsd_wall_step_commit(void) // 0x201fba4
{
    const char blocked = (char)dsd_probe_turn((short)(CB_TURN_STEP << 10), 1);
    if ((blocked == 0 && ENTITY->action_ticks_counter == 0) || (CB_PROBE & 1) != 0) {
        ENTITY->action_state = 4;
        CB_TURN_DELTA = CB_TURN_STEP;
        ENTITY->action_ticks_counter = 0x400;
    } else if ((short)ENTITY->action_ticks_counter > 0) {
        ENTITY->action_ticks_counter--;
    }
    return 0;
}

static short dsd_wall_step_run(short step)      // 0x201fb60
{
    ENTITY->angle = (short)(ENTITY->angle + CB_TURN_DELTA * step);
    ENTITY->action_ticks_counter = (unsigned short)((short)ENTITY->action_ticks_counter - step);
    if ((short)ENTITY->action_ticks_counter < 1) {
        ENTITY->action_state = 3;
        ENTITY->action_ticks_counter = 4;
    }
    return CB_TURN_DELTA;
}

static short dsd_wall_follow_step(short probeSpeed)
{
    short sub;
    switch (ENTITY->action_state) {
    case 0:  sub = dsd_wall_step_pick(probeSpeed); break;
    case 1:  sub = dsd_wall_step_wait();           break;
    case 2:  sub = dsd_wall_step_slide();          break;
    case 3:  sub = dsd_wall_step_commit();         break;
    default: sub = dsd_wall_step_run(probeSpeed);  break;
    }
    if (ENTITY->ignore_player_flag == 2 || ENTITY->ignore_player_flag == 9) CB_PHASE = 0x0f;
    if (dsd_probe_toward_player(4) == 0 && CB_PHASE > 0x0c) {
        CB_TURN_STEP = 0;
        CB_AIFLAGS |= CB_AI_WALL;
    }
    if (sub == 0) return 1;
    if (sub < 1)  return 0;
    return 2;
}

// ============================================================================
// Behaviour 1 - the patrol (0x2020584, table 0x211c280). DS: the walk is the
// move's own root motion (0x209109c mode 1, blend 0x100, flags 5) where the
// PC adds speed 8 off line; a dog whose behaviour byte is 7 is sent back to
// the selector; the paw step sounds at frames 1 and 0x1b. The three
// sub-states are the PC's.
// ============================================================================
static void dsd_patrol_pick_turn(void)  // 0x202041c
{
    if ((CB_PROBE & 1) == 0 && (CB_BEHFLAGS != 0 || ENTITY->action_ticks_counter != 0)) {
        ENTITY->action_ticks_counter--;
        return;
    }
    ENTITY->action_behavior++;
    ENTITY->action_ticks_counter = 0x400;

    const char dir = dsd_probe_both_turns(3, 0);
    if (dir == 0) {
        if (CB_BEHFLAGS == 0) {
            CB_TURN_STEP = (rand() & 1) == 0 ? (short)-CB_TURN_DELTA : CB_TURN_DELTA;
        } else {
            CB_TURN_STEP = CB_TURN_DELTA;
        }
    } else {
        CB_TURN_STEP = (short)((short)dir * CB_TURN_DELTA);
        CB_PHASE = 0;
    }
    if (CB_BEHFLAGS == 0) {
        const short toPlayer = (short)turn_toward_target(
            (VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x200);
        if ((int)(short)dir * (int)toPlayer < 0) {
            ENTITY->action_ticks_counter = (unsigned short)((short)ENTITY->action_ticks_counter >> 2);
        }
    }
}

static void dsd_beh_patrol(void)
{
    if (CB_DIST < 0x1194 || PLAYER_ANIM_WORD == PLAYER_UNREACHABLE_A) {
        ENTITY->ignore_player_flag = 0;
        ENTITY->behavior_flags = 4;
        ENTITY->blend_counter = 7;
    }
    if (ENTITY->behavior_flags == 7) ENTITY->ignore_player_flag = 0;
    dsd_root(1, 0x100, 5);
    switch (ENTITY->action_behavior) {
    case 0: cerberus_patrol_begin(); break;         // 0x2020550: the PC's
    case 1: dsd_patrol_pick_turn(); break;
    case 2: cerberus_patrol_turn(); break;          // 0x2020370: the PC's
    default: break;
    }
    if (ENTITY->animation_frame_id == 1 || ENTITY->animation_frame_id == 0x1B) dsd_paw_step();
}

// ============================================================================
// Behaviour 2 - the chase (0x2021780, table 0x211c268). DS: the run is the
// move's root motion (mode 1, blend 0x200, flags 5) and, in sub-states 0 and
// 1, an add-speed of (speed - 0xf0) on top - nothing at full speed, a pull
// back while the dog gets up to it; sound 0x44 when the move comes round.
// The run-down: the wider first turn (+0x20) is taken when CB_AI_REPROBE is
// CLEAR (the PC: when set); the two skid bits put the sub-state to 2 and
// then to 0 in the same breath (0x2021760 / 0x2021768 both write +0x92), so
// the skid sub-state is never entered; the skid, kept as the DS has it,
// adds its speed the same (speed - 0xf0) way.
// ============================================================================
static void dsd_chase_run(void)         // 0x20214f0
{
    cerberus_speed_up(0x14, 0xF0);

    g_playerPosScratch.x = (int)ENTITY->player_pos_x;
    g_playerPosScratch.y = 0;
    g_playerPosScratch.z = (int)ENTITY->player_pos_z;

    short turn;
    if (CB_REPAUSE == 0 && CB_SWERVE < 10 && (short)ENTITY->move_speed_current > 0xEF) {
        turn = (short)turn_toward_target(&g_playerPosScratch, CB_TURN_DELTA);
        entity_rotate_toward_target(&g_playerPosScratch, (unsigned short)CB_TURN_DELTA);
    } else {
        if ((CB_PROBE & 0x11) != 0) {
            const short step = (short)(((CB_AIFLAGS & CB_AI_REPROBE) == 0 ? 0x20 : 0) + CB_TURN_DELTA);
            DSD_GRAV = (short)turn_toward_target(&g_playerPosScratch, step);
            CB_AIFLAGS &= ~CB_AI_REPROBE;
        }
        turn = DSD_GRAV;
        ENTITY->angle = (short)(ENTITY->angle + DSD_GRAV);
        CB_SWERVE--;
        if (CB_SWERVE < 0x0B) {
            CB_SWERVE = 5;
            CB_AIFLAGS &= ~CB_AI_REPROBE;
        }
    }

    if ((CB_PATH & 2) == 0) {
        if ((CB_PATH & 1) == 0) {
            CB_PHASE++;
            if (CB_PHASE == 6) {
                ENTITY->ignore_player_flag = 0;
                ENTITY->behavior_flags = 12;
                CB_BEHFLAGS |= 4;
                return;
            }
        } else {
            CB_PHASE = 0;
            ENTITY->move_speed_current = 0xF0;
            ENTITY->player_pos_x = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
            ENTITY->player_pos_z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
        }
    }

    dsd_set_turn_anim(turn);

    if ((CB_BEHFLAGS & 2) == 0) {
        if ((CB_PROBE & 0x11) != 0) {
            CB_AGGRO += 2;
            if (CB_AGGRO > 0x0F) {
                ENTITY->ignore_player_flag = 0;
                ENTITY->behavior_flags = 9;
                CB_TURN_STEP = (short)(turn << 1);
                CB_AIFLAGS &= ~CB_AI_ACTIVE;
            }
        } else if (CB_AGGRO > 0) {
            CB_AGGRO--;
        }
    } else {
        if (dsd_probe_toward_player(4) != 0 && CB_REPAUSE == 0) {
            ENTITY->action_behavior = 1;
            ENTITY->action_state = 0;
        }
        if (CB_REPAUSE > 0) CB_REPAUSE--;
    }

    if ((CB_AIFLAGS & (CB_AI_SKID | CB_AI_SKID2)) != 0) {
        ENTITY->action_behavior = 2;
        ENTITY->action_behavior = 0;        // the DS's second store, to the same byte
    }
}

static void dsd_chase_turn(void)        // 0x20213e8
{
    cerberus_speed_up(0x14, 0xF0);
    const short dir = dsd_wall_follow_step(0x40);
    if (dir != 3) dsd_set_turn_anim((short)(dir - 1));
    if ((CB_AIFLAGS & CB_AI_WALL) != 0) {
        ENTITY->ignore_player_flag = 0;
        ENTITY->action_behavior = 4;
        CB_TURN_DELTA = (short)((rand() & 7) + 0x3D);
        CB_AIFLAGS &= ~CB_AI_ACTIVE;
        CB_REPAUSE = (short)(((rand() & 3) << 1) + 8);
    }
}

static void dsd_chase_skid(void)        // 0x20212b0
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->action_ticks_counter = 0;
    }
    g_playerPosScratch.x = (int)ENTITY->player_pos_x;
    g_playerPosScratch.y = 0;
    g_playerPosScratch.z = (int)ENTITY->player_pos_z;
    CB_TURN_STEP = (short)turn_toward_target(&g_playerPosScratch, 0x60);

    const short speed = (short)ENTITY->move_speed_current;
    ENTITY->move_speed_current = (unsigned short)(short)(speed - 0xF0);
    RebirthEnemy_AddSpeed(-(int)(short)ENTITY->action_ticks_counter);
    ENTITY->move_speed_current = (unsigned short)speed;

    if (ENTITY->action_state == 1) {
        cerberus_slow_down(0x0E, 10);
        if ((short)ENTITY->move_speed_current < 0x0B) ENTITY->action_state++;
    } else {
        cerberus_speed_up(0x0E, 0xF0);
    }
    ENTITY->angle = (short)(ENTITY->angle + CB_TURN_STEP);
    ENTITY->action_ticks_counter = (unsigned short)((short)ENTITY->action_ticks_counter + CB_TURN_STEP);
    dsd_set_turn_anim(CB_TURN_STEP);

    const short swept = (short)ENTITY->action_ticks_counter;
    const int sweptAbs = swept < 0 ? -(int)swept : (int)swept;
    if (sweptAbs > 0x7FF || CB_TURN_STEP == 0) {
        ENTITY->action_behavior = 0;
        CB_AIFLAGS &= ~(CB_AI_SKID | CB_AI_SKID2);
    }
}

static void dsd_beh_chase(void)
{
    if (ENTITY->action_behavior < 2) {
        const short speed = (short)ENTITY->move_speed_current;
        ENTITY->move_speed_current = (unsigned short)(short)(speed - 0xF0);
        RebirthEnemy_AddSpeed(0);
        ENTITY->move_speed_current = (unsigned short)speed;
    }
    if (dsd_root(1, 0x200, 5) != 0) dsd_snd(0x44);
    switch (ENTITY->action_behavior) {
    case 0: dsd_chase_run(); break;
    case 1: dsd_chase_turn(); break;
    case 2: dsd_chase_skid(); break;
    default: break;
    }
    dsd_consider_attack();
}

// ============================================================================
// Behaviour 3 - the leap (0x202127c, table 0x211c2ec). DS: two leaps in one
// routine.
// - Behaviours 6 and 7 (through the window, dropped by the script) keep the
//   PC's arc: the fall alone (0x201e8b4) and an add-speed, the move stepped a
//   frame an update; no bite on the way.
// - The pounce (behaviour 5) is ONE move, 0x19 (30 frames), carried by its
//   own root motion on all three axes (flags 7) - no arc, no speed: crouch 8
//   updates, in the air to frame 0xe, landing at frame 0x13, the rest the
//   recovery. The bite is tried while CB_AGGRO is 0, at node 0xc's place
//   (0x20d95c4, the PC's reach: 800 weak, 1000, 1500 poisoned - "weak" is
//   health < 0xd always), the player catchable (0x20ad804) and the dog under
//   1800 up; a maul coming (CB_AGGRO 2) turns the dog on the player by 0x20
//   a frame and starts at frame 0xe.
// - The tumble after a bite (move 0x11) falls from where it is with no
//   launch speed (0x20d9c80 with 0 for it), does not spin, and at its end
//   turns the dog round (+0x800) on move 2.
// ============================================================================
static void dsd_leap_crouch(void)       // 0x20211e8
{
    ENTITY->move_speed_current = 0x104;
    if ((unsigned char)(ENTITY->behavior_flags - 6) < 2) RebirthEnemy_AddSpeed(0);
    ENTITY->action_ticks_counter--;
    if (ENTITY->action_ticks_counter == 0 || CB_AIRTICKS != 0) {
        ENTITY->action_behavior++;
        CB_ALERT = 1;
        if (ENTITY->behavior_flags != 7) dsd_snd(0x4a);
    }
    dsd_root(0, 0x400, 7);
}

static void dsd_leap_airborne(void)     // 0x2020fb0
{
    ENTITY->status_flags |= 0x40;
    if ((unsigned char)(ENTITY->behavior_flags - 6) < 2) {
        const unsigned char airTicks = CB_AIRTICKS;
        const short gravity  = DSD_GRAV;
        const short launchVy = CB_LAUNCH_VY;
        dsd_fall(launchVy, gravity, 0);
        RebirthEnemy_AddSpeed(0);
        if ((int)gravity * (int)(airTicks + 1) + (int)launchVy < 1) {
            ENTITY->action_behavior++;
            if (ENTITY->animationId == 6) {
                dsd_anim(7);
                ENTITY->timing_control = 0;
                ENTITY->animation_frame_id = 0;
                ENTITY->blend_counter = 0;
            }
        }
        dsd_step(0, 0x400);
        return;
    }

    dsd_root(0, 0x400, 7);
    int reach = 0x5DC;
    if ((g_playerEntity.healthStatusFlags & 8) == 0) {
        reach = g_playerEntity.health < 0x0d ? 800 : 1000;
    }
    if (CB_AGGRO == 0) {
        CB_AGGRO = dsd_reach((const int*)ENTITY->jointsStructs[s_dsdNodePart[0x0c]].world.t, reach);
        if (CB_AGGRO != 0
            && dsd_player_free()
            && ENTITY->scaMatrixData.localMatrix.t[1] > -1800
            && dsd_bite_player() == 1
            && ENTITY->animation_frame_id != 0) {
            dsd_root(0, 0x400, 7);
            return;
        }
        if (CB_AGGRO == 2) {
            ENTITY->angle = (short)(ENTITY->angle + (short)turn_toward_target(
                (VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x20));
        }
    }
    if (ENTITY->animation_frame_id == 0x0e) {
        if (CB_AGGRO == 2) {
            ENTITY->ignore_player_flag = 6;
            ENTITY->action_behavior = 0;
            ENTITY->status_flags |= 2;
            g_playerEntity.flags |= 2;
        } else {
            ENTITY->action_behavior++;
            if (ENTITY->animationId == 6) {
                ENTITY->timing_control = 0;
                ENTITY->animation_frame_id = 0;
                ENTITY->blend_counter = 0;
                ENTITY->status_flags &= 0xFD;
            }
        }
    }
}

static void dsd_leap_landed(void)
{
    ENTITY->action_behavior++;
    ENTITY->scaMatrixData.localMatrix.t[1] = 0;
    ENTITY->status_flags = (unsigned char)((ENTITY->status_flags & 0xF9) | 0x20);
    dsd_snd(0x49);
}

static void dsd_leap_land(void)         // 0x2020ebc
{
    ENTITY->status_flags |= 0x40;
    ENTITY->status_flags &= 0xFD;
    if ((unsigned char)(ENTITY->behavior_flags - 6) < 2) {
        dsd_fall(CB_LAUNCH_VY, DSD_GRAV, 0);
        RebirthEnemy_AddSpeed(0);
        if (ENTITY->animation_frame_id != 5) dsd_step(0, 0x400);
        if (ENTITY->scaMatrixData.localMatrix.t[1] >= 0) dsd_leap_landed();
    } else {
        dsd_root(0, 0x400, 7);
        if (ENTITY->animation_frame_id == 0x13) dsd_leap_landed();
    }
}

static void dsd_leap_recover(void)      // 0x2020db4
{
    if ((unsigned char)(ENTITY->behavior_flags - 6) < 2) {
        RebirthEnemy_AddSpeed(0);
        cerberus_slow_down(0x40, 0xF0);
    }
    if (dsd_root(0, 0x400, 7) == 0) return;

    ENTITY->status_flags &= 0xFB;
    ENTITY->ignore_player_flag = 0;
    ENTITY->hit_state = 0;
    CB_AIFLAGS &= ~CB_AI_REPROBE;

    if ((CB_PROBE & 0x11) == 0
        || ENTITY->behavior_flags == 6 || ENTITY->behavior_flags == 7
        || (CB_BEHFLAGS & 2) != 0) {
        ENTITY->behavior_flags = 4;
        return;
    }
    ENTITY->behavior_flags = 9;
    CB_TURN_STEP = (short)((short)turn_toward_target(&g_playerPosScratch, CB_TURN_DELTA) << 1);
    if (CB_TURN_STEP == 0) {
        const short dir = (short)dsd_probe_both_turns(1, -1);
        CB_TURN_STEP = (short)(CB_TURN_DELTA * 2 * dir);
    }
}

static void dsd_leap_tumble(void)       // 0x2020cec
{
    if (ENTITY->animation_frame_id < 0x10) RebirthEnemy_AddSpeed(0x800);
    entity_ballistic_step(0, 0, DSD_GRAV, 0);
    if (dsd_step(0, 0x400) != 0 && ENTITY->scaMatrixData.localMatrix.t[1] >= 0) {
        ENTITY->scaMatrixData.localMatrix.t[1] = 0;
        ENTITY->behavior_flags = 4;
        ENTITY->ignore_player_flag = 0;
        CB_AIFLAGS |= CB_AI_REPROBE;
        ENTITY->angle = (short)(ENTITY->angle + 0x800);
        dsd_anim(2);
        dsd_step(0, 0x200);
        RebirthEnemy_AddSpeed(0);
        ENTITY->move_speed_current = 0;
        ENTITY->status_flags &= 0xFD;
        dsd_snd(0x49);
    }
}

static void dsd_beh_leap(void)
{
    switch (ENTITY->action_behavior) {
    case 0: dsd_leap_crouch(); break;
    case 1: dsd_leap_airborne(); break;
    case 2: dsd_leap_land(); break;
    case 3: dsd_leap_recover(); break;
    case 4: dsd_leap_tumble(); break;
    default: break;
    }
    dsd_spawn_blood(ENTITY, s_dsdNodePart[0x0c], 0);
}

// ============================================================================
// Behaviour 4 - the strafe (0x2020c8c, table 0x211c274). DS: the circling is
// the move's root motion (mode 1, blend 0x200, flags 5), no add-speed;
// sound 0x44 when the move comes round. The three sub-states are the PC's
// (with the DS's lean and its attack test).
// ============================================================================
static void dsd_strafe_leave(void)
{
    ENTITY->ignore_player_flag = 0;
    ENTITY->behavior_flags = 4;
    CB_AIFLAGS &= ~CB_AI_ACTIVE;
    if ((CB_BEHFLAGS & 1) == 0) CB_SWERVE = 0x28;
}

static void dsd_strafe_hold(void)       // 0x2020bcc
{
    if ((short)ENTITY->action_ticks_counter < 1) {
        if ((CB_PROBE & 0x11) == 0) {
            dsd_strafe_leave();
        } else {
            const short n = CB_AGGRO;
            CB_AGGRO = (short)(n + 1);
            if (n > 7 && CB_PHASE == 0) {
                ENTITY->action_behavior++;
                CB_TURN_STEP = (short)-CB_TURN_STEP;
                CB_AGGRO = 0;
                return;
            }
        }
        dsd_consider_attack();
    } else {
        ENTITY->action_ticks_counter--;
    }
    dsd_set_turn_anim(CB_TURN_STEP);
}

static void dsd_strafe_accel(void)      // 0x2020b04
{
    if (CB_PHASE != 0) cerberus_speed_up(0x32, 0x82);
    if ((CB_PROBE & 0x11) == 0) {
        dsd_strafe_leave();
    } else {
        const short n = CB_AGGRO;
        CB_AGGRO = (short)(n + 1);
        if (n > 7) {
            ENTITY->action_behavior++;
            ENTITY->move_speed_current = 0xFF7E;
            dsd_anim(10);
            ENTITY->animation_frame_id = 0;
            ENTITY->timing_control = 0;
            CB_AGGRO = 0;
            return;
        }
    }
    dsd_set_turn_anim(CB_TURN_STEP);
}

static void dsd_beh_strafe(void)
{
    ENTITY->angle = (short)(ENTITY->angle + CB_TURN_STEP);
    if (dsd_root(1, 0x200, 5) != 0) dsd_snd(0x44);
    switch (ENTITY->action_behavior) {
    case 0: dsd_strafe_hold(); break;
    case 1: dsd_strafe_accel(); break;
    case 2: cerberus_strafe_spring(); break;        // 0x2020a98: the PC's
    default: break;
    }
}

// ============================================================================
// Behaviour 5 - the alert (0x2020a4c). The PC's, the move a frame an update
// (blend 0x80, the frame counter put back), the head track the DS's.
// ============================================================================
static void dsd_beh_alert(void)
{
    const unsigned char savedFrame = ENTITY->animation_frame_id;
    dsd_step(1, 0x80);
    ENTITY->animation_frame_id = savedFrame;

    if (ENTITY->action_behavior == 0) {             // 0x2020978
        if (CB_DIST < 0x1964
            || PLAYER_ANIM_WORD == PLAYER_UNREACHABLE_A
            || (char)ENTITY->behavior_flags == 11) {
            ENTITY->action_behavior++;
            CB_SWERVE = 0;
            dsd_anim(1);
            ENTITY->animation_frame_id = 0;
            ENTITY->timing_control = 0;
            ENTITY->blend_counter = 0x1F;
            ENTITY->action_ticks_counter = (unsigned short)((rand() & 0xF) + 0x20);
        }
    } else {                                        // 0x2020940
        dsd_head_track();
        ENTITY->action_ticks_counter--;
        if (ENTITY->action_ticks_counter == 0) {
            ENTITY->ignore_player_flag = 0;
            ENTITY->behavior_flags = 12;
        }
    }
}

// ============================================================================
// Behaviour 6 - the maul (0x202090c: 0x202085c / 0x202075c). DS:
// - the start: move 8 (144 frames), the dog on the floor, the player turned
//   to FACE the dog (angle + 0x800; the PC: the dog's own angle) with flags
//   |= 2 (the PC: 6), the dog put on the player's place and the player moved
//   900 along the dog's facing (0x201e72c; the PC: the animation's vertex),
//   the player's state bytes 7 / 2 / 0 / 0 - which runs the dog's own player
//   routine (RebirthDog_PlayerMauled)
// - the run: move 8 with its root motion on all three axes (flags 7), blend
//   0x1000; the kill at frame 140 (the PC: 42); sounds 0x47 at frame 42,
//   0x4b and the player's voice 3 at 96, the player's scream and the blood
//   (8 billboards) at 91 - on the player's node 1 (the chest, our part 0)
//   and the dog's node 0xc; no grey tint
// - not ported: the byte at 0x2143cc0 + 0xf43 set to 1 with the kill
//   (GUESS: which death the game-over shows)
// ============================================================================
static void dsd_maul_begin(void)        // 0x202085c
{
    ENTITY->action_behavior++;
    dsd_anim(8);
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control = 0;
    ENTITY->blend_counter = 0;
    ENTITY->scaMatrixData.localMatrix.t[1] = 0;
    CB_AGGRO = 0xB8;
    CB_BLOOD = 0;
    g_playerEntity.flags |= 2;
    g_playerEntity.directionAngle = (short)(ENTITY->angle + 0x800);
    dsd_place_at_player(900);
    CB_SWERVE = 0;
    g_playerEntity.isBeingAttackedFlag = 1;
    g_playerEntity.animationId = 7;
    g_playerEntity.animFrameId = 2;
    g_playerEntity.action_behavior = 0;
    g_playerEntity.action_state = 0;
    g_rebirthDogMaul = true;
    ENTITY->move_speed_current = 0;
}

static void dsd_maul_run(void)          // 0x202075c
{
    if (ENTITY->animation_frame_id < 0x14) {
        // 0x20d9854: the scratch vector turned by the dog's facing, taken off
        // its place, into both bodies' +0xaa / +0xac - no animation vertex is
        // fetched first (as the DS zombie's grab).
        g_matrixScratch = g_identityMatrixData;
        RotMatrixY(ENTITY->angle, &g_matrixScratch);
        ApplyMatrixSV(&g_matrixScratch, &g_svecScratch, &g_svecScratch);
        ENTITY->unk_c6 = (unsigned short)(short)((short)ENTITY->scaMatrixData.localMatrix.t[0] - g_svecScratch.x);
        ENTITY->unk_c8 = (unsigned short)(short)((short)ENTITY->scaMatrixData.localMatrix.t[2] - g_svecScratch.z);
        g_playerEntity.unk_c6 = ENTITY->unk_c6;
        g_playerEntity.unk_c8 = ENTITY->unk_c8;
    }
    if (dsd_root(0, 0x1000, 7) != 0) ENTITY->action_behavior++;

    const unsigned char frame = ENTITY->animation_frame_id;
    if (frame == 0x8C) g_playerEntity.health = -1;                  // 0x20ad70c(-1)
    if (frame == 0x2A) dsd_snd(0x47);
    if (frame == 0x60) {
        dsd_snd(0x4b);
        dsd_player_voice(3);
    }
    if (frame == 0x5B) {
        CB_BLOOD = 8;
        Play3DSnd(3, 3, 0, (int)g_playerEntity.scaMatrixData.localMatrix.t);
    }
    if (CB_BLOOD != 0) {
        dsd_spawn_blood(&g_playerEntity, 0, 3);                     // the player's node 1: part 0
        dsd_spawn_blood(ENTITY, s_dsdNodePart[0x0c], 0);
    }
}

static void dsd_beh_maul(void)
{
    if (ENTITY->action_behavior == 0) dsd_maul_begin();
    else if (ENTITY->action_behavior == 1) dsd_maul_run();
}

// ============================================================================
// Behaviours 7 and 8 - the "bite" wait and the scripted idle (0x2020720,
// 0x2020658). The PC's, a frame an update; the wait ends at 0x1194 or under
// (the PC: under 0x1195 - the same).
// ============================================================================
static void dsd_beh_bite(void)
{
    dsd_step(1, 0x100);
    if (ENTITY->action_behavior == 0) {
        if (CB_DIST <= 0x1194 || PLAYER_ANIM_WORD == PLAYER_UNREACHABLE_A) {
            ENTITY->action_behavior++;
            dsd_anim(ENTITY->animationId + 1);
            ENTITY->animation_frame_id = 0;
            ENTITY->timing_control = 0;
            ENTITY->blend_counter = 0xF;
            CB_SWERVE = 0;
        }
        return;
    }
    dsd_head_track();
    if (ENTITY->animation_frame_id == 0x21) {
        ENTITY->ignore_player_flag = 0;
        ENTITY->behavior_flags = 4;
        ENTITY->hit_state = 0;
    }
}

static void dsd_beh_scd(void)
{
    ENTITY->ignore_player_flag = 0;
    dsd_step(0, 0x100);
}

// ============================================================================
// Behaviour 9 - the stalk (0x2020140, table 0x211c2b8). DS: the walk is the
// move's root motion (mode 1, blend 0x200, flags 5), no add-speed; "the
// player is running" is the player's +0xa1 == 3 in the near test (the PC:
// speed over 200 in both); only the one "cannot be reached" player state
// (0x140301); the paw step at frames 1 and 0x1b; the growl is 0x46.
// ============================================================================
static void dsd_stalk_arc(void)         // 0x201ffc4
{
    ENTITY->angle = (short)(ENTITY->angle + CB_TURN_DELTA);
    ENTITY->action_ticks_counter--;
    if (ENTITY->action_ticks_counter == 0) {
        ENTITY->action_behavior++;
        const unsigned short a = (unsigned short)(rand() & 0xF);
        const unsigned short b = (unsigned short)(rand() & 7);
        ENTITY->action_ticks_counter = (unsigned short)((0x1E - a) + b);
    }
}

static void dsd_stalk_reface(void)      // 0x201fe84
{
    ENTITY->action_ticks_counter--;
    if (ENTITY->action_ticks_counter != 0 && (CB_PROBE & 1) == 0) return;
    CB_TURN_DELTA = (short)turn_toward_target(
        (VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, (short)((rand() & 7) + 0x10));
    ENTITY->action_behavior = 1;
    ENTITY->action_ticks_counter = (unsigned short)((rand() & 0x1F) + 0x2D);
    if ((rand() & 0x3F) > 0x30) dsd_snd(0x46);
}

static void dsd_beh_stalk(void)
{
    cerberus_speed_up(2, 0x28);
    dsd_root(1, 0x200, 5);
    switch (ENTITY->action_behavior) {
    case 0: cerberus_stalk_begin(); break;          // 0x2020074: the PC's
    case 1: dsd_stalk_arc(); break;
    case 2: dsd_stalk_reface(); break;
    case 3:                                         // 0x201fe54
        dsd_wall_follow_step(0x10);
        if ((CB_AIFLAGS & CB_AI_WALL) != 0) ENTITY->action_behavior = 0;
        break;
    default: break;
    }
    if (ENTITY->animation_frame_id == 1 || ENTITY->animation_frame_id == 0x1B) dsd_paw_step();
    dsd_head_track();

    if (dsd_probe_toward_player(8) != 0 && ENTITY->action_behavior != 3) {
        ENTITY->action_behavior = 3;
        ENTITY->action_state = 0;
    }

    if (CB_DIST < 0x9C4) {
        CB_AGGRO++;
        if ((CB_BEHFLAGS & 4) != 0) CB_AGGRO = 0x41;
        if (g_playerEntity.attackAnim == 3) CB_AGGRO += 0x14;
        if ((short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x80) == 0
            && CB_DIST > 800) {
            ENTITY->ignore_player_flag = 0;
            ENTITY->behavior_flags = 5;
            g_cerberusBarked = 1;
        }
    } else {
        if (CB_AGGRO > 0) CB_AGGRO--;
        if ((short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x80) == 0
            && (short)g_playerEntity.move_speed_current > 200) {
            CB_AGGRO += 6;
        }
    }

    if (CB_AGGRO > 0x40
        || PLAYER_ANIM_WORD == PLAYER_UNREACHABLE_A
        || (g_cerberusBarked != 0 && (CB_BEHFLAGS & 4) == 0)) {
        ENTITY->ignore_player_flag = 0;
        ENTITY->behavior_flags = 4;
        CB_SWERVE = 0;
        if (g_cerberusBarked == 0) {
            dsd_snd(0x4a);
            g_cerberusBarked = 1;
        }
    }
}

// ============================================================================
// The selector (0x2021d04, table 0x211c358) - what each behaviour byte sets
// up. DS: every one names its move (0x20559cc), so the chase starts on move
// 2 and the pounce (behaviour 5) on move 0x19, the DS's own; the patrol's
// swerve is 0x1e (the PC: a random 0-15); the script's drop (7) runs at
// 0x104 (the PC: 0x118). The rest is the PC's.
// ============================================================================
static void dsd_select_stalk(void)      // 0x2021800
{
    ENTITY->ignore_player_flag = 9;
    dsd_anim(1);
    ENTITY->animation_frame_id = (unsigned char)(rand() & 0x1F);
    ENTITY->blend_counter = 0;
    CB_AGGRO = 0;
    ENTITY->move_speed_current = 0;
    if ((CB_BEHFLAGS & 4) == 0) CB_BEHFLAGS |= 2;
    ENTITY->hit_state = 0;
}

static void dsd_select_patrol(void)     // 0x2021bf0
{
    CB_BEHFLAGS = 4;
    if ((char)ENTITY->behavior_flags == 3) {
        dsd_select_stalk();
        return;
    }
    ENTITY->ignore_player_flag = 1;
    const CerberusWalkParams& row = cerberus_walk_params[ENTITY->behavior_flags >> 1];
    dsd_anim(row.animId);
    ENTITY->animation_frame_id = (unsigned char)(rand() & 0x1F);
    ENTITY->move_speed_current = (unsigned short)row.speed;
    CB_TURN_DELTA = (short)(((ENTITY->behavior_flags >> 1) + 1) * 0x10);
    CB_BEHFLAGS   = (short)(ENTITY->behavior_flags & 1);
    CB_SWERVE     = 0x1E;
    ENTITY->blend_counter = 0xF;
}

static void dsd_select_chase(void)      // 0x2021ae0
{
    if (ENTITY->blend_counter > 7) ENTITY->blend_counter = 7;
    CB_TURN_DELTA = (short)((rand() & 7) + 0x3D);
    CB_AGGRO  = 0;
    CB_PHASE  = 0;
    CB_SWERVE = 0;
    DSD_GRAV  = 0;
    if ((CB_AIFLAGS & CB_AI_REPROBE) != 0) CB_SWERVE = (short)((rand() & 0xF) + 0x14);
    ENTITY->ignore_player_flag = 2;
    dsd_anim(2);
    ENTITY->player_pos_x = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
    ENTITY->player_pos_z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
    CB_AIFLAGS = (short)((CB_AIFLAGS & ~(CB_AI_SKID | CB_AI_LOCKED_ON)) | CB_AI_ACTIVE);
}

static void dsd_select_entrance(void)   // 0x20219a0
{
    CB_AIRTICKS = 0;
    const unsigned char beh = ENTITY->behavior_flags;
    if (beh == 5) {
        if (ENTITY->animationId == 0x10)      ENTITY->angle = (short)(ENTITY->angle - 0x20);
        else if (ENTITY->animationId == 0x0F) ENTITY->angle = (short)(ENTITY->angle + 0x20);
        dsd_anim(0x19);
        ENTITY->move_speed_current = 0x41;
        CB_LAUNCH_VY = 300;
        DSD_GRAV = -40;
    } else if (beh == 6) {
        ENTITY->status_flags |= 6;
        ENTITY->move_speed_current = 0x41;
        CB_LAUNCH_VY = 0x1E0;
        DSD_GRAV = -40;
        dsd_anim(6);
        CB_BEHFLAGS = 5;
        ENTITY->hit_state = 1;
    } else if (beh == 7) {
        ENTITY->status_flags |= 4;
        dsd_anim(7);
        CB_AIRTICKS = 10;
        ENTITY->move_speed_current = 0x104;
        CB_LAUNCH_VY = 400;
        DSD_GRAV = -40;
        CB_BEHFLAGS = 5;
        ENTITY->hit_state = 1;
    }
    ENTITY->ignore_player_flag = 3;
    ENTITY->blend_counter = 3;
    ENTITY->action_ticks_counter = 8;
    CB_AGGRO = 0;
    CB_BLOOD = 0;
}

static void dsd_behavior_select(void)
{
    CB_ALERT = 0;
    ENTITY->timing_control = 0;
    if ((CB_AIFLAGS & CB_AI_ACTIVE) != 0) ENTITY->animation_frame_id = 0;
    const unsigned char beh = ENTITY->behavior_flags;
    if (beh == 0x80) {                              // 0x2021cdc
        ENTITY->ignore_player_flag = 8;
        dsd_anim(0);
        ENTITY->blend_counter = 0xF;
        return;
    }
    switch (beh) {
    case 0: case 1: case 2: case 3: dsd_select_patrol(); break;
    case 4: dsd_select_chase(); break;
    case 5: case 6: case 7: dsd_select_entrance(); break;
    case 8:                                         // 0x2021970
        ENTITY->ignore_player_flag = 7;
        dsd_anim(4);
        ENTITY->blend_counter = 0;
        ENTITY->hit_state = 1;
        break;
    case 9: cerberus_beh_select_strafe(); break;    // 0x20218dc: the PC's
    case 10: case 11:                               // 0x2021890
        ENTITY->ignore_player_flag = 5;
        dsd_anim(0);
        ENTITY->blend_counter = 0xF;
        ENTITY->animation_frame_id = 0;
        ENTITY->action_ticks_counter = 0x14;
        CB_TURN_STEP = 0;
        CB_AGGRO = 0;
        ENTITY->hit_state = 1;
        break;
    case 12: dsd_select_stalk(); break;
    default: break;                                 // the DS's table ends at 12 too
    }
}

// ============================================================================
// State 1 - the behaviour driver (0x2021d58). The PC's.
// ============================================================================
static void dsd_behavior_run(void)
{
    if (ENTITY->behavior_flags == 0x80) ENTITY->ignore_player_flag = 0;

    const int dx = g_playerEntity.scaMatrixData.localMatrix.t[0] - ENTITY->scaMatrixData.localMatrix.t[0];
    const int dz = g_playerEntity.scaMatrixData.localMatrix.t[2] - ENTITY->scaMatrixData.localMatrix.t[2];
    CB_DIST = (dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz);

    CB_PATH = (unsigned char)entity_pathfind_update();
    ENTITY->status_flags &= 0x1F;
    ENTITY->status_flags |= 0x40;
    if (CB_ALERT == 0) entity_check_visual_range(5000);

    if (ENTITY->ignore_player_flag == 0) {
        dsd_behavior_select();
        ENTITY->action_behavior = 0;
        ENTITY->action_state = 0;
    }
    switch (ENTITY->ignore_player_flag) {
    case 1: dsd_beh_patrol(); break;
    case 2: dsd_beh_chase(); break;
    case 3: dsd_beh_leap(); break;
    case 4: dsd_beh_strafe(); break;
    case 5: dsd_beh_alert(); break;
    case 6: dsd_beh_maul(); break;
    case 7: dsd_beh_bite(); break;
    case 8: dsd_beh_scd(); break;
    case 9: dsd_beh_stalk(); break;
    default: break;
    }
}

// ============================================================================
// State 0 - the set-up (0x2021e70). The PC's (cerberus_init - the same
// health table, the same nudge of 500 along the facing, the same flags),
// then the DS's: no move (+0xa1 = 0xff), move 0 started, and one step of it
// with its root motion (0x209109c mode 1, blend 0x200, flags 5).
// The DS also puts its routine for the mauled player in the player's
// state-7 table here (0x213ae98 [2] = 0x201f21c): ours is asked for by
// g_rebirthDogMaul, set when a dog takes the player down.
// ============================================================================
static void dsd_init(void)
{
    cerberus_init();
    ENTITY->blend_counter = 0;
    ENTITY->animationId = 0xFF;
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control = 0;
    dsd_anim(0);
    dsd_root(1, 0x200, 5);
}

// The state call of the update (0x202211c, table 0x211c300).
static void dsd_state(void)
{
    switch (ENTITY->state) {
    case 0: dsd_init(); break;
    case 1: dsd_behavior_run(); break;
    case 2: dsd_damaged(); break;
    case 3: dsd_die(); break;
    default: break;
    }
}
