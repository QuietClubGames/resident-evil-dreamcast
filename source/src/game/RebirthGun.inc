// ============================================================================
// RebirthGun.inc - REBIRTH MODE: Deadly Silence's gun states, included by
// PlayerAnimations.cpp (it uses the PC states' own helpers there). Port
// addition, no original address; the addresses are the DS ARM9 program's.
//
// animFrameId 3, action_behavior 0x12-0x1b (DS table 0x21219d4, dispatched
// by 0x20a764c). These are the PC's own states with the DS's moves (0x20adad0
// through RebirthPlayer.cpp), the DS's frame tables (0x2121ac0 end frames,
// 0x2121acc fire, 0x2121b80 / 0x2121b14 / 0x2121c10 the three flashes,
// 0x2121aa0 aim heights) and its additions: letting go of aim early lowers
// the gun, B (or the reload button) reloads while aiming, fire on an empty
// gun reloads when its rounds are carried, and L while aiming turns to the
// next enemy (0x1a). The DS's fields here: +0x16b weaponAimFlags, +0x170
// weaponAimState, +0x9c the target (unk_b8), +0xc0 healthStatusFlags,
// +8 flags.
// ============================================================================
int  Rebirth_Side(void);
void Rebirth_Play(int move);
int  Rebirth_Step(unsigned int mode, int blendStep);
void Rebirth_SetFrame(int f);
void Rebirth_SetEnd(void);
unsigned short Rebirth_PadHeld(void);
unsigned short Rebirth_PadPressed(void);

// The weapon's moves, shared numbers, by item id (0..10): the raise
// (0x2121f7c), the hold (0x2121f94), the shot (0x2121fac), the reload
// (0x2121fc4). +1 aims low, +2 high.
// 0x1ffd504, the DS's add-speed, for the player: (move_speed_current, 0, 0)
// turned by the facing plus the offset with the DS's sine (exactly 4096 on an
// axis), each product divided by 0x1000 toward zero. The PC's Add_speedXZ
// comes out a unit short on an axis: a dog's bite threw the player 249 and
// then 29 a frame where the DS throws 250 and 30 (18 Nov 2026).
static void rbg_add_speed(int angleOffset)
{
    Entity* const e = (Entity*)&g_playerEntity;
    const int a = g_playerEntity.directionAngle + angleOffset;
    const int v = (short)g_playerEntity.move_speed_current;
    e->speed.x = (short)((RebirthEnemy_Cos(a) * v) / 0x1000);
    e->speed.y = 0;
    e->speed.z = (short)((-RebirthEnemy_Sin(a) * v) / 0x1000);
    g_playerEntity.scaMatrixData.localMatrix.t[0] += e->speed.x;
    g_playerEntity.scaMatrixData.localMatrix.t[1] += e->speed.y;
    g_playerEntity.scaMatrixData.localMatrix.t[2] += e->speed.z;
}

static const unsigned short s_rbgRaise[11]  = { 0x8000, 0x8024, 0x802a, 0x8018, 0x802a, 0x802a, 0x8018, 0x8018, 0x8018, 0x8018, 0x8033 };
static const unsigned short s_rbgHold[11]   = { 0x8000, 0x8025, 0x803c, 0x803f, 0x803c, 0x803c, 0x803f, 0x803f, 0x803f, 0x803f, 0x8042 };
static const unsigned short s_rbgShot[11]   = { 0x8000, 0x8021, 0x8034, 0x8037, 0x8034, 0x801c, 0x802d, 0x8043, 0x8043, 0x8043, 0x803a };
static const unsigned short s_rbgReload[11] = { 0x8000, 0x8000, 0x8029, 0x801b, 0x8029, 0x801f, 0x802d, 0x8046, 0x8046, 0x8046, 0x8000 };
// 0x2121ac0 / 0x2121acc / 0x2121b80 / 0x2121b14 / 0x2121c10, weapons 2-10
// (and the launcher's 8 + rounds)
static const unsigned char s_rbgEnd[12] = { 8, 24, 12, 12, 0, 13, 13, 13, 18, 0, 0, 0 };
static const WeaponFireData s_rbgFire[12] = {
    {2, 5, 7, 8, 0}, {3, 5, 7, 8, 0}, {4, 5, 7, 8, 0}, {5, 5, 7, 8, 0}, {6, 0, 0, 0, 0}, {7, 2, 7, 8, 0},
    {8, 2, 7, 8, 0}, {9, 2, 7, 8, 0}, {10, 5, 7, 8, 0}, {0, 0, 0, 0, 0}, {0, 0, 0, 0, 0}, {0, 0, 0, 0, 0},
};
static const WeaponFxEntry s_rbgBill[12] = {
    {1, 17, 0, 0, 50, 540, 0}, {1, 17, 1, 0, 640, 1110, 0}, {1, 17, 2, 0, 50, 680, 0}, {1, 17, 10, 0, 160, 680, 0},
    {0, 0, 0, 0, 0, 0, 0}, {2, 8, 7, 0, 400, 660, 0}, {2, 8, 7, 0, 400, 660, 0}, {2, 8, 7, 0, 400, 660, 0},
    {1, 11, 9, 0, -190, 1020, 90}, {1, 11, 9, 0, -190, 1020, -60}, {1, 11, 9, 0, -60, 1040, 90}, {1, 11, 9, 0, -60, 1040, -60},
};
static const WeaponFxEntry s_rbgMuzzle[12] = {
    {3, 5, 0, 0, 278, -2610, -188}, {25, 5, 9, 0, 360, -2150, -128}, {3, 5, 0, 0, 278, -2610, -188}, {99, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0}, {99, 0, 0, 0, 0, 0, 0}, {99, 0, 0, 0, 0, 0, 0}, {99, 0, 0, 0, 0, 0, 0},
    {2, 9, 3, 0, 896, -2544, -300}, {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0},
};
static const WeaponFxEntry s_rbgFlash2[12] = {
    {2, 9, 3, 0, -256, 680, 32}, {2, 9, 3, 0, 640, 1400, 0}, {2, 9, 3, 0, -224, 720, 0}, {2, 9, 3, 0, -64, 768, 0},
    {0, 0, 0, 0, 0, 0, 0}, {2, 9, 3, 0, 640, 1060, 0}, {2, 9, 3, 0, 640, 1060, 0}, {2, 9, 3, 0, 640, 1060, 0},
    {2, 8, 2, 0, 304, -1050, 90}, {2, 8, 2, 0, 304, -1050, -60}, {2, 8, 2, 0, 444, -1050, 90}, {2, 8, 2, 0, 444, -1050, -60},
};
// 0x2121aa0: aim heights - long guns, handguns, flamethrower; men then women
static const short s_rbgAimHeight[12] = {
    -2320, -1850, -2530, -2280, -2020, -1550, -2100, -1900, -2240, -1940, -2000, -1600,
};

static unsigned int rbg_weapon(void)
{
    const unsigned int w = g_playerEntity.equippedWeaponId;
    return (w < 11) ? w : 0;
}
static int rbg_dir(unsigned char flags) { return (flags >> 7) + ((flags & 0x20) >> 4); }   // 0 level, 1 low, 2 high
static unsigned char rbg_anim(unsigned char flags, int base) { return (unsigned char)(((flags & 0x20) >> 5) * 6 + (flags >> 7) * 3 + base); }
static int rbg_turn(void) { return Rebirth_Side() * -0x10 + 0x48; }
// 0x20a9a40, after a gun or knife-slash step: the room's walls tried at
// where the chest (DS node 1, "mune") now is; what they push it, 0x40 a
// side at most, moves the player - leaning into a wall backs the player off.
extern unsigned char check_room_collision(VECTOR* pos, short radius);
static void rbg_wall(void)
{
    int* t = (int*)g_playerEntity.scaMatrixData.localMatrix.t;
    const int x = t[0], z = t[2];
    const short px = g_playerEntity.position.x, pz = g_playerEntity.position.z;
    RotMatrix((SVECTOR*)&ENTITY->position.pad, &ENTITY->scaMatrixData.localMatrix);
    ApplyLVAndMul0Matrix(&ENTITY->scaMatrixData.localMatrix, &ENTITY->jointsStructs[0].transform, &g_matrixScratch);
    const int cx = g_matrixScratch.t[0], cz = g_matrixScratch.t[2];
    t[0] = cx; g_playerEntity.position.x = (short)x;
    t[2] = cz; g_playerEntity.position.z = (short)z;
    check_room_collision((VECTOR*)t, *(short*)(g_playerEntity.Sca_info + 10));
    int dx = t[0] - cx, dz = t[2] - cz;
    if (dx > 0x40) dx = 0x40; else if (dx < -0x40) dx = -0x40;
    if (dz > 0x40) dz = 0x40; else if (dz < -0x40) dz = -0x40;
    t[0] = x + dx;
    t[2] = z + dz;
    g_playerEntity.position.x = px;
    g_playerEntity.position.z = pz;
}
static int rbg_step(unsigned int mode, int blend)   // 0x20a9b08
{
    const int done = Rebirth_Step(mode, blend);
    rbg_wall();
    return done;
}
static void rbg_turn_input(void)
{
    const unsigned short p = Rebirth_PadHeld();
    if ((p & 8) != 0) g_playerEntity.directionAngle += (short)rbg_turn();
    if ((p & 0x20) != 0) g_playerEntity.directionAngle -= (short)rbg_turn();
}
static void rbg_back_to_hold(void)
{
    g_playerEntity.action_behavior = 0x13;
    g_playerEntity.action_state = 0;
}
static void rbg_effect_zone_step(void)
{
    if ((g_main_state_flags2 & MSF2_EFFECT_ZONE) != 0) PlayEntitySnd(0);
}
// 0x20ac2a4: the weapon's dry click / shot sound - the PC's click.
static void rbg_click(void)
{
    Play3DSnd(1, 9, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
}
// 0x20a9c5c: room left in the gun.
static int rbg_room(void)
{
    const unsigned int w = rbg_weapon();
    const int loaded = ((unsigned char*)g_ItemSlotsPointer)[g_EquippedItemId * 2 - 1];
    const int room = (int)g_ItemMaxQty[(w + 9) * 4] - loaded;
    return room < 0 ? 0 : room;
}
// The aim direction the pad asks for (0x20ab458 / 0x20a9f90).
static unsigned char rbg_aim_asked(unsigned char old)
{
    const unsigned short p = Rebirth_PadHeld();
    unsigned char now = old & 0x1f;
    if (rbg_weapon() == 10) now |= 0x40;
    else if ((p & 0x1000) != 0) now |= 0x80;
    else if ((p & 0x2000) != 0) now |= 0x20;
    else now |= 0x40;
    return now;
}

// 0x20a81c4: aiming high or low by where the hand is (the DS's heights).
static void rbg_aim_pitch(void)
{
    JointStruct* joints = ENTITY->jointsStructs;
    RotMatrix((SVECTOR*)&ENTITY->position.pad, &ENTITY->scaMatrixData.localMatrix);
    ApplyLVAndMul0Matrix(&ENTITY->scaMatrixData.localMatrix, &joints[0].transform, &g_matrixScratch);
    ApplyLVAndMulMatrix(&g_matrixScratch, &joints[9].transform);
    ApplyLVAndMulMatrix(&g_matrixScratch, &joints[10].transform);
    ApplyLVAndMulMatrix(&g_matrixScratch, &joints[11].transform);
    const unsigned int w = rbg_weapon();
    const short* t = s_rbgAimHeight + Rebirth_Side() * 6;
    int k = 0;
    if (w < 6 && w != 3) k = 2;
    else if (w == 6) k = 4;
    const int y = (short)g_playerEntity.scaMatrixData.localMatrix.t[1];
    g_playerEntity.flags &= 0x1f;
    if (w == 10) { g_playerEntity.flags |= 0x40; return; }
    if (g_matrixScratch.t[1] < t[k] + y) g_playerEntity.flags |= 0x80;
    else if (t[k + 1] + y < g_matrixScratch.t[1]) g_playerEntity.flags |= 0x20;
    else g_playerEntity.flags |= 0x40;
}

// Turning to the target the reticle holds (0x20ab9c0 / 0x20aaf04).
static void rbg_face_target(void)
{
    VECTOR* at = (VECTOR*)(g_playerEntity.unk_b8 + 0x34);
    int step = Rebirth_Side() * 0x20 + 0xf0;
    if ((short)turn_toward_target(at, 0x200) == 0) step = Rebirth_Side() * 0x20 + 0xc0;
    if (Rebirth_Side() == 0 && rbg_weapon() == 2 && g_playerEntity.action_behavior == 0x12) step += 0x20;
    entity_rotate_toward_target(at, (unsigned short)step);
}

// 0x12 (0x20ab9c0): raising the gun.
static void rbg_raise(void)
{
    const unsigned int w = rbg_weapon();
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.isBeingAttackedFlag = 0;
        g_playerEntity.move_speed_current = 1;
        g_playerEntity.weaponAimFlags = 0;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.attackAnim = 5;
        Rebirth_Play(s_rbgRaise[w]);
        rbg_effect_zone_step();
        g_playerEntity.weaponAimState = (unsigned short)(player_reticle_enemy() | 2);
    } else if (g_playerEntity.action_state != 1) {
        if (g_playerEntity.action_state == 2) rbg_back_to_hold();
        return;
    }
    const unsigned short p = Rebirth_PadHeld();
    if ((p & 0x40) == 0 && 9 < g_playerEntity.animation_frame_id && (w == 2 || w == 4 || w == 5)) {
        g_playerEntity.action_behavior = 0x17;      // aim let go early: lowered
        g_playerEntity.action_state = 0;
        return;
    }
    if ((p & 0x80) != 0) g_playerEntity.weaponAimState = 0;
    if (g_playerEntity.weaponAimState == 3) rbg_face_target();
    if (rbg_step(0, 0x400) != 0) g_playerEntity.action_state = 2;
    rbg_turn_input();
    if (w == 10) return;
    if ((Rebirth_Side() == 0 && 4 < g_playerEntity.animation_frame_id && (w == 2 || w == 3 || w == 4)) ||
        6 < g_playerEntity.animation_frame_id) {
        if ((p & 0x10) != 0) {                      // quick shot low
            g_playerEntity.weaponAimFlags = (unsigned char)((g_playerEntity.weaponAimFlags & 0x1f) | 0x20);
            g_playerEntity.flags &= 0x1f;
            g_playerEntity.action_behavior = 0x15;
            g_playerEntity.action_state = 0;
            g_playerEntity.attackAnim = 0xb;
            Rebirth_Play(s_rbgRaise[w] + 2);
        } else if ((p & 4) != 0) {                  // quick shot high
            g_playerEntity.weaponAimFlags = (unsigned char)((g_playerEntity.weaponAimFlags & 0x1f) | 0x80);
            g_playerEntity.flags &= 0x1f;
            g_playerEntity.action_behavior = 0x15;
            g_playerEntity.action_state = 0;
            g_playerEntity.attackAnim = 8;
            Rebirth_Play(s_rbgRaise[w] + 1);
        }
    }
}

// 0x20a9b3c: fire held - the shot (0x14) with rounds in, else a click and,
// with its rounds carried, the reload (0x18).
static bool rbg_fire_or_reload(void)
{
    const unsigned int w = rbg_weapon();
    if ((Rebirth_PadHeld() & 0x200) == 0) return false;
    if (weapon_autoaim_check() != 0) {
        g_playerEntity.action_behavior = 0x14;
        g_playerEntity.action_state = (w == 6) ? 3 : 0;
        return true;
    }
    if ((Rebirth_PadPressed() & 0x200) != 0) {
        rbg_click();
        if (weapon_fire_check() != 0 && w != 6 && w != 10) {
            g_playerEntity.action_behavior = 0x18;
            g_playerEntity.action_state = 0;
            return true;
        }
    }
    return false;
}

// 0x20ab458: holding the aim - its input.
static void rbg_hold_input(void)
{
    const unsigned int w = rbg_weapon();
    const unsigned short p = Rebirth_PadHeld();
    if ((p & 0x40) == 0) { g_playerEntity.action_behavior = 0x17; g_playerEntity.action_state = 0; return; }
    const unsigned char old = g_playerEntity.weaponAimFlags;
    const unsigned char now = rbg_aim_asked(old);
    g_playerEntity.weaponAimFlags = now;
    if (g_playerEntity.unk_8c == 0 && rbg_fire_or_reload()) return;
    if ((p & 0x4000) != 0 && weapon_fire_check() != 0 && w != 6 && w != 10 && rbg_room() != 0) {
        g_playerEntity.action_behavior = 0x18;      // B: reload
        g_playerEntity.action_state = 0;
        return;
    }
    if ((Rebirth_PadPressed() & 0x80) != 0 && player_find_aim_target() != 0) {
        g_playerEntity.action_behavior = 0x1a;      // L: the next enemy
        g_playerEntity.action_state = 0;
        g_playerEntity.move_speed_current = 1;
        return;
    }
    if ((old & 0x40) != 0 && (now & 0xa0) != 0) {
        g_playerEntity.action_behavior = 0x15;      // level -> high/low
        g_playerEntity.action_state = 0;
        g_playerEntity.attackAnim = rbg_anim(now, 5);
        Rebirth_Play(s_rbgRaise[w] + rbg_dir(now));
        return;
    }
    if ((old & 0xa0) != 0 && (now & 0x40) != 0) {
        g_playerEntity.action_behavior = 0x16;      // back to level
        g_playerEntity.action_state = 0;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.attackAnim = rbg_anim(old, 5);
        Rebirth_Play(s_rbgRaise[w]);
        Rebirth_SetEnd();
        return;
    }
    if ((old & 0xa0) != (now & 0xa0)) {
        g_playerEntity.action_behavior = 0x1b;      // high <-> low
        g_playerEntity.action_state = 0;
        g_playerEntity.unk_8c = 7;
        g_playerEntity.attackAnim = rbg_anim(now, 5);
        Rebirth_Play(s_rbgRaise[w] + rbg_dir(now));
        Rebirth_SetEnd();
        return;
    }
    if (g_playerEntity.unk_8c != 0 && (p & 0x200) != 0) return;
    if ((p & 8) != 0 || (p & 0x20) != 0) {
        rbg_turn_input();
        if (g_playerEntity.action_state < 2) {
            g_playerEntity.action_state = 2;
            g_playerEntity.move_speed_current = 1;
            g_playerEntity.animation_frame_id = 0;
        }
    } else if (1 < g_playerEntity.action_state) {
        g_playerEntity.action_state = 0;
        g_playerEntity.move_speed_current = 0;
    }
}

// 0x13 (0x20ab830): holding the aim.
static void rbg_hold(void)
{
    const unsigned int w = rbg_weapon();
    const unsigned char f = g_playerEntity.weaponAimFlags;
    switch (g_playerEntity.action_state) {
    case 0:
        g_playerEntity.action_state = 1;
        g_playerEntity.move_speed_current = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.attackAnim = rbg_anim(f, 7);
        Rebirth_Play(s_rbgHold[w] + rbg_dir(f));
        // fall through
    case 1:
        rbg_step(1, 0x400);
        break;
    case 2: {
        const unsigned char was = g_playerEntity.animation_frame_id;
        g_playerEntity.animation_frame_id = (unsigned char)(was + 1);
        if (6 < was) {
            g_playerEntity.attackAnim = (unsigned char)((w - 1) * 3 + 5 + (f >> 7) + ((f & 0x20) >> 4));
            g_playerEntity.animation_frame_id = 0;
            rbg_effect_zone_step();
        }
        rbg_step(0, 0x400);
        break;
    }
    case 3:
        if (g_playerEntity.animation_frame_id == 7) {
            g_playerEntity.action_state = 2;
            g_playerEntity.attackAnim = rbg_anim(f, 7);
            g_playerEntity.animation_frame_id = 0;
        } else {
            rbg_step(0, 0x400);
        }
        break;
    default:
        break;
    }
    rbg_hold_input();
}

// The shot (0x20aa59c): the flashes, the round, the hit, by the DS's frames.
static void rbg_shot(void)
{
    const int k = (int)rbg_weapon() - 2;
    if (rbg_step(1, 0x400) != 0) g_playerEntity.action_state = 2;
    if (k < 0) return;
    const int f = g_playerEntity.animation_frame_id;
    if (f == 2) rbg_aim_pitch();
    if (s_rbgBill[k].b0 == f) {
        ((unsigned char*)g_ItemSlotsPointer)[g_EquippedItemId * 2 - 1] -= 1;
        RunStats_NoteShot();
        const int e = (k == 8) ? (weapon_autoaim_check() & 3) + 8 : k;
        g_playerPosScratch.x = s_rbgBill[e].x;
        g_playerPosScratch.y = s_rbgBill[e].y;
        g_playerPosScratch.z = s_rbgBill[e].z;
        Effect_CreateBillboard(s_rbgBill[e].type, s_rbgBill[e].data, 0, &g_playerEntity.jointsStructs[0xe].world, &g_playerPosScratch, 0);
        if (k == 2 || k == 3) {
            g_playerPosScratch.x = (k == 2) ? 0x32 : 0xa0;
            g_playerPosScratch.y = 0x2a8;
            g_playerPosScratch.z = 0;
            Effect_CreateBillboard(0x11, (k == 2) ? 3 : 0xb, 0, &g_playerEntity.jointsStructs[0xe].world, &g_playerPosScratch, 0);
        }
    }
    if (s_rbgFire[k].fireFrame == f) {
        if (k < 6) apply_weapon_damage(s_rbgFire[k].weaponId);
        Play3DSnd(1, s_rbgFire[k].sfx1, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
        Play3DSnd(1, s_rbgFire[k].sfx2, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
    }
    if (s_rbgMuzzle[k].b0 == f) {
        g_playerPosScratch.x = s_rbgMuzzle[k].x;
        g_playerPosScratch.y = (short)((1 - k) * Rebirth_Side() * 300 + s_rbgMuzzle[k].y);
        g_playerPosScratch.z = s_rbgMuzzle[k].z;
        if (k == 8) g_playerPosScratch.y = (short)(Rebirth_Side() * 500 + s_rbgMuzzle[k].y);
        else if ((k == 0 || k == 2) && (g_playerEntity.weaponAimFlags & 0x20) != 0) g_playerPosScratch.y += 200;
        const int fx = (int)(char)Effect_CreateBillboard(s_rbgMuzzle[k].type, s_rbgMuzzle[k].data, 0,
                                                       &g_playerEntity.scaMatrixData.localMatrix, &g_playerPosScratch, 0);
        if (k == 8) g_effectPool[fx].animHeader[0] = (unsigned char)k;
        else g_effectPool[fx].animHeader[3] = (unsigned char)k;
    }
    if (s_rbgFlash2[k].b0 == f) {
        const int e = (k == 8) ? (weapon_autoaim_check() & 3) + 8 : k;
        g_playerPosScratch.x = s_rbgFlash2[e].x;
        g_playerPosScratch.y = s_rbgFlash2[e].y;
        g_playerPosScratch.z = s_rbgFlash2[e].z;
        const int fx = (int)(char)Effect_CreateBillboard(s_rbgFlash2[e].type, s_rbgFlash2[e].data, 0,
                                                       &g_playerEntity.jointsStructs[0xe].world, &g_playerPosScratch, 0);
        g_effectPool[fx].animHeader[0] = (unsigned char)k;
    }
    if (k == 1 && (f == 7 || f == 9)) apply_weapon_damage(s_rbgFire[k].weaponId);
    const unsigned short p = Rebirth_PadHeld();
    if (s_rbgEnd[k] < f && (p & 0x40) == 0) rbg_back_to_hold();
    if (f == 0x10 && k == 1) Play3DSnd(1, 0x0b, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);
    if (s_rbgEnd[k] < f && k == 1) {
        const unsigned char a = g_playerEntity.weaponAimFlags;
        if (((a & 0xa0) != 0 && (p & 0x3000) == 0) || ((a & 0x80) != 0 && (p & 0x1000) == 0) ||
            ((a & 0x20) != 0 && (p & 0x2000) == 0)) {
            rbg_back_to_hold();
            g_playerEntity.weaponAimFlags = (unsigned char)((a & 0x1f) | 0x40);
        }
    }
}

// The held shot (0x20a9f90): the flamethrower while fire is held.
static void rbg_held_shot(void)
{
    const unsigned int w = rbg_weapon();
    if ((Rebirth_PadHeld() & 0x200) == 0) { rbg_back_to_hold(); return; }
    const unsigned char old = g_playerEntity.weaponAimFlags;
    const unsigned char now = rbg_aim_asked(old);
    g_playerEntity.weaponAimFlags = now;
    if (weapon_autoaim_check() == 0) { rbg_click(); rbg_back_to_hold(); return; }
    const int f = g_playerEntity.animation_frame_id;
    if (f % 15 == 0) rbg_click();
    if (f % 4 == 0) {
        g_playerPosScratch.x = 0x2a8;
        g_playerPosScratch.y = 0x3fc;
        g_playerPosScratch.z = 0;
        Effect_CreateBillboard(0xc, 0, 0, &g_playerEntity.jointsStructs[0xe].world, &g_playerPosScratch, 0);
    }
    unsigned char* rounds = (unsigned char*)g_ItemSlotsPointer + g_EquippedItemId * 2 - 1;
    if (*rounds != 0xff) *rounds = (unsigned char)(*rounds - 1);
    if ((old & 0x40) != 0 && (now & 0xa0) != 0) {
        g_playerEntity.action_state = 8;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.attackAnim = rbg_anim(now, 5);
        Rebirth_Play(s_rbgShot[w] + rbg_dir(now));
        Rebirth_SetEnd();
        g_playerEntity.weaponAimFlags &= 0xfe;
    } else if ((old & 0xa0) != 0 && (now & 0x40) != 0) {
        g_playerEntity.action_state = 8;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.attackAnim = rbg_anim(old, 5);
        Rebirth_Play(s_rbgShot[w]);
        Rebirth_SetEnd();
        g_playerEntity.weaponAimFlags |= 1;
    } else if ((old & 0xa0) != (now & 0xa0)) {
        g_playerEntity.action_state = 8;
        g_playerEntity.unk_8c = 7;
        g_playerEntity.attackAnim = rbg_anim(now, 5);
        Rebirth_Play(s_rbgShot[w] + rbg_dir(now));
        Rebirth_SetEnd();
        g_playerEntity.weaponAimFlags &= 0xfe;
    } else {
        rbg_step(1, 0x400);
        rbg_turn_input();
    }
}

// 0x14 (0x20ab404, table 0x212e938): the shot and what follows it.
static void rbg_fire(void)
{
    const unsigned int w = rbg_weapon();
    const unsigned char f = g_playerEntity.weaponAimFlags;
    switch (g_playerEntity.action_state) {
    case 0:                                         // 0x20aac2c
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.move_speed_current = 1;
        g_playerEntity.attackAnim = (unsigned char)((((f & 0x20) >> 5) + 1) * 6 + (f >> 7) * 3);
        Rebirth_Play(s_rbgShot[w] + rbg_dir(f));
        rbg_effect_zone_step();
        rbg_shot();
        return;
    case 1:                                         // 0x20aa59c
        rbg_shot();
        return;
    case 2:                                         // 0x20aa44c
        rbg_back_to_hold();
        if (((unsigned char*)g_ItemSlotsPointer)[g_EquippedItemId * 2 - 1] == 0 && w == 5) rbg_click();
        return;
    case 3:                                         // 0x20aa3b4
        g_playerEntity.action_state = 4;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.move_speed_current = 1;
        g_playerEntity.attackAnim = (unsigned char)((((f & 0x20) >> 5) + 1) * 6 + (f >> 7) * 3);
        Rebirth_Play(s_rbgShot[w] + rbg_dir(f));
        // fall through
    case 4:                                         // 0x20aa388
        if (rbg_step(1, 0x400) == 0) g_playerEntity.action_state++;
        return;
    case 5:                                         // 0x20aa340
        g_playerEntity.action_state = 6;
        g_playerEntity.animation_frame_id = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.attackAnim = (unsigned char)(0xe + (f >> 7) + ((f & 0x20) >> 5) * 2);
        // fall through
    case 6:
        rbg_held_shot();
        return;
    case 8:                                         // 0x20a9f5c
        g_playerEntity.action_state = 9;
        g_playerEntity.unk_bf = 0;
        rbg_click();
        // fall through
    case 9:                                         // 0x20a9f08
        if (rbg_step(0, (g_playerEntity.unk_8c == 7) ? 0x200 : 0x400) != 0 && g_playerEntity.unk_8c == 0)
            g_playerEntity.action_state++;
        if ((Rebirth_PadHeld() & 0x14) != 0) g_playerEntity.action_state = 5;
        return;
    case 10:                                        // 0x20a9efc
        g_playerEntity.action_state = 5;
        return;
    default:                                        // 7: nothing (0x20a9f8c)
        return;
    }
}

// 0x15 (0x20ab2f8): the quick shot high/low.
static void rbg_quick(void)
{
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.isBeingAttackedFlag = 0;
        g_playerEntity.animation_frame_id = 0;
        rbg_effect_zone_step();
    } else if (g_playerEntity.action_state != 1) {
        if (g_playerEntity.action_state == 2) rbg_back_to_hold();
        return;
    }
    if (rbg_fire_or_reload()) return;
    rbg_turn_input();
    if (rbg_step(0, 0x400) != 0) g_playerEntity.action_state = 2;
    if ((Rebirth_PadHeld() & 0x14) == 0) rbg_back_to_hold();
}

// 0x16 / 0x1b (0x20aace8): back to level / between high and low.
static void rbg_level(void)
{
    const unsigned int w = rbg_weapon();
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.isBeingAttackedFlag = 0;
        g_playerEntity.animation_frame_id = 0;
        rbg_effect_zone_step();
    } else if (g_playerEntity.action_state != 1) {
        if (g_playerEntity.action_state == 2) rbg_back_to_hold();
        return;
    }
    if (rbg_fire_or_reload()) return;
    rbg_turn_input();
    const unsigned short p = Rebirth_PadHeld();
    if ((p & 0x80) != 0) { rbg_back_to_hold(); return; }
    if (g_playerEntity.action_behavior == 0x16) {
        rbg_step(0, 0x400);
        if ((p & 0x14) != 0) { rbg_back_to_hold(); return; }
    } else {
        rbg_step(0, 0x200);
        unsigned char now = g_playerEntity.weaponAimFlags & 0x1f;
        if ((p & 0x1000) != 0) now |= 0x80;
        else if ((p & 0x2000) != 0) now |= 0x20;
        else { rbg_back_to_hold(); return; }
        if ((g_playerEntity.weaponAimFlags & 0xa0) != (now & 0xa0)) {
            g_playerEntity.weaponAimFlags = now;
            g_playerEntity.unk_8c = 7;
            g_playerEntity.attackAnim = rbg_anim(now, 5);
            Rebirth_Play(s_rbgRaise[w] + rbg_dir(now));
            Rebirth_SetEnd();
        }
    }
    if (g_playerEntity.unk_8c == 0) g_playerEntity.action_state = 2;
}

// 0x17 (0x20ab210): lowering the gun - the raise backwards from frame 10.
static void rbg_lower(void)
{
    const unsigned short p = Rebirth_PadHeld();
    if ((p & 8) != 0) g_playerEntity.directionAngle += 0x50;
    if ((p & 0x20) != 0) g_playerEntity.directionAngle -= 0x50;
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 7;
        g_playerEntity.move_speed_current = 1;
        g_playerEntity.attackAnim = 5;
        Rebirth_Play(s_rbgRaise[rbg_weapon()]);
        g_playerEntity.animation_frame_id = 10;
        Rebirth_SetFrame(10);
        rbg_effect_zone_step();
    }
    if (rbg_step(2, 0x200) != 0) {
        g_playerEntity.animFrameId = 0;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 0;
        g_playerEntity.move_speed_current = 0;
    }
}

// 0x18 (0x20ab05c): the reload, its magazine and sound on the DS's frames
// (0x212e918: handgun / custom handgun 12 and 20, shotgun 15, magnum 12 and
// 33, the launchers 22).
static void rbg_reload_frame(void)
{
    const int f = g_playerEntity.animation_frame_id;
    switch (rbg_weapon()) {
    case 2: case 4:
        if (f == 12 && fire_ammo_volley_gate() != 0) fire_reset_joint15_recoil();
        if (f == 20) { fire_consume_ammo_stack(); Play3DSnd(1, 5, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t); }
        break;
    case 3:
        if (f == 15) { fire_consume_ammo_stack(); Play3DSnd(1, 9, 5, (int)&g_playerEntity.scaMatrixData.localMatrix.t); }
        break;
    case 5:
        if (f == 12) Effect_CreateBillboard(5, 4, 0, NULL, g_playerEntity.jointsStructs[0xe].world.t, 5);
        if (f == 33) { fire_consume_ammo_stack(); Play3DSnd(1, 9, 0xa, (int)&g_playerEntity.scaMatrixData.localMatrix.t); }
        break;
    default:
        if (f == 22) { fire_consume_ammo_stack(); Play3DSnd(1, 5, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t); }
        break;
    }
}

static void rbg_reload(void)
{
    const unsigned int w = rbg_weapon();
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.move_speed_current = 1;
        g_playerEntity.attackAnim = 0xe;
        Rebirth_Play(s_rbgReload[w]);
        g_playerEntity.healthStatusFlags |= 0x80;
        g_message_flags &= 0xffbf;
        rbg_effect_zone_step();
    } else if (g_playerEntity.action_state != 1) {
        if (g_playerEntity.action_state != 2) return;
        Rebirth_Step(0, 0x200);
        if (g_playerEntity.unk_8c != 0) return;
        rbg_back_to_hold();
        g_playerEntity.healthStatusFlags &= 0x7f;
        g_message_flags |= 0x40;
        return;
    }
    if (w >= 2) rbg_reload_frame();
    if (Rebirth_Step(0, 0x400) != 0) {
        rbg_back_to_hold();
        g_playerEntity.healthStatusFlags &= 0x7f;
        g_message_flags |= 0x40;
        if (6 < w) {
            g_playerEntity.action_behavior = 0x18;
            g_playerEntity.action_state = 2;
            g_playerEntity.unk_8c = 7;
            g_playerEntity.unk_bf = 0;
            g_playerEntity.attackAnim = 7;
            g_playerEntity.healthStatusFlags |= 0x80;
            g_message_flags &= 0xffbf;
        }
    }
}

// 0x19 (0x20aafec): the click, 15 updates.
static void rbg_dry(void)
{
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.attackDirection = 0xf;
        rbg_click();
        rbg_effect_zone_step();
    }
    const short was = (short)g_playerEntity.attackDirection;
    g_playerEntity.attackDirection = (unsigned short)(was - 1);
    if (was == 0) rbg_back_to_hold();
}

// 0x1a (0x20aaf04): turning to the enemy L picked.
static void rbg_next_target(void)
{
    if (g_playerEntity.action_state != 0 && (Rebirth_PadPressed() & 0x80) != 0) player_find_aim_target();
    rbg_face_target();
    if ((short)turn_toward_target((VECTOR*)(g_playerEntity.unk_b8 + 0x34), 0x20) == 0) {
        rbg_back_to_hold();
        g_playerEntity.move_speed_current = 0;
    } else if (g_playerEntity.action_state == 0) {
        g_playerEntity.unk_8c = 0;
        g_playerEntity.move_speed_current = 1;
        g_playerEntity.action_state = 1;
        PlayEntitySnd(0);
    }
}

// animFrameId 3 in Rebirth: the DS's gun states. False: not Rebirth.
static bool Rebirth_PlayerGun(void)
{
    if (!Rebirth_PlayerDS()) return false;
    switch (g_playerEntity.action_behavior) {
    case 0x12: rbg_raise(); break;
    case 0x13: rbg_hold(); break;
    case 0x14: rbg_fire(); break;
    case 0x15: rbg_quick(); break;
    case 0x16: case 0x1b: rbg_level(); break;
    case 0x17: rbg_lower(); break;
    case 0x18: rbg_reload(); break;
    case 0x19: rbg_dry(); break;
    case 0x1a: rbg_next_target(); break;
    default: break;
    }
    // (The PC's states end with EntityUpdateWeaponJoint, which slides the
    // player so the gun hand stays where it was. The DS has no such step:
    // its player stands still through every aiming move - position read from
    // the DS running, 16 Nov - and with the DS's moves that slide showed as
    // the player drifting up to 140 units while turning with the gun up.
    // The DS's own after-step is 0x20a9a40, rbg_wall.)
    if (g_playerEntity.equippedWeaponId == 6) rbg_aim_pitch();
    return true;
}

// ============================================================================
// The quick knife (animFrameId 4, action_behavior 0x12-0x16; DS table
// 0x212e898 through 0x20a7510): L draws the knife whatever is held. The
// hand shows the knife from frame 4 of the draw (Rebirth_HandShow, in
// EntityModelLoader.cpp, swaps the hand's model) and the weapon held again
// when it is put away.
// ============================================================================
void Rebirth_HandShow(int knife);                   // 1 the knife, 0 the weapon held
int  Rebirth_StepRoot(unsigned int mode, int blendStep, unsigned int flags);
static const unsigned char s_rbkWindow[12] = { 5, 5, 6, 4, 6, 4, 4, 6, 6, 4, 5, 5 };    // 0x212e90c

// Is one of the big enemies about (kinds 8, 0xd, 0x12, 0x13 - Plant 42 and
// Yawn): then a level slash hits once (0x20a8a90, 0x2053a74).
static bool rbk_big_enemy(void)
{
    Entity* e = g_EnemiesList;
    for (int i = 0; i < 30; i++, e++) {
        if ((e->status_flags & 1) == 0) continue;
        if (e->id == 8 || e->id == 0xd || e->id == 0x12 || e->id == 0x13) return true;
    }
    return false;
}

static void rbk_put_away(void)                      // 0x20a8d54
{
    g_playerEntity.action_behavior = 0x15;
    g_playerEntity.action_state = 0;
    rbg_effect_zone_step();
}

// 0x12 (0x20a9014): drawing the knife.
static void rbk_draw(void)
{
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 1;
        g_playerEntity.isBeingAttackedFlag = 0;
        g_playerEntity.move_speed_current = 1;
        g_playerEntity.attackDirection = 0;
        g_playerEntity.attackAnim = 5;
        Rebirth_Play(0x8020);
        g_playerEntity.weaponAimState = (unsigned short)(player_reticle_enemy() | 2);
        rbg_effect_zone_step();
    }
    const unsigned short p = Rebirth_PadHeld();
    int done = 0;
    if ((p & 0x40) != 0) g_playerEntity.weaponAimState = 0;
    if (g_playerEntity.weaponAimState == 3) {
        VECTOR* at = (VECTOR*)(g_playerEntity.unk_b8 + 0x34);
        const int step = Rebirth_Side() * 0x20 + (((short)turn_toward_target(at, 0x200) == 0) ? 0xc0 : 0xf0);
        const short before = g_playerEntity.directionAngle;
        entity_rotate_toward_target(at, (unsigned short)step);
        if ((unsigned int)step * 2 <= (unsigned int)((step + ((unsigned short)g_playerEntity.directionAngle - before)) & 0xfff)) done = 2;
    }
    if ((p & 0x80) == 0 && 4 < g_playerEntity.animation_frame_id) { rbk_put_away(); return; }
    if ((p & 0x3200) == 0 || g_playerEntity.animation_frame_id < 4) {
        if (g_playerEntity.animation_frame_id == 4) { Rebirth_HandShow(1); rbg_effect_zone_step(); }
    } else {
        Rebirth_HandShow(1);
        done |= 1;
    }
    if (done == 1 || rbg_step(0, 0x800) != 0) {
        g_playerEntity.action_behavior = 0x13;
        g_playerEntity.action_state = 0;
        g_playerEntity.unk_8c = 0;
    }
    if ((p & 8) != 0) g_playerEntity.directionAngle += 0x20;
    else if ((p & 0x20) != 0) g_playerEntity.directionAngle -= 0x20;
}

// 0x13 (0x20a8dec): holding the knife ready.
static void rbk_hold(void)
{
    const unsigned short p = Rebirth_PadHeld();
    g_playerEntity.flags &= 0x1f;
    if ((p & 0x1000) != 0) g_playerEntity.flags |= 0x80;
    else if ((p & 0x2000) != 0) g_playerEntity.flags |= 0x20;
    else g_playerEntity.flags |= 0x40;
    g_playerEntity.weaponAimFlags &= 0xfd;
    const int dir = rbg_dir(g_playerEntity.flags);
    // The ready pose sways in two halves: in step 0 the move is stepped
    // twice an update, in step 1 once; each ends when its blend runs out
    // (the DS's own two blocks, in its order - read again 16 Nov against the
    // DS's trace: 8 frames in 4 updates, then 6 in 6).
    if (g_playerEntity.action_state == 0) {
        if (g_playerEntity.unk_8c == 0) {
            g_playerEntity.action_state = 1;
            g_playerEntity.unk_bf = 0;
            g_playerEntity.unk_8c = 7;
            g_playerEntity.move_speed_current = 0;
            Rebirth_Play(0x8025 + dir);
        }
        rbg_step(1, 0x200);
    }
    if (g_playerEntity.unk_8c == 0) {
        g_playerEntity.action_state = 0;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 7;
        g_playerEntity.move_speed_current = 0;
        Rebirth_Play(0x8025 + dir);
    }
    rbg_step(1, 0x200);
    if (g_playerEntity.attackDirection != 0) g_playerEntity.attackDirection--;
    if ((p & 0x200) != 0 && g_playerEntity.attackDirection == 0) {
        g_playerEntity.action_behavior = 0x14;      // A: slash
        g_playerEntity.action_state = 0;
        g_playerEntity.attackDirection = 0;
        return;
    }
    if ((p & 0x80) == 0) { rbk_put_away(); return; }
    if ((Rebirth_PadPressed() & 0x40) != 0 && player_find_aim_target() != 0) {
        g_playerEntity.action_behavior = 0x16;      // R: the next enemy
        g_playerEntity.action_state = 0;
        return;
    }
    if ((p & 0x28) != 0) {
        g_playerEntity.directionAngle += (short)(((p & 8) != 0) ? rbg_turn() : -rbg_turn());
        if (g_playerEntity.move_speed_current == 0 || ++g_playerEntity.move_speed_current > 6) {   // 0x20a8d94
            g_playerEntity.move_speed_current = 1;
            rbg_effect_zone_step();
        }
    } else {
        g_playerEntity.move_speed_current = 0;
    }
}

// The slash's sounds. The DS plays its arms sound 1 at frame 3 (0x20b81b8(1,
// ...) - its sound category 1, SEQ_SE_ARMS), or sound 4 in a room with the
// water flag. Both are the PC's own knife recordings: arms 1 is Knife01 (the
// swish, 0.10 s, the one knife_sounds.py found for arms 34 too) and arms 4 is
// Knife03 (the splash, 1.33 s against its 1.34) - the PC's knife plays those
// two the same way (player_behavior_14_knife_swing). Until 2 Dec 2026 this
// played the PC's weapon sound bank's slot 1: that bank holds the EQUIPPED
// weapon's sounds, and the quick knife is drawn over a gun - every gun's slot
// 1 is empty, so the slash was silent (and with the knife equipped slot 1 is
// Knife02, the stab). They are read by name, once, and kept.
#include "../marni/MarniSound.h"                  // loadSndBankFromWav, pan_set, set_volume, SetSndSlot
static int s_rbkSnd[2];                             // Knife01, Knife03 (0: not tried, -1: not on the disc)
static void rbk_sound(int which)
{
    static const char* const names[2] = { "Knife01", "Knife03" };
    if (s_rbkSnd[which] == 0) {
        char path[64];
        sprintf(path, GAME_DATA_ROOT "sound\\%s.wav", names[which]);
        const int h = loadSndBankFromWav(path);
        s_rbkSnd[which] = (h != 0) ? h : -1;
        if (h != 0) { pan_set(h, 0); set_volume(h, g_SfxVolume); }      // as LoadSoundBank does
    }
    const int h = s_rbkSnd[which];
    if (h <= 0) return;
    Calc3DSndPan((VECTOR*)g_playerEntity.scaMatrixData.localMatrix.t);   // as Play3DSnd places it
    set_volume(h, CalcPanVolume(g_snd_pan_right, g_snd_pan_left));
    SetSndSlot(h, 0);
}

// 0x14 (0x20a8a90): the slash, carried by its own root motion; it hits in
// its frame window (0x212e90c), a level slash again and again unless a big
// enemy is about.
static void rbk_slash(void)
{
    const unsigned char f0 = g_playerEntity.flags;
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.move_speed_current = 1;
        g_playerEntity.attackAnim = (unsigned char)((f0 >> 7) + 6 + ((f0 & 0x20) >> 4));
        Rebirth_Play(0x8021 + rbg_dir(f0));
    }
    // 0x20a8b4c: in a water room (the PC's effect zone, MSF2_EFFECT_ZONE, as
    // its knife tests), the ripple at the hand on the even frames while the
    // hand is more than 1000 above the water (object 0's height) - effect 0x17,
    // the PC knife's own call - and the splash at frame 3; else the swish.
    if ((g_main_state_flags2 & MSF2_EFFECT_ZONE) != 0) {
        if ((g_playerEntity.animation_frame_id & 1) == 0 &&
            1000 < g_playerEntity.scaMatrixData.localMatrix.t[1] - *(int*)((char*)g_omodel_table[0] + 0x38)) {
            g_playerPosScratch.y = *(int*)((char*)g_deadMoveValue + 0x18);
            g_playerPosScratch.z = *(int*)((char*)g_deadMoveValue + 0x1c);
            g_playerPosScratch.pad = *(int*)((char*)g_deadMoveValue + 0x20);
            g_playerPosScratch.x = 0x96;
            Effect_CreateBillboard(0x17, 8, 0, &g_playerEntity.jointsStructs[0xe].world, &g_playerPosScratch, 0);
        }
        if (g_playerEntity.animation_frame_id == 3) rbk_sound(1);
    } else if (g_playerEntity.animation_frame_id == 3) {
        rbk_sound(0);
    }
    g_playerEntity.isBeingAttackedFlag = 0;
    const int k = (g_playerEntity.attackAnim - 6) * 2 + Rebirth_Side() * 6;
    if (k >= 0 && k < 11 &&
        (unsigned char)(g_playerEntity.animation_frame_id - s_rbkWindow[k]) < s_rbkWindow[k + 1] &&
        (g_playerEntity.weaponAimFlags & 2) == 0 && apply_weapon_damage(1) != 0 &&
        (g_playerEntity.attackAnim != 6 || rbk_big_enemy())) {
        g_playerEntity.weaponAimFlags |= 2;
    }
    const int done = Rebirth_StepRoot(0, 0x400, 5);
    rbg_wall();
    if (done != 0) { g_playerEntity.action_behavior = 0x13; g_playerEntity.action_state = 0; }
    if ((Rebirth_PadHeld() & 0x80) == 0 && 20 < g_playerEntity.animation_frame_id) rbk_put_away();
}

// 0x15 (0x20a8978): putting it away - the weapon held back in hand at frame 16.
static void rbk_away(void)
{
    const unsigned short p = Rebirth_PadHeld();
    if ((p & 8) != 0) g_playerEntity.directionAngle += 0x50;
    if ((p & 0x20) != 0) g_playerEntity.directionAngle -= 0x50;
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.move_speed_current = 1;
        g_playerEntity.attackAnim = 5;
        Rebirth_Play(0x803b);
    }
    const int f = g_playerEntity.animation_frame_id;
    if (f >= 16) Rebirth_HandShow(0);
    if (12 <= f && (p & 0x3c) != 0) {
        Rebirth_HandShow(0);
        g_playerEntity.animFrameId = 0;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 0;
        return;
    }
    if (rbg_step(0, 0x400) != 0) {
        Rebirth_HandShow(0);
        g_playerEntity.animFrameId = 0;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 0;
    }
}

// 0x16 (0x20a8894): turning to the enemy R picked.
static void rbk_next_target(void)
{
    if (g_playerEntity.action_state != 0 && (Rebirth_PadPressed() & 0x40) != 0) player_find_aim_target();
    rbg_face_target();
    if ((short)turn_toward_target((VECTOR*)(g_playerEntity.unk_b8 + 0x34), 0x20) == 0) {
        g_playerEntity.action_behavior = 0x13;
        g_playerEntity.action_state = 0;
    } else if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.move_speed_current = 1;
        rbg_effect_zone_step();
    }
    rbg_step(0, 0x400);
}

// animFrameId 4 in Rebirth: the quick knife. False: not Rebirth.
static bool Rebirth_PlayerKnife(void)
{
    if (!Rebirth_PlayerDS()) return false;
    switch (g_playerEntity.action_behavior) {
    case 0x12: rbk_draw(); break;
    case 0x13: rbk_hold(); break;
    case 0x14: rbk_slash(); break;
    case 0x15: rbk_away(); break;
    case 0x16: rbk_next_target(); break;
    default: break;
    }
    return true;
}

// ============================================================================
// Hurt and death (DS 0x20a755c, animationId 2; 0x20a8788, animationId 3):
// the DS's own moves where the PC borrows the enemy's - a hit 0x61 (from
// behind 0x5f), knocked back as the PC is - and its own fall, carried by its
// root motion, with the thud on its frame (0x2121a90). The PC's blood pool
// and death screen follow the fall as before.
// ============================================================================
static void rbh_hit(int move, int sound, short startSpeed, bool plain = false)
{
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.unk_bf = 0;
        g_playerEntity.action_state = 1;
        g_playerEntity.unk_8c = 3;
        g_playerEntity.move_speed_current = (unsigned short)startSpeed;
        Play3DSnd(3, (unsigned char)sound, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t[0]);
        g_playerEntity.attackAnim = plain ? 1 : (unsigned char)(g_playerEntity.isBeingAttackedFlag - 1);   // 0x20a99ac sets 1
        Rebirth_Play(move);
    } else if (g_playerEntity.action_state != 1) {
        return;
    }
    if (Rebirth_Step(0, 0x400) != 0) {
        g_playerEntity.animationId = 1;
        g_playerEntity.animFrameId = 0;
        g_playerEntity.action_behavior = 0;
        g_playerEntity.action_state = 0;
        g_playerEntity.isBeingAttackedFlag = 0;
    }
}

static bool Rebirth_PlayerHurt(void)
{
    if (!Rebirth_PlayerDS()) return false;
    if (g_playerEntity.animFrameId != 0) return true;
    if (g_playerEntity.action_state == 0) {
        if ((g_main_state_flags & MSF_OBJECT_PUSH) != 0 || (g_playerEntity.healthStatusFlags & 0x80) != 0)
            g_message_flags |= 0x40;
        g_playerEntity.healthStatusFlags &= 0x7f;
    }
    switch (g_playerEntity.action_behavior) {
    case 0x64: case 0x65:
        rbh_hit(0x8061, 0, 0, true);
        return true;
    case 0x66: case 0x67: {
        // which way is read before the move's end puts the state back (the DS
        // switch at 0x20a7650 picks the case first, each with its own add-speed):
        // the last update throws the player on, not back
        const bool front = g_playerEntity.action_behavior == 0x66;
        rbh_hit(front ? 0x8061 : 0x805f, 0, 0xfa);
        if (3 < g_playerEntity.animation_frame_id) g_playerEntity.move_speed_current = 0x1e;
        rbg_add_speed(front ? 0x800 : 0);
        return true;
    }
    case 0x68:
        rbh_hit(0x8061, 3, 0);
        return true;
    default:
        return true;
    }
}

static const unsigned short s_rbhFall[4][2] = { {25, 47}, {15, 44}, {25, 23}, {15, 26} };   // 0x2121a90: speed, thud frame

static bool Rebirth_PlayerDeath(void)
{
    if (!Rebirth_PlayerDS() || g_playerEntity.action_state > 1) return false;   // the blood pool on: the PC's
    const int side = Rebirth_Side();
    if (g_playerEntity.action_state == 0) {
        g_playerEntity.action_state = 1;
        g_playerEntity.move_speed_current = s_rbhFall[side][0];
        g_playerEntity.attackDirection = 0xb4;
        g_message_flags &= 0xffbf;
        g_playerEntity.isBeingAttackedFlag = 1;
        g_playerEntity.unk_bf = 0;
        g_playerEntity.unk_8c = 0;
        g_playerEntity.attackAnim = 4;
        Play3DSnd(3, 3, 0, (int)&g_playerEntity.scaMatrixData.localMatrix.t);   // the scream, as the PC's
        Rebirth_Play(0x804d);
        Rebirth_BloodyBody();
    }
    const bool slow = (g_main_state_flags2 & MSF2_EFFECT_ZONE) != 0;
    if (g_playerEntity.animation_frame_id == s_rbhFall[side + (slow ? 2 : 0)][1]) PlayEntitySnd(2);
    if (Rebirth_StepRoot(0, 0x400, 5) != 0) {
        g_playerEntity.isBeingAttackedFlag = 0x80;
        g_playerEntity.action_state = 2;                  // the PC's blood pool from here
    }
    return true;
}
