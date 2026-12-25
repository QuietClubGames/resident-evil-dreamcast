// ============================================================================
// RebirthZombie1.inc - REBIRTH MODE: Deadly Silence's zombie, part 1 (DS
// 0x2018090-0x2019c18): its effect helpers, the death's tail and the six
// hit reactions. Included at the end of Zombie.cpp; every routine here is the
// DS twin of the PC routine of the same name, entered while DSZ is true.
// Research/DS_Rebirth/zombie_diff_1.md lists each difference with the DS code.
//
// DS node numbers below are the DS model's node list (dsz_node turns one
// into our joint): 9 the head (part 2), 3 a shin (part 10), 10 / 11 one arm
// (parts 3 / 4), 13 / 14 the other (parts 6 / 7), 0 the zombie itself.
// ============================================================================
#include <math.h>

// The matrix a DS node's place is taken from (0x209fbf0 -> 0x27e009c): the
// joint's world matrix, the zombie's own for node 0 (as the PC's vomit
// billboard in short_push_back).
static void* dsz_node_matrix(int node)
{
    if (s_dszNodePart[node & 15] < 0) return (void*)&ENTITY->scaMatrixData.localMatrix;
    return (void*)&dsz_node(node)->world;
}

// The DS copies the four words at 0x27e0090 into its place scratch
// (0x27e0054) before a spray: the PC's copy of *(g_deadMoveValue + 0x14)
// into g_playerPosScratch (explode_leg_and_drop).
static void dsz_spawn_offset(void)
{
    const int* spawn = (const int*)((char*)g_deadMoveValue + 0x14);
    g_playerPosScratch.x   = spawn[0];
    g_playerPosScratch.y   = spawn[1];
    g_playerPosScratch.z   = spawn[2];
    g_playerPosScratch.pad = spawn[3];
}

// ---- the zombie's sounds (0x20189a4, 0x2018bd4, 0x2018a98) -------------------
// The DS zombie plays a slot (0..10) of the room's zombie sound table
// (0x2137310), numbers of its enemy sound archive. Slots 0-3 and 6-8 are the
// PC's sounds again (archive 1-4, 5-7; a second copy 12-18 in the rooms of
// 0x2123660), so those stay the PC's. In Rebirth each zombie has one of
// twelve voice sets for slots 4, 5 and 9 (+0x194, table 0x212c900); slot 10
// (the PC has none) is archive 10 / 21; and the step (slot 1) is archive 13
// (a naked zombie) or 19 in the rooms of 0x2123660, 0xce in room 0x203 and
// 0x29 in room 0x1405. Those are read from the disc at the zombie's set-up
// (RebirthEnemy_SoundLoad); one that is not there plays the PC's.
static const unsigned char dsz_voice_tbl[12][3] = {             // 0x212c900: slots 4, 5, 9
    { 30, 31, 29 }, { 32, 33, 34 }, { 35, 36, 37 }, { 38, 39, 40 }, { 42, 43, 44 }, { 45, 46, 47 },
    { 48, 49, 50 }, { 51, 52, 53 }, { 54, 55, 56 }, { 57, 58, 59 }, { 60, 61, 62 }, { 63, 64, 65 },
};

// 0x20b6b5c: the room is one of the second sound bank's (0x2123660, a bit a
// room for each stage).
static bool dsz_second_bank(void)
{
    static const unsigned int rooms[7] = { 0x40, 0xc000000, 0x2200, 0x2000, 0x1228, 0x40, 0xc000000 };
    return g_stageId < 7 && ((rooms[g_stageId] >> (g_roomId & 31)) & 1) != 0;
}

// 0x2018a98: the voice set of the zombie in ENTITY, from its kind, its
// behaviour (as the room gave it - the set-up asks before it rewrites the
// fast kinds) and the room.
static int dsz_voice_set(void)
{
    const int b = ENTITY->behavior_flags & 0xf;
    const unsigned short room = *(unsigned short*)&g_stageId;
    int v = 0x4a;
    if (b == 5 || room == 0x500) v = 0x51;
    else if (room == 0x603 || room == 0xa03) v = 0x4c;
    else if (b == 0xe || room == 0x1405) v = 0x4d;
    else if (ENTITY->id == 0) {
        if (b == 4 || b == 8) v = 0x50;
        if (b == 2 || b == 3) v = 0x4b;
        if (dsz_second_bank()) v = 0x55;
    } else if (ENTITY->id == 1) {
        v = dsz_second_bank() ? 0x52 : 0x4a;
    } else if (ENTITY->id == 0x11) {
        v = 0x53;
        if (b == 4 || b == 8) v = 0x54;
        if (b == 2 || b == 3) v = 0x4b;
        if (dsz_second_bank()) v = 0x55;
    } else if (ENTITY->id == 0x16) {
        v = 0x4f;
    }
    return v - 0x4a;
}

// The step's archive number where it is not the PC's step, else 0.
static int dsz_step_sound(void)
{
    const unsigned short room = *(unsigned short*)&g_stageId;
    if (room == 0x203) return 0xce;
    if (room == 0x1405) return 0x29;
    if (dsz_second_bank()) return ENTITY->id == 1 ? 0xd : 0x13;
    return 0;
}

// 0x2018bd4, at the set-up: the zombie's voice set, and its sounds made ready.
// The voices take the PC moans' place: slots 4, 5 and 9 of the zombie's
// sound group are never played by a DS zombie (dsz_snd plays the DS's), so
// their PC banks (ze_tomo* - 70-95 KB each, the DS's 30-60) are freed first
// and the DS's read into the room that leaves, keeping 400 KB spare for the
// room's textures. A voice that still does not fit stays silent.
extern void destroySndBank(int bank);
static void dsz_voice_setup(void)
{
    DSZ_VOICE = (unsigned char)dsz_voice_set();
    static const unsigned char pcSlots[3] = { 4, 5, 9 };
    const int group = (ENTITY->pad_160[1] & 0x70) >> 4;
    for (int k = 0; k < 3; k++) {
        const int record = pcSlots[k] + group * 10;
        if (record < 48 && g_emSndBanks[record * 2] != 0) {
            destroySndBank(g_emSndBanks[record * 2]);
            g_emSndBanks[record * 2] = 0;
        }
    }
    for (int k = 0; k < 3; k++) RebirthEnemy_SoundLoadAt(dsz_voice_tbl[DSZ_VOICE][k], 400 * 1024);
    RebirthEnemy_SoundLoad(dsz_second_bank() ? 21 : 10);
    if (dsz_step_sound() != 0) RebirthEnemy_SoundLoad(dsz_step_sound());
}

// 0x20189a4: one of the zombie's sounds.
static void dsz_snd(int n)
{
    int se = 0;
    if (n == 4) se = dsz_voice_tbl[DSZ_VOICE % 12][0];   // (4, 5 and 9 have no PC bank left: dsz_voice_setup)
    else if (n == 5) se = dsz_voice_tbl[DSZ_VOICE % 12][1];
    else if (n == 9) se = dsz_voice_tbl[DSZ_VOICE % 12][2];
    else if (n == 10) se = dsz_second_bank() ? 21 : 10;
    if (se != 0 && RebirthEnemy_Sound(se)) return;
    Snd_em(n);
}

// The footstep (slot 1).
static void dsz_footstep(void)
{
    const int se = dsz_step_sound();
    if (se != 0 && RebirthEnemy_Sound(se)) return;
    Snd_em(1);
}

// 0x2018708: the blood spray at a node - the offset scratch, the node's
// matrix, and six billboards (type, group, yaw): (3,0,0) (4,0,0x800)
// (4,1,0x5e8) (4,2,0x9f4) (4,4,0xb84) (4,2,0xdb8). (0x20182bc ors the blood
// colour into the group; ours does that inside Effect_CreateBillboard.)
static void dsz_blood_spray(int node)
{
    dsz_spawn_offset();
    void* const m = dsz_node_matrix(node);
    Effect_CreateBillboard(3, 0, 0,     m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 0, 0x800, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 1, 0x5e8, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 2, 0x9f4, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 4, 0xb84, m, &g_playerPosScratch, 0);
    Effect_CreateBillboard(4, 2, 0xdb8, m, &g_playerPosScratch, 0);
}

// 0x2018db8(e, node, n): billboard type 0 at a node, the offset whatever the
// caller left in the place scratch (g_playerPosScratch). The DS hands its
// third argument to 0x20182bc as the billboard's GROUP (the yaw is 0), so
// the second argument here is the group; every caller passes 0.
static void dsz_billboard_at_node(int node, int group)
{
    Effect_CreateBillboard(0, (unsigned char)(group & 7), 0, dsz_node_matrix(node), &g_playerPosScratch, 0);
}

// ---- the head thrown off -----------------------------------------------------
// The DS (0x20184bc, from the grab's stomp on a lying zombie, c8) hides the
// zombie's head (parts bit 1) and throws a head object of its own model
// (449-452 by kind) from node 9's place: across at (table 0x211c008) and up
// at (0x211c018) the speeds the stomp's direction picks (+4 for Jill and
// Rebecca, 0x2144c04 + 9), along the zombie's facing + 0x650. The object
// (kind 1, its states 0x211be10) flies with gravity 0x23 an update
// (0x2013e28), bounces once at 0x96 (0x2013d90), then slides, losing 4 of
// each speed an update (0x2013c74), and goes 0x19 updates after landing;
// it spins 0x80 / 0x100 (of 0x10000) an update about x / y and turns off
// walls (0x2013a00). Each landing, the slide's 0xf-th update and its end
// make blood at it (0x2013b1c) and sound 7 / 0x12 (0x2013c48: the zombie
// sounds' slot 8). Ours flies the zombie's own head joint loose, as the PC
// flies its head, and hides it when the DS's object would go.
static int dsz_sin(int a);
static int dsz_cos(int a);
static const short dsz_head_across[8] = { 0, 0, 0, 270, 0, 0, 180, 250 };   // 0x211c008
static const short dsz_head_up[8]     = { 0, 0, 0, 220, 0, 0, 300, 250 };   // 0x211c018
static JointStruct* dsz_head_joint(void) { return &ENTITY->jointsStructs[s_dszNodePart[9]]; }

static void dsz_head_fx(void)              // 0x2013b1c + 0x2013c48
{
    dsz_spawn_offset();
    Effect_CreateBillboard(0, 0, 0, (void*)&dsz_head_joint()->world, &g_playerPosScratch, 0);
    dsz_snd(8);
}

static void dsz_head_throw(void)           // 0x20184bc
{
    DszExtra* const x = dsz_x();
    JointStruct* const h = dsz_head_joint();
    // loose: rotate_entity leaves a joint with 0x40 and without 2 where it is
    h->flags = (unsigned char)((h->flags & 0xF5) | 0x40);
    const int women = (g_playerEntity.id == 1 || g_playerEntity.id == 3) ? 4 : 0;
    const int i = (ENTITY->attacking_direction & 3) + women;
    const int a = ENTITY->angle + 0x650;
    x->headVx = (short)((dsz_head_across[i] * dsz_cos(a)) / 0x1000);
    x->headVz = (short)((-dsz_head_across[i] * dsz_sin(a)) / 0x1000);
    x->headVy = dsz_head_up[i];
    x->headPhase = 1;
    x->headWall = 0;
    x->headTimer = 0;
}

// 0x1ffb948(place, offset, 3): the PC's room_collision_check_0047da50 with a
// margin of 3 round each wall record (the PC's passes 0) - nonzero when the
// place plus the offset is inside a wall.
extern unsigned short boundary_classify_flags(SVECTOR* offset, RDT_Boundary* rec, unsigned int radius);
static int dsz_head_wall(int* place, short ox, short oz)
{
    if (g_RdtPointer == NULL || g_RdtPointer->boundaries == NULL) return 0;
    RDT_BoundaryHeader* hdr = (RDT_BoundaryHeader*)g_RdtPointer->boundaries;
    SVECTOR off = { ox, 0, oz, 0 };
    const short cell = (short)ChkOutsideCell((VECTOR*)place, &off, hdr->cellX, hdr->cellZ);
    g_playerPosScratch = *(VECTOR*)place;
    unsigned short bits = 0;
    for (RDT_Boundary* rec = hdr->group[cell]; rec < hdr->group[cell + 1]; rec++) {
        const unsigned short f = boundary_classify_flags(&off, rec, 3);
        if (f == 0xffff) continue;
        if ((f & 0x300) == 0x300) return 1;
        bits |= (unsigned short)(f & 0x300);
    }
    return bits;
}

// 0x2013a00: in a wall, the sound and blood (not again for 0x14 updates);
// then the place tried with x turned back - still in, z turns round - and
// with z turned back - still in, x turns round (both tried with the speeds
// as they were); then the spin.
static void dsz_head_walls(void)
{
    DszExtra* const x = dsz_x();
    JointStruct* const h = dsz_head_joint();
    int* const t = h->world.t;
    if (dsz_head_wall(t, 0, 0) != 0) {
        if (x->headWall == 0) { dsz_head_fx(); x->headWall = 0x14; }
        const short vx = x->headVx, vz = x->headVz;
        if (dsz_head_wall(t, (short)-vx, vz) != 0) x->headVz = (short)-x->headVz;
        if (dsz_head_wall(t, vx, (short)-vz) != 0) x->headVx = (short)-x->headVx;
    }
    SVECTOR spin = { 8, 16, 0, 0 };            // 0x80 / 0x100 of 0x10000 a turn
    RotMatrix(&spin, &g_matrixScratch);
    MulMatrix(&h->world, &g_matrixScratch);
    if (x->headWall != 0) x->headWall--;
}

// The object's update, once each zombie update.
static void dsz_head_step(void)
{
    DszExtra* const x = dsz_x();
    if (x->headPhase == 0) return;
    int* const t = dsz_head_joint()->world.t;
    if (x->headPhase <= 2) {                   // 0x2013e28 / 0x2013d90
        t[1] -= x->headVy;
        x->headVy = (short)(x->headVy - 0x23);
        t[0] += x->headVx;
        t[2] += x->headVz;
        dsz_head_walls();
        if (t[1] > 0) {
            t[1] = 0;
            if (x->headPhase == 1) { x->headPhase = 2; x->headVy = 0x96; x->headWall = 0; }
            else { x->headPhase = 3; x->headTimer = 0; }
            dsz_head_fx();
        }
        return;
    }
    t[0] += x->headVx;                         // 0x2013c74
    t[2] += x->headVz;
    if (x->headVx < 0) { x->headVx = (short)(x->headVx + 4); if (x->headVx > 0) x->headVx = 0; }
    else { x->headVx = (short)(x->headVx - 4); if (x->headVx < 0) x->headVx = 0; }
    if (x->headVz < 0) { x->headVz = (short)(x->headVz + 4); if (x->headVz > 0) x->headVz = 0; }
    else { x->headVz = (short)(x->headVz - 4); if (x->headVz < 0) x->headVz = 0; }
    dsz_head_walls();
    x->headTimer++;
    if (x->headTimer == 0xf) {
        dsz_head_fx();
    } else if (x->headTimer == 0x19) {
        dsz_head_fx();
        x->headPhase = 0;                      // 0x2014c0c: the object goes; the parts word hides the head
    }
}

// The DS's sine, 4096 = 1 (as RebirthEnemy.cpp's).
static int dsz_sin(int a) { return (int)lrintf(sinf((float)(a & 0xfff) * (6.2831853f / 4096.0f)) * 4096.0f); }
static int dsz_cos(int a) { return dsz_sin(a + 0x400); }

// 0x1ffd504, the DS's add-speed: (move_speed_current, 0, 0) turned by the
// facing plus the offset (0x1ff84ac: cos, sin, -sin, cos of the DS's own
// table - exactly 4096 on an axis) and each product divided by 0x1000
// toward zero (0x1ff834c), kept in `speed` and added to the place. The PC's
// Add_speedXZ comes out one short on an axis (its table, its shifts): 14 a
// frame where the DS zombie running moves 15 (seen on both, 17 Nov).
static void dsz_add_speed(int angleOffset)
{
    const int a = ENTITY->angle + angleOffset;
    const int v = (short)ENTITY->move_speed_current;
    ENTITY->speed.x = (short)((dsz_cos(a) * v) / 0x1000);
    ENTITY->speed.y = 0;
    ENTITY->speed.z = (short)((-dsz_sin(a) * v) / 0x1000);
    ENTITY->scaMatrixData.localMatrix.t[0] += ENTITY->speed.x;
    ENTITY->scaMatrixData.localMatrix.t[1] += ENTITY->speed.y;
    ENTITY->scaMatrixData.localMatrix.t[2] += ENTITY->speed.z;
}

// 0x2018e68: the zombie put at the player's place, then moved `dist` along
// (its own angle + 0x800) - so it stands `dist` from the player, facing them.
// The DS: the vector (dist, 0, 0) in 20.12 through MTX_RotY33 of the angle
// -(angle + 0x800) (an angle of exactly 0x800 is made 0x801 first, which
// keeps the table index under 0x1000), giving (d cos t, 0, d sin t) with
// t = angle + 0x800; then x += v.x / 4096, y -= v.y / 4096, z -= v.z / 4096
// in floats. So x + d cos t, z - d sin t: the same (cos, -sin) our
// Add_speedXZ walks along, and DS places are ours unit for unit - no axis
// turned. The DS recording agrees on the direction (traces/zombie/
// ds_grab1_jill.txt: the zombie lands on the far side of its facing, 337
// degrees from the player with its angle at 157); the exact distance on the
// first update still needs the running check against ours.
static void dsz_place_from_player(int dist)
{
    const int px = g_playerEntity.scaMatrixData.localMatrix.t[0];
    const int py = g_playerEntity.scaMatrixData.localMatrix.t[1];
    const int pz = g_playerEntity.scaMatrixData.localMatrix.t[2];
    if (ENTITY->angle == 0x800) ENTITY->angle = 0x801;
    const int t = ENTITY->angle + 0x800;
    const long long d = (long long)dist << 12;
    const int vx = (int)((d * dsz_cos(t)) >> 12);
    const int vz = (int)((d * dsz_sin(t)) >> 12);
    ENTITY->scaMatrixData.localMatrix.t[0] = (int)((float)px + (float)vx / 4096.0f);
    ENTITY->scaMatrixData.localMatrix.t[1] = py;
    ENTITY->scaMatrixData.localMatrix.t[2] = (int)((float)pz - (float)vz / 4096.0f);
}

// The update's (0x201d830, with 0x2018e0c): every update, each bit of the
// parts word hides its node - bit 1 node 9, 2 node 3, 0x10 node 10, 0x20
// node 11, 0x40 node 13, 0x80 node 14. The DS hides by a 1/4096 scale, which
// the nodes below inherit; ours clears the drawn bit of the part and of the
// parts below it (the zombie's limbs are chains: 3-4-5 and 6-7-8 the arms,
// 9-10-11 and 12-13-14 the legs, 2 the head).
static void dsz_hide_parts(void)
{
    static const struct { unsigned short bit; unsigned char node; } table[6] = {
        { 0x01, 9 }, { 0x02, 3 }, { 0x10, 10 }, { 0x20, 11 }, { 0x40, 13 }, { 0x80, 14 }
    };
    static const unsigned char chainEnd[15] = { 0, 1, 2, 5, 5, 5, 8, 8, 8, 11, 11, 11, 14, 14, 14 };
    const unsigned short parts = DSZ_PARTS;
    if (parts == 0) return;
    for (int k = 0; k < 6; k++) {
        if ((parts & table[k].bit) == 0) continue;
        if (k == 0 && dsz_x()->headPhase != 0) continue;   // the head still flying (dsz_head_step)
        const int part = s_dszNodePart[table[k].node];
        for (int p = part; p <= chainEnd[part] && p < ENTITY->jointCount; p++)
            ENTITY->jointsStructs[p].flags &= 0xFE;
    }
}

// ----------------------------------------------------------------------------
// dsz_dead_animation - DS 0x201923c (PC zombie_dead_animation).
// - the fall is stepped with its root motion (0x20188dc, flags 5); its end
//   sets action_state 2
// - "head gone" is the parts word, not the head joint's flags
// - getting back up also needs behavior_step bit 0x10 clear (set when the
//   zombie was blown apart or killed by the grab's counter)
// - health becomes -1 only when it was not already below 0
// - the corpse's shadow grows by 10 a frame, not 6
// ----------------------------------------------------------------------------
static void dsz_dead_animation(void)
{
    SVECTOR bodyEndFront = { 800, 0, 0, 0 };
    SVECTOR bodyEndBack  = { -800, 0, 0, 0 };

    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->death_timer = 70;
        ENTITY->blend_counter = 3;
        ENTITY->hit_state = 1;
        if ((ENTITY->behavior_step & 1) == 0 && (DSZ_PARTS & 1) == 0) {
            dsz_snd(5);
        }
        break;                              // to the step below
    case 1:
        break;                              // to the step below

    case 2: {
        short savedAngle = ENTITY->angle;
        VECTOR savedPos;
        savedPos.x   = ENTITY->scaMatrixData.localMatrix.t[0];
        savedPos.y   = ENTITY->scaMatrixData.localMatrix.t[1];
        savedPos.z   = ENTITY->scaMatrixData.localMatrix.t[2];
        savedPos.pad = *(int*)((char*)ENTITY + 0x40);

        g_playerDisplacement = check_room_collision_two_point(&bodyEndBack, &bodyEndFront);

        ENTITY->scaMatrixData.localMatrix.t[0] = savedPos.x;
        ENTITY->scaMatrixData.localMatrix.t[1] = savedPos.y;
        ENTITY->scaMatrixData.localMatrix.t[2] = savedPos.z;
        *(int*)((char*)ENTITY + 0x40) = savedPos.pad;
        ENTITY->angle = savedAngle;

        // (The DS also asks that Master of Knifing is off; it always is here.)
        if ((ENTITY->behavior_flags & 0x40) == 0
            && ENTITY->behavior_flags != 0x04
            && *(unsigned short*)&g_stageId != (STAGE_MANSION_2F | (ROOM_DINING_ROOM_2F << 8))
            && (DSZ_PARTS & 1) == 0
            && (ENTITY->behavior_step & 0x10) == 0
            && ENTITY->animationId == 8
            && g_playerDisplacement == 0
            && (g_RandSeed & 3) == 0
            && (g_main_state_flags & MSF_INTENSITY_RAMP) == 0)
        {
            ENTITY->behavior_flags = (unsigned char)(((g_RandSeed & 3) == 0) + 2);   // 3
            ENTITY->health = 1;
            ENTITY->state = ZOMBIE_STATE_IDLE;
            ENTITY->ignore_player_flag = 0;
            ENTITY->action_behavior = 0;
            ENTITY->action_state = 0;
            ENTITY->hit_state = 0;
            ENTITY->scaMatrixData.localMatrix.t[1] = 1;
            ENTITY->behavior_step &= 0xFB;
            ENTITY->status_flags &= 0x1F;
            return;
        }

        if (ENTITY->health >= 0) {
            ENTITY->health = -1;
        }
        // DS: 0x2091604(shadow, 0x18) where the PC colours the shadow, then
        // 0x20555b4(e) (DS only, no twin).
        BillboardSetColor(&ENTITY->pushVelocity, 1, 2, 0x00ffff50);
        BillboardAdjSize(&ENTITY->pushVelocity, -100, -100);
        Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);    // 0x20b3864
        ENTITY->action_state = 3;
        ENTITY->status_flags |= 0x0E;
        // fall through
    }
    case 3:
        ENTITY->move_speed_current = 0;
        BillboardAdjSize(&ENTITY->pushVelocity, 10, 10);
        ENTITY->death_timer--;
        if (ENTITY->death_timer != 0) {
            return;
        }
        ENTITY->action_state = 4;
        return;

    case 4:
        ENTITY->move_speed_current = 0;
        if ((ENTITY->behavior_flags & 0x40) != 0) {
            Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
            ENTITY->action_behavior = 0;
            ENTITY->action_state = 0;
        }
        return;

    default:
        return;
    }

    if (dsz_root(0, 0x400, 5) != 0) {
        ENTITY->action_state = 2;
    }
}

// ----------------------------------------------------------------------------
// dsz_benddown_and_standup - DS 0x20194dc (PC benddown_and_standup).
// - animation 13 is DS move 0xf, started at its frame 25
// - no zombie_check_special_weapon
// ----------------------------------------------------------------------------
static void dsz_benddown_and_standup(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->animationId = 0x0D;
        dsz_move(0xf);
        dsz_frame(0x19);
    } else if (ENTITY->action_state != 1) {
        return;
    }

    if (dsz_joint(0, 0x400) != 0) {
        ENTITY->state              = ZOMBIE_STATE_IDLE;
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior    = 3;
        ENTITY->action_state       = 0;
        ENTITY->behavior_flags = 0;
        if (*(unsigned short*)&g_stageId == (STAGE_LABORATORY | (ROOM_LAB_B3_O_PASSAGE << 8))) {
            ENTITY->behavior_flags = 4;
        }
        ENTITY->hit_state = 0;
    }
}

// ----------------------------------------------------------------------------
// dsz_long_push_back - DS 0x20195a0 (PC long_push_back).
// - animation 7 is DS move 6, with a blend of 3; the counter starts at 12 but
//   the move's own position is not moved
// - the wait after it is (rand & 7) + 0x10 updates
// - no zombie_check_special_weapon
// ----------------------------------------------------------------------------
static void dsz_long_push_back(void)
{
    const unsigned char st = ENTITY->action_state;

    if (st == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0x0C;
        ENTITY->timing_control = 1;
        ENTITY->hit_state = 1;
        ENTITY->move_speed_current = 0x1E;
        ENTITY->animationId = 7;
        dsz_move(6);
        ENTITY->blend_counter = 3;
    } else if (st != 1) {
        if (st == 2) {
            const short ticks = (short)ENTITY->action_ticks_counter;
            ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
            if (ticks == 0) {
                ENTITY->state              = ZOMBIE_STATE_IDLE;
                ENTITY->ignore_player_flag = 0;
                ENTITY->action_behavior    = 2;
                ENTITY->action_state       = 2;
                ENTITY->player_pos_x = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
                ENTITY->player_pos_z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
                ENTITY->hit_state = 0;
            }
        }
        dsz_add_speed(0x800);
        return;
    }

    if (dsz_joint(0, 0x400) == 0) {
        if (dsz_at(0x14)) {
            ENTITY->hit_state = 0;
        }
    } else {
        ENTITY->action_state = 2;
        ENTITY->action_ticks_counter = (unsigned short)((g_RandSeed & 7) + 0x10);
        ENTITY->move_speed_current = 15;
    }

    dsz_add_speed(0x800);
}

// ----------------------------------------------------------------------------
// dsz_push_and_drop - DS 0x20196c0 (PC push_and_drop).
// - animation 15 is DS move 0xc
// - no zombie_check_special_weapon
// ----------------------------------------------------------------------------
static void dsz_push_and_drop(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->animationId = 15;
        dsz_move(0xc);
        if (ENTITY->internal_timer == 0) {
            dsz_snd(9);
            ENTITY->internal_timer = 150;
        }
    }

    if (dsz_joint(0, 0x400) != 0) {
        ENTITY->state              = ZOMBIE_STATE_IDLE;
        ENTITY->ignore_player_flag = 0;
        ENTITY->action_behavior    = 1;
        ENTITY->action_state       = 0;
        ENTITY->player_pos_x = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
        ENTITY->player_pos_z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
        ENTITY->hit_state = 0;
        if ((ENTITY->collisionFlags & 8) == 0
            && (ENTITY->behavior_flags & 0x20) == 0
            && (ENTITY->behavior_flags & 0x0F) == 3) {
            ENTITY->behavior_flags = 2;
        }
    }
}

// ----------------------------------------------------------------------------
// dsz_explode_leg_and_drop - DS 0x2019798 (PC explode_leg_and_drop).
// - animation 8 is DS move 7, looped (mode 1) until its end
// - the legs go by the parts word (bit 2), not the joints' effect set-up
// - billboards at DS nodes 11 and 14, then the six-piece spray at node 11.
//   (Those two numbers are the PC's joints 10 and 13 plus one - the DS's
//   "objNN" names - but 0x209fbf0 takes node numbers, where 11 and 14 are
//   the forearms. Kept as the code has it; to be looked at on the DS running.)
// - the fall's sounds at frames 0x12 (footstep) and 0x28, with no timing test
// - no floor probe: it crawls on when its health is not below 0
// - the corpse's shadow grows by 10 a frame, not 6
// ----------------------------------------------------------------------------
static void dsz_explode_leg_and_drop(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->death_timer = 70;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->move_speed_current = 0x14;
        ENTITY->animationId = 8;
        dsz_move(7);
        DSZ_PARTS |= 2;

        dsz_spawn_offset();
        dsz_billboard_at_node(0xb, 0);
        dsz_billboard_at_node(0xe, 0);
        // (The DS works out node 0's place here and does not use it.)
        dsz_blood_spray(0xb);
        dsz_snd(6);

        if (ENTITY->internal_timer == 0) {
            dsz_snd(9);
            ENTITY->internal_timer = 150;
        }
        if (ENTITY->health < 0) {
            ENTITY->health = 1;
        }
        ENTITY->scaMatrixData.localMatrix.t[1] = 1;
        break;                              // to the step below
    case 1:
        break;                              // to the step below

    case 2: {
        ENTITY->status_flags |= 0x0E;
        g_playerDisplacement = 0;           // no probe on the DS

        if (ENTITY->behavior_flags != 4
            && *(unsigned short*)&g_stageId != (STAGE_MANSION_2F | (ROOM_DINING_ROOM_2F << 8))
            && ENTITY->health >= 0)
        {
            ENTITY->behavior_flags = (unsigned char)(((g_RandSeed & 3) == 0) + 2);
            ENTITY->state              = ZOMBIE_STATE_IDLE;
            ENTITY->ignore_player_flag = 0;
            ENTITY->action_behavior    = 0;
            ENTITY->action_state       = 0;
            ENTITY->hit_state = 0;
            ENTITY->player_pos_x = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
            ENTITY->player_pos_z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
            ENTITY->status_flags &= 0xF1;
            return;
        }

        if (ENTITY->health >= 0) {
            ENTITY->health = -1;
        }
        // DS: 0x2091604(shadow, 0x18), then 0x20555b4(e) (DS only, no twin).
        BillboardSetColor(&ENTITY->pushVelocity, 1, 2, 0x00ffff50);
        BillboardAdjSize(&ENTITY->pushVelocity, -100, -100);
        Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);    // 0x20b3864
        ENTITY->action_state = 3;
        ENTITY->status_flags |= 0x0E;
        ENTITY->move_speed_current = 0;
        // fall through
    }
    case 3:
        BillboardAdjSize(&ENTITY->pushVelocity, 10, 10);
        ENTITY->death_timer--;
        if (ENTITY->death_timer == 0) {
            ENTITY->action_state = 4;
        }
        dsz_add_speed(0);
        return;

    default:
        dsz_add_speed(0);
        return;
    }

    if (dsz_joint(1, 0x400) != 0) {
        ENTITY->action_state = 2;
    }
    if (dsz_at(0x12)) dsz_footstep();
    if (dsz_at(0x28)) dsz_snd(0);
    dsz_add_speed(0);
}

// ----------------------------------------------------------------------------
// dsz_push_and_stagger - DS 0x2019ac4 (PC push_and_stagger).
// - animation 7 is DS move 6, animation 6 is DS move 5 (set every update, as
//   the animation number is)
// - no zombie_check_special_weapon
// ----------------------------------------------------------------------------
static void dsz_push_and_stagger(void)
{
    unsigned short speedArg;
    if (ENTITY->action_behavior == 2) {
        ENTITY->animationId = 7;
        dsz_move(6);
        speedArg = 0x800;
    } else {
        ENTITY->animationId = 6;
        dsz_move(5);
        speedArg = 0;
    }
    ENTITY->move_speed_current = 15;

    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;
        ENTITY->animationId = 6;
        dsz_move(5);
        if (ENTITY->internal_timer == 0) {
            dsz_snd(9);
            ENTITY->internal_timer = 150;
        }
    }

    if (dsz_joint(0, 0x400) == 0) {
        if (ENTITY->animation_frame_id < 5)
            ENTITY->move_speed_current = (unsigned short)(ENTITY->move_speed_current + 90);
        if (dsz_at(0x14))
            ENTITY->hit_state = 0;
    } else {
        if ((ENTITY->behavior_flags & 0x0F) == ZOMBIE_BEH_5)
            ENTITY->behavior_flags = 0;
        ENTITY->state              = ZOMBIE_STATE_IDLE;
        ENTITY->ignore_player_flag = 1;
        ENTITY->action_behavior    = 3;
        ENTITY->action_state       = 0;
        ENTITY->player_pos_x = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
        ENTITY->player_pos_z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
        ENTITY->hit_state = 0;
    }

    dsz_add_speed(speedArg);
}

// ----------------------------------------------------------------------------
// dsz_short_push_back - DS 0x2019c18 (PC short_push_back).
// - the animation is chosen at the start only: 4 is DS move 3, 5 is DS move
//   4, always started afresh (the DS forgets its move first: +4 = 0xff)
// - the arm: the parts word (bit 0x10 tested, bit 0x20 set) and the spray at
//   node 11, in place of the PC's joint flags, billboards and tints
// - at the move's end a zombie out of poise (action_speed & 0x80) keeps
//   hit_state 1
// - no zombie_check_special_weapon; instead action_ticks_counter counts down
//   every update and clears hit_state when it was 0
// ----------------------------------------------------------------------------
static void dsz_short_push_back(void)
{
    ENTITY->move_speed_current = 15;

    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        ENTITY->move_speed_current = 0;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 3;

        if ((ENTITY->behavior_flags & ZOMBIE_FLAG_VOMITING) == 0) {
            if (ENTITY->action_behavior == 0) {
                ENTITY->animationId = 4;
                RebirthEnemy_Force(3);      // +4 = 0xff, then 0x205597c(3)
            } else {
                ENTITY->animationId = 5;
                RebirthEnemy_Force(4);
            }
        }

        if ((ENTITY->behavior_flags & ZOMBIE_FLAG_VOMITING) != 0) {
            g_playerPosScratch.x = 100;
            g_playerPosScratch.y = -2620;
            g_playerPosScratch.z = 0;
            dsz_billboard_at_node(0, 0);
        }

        if ((ENTITY->hit_state & 7) == 3
            && ((0x40 >> ((unsigned char)g_RandSeed & 7)) & 1) != 0
            && (DSZ_PARTS & 0x10) == 0)
        {
            DSZ_PARTS |= 0x20;
            dsz_blood_spray(0xb);
        }

        if (ENTITY->internal_timer == 0) {
            dsz_snd(9);
            ENTITY->internal_timer = 150;
        }
    }

    if (dsz_joint(0, 0x400) != 0) {
        ENTITY->action_state++;
        if ((ENTITY->behavior_flags & ZOMBIE_FLAG_VOMITING) == 0) {
            if ((ENTITY->behavior_flags & 0x0F) == ZOMBIE_BEH_5)
                ENTITY->behavior_flags = 0;
            ENTITY->state              = ZOMBIE_STATE_IDLE;
            ENTITY->ignore_player_flag = 1;
            ENTITY->action_behavior    = 3;
            ENTITY->action_state       = 0;
        }
        ENTITY->player_pos_x = (short)g_playerEntity.scaMatrixData.localMatrix.t[0];
        ENTITY->player_pos_z = (short)g_playerEntity.scaMatrixData.localMatrix.t[2];
        ENTITY->hit_state = 0;
        if (((signed char)ENTITY->action_speed & 0x80) != 0) {
            ENTITY->hit_state = 1;
        }
    }

    if ((ENTITY->hit_state & 1) != 0) {
        ENTITY->action_counter++;
        if (ENTITY->action_counter == 2) {
            ENTITY->move_speed = 20;
            ENTITY->turn_speed = 14;
        }
    }

    {
        const short ticks = (short)ENTITY->action_ticks_counter;
        ENTITY->action_ticks_counter = (unsigned short)(ticks - 1);
        if (ticks == 0) {
            ENTITY->hit_state = 0;
        }
    }

    dsz_add_speed(0);
}
