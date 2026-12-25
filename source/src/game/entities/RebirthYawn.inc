// ============================================================================
// RebirthYawn.inc - REBIRTH MODE: Deadly Silence's Yawn (ids 0x0d and 0x12;
// DS 0x2049d68-0x204e9c8, update 0x204e744). Included at the end of Yawn.cpp;
// entered from yawn_update while DSY is true. Research/DS_Rebirth/yawn_diff.md
// has every DS routine against the PC's.
//
// NOT BUILT INTO A DISC AND NOT RUN (17 Nov 2026). Everything below is from
// reading the DS program; nothing has been compared with the DS running.
//
// The DS Yawn is not the PC's body program. The PC animates one 15-joint
// chain with its own animator (yawn_anim_advance) and drags it behind the
// head; the DS:
//   - is SIXTEEN list entries: the head (chain number 1) and fifteen made by
//     its set-up (2..15 used; 0x2053d50), each pointing back at the head;
//   - plays ordinary moves (0x20559cc / 0x2075738, group em0d00 for both
//     ids, numbers 0..11 only) on the head model, of which only nodes 1..5
//     are ever shown (the set-up hides 6..15);
//   - puts entries 2..6 on the model's nodes 2..6 each update, and lets
//     entries 7..15 FOLLOW: each is pulled toward the one before it until it
//     is its link's length away (0x211ccd0), with the room's walls tried;
//   - draws entries 7..15 as nine separate models (em0d01..09 / em1201..09,
//     pack 81-89 / 91-99, table 0x211cdc0 / 0x211cde8) at their own places,
//     shown or hidden by a bit each of the head's word +0x184.
// Ours has one model of 15 parts (the DS head model's nodes obj1..obj15 on
// the PC skeleton), so here: parts 0..4 are posed by the DS move through the
// skeleton, part 5 (node 6, never shown on the DS) is hidden, and parts
// 6..14 are PLACED on entries 7..15 (their world matrices written straight
// from the entry's place and facing, as the PC's own animator writes its
// chain). Those parts still carry the head model's obj7..obj15 meshes - the
// DS's nine tail models are not in our file yet (rebirth_cast.py has to put
// them there); until then the tail is the right shape in the wrong skin.
//
// Entries: ours are the PC's clones of the head in g_EnemiesList[1..14]
// (the PC makes 12; the DS chain needs 14). Chain number k is slot k - 1.
//
// The head's own bytes (DS +0x17c..+0x195) are kept in our entity at the DS
// offset less 0x10 (the PC Yawn's own block, 0x16c..0x185); +0x196..+0x19b
// do not fit and are in s_dsyX.
//   DS     ours
//   +0x17c 0x16c  sway acceleration            +0x18c 0x17c  after a hit / biting
//   +0x17d 0x16d  size (0xff whole)            +0x18d 0x17d  recovery timer
//   +0x17e 0x16e  form: 0 lying, 1 reared      +0x18e 0x17e  waypoint
//   +0x17f 0x16f  bites in a row               +0x18f 0x17f  player nearly dead
//   +0x180 0x170  body takes the walls         +0x190 0x180  a timer (short)
//   +0x181 0x171  dust timer                   +0x192 0x182  wall-stuck count
//   +0x182 0x172  sway (short)                 +0x193 0x183  ... its cooldown
//   +0x184 0x174  tail parts shown (9 bits)    +0x194 0x184  splashes to make
//   +0x186 0x176  death ramp (short)           +0x195 0x185  swallow cooldown
//   +0x188 0x178  the state word kept
// ============================================================================
#include <math.h>

bool g_rebirthYawnHold = false;         // the player is in a DS Yawn's mouth (RebirthYawn_PlayerSwallowed)

static struct {
    unsigned short hitMask;             // +0x196: chain entries hit this update (a spray each)
    unsigned short carry;               // +0x198: how far in front of node 3 the swallowed player is
    unsigned char  fade;                // +0x19a
    unsigned char  moveEnded;           // +0x19b: a move that carries the head ended - the place follows
    unsigned short shown;               // nodes 1..5 shown (bit n), ours for 0x209fba4 / 0x209fbcc
    short          losBlocked;          // 0x27e0020
    unsigned char  playerGone;          // DS player +6 = 0: swallowed whole
} s_dsyX;

#define DSY_CHAIN 15                    // the head and entries 2..15
static inline Entity* dsy_ent(int k) { return &g_EnemiesList[k - 1]; }      // chain number -> entry
static inline int dsy_num(const Entity* e) { return (int)(e - g_EnemiesList) + 1; }

static const short dsy_link[8] = { 1088, 1216, 1216, 1216, 1216, 1216, 1216, 1088 };       // 0x211ccd0
static const unsigned char dsy_bite_window[2][2] = { { 18, 7 }, { 18, 5 } };               // 0x211ccb0
static const short dsy_dust[3][2] = { { 300, 400 }, { 600, 100 }, { 800, 50 } };           // 0x211ccb8
static const short dsy_rear_path[4][2] = { { 6500, 6000 }, { 11500, 19500 }, { 11000, 14000 }, { 11500, 24500 } };   // 0x211cce0
static const short dsy_entry_path[6][2] = {                                                 // 0x211cd18
    { 4500, 24500 }, { 10600, 24500 }, { 10000, 14600 }, { 7500, 12000 }, { 6000, 14500 }, { 3500, 6500 },
};
static const short dsy_flee_path[8][2] = {                                                  // 0x211cd4c
    { 7300, 10000 }, { 12000, 12000 }, { 11000, 15500 }, { 11000, 25000 },
    { 6500, 25000 }, { 2500, 25500 }, { 2500, -27536 }, { 2000, -27536 },
};
static const short dsy_entry_show[2][12] = {                                                // 0x211cd90
    { 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48 },
    { 6, 12, 19, 21, 23, 28, 42, 50, 57, 63, 69, 76 },
};
static short dsy_sca_info[6] = { (short)0x8000, 0, (short)0xf830, 0, 0x07d0, 0x0320 };     // 0x211ccc4

// The DS's sounds 0x94.. where the PC plays 0..: matched by use (the grab's
// frame 10 is 0x97 where the PC plays 3, the swallow's 0x43 is 0x9a / 6).
// GUESS for the ones with no PC twin in the same place.
static void dsy_snd(int ds) { Snd_em((unsigned char)(ds - 0x94)); }

// ---- the model's nodes -----------------------------------------------------
// 0x209fbf0: node n's world place (n = 1..6 are parts 0..5). Ours has the
// world matrices only after the skeleton is walked, so it is walked here.
static void dsy_node(int node, int* out)
{
    Entity* const keep = ENTITY;
    ENTITY = g_EnemiesList;
    EntityComputeJointWorldMatrices(*(unsigned short*)&ENTITY->pad_ca);
    const MATRIX* w = &ENTITY->jointsStructs[node - 1].world;
    out[0] = w->t[0];
    out[1] = w->t[1];
    out[2] = w->t[2];
    ENTITY = keep;
}

// 0x209fba4 / 0x209fbcc: a node of the head model shown / hidden.
static void dsy_show(int node, bool on)
{
    if (node < 1 || node > 15) return;
    JointStruct* j = &g_EnemiesList[0].jointsStructs[node - 1];
    if (on && node <= 5) j->flags |= 1; else if (node <= 5) j->flags &= 0xFE;
}

// 0x204a7b4 / 0x204a7f4: status bits taken off / put on n entries from one.
static void dsy_status_clear(Entity* e, unsigned char bits, int n)
{
    for (int k = dsy_num(e); n > 0 && k <= DSY_CHAIN; n--, k++) dsy_ent(k)->status_flags &= (unsigned char)~bits;
}
static void dsy_status_set(Entity* e, unsigned char bits, int n)
{
    for (int k = dsy_num(e); n > 0 && k <= DSY_CHAIN; n--, k++) dsy_ent(k)->status_flags |= bits;
}

// 0x2049d68: the camera-zone byte (+0xb, our has_enter_switch_zone). The
// first Yawn's is 0 while camera 5 shows.
static void dsy_zone(Entity* e)
{
    if (e->id != 0x12 && g_roomCameraId == 5) { e->has_enter_switch_zone = 0; return; }
    e->has_enter_switch_zone &= 0x80;
    e->has_enter_switch_zone |= (unsigned char)is_entity_in_switch_zone(
        (VECTOR*)e->scaMatrixData.localMatrix.t, g_CurrentRdtDataTypePtr);
}

// 0x2049dd8: the same for entries 2..6, and for the tail parts that show.
static void dsy_zones(Entity* h)
{
    for (int k = 2; k <= 6; k++) dsy_zone(dsy_ent(k));
    for (int i = 0; i < 9; i++) {
        Entity* c = dsy_ent(7 + i);
        if ((euw(h, 0x174) & (1 << i)) == 0) c->has_enter_switch_zone = 0; else dsy_zone(c);
    }
}

// ---- effects ---------------------------------------------------------------
// 0x204a834: a blood spray at chain entry `num`, the offset in the scratch.
static void dsy_spray(int num, int group)
{
    if (num < 2 || num > DSY_CHAIN) return;
    Entity* c = dsy_ent(num);
    VECTOR at;
    at.x = g_playerPosScratch.x + c->scaMatrixData.localMatrix.t[0];
    at.y = g_playerPosScratch.y + c->scaMatrixData.localMatrix.t[1];
    at.z = g_playerPosScratch.z + c->scaMatrixData.localMatrix.t[2];
    Effect_CreateBillboard(0, (unsigned char)group, 0, (void*)g_deadMoveValue, &at, 0);
}

// 0x204a8e0: a splash (type 9, group 0x11) near a random chain entry.
static void dsy_splash(void)
{
    const int who = 1 + (int)((unsigned int)rand() % 0xf);
    VECTOR at;
    at.x = (rand() & 0x3ff) - 0x200;
    at.y = 0;
    at.z = (rand() & 0x3ff) - 0x200;
    Entity* c = dsy_ent(who > DSY_CHAIN ? DSY_CHAIN : who);
    at.x += c->scaMatrixData.localMatrix.t[0];
    at.y += c->scaMatrixData.localMatrix.t[1];
    at.z += c->scaMatrixData.localMatrix.t[2];
    Effect_CreateBillboard(9, 0x11, 0, (void*)g_deadMoveValue, &at, 0x14);
}

// 0x204aa48: rubble where it comes up through the floor.
static void dsy_rubble(int group)
{
    VECTOR at;
    at.x = (rand() & 0x7ff) + 2000;
    at.y = 0;
    at.z = (rand() & 0x7ff) + 0xe74;
    Effect_CreateBillboard(9, (unsigned char)group, 0, (void*)g_deadMoveValue, &at, 0);
}

// 0x204ab6c: dust beside the body (entry 2), the side at random.
static void dsy_dust_puff(int side)
{
    Entity* c = dsy_ent(2);
    VECTOR at;
    at.x = dsy_dust[side][0] + c->scaMatrixData.localMatrix.t[0];
    at.y = 0x32 + c->scaMatrixData.localMatrix.t[1];
    at.z = dsy_dust[side][1] * (1 - (rand() & 2)) + c->scaMatrixData.localMatrix.t[2];
    Effect_CreateBillboard(0, 0x14, 0, (void*)g_deadMoveValue, &at, 0);
}

// 0x204c02c: the dust and stones of the hole it crawls out of / into. The
// places are the DS's (the hole of room 0x210 / 0x710).
static void dsy_hole(Entity* h, int kind)
{
    VECTOR at;
    if (kind == 0) {
        const short t = ew(h, 0x180);
        if (t > -10 && t < 0x49) {
            const int a = rand() % 0x600, b = a / 4;
            at.x = 0x2980 - a;
            at.y = -(rand() % (a / 2 + 0x200));
            at.z = (rand() % (b + 0x280)) - (b + 0x280) / 2 + 0x2c00;
            Effect_CreateBillboard(9, 0x15, 0, (void*)g_deadMoveValue, &at, 0);
        }
        if ((t < -8 || (t > 0x46 && t < 0x5d)) && (t & 1) != 0) {
            const int a = rand() % 0x480, b = a / 4;
            at.x = 0x2a00 - a;
            at.y = -(rand() % (a / 2 + 0x280));
            at.z = (rand() % (b + 0x180)) - (b + 0x180) / 2 + 0x2c00;
            Effect_CreateBillboard(9, 0x11, 0, (void*)g_deadMoveValue, &at, 0);
        }
    } else {
        const int a = rand() % 0x600, b = a / 3;
        at.x = a + 0xf00;
        at.y = -(rand() % (b + 0x400));
        at.z = (rand() % (b + 0x600)) - (b + 0x600) / 2 + 0x5e00;
        Effect_CreateBillboard(9, 0x11, 0, (void*)g_deadMoveValue, &at, 0);
    }
}

// ---- moving ----------------------------------------------------------------
// 0x204a414: another move. A move that carries the head forward (0, 4, 10)
// and ended leaves the Yawn's place where its node 1 got to.
static void dsy_move(Entity* h, int move)
{
    if (s_dsyX.moveEnded == 1) {
        s_dsyX.moveEnded = 0;
        int n[3];
        dsy_node(1, n);
        h->scaMatrixData.localMatrix.t[0] = n[0];
        h->scaMatrixData.localMatrix.t[2] = n[2];
    }
    RebirthEnemy_Force(move);       // 0x20559cc
}

// 0x204a350: the walls at the place; hitting one turns the Yawn 0x2d along it.
static void dsy_wall_turn(Entity* h)
{
    const int ox = h->scaMatrixData.localMatrix.t[0], oz = h->scaMatrixData.localMatrix.t[2];
    g_playerDisplacement = check_room_collision((VECTOR*)h->scaMatrixData.localMatrix.t, *(short*)(h->Sca_info + 10));
    if (g_playerDisplacement == 0) return;
    int dx = h->scaMatrixData.localMatrix.t[0] - ox; if (dx < 0) dx = -dx;
    int dz = h->scaMatrixData.localMatrix.t[2] - oz; if (dz < 0) dz = -dz;
    const bool high = (h->angle & 0x400) != 0;
    if (dx < 1) {
        if (dz > 0) h->angle = (short)(h->angle + (high ? 0x2d : -0x2d));
    } else if (dz < 1 || dx <= dz) {
        h->angle = (short)(h->angle + (high ? -0x2d : 0x2d));
    } else {
        h->angle = (short)(h->angle + (high ? 0x2d : -0x2d));
    }
}

// 0x204a478: one step of the move, with the walls tried at node 1 (the head)
// after the pose: what they push it moves the Yawn. Marks a carrying move's end.
static int dsy_step(unsigned int mode, int blendStep)
{
    Entity* const h = g_EnemiesList;
    const int sx = h->scaMatrixData.localMatrix.t[0], sy = h->scaMatrixData.localMatrix.t[1],
              sz = h->scaMatrixData.localMatrix.t[2];
    int n[3];
    dsy_node(1, n);
    h->position.x = (short)n[0];
    h->position.z = (short)n[2];
    h->position.y = 0;
    const int done = RebirthEnemy_Step(mode, blendStep);
    dsy_node(1, n);
    h->scaMatrixData.localMatrix.t[0] = n[0];
    h->scaMatrixData.localMatrix.t[2] = n[2];
    h->scaMatrixData.localMatrix.t[1] = 0;
    g_playerDisplacement = check_room_collision((VECTOR*)h->scaMatrixData.localMatrix.t, *(short*)(h->Sca_info + 10));
    h->scaMatrixData.localMatrix.t[0] = sx + h->scaMatrixData.localMatrix.t[0] - n[0];
    h->scaMatrixData.localMatrix.t[1] = sy;
    h->scaMatrixData.localMatrix.t[2] = sz + h->scaMatrixData.localMatrix.t[2] - n[2];
    if (done != 0) {
        const int mv = RebirthEnemy_Move();
        if (mv == 0 || mv == 4 || mv == 10) s_dsyX.moveEnded = 1;
    }
    return done;
}

// 0x204a574: the Yawn's speed added along its facing plus `sway`, taken at
// node 1's place (so the head is what meets the walls).
static void dsy_advance(Entity* h, short sway)
{
    const int sx = h->scaMatrixData.localMatrix.t[0], sy = h->scaMatrixData.localMatrix.t[1],
              sz = h->scaMatrixData.localMatrix.t[2];
    int n[3];
    dsy_node(1, n);
    h->scaMatrixData.localMatrix.t[0] = n[0];
    h->scaMatrixData.localMatrix.t[2] = n[2];
    h->scaMatrixData.localMatrix.t[1] = 0;
    h->position.x = (short)n[0];
    h->position.z = (short)n[2];
    h->position.y = 0;
    RebirthEnemy_AddSpeed(sway);        // 0x1ffd504
    dsy_wall_turn(h);
    h->scaMatrixData.localMatrix.t[0] = sx + h->scaMatrixData.localMatrix.t[0] - n[0];
    h->scaMatrixData.localMatrix.t[1] = sy;
    h->scaMatrixData.localMatrix.t[2] = sz + h->scaMatrixData.localMatrix.t[2] - n[2];
}

// 0x204b4c0: the sway - the PC's yawn_turn_accel on the DS's bytes, the band
// 0x2d0 either side (the PC: 900).
static void dsy_sway(Entity* h)
{
    if ((unsigned short)(ew(h, 0x172) + 0x2d0) > 0x5a0) {
        ew(h, 0x172) = (short)(ew(h, 0x172) - (short)eb(h, 0x16c));
        eb(h, 0x16c) = (signed char)(eb(h, 0x16c) / 0x40);
        eb(h, 0x16c) = (signed char)(-eb(h, 0x16c));
        dsy_snd(0x94);
    }
    if ((signed char)(eb(h, 0x16c) % 0x40) != 0) eb(h, 0x16c) = (signed char)(eb(h, 0x16c) * 2);
    ew(h, 0x172) = (short)(ew(h, 0x172) + (short)eb(h, 0x16c));
}

// ---- the chain -------------------------------------------------------------
// 0x2049eac / 0x2049f1c: entry `c` pulled toward a place until it is `keep`
// from it: its speed is what is over, its facing the way there.
static void dsy_pull(Entity* c, int tx, int tz, int keep)
{
    const int dx = tx - c->scaMatrixData.localMatrix.t[0], dz = tz - c->scaMatrixData.localMatrix.t[2];
    const int over = (int)SquareRoot0(dx * dx + dz * dz) - keep;
    if (over <= 0) return;
    Entity* const was = ENTITY;
    ENTITY = c;
    c->move_speed_current = (unsigned short)(short)over;
    c->angle = (short)getAngleTowardsTarget(tx, tz);        // 0x1ff9fd8 from the entry
    RebirthEnemy_AddSpeed(0);
    ENTITY = was;
}

// 0x2049f9c: entries 2..6 on the model's nodes; 7 follows node 6, 8..15
// follow one another; then each of 7..14 faces from the next to the one before.
static void dsy_chain(Entity* h)
{
    int n[3];
    for (int k = 2; k <= 6; k++) {
        dsy_node(k, n);
        Entity* c = dsy_ent(k);
        c->scaMatrixData.localMatrix.t[0] = n[0];
        c->scaMatrixData.localMatrix.t[1] = n[1];
        c->scaMatrixData.localMatrix.t[2] = n[2];
    }
    const int tx6 = n[0], tz6 = n[2];
    Entity* c = dsy_ent(7);
    if (n[1] < -600) {
        // 0x20fec4c(y + 600, 0x1800) & 0xfff, taken as an angle. GUESS: the
        // DS system's FX_Atan2 (radians in 4.12), not its index form.
        c->angle_z = (short)((int)lrint(atan2((double)(n[1] + 600), 6144.0) * 4096.0) & 0xfff);
        c->scaMatrixData.localMatrix.t[1] = (n[1] + 600) / 2;
    } else {
        c->angle_z = 0;
        c->scaMatrixData.localMatrix.t[1] = 0;
    }
    c->position.x = (short)c->scaMatrixData.localMatrix.t[0];
    c->position.z = (short)c->scaMatrixData.localMatrix.t[2];
    c->position.y = (short)c->scaMatrixData.localMatrix.t[1];
    const int keep7 = (RebirthEnemy_Cos(c->angle_z) * 0x2c0 + 0x800) >> 12;
    dsy_pull(c, tx6, tz6, keep7);
    if (eub(h, 0x170) != 0) {
        Entity* const was = ENTITY;
        ENTITY = c;
        const int hit = check_room_collision((VECTOR*)c->scaMatrixData.localMatrix.t, *(short*)(c->Sca_info + 10));
        ENTITY = was;
        if (hit != 0) dsy_pull(c, tx6, tz6, keep7);
    }
    for (int i = 0; i < 8; i++) {
        const int tx = c->scaMatrixData.localMatrix.t[0], tz = c->scaMatrixData.localMatrix.t[2];
        c = dsy_ent(8 + i);
        c->scaMatrixData.localMatrix.t[1] = 0;
        c->position.x = (short)c->scaMatrixData.localMatrix.t[0];
        c->position.z = (short)c->scaMatrixData.localMatrix.t[2];
        c->position.y = 0;
        dsy_pull(c, tx, tz, dsy_link[i]);
        if (eub(h, 0x170) != 0) {
            Entity* const was = ENTITY;
            ENTITY = c;
            const int hit = check_room_collision((VECTOR*)c->scaMatrixData.localMatrix.t, *(short*)(c->Sca_info + 10));
            ENTITY = was;
            if (hit != 0) dsy_pull(c, tx, tz, dsy_link[i]);
        }
    }
    // 0x2049e50
    for (int i = 0; i < 8; i++) {
        Entity* before = dsy_ent(6 + i);
        Entity* mid = dsy_ent(7 + i);
        Entity* next = dsy_ent(8 + i);
        Entity* const was = ENTITY;
        ENTITY = next;
        mid->angle = (short)getAngleTowardsTarget(before->scaMatrixData.localMatrix.t[0],
                                                  before->scaMatrixData.localMatrix.t[2]);
        ENTITY = was;
    }
}

// Ours, for the DS's nine tail models: parts 6..14 put on entries 7..15 -
// the part's world matrix from the entry's facing (and entry 7's tilt) and
// place - and shown by the word's bit. Part 5 (node 6) is never shown.
static void dsy_tail_pose(Entity* h)
{
    JointStruct* j = h->jointsStructs;
    j[5].flags &= 0xFE;
    for (int i = 0; i < 9; i++) {
        Entity* c = dsy_ent(7 + i);
        JointStruct* p = &j[6 + i];
        SVECTOR r;
        r.x = 0;
        r.y = c->angle;
        r.z = c->angle_z;
        RotMatrix(&r, &p->world);
        p->world.t[0] = c->scaMatrixData.localMatrix.t[0];
        p->world.t[1] = c->scaMatrixData.localMatrix.t[1];
        p->world.t[2] = c->scaMatrixData.localMatrix.t[2];
        p->flags = (unsigned char)((p->flags & 0xF5) | 0x50);       // its world matrix is given, as the PC's chain
        if ((euw(h, 0x174) & (1 << i)) != 0) p->flags |= 1; else p->flags &= 0xFE;
    }
}

// ---- hits ------------------------------------------------------------------
// 0x204a608: a hit on chain entry `c`: a spray there, the health off the
// head (0x41 more for the heavy weapons, 20 on the front nine, 5 behind),
// and the head turned a little to the player twice.
static void dsy_hit(Entity* h, Entity* c)
{
    const int num = dsy_num(c);
    g_playerPosScratch.x = 0;
    g_playerPosScratch.z = 0;
    g_playerPosScratch.y = (c->scaMatrixData.localMatrix.t[1] < -1500) ? 300 : -300;
    dsy_spray(num, 0);
    s_dsyX.hitMask |= (unsigned short)(1 << ((num - 1) & 0xff));
    const int weapon = (c->hit_state & 0x78) >> 3;
    Entity* const was = ENTITY;
    ENTITY = h;
    if (weapon == 8 || weapon == 10) {
        h->health = (short)(h->health - 0x41);
        h->angle = (short)(h->angle + (short)turn_toward_target(player_pos_vec(), 0x10));
    }
    h->health = (short)(h->health - (num < 10 ? 0x14 : 5));
    h->angle = (short)(h->angle + (short)turn_toward_target(player_pos_vec(), 0x10));
    ENTITY = was;
    if (h->health < 0) set_state_word(3);
}

// 0x204a730: up to three hit entries an update.
static void dsy_collect_hits(Entity* h)
{
    int taken = 0;
    for (int k = 1; k <= DSY_CHAIN; k++) {
        Entity* c = dsy_ent(k);
        if ((c->hit_state & 0x78) != 0 && taken < 3) {
            dsy_hit(h, c);
            taken++;
            c->hit_state = 0;
        }
    }
}

// 0x204a2d4: the ranges of the body's entries (2..15): within 4000 of the
// player the "near" bit; up in the hole (above -1500) the two top bits.
static void dsy_ranges(Entity* h)
{
    h->status_flags |= 2;
    for (int k = 2; k <= DSY_CHAIN; k++) {
        Entity* c = dsy_ent(k);
        const int dx = g_playerEntity.scaMatrixData.localMatrix.t[0] - c->scaMatrixData.localMatrix.t[0];
        const int dz = g_playerEntity.scaMatrixData.localMatrix.t[2] - c->scaMatrixData.localMatrix.t[2];
        if ((unsigned int)SquareRoot0(dx * dx + dz * dz) < 4000) c->status_flags |= 0x20;
        if (c->scaMatrixData.localMatrix.t[1] < -1500) {
            c->status_flags |= 0xc0;
            c->status_flags &= 0xdf;
        }
    }
}

// 0x20ad804, as the DS zombie's dsz_player_free.
static bool dsy_player_free(void)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return false;
    if (g_playerEntity.health < 0) return false;
    if (g_playerEntity.animationId != 1) return false;
    return (g_main_state_flags & 0x01000900) == 0;
}

// ---- the actions (table 0x211cd6c) ------------------------------------------
// 0: 0x204d8c8 - a pause on move 1, 15..30 updates, then the move action.
static void dsy_action_idle(Entity* h)
{
    if (h->action_state == 0) {
        h->action_state = 1;
        h->animation_frame_id = 0;
        h->timing_control = 0;
        dsy_move(h, 1);
        h->blend_counter = 7;
        ew(h, 0x172) = 0;
        h->action_ticks_counter = (unsigned short)((rand() & 0xf) + 0xf);
    }
    dsy_step(1, 0x200);
    const short t = (short)h->action_ticks_counter;
    h->action_ticks_counter = (unsigned short)(t - 1);
    if (t == 0) { h->action_behavior = 1; h->action_state = 0; }
}

// 1: 0x204d724 - gliding at 0xa0: move 5 when the player is weak, was bitten
// (+0x18f) or the recovery's top bit is set, and it is reared; else move 0xb
// reared, move 1 lying.
static void dsy_action_move(Entity* h)
{
    if (h->action_state == 0) {
        h->action_state = 1;
        h->animation_frame_id = 0;
        h->timing_control = 0;
        h->blend_counter = 7;
        h->move_speed_current = 0xa0;
        ew(h, 0x172) = 0;
        if ((g_playerEntity.health - 10 < 0 || eub(h, 0x17f) != 0 || (eub(h, 0x17d) & 0x80) != 0) && eub(h, 0x16e) != 0) {
            dsy_move(h, 5);
        } else if (eub(h, 0x16e) == 1) {
            dsy_move(h, 0xb);
        } else {
            dsy_move(h, 1);
        }
    }
    if ((eub(h, 0x17d) & 0x7f) != 0) {
        eub(h, 0x17d) = (unsigned char)(eub(h, 0x17d) - 1);
        if (eub(h, 0x17d) == 0) h->action_state = 0;
    }
    if (RebirthEnemy_Move() == 5 && (h->animation_frame_id == 0xf || h->animation_frame_id == 0x28)) dsy_snd(0x96);
    dsy_step(1, 0x200);
    if (eub(h, 0x171) != 0 && (h->animation_frame_id & 7) == 0) dsy_dust_puff(rand() & 1);
    dsy_advance(h, ew(h, 0x172));
}

// 2: 0x204d1a0 - the bite: move 9 reared, 3 lying. The teeth are node 1's
// place seen from the Yawn (0x20d95c4, 0x4b0 either way) in frames 18..24
// (lying) or 18..22; a bite is 10, poisons from the first Yawn until the
// serum is known, and turns the head 0x100.
static void dsy_action_bite(Entity* h)
{
    switch (h->action_state) {
    case 0:
        h->action_state = 1;
        h->animation_frame_id = 0;
        h->timing_control = 0;
        h->blend_counter = 0;
        h->move_speed_current = 0;
        dsy_move(h, eub(h, 0x16e) == 1 ? 9 : 3);
        eub(h, 0x16f) = (unsigned char)(eub(h, 0x16f) + 1);
        eub(h, 0x17c) = 1;
        ew(h, 0x180) = h->angle;
        ew(h, 0x172) = 0;
        dsy_snd(0x96);
        break;
    case 1:
        break;
    case 2:
        h->action_ticks_counter = 0x1e;
        h->move_speed_current = 0;
        h->action_state = (unsigned char)(eub(h, 0x16e) + 3);
        dsy_status_clear(h, 2, 3);
        if (eub(h, 0x16e) == 1) {
            dsy_move(h, 0xb);
            h->animation_frame_id = 0;
            h->timing_control = 0;
            h->blend_counter = 0;
            dsy_step(0, 0x1000);
            h->ignore_player_flag = 0;
            h->action_behavior = 1;
            h->action_state = 0;
            eub(h, 0x17c) = 0;
            h->hit_state = 0;
        } else {
            h->animation_frame_id = 0;
            h->timing_control = 0;
            h->blend_counter = 0;
            dsy_move(h, 1);
            h->move_speed_current = 0x32;
            h->angle = (short)(h->angle + 10);
        }
        // falls into 3
    case 3: {
        const short t = (short)h->action_ticks_counter;
        h->action_ticks_counter = (unsigned short)(t - 1);
        if (t == 0) {
            h->ignore_player_flag = 0;
            h->action_behavior = 1;
            h->action_state = 0;
            eub(h, 0x17c) = 0;
            h->hit_state = 0;
        }
        dsy_step(0, 0x200);
        dsy_sway(h);
        dsy_advance(h, ew(h, 0x172));
        return;
    }
    default:
        dsy_advance(h, ew(h, 0x172));
        return;
    }
    {
        const unsigned char* win = dsy_bite_window[eub(h, 0x16e) & 1];
        if ((unsigned char)(h->animation_frame_id - win[0]) < win[1]) {
            dsy_status_set(h, 2, 3);
            int n[3];
            dsy_node(1, n);
            // 0x20d95c4: the player within 0x4b0 of node 1 on x and on z
            const unsigned int half = 0x4b0;
            const bool reach =
                !((half << 1) < ((half + (unsigned int)(g_playerEntity.scaMatrixData.localMatrix.t[0] - n[0])) & 0xffffu)) &&
                (((half + (unsigned int)(g_playerEntity.scaMatrixData.localMatrix.t[2] - n[2])) & 0xffffu) <= (half << 1));
            if (g_playerEntity.action_behavior > 0x65 && (h->animation_frame_id & 1) != 0) {
                VECTOR at = { 0, 0, 0, 0 };
                Effect_CreateBillboard(0, 0, 0, &h->jointsStructs[1].world, &at, 0);
                at.y = -300 - (int)eub(h, 0x16e) * 0x5dc;
                Effect_CreateBillboard(0, 0, 0, &g_playerEntity.scaMatrixData.localMatrix, &at, 0);
            }
            if (reach && dsy_player_free()) {
                const unsigned int facing = is_facing_toward_entity(&g_playerEntity) & 0xff;       // 0x20d9818
                g_playerEntity.health = (short)(g_playerEntity.health - 10);        // 0x20ad71c (id, 10)
                if (g_playerEntity.health < 0) g_playerEntity.health = 1;           // 0x20ad70c(1)
                g_playerEntity.isBeingAttackedFlag = (unsigned char)(facing + 1);
                g_playerEntity.action_behavior = (unsigned char)(facing + 0x66);
                VECTOR at = { 1000, 0, 0, 0 };
                Effect_CreateBillboard(0, 0, 0, &h->jointsStructs[1].world, &at, 0);
                h->angle = (short)(h->angle + 0x100);
                if (h->id == 0x0d && Flg_ck((int)&g_ScenarioFlags, SCENARIO_FLAG_YAWN_SERUM) == 0) {
                    Flg_on((int)&g_ScenarioFlags2, SCENARIO2_FLAG_YAWN_POISONED);
                    g_playerEntity.healthStatusFlags |= 0x20;
                }
                eub(h, 0x17c) = 0xff;
                eub(h, 0x17d) = 0;
                eub(h, 0x182) = 0;
                eub(h, 0x171) = 0xf0;
                // 0x20abd88 (the player's cry) is not ported
            }
        }
    }
    h->action_state = (unsigned char)(h->action_state + dsy_step(0, 0x100));
    {
        // the lunge turns to the player only while the bite's first facing
        // still has the player within 0x200
        const short now = h->angle;
        h->angle = ew(h, 0x180);
        const int off = turn_toward_target(player_pos_vec(), 0x200);
        h->angle = now;
        if (off == 0) {
            if (eub(h, 0x16e) == 1) {
                if (h->animation_frame_id < 0x19) entity_rotate_toward_target(player_pos_vec(), 0x38);
            } else if (h->animation_frame_id > 0x12 && h->animation_frame_id < 0x16) {
                entity_rotate_toward_target(player_pos_vec(), 0x38);
            }
        }
    }
    if ((unsigned int)h->animation_frame_id == (unsigned int)eub(h, 0x16e) * 5 + 8) {
        h->move_speed_current = 200;
        dsy_snd(0x97);
    }
    if ((unsigned int)h->animation_frame_id == (unsigned int)eub(h, 0x16e) * 2 + 0x16) {
        if (h->id == 0x12) h->move_speed_current = (g_playerEntity.isBeingAttackedFlag == 0) ? 0x50 : 0;
        else h->move_speed_current = (g_playerEntity.isBeingAttackedFlag == 0) ? 0x8c : 10;
    }
    dsy_advance(h, ew(h, 0x172));
}

// 3: 0x204cf8c - rearing up (move 0 lying, 4 reared) / coming down, and the
// threat (move 5, 60 updates, turning to the player).
static void dsy_action_rear(Entity* h)
{
    switch (h->action_state) {
    case 0:
        h->action_state = 1;
        h->animation_frame_id = 0;
        h->timing_control = 0;
        dsy_move(h, eub(h, 0x16e) == 1 ? 4 : 0);
        h->blend_counter = 7;
        h->move_speed_current = 0;
        eub(h, 0x16f) = 0;
        dsy_step(1, 0x200);
        if (eub(h, 0x17f) != 0 && eub(h, 0x16e) != 0) { h->action_state = 3; goto tail; }
        break;
    case 1:
        break;
    case 2:
        if (eub(h, 0x16e) == 0) {
            h->action_state = 3;
        } else {
            eub(h, 0x16e) = 0;
            h->ignore_player_flag = 0;
            h->action_behavior = 1;
            h->action_state = 0;
            dsy_move(h, 1);
        }
        dsy_step(0, 0x200);
        goto tail;
    case 3:
        h->action_state = 4;
        h->animation_frame_id = 0;
        h->timing_control = 0;
        dsy_move(h, 5);
        h->blend_counter = 0;
        h->move_speed_current = 0;
        h->action_ticks_counter = 0x3c;
        ew(h, 0x180) = h->angle;
        // falls into 4
    case 4: {
        const short now = h->angle;
        h->angle = ew(h, 0x180);
        const int off = turn_toward_target(player_pos_vec(), 0x200);
        h->angle = now;
        if (off == 0) entity_rotate_toward_target(player_pos_vec(), 0x30);
        dsy_step(0, 0x200);
        if (h->animation_frame_id == 0xf || h->animation_frame_id == 0x28) dsy_snd(0x96);
        const short t = (short)h->action_ticks_counter;
        h->action_ticks_counter = (unsigned short)(t - 1);
        if (t == 0) {
            h->ignore_player_flag = 0;
            h->action_behavior = 1;
            h->action_state = 0;
            eub(h, 0x16e) = 1;
            eub(h, 0x182) = 0;
        }
        goto tail;
    }
    default:
        goto tail;
    }
    h->action_state = (unsigned char)(h->action_state + dsy_step(0, 0x200));
tail:
    dsy_sway(h);
    dsy_advance(h, ew(h, 0x172));
}

// The swallowed player's place (0x204c7ac's tail): in front of node 3 by the
// carry word, a little below. GUESS for the turn: the DS takes the offset
// (carry, -0.1875 carry, 0) through the model's own matrices; ours turns it
// by the Yawn's facing.
static void dsy_carry_player(Entity* h)
{
    int n[3];
    dsy_node(3, n);
    const int v = s_dsyX.carry;
    g_playerEntity.scaMatrixData.localMatrix.t[0] = n[0] + (RebirthEnemy_Cos(h->angle) * v) / 0x1000;
    g_playerEntity.scaMatrixData.localMatrix.t[1] = n[1] + (v * 0x300) / 0x1000;
    g_playerEntity.scaMatrixData.localMatrix.t[2] = n[2] - (RebirthEnemy_Sin(h->angle) * v) / 0x1000;
}

// 4: 0x204c7ac - the swallow. Move 10: the lunge (the mouth closes on frame
// 0x16 if the player is within 0xaf0 of node 1), the player carried and
// chewed (blood on frames 0x18 and 0x43..0x4a, gone on 0x6e); then move 4
// and move 1 while it settles.
static void dsy_action_swallow(Entity* h)
{
    switch (h->action_state) {
    case 0:
        s_dsyX.carry = 0xa28;
        h->action_state = 1;
        h->animation_frame_id = 0;
        h->blend_counter = 7;
        dsy_move(h, 10);
        eub(h, 0x16f) = (unsigned char)(eub(h, 0x16f) + 1);
        h->hit_state = 1;
        g_playerEntity.flags |= 4;
        g_playerEntity.animationId = 7;
        g_playerEntity.animFrameId = 0x0d;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 0;
        g_rebirthYawnHold = true;
        s_dsyX.playerGone = 0;
        eub(h, 0x185) = 0x1e;
        break;
    case 1:
        break;
    case 2:
        h->action_state = 3;
        // (DS: the player's shadow off, +0x82 = 0, and a jump into 0x204a7b4's
        // loop whose arguments were not read - neither ported)
        // falls into 3
    case 3:
        h->action_state = (unsigned char)(h->action_state + dsy_step(1, 0x200));
        if (h->animation_frame_id == 0x18) {
            VECTOR at = { 0, 1000, 0, 0 };
            JointStruct* pj = g_playerEntity.jointsStructs;
            Effect_CreateBillboard(0, 3, 0, &pj[8].world, &at, 0);          // 0x204ab04: the player's nodes 8, 5, 1
            Effect_CreateBillboard(0, 3, 0, &pj[5].world, &at, 0);
            Effect_CreateBillboard(0, 0, 0, &pj[1].world, &at, 0);
            dsy_snd(0x99);
            dsy_snd(0x9c + (g_playerEntity.id & 1));
        }
        if (h->animation_frame_id > 0x42 && h->animation_frame_id < 0x4b) {
            if (h->animation_frame_id == 0x43) dsy_snd(0x9a);
            VECTOR at = { 0, 500, 0, 0 };
            JointStruct* pj = g_playerEntity.jointsStructs;
            Effect_CreateBillboard(0, 3, 0, &pj[8].world, &at, 0);
            Effect_CreateBillboard(0, 3, 0, &pj[5].world, &at, 0);
            Effect_CreateBillboard(0, 0, 0, &pj[1].world, &at, 0);
            // (the DS also turns a kept matrix, 0x2137444, by an eighth of
            // the facings' difference each of these frames - not ported)
        }
        if (h->animation_frame_id == 100) dsy_snd(0x9b);
        if (h->animation_frame_id > 100 && h->animation_frame_id < 0x6e) s_dsyX.carry = (unsigned short)(s_dsyX.carry - 0x5a);
        if (h->animation_frame_id == 0x6e) s_dsyX.playerGone = 1;
        goto tail;
    case 4:
        h->action_state = 5;
        h->animation_frame_id = 0;
        h->move_speed_current = 0;
        h->blend_counter = 7;
        dsy_move(h, 4);
        g_playerEntity.health = -1;         // 0x20ad70c(-1)
        // falls into 5
    case 5:
        if (dsy_step(0, 0x200) != 0) {
            h->action_state++;
            eub(h, 0x16e) = 0;
        }
        dsy_advance(h, 0);
        if (h->animation_frame_id == 0xf) {
            for (int k = 2; k <= 13; k++) if (k < 4) dsy_ent(k)->status_flags |= 4;
        }
        goto tail;
    case 6:
        h->action_state = 7;
        h->blend_counter = 0;
        h->status_flags |= 4;
        h->move_speed_current = 0;
        h->action_ticks_counter = 0x96;
        dsy_move(h, 1);
        // falls into 7
    case 7: {
        dsy_step(1, 0x200);
        const short t = (short)h->action_ticks_counter;
        h->action_ticks_counter = (unsigned short)(t - 1);
        if (t == 0) h->action_state = 8;
        goto tail;
    }
    default:
        goto tail;
    }
    // states 0 and 1: the lunge
    dsy_step(1, 0x200);
    {
        int n[3];
        dsy_node(1, n);
        int dz = g_playerEntity.scaMatrixData.localMatrix.t[2] - n[2]; if (dz < 0) dz = -dz;
        int dx = g_playerEntity.scaMatrixData.localMatrix.t[0] - n[0]; if (dx < 0) dx = -dx;
        g_playerDisplacement = dx + dz;
    }
    h->move_speed_current = (g_playerDisplacement < 0xaf0) ? 0 : 0xa0;
    entity_rotate_toward_target(player_pos_vec(), 0x30);
    if (h->animation_frame_id == 10) dsy_snd(0x97);
    if (h->animation_frame_id == 0x16) {
        if (g_playerDisplacement > 0xaf0) {
            // the player got clear before the mouth closed
            g_playerEntity.animationId = 1;
            g_playerEntity.animFrameId = 0;
            g_playerEntity.action_behavior = 0;
            g_playerEntity.action_state = 0;
            g_playerEntity.flags &= 0xf9;
            g_playerEntity.isBeingAttackedFlag = 0;
            g_rebirthYawnHold = false;
            h->ignore_player_flag = 0;
            h->action_behavior = 1;
            h->action_state = 0;
            goto tail;
        }
        h->action_state = 2;
        g_playerEntity.flags |= 2;
        for (int k = 2; k <= 13; k++) if (k < 4) dsy_ent(k)->status_flags |= 4;
        h->move_speed_current = 0;
    }
    dsy_advance(h, 0);
tail:
    if (h->action_state == 3 && s_dsyX.playerGone == 0) dsy_carry_player(h);
    if (h->action_state > 1) {
        if ((rand() & 1) == 0) dsy_dust_puff(0);
        if ((rand() & 1) == 0) dsy_dust_puff(1);
        if ((rand() & 1) == 0) dsy_dust_puff(2);
    }
}

// 5: 0x204c444 - the entrance: along the entry path on move 1 at 0xbe (the
// kind-4 room starts at its point 3, at 0x82), the body coming out of the
// hole a part at a time by the count +0x190 against table 0x211cd90.
static void dsy_action_entry(Entity* h)
{
    if (h->action_state == 0) {
        ew(h, 0x180) = (h->id == 0x0d) ? 0 : (short)0xffeb;
        h->has_enter_switch_zone = 1;
        h->action_state = 1;
        h->animation_frame_id = 0;
        h->timing_control = 0;
        h->blend_counter = 7;
        h->move_speed_current = 0xbe;
        ew(h, 0x172) = 0;
        dsy_move(h, 1);
        if (h->behavior_flags == 4) {
            h->move_speed_current = 0x82;
            eub(h, 0x17e) = 3;
        }
        h->action_ticks_counter = 2;
        h->hit_state = 1;
        if (h->id == 0x0d) Flg_on((int)&g_ScenarioFlags, SCENARIO_FLAG_YAWN_BITE);
    }
    {
        const int wp = eub(h, 0x17e) < 6 ? eub(h, 0x17e) : 5;
        VECTOR to = { dsy_entry_path[wp][0], 0, dsy_entry_path[wp][1], 0 };
        entity_rotate_toward_target(&to, 0x3c);
        const int dx = to.x - h->scaMatrixData.localMatrix.t[0], dz = to.z - h->scaMatrixData.localMatrix.t[2];
        if ((unsigned int)SquareRoot0(dx * dx + dz * dz) < 500) {
            const short t = (short)h->action_ticks_counter;
            h->action_ticks_counter = (unsigned short)(t - 1);
            if (t == 0) {
                h->action_behavior = 6;
                h->action_state = 0;
                eub(h, 0x170) = 1;
            }
            eub(h, 0x17e) = (unsigned char)(eub(h, 0x17e) + 1);
            dsy_snd(0x94);
        }
    }
    dsy_hole(h, (h->behavior_flags & 0x3f) == 0 ? 1 : 0);
    {
        const short t = ew(h, 0x180);
        if (t > -4) {
            dsy_show(1, true);
            for (int k = 2; k <= 3; k++) {
                dsy_show(k, true);
                dsy_ent(k)->has_enter_switch_zone = 1;
            }
            const short* row = dsy_entry_show[h->id != 0x0d ? 1 : 0];
            for (int k = 4; k <= DSY_CHAIN; k++) {
                Entity* c = dsy_ent(k);
                const bool out = row[k - 4] < t;
                if (k < 6) {
                    dsy_show(k, out);
                    c->has_enter_switch_zone = out ? 1 : 0;
                } else if (k >= 7) {
                    if (out) euw(h, 0x174) |= (unsigned short)(1 << (k - 7));
                    else euw(h, 0x174) &= (unsigned short)~(1 << (k - 7));
                    c->status_flags = out ? 1 : 0;
                }
            }
        }
        ew(h, 0x180) = (short)(t + 1);
    }
    dsy_step(1, 0x200);
    dsy_advance(h, ew(h, 0x172));
}

// 6: 0x204bd4c - up out of the floor (the rematch and after the entrance):
// move 0, then move 9 striking forward (rubble from frame 0x14), a turn to
// the player, and the threat on move 5 for 70 updates.
static void dsy_action_emerge(Entity* h)
{
    switch (h->action_state) {
    case 0:
        h->action_state = 1;
        h->animation_frame_id = 0;
        h->timing_control = 0;
        h->blend_counter = 7;
        h->move_speed_current = 0;
        eub(h, 0x17e) = 0;
        dsy_move(h, 0);
        dsy_show(1, true);
        for (int k = 2; k <= DSY_CHAIN; k++) {
            Entity* c = dsy_ent(k);
            if (k < 6) dsy_show(k, true);
            else if (k >= 7) {
                euw(h, 0x174) |= (unsigned short)(1 << (k - 7));
                c->status_flags = 1;
            }
        }
        break;
    case 1:
        break;
    case 2:
        h->action_state = 3;
        h->animation_frame_id = 0;
        h->timing_control = 0;
        h->blend_counter = 0;
        dsy_move(h, 9);
        // falls into 3
    case 3:
        h->action_state = (unsigned char)(h->action_state + dsy_step(0, 0x200));
        if (h->animation_frame_id == 0xd) {
            h->move_speed_current = 200;
            h->status_flags |= 4;
            dsy_snd(0x97);
        }
        if (h->animation_frame_id > 0x13) {
            h->move_speed_current = 0;
            dsy_rubble(0x13);
            dsy_rubble(0x15);
            dsy_rubble(0x15);
        }
        dsy_advance(h, 0);
        return;
    case 4:
        h->action_state = 5;
        h->animation_frame_id = 0;
        h->timing_control = 0;
        h->blend_counter = 7;
        h->status_flags &= 0xfb;
        // falls into 5
    case 5:
        if (dsy_step(0, 0x200) != 0) h->action_state++;
        entity_rotate_toward_target(player_pos_vec(), 0x30);
        return;
    case 6:
        h->action_state = 7;
        h->animation_frame_id = 0;
        h->timing_control = 0;
        h->blend_counter = 0;
        h->move_speed_current = 0x46;
        h->action_ticks_counter = 0x46;
        dsy_move(h, 5);
        dsy_step(1, 0x800);
        // falls into 7
    case 7: {
        dsy_step(0, 0x800);
        if (h->animation_frame_id == 0xf || h->animation_frame_id == 0x28) dsy_snd(0x96);
        const short t = (short)h->action_ticks_counter;
        h->action_ticks_counter = (unsigned short)(t - 1);
        if (t == 0) {
            h->ignore_player_flag = 0;
            h->action_behavior = 1;
            h->action_state = 0;
            h->hit_state = 0;
            entity_rotate_toward_target(player_pos_vec(), 0x800);
            eub(h, 0x16e) = 1;
            dsy_status_clear(h, 0xfe, 0x10);
        }
        return;
    }
    default:
        return;
    }
    if (dsy_step(0, 0x200) != 0) {
        h->action_state = 2;
        if (h->behavior_flags == 0) h->action_state = 6;
    }
    if (h->animation_frame_id == 0xf) dsy_snd(0x96);
}

// 7: 0x204b9c8 - it leaves (health under 0xaf0): along the flee path on move
// 1 at 0xb4, every entry's health topped to 0xaef, into the hole from point 5
// and gone at point 8 (the kind's "away" bit). Back to the reposition action
// if it sticks on a wall or takes 9000 updates.
static short s_dsyFleeTime = 0;         // 0x2137440
static void dsy_action_flee(Entity* h)
{
    for (int k = 1; k <= DSY_CHAIN; k++) dsy_ent(k)->health = 0xaef;
    if (h->action_state == 0) {
        h->action_state = 1;
        h->animation_frame_id = 0;
        dsy_move(h, 1);
        h->blend_counter = 0xf;
        h->move_speed_current = 0xb4;
        eub(h, 0x182) = 0;
        eub(h, 0x17e) = 3;
        if (h->scaMatrixData.localMatrix.t[2] < 0x3c8c) eub(h, 0x17e) = 2;
        if (h->scaMatrixData.localMatrix.t[2] < 0x2328) eub(h, 0x17e) = 0;
        if (h->scaMatrixData.localMatrix.t[0] > 0x2580 && h->scaMatrixData.localMatrix.t[2] < 0x3c8c) eub(h, 0x17e) = 1;
        eub(h, 0x16e) = 0;
        eub(h, 0x17c) = 1;
        eub(h, 0x16c) = 1;
        ew(h, 0x172) = 0;
        Flg_on((int)g_EnemiesFlags, h->death_event_id);        // 0x20b3864
        s_dsyFleeTime = 0;
    }
    if (eub(h, 0x17e) > 5) dsy_hole(h, 2);
    {
        const int wp = eub(h, 0x17e) < 8 ? eub(h, 0x17e) : 7;
        VECTOR to = { (unsigned short)dsy_flee_path[wp][0], 0, (unsigned short)dsy_flee_path[wp][1], 0 };
        entity_rotate_toward_target(&to, 0x3c);
        const int dx = to.x - h->scaMatrixData.localMatrix.t[0], dz = to.z - h->scaMatrixData.localMatrix.t[2];
        if ((unsigned int)SquareRoot0(dx * dx + dz * dz) < 1000) {
            eub(h, 0x17e) = (unsigned char)(eub(h, 0x17e) + 1);
            if (eub(h, 0x17e) == 1) eub(h, 0x17e) = 2;
            ew(h, 0x172) = 0;
            if (eub(h, 0x17e) == 5) {
                dsy_status_set(h, 4, 0x10);
                h->action_ticks_counter = 0;
            } else if (eub(h, 0x17e) == 8) {
                h->behavior_flags |= 0x80;
                for (int k = 1; k <= DSY_CHAIN; k++) dsy_show(k, false);
            }
        }
    }
    if (eub(h, 0x17e) < 5) {
        dsy_zone(h);
    } else {
        if (h->action_ticks_counter == 0x20) h->has_enter_switch_zone = 0;
        h->action_ticks_counter++;
    }
    if (eub(h, 0x182) > 200 || s_dsyFleeTime > 0x2328) {
        h->state = 1;
        h->ignore_player_flag = 1;
        h->action_behavior = 8;
        h->action_state = 0;
    }
    if (eub(h, 0x17e) < 5) s_dsyFleeTime++;
    dsy_step(1, 0x100);
    if (eub(h, 0x17e) < 4) dsy_sway(h);
    dsy_advance(h, ew(h, 0x172));
}

// 8: 0x204b768 - the reposition: lying, it rears first (move 0); then move
// 0xb at 0xb4 to the nearest of four spots (table 0x211cce0), and the move
// action from there. Stuck 100 updates, it picks again.
static void dsy_action_reposition(Entity* h)
{
    switch (h->action_state) {
    case 0:
        eub(h, 0x182) = 0;
        if (eub(h, 0x16e) == 1) {
            h->action_state = 2;
        } else {
            h->action_state = 1;
            h->animation_frame_id = 0;
            h->timing_control = 0;
            dsy_move(h, 0);
            h->blend_counter = 7;
            h->move_speed_current = 0;
            eub(h, 0x16f) = 0;
            dsy_step(1, 0x200);
        }
        break;
    case 1:
        h->action_state = (unsigned char)(h->action_state + dsy_step(0, 0x200));
        break;
    case 2:
        h->action_state = 3;
        h->animation_frame_id = 0;
        dsy_move(h, 0xb);
        h->blend_counter = 0;
        h->move_speed_current = 0xb4;
        eub(h, 0x182) = 0;
        eub(h, 0x17e) = 3;
        if (g_playerEntity.scaMatrixData.localMatrix.t[2] < 0x4a38) {
            if (h->scaMatrixData.localMatrix.t[0] > 0x2328) eub(h, 0x17e) = 2;
            if (h->scaMatrixData.localMatrix.t[2] < 0x4a38) eub(h, 0x17e) = 1;
            if (h->scaMatrixData.localMatrix.t[2] < 0x3a98) eub(h, 0x17e) = 0;
        }
        eub(h, 0x16e) = 1;
        eub(h, 0x17c) = 1;
        eub(h, 0x16c) = 1;
        ew(h, 0x172) = 0;
        // falls into 3
    case 3: {
        if (eub(h, 0x182) > 100) h->action_state = 2;
        VECTOR to = { dsy_rear_path[eub(h, 0x17e) & 3][0], 0, dsy_rear_path[eub(h, 0x17e) & 3][1], 0 };
        entity_rotate_toward_target(&to, 0x30);
        const int dx = to.x - h->scaMatrixData.localMatrix.t[0], dz = to.z - h->scaMatrixData.localMatrix.t[2];
        if ((unsigned int)SquareRoot0(dx * dx + dz * dz) < 800) {
            ew(h, 0x172) = 0;
            h->state = 1;
            h->ignore_player_flag = 0;
            h->action_behavior = 1;
            h->action_state = 0;
        }
        dsy_step(1, 0x100);
        break;
    }
    }
    dsy_sway(h);
    dsy_advance(h, ew(h, 0x172));
}

static void dsy_actions(Entity* h)      // 0x204d990
{
    switch (h->action_behavior) {
    case 0: dsy_action_idle(h); break;
    case 1: dsy_action_move(h); break;
    case 2: dsy_action_bite(h); break;
    case 3: dsy_action_rear(h); break;
    case 4: dsy_action_swallow(h); break;
    case 5: dsy_action_entry(h); break;
    case 6: dsy_action_emerge(h); break;
    case 7: dsy_action_flee(h); break;
    case 8: dsy_action_reposition(h); break;
    }
}

// ---- choosing (0x204ded4, table 0x211cd30 by the kind's low three bits) ----
static bool dsy_pick_bite_near(void) { return g_playerDisplacement < 2000 && g_playerEntity.health > 9; }     // 0x204dc40
static bool dsy_pick_bite(Entity* h)                                                                         // 0x204dbb0
{
    if (g_playerDisplacement >= (int)eub(h, 0x16e) * 1000 + 0x1388) return false;
    if (s_dsyX.losBlocked != 0 || g_playerEntity.health < 10) return false;
    return turn_toward_target(player_pos_vec(), 0x200) == 0;
}
static bool dsy_pick_swallow(Entity* h)                                                                      // 0x204db14
{
    if (g_playerDisplacement > 4000 || s_dsyX.losBlocked != 0) return false;
    if (eub(h, 0x16e) == 0 || g_playerEntity.health - 10 >= 0) return false;
    if (turn_toward_target(player_pos_vec(), 0x40) != 0) return false;
    return eub(h, 0x185) == 0;
}
static inline void dsy_go(Entity* h, int action)
{
    h->state = 1;
    h->ignore_player_flag = 1;
    h->action_behavior = (unsigned char)action;
    h->action_state = 0;
}

// Kinds 0 and 2: 0x204dcdc. Kinds 4 and 6: 0x204d9b8 (no reposition, no flight).
static void dsy_pick(Entity* h, bool first)
{
    entity_rotate_toward_target(player_pos_vec(), 0x30);
    if (dsy_player_free()) {
        s_dsyX.losBlocked = (short)check_line_of_sight(player_pos_vec());       // 0x20d9764
        if (dsy_pick_bite_near()) dsy_go(h, 2);
        if (dsy_pick_bite(h)) dsy_go(h, 2);
        if (g_playerDisplacement < 0x1b58 && (signed char)eub(h, 0x16f) > 4) {
            if (!first || h->scaMatrixData.localMatrix.t[2] < 0x4a38 || eub(h, 0x16e) == 0) {
                dsy_go(h, 3);
            } else {
                dsy_go(h, 8);
                eub(h, 0x16f) = 0;
            }
        }
        if (dsy_pick_swallow(h)) dsy_go(h, 4);
        if (g_playerEntity.health - 10 < 0 && eub(h, 0x16e) == 0) {
            eub(h, 0x17f) = 1;
            dsy_go(h, 3);
        }
        if (first) {
            if (eub(h, 0x182) > 100) dsy_go(h, 8);
            if (h->health < 0xaf0) dsy_go(h, 7);
        }
    }
    dsy_sway(h);
}

static void dsy_select(Entity* h)       // 0x204ded4
{
    int n[3];
    dsy_node(1, n);
    int dz = g_playerEntity.scaMatrixData.localMatrix.t[2] - n[2]; if (dz < 0) dz = -dz;
    int dx = g_playerEntity.scaMatrixData.localMatrix.t[0] - n[0]; if (dx < 0) dx = -dx;
    g_playerDisplacement = dx + dz;
    switch (h->behavior_flags & 7) {
    case 0: case 2: dsy_pick(h, true); break;
    case 4: case 6: dsy_pick(h, false); break;
    }
}

// ---- the states (table 0x211cd04) --------------------------------------------
// 2: 0x204e3f8 / 0x204b58c - hit: move 7 lying, 8 reared, at 0x46; then move
// 5 for 60 updates turning from the player and back, and reared from then on.
static void dsy_damaged(Entity* h)
{
    if (eub(h, 0x17c) != 0 || eub(h, 0x17d) != 0) { eu(h, 0x84) = eu(h, 0x178); return; }
    if (h->ignore_player_flag == 0) set_state_word(0x102);
    switch (h->action_state) {
    case 0:
        h->action_state = 1;
        h->animation_frame_id = 0;
        h->blend_counter = 7;
        h->move_speed_current = 0x46;
        ew(h, 0x172) = 0;
        dsy_move(h, eub(h, 0x16e) == 0 ? 7 : 8);
        g_playerPosScratch.x = 0;
        g_playerPosScratch.y = -300;
        g_playerPosScratch.z = 0;
        dsy_spray(2, 0);
        dsy_snd(0x96);
        break;
    case 1:
        break;
    case 2:
        h->action_state = 3;
        h->animation_frame_id = 0;
        h->blend_counter = 7;
        h->move_speed_current = 0x78;
        h->action_ticks_counter = 0x3c;
        RebirthEnemy_Force(5);
        // falls into 3
    case 3: {
        dsy_step(1, 0x200);
        if (h->animation_frame_id == 0xf || h->animation_frame_id == 0x28) dsy_snd(0x96);
        g_playerDisplacement = ((short)h->action_ticks_counter < 0x1f) ? 1 : -1;
        entity_rotate_toward_target(player_pos_vec(), (unsigned short)(short)(g_playerDisplacement * 0x30));
        const short t = (short)h->action_ticks_counter;
        h->action_ticks_counter = (unsigned short)(t - 1);
        if (t == 0) {
            h->state = 1;
            h->ignore_player_flag = 0;
            h->action_behavior = 1;
            h->action_state = 0;
            h->hit_state = 0;
            eub(h, 0x16e) = 1;
            eub(h, 0x17d) = 0xda;
            dsy_snd(0x96);
        }
        dsy_sway(h);
        dsy_advance(h, ew(h, 0x172));
        return;
    }
    default:
        dsy_advance(h, ew(h, 0x172));
        return;
    }
    h->action_state = (unsigned char)(h->action_state + dsy_step(1, 0x200));
    dsy_advance(h, ew(h, 0x172));
}

// 3: (0x204e3c4, not decompiled - taken as the PC's yawn_die) / 0x204aeec:
// move 6: thrashing (still to frame 0x14, at 0x23 turning to the player to
// 0x32, at 0x32 to 100), then shrinking (+0x186 from 0x1000 by 0x14 to 500,
// the size byte down to 0x20, then 0x10), 350 updates lying, a fade over
// 310, and gone. Splashes while the timer +0x190 runs to 0x2c6.
static void dsy_die(Entity* h)
{
    if (h->ignore_player_flag == 0) set_state_word(0x103);
    switch (h->action_state) {
    case 0:
        h->action_state = 1;
        h->animation_frame_id = 0;
        h->blend_counter = 7;
        h->move_speed_current = 0;
        h->hit_state = 1;
        ew(h, 0x172) = 0;
        ew(h, 0x180) = 0;
        dsy_move(h, 6);
        g_playerPosScratch.x = 0;
        g_playerPosScratch.y = -300;
        g_playerPosScratch.z = 0;
        dsy_spray(2, 0);
        dsy_spray(2, 0);
        dsy_snd(0x96);
        Flg_on((int)g_EnemiesFlags, h->death_event_id);
        dsy_ent(6)->has_enter_switch_zone = 1;
        // falls into 1
    case 1:
        dsy_step(0, 0x200);
        dsy_advance(h, ew(h, 0x172));
        if (h->animation_frame_id == 0x14) h->action_state = 2;
        break;
    case 2:
        h->action_state = 3;
        h->blend_counter = 7;
        h->move_speed_current = 0x23;
        // falls into 3
    case 3:
        entity_rotate_toward_target(player_pos_vec(), 0x30);
        dsy_step(0, 0x200);
        dsy_advance(h, ew(h, 0x172));
        if (h->animation_frame_id == 0x32) h->action_state = 4;
        break;
    case 4:
        h->action_state = 5;
        h->blend_counter = 7;
        h->move_speed_current = 0x32;
        dsy_snd(0x96);
        // falls into 5
    case 5:
        dsy_step(0, 0x200);
        if (h->animation_frame_id == 100) {
            g_playerPosScratch.x = 0;
            g_playerPosScratch.y = 500;
            g_playerPosScratch.z = 0;
            dsy_spray(2, 0);
            dsy_spray(2, 0);
        }
        dsy_advance(h, ew(h, 0x172));
        if (h->animation_frame_id == 100) h->action_state = 6;
        break;
    case 6:
        h->move_speed_current = 0;
        h->action_state = 7;
        h->action_ticks_counter = 0;
        ew(h, 0x176) = 0x1000;
        // falls into 7
    case 7:
        ew(h, 0x176) = (short)(ew(h, 0x176) - 0x14);
        dsy_step(0, 0x200);
        dsy_advance(h, ew(h, 0x172));
        if (ew(h, 0x176) < 500) {
            h->action_state = 8;
            h->action_ticks_counter = 0;
            // (0x20555b4 / 0x2091604: each entry's shadow reset and faded - the DS engine's)
        }
        // (0x20d9538: not read)
        if (eub(h, 0x16d) > 0x20) eub(h, 0x16d) = (unsigned char)(eub(h, 0x16d) - 1);
        break;
    case 8:
        dsy_step(0, 0x200);
        dsy_advance(h, ew(h, 0x172));
        if (eub(h, 0x16d) > 0x10) eub(h, 0x16d) = (unsigned char)(eub(h, 0x16d) - 1);
        h->action_ticks_counter++;
        if ((short)h->action_ticks_counter > 0x15e) {
            h->action_state = 9;
            h->action_ticks_counter = 0;
        }
        break;
    case 9:
        dsy_step(0, 0x200);
        if ((short)h->action_ticks_counter < 0x136) {
            h->action_ticks_counter++;
        } else {
            for (int k = 1; k <= DSY_CHAIN; k++) {
                if (k < 7) dsy_show(k, false);
            }
            euw(h, 0x174) = 0;                  // (the DS frees the tail models)
            h->action_state = 10;
            h->action_ticks_counter = 0;
        }
        s_dsyX.fade = (unsigned char)(0x1f - (((short)h->action_ticks_counter / 10) & 0x1f));
        break;
    case 10:
        h->action_ticks_counter++;
        if ((short)h->action_ticks_counter > 0x160) h->action_state = 0xb;
        break;
    default:
        break;
    }
    if (ew(h, 0x180) < 0x2c6) {
        ew(h, 0x180) = (short)(ew(h, 0x180) + 1);
        if ((ew(h, 0x180) & 0xf) == 0) eub(h, 0x184) = 3;
        if (((ew(h, 0x180) + 3) & 7) == 0 && ew(h, 0x180) < 600) eub(h, 0x184) = 3;
    }
    // The size: the head's +0xae = the size byte << 4, copied down the chain.
    // Ours: the model's own scale word (pad_ca), 0x1000 whole. GUESS that
    // ours scales as the DS's does; the tail parts are not scaled (their
    // matrices are written whole in dsy_tail_pose).
    *(unsigned short*)&h->pad_ca = (unsigned short)((unsigned int)eub(h, 0x16d) << 4);
    if (*(unsigned short*)&h->pad_ca >= 0xff0) *(unsigned short*)&h->pad_ca = 0;
    dsy_status_clear(h, 0xff, 0x10);
    dsy_status_set(h, 3, 0x10);
}

// 4: 0x204e300 - away: everything hidden, until the kind's "away" bit goes.
static void dsy_wait(Entity* h)
{
    for (int k = 1; k <= 5; k++) dsy_show(k, false);
    for (int k = 2; k <= DSY_CHAIN; k++) {
        Entity* c = dsy_ent(k);
        c->behavior_flags |= 0x80;
        if (k >= 7) c->status_flags = 0;
    }
    euw(h, 0x174) = 0;
    dsy_status_clear(h, 0xff, 0x10);
    dsy_status_set(h, 7, 0x10);
    if ((h->behavior_flags & 0x80) == 0) h->state = 1;
}

// 1: 0x204e468.
static void dsy_check(Entity* h)
{
    if ((h->behavior_flags & 0x80) != 0) {
        for (int k = 1; k <= 6; k++) dsy_show(k, false);
        for (int k = 7; k <= DSY_CHAIN; k++) dsy_ent(k)->status_flags = 0;
        euw(h, 0x174) = 0;
        dsy_status_clear(h, 0xff, 0x10);
        dsy_status_set(h, 6, 0x10);
        return;
    }
    s_dsyX.fade = 0x1f;
    if (h->ignore_player_flag == 0) dsy_select(h);
    dsy_actions(h);
    eu(h, 0x178) = eu(h, 0x84);
    if (h->health < 0) set_state_word(3);
    const unsigned char dust = eub(h, 0x171);
    if (dust != 0) {
        eub(h, 0x171) = (unsigned char)(dust - 1);
        if ((dust & 7) == 0) dsy_dust_puff(rand() & 1);
    }
}

// 0: 0x204e5e0 (with 0x204e174 and 0x204df50) - the set-up.
static void dsy_init(Entity* h)
{
    memset(&s_dsyX, 0, sizeof(s_dsyX));
    g_rebirthYawnHold = false;
    if ((h->behavior_flags & 4) != 0) h->id = 0x12;

    // 0x204e174
    h->health = (h->id == 0x12) ? 300 : 0x0bea;
    set_state_word(0x00010001);
    h->hit_state = 0;
    h->blend_counter = 0;
    *(unsigned short*)&h->pad_ca = 0;           // +0xae = 0x1000: whole
    eub(h, 0x16c) = 0x40;
    eub(h, 0x16d) = 0xff;
    eub(h, 0x16e) = 0;
    eub(h, 0x16f) = 0;
    eub(h, 0x170) = 0;
    eub(h, 0x171) = 0;
    ew(h, 0x172) = 0;
    euw(h, 0x174) = 0;
    ew(h, 0x176) = 0;
    eub(h, 0x17c) = 0;
    eub(h, 0x17d) = 0;
    eub(h, 0x17e) = 0;
    eub(h, 0x17f) = 0;
    ew(h, 0x180) = 0;
    eub(h, 0x182) = 0;
    eub(h, 0x183) = 0;
    eub(h, 0x184) = 0;
    eub(h, 0x185) = 0;
    if ((h->behavior_flags & 0x80) != 0) h->state = 4;
    h->scaMatrixData.field_00 = 0;
    h->Sca_info = (unsigned int)(uintptr_t)dsy_sca_info;
    *(short*)(uintptr_t)h->pSca_hit_data = 0;
    *(short*)((uintptr_t)h->pSca_hit_data + 4) = 0;
    *(short*)((uintptr_t)h->pSca_hit_data + 2) = *(short*)(h->Sca_info + 4);

    // Ours: the skeleton at rest, and the shadow as the PC's set-up makes it
    // (the DS's is its engine's, 0x2091624 sized 3.2).
    ResetJointTransforms();
    g_svecScratch.x = 0;
    g_svecScratch.y = 0;
    g_svecScratch.z = 0;
    g_animFrameIdSave = 0x00808080;
    FUN_004565f0(&g_svecScratch, (SVECTOR*)&h->pushVelocity, 1000, 1000);
    for (int i = 0; i < 15 && i < h->jointCount; i++) {
        JointStruct* j = &h->jointsStructs[i];
        if (i < 6) j->flags = (unsigned char)((j->flags & 0xF7) | 2);       // walked from the skeleton
        else j->flags = (unsigned char)((j->flags & 0xF5) | 0x50);          // placed by dsy_tail_pose
    }

    h->animationId = 0xff;
    h->animation_frame_id = 0;
    h->timing_control = 0;
    dsy_move(h, 2);
    dsy_step(0, 0x200);
    const bool entering = (h->behavior_flags & 0xf) == 0 || (h->behavior_flags & 0xf) == 4;
    if (entering) {
        h->status_flags |= 4;
        h->ignore_player_flag = 1;
        h->action_behavior = 5;
        h->action_state = 0;
        h->has_enter_switch_zone = 0;
    } else {
        h->has_enter_switch_zone = 1;
        eub(h, 0x16e) = 1;
        s_dsyX.moveEnded = 0;
        if (h->id == 0x0d) Flg_on((int)&g_ScenarioFlags, SCENARIO_FLAG_YAWN_BITE);
    }

    // 0x204e5e0: every node from 6 hidden; the fourteen entries behind the
    // head made (ours: the PC's clones of the head, two more of them), set
    // out behind it a quarter of a unit vector apart for the entrance.
    for (int k = 1; k <= 5; k++) dsy_show(k, true);
    h->jointsStructs[5].flags &= 0xFE;
    g_enemy_count = (unsigned char)(g_enemy_count + (DSY_CHAIN - 1));
    int px = h->scaMatrixData.localMatrix.t[0], pz = h->scaMatrixData.localMatrix.t[2];
    for (int k = 2; k <= DSY_CHAIN; k++) {
        Entity* c = dsy_ent(k);
        memcpy(c, h, 0x18c);
        // 0x204df50
        c->status_flags = 1;
        c->behavior_flags |= 1;
        c->Sca_info = (unsigned int)(uintptr_t)dsy_sca_info;
        c->health = h->health;
        c->state = 1;
        c->scd_target_ptr = (unsigned int)(uintptr_t)&h->jointsStructs[k - 1];     // its node (the PC's segments keep theirs here)
        if (entering) {
            px += (-RebirthEnemy_Sin(h->angle) * 0x400) >> 16;       // 0x2127bf4: (cos, sin) pairs; the x step is -sin >> 6
            pz += RebirthEnemy_Cos(h->angle) >> 6;
            c->scaMatrixData.localMatrix.t[0] = (short)px;
            c->scaMatrixData.localMatrix.t[2] = (short)pz;
            c->position.x = (short)px;
            c->position.z = (short)pz;
            c->has_enter_switch_zone = 0;
            if (k >= 7) c->status_flags = 0;
        } else {
            c->has_enter_switch_zone = 1;
            if (k >= 7) euw(h, 0x174) |= (unsigned short)(1 << (k - 7));
        }
    }
    eub(h, 0x16d) = 0xff;
    eub(h, 0x170) = 0;
    eub(h, 0x171) = 0;
}

// The DS's 0x204dc74: in room 0x1001 with camera 5 the body's entries have
// no camera zone unless the game byte 0x2143cc0 + 0xf is 1 or 2 (not found
// what that byte is - so this test is not ported, and the zones are kept).

// ---- the update (0x204e744) -------------------------------------------------
static void dsy_update(void)
{
    Entity* const e = ENTITY;
    if ((e->behavior_flags & 1) != 0) return;       // a chain entry: the head does everything
    if ((g_message_flags & 4) == 0) {
        dsy_zone(e);
        dsy_zones(e);
        return;
    }
    if (e->state != 0) dsy_collect_hits(e);
    if (e->state != 0) dsy_ranges(e);
    e->position.x = (short)e->scaMatrixData.localMatrix.t[0];
    e->position.y = (short)e->scaMatrixData.localMatrix.t[1];
    e->position.z = (short)e->scaMatrixData.localMatrix.t[2];
    switch (e->state) {
    case 0: dsy_init(e); break;
    case 1: dsy_check(e); break;
    case 2: dsy_damaged(e); break;
    case 3: dsy_die(e); break;
    case 4: dsy_wait(e); break;
    }
    if (e->action_behavior < 5 || e->action_behavior > 7) dsy_zone(e);
    dsy_chain(e);
    dsy_zones(e);
    if (e->state != 4) {
        if (g_playerDisplacement == 0) {
            const unsigned char c = eub(e, 0x183);
            if (c != 0) {
                eub(e, 0x183) = (unsigned char)(c - 1);
                // (the DS clears the count only if the cooldown was 0 before
                // the step - it never is here; copied as written)
            }
        } else {
            eub(e, 0x182) = (unsigned char)(eub(e, 0x182) + 1);
            eub(e, 0x183) = 0x14;
        }
    }
    for (int n = (signed char)eub(e, 0x184); n > 0; n--) dsy_splash();
    if (s_dsyX.hitMask != 0) {
        for (int k = 1; k < 0x10; k++) {
            if (((s_dsyX.hitMask >> (k - 1)) & 1) != 0) {
                g_playerPosScratch.x = 0;
                g_playerPosScratch.y = 0;
                g_playerPosScratch.z = 0;
                dsy_spray(k, 0);
            }
        }
    }
    eub(e, 0x184) = 0;
    s_dsyX.hitMask = 0;
    if (eub(e, 0x185) != 0) eub(e, 0x185) = (unsigned char)(eub(e, 0x185) - 1);
    dsy_tail_pose(e);
}

// ============================================================================
// RebirthYawn_PlayerSwallowed - 0x204ac64, the handler the DS Yawn's set-up
// puts in the player's state-7 table (0x213ae98 [0xd], through the jump at
// 0x204aee0). The player's side of the swallow: move 0x8051, started with
// blend 3 and stepped each update; when the Yawn's frame reaches 0x16 the
// mouth has closed (phase 2); a Yawn killed before that lets the player go.
// In phases 2 and 3 the player faces as the Yawn does and is drawn where its
// mouth is (dsy_carry_player; the DS writes the player model's node matrix
// from the Yawn's - not ported, the place is set instead) until it is gone.
// False: not a DS Yawn's hold - the PC's routine runs.
// ============================================================================
bool RebirthYawn_PlayerSwallowed(void)
{
    if (!g_rebirthYawnHold || g_playerEntity.animationId != 7 || g_playerEntity.animFrameId != 0x0d) return false;
    Entity* const y = g_EnemiesList;
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.action_state = 1;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.attackAnim = 2;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.isBeingAttackedFlag = 1;
        Rebirth_Play(0x8051);
        // falls into 1
    case 1:
        Rebirth_Step(0, 0x400);
        if (y->animation_frame_id == 0x16) g_playerEntity.action_state = 2;
        if (y->health < 0) {
            g_playerEntity.animationId = 1;
            g_playerEntity.animFrameId = 0;
            g_playerEntity.action_behavior = 0;
            g_playerEntity.action_state = 0;
            g_playerEntity.flags &= 0xf9;
            g_playerEntity.isBeingAttackedFlag = 0;
            g_rebirthYawnHold = false;
        }
        break;
    case 2:
        g_playerEntity.directionAngle = (unsigned short)y->angle;
        if (Rebirth_Step(0, 0x400) != 0) g_playerEntity.action_state++;
        g_playerEntity.zoneFlags |= 0x80;
        break;
    case 3:
        Rebirth_Step(0, 0x400);
        g_playerEntity.directionAngle = (unsigned short)y->angle;
        g_playerEntity.zoneFlags |= 0x80;
        break;
    }
    if (s_dsyX.playerGone != 0) {
        // DS: the player's entry is switched off. Ours: every part hidden.
        JointStruct* pj = g_playerEntity.jointsStructs;
        for (int i = 0; i < 15; i++) pj[i].flags &= 0xfe;
    }
    return true;
}
