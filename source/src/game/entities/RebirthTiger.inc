// ============================================================================
// RebirthTiger.inc - REBIRTH MODE: Deadly Silence's Black Tiger (RE1 id 4, DS
// model and moves em0400; DS code 0x2025f28-0x2029338, update 0x2029038) and
// its young (DS kind 0x18, the web spinner's young's update 0x2053880).
// Included at the end of BlackTiger.cpp; black_tiger_update hands the whole
// update to dst_update while DST is true. Port addition, no PC address; every
// address below is the DS ARM9 program's. Research/DS_Rebirth/tiger_diff.md
// lists each DS routine against its PC twin.
//
// The DS tiger is the PC tiger's program rebuilt (the picker 0x2028a3c is the
// PC's to the letter and is called as it is: bt_picker). What differs:
//  - its own 17 moves (REBIRTH/RBTIGER.ANM), named by the animation number
//    (0x20559cc: a new number loads that move from frame 0), stepped a frame
//    an update (0x2075738), looping (mode 1) in every walk and idle;
//  - the walk's leg reach is the DS's 0x2028794 (the world place of node 4 or
//    15, below), its sounds are 0xa0 / 0xa1 by the frame count - and past the
//    16-entry table the count reads the scale vectors behind it: sound 1;
//  - the spit's globs leave at frame 14 from node 1 (the PC: at once, from
//    the body); the bite tests nodes 2 and 3 (below) and plays 0xa2 at frame
//    13 (the PC: sound 3 when it ends); behaviour 4 does nothing (the PC game
//    port walks there, a decision of ours for the PC game only);
//  - a hit leg is HIDDEN (a parts word, +0x196) with blood sprays, where the
//    PC throws the joint (joint_setup_attack_effect); the deaths hide parts
//    the same way, play moves 4/5, 10, 7/2/14/15/13 and give at most 15 young
//    (the PC: up to 51 webs);
//  - the scale (+0xae, ours 0xca) is 0xd48 (the PC: 0x1B33) - the DS model
//    em0400 is em0300 made 2.2 times bigger, drawn at 0.83.
//
// DS node numbers are the model's node list (EM0400, obj1, obj10..obj19,
// obj2, obj20, obj3..obj9; objK is our part K-1 - the same list as em0300's,
// so the spider's table again): s_dstNodePart. The DS's node places
// (0x209fbf0, 0x1ff9efc + 0x209fd64) are the model's own, not scaled by
// +0xae (only the drawing is, 0x1ffa014); ours are scaled with the drawing,
// so dst_node_place takes the scale back out where a place is TESTED (the
// bite, the leg reach). The DS copies a billboard's node matrix at once
// (0x1ff8ec4, effect +0x64), the unscaled one: the spit's globs leave from
// the model's own head, 1.2 times further from the tiger's centre than the
// drawn one - ours keep the matrix pointer and read it again later, so the
// spit gets an unscaled copy that stays put (dst_spit_matrix). Measured: the
// DS's glob hits 0.93 s after the spit starts, ours from the drawn node
// 1.07 s. The blood sprays keep the drawn node (not measured).
//
// Not ported, each marked where it would be:
//  - 0x2025f28: the corpse's legs curled (parts bit 0x8000);
//  - 0x209fbcc(1) (parts bit 1): a bit of the DS model's own flags;
//  - 0x20915d4: the shadow slid during the two falls;
//  - the player's voice 0 at the bite (0x20abd88); Master of Knifing's hooks
//    (0x213ad48 + 4: 0x2095764, 0x20b3864 in states 1 / 3, 0x213af7c + 0x26,
//    0x2094d6c);
//  - the young as enemies of their own (kind 0x18, model em0401 - ours are
//    the PC's clones drawn with the PC model's young mesh, as the spider's).
// ============================================================================

// What the DS tiger keeps that ours has no field for, beside the enemy list.
static struct DstExtra {
    unsigned short parts;       // +0x196: the parts gone
    unsigned char  young;       // ours: the young out (the DS's are list entries)
    unsigned char  stain;       // the shadow already made the corpse's (DS shadow +0x2e == 3)
} s_dstExtra[30];
static inline DstExtra* dst_x(void)
{
    const int i = (int)(ENTITY - g_EnemiesList);
    return &s_dstExtra[(i >= 0 && i < 30) ? i : 0];
}
#define DST_PARTS (dst_x()->parts)
#define DST_YOUNG (dst_x()->young)
#define DST_STAIN (dst_x()->stain)

#define DST_PLAYER ((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t)

// The spider's young (RebirthSpider.inc, WebSpinner.cpp): the DS's 0x2053880
// for each clone, and the clones drawn.
void RebirthSpider_Young(int count);

// DS node -> our part; -1 the model's root.
static const signed char s_dstNodePart[21] = {
    -1, 0, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 1, 19, 2, 3, 4, 5, 6, 7, 8
};
// The joint's world matrix of a DS node (drawn, so scaled by 0xca).
static void* dst_node_matrix(int node)
{
    if (node < 0 || node > 20) node = 0;
    const int part = s_dstNodePart[node];
    if (part < 0 || part >= ENTITY->jointCount) return (void*)&ENTITY->scaMatrixData.localMatrix;
    return (void*)&ENTITY->jointsStructs[part].world;
}
// The DS's place of a node (0x1ff9efc + 0x209fd64 -> 0x27e003c, or the
// translation of 0x209fbf0's 0x27e009c): the joint's world place with our
// draw scale taken out (the DS's is not scaled by +0xae).
static void dst_node_place(int node, int* out)
{
    const MATRIX* w = (const MATRIX*)dst_node_matrix(node);
    const int s = (int)euw(ENTITY, 0xca);
    const int* at = (const int*)((char*)ENTITY + 0x34);
    for (int k = 0; k < 3; k++) {
        const int t = (int)w->t[k];
        out[k] = (s == 0) ? t : at[k] + (int)(((t - at[k]) * 0x1000) / s);
    }
}

// 0x20559cc (-> 0x20a0490): another animation number is another move, from
// its frame 0; the same number again is left playing.
static void dst_anim(int n)
{
    if ((unsigned char)n == BT_ANIM_ID) return;
    BT_ANIM_ID = (unsigned char)n;
    RebirthEnemy_Force(n);
}
static inline int dst_step(unsigned int mode, int blendStep) { return RebirthEnemy_Step(mode, blendStep); }   // 0x2075738

// 0x20b8110(id, 0): a DS sound. The tiger's are 0xa0-0xa6, where the PC plays
// its sounds 1-7 at the same places (the walk's table: 0xa1 at frame 1 = the
// PC's 2 there, 0xa0 at frames 6 / 9 / 14 = the PC's 1 at 7 / 10 / 14; 0xa2
// the bite's end = 3, 0xa3 the bite = 4, 0xa4 = 5, 0xa5 the young squashed
// = 6, 0xa6 the spit = 7), so the number is taken as id - 0x9f. Sound 1 (the
// walk's table read past its end) is the DS's archive sound 1, played when
// REBIRTH/SE001.WAV was read at the set-up, else silent.
static void dst_snd(int id)
{
    if (id >= 0xa0 && id <= 0xa6) Snd_em((unsigned char)(id - 0x9f));
    else RebirthEnemy_Sound(id);
}

// The DS copies the four words at 0x27e0090 into its place scratch
// (0x27e0054): the PC's copy of *(g_deadMoveValue + 0x14).
static void dst_spawn_offset(void)
{
    const int* spawn = (const int*)((char*)g_deadMoveValue + 0x14);
    g_playerPosScratch.x   = spawn[0];
    g_playerPosScratch.y   = spawn[1];
    g_playerPosScratch.z   = spawn[2];
    g_playerPosScratch.pad = spawn[3];
}

// 0x20264c4: the blood spray at a node (its six billboards, 0x20182bc).
static void dst_spray(int node)
{
    dst_spawn_offset();
    void* const m = dst_node_matrix(node);
    Effect_CreateBillboard(3, 0, 0,     m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 0, 0x800, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 1, 0x5e8, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 2, 0x9f4, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 4, 0xb84, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 2, 0xdb8, m, &g_playerPosScratch, 0);
}
// 0x202662c(node, group): billboard type 0 at a node (+0x194 = node, read
// by nothing else), the offset whatever the caller left in the scratch.
static void dst_bill0(int node, int group)
{
    Effect_CreateBillboard(0, (unsigned char)group, 0, dst_node_matrix(node), &g_playerPosScratch, 0);
}

// 0x20555b4 (+ the PC's BillboardSetColor at the same places): the shadow
// made the corpse's stain; the tiger put on the floor.
static void dst_stain(void)
{
    BillboardSetColor(&ENTITY->pushVelocity, 1, 2, 0x00df809f);
    DST_STAIN = 1;
    BT_Y = 0;
}

// 0x20ad804: the player can be caught (as the spider's dss_player_free).
static bool dst_player_free(void)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return false;
    if (g_playerEntity.health < 0) return false;
    if (g_playerEntity.animationId != 1) return false;
    return (g_main_state_flags & 0x01000900) == 0;
}

// The corpse's move 5 held between its frames 60 and 118
// (**(model + 0x10) below 0x3c001 -> 0x3c000; at 0x76000 -> 0x3c000).
static void dst_twitch_range(void)
{
    const int pos = RebirthEnemy_Position();
    if (pos <= 0x3c || pos == 0x76) RebirthEnemy_SetPosition(0x3c);
}

// 0x2026254, every update: each bit of the parts word hides its node (the DS
// by a 1/4096 scale, which the node below inherits; ours clears the drawn
// bit of the part and of the leg's second part). The spider's table
// (0x20226ec) again: 0x100 node 14, 0x200 node 12, 2 node 13, 4 node 4, 8
// node 8, 0x10 node 10, 0x20 node 2, 0x40 node 15, 0x80 node 17. Bit 1 is
// 0x209fbcc(1) - not ported.
static void dst_hide_parts(void)
{
    static const struct { unsigned short bit; unsigned char node; } table[9] = {
        { 0x100, 14 }, { 0x200, 12 }, { 0x02, 13 }, { 0x04, 4 }, { 0x08, 8 },
        { 0x10, 10 }, { 0x20, 2 }, { 0x40, 15 }, { 0x80, 17 }
    };
    const unsigned short parts = DST_PARTS;
    if (parts == 0) return;
    for (int k = 0; k < 9; k++) {
        if ((parts & table[k].bit) == 0) continue;
        const int part = s_dstNodePart[table[k].node];
        if (part < ENTITY->jointCount) ENTITY->jointsStructs[part].flags &= 0xFE;
        if (part >= 3 && part <= 17 && (part & 1) != 0 && part + 1 < ENTITY->jointCount)
            ENTITY->jointsStructs[part + 1].flags &= 0xFE;
    }
}

// ----------------------------------------------------------------------------
// The young. 0x202669c(count, tiger): at most 15 list entries of kind 0x18
// (the first the one 0x20267cc set aside at the set-up), each at the tiger's
// place, turned 0x100 further than the last, status 1 | 2 | 8, the shoot
// profile (0x211c498[3]), scale 0, state bytes 0. Ours are the PC's clones
// (ws_clone_entity, which turns them the same way) with the DS's values
// written over them, as the spider's dss_spawn_young (0x20229b0: at most 6,
// status 1 | 2) does; their health 0 (ours cannot be shot). Their own update
// sets the small profile at once (0x205374c), so the profile here lasts one
// update.
// ----------------------------------------------------------------------------
static void dst_spawn_young(unsigned int count)
{
    if (count > 0xf) count = 0xf;
    if (count == 0 || DST_YOUNG != 0) return;
    ws_clone_entity((unsigned char)count, 0xf2, ENTITY->jointCount, (unsigned int*)&ENTITY->scd_target_ptr);
    Entity* y = reinterpret_cast<Entity*>(ENTITY->scd_target_ptr);
    for (unsigned int k = 0; k < count; k++, y = (Entity*)((char*)y + 0x18c)) {
        eub(y, 0x00) = 0x0b;            // +8 = 1 | 2 | 8
        eub(y, 0x84) = 0;
        eub(y, 0x85) = 0;
        eub(y, 0x86) = 0;
        eub(y, 0x87) = 0;
        eub(y, 0x8a) = 0;               // +0x96
        ew(y, 0xca) = 0;                // +0xae
        ew(y, 0x174) = 0;               // +0x184, the squash sound's wait
        y->health = 0;
        y->Sca_info = (unsigned int)(uintptr_t)bt_sca_info_shoot;
    }
    DST_YOUNG = (unsigned char)count;
}

// 0x2028794(which): the walk's leg reach - the world place of node 4 (which
// 1) or 15 (which 0), its x and z times 256 squared and added in 32 bits
// (the DS's mul / mla: they wrap), the BIOS square root (SWI 0xd), / 256.
// A node hidden (parts 4 / 0x40) gives 0. (The PC's bt_leg_reach measures
// the foot's step against the joint before; the DS's measures the place
// itself, so the speed mostly comes out at the walk's clamp, 0x50.)
static void dst_leg_reach(int which)
{
    int node = 0xf;
    unsigned int mask = 0x40;
    if (which != 0) { node = 4; mask = 4; }
    if ((DST_PARTS & mask) != 0) { BT_SPEED = 0; return; }
    int at[3];
    dst_node_place(node, at);
    const unsigned int z = (unsigned int)at[2] << 8;
    const unsigned int x = (unsigned int)at[0] << 8;
    const unsigned int sum = z * z + x * x;
    unsigned int root = 0, bit = 1u << 30, rest = sum;           // floor sqrt, as SWI 0xd
    while (bit > rest) bit >>= 2;
    while (bit != 0) {
        if (rest >= root + bit) { rest -= root + bit; root = (root >> 1) + bit; }
        else root >>= 1;
        bit >>= 2;
    }
    BT_SPEED = (short)(root >> 8);
}

// The bite's test (0x1ff9efc + 0x209fd64 + 0x20d95c4(place, 0x514, player)):
// the node's place within 0x514 of the player in x and in z (16-bit wrap).
static bool dst_reach(int node)
{
    int at[3];
    dst_node_place(node, at);
    const int* p = (const int*)g_playerEntity.scaMatrixData.localMatrix.t;
    if (((unsigned int)(0x514 + (p[0] - at[0])) & 0xffff) > 0xa28) return false;
    return ((unsigned int)(0x514 + (p[2] - at[2])) & 0xffff) <= 0xa28;
}

// ----------------------------------------------------------------------------
// The behaviours (the runner's table, 0x2028c40).
// ----------------------------------------------------------------------------

// 0x20289c4 - behaviour 0 (PC bt_behaviour_idle). Move 0, looping.
static void dst_idle(void)
{
    if (BT_SUBSTATE == 0) {
        BT_SUBSTATE = 1;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        dst_anim(0);
        BT_BLEND = 3;
    } else if (BT_SUBSTATE != 1) {
        return;
    }
    dst_step(1, 0x400);
}

// 0x202881c - behaviours 1 (PC bt_behaviour_walk). DS: the sound from the
// table 0x211c4e0 (shorts) by the frame count - 16 entries, then the scale
// vectors behind it (0x211c500: words 1, so 1 on even counts, 0 on odd) for
// the 48-frame move's counts 16-47; looping step; the DS leg reach.
static void dst_walk(void)
{
    static const unsigned char se[16] = {       // 0x211c4e0
        0, 0xa1, 0, 0, 0, 0, 0xa0, 0, 0, 0xa0, 0, 0, 0, 0, 0xa0, 0
    };
    if (BT_SUBSTATE == 0) {
        BT_SUBSTATE = 1;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_BLEND = 3;
        BT_DWELL = (short)((unsigned short)BT_BEHAVIOR * (rand() & 0x1f));
        if ((BT_BEHAVIOR >> 1) == 0) BT_DWELL = (short)(BT_DWELL + 0x50);
        ENTITY->Sca_info = (unsigned int)(uintptr_t)bt_sca_info_walk[0];
    } else if (BT_SUBSTATE != 1) {
        return;
    }
    const unsigned int f = BT_ANIM_FRAME;
    const int id = (f < 16) ? se[f] : (f < 70 && (f & 1) == 0) ? 1 : 0;   // (70 = the vectors' end; never reached)
    if (id != 0) dst_snd(id);
    dst_step(1, 0x400);
    if (BT_ANIM_FRAME == 0 || 8 < BT_ANIM_FRAME) dst_leg_reach(0);
    else dst_leg_reach(1);
    if (0x50 < BT_SPEED) BT_SPEED = 0x50;
    RebirthEnemy_AddSpeed(0);
    const short d = BT_DWELL;
    BT_DWELL = (short)(d - 1);
    if (d == 0) {
        BT_IGNORE = 0;
        BT_BEHAVIOR = 0;
        BT_SUBSTATE = 0;
        ENTITY->Sca_info = (unsigned int)(uintptr_t)bt_sca_info_idle;
    }
}

// 0x2028418 - behaviour 2 (PC bt_behaviour_strafe). DS: move 3 by 0x20559cc,
// looping; the rest the PC's.
static void dst_strafe(void)
{
    if (BT_SUBSTATE == 0) {
        BT_SUBSTATE = 1;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_DWELL = (short)(rand() & 0x3f);
        BT_BLEND = 3;
        ENTITY->Sca_info = (unsigned int)(uintptr_t)bt_sca_info_walk[0];
        BT_TURN = 0x18;
        if ((BT_DWELL & 1) != 0) BT_TURN = (short)0xffe8;
        dst_anim(3);
    } else if (BT_SUBSTATE != 1) {
        return;
    }
    BT_ANGLE = (short)(BT_ANGLE + BT_TURN);
    dst_step(1, 0x400);
    if ((BT_PATHW & 1) == 0 || turn_toward_target(DST_PLAYER, BT_TURN) != 0 || BT_DELAY != 0) {
        const short d = BT_DWELL;
        BT_DWELL = (short)(d - 1);
        if (d == 0) {
            BT_IGNORE = 0;
            BT_BEHAVIOR = 0;
            BT_SUBSTATE = 0;
            ENTITY->Sca_info = (unsigned int)(uintptr_t)bt_sca_info_idle;
        }
    } else {
        BT_IGNORE = 1;
        BT_BEHAVIOR = 0x0d;
        BT_SUBSTATE = 0;
    }
}

// 0x20285e0 - behaviour 3 (PC bt_behaviour_approach). DS: looping step.
static void dst_approach(void)
{
    const unsigned char sub = BT_SUBSTATE;
    if (sub == 0) {
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_BLEND = 3;
        BT_HITSTATE = 0;
        BT_SUBSTATE = 1;
        BT_DWELL = (short)((rand() & 0x1f) + 0x50);
        ENTITY->Sca_info = (unsigned int)(uintptr_t)bt_sca_info_walk[0];
    } else if (sub != 1) {
        if (sub != 2) return;
        BT_HITSTATE = 0;
        BT_IGNORE = 0;
        BT_BEHAVIOR = 0;
        BT_SUBSTATE = 0;
        BT_WAY_X = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
        BT_WAY_Z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
        ENTITY->Sca_info = (unsigned int)(uintptr_t)bt_sca_info_idle;
        return;
    }
    const int turn = turn_toward_target(DST_PLAYER, BT_TURN);
    g_animFrameIdSave = (unsigned int)turn;
    const short d = BT_DWELL;
    BT_DWELL = (short)(d - 1);
    if (d == 0 || turn == 0) BT_SUBSTATE = 2;
    dst_step(1, 0x400);
    BT_ANGLE = (short)(BT_ANGLE + (short)turn);
}

// 0x20281c0 - behaviour 10 (PC bt_behaviour_circle). DS: move 2 (the PC:
// animation 6); the rest the PC's.
static void dst_circle(void)
{
    const unsigned char sub = BT_SUBSTATE;
    if (sub == 0) {
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_BLEND = 3;
        BT_SUBSTATE = 1;
        BT_TURN = (short)(0x32c - (rand() & 1) * 0x658);
        const int r = rand();
        BT_TURN = (short)(BT_TURN + (unsigned short)((BT_PATHW & 1) == 0) * (r & 0xfff));
        BT_SPEED = (short)((rand() & 0x3f) + 0xfa);
        RebirthEnemy_AddSpeed(BT_TURN);
        dst_anim(2);
    } else if (sub != 1) {
        if (sub != 2) return;
        BT_HITSTATE = 0;
        BT_IGNORE = 0;
        BT_BEHAVIOR = (unsigned char)((BT_PATHW & 1) << 2);
        BT_SUBSTATE = 0;
        BT_COUNT = 0;
        return;
    }
    BT_SUBSTATE = (unsigned char)(BT_SUBSTATE + (unsigned char)dst_step(0, 0x400));
    BT_ANGLE = (short)(BT_ANGLE + (short)turn_toward_target(DST_PLAYER, 0x40));
    BT_X = BT_X + (int)ew(ENTITY, 0x78);
    BT_Y = BT_Y + (int)ew(ENTITY, 0x7a);
    BT_Z = BT_Z + (int)ew(ENTITY, 0x7c);
}

// 0x2027d80 - behaviour 12, the bite (PC bt_behaviour_bite). DS: the rush
// loops with sound 0xa1 at counts 4 and 12; the bite at frame 12 needs
// 0x20ad804 (the PC: the player not held) and tests the places of NODES 2
// AND 3 (obj10 / obj11, a back leg's two parts - the PC tests its parts 1 and
// 2, the fangs; the DS's numbers are read as the list numbers every other
// node number of this code is, but they look like the PC's part numbers + 1:
// literal, marked) against the player; 20 off the health; sound 0xa3, and
// 0xa2 at frame 13 (the PC: sound 3 when the bite ends).
static void dst_bite(void)
{
    switch (BT_SUBSTATE) {
    case 0:
        BT_SUBSTATE = 1;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_BLEND = 3;
        dst_anim(8);
        break;
    case 1:
        break;
    case 2:
        BT_SUBSTATE = 3;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_BLEND = 3;
        dst_anim(0x0b);
        BT_DWELL = (short)((rand() & 0x1f) + 0x14);
        // falls into 3
    case 3: {
        dst_step(1, 0x400);
        if (BT_ANIM_FRAME == 4 || BT_ANIM_FRAME == 0x0c) dst_snd(0xa1);
        const int turn = turn_toward_target(DST_PLAYER, 0x40);
        g_animFrameIdSave = (unsigned int)turn;
        BT_ANGLE = (short)(BT_ANGLE + (short)turn);
        if (turn == 0) BT_SUBSTATE = 4;
        const short d = BT_DWELL;
        BT_DWELL = (short)(d - 1);
        if (d == 0) BT_SUBSTATE = 4;
        return;
    }
    case 4:
        BT_SUBSTATE = 5;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_BLEND = 3;
        dst_anim(9);
        // falls into 5
    case 5:
        if (BT_ANIM_FRAME == 0x0c && dst_player_free()) {
            dst_spawn_offset();
            const bool a = dst_reach(2);            // 0x27e0020
            const bool b = dst_reach(3);            // 0x27e0004
            if (a || b) {
                const unsigned int facing = is_facing_toward_entity(&g_playerEntity) & 0xFF;
                g_animFrameIdSave = facing;
                dst_snd(0xa3);
                // (the player's voice 0, 0x20abd88: not ported)
                g_playerEntity.health = (short)(g_playerEntity.health - 0x14);     // 0x20ad71c(id, 0x14)
                if (g_playerEntity.health < 0) g_playerEntity.health = 1;          // 0x20ad70c(1)
                if (g_playerEntity.health >= 0) {
                    g_playerEntity.isBeingAttackedFlag = (unsigned char)(facing + 1);
                    g_playerEntity.action_behavior = (unsigned char)(facing + 0x66);
                    // 0x20ad960 (the quick knife put away): Rebirth_PlayerPrepare does it.
                }
            }
        }
        BT_SUBSTATE = (unsigned char)(BT_SUBSTATE + (unsigned char)dst_step(0, 0x400));
        if (BT_ANIM_FRAME == 0x0d) dst_snd(0xa2);
        return;
    case 6:
        BT_IGNORE = 0;
        BT_BEHAVIOR = 0;
        BT_SUBSTATE = 0;
        if (g_playerEntity.health < 0) {
            BT_STATE = 1;
            BT_IGNORE = 1;
            BT_BEHAVIOR = 0x0c;
            BT_SUBSTATE = 0;
        }
        return;
    default:
        return;
    }
    BT_SUBSTATE = (unsigned char)(BT_SUBSTATE + (unsigned char)dst_step(0, 0x400));
}

// 0x2027ab8 - behaviour 13, the spit (PC bt_behaviour_spit). DS: the three
// globs (type 0x1e, turned -n / 0 / n, n = 0x100 or 0x80 as the PC's) leave
// at frame 14 from node 1's matrix with the offset (1500, 1000, 0), sound
// 0xa6 (the PC: at once, from the body, offset (1000, -600, 0)); the set-up
// draws its two randoms too and leaves (1000, -600, 0) in the scratch, which
// nothing reads.
// The spit's node matrix as the DS takes it: the joint's world matrix with
// the drawing's scale taken out of its turn and its place (dst_node_place),
// copied - a tiger's own, kept until its next spit.
static MATRIX s_dstSpitMatrix[30];
static void* dst_spit_matrix(int node)
{
    const int i = (int)(ENTITY - g_EnemiesList);
    MATRIX* const m = &s_dstSpitMatrix[(i >= 0 && i < 30) ? i : 0];
    const MATRIX* const w = (const MATRIX*)dst_node_matrix(node);
    *m = *w;
    const float len = sqrtf((float)w->m[0][0] * w->m[0][0] + (float)w->m[0][1] * w->m[0][1] +
                            (float)w->m[0][2] * w->m[0][2]);
    if (len > 0.0f) {
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++)
                m->m[r][c] = (short)floorf((float)w->m[r][c] * 4096.0f / len + 0.5f);
    }
    int at[3];
    dst_node_place(node, at);
    m->t[0] = at[0]; m->t[1] = at[1]; m->t[2] = at[2];
    return m;
}

static void dst_spit(void)
{
    const unsigned char sub = BT_SUBSTATE;
    if (sub == 0) {
        BT_SUBSTATE = 1;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_DWELL = 0;
        rand();
        rand();
        dst_spawn_offset();
        g_playerPosScratch.x = 1000;
        g_playerPosScratch.y = -600;
        g_playerPosScratch.z = 0;
        dst_anim(0x0c);
        BT_BLEND = 3;
    } else if (sub != 1) {
        if (sub != 2) return;
        BT_STATE = 1;
        BT_IGNORE = 1;
        BT_BEHAVIOR = 0x0c;
        BT_SUBSTATE = 0;
        BT_DELAY = 0x14;
        return;
    }
    BT_SUBSTATE = (unsigned char)(BT_SUBSTATE + (unsigned char)dst_step(0, 0x400));
    if (BT_ANIM_FRAME == 0x0e) {
        const unsigned int r1 = (unsigned int)rand();
        const unsigned int r2 = (unsigned int)rand();
        dst_spawn_offset();
        g_playerPosScratch.x = 0x5dc;
        g_playerPosScratch.y = 1000;
        g_playerPosScratch.z = 0;
        const int n = 0x100 - (int)((r1 & 1) * (r2 & 1)) * 0x80;          // 0x27e0000
        void* const m = dst_spit_matrix(1);                                 // +0x194 = 1
        extern unsigned char g_rebirthSpitter;
        g_rebirthSpitter = 4;               // its hit is the Tiger's (EffectSystem.cpp)
        Effect_CreateBillboard(0x1E, 0, (short)-n, m, &g_playerPosScratch, 0);
        Effect_CreateBillboard(0x1E, 0, 0,         m, &g_playerPosScratch, 0);
        Effect_CreateBillboard(0x1E, 0, (short)n,  m, &g_playerPosScratch, 0);
        dst_snd(0xa6);
    }
}

// 0x2028c40 - the runner (PC bt_action_runner). DS: behaviour 4 (and 5-9,
// 11) does nothing - the PC's original too (ours routes 4 to the walk in the
// PC game only).
static void dst_runner(void)
{
    const unsigned int path = entity_pathfind_update();
    g_animFrameIdSave = path;
    if (((int)path >> 1) == 0) {
        BT_PATHW = (unsigned short)((BT_PATHW & 0xFFFE) | (path & 1));
    }
    switch (BT_BEHAVIOR) {
    case 0:  dst_idle(); return;
    case 1:
        dst_anim(3);
        BT_ANGLE = (short)(BT_ANGLE + (short)((BT_PATHW & 1) * (short)turn_toward_target(DST_PLAYER, 0x10)));
        BT_CFLAG = 6;
        dst_walk();
        return;
    case 2:  dst_strafe(); return;
    case 3:
        dst_anim(2);
        BT_TURN = 0x80;
        dst_approach();
        return;
    case 10: dst_circle(); return;
    case 12: dst_bite();   return;
    case 13: dst_spit();   return;
    default: return;
    }
}

// ----------------------------------------------------------------------------
// State 2 (0x2028ea4 -> 0x20277c8): a hit that takes a leg (PC bt_state2 /
// bt_web_build). DS: move 0x10 when the hit class (hit >> 3) is 6 or 9, else
// move 1 (the PC: animation 1 whatever the class, and the routine run only
// while the behaviour is still 0); the leg picked (table 0x211c46c = the
// PC's bt_web_joints, the registry 0x2137330 = bt_web_joints_used) is hidden
// through the parts word (0x211c4a8: 4, 8, 8, 0x10, 0x20, 0x20, 0x40, 0x80)
// with a blood spray at the node of the table's number and the next and
// type-0 billboards (group 0) at the two after (the PC: the joint thrown,
// group-8 billboards); sounds 0xa3, 0xa4. No hit-state clear at the end (the
// PC: neptune_clear_hit_state).
// ----------------------------------------------------------------------------
static void dst_web_build(void)
{
    static const unsigned short bits[8] = { 0x04, 0x08, 0x08, 0x10, 0x20, 0x20, 0x40, 0x80 };     // 0x211c4a8
    const unsigned char sub = BT_SUBSTATE;
    if (sub == 0) {
        BT_SUBSTATE = 1;
        BT_SPEED = 0;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_BLEND = 3;
        dst_snd(0xa3);
        if ((BT_HITSTATE & 1) == 0) {
            const unsigned int pick = (unsigned int)rand() & 7;
            g_animFrameIdSave = pick;                       // 0x27e0024
            bool used = false;
            for (int i = 7; i >= 0; i--) {
                if (bt_web_joints[pick] == bt_web_joints_used[i]) used = true;
            }
            g_entity_bkp = used ? 1 : 0;                    // 0x27e0014
            if (!used) {
                // The DS writes the registry at +0x18c with no bound; ours
                // keeps it in its 8 bytes, as bt_web_build does.
                bt_web_joints_used[BT_WEBIDX & 7] = bt_web_joints[pick];
                dst_spray(bt_web_joints[pick]);
                dst_spray(bt_web_joints[pick] + 1);
                DST_PARTS |= bits[pick];
                dst_spawn_offset();
                dst_bill0(bt_web_joints[pick] + 1, 0);
                dst_bill0(bt_web_joints[pick] + 2, 0);
                dst_snd(0xa4);
                BT_WEBIDX = (short)(BT_WEBIDX + 1);
            }
        }
    } else if (sub != 1) {
        if (sub != 2) return;
        BT_WAY_X = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
        BT_WAY_Z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
        BT_STATE = 1;
        BT_IGNORE = 1;
        BT_BEHAVIOR = ((BT_PATHW & 1) == 0) ? 3 : 10;
        BT_SUBSTATE = 0;
        BT_DELAY = 0;
        return;
    }
    BT_SUBSTATE = (unsigned char)(BT_SUBSTATE + (unsigned char)dst_step(0, 0x400));
}

static void dst_state2(void)
{
    if (BT_BEHAVIOR == 0) {
        // (0x2095764: Master of Knifing only)
        BT_BEHAVIOR = 1;
        const int cls = BT_HITSTATE >> 3;
        dst_anim((cls == 6 || cls == 9) ? 0x10 : 1);
    } else if (BT_BEHAVIOR != 1) {
        return;
    }
    dst_web_build();
}

// ----------------------------------------------------------------------------
// State 3, the deaths (0x2028d90). The hit class picks one of three, as the
// PC's bt_state3: classes 1 / 2 -> dst_death_c (0x20267fc, PC
// bt_web_shoot_c), 6 / 8 / 9 -> dst_death_b (0x2027060, PC bt_web_shoot_b),
// the rest -> move 1 and dst_death_a (0x2027554, PC bt_web_shoot_a).
// ----------------------------------------------------------------------------

// 0x2027554 - the burst. DS: the head's parts go (1, 2, 0x100, 0x200, and
// 0x8000 - the curled legs, not ported) with sprays at nodes 1, 0xe, 0xc,
// 0xd and billboards at 1 and 0xd, sound 0xa4, the shadow set to 1000 (the
// PC: 0 and the fangs thrown); the stain grows 15 an update for 0x5a updates
// (the PC: 9), then 15 young (the PC: 51 webs).
static void dst_death_a(void)
{
    switch (BT_SUBSTATE) {
    case 0:
        BT_SPEED = 0;
        BT_SUBSTATE = 1;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_BLEND = 0;
        BillboardSetSize(&ENTITY->pushVelocity, 1000, 1000);
        DST_PARTS |= 0x0001 | 0x0002 | 0x0100 | 0x0200 | 0x8000;
        dst_spray(1);
        dst_spray(0x0e);
        dst_spray(0x0c);
        dst_spray(0x0d);
        dst_spawn_offset();
        dst_bill0(1, 0);
        dst_bill0(0x0d, 0);
        dst_snd(0xa4);
        g_animFrameIdSave = 0;                  // 0x27e0024
        break;
    case 1:
        break;
    case 2:
        if (DST_STAIN == 0) {
            dst_stain();
            BillboardSetSize(&ENTITY->pushVelocity, 1000, 1000);
        }
        BT_SUBSTATE = 3;
        eub(ENTITY, 0x00) |= 0x0a;
        BT_SPEED = 0;
        BT_DWELL = 0x5a;
        ENTITY->Sca_info = (unsigned int)(uintptr_t)bt_sca_info_shoot;
        Flg_on((int)g_EnemiesFlags, BT_DEATH_EV);       // 0x20b3864
        DST_PARTS |= 0x8000;
        // falls into 3
    case 3:
        BillboardAdjSize(&ENTITY->pushVelocity, 0x0f, 0x0f);
        BT_DWELL = (short)(BT_DWELL - 1);
        if (BT_DWELL != 0) return;
        Flg_on((int)g_EnemiesFlags, BT_DEATH_EV);
        BT_SUBSTATE = 4;
        dst_spawn_young(0x0f);
        return;
    case 4:
        Flg_on((int)g_EnemiesFlags, BT_DEATH_EV);
        return;
    default:
        return;
    }
    BT_SUBSTATE = (unsigned char)(BT_SUBSTATE + (unsigned char)dst_step(0, 0x400));
}

// 0x2027060 - hit classes 6 / 8 / 9. DS: move 4 with the speed 0x96 for its
// first 16 frames (the PC: no speed), move 5 to its end, then move 5 held
// between its frames 60 and 118 for 0x50 updates, then (hit >> 3) * 5 + 1
// young - 11, the hit being 0x11 by then. A second hit while the fall or the
// corpse's move plays (action_state 1 or 3): bit 1 bursts the head (parts 2,
// billboards at 1 and 0xd, sound 0xa4), plays move 10 at blend 7 / 0x200
// for 100 updates and gives the young at once; bit 0 starts the corpse's
// move over with the stain (the PC: bit 1 -> the burst death, bit 0 -> the
// webs).
static void dst_death_b(void)
{
    const unsigned char sub = BT_SUBSTATE;
    if (sub == 1 || sub == 3) {
        if ((BT_HITSTATE & 2) != 0) {
            DST_PARTS |= 2;
            dst_spawn_offset();
            dst_bill0(1, 0);
            dst_bill0(0x0d, 0);
            dst_snd(0xa4);
            g_animFrameIdSave = 0;
            BT_SUBSTATE = 6;
            BT_ANIM_FRAME = 0;
            BT_BLEND = 7;
            BT_DWELL = 100;
            dst_anim(10);
            dst_stain();
            BillboardSetSize(&ENTITY->pushVelocity, 0x546, 0x546);
            dst_spawn_young((unsigned char)((BT_HITSTATE >> 3) * 5 + 1));
            return;
        }
        if ((BT_HITSTATE & 1) != 0) {
            BT_SUBSTATE = 3;
            BT_HITSTATE = 0;
            BT_DWELL = 100;
            BillboardSetSize(&ENTITY->pushVelocity, 0x546, 0x546);
            dst_stain();
            dst_snd(0xa4);
        }
    }
    switch (BT_SUBSTATE) {
    case 0:
        BT_SPEED = 0x96;
        BT_SUBSTATE = 1;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_BLEND = 3;
        BT_HITSTATE = 0;
        dst_anim(4);
        // falls into 1
    case 1:
        eub(ENTITY, 0x00) &= 0x1f;
        BT_SUBSTATE = (unsigned char)(BT_SUBSTATE + (unsigned char)dst_step(0, 0x400));
        // (0x20915d4: the shadow slid -100 below frame 12, -190 at 13-17 - not ported)
        if (BT_ANIM_FRAME < 0x10) RebirthEnemy_AddSpeed(0);
        break;
    case 2:
        eub(ENTITY, 0x00) |= 0x0a;
        BT_SUBSTATE = 3;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_HITSTATE = 0;
        BT_SPEED = 0;
        Flg_on((int)g_EnemiesFlags, BT_DEATH_EV);
        dst_anim(5);
        BT_BLEND = 3;
        // falls into 3
    case 3:
        eub(ENTITY, 0x00) &= 0x1f;
        eub(ENTITY, 0x00) |= 0x20;
        if (dst_step(0, 0x400) != 0) {
            BT_SUBSTATE = 4;
            BT_ANIM_FRAME = 0;
            BT_TIMING = 0;
            BT_HITSTATE = 0x11;
            BT_DWELL = 0x50;
            dst_anim(5);
        }
        if (DST_STAIN == 0 && BT_ANIM_FRAME == 0x3c) {
            dst_snd(0xa4);
            dst_stain();
            BillboardSetSize(&ENTITY->pushVelocity, 0x546, 0x546);
        }
        if (DST_STAIN != 0) BillboardAdjSize(&ENTITY->pushVelocity, 8, 8);
        break;
    case 4:
        dst_twitch_range();
        dst_step(0, 0x400);
        BillboardAdjSize(&ENTITY->pushVelocity, 0x0f, 0x0f);
        BT_DWELL = (short)(BT_DWELL - 1);
        if (BT_DWELL == 0) {
            BT_SUBSTATE = 5;
            dst_spawn_young((unsigned char)((BT_HITSTATE >> 3) * 5 + 1));
        }
        break;
    case 5:
        Flg_on((int)g_EnemiesFlags, BT_DEATH_EV);
        break;
    case 6:
        dst_step(0, 0x200);
        BillboardAdjSize(&ENTITY->pushVelocity, 0x0f, 0x0f);
        BT_DWELL = (short)(BT_DWELL - 1);
        if (BT_DWELL == 0) BT_SUBSTATE = 5;
        break;
    }
}

// 0x20267fc - hit classes 1 / 2. DS: move 1 (sprays and billboards at the
// head; while fewer than six legs are gone (+0x18c), part 2 and a spray at
// node 0xd at other angles), move 7
// from its frame 47, looping for 0x11e updates with billboards at the fangs
// (nodes 0xe, 0xc) at counts 51 and 58, then move 2 sliding about for 0x69
// updates with (hit >> 3) * 5 + 1 young, move 14 with its root motion (and
// the speed 0x96 for 16 frames), 15 and 13 to their ends without blending,
// then the stain (the PC: animations 1, 7 at every second update, 1, 4).
// The status bits 2 / 8 are never set here (the PC sets them twice). A
// second hit at action_state 1 or 3: bit 1 bursts the head (parts 1 | 2)
// and goes to the burst's step 2 (behaviour 3); bit 0 to step 4.
static void dst_death_c(void)
{
    const unsigned char sub = BT_SUBSTATE;
    if (sub == 1 || sub == 3) {
        if ((BT_HITSTATE & 2) != 0) {
            DST_PARTS |= 1 | 2;
            dst_spawn_offset();
            dst_bill0(1, 0);
            dst_snd(0xa4);
            g_animFrameIdSave = 0;
            BT_BEHAVIOR = 3;
            BT_SUBSTATE = 2;
            return;
        }
        if ((BT_HITSTATE & 1) != 0) BT_SUBSTATE = 4;
    }
    switch (BT_SUBSTATE) {
    case 0:
        BT_SPEED = 0;
        BT_SUBSTATE = 1;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_BLEND = 3;
        BT_HITSTATE = 0;
        dst_anim(1);
        if (BT_WEBIDX < 6) {
            DST_PARTS |= 2;
            dst_spray(0x0d);
            dst_spray(1);
            dst_spawn_offset();
            void* const m = dst_node_matrix(0x0d);
            Effect_CreateBillboard(3, 0, 0x404, m, &g_playerPosScratch, 0);
            Effect_CreateBillboard(4, 0, 2000,  m, &g_playerPosScratch, 0);
            Effect_CreateBillboard(4, 1, 0x5dc, m, &g_playerPosScratch, 0);
            Effect_CreateBillboard(4, 2, 0x9c4, m, &g_playerPosScratch, 0);
            Effect_CreateBillboard(4, 4, 0xb54, m, &g_playerPosScratch, 0);
            Effect_CreateBillboard(4, 2, 0xdac, m, &g_playerPosScratch, 0);
        }
        dst_spawn_offset();
        dst_bill0(1, 0);
        dst_bill0(1, 0);
        dst_bill0(0x0e, 3);
        dst_bill0(0x0c, 3);
        dst_snd(0xa4);
        BillboardSetSize(&ENTITY->pushVelocity, 0x753, 0x753);
        ENTITY->Sca_info = (unsigned int)(uintptr_t)bt_sca_info_idle;
        // falls into 1
    case 1:
        eub(ENTITY, 0x00) &= 0x1f;
        BT_SUBSTATE = (unsigned char)(BT_SUBSTATE + (unsigned char)dst_step(0, 0x400));
        break;
    case 2:
        BT_TIMING = 0;
        BT_DWELL = 0x11e;
        BT_BLEND = 3;
        BT_HITSTATE = 0;
        Flg_on((int)g_EnemiesFlags, BT_DEATH_EV);
        BT_SUBSTATE = 3;
        eub(ENTITY, 0x00) &= 0x1f;
        eub(ENTITY, 0x00) |= 0x20;
        dst_anim(7);
        RebirthEnemy_SetPosition(0x2f);         // **(model + 0x10) = 0x2f000
        BT_ANIM_FRAME = 0x2f;
        // falls into 3
    case 3:
        BT_DWELL = (short)(BT_DWELL - 1);
        dst_step(1, 0x400);
        if (BT_ANIM_FRAME == 0x33 || BT_ANIM_FRAME == 0x3a) {
            eub(ENTITY, 0x00) &= 0x1f;
            eub(ENTITY, 0x00) |= 0x20;
            dst_spawn_offset();
            dst_bill0(0x0e, 3);
            dst_bill0(0x0c, 3);
            g_playerPosScratch.y = -300;
            dst_bill0(0x0e, 3);
            dst_bill0(0x0c, 3);
        }
        if (BT_DWELL == 0) {
            BT_SUBSTATE = 4;
            BT_HITSTATE = 0x11;
        }
        break;
    case 4:
        dst_anim(2);
        BT_SUBSTATE = 5;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_BLEND = 3;
        BT_DWELL = 0x69;
        BT_SPEED = 0x78;
        dst_spawn_young((unsigned char)((BT_HITSTATE >> 3) * 5 + 1));
        // falls into 5
    case 5: {
        dst_step(1, 0x400);
        BT_SPEED = (short)(BT_SPEED - 1);
        const unsigned int i = (unsigned int)rand() & 7;
        g_animFrameIdSave = i;                  // 0x27e0024
        const unsigned int j = (unsigned int)rand();
        RebirthEnemy_AddSpeed((short)((int)bt_web_joints[i] * 100 * (int)((j & 1) + 1)));
        BT_DWELL = (short)(BT_DWELL - 1);
        if (BT_DWELL == 0) BT_SUBSTATE = 6;
        break;
    }
    case 6:
        BT_SPEED = 0x96;
        BT_SUBSTATE = 7;
        BT_ANIM_FRAME = 0;
        BT_TIMING = 0;
        BT_BLEND = 3;
        dst_anim(0x0e);
        // falls into 7
    case 7:
        if (RebirthEnemy_StepRoot(0, 0x400, 5) != 0) {     // 0x209109c, x and z
            BT_SUBSTATE = 8;
            BT_DWELL = 0x3c;
            dst_anim(0x0f);
            BT_ANIM_FRAME = 0;
            BT_TIMING = 0;
            BT_BLEND = 0;
        }
        // (0x20915d4: the shadow slid -100 below frame 12, -190 at 13-17 - not ported)
        if (BT_ANIM_FRAME < 0x10) RebirthEnemy_AddSpeed(0);
        break;
    case 8:
        if (dst_step(0, 0x1000) != 0) {
            BT_SUBSTATE = 9;
            BT_SPEED = 0;
            BT_ANIM_FRAME = 0;
            BT_TIMING = 0;
            BT_BLEND = 0;
            BT_DWELL = 0;
            dst_anim(0x0d);
        }
        break;
    case 9:
        if (dst_step(0, 0x1000) != 0) {
            BT_SUBSTATE = (unsigned char)(BT_SUBSTATE + 1);
            dst_stain();
            BillboardAdjSize(&ENTITY->pushVelocity, -200, -200);
            BT_DWELL = 100;
            ENTITY->Sca_info = (unsigned int)(uintptr_t)bt_sca_info_shoot;
        }
        break;
    case 10:
        BillboardAdjSize(&ENTITY->pushVelocity, 5, 5);
        BT_DWELL = (short)(BT_DWELL - 1);
        if (BT_DWELL == 0) BT_SUBSTATE = (unsigned char)(BT_SUBSTATE + 1);
        break;
    case 11:
        Flg_on((int)g_EnemiesFlags, BT_DEATH_EV);
        break;
    }
}

static void dst_state3(void)
{
    if (BT_IGNORE == 0) {
        BT_BEHAVIOR = (unsigned char)(BT_HITSTATE >> 3);
        BT_IGNORE = 1;
        if (BT_SPLAT != 0) {
            BT_BEHAVIOR = (unsigned char)BT_SPLAT;
            BT_SUBSTATE = 3;
        }
        // (Master of Knifing: 0x20b3864 here)
    }
    switch (BT_BEHAVIOR) {
    case 1:
    case 2:
        BT_SPLAT = 1;
        dst_death_c();
        break;
    case 6:
    case 8:
    case 9:
        BT_SPLAT = 6;
        dst_death_b();
        break;
    default:
        dst_anim(1);
        dst_death_a();
        break;
    }
}

// ----------------------------------------------------------------------------
// State 1 (0x2028f2c): the PC's bt_state1 with the DS runner; the picker
// (0x2028a3c) is the PC's bt_picker to the letter. The Master of Knifing
// block at its end (0x213ad48 + 4) is not here.
// ----------------------------------------------------------------------------
static void dst_state1(void)
{
    if (BT_IGNORE == 0) {
        bt_picker();
        dst_runner();
    } else if (BT_IGNORE == 1) {
        dst_runner();
    }
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1F);
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 0x40);
    entity_check_visual_range(4000);
    if (BT_DELAY != 0) BT_DELAY = (short)(BT_DELAY - 1);
    if (BT_TRAIL == 0) BT_COUNT = 0;
    else BT_COUNT = (short)(BT_COUNT + 1);
}

// ----------------------------------------------------------------------------
// The set-up (0x2029128; PC bt_state0). DS: move 0 (+0xa1 = 0xff first), the
// shadow 0xa41 (the PC: 0x9c4), the scale 0xd48 (the PC: 0x1b33), health
// 0xcc and the rest the PC's. (0x20558c0(9) loads the model's moves and
// 0x20267cc sets a young's list entry aside - ours: the moves are read by
// RebirthEnemy.cpp, the young made when they come out.) Ours also has sound
// 1 read for the walk.
// ----------------------------------------------------------------------------
static void dst_init(void)
{
    *dst_x() = DstExtra();
    BT_STATE = 1;
    BT_IGNORE = 0;
    BT_BEHAVIOR = 0;
    BT_SUBSTATE = 0;
    eu(ENTITY, 0x1c) = 0;
    euw(ENTITY, 0xc4) = 0;
    BT_HITSTATE = 0;
    BT_ANIM_FRAME = 0;
    BT_TIMING = 0;
    BT_BLEND = 0;
    BT_ANIM_ID = 0xff;

    ResetJointTransforms();             // ours, as bt_state0
    dst_anim(0);
    dst_step(0, 0x400);

    g_svecScratch.z = 0;
    g_svecScratch.y = 0;
    g_svecScratch.x = 0;
    g_animFrameIdSave = 0x404040;
    FUN_004565f0(&g_svecScratch, (SVECTOR*)&ENTITY->pushVelocity, 0xa41, 0xa41);     // 0x2091624 + 0x2091514

    rand();                             // the DS steps its generator once and keeps nothing
    ew(ENTITY, 0x88) = 0xcc;
    ENTITY->Sca_info = (unsigned int)(uintptr_t)bt_sca_info_idle;
    BT_TILT = 0xd48;
    BT_DELAY = 0;
    BT_SPLAT = 0;
    BT_COUNT = 0;
    BT_CFLAG = 0;
    BT_WEBIDX = 0;
    BT_COOLDOWN = 0x2d;
    RebirthEnemy_SoundLoad(1);
}

// ----------------------------------------------------------------------------
// dst_update - 0x2029038 (PC black_tiger_update). The state call and the
// collisions (every state, as the PC's), the switch zone and, DS only, the
// parts hidden (0x2026254) every update (and 0x2025f28 while parts bit
// 0x8000 is set: not ported). The gate is ours (g_message_flags & 4) where
// the DS's is 0x205587c. Kept from ours: the ground shadow
// (entity_add_fade_sprite - the DS engine draws its own) and the young run
// and drawn from here every update (the DS's are list entries of their own).
// ----------------------------------------------------------------------------
static void dst_update(void)
{
    static void (*const table[4])(void) = {         // 0x211c4b8 (entry 4 is 0)
        dst_init, dst_state1, dst_state2, dst_state3
    };
    if ((g_message_flags & 4) != 0) {
        const unsigned char state = BT_STATE;
        if (state < 4) table[state]();
        SetEntityScaHitData(ENTITY);
        euw(ENTITY, 0x170) = (unsigned short)ResolveEntityScaCollision((Entity*)&g_playerEntity, ENTITY);
        HandleEnemyPlayerCollisions();
        euw(ENTITY, 0x176) = (unsigned short)check_room_collision(
            (VECTOR*)((char*)ENTITY + 0x34), *(short*)(*(int*)((char*)ENTITY + 4) + 10));
    }
    eub(ENTITY, 0x03) = (unsigned char)is_entity_in_switch_zone(
        (VECTOR*)((char*)ENTITY + 0x34), g_CurrentRdtDataTypePtr);
    dst_hide_parts();
    if (eub(ENTITY, 0x03) != 0) {
        entity_add_fade_sprite((VECTOR*)((char*)ENTITY + 0x34),
            (short*)((char*)ENTITY + 0xE4), 0, euw(ENTITY, 0x74));
    }
    if (DST_YOUNG != 0) RebirthSpider_Young(DST_YOUNG);
}
