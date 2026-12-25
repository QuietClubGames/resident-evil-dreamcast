// ============================================================================
// RebirthPlant42.inc - REBIRTH MODE: Deadly Silence's Plant 42 (DS 0x203343c-
// 0x2039d10; update 0x2039238, kind table 0x211d024 entry 8). Included at the
// end of Plant42.cpp; entered from plant42_update while DSP is true. Every
// routine here is the DS twin of the PC routine named beside it; Research/
// DS_Rebirth/plant42_diff.md lists each difference with the DS code.
//
// What the DS did to the plant, in short: the vine's procedural lean (the
// PC's angle_z steps and head-height tests) is gone - the DS's own 14 moves
// carry the motion, one frame an update (0x20755b4), and the attacks are
// timed on the move's frame; the flower and the root ball are ONE entity of
// the enemy list (kind 0x1a, model em0801: nodes hontai and ne) with its
// states in table 0x211c830; the held player is not turned with the vine but
// set at its tip on his hips, in his own DS moves (0x8053-0x8056, 0x8072).
//
// How the DS's pieces sit in our engine:
//   - a move: RebirthEnemy_Play / dsp_step (REBIRTH/RBPLANT.ANM, the 14 moves
//     of em0800 on the PC model's 16 parts; DS node n is part n - 1);
//   - the DS body fields are the PC's 0x10 lower from +0x17c on (0x17c bytes
//     -> 0x16c ...), the rest as every enemy (+0x90 state -> 0x84, +0xa8 ->
//     0xc4, +0xae -> 0xca); +0x198 (the death's tumble) is position.pad,
//     +0x46 angle_z; +0x19a is written by half the routines and read by the
//     death's node matrix only, where it is 0 - kept in a side table;
//   - kind 0x1a is the PC's two clones (flower, root ball): the flower clone
//     holds the DS entity's fields (+0x40 vines left -> 0x70, +0x48 -> 0x78,
//     +0x17c.. scales -> 0x16c..), its state numbered as the DS's (1 idle, 2
//     shrivel, 3 fall); the root ball clone is drawn at the DS's +0x188 scale.
//
// DS sounds (0x20b8210 / 0x20b8110, numbers 0x84-0x93 of its enemy archive)
// are played as the PC sound of the same use (dsp_snd3d); 0x8f, 0x90 and 0x93
// have no PC twin and are not played.
// ============================================================================

// The DS player's calls (RebirthPlayer.cpp).
bool Rebirth_PlayerDS(void);
int  Rebirth_Side(void);                                            // 0x20ad9a8: 1 the women
void Rebirth_Play(int move);                                        // 0x20adad0
int  Rebirth_Step(unsigned int mode, int blendStep);                // 0x20adcf8
void Rebirth_SetFrame(int f);
void Rebirth_SetEnd(void);

// Set where the DS plant (or its room's script, through the plant's scene
// behaviours) puts the player in state 6 or 7, frame id 8; the two player
// handlers below answer only while it is set.
bool g_rebirthPlantHold = false;

// +0x19a of each vine and of the flower entity (see the head note).
static short s_dspPitch[30];
static short s_dspCorePitch = 0;
static int   s_dspRootScale = 0;            // the flower entity's +0x188: the root ball's scale
static int   s_dspKnockAngle = 0;           // 0x2137340 + 0x14: the facing a sweep throws the player along
static short s_dspPlayerTick = 0;           // the player's +0xa8 in the sweep's throw

static inline short& dsp_pitch(void)
{
    const int i = (int)(ENTITY - g_EnemiesList);
    return s_dspPitch[(i >= 0 && i < 30) ? i : 0];
}

// DS node n of em0800 (EM0800, obj1 .. obj16): node 0 the plant itself, node
// n part n - 1. 0x209fbf0(n) leaves the node's matrix at 0x27e009c and its
// place at 0x27e00b0.
static inline void* dsp_nm(int node)
{
    if (node <= 0) return (void*)&ENTITY->scaMatrixData.localMatrix;
    return (void*)jw(node - 1);
}
// The node's place is the model's own: 0x209fbf0 does not scale it by +0xae
// (ours 0xca) - only the drawing is scaled (0x1ffa014). Ours are the drawn
// joints', so the scale comes back out about the plant's place, as the
// Tiger's dst_node_place does. A vine is drawn at 0xd0c: with the drawn tip,
// the reach (behaviour 3) never saw the tip come down into its window and
// always gave up at its 60 updates - on the DS running it goes on to the
// grab's wait at 50 (room 40C, 21 Nov). Eight places in turn, so a test of
// two nodes in one expression has both.
static inline int* dsp_np(int node)
{
    if (node <= 0) return &ENTITY->scaMatrixData.localMatrix.t[0];
    const int* const t = jwt(node - 1);
    const int s = (int)euw(ENTITY, 0xca);
    if (s == 0 || s == 0x1000) return const_cast<int*>(t);
    static int places[8][3];
    static unsigned int next = 0;
    int* const out = places[next++ & 7];
    const int* const at = &ENTITY->scaMatrixData.localMatrix.t[0];
    for (int k = 0; k < 3; k++) out[k] = at[k] + (int)(((long long)(t[k] - at[k]) * 0x1000) / s);
    return out;
}

// The DS player's nodes (EM2000: mune, L_ude, L_hiji, L_te, R_ude, R_hiji,
// R_te, atama, koshi, L_momo, L_sune, L_asi, R_momo, R_sune, R_asi) as our
// parts.
static const signed char s_dspPlayerNode[16] = { -1, 0, 9, 10, 11, 12, 13, 14, 1, 2, 3, 4, 5, 6, 7, 8 };
static inline void* dsp_pm(int node)
{
    return (void*)&g_playerEntity.jointsStructs[s_dspPlayerNode[node & 15] < 0 ? 0 : s_dspPlayerNode[node & 15]].world;
}

// The four words at 0x27e0090 the DS copies into its place scratch before an
// effect: the PC's *(g_deadMoveValue + 0x14).
static inline void dsp_spawn(void)
{
    g_playerPosScratch = *reinterpret_cast<VECTOR*>(static_cast<uintptr_t>(g_deadMoveValue) + 0x14);
}

// 0x20334a0(matrix, group): billboard type 0 of the group, the blood colour
// or'd in (0x20182bc; ours does that inside Effect_CreateBillboard). The PC
// plant asks for groups 0x18 / 0x1b / 0x1c - the same three (0, 3, 4) with a
// fixed colour.
static void dsp_spray(void* matrix, int group)
{
    Effect_CreateBillboard(0, (unsigned char)(group & 7), 0, matrix, &g_playerPosScratch, 0);
}

// 0x20b8210(5, n, place, 0): a DS plant sound at a place, as the PC sound of
// the same use (Play3DSnd(2, k)): 0x85 the hiss (1), 0x86 the hit (2), 0x87
// the sweep (3), 0x88 the knock (4), 0x89 / 0x8a the grab (5 / 6), 0x8c the
// thud (8), 0x92 the death (9); the player's 0x8d / 0x8e cry (0x17 / 0x18)
// and 0x91 landing (0x1a). Matched use for use, not from a table.
// Not ported: 0x8f (the kill's bite), 0x90, 0x93 (the thrown player against
// a wall, sliding) - no PC sound of that use.
static void dsp_snd3d(int ds, int* place)
{
    int k;
    switch (ds) {
    case 0x85: k = 1; break;
    case 0x86: k = 2; break;
    case 0x87: k = 3; break;
    case 0x88: k = 4; break;
    case 0x89: k = 5; break;
    case 0x8a: k = 6; break;
    case 0x8c: k = 8; break;
    case 0x92: k = 9; break;
    case 0x8d: k = 0x17; break;
    case 0x8e: k = 0x18; break;
    case 0x91: k = 0x1a; break;
    default: return;
    }
    Play3DSnd(2, (unsigned char)k, 0, (int)place);
}

// 0x20b8110(n, 0): 0x84 the flower's pulse (the PC's Snd_em(0)), 0x8b the
// wither's groan (Snd_em(7)), 0x8c the thud.
static void dsp_snd(int ds)
{
    if (ds == 0x84) Snd_em(0);
    else if (ds == 0x8b) Snd_em(7);
    else if (ds == 0x8c) Play3DSnd(2, 8, 0, (int)&ENTITY->scaMatrixData.localMatrix.t[0]);
}

static inline int* dsp_player_place(void) { return &g_playerEntity.scaMatrixData.localMatrix.t[0]; }

// 0x205590c(e, move): another move, from its frame 0; the same again is left.
static inline void dsp_move(int move) { RebirthEnemy_Play(move); }

// 0x20755b4(mode, blend step): the hold counter (+0xa3) runs down but holds
// nothing - the pose, then one step. (0x2075738, the idle's, holds the frame
// while +0xa3 counts: RebirthEnemy_Step as it is.)
static int dsp_step(unsigned int mode, int blendStep)
{
    if (ENTITY->timing_control != 0) ENTITY->timing_control--;
    const unsigned char held = ENTITY->timing_control;
    ENTITY->timing_control = 0;
    const int done = RebirthEnemy_Step(mode, blendStep);
    ENTITY->timing_control = held;
    return done;
}

static inline void dsp_anim_reset(int blend, int animation)
{
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control = 0;
    ENTITY->blend_counter = (unsigned char)blend;
    ENTITY->animationId = (unsigned char)animation;
}

// 0x20ad71c(kind, n): n off the player's health (no harder second game on the
// DS); true when it killed. Every caller then makes the health 1 (0x20ad70c).
static void dsp_hurt_player(int n)
{
    g_playerEntity.health = (short)(g_playerEntity.health - n);
    if (g_playerEntity.health < 0) g_playerEntity.health = 1;
}

// 0x20ad804: the player can be caught (as RebirthZombie3.inc dsz_player_free;
// the two bytes at 0x2147cc0 + 0x542 / + 0x543 the DS also wants 0 are not
// mapped).
static bool dsp_player_free(void)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return false;
    if (g_playerEntity.health < 0) return false;
    if (g_playerEntity.animationId != 1) return false;
    return (g_main_state_flags & 0x01000900) == 0;
}

static inline void dsp_player_state(int a, int f, int b, int s)
{
    g_playerEntity.animationId     = (unsigned char)a;
    g_playerEntity.animFrameId     = (unsigned char)f;
    g_playerEntity.action_behavior = (unsigned char)b;
    g_playerEntity.action_state    = (unsigned char)s;
    g_rebirthPlantHold = (a == 6 || a == 7);
}

// The tail three attacks end with (0x2037694 and its copies): the vine's hit
// byte is 1 while the flower has more than one vine left, else 0.
static void dsp_rearm(void)
{
    Entity* body = plant42_body();
    ENTITY->hit_state = ((ENTITY->behavior_flags & 1) == 0 && body != NULL && 1 < ew(body, 0x70)) ? 1 : 0;
}

// ----------------------------------------------------------------------------
// 0x2033540 - the held player set at the vine's tip. The PC turns the player's
// whole matrix with the joint (plant42_hold_player and the capture matrix);
// the DS only PLACES him: node 0xf's place, less his hips' place in his own
// model (0x1ff9190(player, 9) x 18 / 5.5) turned to face the plant, plus a
// fixed offset along the hips' own x (table 0x211c840: -480, or +650 in the
// fight) turned the same way. In the fight Chris is also faced 0x180 short of
// the line from the plant.
// GUESS: the hips' model place is taken as our hip joint's world place put
// back through the player's facing - the DS's own scale for it (x 18 / 5.5)
// was not followed further.
// ----------------------------------------------------------------------------
static void dsp_hold_player(void)
{
    if (ENTITY->jointsStructs == NULL || g_playerEntity.jointsStructs == NULL) return;
    g_playerEntity.zoneFlags |= 0x80;
    const int ang = getAngleTowardsTarget(g_playerEntity.scaMatrixData.localMatrix.t[0],
                                          g_playerEntity.scaMatrixData.localMatrix.t[2]);
    if ((ENTITY->behavior_flags & 0x40) != 0 && (g_playerEntity.id & 1) == 0) {
        g_playerEntity.directionAngle = (short)(ang - 0x180);
    }
    const int* tip = dsp_np(0xf);

    MATRIX* pm = &g_playerEntity.scaMatrixData.localMatrix;
    MATRIX* hips = reinterpret_cast<MATRIX*>(&g_playerEntity.jointsStructs[2].world);
    MATRIX back;
    matrix_to_short_array(pm, &back);
    back.t[0] = back.t[1] = back.t[2] = 0;
    VECTOR off;
    off.x = hips->t[0] - pm->t[0];
    off.y = hips->t[1] - pm->t[1];
    off.z = hips->t[2] - pm->t[2];
    off.pad = 0;
    ApplyMatrixLV(&back, &off, &off);
    MATRIX hipTurn;
    MulMatrix0(&back, hips, &hipTurn);

    SVECTOR r;
    r.x = 0; r.y = (short)((ang + 0x800) & 0xfff); r.z = 0; r.pad = 0;
    MATRIX face;
    face.t[0] = face.t[1] = face.t[2] = 0;
    RotMatrix(&r, &face);

    VECTOR v;
    ApplyMatrixLV(&face, &off, &v);
    VECTOR k;
    k.x = ((ENTITY->behavior_flags & 0x40) != 0) ? 650 : -480;
    k.y = 0; k.z = 0; k.pad = 0;
    ApplyMatrixLV(&hipTurn, &k, &k);
    ApplyMatrixLV(&face, &k, &k);

    pm->t[0] = tip[0] - v.x + k.x;
    pm->t[1] = tip[1] - v.y + k.y;
    pm->t[2] = tip[2] - v.z + k.z;
}

// 0x20334e4 - the grab's first ten frames: a third of the way kept from where
// the player stood (x and z; the height is the hold's at once).
static void dsp_approach_player(void)
{
    const int ox = g_playerEntity.scaMatrixData.localMatrix.t[0];
    const int oz = g_playerEntity.scaMatrixData.localMatrix.t[2];
    dsp_hold_player();
    g_playerEntity.scaMatrixData.localMatrix.t[0] = (ox + g_playerEntity.scaMatrixData.localMatrix.t[0] * 2) / 3;
    g_playerEntity.scaMatrixData.localMatrix.t[2] = (oz + g_playerEntity.scaMatrixData.localMatrix.t[2] * 2) / 3;
}

// 0x203343c - a vine dies or the flower does while the player is in the hold
// (state 6, frame id 8, behaviour 1): he is let go - to fall (sub-state 0xc)
// from above 500, else straight to his feet (9).
static void dsp_release_player(void)
{
    if (g_playerEntity.animationId != 6 || g_playerEntity.animFrameId != 8 ||
        g_playerEntity.action_behavior != 1) return;
    if (g_playerEntity.scaMatrixData.localMatrix.t[1] < -500) {
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 0xc;
    } else {
        g_playerEntity.scaMatrixData.localMatrix.t[1] = 0;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 9;
    }
}

// The last vine's payoff (0x2038448 / 0x2038808): the PC's plant42_award_kill
// (the same flag 0x29, message bit and list walk), then the held player let go.
static void dsp_award_kill(void)
{
    plant42_award_kill();
    dsp_release_player();
}

// ============================================================================
// The behaviours - table 0x211c8ac (ten entries; the PC's selector slots
// 10-15 are not on the DS).
// ============================================================================

// 0x2037bf0 - behaviour 0, the idle sway (plant42_behavior_idle). DS: one of
// moves 0 / 1 / 2 (table 0x211c800) looping under 0x2075738, blend 0x1f /
// 0x80; a new one when the 15-30 update timer runs out; no lean, no head-
// height test; the turn (the random drift, then 8 toward the player) outside
// the fight only.
static void dsp_behavior_idle(void)
{
    static const unsigned char kAnims[11] = { 2, 3, 4, 5, 6, 9, 10, 11, 12, 13, 15 };   // 0x211c818
    static const unsigned char kMoves[8]  = { 0, 2, 1, 2, 1, 0, 0, 2 };                  // 0x211c800

    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        p42_ticks() = (short)((rand() & 0xf) + 0xf);
        ENTITY->blend_counter = 0x1f;
        eb(ENTITY, 0x16c) = (signed char)(rand() & 0xf);
        eb(ENTITY, 0x16d) = (signed char)(rand() & 7);
        eb(ENTITY, 0x16c) = (signed char)(eb(ENTITY, 0x16c) - eb(ENTITY, 0x16c) * (rand() & 2));
        eb(ENTITY, 0x16d) = (signed char)(eb(ENTITY, 0x16d) - eb(ENTITY, 0x16d) * (rand() & 2));
        ENTITY->angle = (short)((ENTITY->angle - (eb(ENTITY, 0x16c) / 2)) & 0xfff);
        dsp_pitch() = (short)(dsp_pitch() - (eb(ENTITY, 0x16d) / 2));
        // falls into 1
    case 1:
        if (RebirthEnemy_Step(1, 0x80) != 0) ENTITY->action_state = 0;      // (3, then 0, in the same update)
        break;
    case 2:
    case 3:
        ENTITY->action_state = 0;
        break;
    default:
        break;
    }

    if ((ENTITY->behavior_flags & 0x40) == 0) {
        ENTITY->angle = (short)((ENTITY->angle + eb(ENTITY, 0x16c)) & 0xfff);
        entity_rotate_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 8);
    }

    const short t = p42_ticks();
    p42_ticks() = (short)(t - 1);
    if (t == 0) {
        ENTITY->animation_frame_id = 0;
        ENTITY->blend_counter = 0x1f;
        ENTITY->animationId = kAnims[rand() % 10];
        dsp_move(kMoves[rand() & 7]);
    }
}

// 0x203770c - the sweep's contact test (plant42_sweep_hit). DS: the reach
// window is the PC's (3500 for kind 5, the PC 0xdac = 3500 too); then, where
// the PC asks the turn to the player against the sweep speed, the DS asks
// whether the player's bearing lies in the arc the HEAD (node 0xf) crossed in
// this update's frame, 0x28 wider at the trailing end. Which way he is thrown
// is the PC's choice (facing against side); 16 off, no harder second game.
// Not ported: 0x20ad960 (the thrown player's weapon put away).
static void dsp_sweep_hit(int before)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return;
    unsigned int reach = (ENTITY->behavior_flags == 5) ? p42_dist() - 3500 : p42_dist() - 2000;
    if ((reach & 0xffff) >= 0x157c) return;

    const int* head = dsp_np(0xf);
    const int now = getAngleTowardsTarget(head[0], head[2]);
    unsigned int span;
    int from;
    if (eb(ENTITY, 0x174) == 0) {
        span = (unsigned int)((before + 0x28) - now);
        from = now;
    } else {
        from = (int)(short)((before - 0x28) & 0xfff);
        span = (unsigned int)(now - from);
    }
    span &= 0xfff;
    const int toPlayer = getAngleTowardsTarget(g_playerEntity.scaMatrixData.localMatrix.t[0],
                                               g_playerEntity.scaMatrixData.localMatrix.t[2]);
    if ((unsigned int)((toPlayer - from) & 0xfff) > span) return;

    ENTITY->action_state = 6;
    ENTITY->angle += 0x400;
    const unsigned int facing = is_facing_toward_entity(&g_playerEntity) & 0xff;
    ENTITY->angle -= 0x400;
    g_playerEntity.isBeingAttackedFlag = 1;

    const bool side = (eb(ENTITY, 0x174) != 0);
    const short turn = (short)(ENTITY->angle + (facing != 0 ? 0x400 : -0x400));
    if ((facing != 0) == side) {
        // thrown: the DS player's behaviour 2 from sub-state 5
        dsp_player_state(6, 8, 2, 5);
        s_dspKnockAngle = turn;
        dsp_snd3d(0x86, dsp_np(0xf));
    } else {
        // knocked back: behaviour 0
        dsp_player_state(6, 8, 0, 0);
        g_playerEntity.directionAngle = turn;
        dsp_snd3d(0x88, dsp_np(0xf));
    }
    dsp_hurt_player(0x10);
}

// 0x20379f0 - behaviour 1, the sweep (plant42_behavior_sweep). DS: one move -
// 0xd from the player's left, 10 from his right (the side by the turn's sign)
// - run through once: to frame 0x1d at blend 0x100, then at 0x400 with the
// contact test every update until frame 0x25 (the whoosh), then to its end.
// No turn steps, no speed word: the move swings the vine.
static void dsp_behavior_sweep(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        dsp_anim_reset(0xf, 0xc);
        p42_ticks() = 0x32;
        // GUESS: the turn test's step is not set at this call (the register
        // holds the place pointer); only the sign is used. 1, as the PC.
        if ((short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 1) < 0) {
            eb(ENTITY, 0x174) = 0;
            dsp_move(0xd);
        } else {
            eb(ENTITY, 0x174) = 1;
            dsp_move(10);
        }
        // falls into 1
    case 1:
        dsp_step(0, 0x100);
        if (RebirthEnemy_Position() > 0x1c) ENTITY->action_state = 2;
        break;
    case 2:
    case 3:
    case 4:
        ENTITY->action_state = 5;
        // falls into 5
    case 5: {
        const int* head = dsp_np(0xf);
        const int before = getAngleTowardsTarget(head[0], head[2]);
        dsp_step(0, 0x400);
        dsp_sweep_hit(before);
        if (RebirthEnemy_Position() > 0x24) {
            ENTITY->action_state = 6;
            dsp_snd3d(0x87, dsp_np(0xf));
        }
        break;
    }
    case 6:
        if (dsp_step(0, 0x400) != 0) ENTITY->action_state = 7;
        break;
    case 7:
        set_state_word(1);
        p42_step() = 0;
        break;
    default:
        break;
    }
}

// 0x203744c - behaviour 2, the acid spit (plant42_behavior_spit). DS: move 9
// once at blend 0x100, the hit tried on its frames 0x21-0x25 only - the spit
// node (0x10) within 1200 of the player on x and on z and above 2500, with
// the player free (0x20ad804) - 8 off; then move 0 once round and back to
// idle. No lean, no recoil steps.
static void dsp_behavior_spit(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->hit_state = 1;
        dsp_anim_reset(0xf, 7);
        dsp_move(9);
        // falls into 1
    case 1: {
        if (dsp_step(0, 0x100) != 0) {
            ENTITY->action_state = 2;
            dsp_snd3d(0x85, dsp_np(0xf));
            return;
        }
        Entity* body = plant42_body();
        g_playerDisplacement = (int)(body ? (unsigned int)body->hit_state : 0u) * 0x20 + 0x10;
        turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, (short)g_playerDisplacement);
        dsp_spawn();
        if (!dsp_player_free()) return;
        if (ENTITY->animation_frame_id <= 0x20 || ENTITY->animation_frame_id >= 0x26) return;
        const int* spit = dsp_np(0x10);
        // 0x20d95c4: within 0x4b0 either way on x and on z (16-bit sums)
        if ((unsigned int)(0x4b0 * 2) < ((unsigned int)(0x4b0 + (g_playerEntity.scaMatrixData.localMatrix.t[0] - spit[0])) & 0xffffu)) return;
        if (((unsigned int)(0x4b0 + (g_playerEntity.scaMatrixData.localMatrix.t[2] - spit[2])) & 0xffffu) > (unsigned int)(0x4b0 * 2)) return;
        if (!(spit[1] > -2500)) return;
        g_playerEntity.isBeingAttackedFlag = 1;
        *(unsigned int*)&g_playerEntity.animationId = 0x00640002;       // state 2, behaviour 100
        dsp_hurt_player(8);
        dsp_snd3d(0x86, dsp_np(0xf));
        return;
    }
    case 2:
        ENTITY->action_state = 3;
        ENTITY->animation_frame_id = 0;
        ENTITY->blend_counter = 0xf;
        ENTITY->animationId = 2;
        dsp_move(0);
        // falls into 3
    case 3:
        if (dsp_step(1, 0x100) != 0) ENTITY->action_state = 4;
        return;
    case 4:
        set_state_word(1);
        dsp_rearm();
        return;
    default:
        return;
    }
}

// 0x2036e28 - behaviour 3: reach, grab, lift (plant42_behavior_move). DS:
// the reach is move 3 run BACKWARDS from its end (blend 0x100) while the vine
// turns as the PC's; the wait for the grab is the same move forwards (0x80);
// the grab needs the player on the floor, not hurt (status bit 8 clear), the
// turn test at -0x20, and node 0xf within 800 or node 0xd within 500 (x plus
// z); then move 4 at 0x400 with the player drawn in over its first ten frames
// (0x20334e4), his cry on frame 8. The give-up is move 2 for 20 updates. The
// writes to the lean (+0x19a) are kept; nothing reads them.
static void dsp_behavior_move(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        p42_step() = 8;
        dsp_anim_reset(0xf, 8);
        p42_ticks() = 0x3c;
        dsp_move(3);
        RebirthEnemy_SetEnd();
        // falls into 1
    case 1: {
        const short t = p42_ticks();
        p42_ticks() = (short)(t - 1);
        if (t == 0) ENTITY->action_state = 5;
        ENTITY->angle -= 0x28;
        ENTITY->angle += (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x10);
        ENTITY->angle += 0x28;
        dsp_step(2, 0x100);
        const int headY = dsp_np(0xf)[1];
        if (headY < -2500) {
            dsp_pitch() += 0x10;
        } else if (headY < -499) {
            if (p42_ticks() < 0x1e) {
                ENTITY->action_state = 2;
                p42_ticks() = 0x3c;
            }
        } else {
            dsp_pitch() -= 0x10;
        }
        break;
    }
    case 2: {
        ENTITY->angle -= 0x30;
        ENTITY->angle += (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x10);
        ENTITY->angle += 0x30;
        const short t = p42_ticks();
        p42_ticks() = (short)(t - 1);
        bool grab = false;
        if (t == 0 || g_playerEntity.isBeingAttackedFlag != 0) {
            ENTITY->action_state = 5;
        } else if ((g_playerEntity.healthStatusFlags & 8) == 0 &&
                   g_playerEntity.scaMatrixData.localMatrix.t[1] == 0 &&
                   (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x20) == -0x20) {
            g_playerDisplacement =
                abs(g_playerEntity.scaMatrixData.localMatrix.t[0] - dsp_np(0xf)[0]) +
                abs(g_playerEntity.scaMatrixData.localMatrix.t[2] - dsp_np(0xf)[2]);
            player_distance_z =
                abs(g_playerEntity.scaMatrixData.localMatrix.t[0] - dsp_np(0xd)[0]) +
                abs(g_playerEntity.scaMatrixData.localMatrix.t[2] - dsp_np(0xd)[2]);
            grab = ((int)g_playerDisplacement < 800 || player_distance_z < 500);
        }
        if (!grab) {
            dsp_step(0, 0x80);
            break;
        }
        ENTITY->action_state = 3;
        ENTITY->hit_state = 1;
        dsp_anim_reset(3, 0xe);
        dsp_move(4);
        dsp_player_state(6, 8, 1, 0);
        g_playerEntity.isBeingAttackedFlag = 1;
        g_playerEntity.flags |= 2;
        dsp_snd3d(0x89, dsp_np(0xf));
        dsp_snd3d(0x8a, dsp_np(0xf));
        // falls into 3
    }
    case 3:
        if (ENTITY->animation_frame_id < 10) {
            dsp_approach_player();
            if (ENTITY->animation_frame_id == 8) dsp_snd3d(Rebirth_Side() != 0 ? 0x8e : 0x8d, dsp_player_place());
        } else {
            dsp_hold_player();
        }
        if (-2000 < dsp_np(0xf)[1]) dsp_pitch() -= 0x10;
        if (dsp_step(0, 0x400) != 0) ENTITY->action_state = 4;
        break;
    case 4:
        set_state_word(0x00040101);                     // -> behaviour 4
        break;
    case 5:
        p42_ticks() = 0x14;
        ENTITY->action_state = 6;
        dsp_anim_reset(0x1f, 5);
        dsp_move(2);
        // falls into 6
    case 6: {
        const short t = p42_ticks();
        p42_ticks() = (short)(t - 1);
        if (t == 0) ENTITY->action_state = 7;
        ENTITY->angle += 8;
        dsp_step(1, 0x80);
        break;
    }
    case 7:
        set_state_word(1);
        dsp_rearm();
        ENTITY->animation_frame_id = 0;
        ENTITY->animationId = 9;
        dsp_move(0);
        break;
    default:
        break;
    }
}

// 0x2036af4 - behaviour 4: held aloft, then dropped (plant42_behavior_hold).
// DS: move 5 once (0x400) with the player held; the kill takes over when his
// health is under 21 (the PC: 40); else move 7 for twenty frames and the
// drop - the DS player's behaviour 2 from 0, his height made 0 at once, 20
// off (no harder second game); then the rest of move 7, and move 0 for nine
// updates. No capture matrix, no lean, no squeeze count.
static void dsp_behavior_hold(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        ENTITY->animation_frame_id = 0;
        p42_step() = 0x18;
        dsp_move(5);
        // falls into 1
    case 1:
        if (dsp_step(0, 0x400) != 0) ENTITY->action_state = 2;
        dsp_hold_player();
        return;
    case 2:
        ENTITY->action_state = 3;
        dsp_anim_reset(0x3f, 0xf);
        if (g_playerEntity.health < 0x15) {
            set_state_word(0x00080101);                 // -> behaviour 8, the kill
            return;
        }
        // falls through 3 - 6
    case 3:
    case 4:
    case 5:
    case 6:
        ENTITY->action_state = 7;
        dsp_anim_reset(3, 0);
        dsp_move(7);
        p42_step() = 8;
        // falls into 7
    case 7:
        if (0x13 < ENTITY->animation_frame_id) {
            ENTITY->action_state = 8;
            dsp_snd3d(0x91, dsp_player_place());
            dsp_player_state(6, 8, 2, 0);
            g_playerEntity.flags &= 0xfd;
            g_playerEntity.zoneFlags &= 0x7f;
            g_playerEntity.scaMatrixData.localMatrix.t[1] = 0;
            g_playerEntity.health = (short)(g_playerEntity.health - 0x14);     // 0x20ad71c(kind, 0x14): the result is not looked at
            return;
        }
        dsp_step(0, 0x400);
        dsp_hold_player();
        return;
    case 8:
        if (dsp_step(0, 0x400) == 0) return;
        ENTITY->action_state = 9;
        p42_ticks() = 8;
        dsp_anim_reset(0x1f, 3);
        dsp_move(0);
        // falls into 9
    case 9: {
        dsp_step(1, 0x80);
        const short t = p42_ticks();
        p42_ticks() = (short)(t - 1);
        if (t == 0) ENTITY->action_state = 10;
        return;
    }
    case 10:
        set_state_word(1);
        dsp_rearm();
        return;
    default:
        return;
    }
}

// 0x203681c - behaviour 5, the scripted grab (plant42_behavior_grab_alt). DS:
// the vine's scale made 0xd0c; move 3 backwards for 30 updates turning as the
// PC; then move 4 (the player drawn in as in behaviour 3), move 5, and move 6
// when that ends - each with the player held.
static void dsp_behavior_grab_alt(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        p42_ticks() = 0x1e;
        euw(ENTITY, 0xca) = 0xd0c;
        dsp_anim_reset(0x1f, 8);
        dsp_move(3);
        RebirthEnemy_SetEnd();
        // falls into 1
    case 1: {
        ENTITY->angle -= 0x30;
        ENTITY->angle += (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x10);
        ENTITY->angle += 0x30;
        dsp_step(2, 0x80);
        const short t = p42_ticks();
        p42_ticks() = (short)(t - 1);
        if (t == 0) {
            ENTITY->action_state = 2;
            dsp_anim_reset(3, 0xe);
            dsp_move(4);
            dsp_snd3d(0x89, dsp_np(0xf));
            dsp_snd3d(0x8a, dsp_np(0xf));
        }
        break;
    }
    case 2:
        if (dsp_step(0, 0x400) != 0) ENTITY->action_state = 3;
        g_rebirthPlantHold = true;
        if (ENTITY->animation_frame_id < 10) {
            dsp_approach_player();
            if (ENTITY->animation_frame_id == 8) dsp_snd3d(Rebirth_Side() != 0 ? 0x8e : 0x8d, dsp_player_place());
        } else {
            dsp_hold_player();
        }
        break;
    case 3:
        ENTITY->action_state = 4;
        g_playerEntity.flags |= 2;
        // falls into 4
    case 4:
        if (dsp_step(0, 0x400) != 0) {
            ENTITY->action_state = 5;
            ENTITY->animation_frame_id = 0;
            ENTITY->blend_counter = 0;
            dsp_move(5);
        }
        dsp_hold_player();
        break;
    case 5:
        if (dsp_step(0, 0x400) != 0) {
            ENTITY->animation_frame_id = 0;
            dsp_move(6);
        }
        dsp_hold_player();
        break;
    default:
        break;
    }
}

// 0x2036798 - behaviour 6, the player held still (plant42_behavior_suspend).
// DS: move 6 looping at 0x400 with the player held; no hand-made hold turn
// for Chris, no sway words.
static void dsp_behavior_suspend(void)
{
    if (ENTITY->action_state == 0) {
        ENTITY->action_state = 1;
        dsp_anim_reset(0, 0xe);
        dsp_move(6);
    } else if (ENTITY->action_state != 1) {
        return;
    }
    g_rebirthPlantHold = true;
    dsp_step(1, 0x400);
    dsp_hold_player();
}

// 0x203649c - behaviour 7, the scripted release (plant42_behavior_release).
// DS: move 7, the player put in the hold (behaviour 1) with the grab sound
// and his cry; twenty frames on he is dropped - behaviour 2 from 0, at the
// PC's fixed place (0x1757, 0, 0x3bbd, facing 0x499) - and the move runs out;
// then move 0 once round and the scene state again.
static void dsp_behavior_release(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        dsp_anim_reset(0x3f, 0xf);
        dsp_move(7);
        dsp_player_state(6, 8, 1, 0);
        dsp_snd3d(0x8a, dsp_np(0xf));
        dsp_snd3d(Rebirth_Side() != 0 ? 0x8e : 0x8d, dsp_player_place());
        // falls through 1 - 4 in the same update
    case 1:
    case 2:
        p42_ticks() = 0xf;
    case 3:
        g_playerEntity.zoneFlags |= 0x80;
    case 4:
        ENTITY->action_state = 5;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0;
        ENTITY->animationId = 0;
        p42_step() = 8;
        // falls into 5
    case 5:
        if (ENTITY->animation_frame_id < 0x14) {
            dsp_step(0, 0x40);
            dsp_hold_player();
            return;
        }
        ENTITY->action_state = 6;
        dsp_snd3d(0x91, dsp_player_place());
        dsp_player_state(6, 8, 2, 0);
        g_playerEntity.flags &= 0xfd;
        g_playerEntity.zoneFlags &= 0x7f;
        g_playerEntity.isBeingAttackedFlag = 1;
        g_playerEntity.scaMatrixData.localMatrix.t[0] = 0x1757;
        g_playerEntity.scaMatrixData.localMatrix.t[1] = 0;
        g_playerEntity.scaMatrixData.localMatrix.t[2] = 0x3bbd;
        g_playerEntity.directionAngle = 0x499;
        // falls into 6
    case 6:
        if (dsp_step(0, 0x400) == 0) return;
        ENTITY->action_state = 7;
        dsp_anim_reset(0x1f, 3);
        dsp_move(0);
        // falls into 7
    case 7:
        if (dsp_step(1, 0x80) != 0) ENTITY->action_state = 8;
        return;
    case 8:
        set_state_word(8);
        return;
    default:
        return;
    }
}

// 0x2036238 - behaviour 8, the kill (plant42_behavior_kill). DS: move 8 is
// started and never stepped (the vine stays as it held him); 30 updates with
// angle_z going down 4 a time, then 90 shaking from side to side by 0x18 over
// a random 1-4 (the bite's sound with 0x10 left - not ported), the player
// held throughout; then the player's state 7 (the DS's own handler,
// RebirthPlant42_PlayerKilled), 16 updates, and back to idle. No tints, no
// joint 12 twist, no billboards from here.
static void dsp_behavior_kill(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        p42_ticks() = 0x1e;
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control = 0;
        ENTITY->blend_counter = 0x3f;
        dsp_move(8);
        dsp_snd3d(0x8a, dsp_np(0xf));
        // falls into 1
    case 1: {
        ENTITY->angle_z -= 4;
        const short t = p42_ticks();
        p42_ticks() = (short)(t - 1);
        if (t == 0) {
            ENTITY->action_state = 2;
            p42_ticks() = 0x5a;
            p42_step() = 0x18;
        }
        dsp_hold_player();
        break;
    }
    case 2: {
        g_playerDisplacement = (int)(rand() & 3);
        ENTITY->angle += (short)((int)p42_step() / (g_playerDisplacement + 1));
        ENTITY->angle_z -= 1;
        p42_step() = (short)-p42_step();
        // (0x10 updates from the end: DS sound 0x8f at the head - no PC twin)
        const short t = p42_ticks();
        p42_ticks() = (short)(t - 1);
        if (t == 0) {
            ENTITY->action_state = 3;
            p42_ticks() = 0x10;
            dsp_player_state(7, 8, 0, 0);
        }
        dsp_hold_player();
        break;
    }
    case 3: {
        const short t = p42_ticks();
        p42_ticks() = (short)(t - 1);
        if (t == 0) ENTITY->action_state = 4;
        break;
    }
    case 4:
        set_state_word(1);
        break;
    default:
        break;
    }
}

// 0x2035f90 - behaviour 9, the wither (plant42_behavior_wither). DS: the
// scale starts from 0xd0c and goes down 0x30 an update to 0x20 while move
// 0xb runs once; 210 updates; then up 0x32 an update to 0xd0c while move 0
// goes once round. The flower entity is sent to its shrivel state (2), then
// its sub-states 2 and 3, then idle (1) again.
static void dsp_behavior_wither(void)
{
    Entity* body = plant42_body();
    const bool main = (ENTITY->behavior_flags & 1) == 0 && body != NULL;

    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        euw(ENTITY, 0xca) = 0xd0c;
        dsp_anim_reset(0x3f, 0xd);
        dsp_move(0xb);
        if (main) {
            ew(body, 0x7e) = 7;
            eu(body, 0x84) = 2;
            dsp_snd(0x8b);
        }
        // falls into 1
    case 1:
        euw(ENTITY, 0xca) = (unsigned short)(euw(ENTITY, 0xca) - 0x30);
        if (euw(ENTITY, 0xca) < 0x20) euw(ENTITY, 0xca) = 0x20;
        if (dsp_step(0, 0x40) != 0) ENTITY->action_state = 2;
        return;
    case 2:
        p42_ticks() = 0xd2;
        ENTITY->action_state = 3;
        if (main) {
            ew(body, 0x7e) = 4;
            body->action_state = 2;
        }
        // falls into 3
    case 3: {
        const short t = p42_ticks();
        p42_ticks() = (short)(t - 1);
        if (t == 0) ENTITY->action_state = 4;
        return;
    }
    case 4:
        ENTITY->action_state = 5;
        dsp_anim_reset(0x3f, 2);
        dsp_move(0);
        if (main) {
            ew(body, 0x7e) = 0xe;
            body->action_state = 3;
        }
        // falls into 5
    case 5:
        euw(ENTITY, 0xca) = (unsigned short)(euw(ENTITY, 0xca) + 0x32);
        if (0xd0c < euw(ENTITY, 0xca)) euw(ENTITY, 0xca) = 0xd0c;
        if (dsp_step(1, 0x40) != 0) ENTITY->action_state = 6;
        return;
    case 6:
        set_state_word(1);
        euw(ENTITY, 0xca) = 0xd0c;
        ENTITY->hit_state = 0;
        if (main) {
            ew(body, 0x7e) = 0;
            eu(body, 0x84) = 1;
        }
        if ((ENTITY->behavior_flags & 0x40) != 0) ENTITY->state = 8;
        return;
    default:
        return;
    }
}

// 0x2035b4c - the hit's recoil (plant42_behavior_recoil). DS: a shake of six
// swings (a vine: 1-8) on moves 0 and 1 looping at blend 0x40, the turn step
// as the PC's; half the time it starts on move 2 turning 0x40 at the player
// until the blend (7) has run out. No heavy-weapon cancel, no lean.
static void dsp_behavior_recoil(void)
{
    static const unsigned char kHitAnims[8] = { 2, 3, 4, 5, 10, 0xb, 0xc, 0xd };    // 0x211c7e8

    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        dsp_anim_reset(0x3f, kHitAnims[rand() & 7]);
        dsp_move(0);
        p42_step() = (short)((rand() & 1) * -0xc0 + 0x60);
        eb(ENTITY, 0x175) = 8;
        if ((ENTITY->behavior_flags & 1) == 0) p42_ticks() = 6;
        else p42_ticks() = (short)((rand() & 7) + 1);
        if ((rand() & 1) != 0) {
            ENTITY->action_state = 3;
            ENTITY->animation_frame_id = 0;
            ENTITY->blend_counter = 7;
            ENTITY->animationId = 0;
            dsp_move(2);
            dsp_snd3d(0x85, dsp_np(0xf));
            return;
        }
        // falls into 1
    case 1:
        if (0xc0 < (unsigned short)(p42_step() + 0x60))
            eb(ENTITY, 0x175) = (signed char)-eb(ENTITY, 0x175);
        p42_step() -= (short)eb(ENTITY, 0x175);
        if (p42_step() == 0) {
            dsp_anim_reset(0x3f, kHitAnims[rand() & 7]);
            dsp_move(1);
            p42_ticks() -= 1;
            if (p42_ticks() == 0) ENTITY->action_state = 2;
        }
        ENTITY->angle -= p42_step();
        dsp_step(1, 0x40);
        break;
    case 2: {
        ENTITY->hit_state = 0;
        ENTITY->animationId = 2;
        ENTITY->animation_frame_id = 0;
        dsp_move(0);
        Entity* body = plant42_body();
        if ((ENTITY->behavior_flags & 1) == 0 && body != NULL) {
            body->hit_state = 0;
            body->behavior_flags = 0;
            if (1 < ew(body, 0x70)) ENTITY->hit_state = 1;
        }
        set_state_word((ENTITY->behavior_flags & 0x40) != 0 ? 8 : 1);
        break;
    }
    case 3:
        dsp_step(1, 0x200);
        entity_rotate_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x40);
        if (ENTITY->blend_counter == 0) ENTITY->action_state = 1;
        break;
    default:
        break;
    }
}

// The fight's sparks of 0x203582c: every fourth frame, at one of nodes 0-6.
static void dsp_flinch_sparks(bool arm)
{
    if ((ENTITY->behavior_flags & 0x40) == 0 || (ENTITY->animation_frame_id & 3) != 0) return;
    dsp_spawn();
    g_animFrameIdSave = (unsigned int)(rand() % 7);
    Effect_CreateBillboard(0x0e, 3, 0, dsp_nm((int)g_animFrameIdSave), &g_playerPosScratch, 0);
    Effect_CreateBillboard(9, 0, 0, dsp_nm((int)g_animFrameIdSave), &g_playerPosScratch, 0);
    if (arm) eub(ENTITY, 0x177) = 10;
}

// 0x203582c - the scripted flinch (plant42_behavior_scd_flinch). DS: move
// 0xc twice round (both forwards, looping), the sparks every fourth frame at
// one of seven nodes (the PC: every eighth, five).
static void dsp_behavior_scd_flinch(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        p42_ticks() = 3;
        dsp_anim_reset(0x3f, 0xd);
        dsp_move(0xc);
        // falls into 1
    case 1:
        if ((ENTITY->hit_state & 7) != 0) dsp_pitch() -= 8;
        dsp_flinch_sparks(true);
        if (dsp_step(1, 0x40) != 0) ENTITY->action_state = 2;
        break;
    case 2:
        if ((ENTITY->hit_state & 7) != 0) dsp_pitch() += 8;
        dsp_flinch_sparks(false);
        if (dsp_step(1, 0x40) != 0) ENTITY->action_state = 3;
        break;
    case 3: {
        set_state_word(1);
        ENTITY->hit_state = 0;
        Entity* body = plant42_body();
        if ((ENTITY->behavior_flags & 1) == 0 && body != NULL) {
            body->hit_state = 0;
            body->behavior_flags = 0;
            if (1 < ew(body, 0x70)) ENTITY->hit_state = 1;
        }
        if ((ENTITY->behavior_flags & 0x40) != 0) ENTITY->state = 8;
        break;
    }
    default:
        break;
    }
}

// The death's two turns (0x20353d8 / 0x2035500): the tumble (+0x198, ours
// position.pad) and the facing each step toward their rolled ends. The PC's
// test of two joints' heights first is not on the DS.
static void dsp_death_turns(void)
{
    const short pitch = ENTITY->position.pad;
    if (100 < (((unsigned int)(pitch - ew(ENTITY, 0x170)) + 0x32) & 0xfff))
        ENTITY->position.pad = (short)(eb(ENTITY, 0x16d) + pitch);
    if (100 < (((unsigned int)(ENTITY->angle - ew(ENTITY, 0x16e)) + 0x32) & 0xfff))
        ENTITY->angle += (short)eb(ENTITY, 0x16c);
}

// 0x2034f70 - the death fall (plant42_behavior_death). DS: move 0xc at double
// speed while the scale goes down 0x10 an update for 15-28 updates; its end;
// then move 0 looping at double speed through the fall and five bounces (the
// scale going down 8), and the shrink (0x20) to 300. The scale starts from
// 0x1000 whatever it was. The landing (the fourth bounce left): the thud at
// node 0xb, a spray at node 1, dust (type 8, group 0x11) at nodes 5, 10 and
// 0xf, and at 3, 8 and 0xe outside the fight.
static void dsp_behavior_death(void)
{
    bool land = false;

    switch (ENTITY->action_state) {
    case 0:
        ENTITY->action_state = 1;
        euw(ENTITY, 0xca) = 0x1000;
        p42_ticks() = 0;
        dsp_anim_reset(0x3f, 0xd);
        dsp_move(0xc);
        eub(ENTITY, 0x183) = 5;
        eb(ENTITY, 0x182) = (signed char)((rand() % 0xe) + 0x0f);
        p42_step() = (short)((rand() & 7) + 8);
        p42_step() = (short)(p42_step() - p42_step() * 2 * (rand() & 1));
        euw(ENTITY, 0x16e) = (unsigned short)((rand() & 1) << 11);
        euw(ENTITY, 0x170) = (unsigned short)(((rand() & 1) << 11) + 0x400);
        eb(ENTITY, 0x16c) = (signed char)(0x20 - ((rand() & 1) << 6));
        eb(ENTITY, 0x16d) = (signed char)(0x40 - ((rand() & 1) << 7));
        if ((ENTITY->behavior_flags & 1) == 0) {
            Flg_on((int)g_EnemiesFlags, ENTITY->death_event_id);
            dsp_snd(0x8b);
            dsp_spawn();
            dsp_spray(dsp_nm(1), 0);
        }
        dsp_snd3d(0x92, dsp_np(10));
        dsp_pitch() = 0;
        // falls into 1
    case 1: {
        dsp_step(0, 0x40);
        dsp_step(0, 0x40);
        ew(ENTITY, 0xca) -= 0x10;
        const signed char c = eb(ENTITY, 0x182);
        eb(ENTITY, 0x182) = (signed char)(c - 1);
        if (c == 0) ENTITY->action_state = 2;
        break;
    }
    case 2:
        if (dsp_step(0, 0x40) != 0) ENTITY->action_state++;
        if (dsp_step(0, 0x40) != 0) ENTITY->action_state++;
        if (3 < ENTITY->action_state) ENTITY->action_state = 3;
        // falls into 3
    case 3:
        ENTITY->animationId = 2;
        ENTITY->animation_frame_id = 0;
        dsp_move(0);
        if (1000 < euw(ENTITY, 0xca)) {
            euw(ENTITY, 0xca) -= 8;
            dsp_death_turns();
            ENTITY->scaMatrixData.localMatrix.t[1] += (int)p42_ticks();
            p42_ticks() += 5;
            if (-200 < ENTITY->scaMatrixData.localMatrix.t[1]) {
                p42_ticks() = (short)-(p42_ticks() / 3);
                ENTITY->scaMatrixData.localMatrix.t[1] = -200;
                const unsigned char b = eub(ENTITY, 0x183);
                eub(ENTITY, 0x183) = (unsigned char)(b - 1);
                if (b == 0) {
                    ENTITY->action_state = 4;
                    ENTITY->hit_state = 0x80;
                }
                if (eub(ENTITY, 0x183) == 4) land = true;
            }
            dsp_step(1, 0x40);
            dsp_step(1, 0x40);
        }
        break;
    case 4:
        if (euw(ENTITY, 0xca) < 0x12d) {
            if ((ENTITY->behavior_flags & 1) != 0) ENTITY->has_enter_switch_zone = 0;
            ENTITY->health = -1;
            ENTITY->action_state = 5;
        } else {
            euw(ENTITY, 0xca) -= 0x20;
            dsp_death_turns();
            dsp_step(1, 0x40);
            dsp_step(1, 0x40);
        }
        break;
    default:
        break;
    }

    // (0x20355c8: the DS writes the root node's turn from +0x198 and +0x19a
    // here; ours draws the model turned by position.pad - +0x19a is 0.)
    if (land) {
        dsp_snd3d(0x8c, dsp_np(0xb));
        dsp_spawn();
        dsp_spray(dsp_nm(1), 3);
        if ((ENTITY->behavior_flags & 0x40) == 0) {
            g_playerPosScratch.y = -400;
            Effect_CreateBillboard(8, 0x11, 0, dsp_nm(3),   &g_playerPosScratch, 0);
            Effect_CreateBillboard(8, 0x11, 0, dsp_nm(8),   &g_playerPosScratch, 0);
            Effect_CreateBillboard(8, 0x11, 0, dsp_nm(0xe), &g_playerPosScratch, 0);
        }
        g_playerPosScratch.y = -400;
        Effect_CreateBillboard(8, 0x11, 0, dsp_nm(5),   &g_playerPosScratch, 0);
        Effect_CreateBillboard(8, 0x11, 0, dsp_nm(10),  &g_playerPosScratch, 0);
        Effect_CreateBillboard(8, 0x11, 0, dsp_nm(0xf), &g_playerPosScratch, 0);
    }
}

// ============================================================================
// The states - table 0x211c888.
// ============================================================================

// 0x2038128 / 0x2037f68 (table 0x212ca9c by behaviour & 7; kind 4 does
// nothing) - the idle's choice of an attack (plant42_action_dispatch). DS:
// the vine's number in the enemy list is added to the random pick, so two
// vines do not choose alike; within 9000 and facing (0x100) one of the table
// (kind 5: sweep or spit), else within 10000 and facing (0x80) sweep or spit
// (kind 5: its table) - the PC tries the wide test second and lets it win.
static void dsp_action_dispatch(void)
{
    static const unsigned char kDefault[8] = { 1, 2, 3, 1, 3, 1, 1, 2 };    // 0x211c7f8
    static const unsigned char kFlags5[8]  = { 1, 2, 1, 1, 2, 1, 1, 2 };    // 0x211c808

    g_playerDisplacement = (int)p42_dist();
    const unsigned char kind = (unsigned char)(ENTITY->behavior_flags & 7);
    if (kind == 4 || kind > 5) return;
    if (g_playerEntity.isBeingAttackedFlag != 0) return;
    const int slot = (int)(ENTITY - g_EnemiesList);

    if ((int)g_playerDisplacement < 11000) {
        ENTITY->angle += (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 4);
    }
    if ((int)g_playerDisplacement < 9000 &&
        turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x100) == 0) {
        set_state_word(0x00000101);
        if (kind == 5) ENTITY->action_behavior = (unsigned char)(((slot + rand()) & 1) + 1);
        else           ENTITY->action_behavior = kDefault[(slot + rand()) & 7];
        ENTITY->action_state = 0;
    } else if ((int)g_playerDisplacement < 10000 &&
               turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x80) == 0) {
        set_state_word(0x00000101);
        if (kind == 5) ENTITY->action_behavior = kFlags5[(slot + rand()) & 7];
        else           ENTITY->action_behavior = (unsigned char)(((slot + rand()) & 1) + 1);
        ENTITY->action_state = 0;
    }
}

// 0x203832c - the behaviour call (plant42_run_action). DS: when the flower is
// dead a held player is let go first.
static void dsp_run_action(void)
{
    Entity* body = plant42_body();
    if (body != NULL && (eub(body, 0x89) & 0x80) != 0) {
        set_state_word(0x00000103);
        dsp_release_player();
        ENTITY->hit_state = 1;
        ENTITY->health = -1;
        return;
    }
    switch (ENTITY->action_behavior) {
    case 0: dsp_behavior_idle();     break;
    case 1: dsp_behavior_sweep();    break;
    case 2: dsp_behavior_spit();     break;
    case 3: dsp_behavior_move();     break;
    case 4: dsp_behavior_hold();     break;
    case 5: dsp_behavior_grab_alt(); break;
    case 6: dsp_behavior_suspend();  break;
    case 7: dsp_behavior_release();  break;
    case 8: dsp_behavior_kill();     break;
    case 9: dsp_behavior_wither();   break;
    default: break;                  // the DS table ends at 9
    }
}

// The room's drips (the tails of 0x2038cb0 and 0x203891c;
// plant42_ambient_effects): the PC's, the sap as a spray of group 4.
static void dsp_ambient_effects(void)
{
    p42_life() = (short)(p42_life() - 1);
    if (p42_life() == 0)
        p42_life() = (short)((rand() & 0x3f) + 0x32);

    if ((ENTITY->behavior_flags & 1) == 0) {
        if (p42_life() == 1 && 0x1964 < p42_dist()) {
            g_playerPosScratch.y = -10000;
            g_playerPosScratch.x = g_playerEntity.scaMatrixData.localMatrix.t[0] + (rand() & 0x1ff) - 0x100;
            g_playerPosScratch.z = g_playerEntity.scaMatrixData.localMatrix.t[2] + (rand() & 0x1ff) - 0x100;
            if ((rand() & 1) == 0)
                Effect_CreateBillboard(0x1e, 1, 0, NULL, &g_playerPosScratch, 0);
        }
        if (p42_life() < 0x1e && 0x1964 < p42_dist() && (short)(p42_life() % 4) == 0) {
            g_playerPosScratch.y = -10000;
            g_playerPosScratch.x = g_playerEntity.scaMatrixData.localMatrix.t[0] + 0x100 - (rand() & 0x1ff);
            g_playerPosScratch.z = g_playerEntity.scaMatrixData.localMatrix.t[2] + 0x100 - (rand() & 0x1ff);
            dsp_spray(NULL, 4);
        }
    }

    if ((short)(p42_life() % 0x32) == 0) {
        g_playerPosScratch.y = -10000;
        const int a = rand() & 0x7ff;
        g_playerPosScratch.x = a + (int)s_plant42EffectX[rand() & 1] - 0x400;
        const int b = rand() & 0x7ff;
        g_playerPosScratch.z = b + (int)s_plant42EffectZ[rand() & 1] - 0x400;
        dsp_spray(NULL, 4);
    }
}

// 0x2038cb0 - state 1 (plant42_state_check). DS: the "in range" status bit is
// set at any distance; a hit on the flower sends a vine three times in four
// into a sweep (behaviour 1 always - the DS writes its second random to the
// ignore byte, 1 or 2) and the rest, and the main stalk always, into the
// recoil (one in four: the scripted flinch); while the behaviour is under 5
// the scale grows back 0x10 an update to 0x1000.
static void dsp_state_check(void)
{
    ENTITY->status_flags &= 0x1f;
    ENTITY->status_flags |= 0x40;

    const int dx = g_playerEntity.scaMatrixData.localMatrix.t[0] - ENTITY->scaMatrixData.localMatrix.t[0];
    const int dz = g_playerEntity.scaMatrixData.localMatrix.t[2] - ENTITY->scaMatrixData.localMatrix.t[2];
    p42_dist() = (unsigned int)SquareRoot0(dz * dz + dx * dx);
    ENTITY->status_flags |= 0x80;

    if (ENTITY->ignore_player_flag == 0) {
        Entity* body = plant42_body();
        if (body != NULL && body->hit_state != 0) {
            if ((ENTITY->behavior_flags & 1) != 0 && (rand() & 3) != 0) {
                ENTITY->state = 1;
                ENTITY->ignore_player_flag = (unsigned char)(((rand() & 3) == 0) + 1);
                ENTITY->action_behavior = 1;
                ENTITY->action_state = 0;
                return;
            }
            ENTITY->state = 2;
            ENTITY->ignore_player_flag = 1;
            ENTITY->action_behavior = (unsigned char)((rand() & 3) == 0);
            ENTITY->action_state = 0;
            return;
        }
        dsp_action_dispatch();
    }

    dsp_run_action();
    dsp_ambient_effects();

    if (ENTITY->action_behavior < 5) {
        if (euw(ENTITY, 0xca) < 0x1000) euw(ENTITY, 0xca) += 0x10;
        else euw(ENTITY, 0xca) = 0x1000;
    }
}

// 0x2038528 - the damage driver of state 2 (plant42_damage_react). DS: the
// heavy hit's spray is at the vine's own node 1, 6000 up (the PC: at the
// player's joint); the ordinary one at one of nodes 0-7 (group 3) and the
// half-way one (group 0) as the PC's.
static void dsp_damage_react(void)
{
    Entity* body = plant42_body();
    if (body != NULL && (eub(body, 0x89) & 0x80) != 0) {
        set_state_word(0x00000103);
        ENTITY->hit_state = 1;
        ENTITY->health = -1;
        return;
    }

    if (ENTITY->ignore_player_flag != 0 || (ENTITY->hit_state & 7) == 0) {
        if (ENTITY->action_behavior == 0) dsp_behavior_recoil();
        else if (ENTITY->action_behavior == 1) dsp_behavior_scd_flinch();
        return;
    }

    ENTITY->hit_state &= 0xf8;
    ENTITY->hit_state |= 1;
    ENTITY->state = 2;
    ENTITY->ignore_player_flag = 1;
    ENTITY->action_behavior = (unsigned char)(rand() & 1);
    ENTITY->action_state = 0;

    if ((ENTITY->hit_state & 0x78) == 8) {
        dsp_spawn();
        g_playerPosScratch.y = 6000;
        dsp_spray(dsp_nm(1), 0);
    } else if (body == NULL || (body->hit_state & 7) == 0) {
        dsp_spawn();
        g_playerDisplacement = (int)(rand() & 7);
        dsp_spray(dsp_nm((int)g_playerDisplacement), 3);
        g_playerPosScratch.x = g_playerEntity.scaMatrixData.localMatrix.t[0] - ENTITY->scaMatrixData.localMatrix.t[0];
        g_playerPosScratch.y = ENTITY->scaMatrixData.localMatrix.t[1];
        g_playerPosScratch.z = g_playerEntity.scaMatrixData.localMatrix.t[2] - ENTITY->scaMatrixData.localMatrix.t[2];
        VectorNormal(&g_playerPosScratch, &g_playerPosScratch);
        g_playerPosScratch.x >>= 1;
        g_playerPosScratch.y >>= 1;
        g_playerPosScratch.z >>= 1;
        g_playerPosScratch.x += ENTITY->scaMatrixData.localMatrix.t[0];
        g_playerPosScratch.y = ENTITY->scaMatrixData.localMatrix.t[1] + 0x1194;
        g_playerPosScratch.z += ENTITY->scaMatrixData.localMatrix.t[2];
        dsp_spray(reinterpret_cast<void*>(static_cast<uintptr_t>(g_deadMoveValue)), 0);
    }

    if ((rand() & 1) != 0 && (ENTITY->behavior_flags & 1) != 0 && ENTITY->health < 10) {
        set_state_word(0x00000103);
        ENTITY->health = -1;
        if (body != NULL) {
            ew(body, 0x70) = (short)(ew(body, 0x70) - 1);
            if (ew(body, 0x70) == 1) dsp_award_kill();
        }
        return;
    }

    if (body != NULL) {
        if (ew(body, 0x70) < 2) ENTITY->hit_state = 0;
        body->hit_state = 1;
        body->behavior_flags = 1;
    }
}

// 0x203891c - state 2 (plant42_damaged).
static void dsp_damaged(void)
{
    dsp_damage_react();
    dsp_ambient_effects();
}

// 0x20383c0 - state 3 (plant42_die). DS: the flower entity goes to its fall
// (state 3 of its own table) with health -1; the vine's status takes bit 2.
static void dsp_die(void)
{
    if (ENTITY->ignore_player_flag == 0) {
        set_state_word(0x00000103);
        Entity* body = plant42_body();
        if (body != NULL) {
            ew(body, 0x70) = (short)(ew(body, 0x70) - 1);
            player_distance_z = (int)ew(body, 0x70);
            if (player_distance_z == 1) dsp_award_kill();
        }
        if ((ENTITY->behavior_flags & 1) == 0 && body != NULL) {
            body->health = -1;
            eu(body, 0x84) = 3;
        }
        ENTITY->status_flags |= 2;
    }
    if (ENTITY->action_behavior == 0)
        dsp_behavior_death();
}

// 0x2039a00 - state 8, the scene state (plant42_scd_state; table 0x211c988).
// DS: the status takes bit 2 for the state; outside the fight the flower
// entity is sent back to idle with the vine.
static void dsp_scd_state(void)
{
    ENTITY->status_flags &= 0x1f;

    switch (ENTITY->action_behavior) {
    case 0:
        dsp_behavior_idle();
        break;
    case 2: {                                              // 0x2039994
        const int step = (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x20);
        g_playerDisplacement = step;
        ENTITY->angle += (short)step;
        if (g_playerDisplacement == 0)
            Flg_on((int)g_SysFlags, ENTITY->scd_anim_param);
        dsp_behavior_idle();
        break;
    }
    case 10: dsp_behavior_grab_alt(); break;
    case 11: dsp_behavior_suspend();  break;
    case 12: dsp_behavior_release();  break;
    case 13:                                               // 0x203996c
        if (ENTITY->action_state == 0) eub(ENTITY, 0x177) = 10;
        dsp_behavior_recoil();
        break;
    case 14: {                                             // 0x2039884
        if (ENTITY->ignore_player_flag == 0) {
            set_state_word(0x000e0108);
            Entity* body = plant42_body();
            if (body != NULL) {
                ew(body, 0x70) = (short)(ew(body, 0x70) - 1);
                player_distance_z = (int)ew(body, 0x70);
                if (player_distance_z == 1) ew(body, 0x70) = (short)(ew(body, 0x70) - 1);
                if ((ENTITY->behavior_flags & 1) == 0) {
                    body->health = -1;
                    eu(body, 0x84) = 3;
                }
            }
        }
        dsp_behavior_death();
        break;
    }
    case 15: dsp_behavior_wither();     break;
    case 16: dsp_behavior_scd_flinch(); break;
    default: break;
    }

    const unsigned char fxTimer = eub(ENTITY, 0x177);
    if (fxTimer != 0) {
        eub(ENTITY, 0x177) = (unsigned char)(fxTimer - 1);
        if (fxTimer == 1) {
            Entity* body = plant42_body();
            dsp_spawn();
            g_animFrameIdSave = (unsigned int)(rand() % 5);
            g_playerPosScratch.y = (rand() & 0xfff) + 0x200;
            if (body != NULL && -2000 < body->scaMatrixData.localMatrix.t[1])
                g_playerPosScratch.y = 0;
            g_playerPosScratch.x = 0x200 - (rand() & 0x3ff);
            g_playerPosScratch.z = 0x200 - (rand() & 0x3ff);
            if (body != NULL) {
                Effect_CreateBillboard(0x0e, 3, 0, &body->scaMatrixData.localMatrix, &g_playerPosScratch, 0x28);
                Effect_CreateBillboard(9, 0, 0, &body->scaMatrixData.localMatrix, &g_playerPosScratch, 0x28);
            }
            eub(ENTITY, 0x177) = 0x0d;
            // DS sound 0x12 (0x20b8138) at the vine's own place: the PC's 0x1e
            Play3DSnd(2, 0x1e, 0, (int)&ENTITY->scaMatrixData.localMatrix.t[0]);
            if (body != NULL && -300 < body->scaMatrixData.localMatrix.t[1]) eub(ENTITY, 0x177) = 0;
        }
    }

    ENTITY->status_flags |= 2;
    if ((ENTITY->behavior_flags & 0x40) == 0) {
        set_state_word(1);
        ENTITY->status_flags &= 0xfd;
        Entity* body = plant42_body();
        if ((ENTITY->behavior_flags & 1) == 0 && body != NULL) eu(body, 0x84) = 1;
    }
}

// ============================================================================
// The flower entity (kind 0x1a; states table 0x211c830, ENTITY the flower
// clone). Its turn wobbles on y only: the DS adds the second wobble to +0x19a,
// which nothing draws.
// ============================================================================
static void dsp_core_wobble(void)
{
    ew(ENTITY, 0x74) += ew(ENTITY, 0x7a);
    s_dspCorePitch = (short)(s_dspCorePitch + ew(ENTITY, 0x6c));
    ew(ENTITY, 0x7a) -= ew(ENTITY, 0x7c);
    ew(ENTITY, 0x6c) -= ew(ENTITY, 0x6e);
    if (0x10 < (unsigned char)((char)ew(ENTITY, 0x7a) + 8))
        ew(ENTITY, 0x7c) = (short)-ew(ENTITY, 0x7c);
    if (0x0e < (unsigned char)((char)ew(ENTITY, 0x6c) + 7))
        ew(ENTITY, 0x6e) = (short)-ew(ENTITY, 0x6e);
}

// 0x20342c8 - state 1, alive (plant42_body_idle; and plant42_roots_idle: the
// root ball's scale is the same pulse, once over, on 0x1000).
static void dsp_core_idle(void)
{
    const int pulse = (int)plant42_pulse(ew(ENTITY, 0xc4));
    ei(ENTITY, 0x16c) = pulse * 3 + 0x1000;
    ei(ENTITY, 0x170) = pulse * 3 + 0x1000;
    ei(ENTITY, 0x174) = pulse * 3 + 0x1000;
    s_dspRootScale = pulse + 0x1000;

    if (ew(ENTITY, 0xc4) == 0x41) dsp_snd(0x84);

    const short t = ew(ENTITY, 0xc4);
    ew(ENTITY, 0xc4) = (short)(t - 1);
    if (t == 0) ew(ENTITY, 0xc4) = 0x59;

    dsp_core_wobble();
}

static void dsp_core_puff(int y)
{
    if ((ENTITY->behavior_flags & 0x40) != 0 || ENTITY->blend_counter % 0x1e != 0) return;
    dsp_spawn();
    g_playerPosScratch.y = y;
    dsp_spray(&ENTITY->scaMatrixData.localMatrix, 3);
}

// 0x2033e84 - state 2, shrivelled and grown back (plant42_body_shrivel, and
// plant42_roots_pulse). DS: the root ball's scale goes with the flower's, an
// eighth of the jitter and 0x38 an update down; growing back is 0x14 an
// update (the roots 0x32) until the roots pass 0x1080, with the jitter, and
// the wobble runs again from sub-state 4.
static void dsp_core_shrivel(void)
{
    switch (ENTITY->action_state) {
    case 0:
        ew(ENTITY, 0x78) = 0x80;
        scd_model_tint_apply(-1, -1, 0, 0, 0x200, 8);
        ENTITY->blend_counter = 0xf;
        ENTITY->action_state = 1;
        // falls into 1
    case 1: {
        const int d = ew(ENTITY, 0x78) + 0x18;
        ei(ENTITY, 0x16c) -= d;
        ei(ENTITY, 0x170) -= d;
        ei(ENTITY, 0x174) -= d;
        s_dspRootScale -= (ew(ENTITY, 0x78) >> 3) + 0x38;
        ew(ENTITY, 0x78) = (short)-ew(ENTITY, 0x78);
        const char c = (char)ENTITY->blend_counter;
        ENTITY->blend_counter = (unsigned char)(c - 1);
        if (c == 0) scd_model_tint_apply(0, -1, 0, 0, 0x200, 8);
        dsp_core_puff(3000);
        break;
    }
    case 3:
        ew(ENTITY, 0x78) = (short)0xff80;
        ENTITY->action_state = 4;
        // falls into 4
    case 4:
        ei(ENTITY, 0x16c) += 0x14;
        ei(ENTITY, 0x170) += 0x14;
        ei(ENTITY, 0x174) += 0x14;
        s_dspRootScale += 0x32;
        if (0x107f < s_dspRootScale) ENTITY->action_state = 5;
        // falls into 5
    case 5:
        ei(ENTITY, 0x16c) += (int)ew(ENTITY, 0x78);
        ei(ENTITY, 0x170) += (int)ew(ENTITY, 0x78);
        ei(ENTITY, 0x174) += (int)ew(ENTITY, 0x78);
        s_dspRootScale += ew(ENTITY, 0x78) >> 3;
        ew(ENTITY, 0x78) = (short)-ew(ENTITY, 0x78);
        ENTITY->blend_counter = (unsigned char)(ENTITY->blend_counter - 1);
        dsp_core_puff(3000);
        break;
    default:
        break;
    }

    if ((rand() & 0x1f) == 0) {
        dsp_spawn();
        g_playerPosScratch.y = 2000;
        g_playerPosScratch.x = (int)(rand() & 0x1ff);
        g_playerPosScratch.z = (int)(rand() & 0x1ff);
        dsp_spray(&ENTITY->scaMatrixData.localMatrix, 4);
    }
    if (3 < ENTITY->action_state) dsp_core_wobble();
}

// 0x2033a74 - state 3, the fall (plant42_body_fall, and plant42_roots_rise).
// DS: 4 a step where the PC has 5; all three scales take 0x9dc at the landing
// (the PC: 0x914 off the height's); the landing's spray is group 3 with no
// light; two sounds (the thud, the pulse) for the PC's four. The root ball
// does not rise: its scale runs down 0x60 an update to nothing, in every
// sub-state (0x2033e38) - the parked scene core (sub-state 3) included.
static void dsp_core_fall(void)
{
    const char st = (char)ENTITY->action_state;
    if (st == 0) {
        ew(ENTITY, 0x78) = 0;
        ENTITY->action_state = 1;
        ENTITY->blend_counter = 0x78;
    }
    if (st == 0 || st == 1) {
        ei(ENTITY, 0x38) += (int)ew(ENTITY, 0x78) * 4;
        ew(ENTITY, 0x78) += 1;
        if (ew(ENTITY, 0x78) < 6 && (ew(ENTITY, 0x78) & 1) != 0)
            scd_model_tint_apply(-1, -1, 0, 0, 0x200, 8);

        if (199 < ei(ENTITY, 0x38)) {
            ew(ENTITY, 0x78) -= 1;
            ei(ENTITY, 0x38) += (int)ew(ENTITY, 0x78) * -4;
            ENTITY->action_state = 2;
            ENTITY->blend_counter = (unsigned char)(ENTITY->blend_counter - 1);
            ei(ENTITY, 0x170) -= 0x9dc;
            ei(ENTITY, 0x16c) += 0x9dc;
            ei(ENTITY, 0x174) += 0x9dc;
            if ((ENTITY->behavior_flags & 0x40) == 0) {
                dsp_spawn();
                g_playerPosScratch.y = -200;
                g_playerPosScratch.x = 600;  g_playerPosScratch.z = 600;
                Effect_CreateBillboard(9, 0x11, 0,     &ENTITY->scaMatrixData.localMatrix, &g_playerPosScratch, 0x28);
                g_playerPosScratch.x = -600; g_playerPosScratch.z = 600;
                Effect_CreateBillboard(9, 0x11, 0x400, &ENTITY->scaMatrixData.localMatrix, &g_playerPosScratch, 0x28);
                g_playerPosScratch.x = -600; g_playerPosScratch.z = -600;
                Effect_CreateBillboard(9, 0x11, 0x200, &ENTITY->scaMatrixData.localMatrix, &g_playerPosScratch, 0x28);
                g_playerPosScratch.x = 600;  g_playerPosScratch.z = -600;
                Effect_CreateBillboard(9, 0x11, 0x800, &ENTITY->scaMatrixData.localMatrix, &g_playerPosScratch, 0x28);
                g_playerPosScratch.x = 0; g_playerPosScratch.y = -600; g_playerPosScratch.z = 0;
                dsp_spray(&ENTITY->scaMatrixData.localMatrix, 3);
            }
            dsp_snd(0x8c);
            dsp_snd(0x84);
            ew(ENTITY, 0x78) = 0x3c;
        }
    } else if (st == 2 && ENTITY->blend_counter != 0) {
        ei(ENTITY, 0x170) += ((rand() & 1) * -2 + 1) * (int)ew(ENTITY, 0x78);
        ei(ENTITY, 0x16c) += ((rand() & 1) * -2 + 1) * (int)ew(ENTITY, 0x78);
        ei(ENTITY, 0x174) += ((rand() & 1) * -2 + 1) * (int)ew(ENTITY, 0x78);
        ew(ENTITY, 0x78) = (short)-ew(ENTITY, 0x78);
        if (ew(ENTITY, 0x78) < 0) ew(ENTITY, 0x78) += 1;
        ENTITY->blend_counter = (unsigned char)(ENTITY->blend_counter - 1);
    }

    if (s_dspRootScale < 2) s_dspRootScale = 1;
    else s_dspRootScale -= 0x60;
}

// The flower and the root ball ticked and drawn - plant42_render_copies with
// the DS's states (the kind-1 half of 0x2039238): the flower's three scales,
// the root ball at the one scale, turned and placed with the flower (on the
// DS they are two nodes of one model).
static void dsp_render_copies(void)
{
    Entity* saved = ENTITY;
    Entity* body = plant42_body();
    Entity* roots = plant42_roots();
    if (g_RoomCameraDataCopy == 0) return;
    if (!plant42_pool_pointer(body, sizeof(Entity)) ||
        !plant42_pool_pointer(roots, sizeof(Entity))) return;
    if (eu(body, 0xb8) != (unsigned int)(uintptr_t)body ||
        eu(roots, 0x178) != (unsigned int)(uintptr_t)roots) return;
    if (!plant42_pool_pointer((const void*)(uintptr_t)body->unk_18, 0xB4) ||
        !plant42_pool_pointer((const void*)(uintptr_t)roots->unk_18, 0xB4)) return;

    void* spriteSlot = (void*)((char*)&g_spriteAnimSlots[2] + (unsigned int)g_spriteAnimActive * 0x14);

    // ---- the flower ----
    ENTITY = body;
    update_entity_lighting(reinterpret_cast<VECTOR*>(&body->scaMatrixData.localMatrix.t[0]));
    RotMatrix(reinterpret_cast<SVECTOR*>(&body->position.pad), &body->scaMatrixData.localMatrix);
    if ((g_message_flags & 4) != 0) {
        switch (body->state) {
        case 1: dsp_core_idle();    break;
        case 2: dsp_core_shrivel(); break;
        case 3: dsp_core_fall();    break;
        default: break;                            // 0: no entry
        }
    }
    ScaleMatrixCols(&body->scaMatrixData.localMatrix, reinterpret_cast<VECTOR*>((char*)body + 0x16c));
    ApplyLVAndMul0Matrix(reinterpret_cast<void*>(static_cast<uintptr_t>(g_RoomCameraDataCopy)),
                         &body->scaMatrixData.localMatrix, &g_matrixScratch);

    MATRIX lightMatrix = (g_deadMoveValue != 0)
        ? *reinterpret_cast<MATRIX*>(static_cast<uintptr_t>(g_deadMoveValue))
        : g_identityMatrixData;
    lightMatrix.t[0] = body->scaMatrixData.localMatrix.t[0];
    lightMatrix.t[1] = body->scaMatrixData.localMatrix.t[1];
    lightMatrix.t[2] = body->scaMatrixData.localMatrix.t[2];
    if (g_lightMatrixPtr != 0)
        MulMatrix0(reinterpret_cast<MATRIX*>(static_cast<uintptr_t>(g_lightMatrixPtr)),
                   &lightMatrix, &lightMatrix);
    SetLightMatrix(&lightMatrix);
    SetRotAndTransMatrix(&g_matrixScratch);
    FUN_00483250(0, 0, 0, (int)body->unk_18, 0, 4, spriteSlot);
    entity_add_fade_sprite(reinterpret_cast<VECTOR*>(&body->scaMatrixData.localMatrix.t[0]),
                           (short*)&body->pushVelocity, 0, 0);

    // ---- the root ball ----
    ENTITY = roots;
    ew(roots, 0x72) = ew(body, 0x72);
    ew(roots, 0x74) = ew(body, 0x74);
    ew(roots, 0x76) = ew(body, 0x76);
    roots->scaMatrixData.localMatrix.t[0] = body->scaMatrixData.localMatrix.t[0];
    roots->scaMatrixData.localMatrix.t[1] = body->scaMatrixData.localMatrix.t[1];
    roots->scaMatrixData.localMatrix.t[2] = body->scaMatrixData.localMatrix.t[2];
    RotMatrix(reinterpret_cast<SVECTOR*>(&roots->position.pad), &roots->scaMatrixData.localMatrix);
    g_playerPosScratch.x = s_dspRootScale;
    g_playerPosScratch.y = s_dspRootScale;
    g_playerPosScratch.z = s_dspRootScale;
    ScaleMatrixCols(&roots->scaMatrixData.localMatrix, &g_playerPosScratch);
    ApplyLVAndMul0Matrix(reinterpret_cast<void*>(static_cast<uintptr_t>(g_RoomCameraDataCopy)),
                         &roots->scaMatrixData.localMatrix, &g_matrixScratch);
    SetRotAndTransMatrix(&g_matrixScratch);
    FUN_00483250(0, 0, 0, (int)roots->unk_18, 0, 4, spriteSlot);

    ENTITY = saved;
}

// 0x2033844 - the flower entity made (in plant42_init). The DS takes a free
// entry of the enemy list, copies the vine into it and gives it kind 0x1a
// and model em0801; ours makes the PC's two clones and sets the DS's fields.
static void dsp_make_core(void)
{
    plant42_clone_entity(1, 900, (unsigned char)(ENTITY->jointCount + 1), &ENTITY->scd_target_ptr);
    Entity* body = plant42_body();
    body->behavior_flags = 0;
    body->hit_state = 0;
    euw(body, 0xca) = 0x1000;
    ew(body, 0x7a) = 0;
    ew(body, 0x7c) = 1;
    ew(body, 0x6c) = 0;
    ew(body, 0x6e) = 1;
    ew(body, 0x70) = 4;              // vines left before the plant dies
    ew(body, 0x7e) = 0;
    ew(body, 0x72) = 0;
    ew(body, 0x74) = 0;
    ew(body, 0x76) = 0;
    ew(body, 0xc4) = 0x59;
    ew(body, 0x78) = 0;
    body->blend_counter = 7;
    ew(body, 0x8e) = 0;
    ei(body, 0x16c) = 0x1000;
    ei(body, 0x170) = 0x1000;
    ei(body, 0x174) = 0x1000;
    s_dspCorePitch = 0;
    s_dspRootScale = 0;              // +0x188 is not set here: what the vine's own +0x188 held (0)
    if ((ENTITY->behavior_flags & 0xf) == 8) {
        scd_model_tint_apply(-1, -2, 0, 0, 0x200, 8);
        ew(body, 0x70) = 0;
    }
    eu(body, 0x84) = 1;              // state 1: alive
    if (ENTITY->behavior_flags == 4) {
        // Room 40C0's fallen core: dead, parked in the fall's sub-state 3.
        body->health = -1;
        body->state = 3;
        body->action_state = 3;
        euw(body, 0x8e) = 0x0a20;
        ei(body, 0x16c) = 0x19dc;
        ei(body, 0x170) = 0x0818;
        ei(body, 0x174) = 0x19dc;
        body->blend_counter = 1;
    }
    g_svecScratch = {0, 0, 0, 0};
    g_animFrameIdSave = 0x606060;
    FUN_004565f0(&g_svecScratch, (SVECTOR*)&body->pushVelocity, 3000, 3000);

    for (int i = 0; i < g_enemy_count; ++i)
        g_EnemiesList[i].scd_target_ptr = (unsigned int)(uintptr_t)body;
    g_playerDisplacement = 0;

    // the root ball: the PC's clone, for the drawing only
    DAT_004d2bd8 = 1;
    plant42_clone_entity(1, 0xdc, ENTITY->jointCount,
                         reinterpret_cast<unsigned int*>((char*)ENTITY + 0x178));
    DAT_004d2bd8 = 0;
    Entity* roots = plant42_roots();
    ew(roots, 0x72) = 0;
    ew(roots, 0x74) = 0;
    ew(roots, 0x76) = 0;
    roots->behavior_flags = 0;
    roots->hit_state = 0;
    euw(roots, 0xca) = 0x1000;
}

// 0x2039554 - state 0 (plant42_init). DS: move 0 posed once; no 0x12c0 scale
// for kind 5 - the scale is 0xd0c for a fight's vine (behaviour & 0xc0 ==
// 0x40), else 0x1000, and 1 (with health -1) for the scene's kind 4; kind 6
// is put in the scene state's behaviour 0xb without running it here.
// Not ported: the DS's fixed tint (0x20d95b4: 0x14, 0x12, 0x12) and its
// engine shadow sizes (ours keeps the PC's quads).
static void dsp_init(void)
{
    set_state_word(1);
    g_deathAnimationFlag = 0;
    ENTITY->has_enter_switch_zone = 1;
    ENTITY->scaMatrixData.field_00 = 0;
    ENTITY->hit_state = 0;
    ResetJointTransforms();
    g_svecScratch = {0, 0, 0, 0};
    g_animFrameIdSave = 0x404040;
    FUN_004565f0(&g_svecScratch, (SVECTOR*)&ENTITY->pushVelocity, 2000, 300);
    rand();
    ENTITY->health = ((ENTITY->behavior_flags & 1) == 0) ? 0x8c : 0x28;
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control = 0;
    ENTITY->animationId = 2;
    RebirthEnemy_Force(0);
    RebirthEnemy_Step(1, 0x40);
    ENTITY->Sca_info = (unsigned int)(uintptr_t)s_plant42ScaInfo[0];
    p42_step() = 0;
    eub(ENTITY, 0x176) = 0;
    eub(ENTITY, 0x177) = 0;
    p42_life() = (short)((rand() & 0xff) + 0x32);
    ENTITY->position.pad = 0;        // +0x198
    dsp_pitch() = 0;                 // +0x19a
    g_rebirthPlantHold = false;

    if ((ENTITY->behavior_flags & 1) == 0) {
        ENTITY->hit_state = 1;
        ENTITY->Sca_info = (unsigned int)(uintptr_t)s_plant42ScaInfo[2];
        if (ENTITY->pSca_hit_data != 0) {
            *(short*)(ENTITY->pSca_hit_data + 6) = 0;
            *(short*)(ENTITY->pSca_hit_data + 8) = 0;
            *(short*)(ENTITY->pSca_hit_data + 10) = 0;
        }
        dsp_make_core();
    }

    if ((ENTITY->behavior_flags & 0x40) != 0) ENTITY->state = 8;
    if (ENTITY->behavior_flags == 4) {
        ENTITY->state = 4;
        scd_model_tint_apply(-4, -5, 0, 0, 0x200, 8);
        euw(ENTITY, 0xca) = 1;
        ENTITY->health = -1;
    } else {
        if ((ENTITY->behavior_flags & 0xf) == 6) set_state_word(0x000b0108);
        euw(ENTITY, 0xca) = ((ENTITY->behavior_flags & 0xc0) == 0x40) ? 0xd0c : 0x1000;
    }
}

// ============================================================================
// 0x2039238 - the update (plant42_update). The state call, the fight's hand-
// back to the scene state and the hit box at the head (node 0xf; zeroed in
// state 3) are the PC's; the two companions are dsp_render_copies; the shadow
// tail is the PC's own (the DS's engine draws its shadow).
// Not ported: the byte cleared at the player's +0x84 each update (what it is
// was not found) and the tint word the flower hands the vines (+0x50).
// ============================================================================
static void dsp_update(void)
{
    if ((g_message_flags & 4) != 0) {
        if ((ENTITY->behavior_flags & 0x40) != 0 &&
            (unsigned char)(ENTITY->state - 1) < 2) {
            const bool withering = (ENTITY->action_behavior == 9 && ENTITY->action_state == 3);
            set_state_word(withering ? 0x030f0008 : 8);
        }

        switch (ENTITY->state) {
        case 0: dsp_init();        break;
        case 1: dsp_state_check(); break;
        case 2: dsp_damaged();     break;
        case 3: dsp_die();         break;
        case 4:                    break;       // 0x20383bc - empty
        case 8: dsp_scd_state();   break;
        default: break;
        }

        if (ENTITY->jointsStructs != NULL && ENTITY->pSca_hit_data != 0) {
            short* hit = (short*)ENTITY->pSca_hit_data;
            hit[0] = (short)((short)jwt(14)[0] - (short)ENTITY->scaMatrixData.localMatrix.t[0]);
            hit[1] = (short)((short)jwt(14)[1] - (short)ENTITY->scaMatrixData.localMatrix.t[1]);
            hit[2] = (short)((short)jwt(14)[2] - (short)ENTITY->scaMatrixData.localMatrix.t[2]);
            if (ENTITY->state == 3) {
                hit[0] = 0;
                hit[1] = 0;
                hit[2] = 0;
            }
        }
    }

    if ((ENTITY->behavior_flags & 1) == 0)
        dsp_render_copies();

    if (ENTITY->behavior_flags == 4) {
        ENTITY->has_enter_switch_zone = 0;
        return;
    }

    if (ENTITY->jointsStructs == NULL) return;

    if ((ENTITY->hit_state & 0x80) == 0) {
        const int y = jwt(11)[1];
        BillboardSetSize(&ENTITY->pushVelocity, (short)(y / 7 + 2000), (short)(y / 0x46 + 300));
    }
    entity_add_fade_sprite(reinterpret_cast<VECTOR*>(jwt(11)),
                           (short*)&ENTITY->pushVelocity, 0, ENTITY->angle);
}

// ============================================================================
// The player's side. The DS plant's set-up (0x2039554) puts 0x2034d98 in the
// player's state-6 table (0x213aee4 [8]) and 0x2034dc0 in its state-7 table
// (0x213ae98 [8]) - the slots of the PC's player_anim_set_attacked_flag
// (0x00469400) and player_anim_dispatch_4ba360 (0x00468e10). ENTITY is the
// player while these run.
// ============================================================================

static void dsp_player_dust(int a, int b, int group)
{
    Effect_CreateBillboard(8, (unsigned char)group, 0, dsp_pm(a), &g_playerPosScratch, 0);
    Effect_CreateBillboard(8, (unsigned char)group, 0, dsp_pm(b), &g_playerPosScratch, 0);
}

static void dsp_player_done(void)
{
    g_playerEntity.animationId = 1;
    g_playerEntity.animFrameId = 0;
    g_playerEntity.action_behavior = 0;
    g_playerEntity.action_state = 0;
    g_playerEntity.isBeingAttackedFlag = 0;
    g_rebirthPlantHold = false;
}

// 0x2034884 - behaviour 0: knocked back by the sweep (move 0x8055 sliding
// backwards from 1000, then 0x8056 to a stop - or 0x8052 off a wall), and the
// ways back up: 0x8007 run backwards after a fall from the vine (sub-states
// 0xc / 0xd, the fall itself), 0x8000 to stand.
// Not ported: the player's voice (0x20abd88(2)), sounds 0x93 and 0x90.
static void dsp_player_knocked(void)
{
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.action_state = 1;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.attackAnim = 6;
        g_playerEntity.unk_8c = 4;
        g_playerEntity.move_speed_current = 1000;
        Rebirth_Play(0x8055);
        // falls into 1
    case 1: {
        g_playerEntity.move_speed_current =
            (short)(g_playerEntity.move_speed_current - (short)g_playerEntity.animation_frame_id * 0xf);
        if (Rebirth_Step(0, 0x400) != 0) g_playerEntity.action_state = 2;
        RebirthEnemy_AddSpeed(0x800);
        // the walls asked, the place kept (0x1ffbe38 as a test only)
        const unsigned int savedM0 = *(unsigned int*)&g_playerEntity.scaMatrixData.worldMatrix.m[0][0];
        const int t0 = g_playerEntity.scaMatrixData.localMatrix.t[0];
        const int t1 = g_playerEntity.scaMatrixData.localMatrix.t[1];
        const int t2 = g_playerEntity.scaMatrixData.localMatrix.t[2];
        const unsigned char hit = check_room_collision(
            (VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t,
            *(short*)(g_playerEntity.Sca_info + 10));
        if (hit != 0) g_playerEntity.action_state = 5;
        g_playerEntity.scaMatrixData.localMatrix.t[0] = t0;
        g_playerEntity.scaMatrixData.localMatrix.t[1] = t1;
        g_playerEntity.scaMatrixData.localMatrix.t[2] = t2;
        *(unsigned int*)&g_playerEntity.scaMatrixData.worldMatrix.m[0][0] = savedM0;
        break;
    }
    case 2:
        g_playerEntity.action_state = 3;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.attackAnim = 7;
        g_playerEntity.unk_8c = 3;
        Rebirth_Play(0x8056);
        // falls into 3
    case 3:
        if ((g_playerEntity.animation_frame_id & 1) == 0 && g_playerEntity.animation_frame_id < 10) {
            dsp_spawn();
            dsp_player_dust(0xc, 0xf, 0x16);
        }
        if (Rebirth_Step(0, 0x400) != 0) {
            g_playerEntity.action_state = 4;
            g_playerEntity.move_speed_current = 0;
        }
        RebirthEnemy_AddSpeed(0x800);
        g_playerEntity.move_speed_current = (short)(g_playerEntity.move_speed_current - 0x2d);
        if ((short)g_playerEntity.move_speed_current < 0) g_playerEntity.move_speed_current = 0;
        break;
    case 4:
        dsp_player_done();
        break;
    case 5:
        g_playerEntity.action_state = 6;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.attackAnim = 4;
        g_playerEntity.unk_8c = 3;
        Rebirth_Play(0x8052);
        dsp_spawn();
        g_playerPosScratch.x -= 400;
        dsp_player_dust(0xc, 0xf, 0x16);
        dsp_player_dust(1, 4, 0x11);
        Effect_CreateBillboard(8, 0x11, 0, dsp_pm(7), &g_playerPosScratch, 0);
        // falls into 6
    case 6:
        if (Rebirth_Step(0, 0x400) != 0) g_playerEntity.action_state = 9;
        break;
    case 7:
        g_playerEntity.action_state = 8;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.attackAnim = 5;
        g_playerEntity.unk_8c = 3;
        Rebirth_Play(0x8007);
        Rebirth_SetEnd();
        // falls into 8
    case 8:
        if (Rebirth_Step(2, 0x400) != 0) g_playerEntity.action_state = 9;
        break;
    case 9:
        g_playerEntity.action_state = 10;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.attackAnim = 4;
        g_playerEntity.unk_8c = 3;
        Rebirth_Play(0x8000);
        // falls into 10
    case 10:
        if (Rebirth_Step(0, 0x400) != 0) g_playerEntity.action_state = 0xb;
        break;
    case 0xb:
        dsp_player_done();
        g_playerEntity.scaMatrixData.localMatrix.t[1] = 0;
        g_playerEntity.flags &= 0xfd;
        break;
    case 0xc:
        g_playerEntity.action_state = 0xd;
        g_playerEntity.move_speed_current = 0;
        g_playerEntity.flags |= 2;
        // falls into 0xd
    case 0xd:
        if (g_playerEntity.scaMatrixData.localMatrix.t[1] < 0) {
            g_playerEntity.scaMatrixData.localMatrix.t[1] += (int)g_playerEntity.move_speed_current;
            g_playerEntity.move_speed_current = (short)(g_playerEntity.move_speed_current + 10);
        } else {
            g_playerEntity.scaMatrixData.localMatrix.t[1] = 0;
            g_playerEntity.move_speed_current = 0;
            g_playerEntity.action_state = 7;
        }
        break;
    default:
        break;
    }
}

// 0x20347b0 - behaviour 1: in the vine. Move 0x8054, looping from its frame
// 0x10 once it has been through. The vine's code places him (dsp_hold_player).
static void dsp_player_in_vine(void)
{
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.action_state = 1;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.attackAnim = 0;
        g_playerEntity.unk_8c = 3;
        Rebirth_Play(0x8054);
        // falls into 1
    case 1:
        if (Rebirth_Step(1, 0x400) != 0) g_playerEntity.action_state = 2;
        break;
    case 2:
        g_playerEntity.action_state = 3;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.attackAnim = 1;
        g_playerEntity.unk_8c = 3;
        // falls into 3
    case 3:
        if (Rebirth_Step(1, 0x400) != 0) {
            g_playerEntity.animation_frame_id = 0x10;
            Rebirth_SetFrame(0x10);
        }
        break;
    default:
        break;
    }
}

// 0x2034440 - behaviour 2: dropped (from 0: move 0x8053 where he lands, dust
// at the shins, chest and head on its frame 1) or thrown by the sweep (from
// 5: the same move sliding 500 along the sweep's facing, slowing, dust on
// frames 5 and 7); then behaviour 0 from 9, to his feet. Dead at the drop: he
// stays down (sub-state 8).
// Not ported: the player's voice (0x20abd88(1)).
static void dsp_player_dropped(void)
{
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.action_state = 1;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.attackAnim = 3;
        Rebirth_Play(0x8053);
        // falls into 1
    case 1:
        if (g_playerEntity.animation_frame_id == 1) {
            dsp_spawn();
            dsp_player_dust(0xb, 0xe, 0x11);
            dsp_player_dust(1, 8, 0x11);
        }
        if (0xb < g_playerEntity.animation_frame_id) {
            g_playerEntity.action_state = (g_playerEntity.health < 0) ? 8 : 3;
        }
        Rebirth_Step(0, 0x400);
        break;
    case 2:
        g_playerEntity.action_state = 3;
        // falls into 3
    case 3:
        if (Rebirth_Step(0, 0x400) != 0) g_playerEntity.action_state = 4;
        break;
    case 4:
    case 7:
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 9;
        break;
    case 5:
        g_playerEntity.action_state = 6;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.attackAnim = 3;
        s_dspPlayerTick = 0;
        g_playerEntity.move_speed_current = 500;
        g_playerEntity.unk_8c = 3;
        Rebirth_Play(0x8053);
        dsp_snd3d(0x91, dsp_player_place());
        // falls into 6
    case 6:
        if (g_playerEntity.animation_frame_id == 5 || g_playerEntity.animation_frame_id == 7) {
            dsp_spawn();
            dsp_player_dust(0xc, 0xf, 0x11);
            dsp_player_dust(1, 8, 0x11);
        }
        if (Rebirth_Step(0, 0x400) != 0) g_playerEntity.action_state = 7;
        if (g_playerEntity.animation_frame_id < 0xf) {
            const short facing = g_playerEntity.directionAngle;
            g_playerEntity.directionAngle = (short)s_dspKnockAngle;
            RebirthEnemy_AddSpeed(0);
            g_playerEntity.directionAngle = facing;
            g_playerEntity.move_speed_current =
                (short)(g_playerEntity.move_speed_current + s_dspPlayerTick * -5);
            s_dspPlayerTick++;
        }
        break;
    default:                // 8: dead where he fell
        break;
    }
}

// The DS's handler for the player a DS plant has knocked, caught or dropped
// (0x2034d98, table 0x211c824). False: not such a hold - the PC's runs.
bool RebirthPlant42_PlayerHeld(void)
{
    if (!g_rebirthPlantHold || !Rebirth_PlayerDS()) return false;
    switch (g_playerEntity.action_behavior) {
    case 0: dsp_player_knocked(); break;
    case 1: dsp_player_in_vine(); break;
    case 2: dsp_player_dropped(); break;
    default: break;
    }
    return true;
}

// 0x2034dc0 - the DS's handler for the player the plant kills (state 7, frame
// id 8): blood at his forearm and chest, one more update of the hold's move,
// then move 0x8072 with health -1 while he falls (10 a step faster each
// update) to the floor, and lies there.
// GUESS: the DS's way from here to the game over was not found; ours raises
// the PC's flag for it (g_deathAnimationFlag) when the move has ended on the
// floor, as the PC's own handler of this slot does at its end.
bool RebirthPlant42_PlayerKilled(void)
{
    if (!g_rebirthPlantHold || !Rebirth_PlayerDS()) return false;
    switch (g_playerEntity.action_state) {
    case 0:
        dsp_spawn();
        Effect_CreateBillboard(0, 3, 0, dsp_pm(3), &g_playerPosScratch, 0);
        Effect_CreateBillboard(0, 0, 0, NULL, &g_playerEntity.jointsStructs[0].world.t[0], 0);
        g_playerEntity.action_state = 1;
        s_dspPlayerTick = 1;
        // falls into 1
    case 1: {
        if (Rebirth_Step(1, 0x400) != 0) {
            g_playerEntity.animation_frame_id = 0x10;
            Rebirth_SetFrame(0x10);
        }
        const short t = s_dspPlayerTick;
        s_dspPlayerTick = (short)(t - 1);
        if (t == 0) {
            g_playerEntity.action_state = 2;
            g_playerEntity.animation_frame_id = 0;
            g_playerEntity.unk_bf = 0;
            g_playerEntity.attackAnim = 2;
            g_playerEntity.unk_8c = 0;
            Rebirth_Play(0x8072);
            g_playerEntity.move_speed_current = 0;
            g_playerEntity.flags |= 6;
            g_playerEntity.health = -1;
        }
        break;
    }
    case 2:
        Rebirth_Step(0, 0x400);
        if (g_playerEntity.scaMatrixData.localMatrix.t[1] < 0) {
            g_playerEntity.scaMatrixData.localMatrix.t[1] += (int)g_playerEntity.move_speed_current;
            g_playerEntity.move_speed_current = (short)(g_playerEntity.move_speed_current + 10);
        } else {
            g_playerEntity.scaMatrixData.localMatrix.t[1] = 0;
            g_playerEntity.move_speed_current = 0;
            g_playerEntity.action_state = 3;
            dsp_snd3d(0x91, dsp_player_place());
        }
        break;
    case 3:
        if (Rebirth_Step(0, 0x400) != 0) g_deathAnimationFlag = 1;
        g_playerEntity.scaMatrixData.localMatrix.t[1] = 0;
        break;
    default:
        break;
    }
    return true;
}
