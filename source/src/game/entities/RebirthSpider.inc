// ============================================================================
// RebirthSpider.inc - REBIRTH MODE: Deadly Silence's Web Spinner (RE1 id 3,
// DS model and moves em0300; DS code 0x2022258-0x2025e28, update 0x2025a00)
// and its young (DS kind 0x17, update 0x2053880). Included at the end of
// WebSpinner.cpp; web_spinner_update hands the whole update to dss_update
// while DSS is true. Port addition, no PC address; every address below is the
// DS ARM9 program's. Research/DS_Rebirth/spider_diff.md lists each DS routine
// against its PC twin.
//
// The DS spider is the PC spider's program rebuilt: the same states, pickers
// and tables. What differs:
//  - its own 14 moves (REBIRTH/RBSPIDER.ANM), named by the animation number
//    itself (0x20559cc: a new number loads that move from frame 0), stepped a
//    frame an update (0x2075738), looping (mode 1) in every walk and idle;
//  - no leg-reach speed (the PC's ws_leg_reach): walks move at a fixed 0x28,
//    the lunge's run-up at 0x32, its rush gains 0x14 an update;
//  - the ceiling drop falls at 0x28 an update more each update;
//  - a hit leg is HIDDEN (a parts word, +0x196) with blood sprays, where the
//    PC throws the joint; the death by a heavy hit hides parts the same way;
//  - the two slower deaths play moves 4, 10 and 5 through to their ends and
//    then give the young by themselves;
//  - the young are at most 6 (10 from a nest), spawn kind 5 is a nest of
//    young with no spider, kind 4 the spider lying dead;
//  - the young's own rules (0x2053880) in place of the PC's FUN_0048a730.
//
// DS node numbers (the model's node list: EM0300, obj1, obj10..obj19, obj2,
// obj20, obj3..obj9; objK is our part K-1) are turned into our joints by
// s_dssNodePart.
//
// Not ported, each marked where it would be:
//  - 0x2022258: the corpse's legs curled (fixed turns written into nine
//    nodes once the heavy death set parts bit 0x8000);
//  - 0x209fbcc(1) (parts bit 1): a bit set in the DS model's own flags;
//  - 0x20915d4: the shadow slid 40 a frame during the death fall;
//  - 0x20a2fbc: the young tried against the room's action zones;
//  - the player's voice 0 at a bite (0x20abd88), Master of Knifing's hooks
//    (0x213ad48 + 4: 0x20937bc, 0x20936b4, 0x2094d6c and the mode block at
//    the end of 0x20257ac);
//  - the young as enemies of their own that can be shot (the DS gives each
//    a slot of the enemy list and the model em0301; ours are the PC's clones
//    in the room buffer, drawn with the PC model's young mesh).
// ============================================================================

// What the DS spider keeps that ours has no field for, beside the enemy list.
static struct DssExtra {
    unsigned short parts;       // +0x196: the parts gone
    unsigned char  young;       // ours: the young out (the DS's are list entries)
    unsigned char  stain;       // the shadow already made the corpse's (DS shadow +0x2e == 3)
} s_dssExtra[30];
static inline DssExtra* dss_x(void)
{
    const int i = (int)(ENTITY - g_EnemiesList);
    return &s_dssExtra[(i >= 0 && i < 30) ? i : 0];
}
#define DSS_PARTS (dss_x()->parts)
#define DSS_YOUNG (dss_x()->young)
#define DSS_STAIN (dss_x()->stain)

// DS node -> our part; -1 the model's root (the spider itself).
static const signed char s_dssNodePart[21] = {
    -1, 0, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 1, 19, 2, 3, 4, 5, 6, 7, 8
};
// 0x209fbf0 -> 0x27e009c: the matrix a DS node's place is taken from.
static void* dss_node_matrix(int node)
{
    if (node < 0 || node > 20) node = 0;
    const int part = s_dssNodePart[node];
    if (part < 0 || part >= ENTITY->jointCount) return (void*)&ENTITY->scaMatrixData.localMatrix;
    return (void*)&ENTITY->jointsStructs[part].world;
}

// 0x20559cc (-> 0x20a0490): another animation number is another move, from
// its frame 0; the same number again is left playing.
static void dss_anim(int n)
{
    if ((unsigned char)n == WS_ANIM_ID) return;
    WS_ANIM_ID = (unsigned char)n;
    RebirthEnemy_Force(n);
}
static inline int dss_step(unsigned int mode, int blendStep) { return RebirthEnemy_Step(mode, blendStep); }   // 0x2075738

// 0x20b8110(id, 0): a DS sound. The spider's are 0xa1-0xa6 where the PC plays
// its sounds 1-7 at the same places (0xa2 the landing = 3, 0xa3 the bite = 4,
// 0xa4 = 5, 0xa5 the young squashed = 6, 0xa6 the spit = 7), so the number is
// taken as id - 0x9f. GUESS for 0xa1 (the legs; the PC plays 1 or 2 there).
static void dss_snd(int id)
{
    Snd_em((unsigned char)(id - 0x9f));
}

// The DS copies the four words at 0x27e0090 into its place scratch
// (0x27e0054): the PC's copy of *(g_deadMoveValue + 0x14).
static void dss_spawn_offset(void)
{
    const int* spawn = (const int*)((char*)g_deadMoveValue + 0x14);
    g_playerPosScratch.x   = spawn[0];
    g_playerPosScratch.y   = spawn[1];
    g_playerPosScratch.z   = spawn[2];
    g_playerPosScratch.pad = spawn[3];
}

// The six billboards of a blood spray on a matrix (0x20182bc x 6).
static void dss_spray_at(void* m)
{
    Effect_CreateBillboard(3, 0, 0,     m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 0, 0x800, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 1, 0x5e8, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 2, 0x9f4, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 4, 0xb84, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 2, 0xdb8, m, &g_playerPosScratch, 0);
}
// 0x2022584: the blood spray at a node.
static void dss_spray(int node)
{
    dss_spawn_offset();
    dss_spray_at(dss_node_matrix(node));
}
// 0x202295c(node, group): billboard type 0 at a node, the offset whatever
// the caller left in the place scratch.
static void dss_bill0(int node, int group)
{
    Effect_CreateBillboard(0, (unsigned char)group, 0, dss_node_matrix(node), &g_playerPosScratch, 0);
}

// 0x20555b4 (+ the PC's BillboardSetColor at the same places): the shadow
// made the corpse's stain; the spider put on the floor.
static void dss_stain(void)
{
    BillboardSetColor(&ENTITY->pushVelocity, 1, 2, 0x00df809f);
    DSS_STAIN = 1;
    WS_Y = 0;
}

// 0x20ad804: the player can be caught (as the zombie's dsz_player_free; the
// DS's two bytes at 0x2147cc0 + 0x542 / + 0x543 are not mapped).
static bool dss_player_free(void)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return false;
    if (g_playerEntity.health < 0) return false;
    if (g_playerEntity.animationId != 1) return false;
    return (g_main_state_flags & 0x01000900) == 0;
}

// 0x20226ec, every update: each bit of the parts word hides its node (the DS
// by a 1/4096 scale, which the node below inherits; ours clears the drawn
// bit of the part and of the leg's second part). 0x100 node 14, 0x200 node
// 12, 2 node 13, 4 node 4, 8 node 8, 0x10 node 10, 0x20 node 2, 0x40 node
// 15, 0x80 node 17. Bit 1 is 0x209fbcc(1), a bit of the DS model's flags -
// not ported.
static void dss_hide_parts(void)
{
    static const struct { unsigned short bit; unsigned char node; } table[9] = {
        { 0x100, 14 }, { 0x200, 12 }, { 0x02, 13 }, { 0x04, 4 }, { 0x08, 8 },
        { 0x10, 10 }, { 0x20, 2 }, { 0x40, 15 }, { 0x80, 17 }
    };
    const unsigned short parts = DSS_PARTS;
    if (parts == 0) return;
    for (int k = 0; k < 9; k++) {
        if ((parts & table[k].bit) == 0) continue;
        const int part = s_dssNodePart[table[k].node];
        if (part < ENTITY->jointCount) ENTITY->jointsStructs[part].flags &= 0xFE;
        // a leg's first part (3, 5 ... 17) carries its second
        if (part >= 3 && part <= 17 && (part & 1) != 0 && part + 1 < ENTITY->jointCount)
            ENTITY->jointsStructs[part + 1].flags &= 0xFE;
    }
}

// ----------------------------------------------------------------------------
// The young. 0x20229b0(count, spider): at most 6 unless the spider is a nest
// (kind 5); each at the spider's place, turned 0x100 further than the last,
// its state bytes 0, small collision profile. Ours are the PC's clones
// (ws_clone_entity) with the DS's start values written over them; their
// health is made 0 (the DS's can be shot and a health below 0 squashes one -
// ours cannot be shot, and the clone copies the dead spider's health).
// ws_clone_entity draws one random number a clone that the DS does not.
// ----------------------------------------------------------------------------
static void dss_spawn_young(unsigned int count)
{
    if (ENTITY->behavior_flags != 5 && count > 6) count = 6;
    if (count == 0 || DSS_YOUNG != 0) return;
    ws_clone_entity((unsigned char)count, 0xf2, ENTITY->jointCount, (unsigned int*)&ENTITY->scd_target_ptr);
    Entity* y = reinterpret_cast<Entity*>(ENTITY->scd_target_ptr);
    for (unsigned int k = 0; k < count; k++, y = (Entity*)((char*)y + 0x18c)) {
        eub(y, 0x00) = 3;               // +8 = 1 | 2
        eub(y, 0x84) = 0;
        eub(y, 0x85) = 0;
        eub(y, 0x86) = 0;
        eub(y, 0x87) = 0;
        eub(y, 0x8a) = 0;               // +0x96
        ew(y, 0xca) = 0;                // +0xae
        ew(y, 0x174) = 0;               // +0x184, the squash sound's wait
        y->health = 0;
        y->Sca_info = (unsigned int)(uintptr_t)ws_sca_info_small;
    }
    DSS_YOUNG = (unsigned char)count;
}

// 0x20d9c80: one update of an arc for ENTITY - forward along its facing (the
// DS's own turn: as RebirthEnemy_AddSpeed), up by vy0 + ticks * gravity, to
// the ground height. The PC's entity_ballistic_step with the DS arithmetic.
static int dss_ballistic(short fwd, short vy0, short gravity, int ground)
{
    const int a = WS_ANGLE;
    WS_X += (RebirthEnemy_Cos(a) * fwd) / 0x1000;
    WS_Z += (-RebirthEnemy_Sin(a) * fwd) / 0x1000;
    const int vy = (short)(gravity * (int)eub(ENTITY, 0xbc) + vy0);
    WS_Y -= vy;
    if (ground < WS_Y) {
        WS_Y = ground;
        return vy;
    }
    eub(ENTITY, 0xbc) = (unsigned char)(eub(ENTITY, 0xbc) + 1);
    return 0;
}

// 0x2053880 and its states (table 0x211cfc4; the run state's steps, table
// 0x211cfd8), for one young in ENTITY. Clone bytes used: 0x84 the DS state
// (0 set-up, 1 running, 3 squashed, 4 a stain), 0x85 the running step, 0x87
// "runs from a moving player" (+0x17e), 0xc2 speed, 0xc4 the count, 0xbc
// the arc's ticks, 0x16c the turn / the jump's rise (+0x17c), 0x170 "bit
// already" (+0x180), 0x172 the swing (+0x182), 0x174 the sound's wait.
static void dss_young_logic(void)
{
    ws_dist();
    const int dist = g_playerDisplacement;
    if (eub(ENTITY, 0x84) != 4 &&
        (ENTITY->health < 0 ||
         (dist < 400 && g_playerEntity.move_speed_current != 0 && eub(ENTITY, 0x85) != 5))) {
        eub(ENTITY, 0x84) = 3;
    }
    if (ew(ENTITY, 0x174) != 0) ew(ENTITY, 0x174) = (short)(ew(ENTITY, 0x174) - 1);

    switch (eub(ENTITY, 0x84)) {
    case 0:                                         // 0x205374c
        eub(ENTITY, 0x84) = 1;
        eub(ENTITY, 0x85) = 0;
        eub(ENTITY, 0x86) = 0;
        eu(ENTITY, 0x1c) = 0;
        ENTITY->Sca_info = (unsigned int)(uintptr_t)ws_sca_info_small;
        eub(ENTITY, 0x87) = (unsigned char)((rand() & 3) == 0);
        eub(ENTITY, 0xc1) = 0;
        ew(ENTITY, 0xc2) = (short)((rand() & 0x1f) + 100);
        ew(ENTITY, 0xc4) = (short)(rand() & 0x3f);
        eub(ENTITY, 0xbc) = 0;
        eub(ENTITY, 0x8a) = 0;
        WS_BLEND = 3;
        break;
    case 1:                                         // 0x205370c (the place kept is the tail's, below)
        switch (eub(ENTITY, 0x85)) {
        case 0: {                                   // 0x20535fc
            eub(ENTITY, 0x85) = 1;
            ew(ENTITY, 0xc4) = (short)((rand() & 0x3f) + 1);
            ew(ENTITY, 0xc2) = (short)((rand() & 0x1f) + 100);
            const int r1 = rand();
            const int r2 = rand();
            ew(ENTITY, 0x16c) = (short)((r1 & 0x3f) * ((r2 & 1) - 1));
            ew(ENTITY, 0x172) = 0x80;
        }
        // falls into the swing
        case 1: {                                   // 0x2053524
            int turn = (int)(short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x3e);
            if (g_playerEntity.move_speed_current != 0 && eub(ENTITY, 0x87) != 0) turn = -turn;
            WS_ANGLE = (short)(WS_ANGLE + ew(ENTITY, 0x172) + (short)turn + ew(ENTITY, 0x16c));
            ew(ENTITY, 0x172) = (short)-ew(ENTITY, 0x172);
            ew(ENTITY, 0xc4) = (short)(ew(ENTITY, 0xc4) - 1);
            if (ew(ENTITY, 0xc4) == 0) {
                eub(ENTITY, 0x85) = (unsigned char)((turn == 0 && dss_player_free()) ? 4 : 2);
            }
            RebirthEnemy_AddSpeed(ew(ENTITY, 0x172));       // 0x20532a8 (0x20a2fbc after it: not ported)
            break;
        }
        case 2:                                     // 0x20534b8
            eub(ENTITY, 0x85) = 3;
            ew(ENTITY, 0xc4) = (short)((rand() & 0x1f) + 1);
            ew(ENTITY, 0x172) = 0;
        // falls into the wait
        case 3:                                     // 0x2053498
            ew(ENTITY, 0xc4) = (short)(ew(ENTITY, 0xc4) - 1);
            if (ew(ENTITY, 0xc4) == 0) eub(ENTITY, 0x85) = 0;
            break;
        case 4:                                     // 0x20533e4
            eub(ENTITY, 0x85) = 5;
            ew(ENTITY, 0xc2) = (short)((rand() & 0x1f) + 0x8c);
            eub(ENTITY, 0xbc) = 0;
            ew(ENTITY, 0x16c) = (short)((rand() & 0x7f) + 100);
            ew(ENTITY, 0x170) = 0;
            ew(ENTITY, 0x172) = 0;
        // falls into the jump
        case 5: {                                   // 0x20532cc
            if (dss_ballistic(ew(ENTITY, 0xc2), ew(ENTITY, 0x16c), -30, 0) != 0) eub(ENTITY, 0x85) = 2;
            const int y = WS_Y;
            RebirthEnemy_AddSpeed(ew(ENTITY, 0x172));       // 0x20532a8
            WS_Y = y;
            if (dist < 800 && ew(ENTITY, 0x170) == 0) {
                // (the player's voice 0, 0x20abd88: not ported)
                WS_ANGLE = (short)(WS_ANGLE + 0x400);
                ew(ENTITY, 0xc2) = (short)(ew(ENTITY, 0xc2) - 0x3c);
                ew(ENTITY, 0x170) = 1;
                g_playerPosScratch.x = 0;
                g_playerPosScratch.y = 0;
                g_playerPosScratch.z = 0;
                Effect_CreateBillboard(0, 0, 0, (void*)((char*)ENTITY + 0x20), &g_playerPosScratch, 0);
                g_playerEntity.health = (short)(g_playerEntity.health - 2);     // 0x20ad71c(id, 2)
                if (g_playerEntity.health < 0) g_playerEntity.health = 1;       // 0x20ad70c(1)
                g_playerEntity.action_behavior = 100;
                g_playerEntity.isBeingAttackedFlag = 1;
            }
            break;
        }
        }
        break;
    case 3:                                         // 0x20531c0: squashed
        g_animFrameIdSave = 0xff55df;
        g_svecScratch.x = 0;
        g_svecScratch.y = 0;
        g_svecScratch.z = 0;
        g_playerPosScratch.x = 0;
        g_playerPosScratch.y = 0;
        g_playerPosScratch.z = 0;
        Effect_CreateBillboard(0, 0, 0, (void*)((char*)ENTITY + 0x20), &g_playerPosScratch, 0);
        // The DS: +8 |= 8 | 2 and the model taken away, the shadow (500 x
        // 500) left as the stain. Ours: the PC's "spent" young - no status,
        // its stain the fade sprite on this quad.
        eub(ENTITY, 0x00) = 0;
        FUN_004565f0(&g_svecScratch, (SVECTOR*)((char*)ENTITY + 0xe4), 500, 500);
        WS_Y = 0;
        if (ew(ENTITY, 0x174) == 0) {
            dss_snd(0xa5);
            ew(ENTITY, 0x174) = 0x2d;
        }
        eub(ENTITY, 0x84) = 4;
        break;
    default:
        break;
    }
}

// Every young of the spider in ENTITY: the DS rules above while the game
// runs, then the PC's own drawing of a clone (FUN_0048a730's tail) - but a
// squashed one draws its stain only, as the DS takes its model away.
static void dss_update_webs(int count)
{
    Entity* const saved = ENTITY;
    ENTITY = reinterpret_cast<Entity*>(ENTITY->scd_target_ptr);
    for (; count > 0; count--, ENTITY = (Entity*)((char*)ENTITY + 0x18c)) {
        eub(ENTITY, 0x03) = (unsigned char)is_entity_in_switch_zone(
            (VECTOR*)((char*)ENTITY + 0x34), g_CurrentRdtDataTypePtr);
        const bool wasLive = eub(ENTITY, 0x00) != 0;
        if (wasLive && (g_message_flags & 4) != 0) {
            // 0x205370c keeps the place before the step; the room walls are
            // tried after it (0x1ffbe38), only while the young has a status.
            ew(ENTITY, 0x6c) = (short)WS_X;
            ew(ENTITY, 0x6e) = (short)WS_Y;
            ew(ENTITY, 0x70) = (short)WS_Z;
            dss_young_logic();
            RotMatrix(reinterpret_cast<SVECTOR*>((char*)ENTITY + 0x72),
                      reinterpret_cast<MATRIX*>((char*)ENTITY + 0x20));
            if (eub(ENTITY, 0x00) != 0) {
                check_room_collision((VECTOR*)((char*)ENTITY + 0x34),
                                     *(short*)(*(int*)((char*)ENTITY + 4) + 10));
            }
        }
        if (eub(ENTITY, 0x00) == 0) {
            if (eub(ENTITY, 0x03) != 0) {
                entity_add_fade_sprite((VECTOR*)((char*)ENTITY + 0x34),
                    (short*)((char*)ENTITY + 0xe4), 0, ew(ENTITY, 0x74));
            }
            continue;
        }
        ApplyLVAndMul0Matrix(&g_RoomCameraData, (char*)ENTITY + 0x20, &g_matrixScratch);
        g_entityJointPosX = *(int*)((char*)ENTITY + 0x14);
        SetRotAndTransMatrix(&g_matrixScratch);
        if (eub(ENTITY, 0x03) != 0) {
            FUN_00483250(0, 0, 0, *(int*)((char*)ENTITY + 0x18), 0, 4,
                (void*)((char*)&g_spriteAnimSlots[2] + (unsigned int)g_spriteAnimActive * 0x14));
        }
    }
    ENTITY = saved;
}
// The Black Tiger's young (DS kind 0x18) run the same update, 0x2053880:
// RebirthTiger.inc (BlackTiger.cpp) hands its clones here.
void RebirthSpider_Young(int count) { dss_update_webs(count); }

// ----------------------------------------------------------------------------
// The behaviours (the runner's table, 0x2025474).
// ----------------------------------------------------------------------------

// 0x2024c14 - the idle of spawn kind 0 (PC 0x00478c00). Move 0, looping.
// The counts and the pick table (0x212c9a0) are the PC's.
static void dss_idle_fast(void)
{
    if (eub(ENTITY, 0x87) == 0) {
        eub(ENTITY, 0x87) = 1;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        dss_anim(0);
        WS_DWELL = (short)((rand() & 0x3f) + 0x50 - (WS_PATHW & 1) * 0x50);
        WS_BLEND = 3;
    } else if (eub(ENTITY, 0x87) != 1) {
        return;
    }
    dss_step(1, 0x400);
    const short d = WS_DWELL;
    WS_DWELL = (short)(d - 1);
    if (d == 0) {
        eub(ENTITY, 0x85) = 0;
        eub(ENTITY, 0x86) = ws_behavior_pick[(rand() & 7) + (WS_PATHW & 1) * 8];
        eub(ENTITY, 0x87) = 0;
    }
}

// 0x2024b9c - the idle of the other kinds (PC 0x00478d10).
static void dss_idle_slow(void)
{
    if (eub(ENTITY, 0x87) == 0) {
        eub(ENTITY, 0x87) = 1;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        dss_anim(0);
        WS_BLEND = 3;
    } else if (eub(ENTITY, 0x87) != 1) {
        return;
    }
    dss_step(1, 0x400);
}

// 0x2024a68 - behaviours 1 / 4 / 11, the walk (PC ws_behaviour_walk_turn).
// DS: the speed is a fixed 0x28 (no leg reach, and the runner adds nothing
// to it); the legs' sound whenever the frame counter has bit 3 or 5 set.
static void dss_walk(void)
{
    if (eub(ENTITY, 0x87) == 0) {
        eub(ENTITY, 0x87) = 1;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        WS_BLEND = 3;
        WS_DWELL = (short)((unsigned short)eub(ENTITY, 0x86) * (rand() & 0x1f));
        if ((eub(ENTITY, 0x86) >> 1) == 0) WS_DWELL = (short)(WS_DWELL + 0x50);
        WS_SPEED = 0x28;
    } else if (eub(ENTITY, 0x87) != 1) {
        return;
    }
    if ((WS_ANIM_FRAME & 0x28) != 0) dss_snd(0xa1);
    dss_step(1, 0x400);
    const short d = WS_DWELL;
    WS_DWELL = (short)(d - 1);
    if (d == 0) {
        eub(ENTITY, 0x85) = 0;
        eub(ENTITY, 0x86) = 0;
        eub(ENTITY, 0x87) = 0;
    }
}

// 0x20246ec - behaviour 2, the turn on the spot (PC ws_behaviour_strafe).
// DS: move 3 by 0x20559cc; the legs' sound while the count runs (frame
// counter bits 2 or 4).
static void dss_strafe(void)
{
    if (eub(ENTITY, 0x87) == 0) {
        eub(ENTITY, 0x87) = 1;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        dss_anim(3);
        WS_DWELL = (short)(rand() & 0x3f);
        WS_BLEND = 3;
        WS_TURN = 0x18;
        if ((WS_DWELL & 1) != 0) WS_TURN = (short)0xFFE8;
    } else if (eub(ENTITY, 0x87) != 1) {
        return;
    }
    WS_ANGLE = (short)(WS_ANGLE + WS_TURN);
    dss_step(1, 0x400);
    if ((WS_PATHW & 1) == 0 ||
        (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, WS_TURN) != 0) {
        const short d = WS_DWELL;
        WS_DWELL = (short)(d - 1);
        if (d == 0) {
            eub(ENTITY, 0x85) = 0;
            eub(ENTITY, 0x86) = (unsigned char)((WS_PATHW & 1) << 2);
            eub(ENTITY, 0x87) = 0;
        }
        if ((WS_ANIM_FRAME & 0x14) != 0) dss_snd(0xa1);
    } else {
        eub(ENTITY, 0x86) = 4;
        eub(ENTITY, 0x87) = 0;
    }
}

// 0x20248ac - behaviours 3 / 5, turning to the player (PC
// ws_behaviour_approach). DS: looping move, the legs' sound at frame
// counts 4 and 12.
static void dss_approach(void)
{
    const unsigned char sub = eub(ENTITY, 0x87);
    if (sub == 0) {
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        WS_BLEND = 3;
        WS_HITSTATE = 0;
        eub(ENTITY, 0x87) = 1;
        WS_DWELL = (short)((rand() & 0x1f) + 0x50);
    } else if (sub != 1) {
        if (sub != 2) return;
        eub(ENTITY, 0x85) = 0;
        eub(ENTITY, 0x86) = (unsigned char)(((unsigned char)WS_PATHW & 1) * 0x0B);
        eub(ENTITY, 0x87) = 0;
        WS_WAY_X = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
        WS_WAY_Z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
        return;
    }
    const int turn = turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, WS_TURN);
    g_animFrameIdSave = (unsigned int)turn;
    const short d = WS_DWELL;
    WS_DWELL = (short)(d - 1);
    if (d == 0 || turn == 0) eub(ENTITY, 0x87) = 2;
    dss_step(1, 0x400);
    if (WS_ANIM_FRAME == 4 || WS_ANIM_FRAME == 0x0c) dss_snd(0xa1);
    WS_ANGLE = (short)(WS_ANGLE + (short)turn);
}

// 0x2024248 - behaviour 6, the lunge and bite (PC ws_behaviour_lunge).
// DS: the run-up's speed is 0x32, set once; the rush starts from the speed
// left and gains 0x14 an update (the PC: a flat 300); the bite needs the
// touch AND 0x20ad804; it takes 10 whatever the game (0x20ad71c), plays
// sound 0xa3 (and the player's voice 0 - not ported).
static void dss_lunge(void)
{
    switch (eub(ENTITY, 0x87)) {
    case 0:
        eub(ENTITY, 0x87) = 1;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        WS_BLEND = 3;
        dss_anim(8);
        WS_SPEED = 0x32;
        break;
    case 1:
        break;
    case 2:
        eub(ENTITY, 0x87) = 3;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        WS_BLEND = 3;
        dss_anim(0x0b);
        WS_DWELL = (short)((rand() & 0x1f) + 0x14);
        // falls into 3
    case 3: {
        dss_step(1, 0x400);
        if (WS_ANIM_FRAME == 4 || WS_ANIM_FRAME == 0x0c) dss_snd(0xa1);
        const int turn = turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x40);
        g_animFrameIdSave = (unsigned int)turn;
        WS_ANGLE = (short)(WS_ANGLE + (short)turn);
        if (turn == 0) eub(ENTITY, 0x87) = 4;
        const short d = WS_DWELL;
        WS_DWELL = (short)(d - 1);
        if (d == 0) eub(ENTITY, 0x87) = 6;
        return;
    }
    case 4:
        eub(ENTITY, 0x87) = 5;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        WS_BLEND = 3;
        WS_ANIM_ID = 0x0b;              // written straight: the move goes on
        WS_DWELL = (short)((rand() & 0x1f) + 10);
        // falls into 5
    case 5: {
        dss_step(1, 0x400);
        WS_ANGLE = (short)(WS_ANGLE + (short)turn_toward_target(
            (VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x10));
        WS_SPEED = (short)(WS_SPEED + 0x14);
        RebirthEnemy_AddSpeed(0);
        if (WS_ANIM_FRAME == 4 || WS_ANIM_FRAME == 0x0c) dss_snd(0xa1);
        const short d = WS_DWELL;
        WS_DWELL = (short)(d - 1);
        if (d == 0 || turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x200) != 0) {
            eub(ENTITY, 0x87) = 6;
        }
        ws_dist();
        if (WS_TOUCH == 0) return;
        if (!dss_player_free()) return;
        const unsigned int facing = is_facing_toward_entity(&g_playerEntity) & 0xFF;
        g_animFrameIdSave = facing;
        eub(ENTITY, 0x87) = 6;
        dss_snd(0xa3);
        g_playerEntity.health = (short)(g_playerEntity.health - 10);        // 0x20ad71c(id, 10)
        if (g_playerEntity.health < 0) g_playerEntity.health = 1;           // 0x20ad70c(1)
        g_playerEntity.isBeingAttackedFlag = (unsigned char)(facing + 1);
        g_playerEntity.action_behavior = (unsigned char)(facing + 0x66);
        // 0x20ad960 (the quick knife put away): Rebirth_PlayerPrepare does it.
        return;
    }
    case 6:
        eub(ENTITY, 0x87) = 7;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        WS_BLEND = 3;
        dss_anim(9);
        WS_DWELL = 7;
        // falls into 7
    case 7:
        eub(ENTITY, 0x87) = (unsigned char)(eub(ENTITY, 0x87) + (unsigned char)dss_step(0, 0x400));
        WS_SPEED = 100;
        RebirthEnemy_AddSpeed(0);
        return;
    case 8:
        eub(ENTITY, 0x85) = 0;
        eub(ENTITY, 0x86) = 0;
        eub(ENTITY, 0x87) = 0;
        WS_DELAY = 0x0f;
        return;
    default:
        return;
    }
    // 0 and 1: the run-up
    eub(ENTITY, 0x87) = (unsigned char)(eub(ENTITY, 0x87) + (unsigned char)dss_step(0, 0x400));
    RebirthEnemy_AddSpeed(0);
}

// 0x2024118 - behaviour 7, the spit (PC ws_behaviour_spit). DS: the glob's
// billboard hangs on the body node's matrix (node 1), sound 0xa6.
static void dss_spit(void)
{
    const unsigned char sub = eub(ENTITY, 0x87);
    if (sub == 0) {
        eub(ENTITY, 0x87) = 1;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        dss_anim(0x0c);
        dss_spawn_offset();
        g_playerPosScratch.x = 1000;
        g_playerPosScratch.y = -600;
        g_playerPosScratch.z = 0;
        extern unsigned char g_rebirthSpitter;
        g_rebirthSpitter = 3;               // its hit is the spider's (EffectSystem.cpp)
        Effect_CreateBillboard(0x1E, 0, 0, dss_node_matrix(1), &g_playerPosScratch, 0);
        dss_snd(0xa6);
    } else if (sub != 1) {
        if (sub != 2) return;
        eub(ENTITY, 0x84) = 1;
        eub(ENTITY, 0x85) = 0;
        eub(ENTITY, 0x86) = 0x0b;
        eub(ENTITY, 0x87) = 0;
        WS_DELAY = 0x0f;
        return;
    }
    eub(ENTITY, 0x87) = (unsigned char)(eub(ENTITY, 0x87) + (unsigned char)dss_step(0, 0x400));
}

// 0x2023f60 - behaviour 8, the drop from the ceiling (PC
// ws_behaviour_webdrop). DS: the fall is a speed (+0x4a) that grows 0x28 an
// update (the PC: the count squared, times 8); move 0 loops through it;
// the landing is move 7 with sound 0xa2.
static void dss_webdrop(void)
{
    switch (eub(ENTITY, 0x87)) {
    case 0:
        eub(ENTITY, 0x87) = 1;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        WS_BLEND = 3;
        dss_anim(0);
        WS_DWELL = 0;
        ew(ENTITY, 0x7a) = 0;
        break;
    case 1:
        break;
    case 2:
        eub(ENTITY, 0x87) = 3;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        WS_BLEND = 3;
        dss_anim(7);
        dss_snd(0xa2);
        ENTITY->behavior_flags = (unsigned char)(ENTITY->behavior_flags & 0xFD);
        // falls into 3
    case 3:
        eub(ENTITY, 0x87) = (unsigned char)(eub(ENTITY, 0x87) + (unsigned char)dss_step(0, 0x400));
        return;
    case 4:
        eub(ENTITY, 0x85) = 0;
        eub(ENTITY, 0x86) = 0;
        eub(ENTITY, 0x87) = 0;
        ew(ENTITY, 0x7a) = 0;
        return;
    default:
        return;
    }
    ew(ENTITY, 0x7a) = (short)(ew(ENTITY, 0x7a) - 0x28);
    WS_Y = WS_Y - (int)ew(ENTITY, 0x7a);
    ew(ENTITY, 0x72) = (short)(ew(ENTITY, 0x72) - 0x100);
    if ((ew(ENTITY, 0x72) & 0x8000) != 0) ew(ENTITY, 0x72) = 0;
    if (WS_Y >= 0) {
        WS_Y = 0;
        ew(ENTITY, 0x72) = 0;
        eub(ENTITY, 0x87) = 2;
    }
    dss_step(1, 0x400);
}

// 0x2023d00 - behaviour 10, the jump aside (PC ws_behaviour_circle). DS:
// move 2 (the PC: animation 6); the rest the PC's.
static void dss_circle(void)
{
    const unsigned char sub = eub(ENTITY, 0x87);
    if (sub == 0) {
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        WS_BLEND = 3;
        eub(ENTITY, 0x87) = 1;
        dss_anim(2);
        WS_TURN = (short)(0x32c - (rand() & 1) * 0x658);
        WS_TURN = (short)(WS_TURN + (unsigned short)((WS_PATHW & 1) == 0) * (rand() & 0xFFF));
        WS_SPEED = (short)((rand() & 0x3f) + 200);
        RebirthEnemy_AddSpeed(WS_TURN);
    } else if (sub != 1) {
        if (sub != 2) return;
        WS_HITSTATE = 0;
        eub(ENTITY, 0x85) = 0;
        eub(ENTITY, 0x86) = (unsigned char)(((unsigned char)WS_PATHW & 1) << 2);
        eub(ENTITY, 0x87) = 0;
        WS_COUNT = 0;
        return;
    }
    eub(ENTITY, 0x87) = (unsigned char)(eub(ENTITY, 0x87) + (unsigned char)dss_step(0, 0x400));
    WS_ANGLE = (short)(WS_ANGLE + (short)turn_toward_target(
        (VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x40));
    WS_X = WS_X + (int)ew(ENTITY, 0x78);
    WS_Y = WS_Y + (int)ew(ENTITY, 0x7a);
    WS_Z = WS_Z + (int)ew(ENTITY, 0x7c);
}

// 0x2025474 - the runner (PC ws_action_runner). DS: the walks add nothing to
// the speed; the add-speed is the DS's (0x1ffd504).
static void dss_action_runner(void)
{
    const unsigned int path = entity_pathfind_update();
    g_animFrameIdSave = path;
    if ((path & 0xFE) == 0) {
        WS_PATHW = (unsigned short)((WS_PATHW & 0xFFFE) | (path & 1));
    }
    switch (eub(ENTITY, 0x86)) {
    case 0:
        if (ENTITY->behavior_flags == 0) dss_idle_fast(); else dss_idle_slow();     // table 0x211c3b8
        return;
    case 1:
        dss_anim(3);
        WS_ANGLE = (short)(WS_ANGLE + (short)((WS_PATHW & 1) * (short)turn_toward_target(
            (VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x10)));
        dss_walk();
        RebirthEnemy_AddSpeed(0);
        return;
    case 2:  dss_strafe();  return;
    case 3:
        dss_anim(2);
        WS_TURN = 0x80;
        dss_approach();
        return;
    case 4:
        dss_anim(2);
        WS_ANGLE = (short)(WS_ANGLE + (short)turn_toward_target(
            (VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x30));
        dss_walk();
        RebirthEnemy_AddSpeed(0);
        return;
    case 5:
        dss_anim(3);
        WS_TURN = 0x20;
        dss_approach();
        return;
    case 6:  dss_lunge();   return;
    case 7:  dss_spit();    return;
    case 8:  dss_webdrop(); return;
    case 9:  return;                    // 0x2023f5c, a bare return
    case 10: dss_circle();  return;
    case 11:
        dss_anim(3);
        WS_ANGLE = (short)(WS_ANGLE + (short)turn_toward_target(
            (VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x10));
        dss_walk();
        RebirthEnemy_AddSpeed(0);
        return;
    }
}

// ----------------------------------------------------------------------------
// State 2 (0x2025734 -> 0x2023a2c): a hit that takes a leg (the PC's
// wsp_state2 / ws_web_build). DS: move 0xd when the hit class (hit >> 3) is
// 6 or 9, else move 1; the leg picked (table 0x211c3b0, the registry at
// 0x2137328 - the PC's ws_web_joints / ws_web_joints_used) is hidden through
// the parts word (bits 0x211c3c8) with a blood spray at the node of the
// table's number and the next, and two type-0 billboards at the node the
// REGISTRY holds at the pick's index (not the leg's - the DS's own slip,
// kept) and the one after it. Sounds 0xa3, then 0xa4.
// ----------------------------------------------------------------------------
static void dss_leg_hit(void)
{
    static const unsigned short bits[8] = { 0x04, 0x08, 0x08, 0x10, 0x20, 0x20, 0x40, 0x80 };     // 0x211c3c8
    const unsigned char sub = eub(ENTITY, 0x87);
    if (sub == 0) {
        eub(ENTITY, 0x87) = 1;
        WS_SPEED = 0;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        WS_BLEND = 3;
        dss_snd(0xa3);
        if ((WS_HITSTATE & 1) == 0) {
            const unsigned int pick = (unsigned int)rand() & 7;
            g_animFrameIdSave = pick;
            bool used = false;
            for (int i = 7; i >= 0; i--) {
                if (ws_web_joints_used[i] == ws_web_joints[pick]) used = true;
            }
            g_entity_bkp = used ? 1 : 0;
            if (!used) {
                // The DS writes the registry at +0x18a with no bound; ours
                // keeps it in its 8 bytes, as ws_web_build does.
                ws_web_joints_used[WS_WEBIDX & 7] = ws_web_joints[pick];
                DSS_PARTS |= bits[pick];
                dss_spray(ws_web_joints[pick]);
                dss_spray(ws_web_joints[pick] + 1);
                const unsigned char at = ws_web_joints_used[pick];
                dss_spawn_offset();
                dss_bill0(at + 1, 0);
                dss_bill0(at, 0);
                dss_snd(0xa4);
                WS_WEBIDX = (short)(WS_WEBIDX + 1);
            }
        }
    } else if (sub != 1) {
        if (sub != 2) return;
        eub(ENTITY, 0x84) = 1;
        eub(ENTITY, 0x85) = 0;
        eub(ENTITY, 0x86) = (unsigned char)((ENTITY->behavior_flags & 1) + 3);
        eub(ENTITY, 0x87) = 0;
        WS_WAY_X = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
        WS_WAY_Z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
        WS_HITSTATE = 0;
        if ((WS_PATHW & 1) == 0) return;
        eub(ENTITY, 0x85) = 1;
        eub(ENTITY, 0x86) = 10;
        return;
    }
    eub(ENTITY, 0x87) = (unsigned char)(eub(ENTITY, 0x87) + (unsigned char)dss_step(0, 0x400));
}

static void dss_state2(void)
{
    if (eub(ENTITY, 0x86) == 0) {
        eub(ENTITY, 0x86) = 1;
        const int cls = WS_HITSTATE >> 3;
        dss_anim((cls == 6 || cls == 9) ? 0x0d : 1);
    } else if (eub(ENTITY, 0x86) != 1) {
        return;
    }
    dss_leg_hit();
}

// ----------------------------------------------------------------------------
// State 3, the deaths (0x202565c). The hit class picks one of three:
// classes 1 / 2 -> dss_death_slow (0x20230d0), 6 / 8 / 9 -> dss_death_fall
// (0x2022b34), the rest -> move 1 and dss_death_burst (0x20237e0).
// ----------------------------------------------------------------------------

// The twitching corpse: move 5 held between its frames 60 and 118
// (**(model + 0x10) below 0x3c001 -> 0x3c000; at 0x76000 -> 0x3c000).
static void dss_twitch_range(void)
{
    const int pos = RebirthEnemy_Position();
    if (pos <= 0x3c || pos == 0x76) RebirthEnemy_SetPosition(0x3c);
}

// A second hit while the death plays (action_state 1 or 3), both slow
// deaths: hit bit 1 bursts the body (billboards at nodes 1 and 0x13, parts
// bit 2, a spray on node 0xd's matrix and one on the same place turned by
// the fixed angles at 0x212c960 / 0x212c970 - both (230, 0, 3446) - sound
// 0xa4) and goes to the burst death's young (behaviour 3, action_state 2).
// True: done for this update.
static bool dss_death_second_hit(int nextOnBit0)
{
    const unsigned char sub = eub(ENTITY, 0x87);
    if (sub != 1 && sub != 3) return false;
    if ((WS_HITSTATE & 2) != 0) {
        dss_spawn_offset();
        dss_bill0(1, 0);
        dss_bill0(0x13, 0);
        DSS_PARTS |= 2;
        dss_spawn_offset();
        MATRIX m = *(MATRIX*)dss_node_matrix(0x0d);
        Effect_CreateBillboard(3, 0, 0, &m, &g_playerPosScratch, 0);
        SVECTOR turn;
        turn.x = 230;
        turn.y = 0;
        turn.z = 3446;
        RotMatrix(&turn, &m);                       // 0x1ff87b4
        dss_spray_at(&m);
        dss_snd(0xa4);
        eub(ENTITY, 0x86) = 3;
        eub(ENTITY, 0x87) = 2;
        return true;
    }
    if ((WS_HITSTATE & 1) != 0) {
        eub(ENTITY, 0x87) = (unsigned char)nextOnBit0;
        dss_snd(0xa4);
        if (DSS_STAIN == 0) {
            BillboardAdjSize(&ENTITY->pushVelocity, -100, -100);
            dss_stain();
        }
    }
    return false;
}

// Steps 0 and 1 of both slow deaths: move 4, the fall, with its root motion
// (0x209109c, x and z). (The DS also slides the shadow 40 a frame,
// 0x20915d4 - not ported.) True when the fall has ended.
static void dss_death_fall_start(void)
{
    WS_SPEED = 0;
    eub(ENTITY, 0x87) = 1;
    WS_ANIM_FRAME = 0;
    WS_TIMING = 0;
    WS_BLEND = 3;
    WS_HITSTATE = 0;
    dss_anim(4);
    Flg_on((int)g_EnemiesFlags, WS_DEATH_EV);       // 0x20b3864
}
static void dss_death_fall_step(void)
{
    eub(ENTITY, 0x00) &= 0x1f;
    if (RebirthEnemy_StepRoot(0, 0x400, 5) != 0) {
        eub(ENTITY, 0x87) = 2;
        eub(ENTITY, 0x00) |= 0x20;
    }
}
// The corpse's colour bytes, as the PC's ws_web_shoot_b writes them.
static void dss_death_colour(void)
{
    eub(ENTITY, 0xf0) = 0x9f; eub(ENTITY, 0xf1) = 0x80;
    eub(ENTITY, 0x118) = 0x9f; eub(ENTITY, 0x119) = 0x80;
    eub(ENTITY, 0xf2) = 0xdf;
    eub(ENTITY, 0x11a) = 0xdf;
}

// 0x2022b34 - hit classes 6 / 8 / 9 (and the nest's last step). Move 4,
// then move 5 to its end (118 frames, blend 7 / 0x200), then 0x78 updates
// twitching, then the young: (hit >> 2) + 4.
static void dss_death_fall(void)
{
    if (dss_death_second_hit(3)) return;
    switch (eub(ENTITY, 0x87)) {
    case 0:
        dss_death_fall_start();
        // falls into 1
    case 1:
        dss_death_fall_step();
        break;
    case 2:
        eub(ENTITY, 0x00) |= 2;
        eub(ENTITY, 0x00) |= 8;
        dss_anim(5);
        eub(ENTITY, 0x87) = 3;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        WS_HITSTATE = 0;
        WS_BLEND = 7;
        dss_death_colour();
        // falls into 3
    case 3:
        eub(ENTITY, 0x00) &= 0x1f;
        eub(ENTITY, 0x00) |= 0x20;
        if (dss_step(0, 0x200) != 0) {
            eub(ENTITY, 0x87) = (unsigned char)(eub(ENTITY, 0x87) + 1);
            WS_DWELL = 0x78;
            WS_SPEED = 0;
            eub(ENTITY, 0x00) |= 2;
            eub(ENTITY, 0x00) |= 8;
            ENTITY->Sca_info = (unsigned int)(uintptr_t)ws_sca_info_small;
        }
        if (WS_ANIM_FRAME == 0x3c) {
            dss_stain();
            BillboardAdjSize(&ENTITY->pushVelocity, -100, -100);
        }
        if (WS_ANIM_FRAME > 0x3c) BillboardAdjSize(&ENTITY->pushVelocity, 3, 3);
        break;
    case 4:
        BillboardAdjSize(&ENTITY->pushVelocity, 5, 5);
        dss_twitch_range();
        dss_step(0, 0x400);
        WS_DWELL = (short)(WS_DWELL - 1);
        if (WS_DWELL == 0) {
            eub(ENTITY, 0x87) = (unsigned char)(eub(ENTITY, 0x87) + 1);
            dss_spawn_young((unsigned int)(WS_HITSTATE >> 2) + 4);
        }
        break;
    case 5:
        Flg_on((int)g_EnemiesFlags, WS_DEATH_EV);
        break;
    case 6:
        // 0x2053c54: the nest (spawn kind 5) gives up its place in the
        // enemy list - its young are list entries of their own. Ours are
        // this entry's clones, so it stays: no body (every part hidden by
        // dss_update), no collision (the dead spider's status bits).
        eub(ENTITY, 0x00) = (unsigned char)((eub(ENTITY, 0x00) & 1) | 2 | 8);
        break;
    }
}

// 0x20230d0 - hit classes 1 / 2. Move 4, move 10 to its end, move 5 to its
// end, then the corpse twitches for good - no young. A hit with bit 0 while
// it plays (action_state 1 or 3) takes the short way: 6 (move 5 at blend 7
// / 0x200 to its end), 7 (100 updates twitching), 8 the young.
static void dss_death_slow(void)
{
    if (dss_death_second_hit(6)) return;
    switch (eub(ENTITY, 0x87)) {
    case 0:
        dss_death_fall_start();
        // falls into 1
    case 1:
        dss_death_fall_step();
        break;
    case 2:
        eub(ENTITY, 0x00) |= 2;
        eub(ENTITY, 0x00) |= 8;
        dss_anim(10);
        eub(ENTITY, 0x87) = 3;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        WS_HITSTATE = 0;
        dss_death_colour();
        // falls into 3
    case 3:
        eub(ENTITY, 0x00) &= 0x1f;
        eub(ENTITY, 0x00) |= 0x20;
        if (dss_step(0, 0x400) != 0) {
            eub(ENTITY, 0x87) = (unsigned char)(eub(ENTITY, 0x87) + 1);
            dss_anim(5);
            WS_ANIM_FRAME = 0;
            WS_TIMING = 0;
        }
        break;
    case 4:
        if (dss_step(0, 0x400) != 0) eub(ENTITY, 0x87) = (unsigned char)(eub(ENTITY, 0x87) + 1);
        if (WS_ANIM_FRAME == 0x3c) {
            dss_stain();
            BillboardAdjSize(&ENTITY->pushVelocity, -200, -200);
        }
        if (WS_ANIM_FRAME > 0x3c) BillboardAdjSize(&ENTITY->pushVelocity, 6, 6);
        break;
    case 5:
        eub(ENTITY, 0x00) &= 0x1f;
        eub(ENTITY, 0x00) |= 0x20;
        dss_twitch_range();
        dss_step(0, 0x400);
        break;
    case 6:
        if (WS_ANIM_ID == 10) {
            dss_anim(5);
            WS_ANIM_FRAME = 0;
            WS_TIMING = 0;
            WS_BLEND = 7;
            BillboardAdjSize(&ENTITY->pushVelocity, -200, -200);
            dss_step(0, 0x200);
        } else {
            if (dss_step(0, 0x200) != 0) {
                WS_ANIM_FRAME = 0;
                WS_TIMING = 0;
                WS_BLEND = 3;
                eub(ENTITY, 0x87) = 7;
                WS_DWELL = 100;
                WS_SPEED = 0;
                eub(ENTITY, 0x00) |= 2;
                eub(ENTITY, 0x00) |= 8;
                ENTITY->Sca_info = (unsigned int)(uintptr_t)ws_sca_info_small;
                BillboardAdjSize(&ENTITY->pushVelocity, 3, 3);
            }
            if (WS_ANIM_FRAME > 0x3c) BillboardAdjSize(&ENTITY->pushVelocity, 6, 6);
        }
        break;
    case 7:
        BillboardAdjSize(&ENTITY->pushVelocity, 5, 5);
        dss_twitch_range();
        dss_step(0, 0x400);
        WS_DWELL = (short)(WS_DWELL - 1);
        if (WS_DWELL == 0) {
            eub(ENTITY, 0x87) = 8;
            dss_spawn_young((unsigned int)(WS_HITSTATE >> 2) + 4);
        }
        break;
    case 8:
        Flg_on((int)g_EnemiesFlags, WS_DEATH_EV);
        break;
    }
}

// 0x20237e0 - the burst (the PC's ws_web_shoot_a). DS: the body's parts go
// through the parts word (1, 2, 0x100, 0x200 and 0x8000 - the last the
// corpse's curled legs, 0x2022258, not ported) with sprays at nodes 1 and
// 0xd and billboards there, sound 0xa4; the stain grows 5 a frame for 0x5a
// updates; then the young: (hit >> 2) + 8.
static void dss_death_burst(void)
{
    switch (eub(ENTITY, 0x87)) {
    case 0:
        WS_SPEED = 0;
        eub(ENTITY, 0x87) = 1;
        WS_ANIM_FRAME = 0;
        WS_TIMING = 0;
        WS_DWELL = 0x1e;
        WS_BLEND = 3;
        DSS_PARTS |= 0x0001 | 0x0002 | 0x0100 | 0x0200 | 0x8000;
        dss_spray(1);
        dss_spray(0x0d);
        dss_spawn_offset();
        dss_bill0(1, 0);
        dss_bill0(0x0d, 0);
        Flg_on((int)g_EnemiesFlags, WS_DEATH_EV);
        dss_snd(0xa4);
        // falls into 1
    case 1:
        eub(ENTITY, 0x87) = (unsigned char)(eub(ENTITY, 0x87) + (unsigned char)dss_step(0, 0x400));
        break;
    case 2:
        if (DSS_STAIN == 0) {
            dss_stain();
            BillboardAdjSize(&ENTITY->pushVelocity, -100, -100);
        }
        eub(ENTITY, 0x87) = 3;
        eub(ENTITY, 0x00) |= 2;
        eub(ENTITY, 0x00) |= 8;
        WS_SPEED = 0;
        WS_DWELL = 0x5a;
        ENTITY->Sca_info = (unsigned int)(uintptr_t)ws_sca_info_small;
        // falls into 3
    case 3:
        BillboardAdjSize(&ENTITY->pushVelocity, 5, 5);
        WS_DWELL = (short)(WS_DWELL - 1);
        if (WS_DWELL == 0) {
            eub(ENTITY, 0x87) = 6;
            dss_spawn_young((unsigned int)(WS_HITSTATE >> 2) + 8);
        }
        break;
    case 6:
        Flg_on((int)g_EnemiesFlags, WS_DEATH_EV);
        break;
    default:
        break;
    }
}

static void dss_state3(void)
{
    if (eub(ENTITY, 0x85) == 0) {
        eub(ENTITY, 0x86) = (unsigned char)(WS_HITSTATE >> 3);
        eub(ENTITY, 0x85) = 1;
        if (WS_SPLAT != 0) {
            eub(ENTITY, 0x87) = 3;
            eub(ENTITY, 0x86) = 2;
        }
        WS_SPLAT = 1;
    }
    switch (eub(ENTITY, 0x86)) {
    case 1:
    case 2:
        dss_death_slow();
        return;
    case 6:
    case 8:
    case 9:
        dss_death_fall();
        return;
    default:
        dss_anim(1);
        dss_death_burst();
        return;
    }
}

// ----------------------------------------------------------------------------
// The pickers (0x2025404 and table 0x211c3d8) are the PC's wsp_handlerA / B /
// C to the letter (0x202517c / 0x2024eec / 0x2024db4) - called as they are.
//
// State 1 (0x20257ac): the PC's wsp_state1 with the DS runner. The mode
// block at its end (0x213ad48 + 4, Master of Knifing) is not here.
// ----------------------------------------------------------------------------
static void dss_state1(void)
{
    if ((ENTITY->behavior_flags & 0x80) != 0) return;

    if (eub(ENTITY, 0x85) == 0) {
        ws_dist();
        const unsigned char kind = ENTITY->behavior_flags;
        if (kind == 0) wsp_handlerA();
        else if (kind == 1) wsp_handlerB();
        else if (kind < 4) wsp_handlerC();
        dss_action_runner();
    } else if (eub(ENTITY, 0x85) == 1) {
        dss_action_runner();
    }

    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1F);
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 0x40);
    entity_check_visual_range(4000);

    if ((ENTITY->behavior_flags & 2) != 0) {
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1F);
        ws_dist();
        if (g_playerDisplacement < 3000 && eub(ENTITY, 0x86) != 8) {
            eub(ENTITY, 0x85) = 1;
            eub(ENTITY, 0x86) = 8;
            eub(ENTITY, 0x87) = 0;
        }
        if (PLAYER_DOWN) {
            eub(ENTITY, 0x85) = 1;
            eub(ENTITY, 0x86) = 8;
            eub(ENTITY, 0x87) = 0;
        }
    }

    if (WS_DELAY != 0) WS_DELAY = (short)(WS_DELAY - 1);
    if (WS_TRAIL == 0) WS_COUNT = 0;
    else WS_COUNT = (short)(WS_COUNT + 1);
}

// ----------------------------------------------------------------------------
// The set-up (0x2025b40; PC wsp_state0). DS only:
//  - spawn kind 5 is a NEST: no spider - state 3, behaviour 9, action_state
//    6 - and ten young at its place (the DS rooms' own spider entries are
//    nearly all this kind);
//  - spawn kind 4 is the spider lying dead (kind 0, the death state, health
//    -1, hit 0x11) - what the Director's Cut's kind 4 is;
//  - kinds 0 / 1 have their tilt cleared; the ceiling kinds hang at -6120
//    (the PC: -6136; -7200 in the guardhouse, as the PC);
//  - move 0, one step of it.
// (0x2022b04 also sets one young's list entry aside for the spider here;
// ours are made when they come out.)
// ----------------------------------------------------------------------------
static void dss_init(void)
{
    *dss_x() = DssExtra();
    if (ENTITY->behavior_flags == 5) {
        eub(ENTITY, 0x84) = 3;
        eub(ENTITY, 0x85) = 1;
        eub(ENTITY, 0x86) = 9;
        eub(ENTITY, 0x87) = 6;
        g_svecScratch.x = 0;
        g_svecScratch.y = 0;
        g_svecScratch.z = 0;
        g_animFrameIdSave = 0x808080;
        FUN_004565f0(&g_svecScratch, (SVECTOR*)&ENTITY->pushVelocity, 0x4B0, 0x4B0);
        dss_spawn_young(10);
        return;
    }

    eub(ENTITY, 0x84) = 1;
    eub(ENTITY, 0x85) = 0;
    eub(ENTITY, 0x86) = 0;
    eub(ENTITY, 0x87) = 0;
    eu(ENTITY, 0x1c) = 0;
    eub(ENTITY, 0xc1) = 0;
    euw(ENTITY, 0xc4) = 0;
    eub(ENTITY, 0xbc) = 0;
    WS_HITSTATE = 0;
    WS_ANIM_ID = 0xff;

    rand();                             // the DS steps its generator twice and reads the second
    ENTITY->health = (short)(unsigned short)ws_health_table[rand() & 0xf];      // 0x212c990, the PC's

    ResetJointTransforms();
    dss_anim(0);

    if (ENTITY->behavior_flags == 4) {
        ENTITY->behavior_flags = 0;
        euw(ENTITY, 0x72) = 0;
        euw(ENTITY, 0x76) = 0;
        WS_Y = 0;
        eub(ENTITY, 0x84) = 3;
        ENTITY->health = -1;
        WS_HITSTATE = 0x11;
    } else {
        if (ENTITY->behavior_flags < 2) {
            euw(ENTITY, 0x72) = 0;
            euw(ENTITY, 0x76) = 0;
            WS_Y = 0;
        }
        if (1 < ENTITY->behavior_flags) {
            euw(ENTITY, 0x72) = 0x800;
            euw(ENTITY, 0x76) = 0;
            WS_Y = -6120;
            if (g_stageId == STAGE_GUARDHOUSE) WS_Y = -7200;
            if (3 < ENTITY->behavior_flags) ENTITY->behavior_flags = 2;
        }
    }

    dss_step(0, 0x400);

    g_svecScratch.z = 0;
    g_svecScratch.y = 0;
    g_svecScratch.x = 0;
    g_animFrameIdSave = 0x808080;
    FUN_004565f0(&g_svecScratch, (SVECTOR*)&ENTITY->pushVelocity, 0x4B0, 0x4B0);

    ENTITY->Sca_info = (unsigned int)(uintptr_t)ws_sca_info_big;
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1F);
    WS_TILT = (short)((ENTITY->behavior_flags & 4) * 0xaaa);
    WS_DELAY  = 0;
    WS_SPLAT  = 0;
    WS_COUNT  = 0;
    WS_WEBIDX = 0;
}

static void dss_nop(void) { }

// ----------------------------------------------------------------------------
// dss_update - 0x2025a00 (PC web_spinner_update). The state call, then - but
// not for a nest, nor once the status byte is 0 - the collisions as the PC's;
// then the switch zone and, DS only, the parts hidden (0x20226ec) every
// update. The gate is ours (g_message_flags & 4); the DS's 0x205587c also
// lets a spider still in state 0 through.
// Kept from ours: the ground shadow (entity_add_fade_sprite - the DS engine
// draws its own), and the young drawn from here every frame (the PC runs its
// state 3 again for that while the game is held; the DS's young are list
// entries drawn by its engine).
// ----------------------------------------------------------------------------
static void dss_update(void)
{
    static void (*const table[6])(void) = {         // 0x211c3e8
        dss_init, dss_state1, dss_state2, dss_state3, dss_nop, dss_nop
    };
    const bool run = (g_message_flags & 4) != 0;
    if (run) {
        const unsigned char state = eub(ENTITY, 0x84);
        if (state < 6) table[state]();
    }
    if (ENTITY->behavior_flags == 5) {
        for (int p = 0; p < ENTITY->jointCount; p++) ENTITY->jointsStructs[p].flags &= 0xFE;
    } else {
        if (run && ENTITY->status_flags != 0 && eub(ENTITY, 0x84) != 5) {
            SetEntityScaHitData(ENTITY);
            euw(ENTITY, 0x170) = (unsigned short)ResolveEntityScaCollision((Entity*)&g_playerEntity, ENTITY);
            HandleEnemyPlayerCollisions();
            euw(ENTITY, 0x176) = (unsigned short)check_room_collision(
                (VECTOR*)((char*)ENTITY + 0x34), *(short*)(*(int*)((char*)ENTITY + 4) + 10));
        }
        eub(ENTITY, 0x03) = (unsigned char)is_entity_in_switch_zone(
            (VECTOR*)((char*)ENTITY + 0x34), g_CurrentRdtDataTypePtr);
        dss_hide_parts();
        if (eub(ENTITY, 0x03) != 0 && (ENTITY->behavior_flags & 2) == 0) {
            entity_add_fade_sprite((VECTOR*)((char*)ENTITY + 0x34),
                (short*)((char*)ENTITY + 0xe4), 0, ew(ENTITY, 0x74));
        }
    }
    if (DSS_YOUNG != 0) dss_update_webs(DSS_YOUNG);
}
