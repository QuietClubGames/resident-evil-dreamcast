// KnifeFight.h - Deadly Silence's knife-fight logic (KnifeFight.cpp) and the
// Dreamcast routines it runs on (KnifeMode.cpp). Port addition.
#pragma once

#ifdef RE1DC_DIRECT_OPENING_TEST

// ---- KnifeFight.cpp ---------------------------------------------------------
// A fight from its record (the stage's FIGHTn.BIN, kept by the caller) for
// character 0 Chris / 1 Jill; then one call an update.
void KnifeFight_Start(unsigned char* record, int size, int character, bool newRun);
void KnifeFight_Update(void);
int  KnifeFight_End(void);                  // 0 going on, 1 dead, 2 cleared, 4 quit
bool KnifeFight_PlayerSettled(void);
void KnifeFight_Leave(void);

// What the screen shows during a fight (0x2086030).
struct KnifeHud {
    unsigned int frames;                    // the clock, 30 a second
    unsigned int score;
    unsigned int combo, bestCombo;
    float        multiplier;
    int          health, maxHealth;
    int          ended;
};
void KnifeFight_Hud(KnifeHud* h);

// The run's results (0x208ec54) and final score.
struct KnifeResults {
    unsigned int frames, maxCombo, accuracy, damage;
    unsigned int score, timeBonus, comboBonus, accuracyBonus, damageBonus, total;
    int          rank;                      // 0 C, 1 B, 2 A, 3 S
};
void KnifeFight_Results(KnifeResults* r);
int  KnifeFight_RankOf(unsigned int total);     // 0 C, 1 B, 2 A, 3 S

// The knife's trail (0x208fba0 / 0x208f8ec): how many quads, then each one's
// four world corners (12 ints, ring order), colour (0..1) and alpha (0..1),
// false where the DS draws nothing.
int  KnifeFight_TrailQuads(void);
bool KnifeFight_Pause(int* cursor, bool* lit);  // the pause shown: its cursor, the cursor's line lit
int  KnifeFight_Quake(void);                 // the quake's move of the picture, DS pixels, up positive
bool KnifeFight_TrailQuad(int i, int* corners, float* rgb, float* alpha);
// The shadows on the floor (0x20758d4): width and depth factors of 4096, the
// DS's colour (5 bits a channel) and alpha (of 31).
struct KnifeShadow { int x, y, z, width, depth; unsigned short colour; unsigned char alpha; };
int  KnifeFight_Shadows(KnifeShadow* out, int max);
// The 3D effects up (KFX.BIN's numbers, frame, place, angles, scale of 4096,
// alpha of 31, the DS's colour), and the screen's flash (true while one is up).
struct KnifeEffectShown { int fx, frame, x, y, z, pitch, yaw, scale, alpha, hideNode; unsigned short colour; };
int  KnifeFight_Effects(KnifeEffectShown* out, int max);
bool KnifeFight_Flash(float* rgba);
void KnifeFight_EnemiesUpdate(void);                // the enemy list (0x2083cd0)
void KnifeEnemy_SetState(unsigned char* slot, unsigned int state);   // 0x208358c

// The DS's maths: FX_Atan2Idx (0x20fef58) and the integer square root (0x2000072).
unsigned short KnifeMath_Atan2Idx(int y, int x);
unsigned int   KnifeMath_Sqrt(unsigned int v);
int            KnifeMath_Sin(int a);    // 4096 a turn, 4096 = 1
int            KnifeMath_Cos(int a);

// ---- KnifeMode.cpp: a body's model -------------------------------------------
// A body's +0 is its model: a block laid out as the DS model object (+0x10
// the animation state {frame << 12, 0, data with the frame count at +4}),
// drawn with one of the RE1 entities KnifeMode.cpp keeps for each kind.
unsigned char* KnifeModel_New(unsigned char* body, unsigned char kind);
bool KnifeModel_HasRoom(unsigned char kind);        // a copy of that kind is free to draw it
void KnifeModel_Free(unsigned char* body);
void KnifeModel_Load(unsigned char* body, unsigned char dsModel, unsigned char group);   // 0x20a0518
void KnifeModel_SetAnimation(unsigned char* body, int group, int anim);                 // 0x20a04b8
void KnifeModel_SetFrame(unsigned char* body, int frame);                               // 0x2090b7c
int  KnifeModel_Frame(unsigned char* body);                                             // 0x2082348
unsigned int KnifeModel_FrameCount(unsigned char* body);                                // 0x2082360
int  KnifeModel_Advance(unsigned char* body, unsigned int mode, int blendStep, unsigned int flags);  // 0x209109c
unsigned int KnifeModel_NodeCount(unsigned char* body);                                 // 0x2082054
void KnifeModel_NodeWorld(unsigned char* body, unsigned int node, const int* localFx, int* out);  // 0x2091310

// The arm's node 1 turned to the cut (0x208b84c), yaw and pitch.
void KnifeModel_ArmTurn(unsigned char* body, short yaw, short pitch);

// ---- KnifeMode.cpp: the Dreamcast's input and view ---------------------------
// The cut the pad makes (in place of the touch screen's, 0x208ad84): a stick
// flick a cut through the screen's middle that way, A a stab there - into
// the player's +0x2fc..+0x302 with +0x2f8 set for 8 updates.
void KnifeInput_Cut(unsigned char* player);
int  KnifeInput_MashPresses(void);              // 0x208c540's press weights
unsigned int KnifeInput_MenuPresses(void);      // the pause's buttons, the DS's bits
int  KnifeInput_MashSweep(void);                // the stick's move this update
int  KnifeInput_HardwareRandom(void);           // 0x20b9c34
// The ray from the camera through a point of the DS screen (256x192):
// origin x, y, z and a unit direction (0x208af50).
void KnifeView_Ray(int x, int y, float* ray);
// Where that ray crosses the plane at world x (0x207aae0), and a world point's
// DS screen place (0x208b1e8).
void KnifeView_Plane(int x, int y, int planeX, int* out);
void KnifeView_Project(const int* pos, int* x, int* y);

int   KnifePlayer_StabChain(void);                                 // 0x20883a0
void  KnifeEffect_Glass(const int* body, int yaw);                            // the window breaking
void  KnifeEffect_Blood(int row, const int* at);                   // RE1's effect 0
void  KnifeEffect_Critical(void);                                  // 0x2088310

// ---- not ported yet (KnifeFight.cpp keeps them as stubs) -------------------
void  KnifeSound_At(int id, const int* pos);                       // 0x2091bd0
void  KnifeSound_Voice(int n, const int* pos);                    // 0x20abdb4: the player's cry n
void  KnifeFight_SoundIds(unsigned int kinds, unsigned char* used);   // the ids a stage can play, 0x51
void  KnifeSound_Critical(const int* pos);                         // 0x20abd48
void  KnifeSound_Menu(int n);                                      // 0x20906bc..0x2090780
void  KnifeMusic_Hold(bool held);                                  // the pause's fade out and in
void  KnifeSound_Death(int enemy, bool critical);                  // 0x2095798 / 0x2095808
void  KnifeEnemy_Push(unsigned char* slot, int yaw, int distance); // 0x2084a1c (ported)
int   KnifeEnemy_WallAhead(unsigned char* pos, short distance, int* out);   // ITCM 0x1ff9aa4
void  KnifeEnemy_Bite(const int* at, short yaw, unsigned char damage);       // 0x207cc80
void  KnifeHit_Queue(unsigned char* p);                            // 0x208756c (ported)
short KnifePlayer_CriticalDamage(void);                            // 250 x the player's (0x2084184)
void  KnifeScore_Kill(unsigned char* slot);                        // 0x208e158 (ported)
int   KnifeFight_SystemByte(int n);                                // 0x213ad48[n]

#endif
