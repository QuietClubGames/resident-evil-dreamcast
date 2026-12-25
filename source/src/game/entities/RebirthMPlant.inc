// ============================================================================
// RebirthMPlant.inc - REBIRTH MODE: Deadly Silence's monster plant (the
// tentacle plants; RE1 id 0x0f, DS update 0x2050db0, code 0x204f0dc-
// 0x2051198 in Research/DS_Master_of_Knife/enemies_2047030.c). Included at
// the end of MonsterPlant.cpp; entered from monster_plant_update while DSM is
// true. Every routine here is the DS twin of the PC routine named beside it;
// Research/DS_Rebirth/mplant_diff.md lists each difference with the DS code.
//
// What the DS did to the plant, in short: the same states, behaviours,
// variants and steps, in tables laid out as the PC's (0x211cea4 states,
// 0x211cebc behaviours, 0x211ced4 variants, 0x211ce64 the idle's per-variant
// tests, 0x211ce8c / 0x211ce44 / 0x211ce7c the three step lists) - but on its
// own 20 moves (em0f00, REBIRTH/RBMPLANT.ANM), with:
//   - the vine shown and hidden by a per-update pass over the DS model's
//     nodes (0x2050aa0) from ONE count (+0x184, ours MP_SEG): nodes from the
//     count to 14 get scale 0 - the vine grows from its base and goes back
//     from its tip (the PC reveals from the tip down, hides from the base);
//   - the held player placed in front of the plant at once (no grab-target
//     lerp), turned at the grab (not at the release), in his own DS moves
//     (0x805c / 0x805d, 0x8000), the hold worn off by the DS's struggle
//     (0x20554f8(1)) and a cry every 61 updates of the drain;
//   - the poison plant's tint steps for every variant 8/9 plant (the PC: only
//     0x29), the poison tint armed for variant 6 as well as 7;
//   - no hit box moved to the vine's head, the shadow the engine's.
//
// The DS model: the kind table 0x211d024 [0x0f] is `b0 0d 05 02 00 11 00 00`
// - its pack byte (byte 4) is 0, no model. The plant's own set-up asks for
// one by number: 0x20558c0(e, 0x14) = pack entry 20 = em0f00 (EM0F00, obj1 ..
// obj15: one chain, obj1 at the root, obj15 the tip; DS node n = our part
// n - 1). Its moves are group 0x11 (byte 5 of the row, 0x20559cc).
//
// The DS body fields (all 0x10 above the PC's MP_ names from +0x17c on):
// +0x17c distance (MP_DIST 0x16C), +0x180 hold-off (0x170), +0x182 move came
// round (0x172), +0x184 the shown count (0x174, MP_SEG), +0x186 / +0x188 the
// two timers (0x176 / 0x178), +0x18a sway count (0x17A), +0x18c "not yet
// struck" (0x17C), +0x18e kept facing / red steps (0x17E), +0x190 side /
// green steps (0x180), +0x192 shadow (0x182), +0x194 the state word kept
// (0x184), +0x198 hits (0x188); +0xa8 = 0xC4 (MP_TICKS), +0x90..93 = 0x84..87,
// +0x94 health, +0x96 hit, +0x98 blend, +0xa1 move, +0xa2 frame, +0xa3 hold.
// ============================================================================

// The DS player's calls (RebirthPlayer.cpp).
int  Rebirth_Side(void);                                                       // 0x20ad9a8: 1 the women
int  Rebirth_StepRoot(unsigned int mode, int blendStep, unsigned int flags);   // 0x2091014
void Rebirth_SetFrame(int f);

// Set while a DS monster plant holds the player (state 6, frame id 0x0f); the
// player handler below answers only while it is set.
bool g_rebirthMPlantHold = false;

static void dsm_state_check(void);
static void dsm_behavior_6(void);

// The DS's em0f00 nodes: node 0 the plant, node n (1..15) our part n - 1.
static const int DSM_NODES_HIDDEN_LAST = 14;            // 0x2050aa0: `uVar5 < 0xf`

// ----------------------------------------------------------------------------
// 0x20559cc -> 0x20a0490: another move number is another move, from its frame
// 0; the same number again is left alone. (The plant's numbers ARE its moves;
// the frame counter +0xa2 is not touched.)
// ----------------------------------------------------------------------------
static void dsm_anim(int n)
{
    if (ENTITY->animationId != (unsigned char)n) {
        ENTITY->animationId = (unsigned char)n;
        RebirthEnemy_Force(n);
    }
}

// **(model + 0x10) = frame << 12: the move's frame position put by hand, with
// the counter (+0xa2).
static void dsm_frame(int f)
{
    ENTITY->animation_frame_id = (unsigned char)f;
    RebirthEnemy_SetPosition(f);
}

// 0x2075738(mode, blend step). A pose writes every node's result again -
// scale 1 - so a node the hide pass zeroed shows until the next pass: here
// every part is shown after a pose (bit 0 of the joint's flags), and
// dsm_hide_pass hides again.
static int dsm_step(unsigned int mode, int blendStep)
{
    const bool posed = !(ENTITY->timing_control != 0 &&
                         0x1000 / blendStep - 1 != ENTITY->blend_counter);
    const int done = RebirthEnemy_Step(mode, blendStep);
    if (posed && ENTITY->jointsStructs != NULL) {
        JointStruct* j = ENTITY->jointsStructs;
        for (int p = 0; p < MP_SEGMENTS; p++) j[p].flags = (unsigned char)(j[p].flags | 1);
    }
    return done;
}

// The hide pass of 0x2050aa0 (run before and after the behaviour for
// behaviour bytes 0x80, 2 / 0x82 and 5): nodes MP_SEG .. 14 get scale 0 and
// their "scale is one" bit cleared (the 0x58-byte node results at 0x21402e8;
// 0x2118e7c clears the three scale words). The DS scales a node's children
// with it, so part p (node p + 1) is hidden when any node from MP_SEG to 14
// is it or above it: MP_SEG <= min(p + 1, 14). (So node 15, the tip, shows
// only with MP_SEG 15; MP_SEG 0 hides the whole plant.)
// GUESS: the children scaled with their node - the DS's node format reads so
// (NNS G3D's joint result; the PC counts 7 / 11 / 13 / 15 shown for the
// extend's four steps come out the same only this way).
static void dsm_hide_pass(unsigned char flags)
{
    if (!(flags == 0x80 || (flags & 0x7f) == 2 || flags == 5)) return;
    if (ENTITY->jointsStructs == NULL) return;
    const unsigned int seg = (unsigned int)(int)(short)MP_SEG;     // the DS compares unsigned
    JointStruct* j = ENTITY->jointsStructs;
    for (int p = 0; p < MP_SEGMENTS; p++) {
        unsigned int node = (unsigned int)(p + 1);
        if (node > (unsigned int)DSM_NODES_HIDDEN_LAST) node = DSM_NODES_HIDDEN_LAST;
        if (seg <= node) j[p].flags = (unsigned char)(j[p].flags & 0xFE);
    }
}

// 0x20ad804: the player can be caught (as RebirthPlant42.inc dsp_player_free;
// the two bytes at 0x2147cc0 + 0x542 / + 0x543 the DS also wants 0 are not
// mapped). The PC asks only for isBeingAttackedFlag == 0.
static bool dsm_player_free(void)
{
    if (g_playerEntity.isBeingAttackedFlag != 0) return false;
    if (g_playerEntity.health < 0) return false;
    if (g_playerEntity.animationId != 1) return false;
    return (g_main_state_flags & 0x01000900) == 0;
}

// 0x20554f8(1): what the held player takes off the hold this update - 1,
// plus (c0 * 2 + c1 * 1 + c2 * 2) / 20 (table 0x211e31c row 1; at least 1
// when the sum is not 0): 1, 2 with a direction or a button, 3 with both.
// c0 = 18 with a direction, c1 = 10 with a button, c2 the touch screen's
// (Master of Knifing only: 0). The pad bits as RebirthCrow.inc takes them.
// (The PC: 1, or 4 with any input.)
static int dsm_struggle(void)
{
    const int c0 = (((g_PlayerPadHeld >> 8) & 0xF0) != 0) ? 0x12 : 0;
    const int c1 = ((g_PlayerPadHeld & 0xF0) != 0) ? 10 : 0;
    int sum = (c0 * 2 + c1 * 1) & 0xffff;
    if (sum != 0) {
        sum = (sum / 20) & 0xffff;
        if (sum == 0) sum = 1;
    }
    return (sum + 1) & 0xffff;
}

// 0x20ad71c(kind, n): n off the player's health (the main game: no scaling);
// true when it killed.
static bool dsm_hurt_player(int n)
{
    g_playerEntity.health = (short)(g_playerEntity.health - n);
    return g_playerEntity.health < 0;
}

// 0x204f0dc - the held player's cry: 0x20b8210(5, 0x7b) the men, 0x20b81e4
// (0x2c) Rebecca (character 3), 0x20b8210(5, 0x7c) the women - the PC's
// Play3DSnd(2, 0x17 / 0x18) and Play3DSnd(3, 0) (mp_grab_sound's tail).
static void dsm_cry(void)
{
    const int place = (int)(void*)g_playerEntity.scaMatrixData.localMatrix.t;
    if (Rebirth_Side() == 0)          Play3DSnd(2, 0x17, 0, place);
    else if (g_playerEntity.id == 3)  Play3DSnd(3, 0, 0, place);
    else                              Play3DSnd(2, 0x18, 0, place);
}

// The DS's plant sounds 0x77..0x7a and 0x7d (0x20b8110) are the PC's Snd_em
// 0..4 - matched use for use (variant 4's lunge, the bite, the grab, the
// grab closing, the poison plant).
static void dsm_snd(int ds)
{
    switch (ds) {
    case 0x77: Snd_em(0); break;
    case 0x78: Snd_em(1); break;
    case 0x79: Snd_em(2); break;
    case 0x7a: Snd_em(3); break;
    case 0x7d: Snd_em(4); break;
    default: break;
    }
}

// The four player state bytes and the hold flag.
static inline void dsm_player_held(void)
{
    g_playerEntity.animationId     = 6;
    g_playerEntity.animFrameId     = 0x0F;
    g_playerEntity.action_behavior = 0;
    g_playerEntity.action_state    = 0;
    g_rebirthMPlantHold = true;
}

// ============================================================================
// The sway (0x204f154 = monster_plant_idle_fidget). DS: the same rolls; a
// "3" past frame 0x13 also puts the move's frame position back with the
// counter.
// ============================================================================
static void dsm_idle_fidget(void)
{
    if (MP_FIDGET != 0) {
        MP_FIDGET = (short)(MP_FIDGET - 1);
        return;
    }
    dsm_anim(((unsigned int)rand() & 1) ? 8 : 3);
    ENTITY->timing_control = 0;
    ENTITY->blend_counter  = 0x1F;
    MP_FIDGET = (short)((unsigned short)rand() & 0x1F);
    if (ENTITY->animationId == 3 && ENTITY->animation_frame_id > 0x13) {
        dsm_frame(ENTITY->animation_frame_id - 10);
    }
}

// ============================================================================
// The idle's per-variant tests - table 0x211ce64. Entry 3 of the DS's is its
// death's first step (0x204f6a0, the next table): the PC's entry 3 is NULL.
// No room's plant reaches it (behaviour byte & 0xf is 0, 1 or 2 in 10C, 400,
// 60C); kept as the DS's table has it.
// ============================================================================

// 0x2050480 = mp_sub_0 to the letter (dist <= 0xa8c: behaviour byte 3).

// 0x2050404 (mp_sub_1). DS: the player can be caught (0x20ad804) where the
// PC asks for the hit flag 0.
static void dsm_sub_1(void)
{
    if (MP_HOLDOFF != 0) {
        MP_HOLDOFF = (short)(MP_HOLDOFF - 1);
        return;
    }
    const int trigger = (MP_ALERTED != 0) ? 3000 : 2500;
    if (MP_DIST <= trigger && dsm_player_free() &&
        (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x400) == 0) {
        ENTITY->ignore_player_flag = 0;
        ENTITY->behavior_flags     = 4;
    }
}

// 0x205030c (mp_sub_2). DS: the player can be caught (0x20ad804); the facing
// is put back inside that test (the PC: after it - the same).
static void dsm_sub_2(void)
{
    if ((char)ENTITY->behavior_flags != 2) {
        ENTITY->ignore_player_flag = 0;
        return;
    }
    if (MP_DIST > 4000) {
        MP_SWERVE  = 0;
        MP_HOLDOFF = 0;
        return;
    }
    if (MP_DIST > 0xC44) return;
    if (MP_SWERVE == 0) {
        if ((short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x200) == 0)
            MP_SWERVE = 2;
        if ((short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x600) != 0)
            MP_SWERVE = 1;
        return;
    }
    if (!dsm_player_free()) return;
    MP_ANGLE_BK = ENTITY->angle;
    ENTITY->angle = (short)(ENTITY->angle + (short)((MP_SWERVE - 1) * 0x800));
    if ((short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x200) == 0) {
        ENTITY->ignore_player_flag = 0;
        ENTITY->behavior_flags     = 5;
    }
    ENTITY->angle = MP_ANGLE_BK;
}

static void dsm_die_0(void);
static void (*const s_dsmSub[4])(void) = {
    /* 0  0x2050480 */ mp_sub_0,
    /* 1  0x2050404 */ dsm_sub_1,
    /* 2  0x205030c */ dsm_sub_2,
    /* 3  0x204f6a0 */ dsm_die_0,
};

// ============================================================================
// The variants - table 0x211ced4 (0, 1 / 2 / 3 / 4 / 5 / 6, 7 / 8, 9, as the
// PC's). The DS reads it with no bound; entries 10..15 are other kinds' code
// (0x20510ac ...) - not reached by any room's plant, bounded here as the PC.
// ============================================================================

// 0x2050a30 = mp_variant_0 to the letter.

// 0x20509d4 (mp_variant_2). DS: no joint is hidden here - the hide pass does
// it from MP_SEG (0 after a retraction and at the set-up).
static void dsm_variant_2(void)
{
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 8);
    ENTITY->ignore_player_flag = 1;
    dsm_anim(Rebirth_Side() ? 0x10 : 0x0F);
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control     = 0;
    ENTITY->blend_counter      = 0;
    MP_SHADOW = 0;
    MP_SWERVE = 0;
}

// 0x20509a0 (mp_variant_3): SAME, on its move.
static void dsm_variant_3(void)
{
    ENTITY->ignore_player_flag = 2;
    dsm_anim(1);
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control     = 0;
    ENTITY->blend_counter      = 0x1F;
}

// 0x205092c (mp_variant_4): SAME (move 2 for a facing 0x800..0xfff, else 9).
static void dsm_variant_4(void)
{
    ENTITY->ignore_player_flag = 3;
    if (0x7FF < ENTITY->angle && ENTITY->angle < 0x1000) dsm_anim(2);
    else                                                 dsm_anim(9);
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control     = 0;
    ENTITY->blend_counter      = 7;
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 2);
    dsm_snd(0x77);
}

static void dsm_step_1(void);

// 0x20508a4 (mp_variant_5). DS: the count shown 0 (the PC hides every joint
// and puts its cursor at the tip, 14); the grab's sound once (the PC plays
// Snd_em(2) a second time after the grab).
static void dsm_variant_5(void)
{
    ENTITY->ignore_player_flag = 4;
    dsm_anim(Rebirth_Side() ? 0x10 : 0x0F);
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control     = 0;
    ENTITY->blend_counter      = 0;
    MP_SEG      = 0;
    MP_TICKS    = 0;
    MP_TIMER_A  = 2;
    MP_ALERTED  = 1;
    MP_ANGLE_BK = ENTITY->angle;
    ENTITY->angle = (short)getAngleTowardsTarget(g_playerEntity.scaMatrixData.localMatrix.t[0],
                                                 g_playerEntity.scaMatrixData.localMatrix.t[2]);
    dsm_step_1();
}

// 0x20507b4 (mp_variant_6, 6 and 7). DS: the frame position set with the
// counter; the poison tint (0x20d95b4(e, 0x12, 0x0d, 0x10): 0x10 the plain
// colour) for BOTH 6 and 7 - the PC arms it for 7 only.
// GUESS: 0x20d95b4's colour less 0x10 is the PC's FUN_00473d10 (2, -3, 0).
static void dsm_variant_6(void)
{
    ENTITY->ignore_player_flag = 5;
    ENTITY->health             = -1;
    dsm_anim(((unsigned int)rand() & 1) ? 0 : 7);
    ENTITY->animation_frame_id = (unsigned char)(rand() & 0xF);
    ENTITY->timing_control     = 0;
    ENTITY->blend_counter      = 0;
    MP_TICKS = 1;
    RebirthEnemy_SetPosition(ENTITY->animation_frame_id);
    FUN_00473d10(2, -3, 0, 0, 0x100, (char)ENTITY->id);
}

// 0x205060c (mp_variant_8, 8 and 9). DS: the frame position set with the
// counter; the two tint timers (40) and the red / green steps (2 / 3) for
// EVERY such plant - the PC only for behaviour byte 0x29; the sound only for
// 0x29 (as the PC).
static void dsm_variant_8(void)
{
    ENTITY->ignore_player_flag = 6;
    unsigned int side = (unsigned int)rand() & 1;
    if ((s_mpLastSides & 3) == side * 3) side ^= 1;
    s_mpLastSides = (s_mpLastSides << 1) | side;
    dsm_anim(side ? 0x11 : 0x13);
    ENTITY->animation_frame_id = (unsigned char)(((unsigned char)rand() & 7) * 3);
    if (ENTITY->animationId == 0x11) {
        ENTITY->animation_frame_id =
            (unsigned char)(((unsigned char)rand() & 7) * 3 + ENTITY->animation_frame_id);
    }
    ENTITY->timing_control = 0;
    ENTITY->blend_counter  = 0x1F;
    MP_FIDGET = 0;
    MP_TICKS  = 1;
    RebirthEnemy_SetPosition(ENTITY->animation_frame_id);
    MP_TIMER_A  = 0x28;
    MP_TIMER_B  = 0x28;
    MP_ANGLE_BK = 2;
    MP_SWERVE   = 3;
    if ((char)ENTITY->behavior_flags == 0x29) dsm_snd(0x7d);
}

static void (*const s_dsmVariant[10])(void) = {
    /* 0  0x2050a30 */ mp_variant_0,
    /* 1  0x2050a30 */ mp_variant_0,
    /* 2  0x20509d4 */ dsm_variant_2,
    /* 3  0x20509a0 */ dsm_variant_3,
    /* 4  0x205092c */ dsm_variant_4,
    /* 5  0x20508a4 */ dsm_variant_5,
    /* 6  0x20507b4 */ dsm_variant_6,
    /* 7  0x20507b4 */ dsm_variant_6,
    /* 8  0x205060c */ dsm_variant_8,
    /* 9  0x205060c */ dsm_variant_8,
};

// 0x2050a50 (mp_select_variant): SAME.
static void dsm_select_variant(void)
{
    if ((ENTITY->behavior_flags & 0x80) == 0) {
        const unsigned int idx = (unsigned int)(ENTITY->behavior_flags & 0xF);
        if (idx < 10) s_dsmVariant[idx]();
    } else {
        mp_variant_0();
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 8);
    }
    MP_STEP16 = 0;
}

// ============================================================================
// The steps - behaviour 2's list 0x211ce8c (0..5), behaviour 3's 0x211ce44
// (0, 1), behaviour 4's 0x211ce7c (0..3): the PC's one twelve-case list
// entered at 0 / 6 / 8 is three lists on the DS, the drain (0x204fe20) in
// two of them.
// ============================================================================

// 0x205018c - behaviour 2 step 0 (mp_step_00). DS: the player can be caught
// (0x20ad804) where the PC asks for the hit flag 0.
static void dsm_step_0(void)
{
    if (MP_ANIM_END != 0 && ENTITY->animationId == 1) {
        dsm_anim(8);
        ENTITY->timing_control = 0;
        ENTITY->blend_counter  = 0x0F;
    }
    if (ENTITY->animationId != 1) {
        dsm_idle_fidget();
        if (g_playerEntity.action_behavior == 0x14) dsm_step(1, 0x80);
    }
    if (MP_DIST > 0x2134) {
        ENTITY->ignore_player_flag = 0;
        ENTITY->behavior_flags     = 0;
    }
    if (MP_HOLDOFF != 0) {
        MP_HOLDOFF = (short)(MP_HOLDOFF - 1);
        return;
    }
    if (MP_DIST < 0x708 && dsm_player_free()) {
        MP_STEP = (unsigned char)(MP_STEP + 1);
        dsm_anim(Rebirth_Side() ? 10 : 4);
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->blend_counter      = 0;
        if ((short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x200) != 0) {
            MP_STEP    = 4;
            MP_TIMER_A = 2;
        }
    }
}

// 0x2050058 - behaviour 2 step 1, the grab (mp_step_01). DS: the player is
// PUT 1280 in front of the plant (x + cos * 5 / 16, z - sin * 5 / 16, then
// z - 0x40 caught from behind / + 0x60 from the front - along z whatever the
// facing), turned to the plant's facing + 0x800 when caught from behind
// (the PC: the grab-target lerp, 0x00489ee0, and the turn at the release);
// his +0xa1 is the side (0 behind, 1 front: the PC's attackAnim - 2); his
// blend 0. 0x20d9818 taken as the PC's is_facing_toward_entity.
static void dsm_step_1(void)
{
    MP_STEP = (unsigned char)(MP_STEP + 1);
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 2);
    const int facing = (int)(char)is_facing_toward_entity(&g_playerEntity);
    if (facing == 0) {
        g_playerEntity.attackAnim     = 0;
        g_playerEntity.directionAngle = (short)(ENTITY->angle + 0x800);
    } else {
        g_playerEntity.attackAnim     = 1;
        g_playerEntity.directionAngle = ENTITY->angle;
    }
    g_playerEntity.unk_8c = 0;
    const int a = ENTITY->angle;
    g_playerEntity.scaMatrixData.localMatrix.t[0] =
        ENTITY->scaMatrixData.localMatrix.t[0] + (RebirthEnemy_Cos(a) * 5) / 16;
    int z = ENTITY->scaMatrixData.localMatrix.t[2] - (RebirthEnemy_Sin(a) * 5) / 16;
    z += (facing == 0) ? -0x40 : 0x60;
    g_playerEntity.scaMatrixData.localMatrix.t[2] = z;
    g_playerEntity.isBeingAttackedFlag = 1;
    dsm_player_held();
    g_playerEntity.flags = (unsigned char)(g_playerEntity.flags | 2);
    dsm_snd(0x79);
}

// 0x204ff84 - behaviour 2 step 2, the reel (mp_step_02). DS: a player out of
// state 6 is put back in the hold (6, 0x0f, blend 0, hit 1); the kept frame
// timer +0x188 cleared for the drain's cry.
static void dsm_step_2(void)
{
    if (g_playerEntity.animationId != 6) {
        dsm_player_held();
        g_playerEntity.unk_8c = 0;
        g_playerEntity.isBeingAttackedFlag = 1;
    }
    MP_ANGLE_BK = ENTITY->angle;
    entity_rotate_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x80);
    if (MP_ANIM_END != 0) {
        MP_STEP = (unsigned char)(MP_STEP + 1);
        dsm_anim(Rebirth_Side() ? 0x0B : 5);
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->blend_counter      = 0;
        MP_TICKS   = 0x3C;                    // 0xb4 in Master of Knifing (0x213ad48 + 4)
        MP_TIMER_A = 0x0C;
        MP_TIMER_B = 0;
        dsm_snd(0x7a);
        dsm_cry();
    }
}

// 0x204fe20 - the drain (mp_step_03; behaviour 2 step 3, behaviour 4 step 1).
// DS: the hold worn off by 0x20554f8(1); the player cries every 61 updates;
// the move comes round to its frame 1; at the end the player's own move is
// put on its frame 0x19 with his sub-state 2.
static void dsm_drain(void)
{
    MP_TIMER_A = (short)(MP_TIMER_A - 1);
    if (MP_TIMER_A == 0) {
        dsm_hurt_player(2);
        if ((char)ENTITY->behavior_flags == 5 && g_playerEntity.health < 0) g_playerEntity.health = 0;
        MP_TIMER_A = 0x0C;
    }
    if (0x3C < MP_TIMER_B) {
        MP_TIMER_B = 0;
        dsm_cry();
    }
    MP_TIMER_B = (short)(MP_TIMER_B + 1);
    if ((short)MP_TICKS < 1 || g_playerEntity.health < 0) {
        if (MP_ANIM_END != 0) {
            MP_STEP = (unsigned char)(MP_STEP + 1);
            dsm_anim(Rebirth_Side() ? 0x0C : 6);
            ENTITY->timing_control = 0;
            g_playerEntity.animation_frame_id = 0x19;
            g_playerEntity.action_state = 2;
            Rebirth_SetFrame(0x19);
        }
    } else {
        MP_TICKS = (unsigned short)((short)MP_TICKS - (short)dsm_struggle());
        if (MP_ANIM_END != 0) dsm_frame(1);
    }
}

// 0x204fde4 = mp_step_04 to the letter (the grab that never landed).

// 0x204fd24 - behaviour 2 step 5 (mp_step_05): SAME, on its moves.
static void dsm_step_5(void)
{
    if (MP_ANIM_END == 0) return;
    MP_TIMER_A = (short)(MP_TIMER_A - 1);
    if (MP_TIMER_A == 0) {
        if (0xA8C < MP_DIST) {
            ENTITY->ignore_player_flag = 0;
            ENTITY->behavior_flags     = 3;
        } else {
            MP_STEP = 0;
            dsm_anim(8);
            ENTITY->animation_frame_id = 0;
            ENTITY->timing_control     = 0;
            ENTITY->blend_counter      = 0x0F;
        }
        MP_HOLDOFF = 0x1E;
        return;
    }
    dsm_anim(ENTITY->animationId + 2);
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control     = 0;
    ENTITY->blend_counter      = 0x0F;
    dsm_snd(0x77);
}

static void (*const s_dsmStep2[6])(void) = {
    /* 0  0x205018c */ dsm_step_0,
    /* 1  0x2050058 */ dsm_step_1,
    /* 2  0x204ff84 */ dsm_step_2,
    /* 3  0x204fe20 */ dsm_drain,
    /* 4  0x204fde4 */ mp_step_04,
    /* 5  0x204fd24 */ dsm_step_5,
};

// 0x204fbe8 - behaviour 3 step 0, the bite (mp_step_06). DS: the player can be
// caught (0x20ad804) where the PC asks for the hit flag 0; a kill leaves
// health 0 (0x20ad70c(0), as the PC).
static void dsm_bite(void)
{
    MP_ANIM_END = (short)(unsigned char)dsm_step(1, 0x200);
    if (MP_ANIM_END != 0) {
        MP_STEP    = (unsigned char)(MP_STEP + 1);
        MP_FIDGET  = 0;
        MP_ALERTED = 0;
    }
    if (ENTITY->animation_frame_id == 6 && dsm_player_free() &&
        (short)turn_toward_target((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t, 0x400) == 0) {
        const short pa = g_playerEntity.directionAngle;
        g_playerEntity.action_state = 0;
        const int front = (0x400 < pa && pa < 0xC00) ? 0 : 1;
        g_playerEntity.action_behavior     = (unsigned char)(front + 0x66);
        g_playerEntity.isBeingAttackedFlag = (unsigned char)(front + 1);
        if (dsm_hurt_player(2)) g_playerEntity.health = 0;
        dsm_snd(0x78);
        MP_HOLDOFF = 1;
    }
}

// 0x204fb80 - behaviour 3 step 1, back to the sway (mp_step_07). DS: its
// idle test is 0x2050404 (dsm_sub_1).
static void dsm_sway(void)
{
    dsm_idle_fidget();
    dsm_sub_1();
    if (0x2133 < MP_DIST) {
        ENTITY->ignore_player_flag = 0;
        ENTITY->behavior_flags     = 1;
    }
    dsm_step(1, 0x80);
    if (g_playerEntity.action_behavior == 0x14) dsm_step(1, 0x80);
}

static void (*const s_dsmStep3[2])(void) = {
    /* 0  0x204fbe8 */ dsm_bite,
    /* 1  0x204fb80 */ dsm_sway,
};

// 0x204fa30 - behaviour 4 step 0, the vine comes up (mp_step_08). DS: the
// count shown is SET from table 0x212cf70 {8, 12, 14, 15} (the PC walks its
// cursor down to {8, 4, 2, 0}, revealing from the tip); the drain's move
// starts on its frame 1; the cry timer cleared.
static const short s_dsmExtendCount[4] = { 8, 12, 14, 15 };       // 0x212cf70

static void dsm_extend(void)
{
    if (MP_TIMER_A == 0 && (short)MP_TICKS < 4) {
        MP_SEG   = s_dsmExtendCount[(short)MP_TICKS];
        MP_TICKS = (unsigned short)(MP_TICKS + 1);
    } else {
        MP_TIMER_A = (short)(MP_TIMER_A - 1);
    }
    if (MP_ANIM_END != 0) {
        MP_STEP = (unsigned char)(MP_STEP + 1);
        dsm_anim(Rebirth_Side() ? 0x0B : 5);
        dsm_frame(1);
        ENTITY->timing_control = 0;
        ENTITY->blend_counter  = 0;
        g_playerEntity.flags = (unsigned char)(g_playerEntity.flags | 8);
        MP_TICKS   = 0x3C;                    // 0xb4 in Master of Knifing
        MP_TIMER_A = 0x0C;
        MP_TIMER_B = 0;
        dsm_snd(0x7a);
        dsm_cry();
    }
}

// 0x204f9f8 - behaviour 4 step 2 (mp_step_10). DS: the count shown is left
// (15); the PC clears its cursor.
static void dsm_retract_arm(void)
{
    MP_STEP = (unsigned char)(MP_STEP + 1);
    dsm_anim(0x12);
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control     = 0;
    ENTITY->blend_counter      = 0;
    MP_TICKS = 0;
}

// 0x204f970 - behaviour 4 step 3, the vine goes back (mp_step_11). DS: past
// frame 2 the count shown is table 0x212cf78 [10 - n] (14, 12, 9, 7, 5, 4, 3,
// 2, 1, 0, 0 - the PC's retract stops read backwards), n counting every such
// update; at the move's end the count is 0 again.
static const short s_dsmRetractCount[11] = { 0, 0, 1, 2, 3, 4, 5, 7, 9, 12, 14 };   // 0x212cf78

static void dsm_retract(void)
{
    if (ENTITY->animation_frame_id > 2) {
        const short n = (short)MP_TICKS;
        if (n <= 10) MP_SEG = s_dsmRetractCount[10 - n];
        MP_TICKS = (unsigned short)(n + 1);
    }
    if (MP_ANIM_END != 0) {
        ENTITY->ignore_player_flag = 0;
        if (ENTITY->behavior_flags != 0x80) ENTITY->behavior_flags = 2;
        ENTITY->angle = MP_ANGLE_BK;
        MP_SWERVE  = 0;
        MP_HOLDOFF = 0;
        MP_SEG     = 0;
    }
}

static void (*const s_dsmStep4[4])(void) = {
    /* 0  0x204fa30 */ dsm_extend,
    /* 1  0x204fe20 */ dsm_drain,
    /* 2  0x204f9f8 */ dsm_retract_arm,
    /* 3  0x204f970 */ dsm_retract,
};

// ============================================================================
// The behaviours - table 0x211cebc, read at (+0x91 - 1); +0x91 = 0 reads the
// bare return before it (0x204f3d4).
// ============================================================================

// 0x20504a4 (mp_behavior_1): SAME, on its moves and the DS's tests.
static void dsm_behavior_1(void)
{
    if ((ENTITY->behavior_flags & 0x20) != 0) {
        ENTITY->ignore_player_flag = 0;
        return;
    }
    if (MP_FIDGET == 0) {
        dsm_anim(((unsigned int)rand() & 1) ? 0 : 7);
        ENTITY->timing_control = 0;
        ENTITY->blend_counter  = 0x1F;
        MP_FIDGET = (short)((unsigned short)rand() & 0x1F);
        return;
    }
    MP_FIDGET = (short)(MP_FIDGET - 1);
    if (ENTITY->behavior_flags != 0x80) {
        const unsigned int idx = (unsigned int)(ENTITY->behavior_flags & 0xF);
        if (idx < 4) s_dsmSub[idx]();               // the DS: no bound (entries 4.. are the death's and the steps')
    }
    if ((char)ENTITY->behavior_flags != 2 && dsm_step(1, 0x80) != 0) ENTITY->ignore_player_flag = 0;
    if (*(unsigned int*)&g_playerEntity.animationId == 0x140301 && dsm_step(1, 0x80) != 0)
        ENTITY->ignore_player_flag = 0;
}

// 0x20502bc (mp_behavior_2): SAME.
static void dsm_behavior_2(void)
{
    if ((ENTITY->behavior_flags & 0x20) != 0) {
        ENTITY->ignore_player_flag = 0;
        return;
    }
    MP_ANIM_END = (short)(unsigned char)dsm_step(1, 0x80);
    if (MP_STEP < 6) s_dsmStep2[MP_STEP]();
}

// 0x204fce8 (mp_behavior_3): SAME.
static void dsm_behavior_3(void)
{
    if ((ENTITY->behavior_flags & 0x20) != 0) {
        ENTITY->ignore_player_flag = 0;
        return;
    }
    if (MP_STEP < 2) s_dsmStep3[MP_STEP]();
}

// 0x204fb44 (mp_behavior_4): SAME.
static void dsm_behavior_4(void)
{
    MP_ANIM_END = (short)(unsigned char)dsm_step(1, 0x80);
    if (MP_STEP < 4) s_dsmStep4[MP_STEP]();
}

// 0x204f934 (mp_behavior_5): SAME.
static void dsm_behavior_5(void)
{
    ENTITY->health = -1;
    if (MP_TICKS != 0) {
        dsm_step(1, 0x100);
        MP_TICKS = (unsigned short)(MP_TICKS - 1);
    }
}

// 0x204f7cc (mp_behavior_6). DS: the 50% re-roll is bit 7 of (roll + the
// body's byte +6 x 4); the two tint steps run for EVERY plant in this
// behaviour (the PC: behaviour byte 0x29 only) - and in the death's thrash,
// where +0x18e is the kept facing.
// GUESS: the DS's +6 is the body's slot in the enemy list (it only shifts a
// random byte: still 50%).
static void dsm_behavior_6(void)
{
    if (dsm_step(1, 0x80) != 0) {
        const int slot = (int)(ENTITY - g_EnemiesList);
        if ((((unsigned int)rand() + (unsigned int)(slot * 4)) & 0x80) != 0) {
            dsm_anim(((unsigned int)rand() & 1) ? 0x11 : 0x13);
            ENTITY->blend_counter = 0x1F;
        }
    }
    MP_TIMER_A = (short)(MP_TIMER_A - 1);
    if (MP_TIMER_A == 0) {
        if (MP_ANGLE_BK != 0) {
            scd_model_tint_apply(1, 0, 0, 0, 0x100, ENTITY->id);
            MP_ANGLE_BK = (short)(MP_ANGLE_BK - 1);
        }
        MP_TIMER_A = 0x28;
    }
    MP_TIMER_B = (short)(MP_TIMER_B - 1);
    if (MP_TIMER_B == 0) {
        if (MP_SWERVE != 0) {
            scd_model_tint_apply(0, -1, 0, 0, 0x100, ENTITY->id);
            MP_SWERVE = (short)(MP_SWERVE - 1);
        }
        MP_TIMER_B = 0x28;
    }
}

static void dsm_noop(void) { }            // 0x204f3d4 / 0x204f3d8

static void (*const s_dsmBehavior[7])(void) = {
    /* 0  0x204f3d4 */ dsm_noop,
    /* 1  0x20504a4 */ dsm_behavior_1,
    /* 2  0x20502bc */ dsm_behavior_2,
    /* 3  0x204fce8 */ dsm_behavior_3,
    /* 4  0x204fb44 */ dsm_behavior_4,
    /* 5  0x204f934 */ dsm_behavior_5,
    /* 6  0x204f7cc */ dsm_behavior_6,
};

// ============================================================================
// The states - table 0x211cea4 (six: 4 and 5 bare returns).
// ============================================================================

// 0x2050c9c - state 0 (mp_init). DS: the model asked for by number (pack 20,
// em0f00 - ours the loader's); move 0 from +0xa1 = 0xff; the count shown 0;
// the DS's player handler put in the state-6 table (0x213aee4 [15] =
// 0x204f3ac: ours RebirthMPlant_PlayerHeld, called from the PC's slot); NO
// joint hidden here (the hide pass does it); behaviour bit 1: health -1 and
// no shadow, as the PC.
// Not ported: the engine shadow's sizes (0x2091624(e + 0x54, 0.25, 1.25) -
// ours keeps the PC's quad, 500 / 100), the plain tint (0x20d95b4(e, 0x10,
// 0x10, 0x10)), byte +7 = 0xb (a DS body byte with no PC field).
static void dsm_init(void)
{
    MP_STATE32 = 1;
    ENTITY->health = 1;
    ENTITY->Sca_info = (unsigned int)(void*)s_mpScaInfo;             // 0x211ce4c: the same six shorts
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1F);
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 10);
    ENTITY->animation_frame_id = 0;
    ENTITY->timing_control     = 0;
    ENTITY->blend_counter      = 0;
    ENTITY->animationId        = 0xFF;
    dsm_anim(0);

    ResetJointTransforms();
    g_svecScratch.x = 0;
    g_svecScratch.y = 0;
    g_svecScratch.z = 0;
    g_animFrameIdSave = 0x00404040;
    FUN_004565f0(&g_svecScratch, (SVECTOR*)&ENTITY->pushVelocity, 500, 100);

    MP_SHADOW  = 1;
    MP_HOLDOFF = 0;
    MP_FIDGET  = 0;
    MP_ALERTED = 1;
    MP_HITS    = 0;
    MP_SEG     = 0;
    dsm_step(1, 0x80);
    g_rebirthMPlantHold = false;
    s_mpLastSides = 0;
    if ((ENTITY->behavior_flags & 2) != 0) {
        ENTITY->health = -1;
        MP_SHADOW      = 0;
    }
}

// 0x2050aa0 - state 1 (mp_state_check). DS: the hide pass before and after
// the behaviour (for the behaviour byte as it was on entry); the rest SAME.
static void dsm_state_check(void)
{
    const unsigned char flags = ENTITY->behavior_flags;
    if ((flags & 0x40) != 0) {
        ENTITY->state = 3;
        ENTITY->ignore_player_flag = 0;
        return;
    }
    ENTITY->status_flags = (unsigned char)(ENTITY->status_flags & 0x1F);
    if (flags < 2) entity_check_visual_range(5000);
    if ((unsigned char)(flags - 3) < 2) {
        ENTITY->status_flags = (unsigned char)(ENTITY->status_flags | 0xC0);
        entity_check_visual_range(5000);
    }
    int dz = g_playerEntity.scaMatrixData.localMatrix.t[2] - ENTITY->scaMatrixData.localMatrix.t[2];
    if (dz < 0) dz = -dz;
    int dx = g_playerEntity.scaMatrixData.localMatrix.t[0] - ENTITY->scaMatrixData.localMatrix.t[0];
    if (dx < 0) dx = -dx;
    MP_DIST = dx + dz;
    if (MP_BEHAVIOR == 0) {
        MP_STEP16 = 0;
        dsm_select_variant();
    }
    dsm_hide_pass(flags);
    const unsigned int behavior = MP_BEHAVIOR;
    if (behavior < 7) s_dsmBehavior[behavior]();
    dsm_hide_pass(flags);
    MP_STATE_BK = MP_STATE32;
}

// 0x204f778 - state 2 (mp_damaged): SAME (flag 0x5b after the fourth hit).
static void dsm_damaged(void)
{
    MP_HITS = (short)(MP_HITS + 1);
    if ((unsigned short)MP_HITS > 3) Flg_on((int)(void*)g_ScenarioFlags, SCENARIO_FLAG_MONSTER_PLANT_PROG);
    MP_STATE32 = MP_STATE_BK;
    ENTITY->hit_state = 0;
    dsm_state_check();
}

// 0x204f748 - state 3 (mp_die), table 0x211ce70.
static void dsm_die_1(void);

// 0x204f6a0 (mp_die_case_0): SAME.
static void dsm_die_0(void)
{
    ENTITY->blend_counter      = 0x1F;
    ENTITY->ignore_player_flag = 1;
    MP_FIDGET = 0;
    const int r1 = rand();
    const int r2 = rand();
    MP_TICKS = (unsigned short)(((unsigned short)r1 & 0x1F) + ((unsigned short)r2 & 0x1F) + 1);
    ENTITY->health = -1;
    dsm_die_1();
}

// 0x204f500 (mp_die_case_1). DS: the twitch's frame position set with the
// counter; the thrash is the DS's behaviour 6 (its tint steps included).
static void dsm_die_1(void)
{
    if (MP_TICKS != 0) {
        MP_TICKS = (unsigned short)(MP_TICKS - 1);
        if (MP_TICKS != 0) {
            dsm_behavior_6();
            return;
        }
        dsm_anim(0x0E);
        ENTITY->animation_frame_id = 0;
        ENTITY->timing_control     = 0;
        ENTITY->blend_counter      = 0x1F;
    }
    if (dsm_step(1, 0x80) != 0) {
        ENTITY->ignore_player_flag = (unsigned char)(ENTITY->ignore_player_flag + 1);
        rand();                                     // the first roll is not used (as the PC)
        dsm_anim(((unsigned int)rand() & 1) ? 0 : 7);
        ENTITY->animation_frame_id = (unsigned char)(rand() & 0xF);
        ENTITY->timing_control     = 0;
        ENTITY->blend_counter      = 0x1F;
        RebirthEnemy_SetPosition(ENTITY->animation_frame_id);
        MP_TICKS   = (unsigned short)(((unsigned short)rand() & 0xF) + 0x32);
        MP_TIMER_A = 4;
        MP_TIMER_B = 8;
    }
}

// 0x204f3dc (mp_die_case_2): SAME.
static void dsm_die_2(void)
{
    if (((unsigned int)rand() & 0x3F) < (unsigned int)(int)(short)MP_TICKS) {     // an unsigned compare on the DS
        dsm_step(1, 0x80);
        dsm_step(1, 0x80);
    }
    MP_TICKS = (unsigned short)(MP_TICKS - 1);
    if (MP_TICKS == 0) {
        ENTITY->ignore_player_flag = (unsigned char)(ENTITY->ignore_player_flag + 1);
        Flg_on((int)(void*)g_EnemiesFlags, ENTITY->death_event_id);       // 0x20b3864
    }
    if ((ENTITY->behavior_flags & 1) != 0) {
        MP_TIMER_A = (short)(MP_TIMER_A - 1);
        if (MP_TIMER_A == 0) {
            scd_model_tint_apply(1, 0, 0, 0, 0x100, ENTITY->id);
            MP_TIMER_A = 4;
        }
        MP_TIMER_B = (short)(MP_TIMER_B - 1);
        if (MP_TIMER_B == 0) {
            scd_model_tint_apply(0, 1, 0, 0, 0x100, ENTITY->id);
            MP_TIMER_B = 8;
        }
    }
}

static void dsm_die(void)
{
    switch (ENTITY->ignore_player_flag) {
    case 0: dsm_die_0(); break;
    case 1: dsm_die_1(); break;
    case 2: dsm_die_2(); break;
    default: break;                                 // 0x204f748: < 3 only
    }
}

static void (*const s_dsmState[6])(void) = {
    /* 0  0x2050c9c */ dsm_init,
    /* 1  0x2050aa0 */ dsm_state_check,
    /* 2  0x204f778 */ dsm_damaged,
    /* 3  0x204f748 */ dsm_die,
    /* 4  0x204f3d8 */ dsm_noop,
    /* 5  0x204f3d4 */ dsm_noop,
};

// ============================================================================
// 0x2050db0 - the update (monster_plant_update). DS: the state call, the
// field the PC clears, the switch-zone byte - made 0 for a dormant plant
// (behaviour byte 2) with nothing shown; +0x82 = shadow bit 0 for the
// engine's shadow (ours: the PC's quad at joint 11 under the PC's two tests).
// NO hit box moved onto the vine's head (the PC writes joint 11 less the body
// into the hit data every update; the DS leaves its hit data alone).
// Not ported: the Master of Knifing call (0x213ad48 + 4: 0x20937bc).
// ============================================================================
static void dsm_update(void)
{
    if ((g_message_flags & 4) != 0) {
        const unsigned int state = ENTITY->state;
        if (state < 6) s_dsmState[state]();
    }
    ENTITY->scaMatrixData.field_00 = 0;
    ENTITY->has_enter_switch_zone = (unsigned char)is_entity_in_switch_zone(
        (VECTOR*)&ENTITY->scaMatrixData.localMatrix.t[0], g_CurrentRdtDataTypePtr);
    if ((char)ENTITY->behavior_flags == 2 && MP_SEG == 0) ENTITY->has_enter_switch_zone = 0;
    if (ENTITY->jointsStructs != NULL && ENTITY->has_enter_switch_zone != 0 && (MP_SHADOW & 1) != 0) {
        entity_add_fade_sprite((VECTOR*)ENTITY->jointsStructs[11].world.t,
                               (short*)&ENTITY->pushVelocity, 0, ENTITY->angle);
    }
}

// ============================================================================
// The player's side: 0x204f3ac, put by the plant's set-up in the player's
// state-6 table at [15] (0x213aee4 + 0x3c) - the slot of the PC's
// player_anim_dispatch_4b1a90 (0x0045c460, DAT_004c10b0). It dispatches on
// the player's sub-state through table 0x211ce58 (no bound; entry 3 would be
// the plant's 0x2050480). ENTITY is the player while it runs.
// ============================================================================

// 0x204f330 - sub-state 0 (player_plant_hold_00). DS: move 0x805c (caught
// from behind) or 0x805d (from the front), by his +0xa1 the grab set; his
// frame, hold and blend 0; no step this update.
static void dsm_player_caught(void)
{
    const unsigned char side = g_playerEntity.attackAnim;
    g_playerEntity.action_state = (unsigned char)(g_playerEntity.action_state + 1);
    g_playerEntity.animation_frame_id = 0;
    g_playerEntity.unk_bf = 0;
    g_playerEntity.unk_8c = 0;
    if (side == 0)      Rebirth_Play(0x805c);
    else if (side == 1) Rebirth_Play(0x805d);
}

// 0x204f2dc - sub-state 1 (player_plant_hold_01): a step of the move with
// its root motion in x and z (0x2091014(0, 0x80, 5)); past frame 0x18 back to
// frame 10 (as the PC).
static void dsm_player_struggle(void)
{
    Rebirth_StepRoot(0, 0x80, 5);
    if (g_playerEntity.animation_frame_id > 0x18) {
        g_playerEntity.animation_frame_id = 10;
        Rebirth_SetFrame(10);
    }
}

// 0x204f264 - sub-state 2 (player_plant_hold_02). DS: the plant put the move
// on its frame 0x19; at the move's END (the PC: frame 0x27) or dead, control
// back, move 0x8000 - and no turn (the DS turned him at the grab).
static void dsm_player_release(void)
{
    const int done = Rebirth_StepRoot(0, 0x80, 5);
    if (done != 0 || g_playerEntity.health < 0) {
        g_playerEntity.animationId         = 1;
        g_playerEntity.animFrameId         = 0;
        g_playerEntity.action_behavior     = 0;
        g_playerEntity.action_state        = 0;
        g_playerEntity.isBeingAttackedFlag = 0;
        g_playerEntity.flags = (unsigned char)(g_playerEntity.flags & 0xF5);
        Rebirth_Play(0x8000);
        g_rebirthMPlantHold = false;
    }
}

// The DS's handler for the player a DS monster plant holds. False: not such
// a hold - the PC's runs.
bool RebirthMPlant_PlayerHeld(void)
{
    if (!g_rebirthMPlantHold || !Rebirth_PlayerDS()) return false;
    switch (g_playerEntity.action_state) {
    case 0: dsm_player_caught();   break;
    case 1: dsm_player_struggle(); break;
    case 2: dsm_player_release();  break;
    default: break;
    }
    return true;
}
