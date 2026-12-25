// ============================================================================
// KnifeMode.cpp - Master of Knifing, Deadly Silence's first-person knife
// fights, as BATTLE MODE's third mode. Port addition, no original address.
//
// Everything here follows Deadly Silence (USA); the addresses in comments are
// its ARM9 program's, and Research/DS_Master_of_Knife/FINDINGS.md has the
// whole of what it does. The files come off the owner's cartridge with
// "Get Master of Knifing files.bat" into KNIFE/ on the disc:
//
//   STAGEn.TIM   the stage's picture (the DS's 256x192, scaled to 320x240)
//   CUTn.TIM     its sheet of cut-outs (pillars, furniture) and CUTn.MSK,
//                where each goes and how deep it stands
//   FIGHTn.BIN   the stage's fight record: an RE1 RDT (its camera at 0x68)
//                followed by the spawn script
//   KEM*.EMD     the enemies, KARM0/1.EMD the first-person arm and knife,
//                with their knife-fight animations
//
// A fight is played inside an ordinary room (the host room below), whose own
// picture, camera and masks it replaces, as the cave pit's view does
// (PitView.cpp). The enemies and the arm are entities in the room's enemy
// list, loaded by the room's model loop like any enemy (Knife_RoomPlace puts
// them there, Knife_ModelVariant names their files) and then driven from
// here instead of by the RE1 enemies' own code.
//
// First step: the scene - the stage's picture, camera and cut-outs, one
// enemy standing at the first spawn point and the arm - to check the look.
// ============================================================================
#include "../Globals.h"
#include "FileLoader.h"
#include "../system/AssetPath.h"
#include "KnifeFight.h"
#include "TmdRenderer.h"
#include "PrintText.h"
#include "../marni/MarniSound.h"
#include "../marni/MarniSystem.h"
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <cstdio>
#include <cstring>

#ifdef RE1DC_DIRECT_OPENING_TEST

int           g_optBloodGreen = 0;
int           g_knifeMode = 0;          // Master of Knifing is being played
unsigned char g_knifeStage = 0;         // 1..5

// The host room: the mansion's storeroom (stage 1, room 00), the Battle
// Game's rest room - no enemy, no event that starts by itself.
#define KNIFE_HOST_STAGE 0
#define KNIFE_HOST_ROOM  0x08

static void knife_load_fx(void);
void Knife_MenuState(void);
extern void characterSelectionScreen(void);
static int s_runDied = 0;

// ---- models -----------------------------------------------------------------
// The knife-fight kinds (Deadly Silence's kind table 0x211f2ac): the RE1
// enemy each is, and its file. Kinds 0, 5, 6, 7 are zombies.
enum { KNIFE_KINDS = 8, KNIFE_ARM = 8, KNIFE_CREATURE = 0xf, KNIFE_MODELS = 11, KNIFE_CREATURE_MODEL = 10 };
static const char* const s_knifeFile[KNIFE_MODELS] = {
    "kem0000.emd",      // 0 zombie
    "kem0600.emd",      // 1 Hunter
    "kem0200.emd",      // 2 dog
    "kem0500.emd",      // 3 crow
    "kem0d00.emd",      // 4 Yawn
    "kem0100.emd",      // 5 naked zombie
    "kem1600.emd",      // 6 Forest
    "kem1100.emd",      // 7 green-coat zombie
    "karm0.emd",        // 8 the men's arm
    "karm1.emd",        // 9 the women's arm
    "kem0a00.emd",      // 10 the creatures in Yawn's room
};
static const unsigned char s_knifeKindId[KNIFE_KINDS] = { 0x00, 0x06, 0x02, 0x05, 0x0D, 0x00, 0x00, 0x00 };
#define KNIFE_ARM_ID 0x14               // an id no enemy code drives here (the lab's arm's)
#define KNIFE_VARIANT 8                 // EnemyVariant_Request: 8 + the model's number

// ---- the stage ----------------------------------------------------------------
#define KNIFE_BG_SLOT  8                // display_image's slot, as the rooms'
#define KNIFE_CUT_SLOT 224              // the cut-out sheet (clear of the slides' 240..)
struct KnifeCut { short x, y, w, h, u, v, uw, vh; unsigned short depth; };
static KnifeCut      s_cuts[16];
static int           s_cutCount = 0;
static int           s_cutLoaded = 0;
alignas(4) static unsigned char s_fight[4096];     // the stage's fight record
static int           s_camera[8];       // from, to, 0, 0 (MatrixToCamera)
static int           s_fov = 230;

// ---- the entities --------------------------------------------------------------
struct KnifeSlot {
    Entity*       e;                    // its entity in g_EnemiesList
    unsigned char kind;                 // knife kind, KNIFE_ARM for the arm
    unsigned char live;                 // shown and driven
    unsigned char* body;                // the fight's body it draws (KnifeFight.cpp)
    unsigned char model;                // its file (s_knifeFile)
};

// A body's model (its +0): laid out as the DS model object where the fight
// reads it - +0x10 the animation state {frame << 12, 0, data}, the data's +4
// the frame count - with the Dreamcast's side after.
struct KnifeModelObject {
    unsigned char  pad0[0x10];
    int*           animState;           // +0x10
    unsigned char* info;                // +0x14
    unsigned char  pad18[0x0c];
    int            state[3];            // frame << 12, 0, &data
    unsigned char  data[8];             // +4 the frame count
    KnifeSlot*     slot;                // the entity it is drawn with
    int            blendStep;           // the last advance's
    short          turnYaw, turnPitch;  // the arm's turn to the cut (KnifeModel_ArmTurn)
    int            turned;
};
static KnifeModelObject s_models[16];
static unsigned char s_nodeMap[KNIFE_MODELS][32];   // DS node -> part, each model's .NOD
static KnifeSlot s_slots[30];
static int       s_slotCount = 0;
static unsigned char s_loadModel[30];  // for the room's model loop: each slot's model
static int       s_started = 0;
static int       s_viewShown = 0;       // the stage's picture and camera are up

// The run (knife_run_update below).
enum { KNIFE_START, KNIFE_FIGHT, KNIFE_CLEAR, KNIFE_DEAD, KNIFE_LEAVING };
static int s_phase = KNIFE_START;
static int s_phaseTimer = 0;
static int s_newRun = 1;                        // the next stage starts a run
alignas(4) static unsigned char s_doorRecord[0x18];

static unsigned short rd16(const unsigned char* p) { return (unsigned short)(p[0] | (p[1] << 8)); }
static int rd32(const unsigned char* p) { return (int)(p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned int)p[3] << 24)); }

// A new Master of Knifing run: its first stage, played in the host room.
void Knife_NewGame(void)
{
    g_arrangeMode = 0;
    g_knifeStage = 1;
    s_started = 0;
    s_newRun = 1;
    s_runDied = 0;
    g_stageId = KNIFE_HOST_STAGE;
    g_roomId = KNIFE_HOST_ROOM;
    g_playerEntity.position.x = 3800;
    g_playerEntity.position.z = 7400;
    g_playerEntity.directionAngle = 992;
}

// The kinds the stage's fight record spawns (its 0x57 0x81 entries).
static unsigned int knife_kinds_used(void)
{
    unsigned int mask = 0;
    for (int at = 0; at + 16 <= (int)sizeof(s_fight); at++) {
        if (s_fight[at] == 0x57 && s_fight[at + 1] == 0x81 && s_fight[at + 2] < KNIFE_KINDS)
            mask |= 1u << s_fight[at + 2];
    }
    return mask;
}

// A file of the fight: Master of Knifing's stage's, or REBIRTH MODE's door
// fight's (knifing.py: RFffv.BIN, RMffv.MSK, RCff.TIM, RBff.TIM).
static void knife_path(char* path, char kind)
{
    if (g_knifeMode == 2) {
        const int f = Rebirth_Fight(), v = Rebirth_FightVariant();
        switch (kind) {
        case 'f': sprintf(path, GAME_DATA_ROOT "knife\\rf%02d%d.bin", f, v); break;
        case 'm': sprintf(path, GAME_DATA_ROOT "knife\\rm%02d%d.msk", f, v); break;
        case 'c': sprintf(path, GAME_DATA_ROOT "knife\\rc%02d.tim", f); break;
        default:  sprintf(path, GAME_DATA_ROOT "knife\\rb%02d.tim", f); break;
        }
        return;
    }
    switch (kind) {
    case 'f': sprintf(path, GAME_DATA_ROOT "knife\\fight%d.bin", g_knifeStage); break;
    case 'm': sprintf(path, GAME_DATA_ROOT "knife\\cut%d.msk", g_knifeStage); break;
    case 'c': sprintf(path, GAME_DATA_ROOT "knife\\cut%d.tim", g_knifeStage); break;
    default:  sprintf(path, GAME_DATA_ROOT "knife\\stage%d.tim", g_knifeStage); break;
    }
}

static bool knife_load_fight(void)
{
    char path[64];
    knife_path(path, 'f');
    memset(s_fight, 0, sizeof(s_fight));
    if (LoadFile(path, s_fight, 0x20) == 0xFFFFFFFFu) return false;
    // the camera: RDT_Camera at 0x68 - from at +8, to at +0x14, fov at +0x28
    for (int k = 0; k < 3; k++) {
        s_camera[k] = rd32(s_fight + 0x68 + 8 + k * 4);
        s_camera[3 + k] = rd32(s_fight + 0x68 + 0x14 + k * 4);
    }
    s_camera[6] = s_camera[7] = 0;
    s_fov = rd32(s_fight + 0x68 + 0x28);
    if (s_fov <= 0) s_fov = 230;
    return true;
}

// ---- the sounds (0x2091bd0 / 0x20abdb4, played by 0x20b8210) -------------------
// A sound id names a sequence of Deadly Silence's sound archive (0x21200b8:
// 0x8000 marks SEQ_SE_ARMS, the rest are SEQ_SE_ENEMY; a pair's second is
// Rebirth's alone). Each is a sample written out by knife_sounds.py as
// KNIFE\SAnnn.WAV / SEnnn.WAV - or, where it is one, the PC game's own file,
// played at the DS's volume for it. The player's cries (0x20abdb4: SEQ_SE_CORE
// 24-27 Chris, 34-37 Jill, 0x2121d78) are the PC's chrisNN / jillNN.
static const unsigned short s_soundNumber[0x51] = {
    0x8000 | 34, 0x8000 | 35, 0x8000 | 36, 0x8000 | 37, 1, 2, 3, 4, 10, 11, 2, 29, 30, 31, 12, 19,
    14, 15, 21, 22, 13, 96, 97, 98, 100, 99, 101, 102, 103, 104, 105, 106,
    108, 107, 109, 110, 111, 68, 69, 70, 71, 72, 73, 74, 76, 77, 78, 88,
    90, 89, 94, 95, 91, 93, 92, 148, 149, 150, 151, 152, 153, 154, 155, 156,
    157, 158, 199, 200, 192, 189, 197, 193, 194, 195, 196, 188, 191, 190, 201, 205, 206,
};
struct KnifePcSound { unsigned short number; const char* name; unsigned char volume; };
static const KnifePcSound s_soundPc[] = {
    { 0x8000 | 34, "knife01", 80 },
    { 13, "zep_ftl", 78 }, { 15, "ze_kamu", 85 }, { 19, "ze_ftl", 78 },
    { 73, "cer_taob", 78 }, { 77, "cer_runmx", 49 }, { 88, "rvcar1", 70 },
    { 89, "rvpat", 85 }, { 90, "rvcar2", 78 }, { 93, "rvfryed", 78 },
    { 96, "hu_walka", 108 }, { 97, "hu_walkb", 78 }, { 100, "hu_land", 88 },
    { 104, "he_walka", 108 }, { 108, "he_land", 88 },
};
static const KnifePcSound s_voicePc[2][4] = {
    { { 24, "chris01", 113 }, { 25, "chris02", 110 }, { 26, "chris03", 125 }, { 27, "chris04", 98 } },
    { { 34, "jill01", 113 }, { 35, "jill02", 110 }, { 36, "jill03", 125 }, { 37, "jill04", 98 } },
};
static int s_soundBank[0x51];
static int s_soundOffset[0x51];             // hundredths of a decibel
static int s_voiceBank[4];
static int s_voiceOffset[4];
static int s_soundHandles[0x51 + 4];        // each handle once, to free
static int s_soundHandleCount = 0;
static int s_menuBank[6];                   // SC001..SC005.WAV
static int s_criticalBank = 0;              // SC069 / SC071.WAV
static int s_musicStep = 0, s_musicTarget = 0;   // the pause's fade, of 8

// A sequence volume of 127 as the DS hears it: squared, in hundredths of a dB.
static int knife_volume_db(int v)
{
    if (v <= 0) return -9999;
    return (int)(4000.0f * log10f((float)v / 127.0f));
}

static int knife_load_wav(const char* path)
{
    const int bank = loadSndBankFromWav(path);
    if (bank != 0 && s_soundHandleCount < (int)(sizeof(s_soundHandles) / sizeof(s_soundHandles[0])))
        s_soundHandles[s_soundHandleCount++] = bank;
    return bank;
}

static void knife_free_sounds(void)
{
    for (int i = 0; i < s_soundHandleCount; i++) destroySndBank(s_soundHandles[i]);
    s_soundHandleCount = 0;
    memset(s_soundBank, 0, sizeof(s_soundBank));
    memset(s_voiceBank, 0, sizeof(s_voiceBank));
    memset(s_menuBank, 0, sizeof(s_menuBank));
}

// The stage's sounds: those of its kinds, the knife's and the blows', and
// the player's cries.
static void knife_load_sounds(void)
{
    knife_free_sounds();
    unsigned char used[0x51];
    KnifeFight_SoundIds(knife_kinds_used(), used);
    char path[64];
    for (int id = 0; id < 0x51; id++) {
        if (!used[id]) continue;
        const unsigned short number = s_soundNumber[id];
        for (int k = 0; k < id; k++) {
            if (s_soundBank[k] != 0 && s_soundNumber[k] == number) {
                s_soundBank[id] = s_soundBank[k];
                s_soundOffset[id] = s_soundOffset[k];
                break;
            }
        }
        if (s_soundBank[id] != 0) continue;
        const KnifePcSound* pc = NULL;
        for (unsigned int k = 0; k < sizeof(s_soundPc) / sizeof(s_soundPc[0]); k++) {
            if (s_soundPc[k].number == number) pc = &s_soundPc[k];
        }
        if (pc != NULL) sprintf(path, GAME_DATA_ROOT "sound\\%s.wav", pc->name);
        else sprintf(path, GAME_DATA_ROOT "knife\\S%c%03u.wav", (number & 0x8000) ? 'A' : 'E', number & 0x7fff);
        s_soundBank[id] = knife_load_wav(path);
        s_soundOffset[id] = (pc != NULL) ? knife_volume_db(pc->volume) : 0;
    }
    for (int n = 1; n <= 5; n++) {
        sprintf(path, GAME_DATA_ROOT "knife\\sc%03d.wav", n);
        s_menuBank[n] = knife_load_wav(path);
    }
    s_musicStep = s_musicTarget = 0;
    sprintf(path, GAME_DATA_ROOT "knife\\sc%03d.wav", (g_playerEntity.id & 1) ? 0x47 : 0x45);
    s_criticalBank = knife_load_wav(path);
    const int who = (g_playerEntity.id & 1) ? 1 : 0;
    for (int n = 0; n < 4; n++) {
        sprintf(path, GAME_DATA_ROOT "sound\\%s.wav", s_voicePc[who][n].name);
        s_voiceBank[n] = knife_load_wav(path);
        s_voiceOffset[n] = knife_volume_db(s_voicePc[who][n].volume);
    }
}

// Where a sound is heard from (0x1ffc2b4): RE1's left and right levels by
// the stage camera's bearing and the distance, taken 80% of the way in a
// knife fight (0x50 of 100), as a volume and a pan of 127.
static short knife_bearing(int x1, int z1, int x2, int z2)
{
    return (short)((((int)KnifeMath_Atan2Idx(x2 - x1, z2 - z1) >> 4) - 0x400) & 0xfff);
}

static void knife_sound_levels(const int* pos, int* volume, int* pan)
{
    const int dx = (short)((short)s_camera[0] - (short)pos[0]);
    const int dy = (short)((short)s_camera[1] - (short)pos[1]);
    const int dz = (short)((short)s_camera[2] - (short)pos[2]);
    const int h = (int)KnifeMath_Sqrt((unsigned int)(dx * dx + dz * dz));
    const unsigned int dist = KnifeMath_Sqrt((unsigned int)(dy * dy + h * h));
    const unsigned short toSound = (unsigned short)knife_bearing(s_camera[0], s_camera[2], pos[0], pos[2]);
    const unsigned short ahead = (unsigned short)knife_bearing(s_camera[0], s_camera[2], s_camera[3], s_camera[5]);
    unsigned int u = (unsigned int)(toSound - ahead) & 0xfff;
    int a = 0x7f, b = 0x7f;
    if (u != 0 && u != 0x800) {
        const bool right = u < 0x801;
        if (!right) u = ~u & 0x7ff;
        if (u > 0x400) u = ~u;
        u &= 0x7ff;
        if (u >= 0x41) {
            const unsigned int off = u / (dist / 2000 + 0x18);
            int hi = (int)off + 0x7f;
            if (hi > 0x7f) hi = 0x7f;
            int lo = 0x7f - (int)off;
            if (lo < 5) lo = 5;
            a = right ? hi : lo;
            b = right ? lo : hi;
        }
    }
    const int side = (a - b) / 2;
    const int fall = (int)(dist / 500);
    b -= fall;
    if (b < 5) b = 5;
    a -= fall;
    if (a < 5) a = 5;
    const int mean = (b + a) / 2;
    int v = 0x7f - (0x7f - mean) * 0x50 / 100;
    int p = side * 0x50 / 100 + 0x40;
    *volume = v < 0 ? 0 : (v > 0x7f ? 0x7f : v);
    *pan = p < 0 ? 0 : (p > 0x7f ? 0x7f : p);
}

// The DS's pan (0 left, 64 middle, 127 right, its channels shared out in
// straight proportion) as the one side's cut, in hundredths of a dB.
static int knife_pan(int pan)
{
    const int left = 127 - pan, right = pan;
    if (left == right) return 0;
    if (left == 0) return 10000;
    if (right == 0) return -10000;
    int p = (int)(2000.0f * log10f((float)right / (float)left));
    return p > 10000 ? 10000 : (p < -10000 ? -10000 : p);
}

static void knife_sound_play(int bank, int offset, const int* pos)
{
    if (bank == 0 || pos == NULL) return;
    int volume, pan;
    knife_sound_levels(pos, &volume, &pan);
    set_volume(bank, g_charSfxVolume + offset + knife_volume_db(volume));
    pan_set(bank, knife_pan(pan));
    SetSndSlot(bank, 0);
}

void KnifeSound_At(int id, const int* pos)                              // 0x2091bd0
{
    if (id < 0 || id > 0x50) return;
    knife_sound_play(s_soundBank[id], s_soundOffset[id], pos);
}

// The menus' sounds (0x20b8324 on SEQ_SE_CORE): 1 cursor, 2 cancel, 3 choose,
// 4 pause, 5 resume, straight to both ears.
void KnifeSound_Menu(int n)
{
    if (n < 1 || n > 5 || s_menuBank[n] == 0) return;
    pan_set(s_menuBank[n], 0);
    set_volume(s_menuBank[n], 0);
    SetSndSlot(s_menuBank[n], 0);
}

// The pause takes the music down in 8 updates and stops it; going back
// starts it and brings it up in 8 (0x20b766c / 0x20b7604).
void KnifeMusic_Hold(bool held)
{
    s_musicTarget = held ? 8 : 0;
    if (!held && s_musicStep >= 8) ResumePausedSounds();
}

static void knife_music_step(void)
{
    if (s_musicStep == s_musicTarget || g_SndBank[0].handle == 0) return;
    s_musicStep += (s_musicStep < s_musicTarget) ? 1 : -1;
    set_volume(g_SndBank[0].handle, s_musicStep * -300);
    if (s_musicStep >= 8) PauseSounds();
}

// A critical blow's cry (0x2121cf0: SEQ_SE_CORE 0x45 Chris, 0x47 Jill).
void KnifeSound_Critical(const int* pos)
{
    knife_sound_play(s_criticalBank, 0, pos);
}

void KnifeSound_Voice(int n, const int* pos)                            // 0x20abdb4
{
    if (n < 0 || n > 3) return;
    knife_sound_play(s_voiceBank[n], s_voiceOffset[n], pos);
}

// After the room's start-up script: the stage's enemies and the arm, as
// entities the room's model loop loads (one model a kind, shared).
void Knife_RoomPlace(void)
{
    if (!g_knifeMode) return;
    s_slotCount = 0;
    if (!knife_load_fight()) return;
    // The stage's lights, the record's own (its RDT header: the ambient
    // colour at 6, the three lights at 0xC), over the host room's.
    g_RdtPointer->ambient_light_r = (short)rd16(s_fight + 6);
    g_RdtPointer->ambient_light_g = (short)rd16(s_fight + 8);
    g_RdtPointer->ambient_light_b = (short)rd16(s_fight + 10);
    memcpy(g_RdtPointer->lights, s_fight + 0x0C, sizeof(g_RdtPointer->lights));
    // each model's node map (DS node -> part), 0xff where none
    memset(s_nodeMap, 0xff, sizeof(s_nodeMap));
    for (int i = 0; i < KNIFE_MODELS; i++) {
        char path[64], name[16];
        strcpy(name, s_knifeFile[i]);
        strcpy(strrchr(name, '.'), ".nod");
        sprintf(path, GAME_DATA_ROOT "knife\\%s", name);
        static unsigned char nod[32];
        memset(nod, 0xff, sizeof(nod));
        if (LoadFile(path, nod, 0x20) != 0xFFFFFFFFu) memcpy(s_nodeMap[i], nod, sizeof(nod));
    }
    const unsigned int kinds = knife_kinds_used();
    // The arm first: the model loop gives each new model the next texture
    // banks (TmdProcessingCallback), and the arm is in every stage.
    int slot = 0;
    {
        Entity* e = &g_EnemiesList[slot];
        memset(e, 0, sizeof(Entity));
        e->status_flags = 1;
        e->id = KNIFE_ARM_ID;
        e->timing_control = 1;
        e->Sca_info = g_scaDataTable[0];
        e->pSca_hit_data = g_scaPoolPtr;
        s_slots[s_slotCount].e = e;
        s_slots[s_slotCount].kind = KNIFE_ARM;
        s_slots[s_slotCount].live = 1;
        s_slots[s_slotCount].body = NULL;
        s_loadModel[slot] = (unsigned char)(KNIFE_ARM + ((g_playerEntity.id & 1) ? 1 : 0));
        s_slots[s_slotCount].model = s_loadModel[slot];
        s_slotCount++;
        slot++;
    }
    // The engine holds 250 model parts, 340 here with the extra slots
    // (TmdRenderer.h), and every entity takes its own whatever its model
    // shares; past that a part simply
    // is not drawn, though its enemy still fights. So each kind gets the
    // copies its stage can call for, the largest cut down until they fit
    // (a spawn waits for a free one, kf_spawn).
    static const unsigned char parts[KNIFE_KINDS] = { 15, 16, 15, 13, 15, 15, 15, 15 };
    int copies[KNIFE_KINDS];
    TmdExtraSlots_Ensure();                     // the room for all of them, when there is the memory
    int room = TmdSlotLimit() - 7 - (((kinds >> 4) & 1) != 0 ? 6 * 11 : 0);   // the arm, Yawn's room's creatures
    for (int kind = 0; kind < KNIFE_KINDS; kind++) {
        int wanted = 0;
        for (int at = 0; at + 16 <= (int)sizeof(s_fight); at++) {
            if (s_fight[at] == 0x57 && s_fight[at + 1] == 0x81 && s_fight[at + 2] == kind) wanted++;
        }
        if (kind == 3 && wanted != 0) wanted = 5;       // crows also come unlisted
        if (kind == 4 && wanted > 1) wanted = 1;        // Chris's or Jill's Yawn
        copies[kind] = wanted > 5 ? 5 : wanted;
        room -= copies[kind] * parts[kind];
    }
    while (room < 0) {
        int most = 0;
        for (int kind = 1; kind < KNIFE_KINDS; kind++) if (copies[kind] > copies[most]) most = kind;
        copies[most]--;
        room += parts[most];
    }
    for (int kind = 0; kind < KNIFE_KINDS; kind++) {
        if ((kinds & (1u << kind)) == 0) continue;
        for (int n = 0; n < copies[kind] && slot < 30; n++, slot++) {
            Entity* e = &g_EnemiesList[slot];
            memset(e, 0, sizeof(Entity));
            e->status_flags = 1;
            e->id = s_knifeKindId[kind];
            e->behavior_flags = 0;
            e->timing_control = 1;
            e->Sca_info = g_scaDataTable[0];
            e->pSca_hit_data = g_scaPoolPtr;
            s_slots[s_slotCount].e = e;
            s_slots[s_slotCount].kind = (unsigned char)kind;
            s_slots[s_slotCount].live = 0;
            s_slots[s_slotCount].body = NULL;
            s_loadModel[slot] = (unsigned char)kind;
            s_slots[s_slotCount].model = (unsigned char)kind;
            s_slotCount++;
        }
    }
    // Yawn's room's six creatures (0x2080918): driven by the fight, as the arm is
    if ((kinds & (1u << 4)) != 0) {
        for (int n = 0; n < 6 && slot < 30; n++, slot++) {
            Entity* e = &g_EnemiesList[slot];
            memset(e, 0, sizeof(Entity));
            e->status_flags = 1;
            e->id = KNIFE_ARM_ID;
            e->timing_control = 1;
            e->Sca_info = g_scaDataTable[0];
            e->pSca_hit_data = g_scaPoolPtr;
            s_slots[s_slotCount].e = e;
            s_slots[s_slotCount].kind = KNIFE_CREATURE;
            s_slots[s_slotCount].live = 0;
            s_slots[s_slotCount].body = NULL;
            s_loadModel[slot] = KNIFE_CREATURE_MODEL;
            s_slots[s_slotCount].model = KNIFE_CREATURE_MODEL;
            s_slotCount++;
        }
    }
    g_enemy_count = (unsigned char)slot;
}

// The stage's models, apart from the room's data buffer: the Deadly Silence
// models are bigger than RE1's, and stage 3's six (626 KB kept, a 66 KB
// texture each loaded through it) do not fit beside the room. Taken from the
// heap while knife fights run (RoomInit.cpp loads the enemies here), given
// back at the next room that is not one.
#define KNIFE_MODEL_BYTES (800 * 1024)
static unsigned char* s_modelBuffer = NULL;

void* Knife_ModelBuffer(void)
{
    if (!g_knifeMode) {
        free(s_modelBuffer);
        s_modelBuffer = NULL;
        return NULL;
    }
    if (s_modelBuffer == NULL) s_modelBuffer = (unsigned char*)malloc(KNIFE_MODEL_BYTES);
    return s_modelBuffer;
}

size_t Knife_ModelBufferRoom(const void* at)
{
    const unsigned char* p = (const unsigned char*)at;
    if (s_modelBuffer == NULL || p < s_modelBuffer || p >= s_modelBuffer + KNIFE_MODEL_BYTES) return 0;
    return (size_t)(s_modelBuffer + KNIFE_MODEL_BYTES - p);
}

// The room's model loop asks which model an entity takes: the variant that
// names a knife file (LoadEntityEMD reads it through Knife_ModelFile).
int Knife_ModelVariant(Entity* e)
{
    if (!g_knifeMode) return 0;
    const int slot = (int)(e - g_EnemiesList);
    if (slot < 0 || slot >= 30) return 0;
    return KNIFE_VARIANT + s_loadModel[slot];
}

const char* Knife_ModelFile(int variant)
{
    const int m = variant - KNIFE_VARIANT;
    return (m >= 0 && m < KNIFE_MODELS) ? s_knifeFile[m] : NULL;
}

static void knife_load_cuts(void)
{
    char path[64];
    s_cutCount = 0;
    s_cutLoaded = 0;
    knife_path(path, 'm');
    static unsigned char msk[2 + 16 * 18];
    if (LoadFile(path, msk, 0x20) == 0xFFFFFFFFu) return;
    int n = rd16(msk);
    if (n > 16) n = 16;
    for (int i = 0; i < n; i++) {
        const unsigned char* p = msk + 2 + i * 18;
        KnifeCut& c = s_cuts[i];
        c.x = (short)rd16(p);      c.y = (short)rd16(p + 2);
        c.w = (short)rd16(p + 4);  c.h = (short)rd16(p + 6);
        c.u = (short)rd16(p + 8);  c.v = (short)rd16(p + 10);
        c.uw = (short)rd16(p + 12); c.vh = (short)rd16(p + 14);
        c.depth = rd16(p + 16);
    }
    s_cutCount = n;
    if (n == 0) return;
    knife_path(path, 'c');
    const unsigned char bank = g_TextureBankID;
    const unsigned char page = g_TextureCurrentPage;
    if (LoadFile(path, g_TimImageBuffer__bitmap, 0x20) != 0xFFFFFFFFu) {
        LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, KNIFE_CUT_SLOT, 4, 0, 0, 0);
        s_cutLoaded = 1;
    }
    g_TextureBankID = bank;
    g_TextureCurrentPage = page;
}

// The stage's picture and camera, over the host room's.
static void knife_show_stage(void)
{
    char path[64];
    knife_path(path, 's');
    if (LoadFile(path, g_TimImageBuffer, 0x20) != 0xFFFFFFFFu)
        display_image(KNIFE_BG_SLOT, g_TimImageBuffer__bitmap, 320, 240);
    set_scene_render_param(s_fov);
    MatrixToCamera((MATRIX*)s_camera);
    setBackColor((unsigned short)g_RdtPointer->ambient_light_r,
                 (unsigned short)g_RdtPointer->ambient_light_g,
                 (unsigned short)g_RdtPointer->ambient_light_b);
    g_RdtPointer->sprites_count = 0;            // the host room's masks are not the stage's
    g_main_state_flags |= MSF_CAMERA_LOCK;
}

static void knife_place(Entity* e, int x, int y, int z, short yaw)
{
    e->scaMatrixData.localMatrix.t[0] = x;
    e->scaMatrixData.localMatrix.t[1] = y;
    e->scaMatrixData.localMatrix.t[2] = z;
    e->position.x = (short)x;
    e->position.y = (short)y;
    e->position.z = (short)z;
    e->angle = yaw;
}

extern void ResetJointTransforms(void);                 // EntityModelLoader.cpp, 0x0048bad0

static void knife_play(Entity* e, unsigned char anim)
{
    // the joints at the skeleton's offsets, as each RE1 enemy's start does
    Entity* const saved = ENTITY;
    ENTITY = e;
    ResetJointTransforms();
    ENTITY = saved;
    e->animationId = anim;
    e->animation_frame_id = 0;
    e->timing_control = 0;
    e->blend_counter = 0;
}

// ---- the fight's bodies on RE1 entities ----------------------------------------
static KnifeModelObject* knife_model(unsigned char* body) { return *(KnifeModelObject**)body; }

// An animation's frame count, from the EMD's animation table.
static unsigned int knife_anim_frames(Entity* e, int anim)
{
    return *(unsigned short*)(e->animBase + (unsigned int)anim * 4);
}

// The root motion into one frame of an animation: the frame's "speed", the
// DS root node's move in model units (20.12); frame 0 holds where it starts.
static void knife_frame_speed(Entity* e, int anim, int frame, int* out)
{
    const unsigned short* slot = (const unsigned short*)(e->animBase + (unsigned int)anim * 4);
    const unsigned int count = slot[0];
    if (count == 0) { out[0] = out[1] = out[2] = 0; return; }
    if ((unsigned int)frame >= count) frame = (int)count - 1;
    const unsigned short* entry = (const unsigned short*)((slot[1] & 0xFFFC) + (unsigned int)frame * 4 + e->animBase);
    const unsigned short fo = *(unsigned short*)(e->animHeader + 2);
    const unsigned short size = *(unsigned short*)(e->animHeader + 6);
    const short* data = (const short*)(e->animHeader + ((fo + 3) & ~3u) + (unsigned int)entry[0] * size);
    out[0] = data[3];
    out[1] = data[4];
    out[2] = data[5];
}

bool KnifeModel_HasRoom(unsigned char kind)
{
    for (int i = 0; i < s_slotCount; i++) {
        if (s_slots[i].kind == kind && s_slots[i].body == NULL) return true;
    }
    return false;
}

unsigned char* KnifeModel_New(unsigned char* body, unsigned char kind)
{
    KnifeModelObject* m = NULL;
    for (int i = 0; i < 16; i++) {
        if (s_models[i].slot == NULL) { m = &s_models[i]; break; }
    }
    if (m == NULL) return NULL;
    for (int i = 0; i < s_slotCount; i++) {
        KnifeSlot& s = s_slots[i];
        if (s.kind != kind || s.body != NULL) continue;
        memset(m, 0, sizeof(*m));
        m->slot = &s;
        m->animState = m->state;
        m->state[2] = (int)(uintptr_t)m->data;
        s.body = body;
        s.live = 1;
        knife_play(s.e, 0);
        return (unsigned char*)m;
    }
    return NULL;
}

void KnifeModel_Free(unsigned char* body)
{
    KnifeModelObject* m = knife_model(body);
    if (m == NULL) return;
    m->slot->body = NULL;
    m->slot->live = 0;
    m->slot = NULL;
}

void KnifeModel_Load(unsigned char*, unsigned char, unsigned char) {}

void KnifeModel_SetAnimation(unsigned char* body, int, int anim)
{
    KnifeModelObject* m = knife_model(body);
    if (m == NULL) return;
    Entity* e = m->slot->e;
    e->animationId = (unsigned char)anim;
    *(unsigned short*)(m->data + 4) = (unsigned short)knife_anim_frames(e, anim);
    m->state[0] = 0;
}

// 0x2090b7c: frame 0 from the start; another frame as one step from the
// frame before, unblended.
void KnifeModel_SetFrame(unsigned char* body, int frame)
{
    KnifeModelObject* m = knife_model(body);
    if (m == NULL) return;
    body[0xa2] = (unsigned char)((frame == 0) ? 0 : frame);
    m->state[0] = frame << 12;
}

int KnifeModel_Frame(unsigned char* body)
{
    KnifeModelObject* m = knife_model(body);
    return (m == NULL) ? 0 : m->state[0] >> 12;
}

unsigned int KnifeModel_FrameCount(unsigned char* body)
{
    KnifeModelObject* m = knife_model(body);
    return (m == NULL) ? 0 : *(unsigned short*)(m->data + 4);
}

// One step of the frame counter (0x2075330): mode 1 loops, 2 runs back to
// the start, 3 loops backwards, 0 stops at the end; 0x80 restarts at frame 1.
static int knife_step_frame(unsigned char* body, KnifeModelObject* m, unsigned int mode)
{
    const int start = ((mode & 0x80) != 0) ? 0x1000 : 0;
    mode &= 0x7f;
    const int end = (int)*(unsigned short*)(m->data + 4) * 0x1000;
    int& f = m->state[0];
    if (mode == 1) {
        if (end <= f) { f = start; body[0xa2] = 0; return 1; }
        f += 0x1000;
    } else if (mode == 2) {
        if (f <= start) { f = start; return 1; }
        f -= 0x1000;
    } else if (mode == 3) {
        if (f <= start) { f = end; body[0xa2] = 0; return 1; }
        f -= 0x1000;
    } else {
        if (end <= f) { f = end; return 1; }
        f += 0x1000;
    }
    body[0xa2] = (unsigned char)(body[0xa2] + 1);
    return 0;
}

// The DS's sine and cosine, 4096 = 1.
static int knife_sin(int a) { return (int)lrintf(sinf((float)(a & 0xfff) * (6.2831853f / 4096.0f)) * 4096.0f); }
static int knife_cos(int a) { return knife_sin(a + 0x400); }

// 0x209109c with 0x2075738 and 0x2090c30: the next frame, held by +0xa3,
// blending from the last pose while +0x98 counts down; root motion on the
// axes `flags` names (1 x, 2 y, 4 z, 8 the other way, 0x10 backwards),
// scaled by the body's +0xae and turned by its yaw, onto its position.
int KnifeModel_Advance(unsigned char* body, unsigned int mode, int blendStep, unsigned int flags)
{
    KnifeModelObject* m = knife_model(body);
    if (m == NULL) return 0;
    Entity* e = m->slot->e;
    if (body[0xa3] != 0 && 0x1000 / blendStep - 1 != body[0x98]) {
        body[0xa3] = (unsigned char)(body[0xa3] - 1);
        return 0;
    }
    m->blendStep = blendStep;
    e->blend_counter = body[0x98];
    if (body[0x98] != 0) body[0x98] = (unsigned char)(body[0x98] - 1);
    const int before = m->state[0] >> 12;
    int done;
    bool wrapped = false;
    if ((flags & 0x10) == 0) {
        done = knife_step_frame(body, m, mode);
        if ((flags & 7) != 0 && done != 0 && (mode & 1) != 0) {
            wrapped = true;
            knife_step_frame(body, m, mode);
        }
    } else {
        done = knife_step_frame(body, m, (mode & 1) ? 3 : 2);
    }
    if ((flags & 7) == 0) return done;
    const int now = m->state[0] >> 12;
    int v[3] = { 0, 0, 0 };
    if ((flags & 0x10) == 0) {
        int sp[3];
        if (wrapped) {
            for (int f = 0; f <= now; f++) {
                knife_frame_speed(e, e->animationId, f, sp);
                v[0] += sp[0]; v[1] += sp[1]; v[2] += sp[2];
            }
        } else if (now != before) {
            knife_frame_speed(e, e->animationId, now, sp);
            v[0] = sp[0]; v[1] = sp[1]; v[2] = sp[2];
        }
    } else if (now != before) {
        int sp[3];
        knife_frame_speed(e, e->animationId, before, sp);
        v[0] = -sp[0]; v[1] = -sp[1]; v[2] = -sp[2];
    }
    // 0x2090c30: the move in model units (20.12), y and z the other way,
    // the axes kept, scaled by +0xae, turned by the yaw, then x99 into
    // world units, rounded.
    v[1] = -v[1];
    v[2] = -v[2];
    if ((flags & 1) == 0) v[0] = 0;
    if ((flags & 2) == 0) v[1] = 0;
    if ((flags & 4) == 0) v[2] = 0;
    if ((flags & 8) != 0) { v[0] = -v[0]; v[1] = -v[1]; v[2] = -v[2]; }
    if (v[0] == 0 && v[1] == 0 && v[2] == 0) return done;
    const unsigned short scale = *(unsigned short*)(body + 0xae);
    if (scale != 0) {
        v[0] = (int)(v[0] * (unsigned int)scale) >> 12;
        v[1] = (int)(v[1] * (unsigned int)scale) >> 12;
        v[2] = (int)(v[2] * (unsigned int)scale) >> 12;
    }
    const int yaw = *(short*)(body + 0x44);
    const int c = knife_cos(yaw), s = knife_sin(yaw);
    int w[3] = { (c * v[0] + s * v[2]) / 0x1000, v[1], (-s * v[0] + c * v[2]) / 0x1000 };
    for (int k = 0; k < 3; k++) {
        int x = (int)((float)w[k] * 99.0f);
        x = (x < 0) ? x - 0x800 : x + 0x800;
        w[k] = x >> 12;
    }
    *(int*)(body + 0x30) += w[0];
    *(int*)(body + 0x34) += w[1];
    *(int*)(body + 0x38) += w[2];
    return done;
}

unsigned int KnifeModel_NodeCount(unsigned char* body)
{
    KnifeModelObject* m = knife_model(body);
    return (m == NULL) ? 0 : m->slot->e->jointCount;
}

// Where a DS node of the body's model is, with an offset there in DS model
// units (20.12): the RE1 part the node is (the model's .NOD, from the
// converter) by its last drawn world matrix; the model's root is the body's
// position.
void KnifeModel_NodeWorld(unsigned char* body, unsigned int node, const int* localFx, int* out)
{
    out[0] = *(int*)(body + 0x30);
    out[1] = *(int*)(body + 0x34);
    out[2] = *(int*)(body + 0x38);
    KnifeModelObject* m = knife_model(body);
    if (m == NULL || node >= 32) return;
    const unsigned char part = s_nodeMap[m->slot->model][node];
    Entity* e = m->slot->e;
    if (part >= e->jointCount) return;
    const MATRIX& w = ((const JointStruct*)e->jointsStructs)[part].world;
    // model units -> the converted model's (x100, y and z the other way)
    const int lx = localFx[0] * 100 / 4096, ly = -localFx[1] * 100 / 4096, lz = -localFx[2] * 100 / 4096;
    out[0] = w.t[0] + (w.m[0][0] * lx + w.m[0][1] * ly + w.m[0][2] * lz) / 4096;
    out[1] = w.t[1] + (w.m[1][0] * lx + w.m[1][1] * ly + w.m[1][2] * lz) / 4096;
    out[2] = w.t[2] + (w.m[2][0] * lx + w.m[2][1] * ly + w.m[2][2] * lz) / 4096;
}

// ---- the pad in place of the touch screen ---------------------------------------
int          g_knifeStickX = 0;         // the stick, -128..127 (input_kos.cpp)
int          g_knifeStickY = 0;
unsigned int g_knifePadButtons = 0;     // the raw buttons (KOS CONT_*)
static int          s_stickArmed = 1;   // back near the middle since the last flick
static unsigned int s_buttonsBefore = 0;
static int          s_stickBeforeX = 0, s_stickBeforeY = 0;

#define KNIFE_CONT_A      (1 << 2)      // KOS CONT_A
#define KNIFE_CONT_B      (1 << 1)
#define KNIFE_CONT_X      (1 << 10)
#define KNIFE_CONT_Y      (1 << 9)
#define KNIFE_CONT_UP     (1 << 4)
#define KNIFE_CONT_DOWN   (1 << 5)
#define KNIFE_CONT_LEFT   (1 << 6)
#define KNIFE_CONT_RIGHT  (1 << 7)

// The cut (0x208ad84, 0x208ad54): the last cut's 8 updates counted down
// (0x208ad28), then a flick of the stick past most of its travel - from
// near the middle - a cut 64 pixels long through the DS screen's middle
// (128, 96) that way; A a stab there.
void KnifeInput_Cut(unsigned char* p)
{
    if (p[0x2f8] != 0) {
        p[0x2f9] = (unsigned char)(p[0x2f9] - 1);
        if (p[0x2f9] == 0) p[0x2f8] = 0;
    }
    const unsigned int pressed = g_knifePadButtons & ~s_buttonsBefore;
    const int x = g_knifeStickX, y = g_knifeStickY;
    const int far2 = x * x + y * y;
    short* ends = (short*)(p + 0x2fc);
    if (far2 < 40 * 40) {
        s_stickArmed = 1;
    } else if (s_stickArmed && far2 > 90 * 90) {
        s_stickArmed = 0;
        const float len = sqrtf((float)far2);
        const short dx = (short)lrintf((float)x * 32.0f / len);
        const short dy = (short)lrintf((float)y * 32.0f / len);
        ends[0] = (short)(128 - dx);
        ends[1] = (short)(96 - dy);
        ends[2] = (short)(128 + dx);
        ends[3] = (short)(96 + dy);
        p[0x2f8] = 1;
        p[0x2f9] = 8;
    }
    if ((pressed & KNIFE_CONT_A) != 0) {
        ends[0] = ends[2] = 128;
        ends[1] = ends[3] = 96;
        p[0x2f8] = 1;
        p[0x2f9] = 8;
    }
}

// The presses that fill the grab's mash meter (0x208c540): A, B, X, Y 4
// each, up or down 8, left or right 12.
// The buttons pressed this update for the pause (0x2089df0 / 0x2089fbc), in
// the DS's bits: A 1, B 2, Start 8, Up 0x40, Down 0x80, the rest above.
#define KNIFE_CONT_START  (1 << 3)      // KOS CONT_START
static unsigned int s_menuBefore = 0;

unsigned int KnifeInput_MenuPresses(void)
{
    const unsigned int pressed = g_knifePadButtons & ~s_menuBefore;
    s_menuBefore = g_knifePadButtons;
    unsigned int k = 0;
    if (pressed & KNIFE_CONT_A) k |= 1;
    if (pressed & KNIFE_CONT_B) k |= 2;
    if (pressed & KNIFE_CONT_START) k |= 8;
    if (pressed & KNIFE_CONT_RIGHT) k |= 0x10;
    if (pressed & KNIFE_CONT_LEFT) k |= 0x20;
    if (pressed & KNIFE_CONT_UP) k |= 0x40;
    if (pressed & KNIFE_CONT_DOWN) k |= 0x80;
    if (pressed & KNIFE_CONT_X) k |= 0x400;
    if (pressed & KNIFE_CONT_Y) k |= 0x800;
    return k;
}

int KnifeInput_MashPresses(void)
{
    const unsigned int pressed = g_knifePadButtons & ~s_buttonsBefore;
    s_buttonsBefore = g_knifePadButtons;
    int n = 0;
    if (pressed & KNIFE_CONT_A) n += 4;
    if (pressed & KNIFE_CONT_B) n += 4;
    if (pressed & KNIFE_CONT_X) n += 4;
    if (pressed & KNIFE_CONT_Y) n += 4;
    if (pressed & KNIFE_CONT_UP) n += 8;
    if (pressed & KNIFE_CONT_DOWN) n += 8;
    if (pressed & KNIFE_CONT_LEFT) n += 12;
    if (pressed & KNIFE_CONT_RIGHT) n += 12;
    return n;
}

// The stick's move this update, as the stylus's (0x208aca8).
int KnifeInput_MashSweep(void)
{
    const int dx = g_knifeStickX - s_stickBeforeX, dy = g_knifeStickY - s_stickBeforeY;
    s_stickBeforeX = g_knifeStickX;
    s_stickBeforeY = g_knifeStickY;
    return (int)KnifeMath_Sqrt((unsigned int)(dx * dx + dy * dy));
}

int KnifeInput_HardwareRandom(void) { return rand(); }

// The ray through a point of the DS screen: the stage camera (from, to,
// fov 230 on 320x240), the point scaled to the Dreamcast's 320x240.
void KnifeView_Plane(int x, int y, int planeX, int* out)
{
    float r[6];
    KnifeView_Ray(x, y, r);
    const float t = ((float)planeX - r[0]) / r[3];
    for (int k = 0; k < 3; k++) out[k] = (int)(r[k] + r[3 + k] * t);
}

void KnifeView_Project(const int* pos, int* x, int* y)
{
    const float fx = (float)s_camera[0], fy = (float)s_camera[1], fz = (float)s_camera[2];
    float n[3] = { (float)s_camera[3] - fx, (float)s_camera[4] - fy, (float)s_camera[5] - fz };
    const float nl = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    const float h = sqrtf(n[0] * n[0] + n[2] * n[2]);
    n[0] /= nl; n[1] /= nl; n[2] /= nl;
    const float r[3] = { n[2] * nl / h, 0.0f, -n[0] * nl / h };
    const float u[3] = { n[1] * r[2] - n[2] * r[1], n[2] * r[0] - n[0] * r[2], n[0] * r[1] - n[1] * r[0] };
    const float d[3] = { (float)pos[0] - fx, (float)pos[1] - fy, (float)pos[2] - fz };
    const float z = d[0] * n[0] + d[1] * n[1] + d[2] * n[2];
    const float k = (z > 1.0f) ? (float)s_fov / z : 0.0f;
    *x = (int)(((d[0] * r[0] + d[1] * r[1] + d[2] * r[2]) * k + 160.0f) * 0.8f);
    *y = (int)(((d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) * k + 120.0f) * 0.8f);
}

void KnifeView_Ray(int x, int y, float* ray)
{
    const float fx = (float)s_camera[0], fy = (float)s_camera[1], fz = (float)s_camera[2];
    float n[3] = { (float)s_camera[3] - fx, (float)s_camera[4] - fy, (float)s_camera[5] - fz };
    const float nl = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    const float h = sqrtf(n[0] * n[0] + n[2] * n[2]);
    n[0] /= nl; n[1] /= nl; n[2] /= nl;
    const float r[3] = { n[2] * nl / h, 0.0f, -n[0] * nl / h };
    const float u[3] = { n[1] * r[2] - n[2] * r[1], n[2] * r[0] - n[0] * r[2], n[0] * r[1] - n[1] * r[0] };
    const float sx = (float)x * 1.25f - 160.0f, sy = (float)y * 1.25f - 120.0f;
    float d[3];
    for (int k = 0; k < 3; k++) d[k] = n[k] * (float)s_fov + r[k] * sx + u[k] * sy;
    const float dl = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    ray[0] = fx; ray[1] = fy; ray[2] = fz;
    ray[3] = d[0] / dl; ray[4] = d[1] / dl; ray[5] = d[2] / dl;
}

// The arm's turn, put on its part 0 after its pose (KnifeMode's update).
void KnifeModel_ArmTurn(unsigned char* body, short yaw, short pitch)
{
    KnifeModelObject* m = knife_model(body);
    if (m == NULL) return;
    m->turnYaw = yaw;
    m->turnPitch = pitch;
    m->turned = 1;
}

// ---- the run: stage to stage ------------------------------------------------------
// As Deadly Silence's knife module runs it (0x2088dfc / 0x2089438): "Stage
// N Start" while the arm comes ready, the fight to its end (0x2087e74), then
// "Stage N Clear" and the next stage, the results after the Final Stage; a
// death ends the run. Messages 101..111 of its text.

static constexpr auto s_textStart1 = STR("Stage 1 Start");
static constexpr auto s_textStart2 = STR("Stage 2 Start");
static constexpr auto s_textStart3 = STR("Stage 3 Start");
static constexpr auto s_textStart4 = STR("Stage 4 Start");
static constexpr auto s_textFinal  = STR("Final Stage");
static constexpr auto s_textClear1 = STR("Stage 1 Clear");
static constexpr auto s_textClear2 = STR("Stage 2 Clear");
static constexpr auto s_textClear3 = STR("Stage 3 Clear");
static constexpr auto s_textClear4 = STR("Stage 4 Clear");

static void knife_banner(const unsigned char* text, int length, int y)
{
    PrintFormattedText(160 - length * 4, y, 0, text);
}

static void knife_banner_start(void)
{
    switch (g_knifeStage) {
    case 1: knife_banner(s_textStart1.bytes, 13, 112); break;
    case 2: knife_banner(s_textStart2.bytes, 13, 112); break;
    case 3: knife_banner(s_textStart3.bytes, 13, 112); break;
    case 4: knife_banner(s_textStart4.bytes, 13, 112); break;
    default: knife_banner(s_textFinal.bytes, 11, 112); break;
    }
}

static void knife_banner_clear(void)
{
    switch (g_knifeStage) {
    case 1: knife_banner(s_textClear1.bytes, 13, 112); break;
    case 2: knife_banner(s_textClear2.bytes, 13, 112); break;
    case 3: knife_banner(s_textClear3.bytes, 13, 112); break;
    case 4: knife_banner(s_textClear4.bytes, 13, 112); break;
    default: break;
    }
}

// The next stage: the host room loaded again behind a black screen, as a
// door's hand-off does (no door here: DoorSystem.cpp leaves it out for a
// knife fight).
static void knife_next_stage(void)
{
    memset(s_doorRecord, 0, sizeof(s_doorRecord));
    s_doorRecord[0x0B] = 0x40;                  // camera 0, no door sound
    s_doorRecord[0x0D] = KNIFE_HOST_ROOM;
    s_doorRecord[0x0E] = (unsigned char)3800;
    s_doorRecord[0x0F] = (unsigned char)(3800 >> 8);
    s_doorRecord[0x12] = (unsigned char)7400;
    s_doorRecord[0x13] = (unsigned char)(7400 >> 8);
    s_doorRecord[0x14] = (unsigned char)992;
    s_doorRecord[0x15] = (unsigned char)(992 >> 8);
    s_doorRecord[0x16] = 0xFF;
    g_pendingDoorRecord = (int)(uintptr_t)s_doorRecord;
    g_main_state_flags |= MSF_GAMEPLAY_ACTIVE;
    g_message_flags = 0;
    g_rect.textureId = 0;
    g_rect.x = -160;
    g_rect.y = -120;
    g_rect.w = 320;
    g_rect.h = 240;
    g_rect.r = 0;
    g_rect.g = 0;
    g_rect.b = 0;
    g_openMenuFlag = 1;
    draw_rect(&g_rect, 0, 0);
}

// Back to BATTLE MODE, as a finished Battle Game goes (BattleResults.cpp).
static void knife_back_to_menu(void)
{
    knife_free_sounds();
    sounds_reset();
    g_main_state_flags2 &= MSF2_RESET_KEEP_MASK;
    g_main_state_flags = MSF_SCREEN_STANDALONE;
    Task_chain((void*)Knife_MenuState);
}

// ---- Deadly Silence's lettering ----------------------------------------------
// data/fontds.cfnt (8x16, KFX.BIN's page 5) and the red hit figures (page 6,
// 8x16: 0..7, then 8 9 H I T S, !), drawn over everything else.
#define KNIFE_WHITE 1.0f, 1.0f, 1.0f
#define KNIFE_GOLD  1.0f, 0.86f, 0.3f
#define KNIFE_DIM   0.62f, 0.62f, 0.66f
#define KNIFE_FONT_SLOT 255
#define KNIFE_HITS_SLOT 248

static void knife_strip(int x, int y, int w, int h, int level)
{
    Re1DcScreenShade(x, y, w, h, (float)level / 255.0f, 560);
}

static void knife_text(const char* s, int x, int y, int advance, float r, float g, float b, int zoom = 1)
{
    const float rgb[3] = { r, g, b };
    for (; *s != 0; s++, x += advance) {
        const int c = (unsigned char)*s - 32;
        if (c <= 0 || c >= 96) continue;
        const int u = (c % 16) * 8, v = (c / 16) * 16;
        Re1DcScreenImage(KNIFE_FONT_SLOT, x, y, 8 * zoom, 16 * zoom, u * 32, v * 32, (u + 8) * 32, (v + 16) * 32, rgb, 1.0f, 540);
    }
}

static void knife_text_right(const char* s, int right, int y, int advance, float r, float g, float b)
{
    knife_text(s, right - (int)strlen(s) * advance, y, advance, r, g, b);
}

static void knife_hits(const char* s, int x, int y)
{
    // the sheet's second row: 8, 9, then H I T S and ! at their own widths
    static const struct { char c; unsigned char u, w; } row[] = {
        { '8', 0, 8 }, { '9', 8, 8 }, { 'H', 16, 8 }, { 'I', 24, 4 }, { 'T', 28, 8 }, { 'S', 36, 8 }, { '!', 56, 4 },
    };
    static const float red[3] = { 1.0f, 0.12f, 0.1f };
    for (; *s != 0; s++) {
        if (*s == ' ') { x += 5; continue; }
        int u = -1, v = 0, w = 8;
        if (*s >= '0' && *s <= '7') { u = (*s - '0') * 8; }
        else {
            for (unsigned int i = 0; i < sizeof(row) / sizeof(row[0]); i++) {
                if (row[i].c == *s) { u = row[i].u; v = 16; w = row[i].w; }
            }
        }
        if (u < 0) continue;
        Re1DcScreenImage(KNIFE_HITS_SLOT, x, y, w, 16, u * 64, v * 128, (u + w) * 64, (v + 16) * 128, red, 1.0f, 540);
        x += w;
    }
}

// The results (0x208ec54) and the final score, the DS's figures.
// The top four (0x208dd18 / 0x213ae0c): each run's total, best first, with
// who made it, kept on the memory card in the settings file.
extern bool Re1DcSettingsKnifeRanks(void* data, unsigned int size);
extern bool Re1DcSettingsSaveKnifeRanks(const void* data, unsigned int size);
struct KnifeRanks {
    char magic[4];                      // "RE1K"
    unsigned int score[4];
    unsigned char who[4];               // 0 Chris, 1 Jill
};

static void knife_ranks_read(KnifeRanks* t)
{
    if (!Re1DcSettingsKnifeRanks(t, sizeof(*t)) || memcmp(t->magic, "RE1K", 4) != 0) {
        memset(t, 0, sizeof(*t));
        memcpy(t->magic, "RE1K", 4);
    }
}

// The run's place in the table; the card is written once the page is up.
static int knife_rank_run(KnifeRanks* t, unsigned int total, int who)
{
    knife_ranks_read(t);
    int row = 0;
    while (row < 4 && t->score[row] != 0 && t->score[row] >= total) row++;
    if (row >= 4) return -1;
    for (int i = 3; i > row; i--) {
        t->score[i] = t->score[i - 1];
        t->who[i] = t->who[i - 1];
    }
    t->score[row] = total;
    t->who[row] = (unsigned char)who;
    return row;
}

static void knife_picture(const char* path)
{
    LoadFile(path, g_TimImageBuffer__bitmap, 0x20);
    display_image(0, g_TimImageBuffer__bitmap, 320, 240);
    g_main_state_flags = MSF_SCREEN_REBUILD;
}

// Deadly Silence's RANKING, its rows' figures over the picture.
static void knife_ranking_page(const KnifeRanks& t, int row)
{
    static const char* const ranks[4] = { "C", "B", "A", "S" };
    knife_picture(GAME_DATA_ROOT "knife\\krank.pix");
    Task_sleep(1);
    for (int frame = 0;; frame++) {
        if (frame == 4 && row >= 0) Re1DcSettingsSaveKnifeRanks(&t, sizeof(t));
        for (int i = 0; i < 4; i++) {
            const int y = 72 + i * 40;
            char text[16];
            if (i == row && (frame & 16) == 0) knife_text(">", 4, y, 9, KNIFE_GOLD);
            if (t.score[i] == 0) {
                knife_text_right("-------", 160, y, 9, KNIFE_WHITE);
                knife_text("-----", 200, y, 9, KNIFE_WHITE);
                knife_text("-", 276, y, 9, KNIFE_WHITE);
                continue;
            }
            snprintf(text, sizeof(text), "%u", t.score[i]);
            knife_text_right(text, 160, y, 9, KNIFE_WHITE);
            knife_text(t.who[i] ? "Jill" : "Chris", 200, y, 9, KNIFE_WHITE);
            knife_text(ranks[KnifeFight_RankOf(t.score[i]) & 3], 276, y, 9, KNIFE_WHITE);
        }
        if (frame > 30 && (g_PlayerPadPressed & 0x08C0) != 0) break;
        Task_sleep(1);
    }
    MenuFeel_Sound(MENU_SOUND_DECIDE);
}

static void knife_results_state(void)
{
    g_bGameActive = 0;                          // a menu: the pad as the menus read it
    s_started = 0;
    g_blockF9Flag = 1;
    g_main_state_flags = MSF_SCREEN_STANDALONE;
    Task_sleep(1);
    KnifeResults r;
    KnifeFight_Results(&r);
    if (s_runDied) {                            // no bonuses for a run that ended in death
        r.total = r.score;
        r.rank = KnifeFight_RankOf(r.total);
    }
    static const char* const ranks[4] = { "C", "B", "A", "S" };
    knife_load_fx();
    if (s_runDied) {
        // the game's own YOU DIED (DeathScreen.cpp), as the DS's is
        Battle_PlayTrack(NULL, false);
        display_die_screen();
        knife_load_fx();
    }
    Battle_PlayTrack("kf_select", true);                        // 0x20908e4
    char scorePage[64];
    sprintf(scorePage, GAME_DATA_ROOT "knife\\kscore%d.pix", r.rank & 3);
    knife_picture(scorePage);
    Task_sleep(1);
    const unsigned int s = r.frames / 30;
    const unsigned int cc = (r.frames % 30) * 100 / 30;
    char text[4][16], bonus[4][16], total[16];
    snprintf(text[0], 16, "%02u:%02u.%02u", s / 60, s % 60, cc);
    snprintf(text[1], 16, "%u", r.maxCombo);
    snprintf(text[2], 16, "%u%%", r.accuracy);
    snprintf(text[3], 16, "%u", r.damage);
    const unsigned int bonuses[4] = { r.timeBonus, r.comboBonus, r.accuracyBonus, r.damageBonus };
    for (int i = 0; i < 4; i++) {
        if (s_runDied) snprintf(bonus[i], 16, "-------");
        else snprintf(bonus[i], 16, "%u", bonuses[i]);
    }
    snprintf(total, sizeof(total), "%u", r.total);
    for (int frame = 0;; frame++) {
        for (int i = 0; i < 4; i++) {
            knife_text_right(text[i], 212, 72 + i * 20, 9, KNIFE_WHITE);
            knife_text_right(bonus[i], 302, 72 + i * 20, 9, KNIFE_WHITE);
        }
        knife_text_right(total, 302, 172, 9, KNIFE_WHITE);
        if (frame > 60 && (g_PlayerPadPressed & 0x08C0) != 0) break;
        Task_sleep(1);
    }
    MenuFeel_Sound(MENU_SOUND_DECIDE);
    Task_sleep(1);
    KnifeRanks table;
    const int row = knife_rank_run(&table, r.total, (g_playerEntity.id & 1) ? 1 : 0);
    knife_ranking_page(table, row);
    knife_back_to_menu();
}

// Master of Knifing's own menu (0x208e8d4): the logo with GAME START and
// RANKING, then the game's own character select, the DS's level under it.
static int s_toSelect = 0;

bool Knife_ToSelect(void) { return s_toSelect != 0; }

void Knife_SelectLabel(int who)
{
    knife_text(who ? "Normal" : "Hard", who ? 133 : 142, 204, 9, 0.2f, 1.0f, 0.2f);
}

void Knife_MenuState(void)
{
    g_knifeMode = 1;
    g_bGameActive = 0;                          // a menu: the pad as the menus read it
    s_started = 0;
    s_toSelect = 0;
    g_blockF9Flag = 1;
    g_main_state_flags = MSF_SCREEN_STANDALONE;
    Task_sleep(1);
    knife_load_fx();
    Battle_PlayTrack("kf_select", true);
    int row = 0;
    for (;;) {
        knife_picture(row ? GAME_DATA_ROOT "knife\\kmenu1.pix" : GAME_DATA_ROOT "knife\\kmenu0.pix");
        Task_sleep(1);
        for (;;) {
            const DWORD pressed = g_PlayerPadPressed;
            if (pressed & 0x5000) { row ^= 1; MenuFeel_Sound(MENU_SOUND_CURSOR); break; }
            if (pressed & 0x0040) {
                MenuFeel_Sound(MENU_SOUND_CANCEL);
                Battle_PlayTrack(NULL, false);
                g_knifeMode = 0;
                g_blockF9Flag = 0;
                g_titleBattleReturn = 1;
                g_main_state_flags = MSF_SCREEN_STANDALONE;
                Task_chain((void*)title_state);
                return;
            }
            if (pressed & 0x0880) {
                MenuFeel_Sound(MENU_SOUND_DECIDE);
                Task_sleep(1);
                if (row == 1) {
                    KnifeRanks table;
                    knife_ranks_read(&table);
                    knife_ranking_page(table, -1);
                    break;
                }
                g_blockF9Flag = 0;
                s_toSelect = 1;
                g_main_state_flags = MSF_SCREEN_STANDALONE;
                Task_chain((void*)characterSelectionScreen);
                return;
            }
            Task_sleep(1);
        }
    }
}

// Every update after the fight's own: the banners, the end, the next stage.
// A REBIRTH MODE door fight's end (0x2088dfc, the Master flag clear): won, on
// through the door into its room, the fight's health kept; lost, the game's
// own death. No banners (0x20890e4 skips them outside Master of Knifing).
static void knife_rebirth_update(void)
{
    const int end = KnifeFight_End();
    if (s_phase == KNIFE_START) s_phase = KNIFE_FIGHT;
    if (s_phase != KNIFE_FIGHT) return;
    KnifeHud h;
    if ((end == 2 || end == 3) && KnifeFight_PlayerSettled()) {
        KnifeFight_Hud(&h);
        KnifeFight_Leave();
        s_phase = KNIFE_LEAVING;
        knife_free_sounds();
        g_playerEntity.health = (short)h.health;
        g_PlayerHealthCopy = g_playerEntity.health;
        Rebirth_FightWon();
        g_main_state_flags |= MSF_GAMEPLAY_ACTIVE;
        g_message_flags = 0;
        g_rect.textureId = 0;
        g_rect.x = -160;
        g_rect.y = -120;
        g_rect.w = 320;
        g_rect.h = 240;
        g_rect.r = 0;
        g_rect.g = 0;
        g_rect.b = 0;
        g_openMenuFlag = 1;
        draw_rect(&g_rect, 0, 0);
    } else if (end == 1 && KnifeFight_PlayerSettled()) {
        KnifeFight_Hud(&h);
        KnifeFight_Leave();
        s_phase = KNIFE_LEAVING;
        knife_free_sounds();
        g_playerEntity.health = (short)(h.health < 0 ? h.health : -1);
        g_PlayerHealthCopy = g_playerEntity.health;
        g_main_state_flags |= MSF_PLAYER_DEAD;
    }
}

static void knife_run_update(void)
{
    if (g_knifeMode == 2) {
        knife_rebirth_update();
        return;
    }
    switch (s_phase) {
    case KNIFE_START:
        knife_banner_start();
        if (++s_phaseTimer >= 90) { s_phase = KNIFE_FIGHT; s_phaseTimer = 0; }
        // fall through: the fight runs under the banner
    case KNIFE_FIGHT: {
        const int end = KnifeFight_End();
        if ((end == 2 || end == 3) && KnifeFight_PlayerSettled()) { s_phase = KNIFE_CLEAR; s_phaseTimer = 0; }
        else if (end == 1 && KnifeFight_PlayerSettled()) { s_phase = KNIFE_DEAD; s_phaseTimer = 0; }
        else if (end == 4) { s_phase = KNIFE_LEAVING; KnifeFight_Leave(); knife_back_to_menu(); }
        break;
    }
    case KNIFE_CLEAR:
        if (s_phaseTimer == 0) Battle_PlayTrack("kf_goal", false);     // 0x20908b0
        knife_banner_clear();
        if (++s_phaseTimer < 120) break;
        KnifeFight_Leave();
        s_phase = KNIFE_LEAVING;
        if (g_knifeStage >= 5) {
            g_main_state_flags2 &= MSF2_RESET_KEEP_MASK;
            g_main_state_flags = (g_main_state_flags & ~(MSF_SCREEN_MODE_MASK | MSF_CONTINUE_GAME)) |
                                 MSF_SCREEN_STANDALONE;
            knife_free_sounds();
            Task_chain((void*)knife_results_state);
            return;
        }
        g_knifeStage = (unsigned char)(g_knifeStage + 1);
        knife_next_stage();
        break;
    case KNIFE_DEAD:
        if (++s_phaseTimer < 30) break;
        // a death ends the run with its results and ranking, as a win does
        KnifeFight_Leave();
        s_phase = KNIFE_LEAVING;
        s_runDied = 1;
        g_main_state_flags2 &= MSF2_RESET_KEEP_MASK;
        g_main_state_flags = (g_main_state_flags & ~(MSF_SCREEN_MODE_MASK | MSF_CONTINUE_GAME)) |
                             MSF_SCREEN_STANDALONE;
        knife_free_sounds();
        Task_chain((void*)knife_results_state);
        break;
    default:
        break;
    }
}

// The fight's figures on screen (0x2086030): the clock, the score, the
// combo and its multiplier, the player's health.
// The Stage tag bottom left and the status screen's ECG bottom right, its
// screen only: the same wave tables, colours and sweep as menu_draw_health_bar
// (a line 46 long, the last 30 of it fading), 1:1, see-through.
#define KNIFE_HUD_SLOT 247
extern const unsigned char DAT_004b92c8[];
extern const char* PTR_DAT_004b9278[];
extern const unsigned char DAT_004b92d8[];
extern const unsigned char DAT_004b92e0[];
extern const unsigned char DAT_004b92f0[];
extern const unsigned char DAT_004b92f8[];
extern int g_gamePaused;

static int knife_wave_y(const char* w, int x)
{
    while (x < w[0]) w += 4;
    return (x - w[0]) * w[3] + w[2];
}

static void knife_page(int x, int y, int w, int h, int u, int v, int uw, int vh, unsigned int key)
{
    static const float white[3] = { 1.0f, 1.0f, 1.0f };
    Re1DcScreenImage(KNIFE_HUD_SLOT, x, y, w, h, u * 32, v * 64, (u + uw) * 32, (v + vh) * 64, white, 1.0f, key);
}

static void knife_draw_status(const KnifeHud& h)
{
    static const float white[3] = { 1.0f, 1.0f, 1.0f };
    char stage[16];
    if (g_knifeMode != 2) {                             // a Rebirth fight has no stage
    knife_page(4, 221, 84, 16, 0, 0, 124, 24, 555);
    if (g_knifeStage >= 5) snprintf(stage, sizeof(stage), "Final Stage");
    else snprintf(stage, sizeof(stage), "Stage %d", (int)g_knifeStage);
    int sx = 11;
    for (const char* s = stage; *s != 0; s++, sx += 6) {
        const int c = (unsigned char)*s - 32;
        if (c <= 0 || c >= 96) continue;
        const int u = (c % 16) * 8, v = (c / 16) * 16;
        Re1DcScreenImage(KNIFE_FONT_SLOT, sx, 223, 6, 12, u * 32, v * 32, (u + 8) * 32, (v + 16) * 32, white, 1.0f, 540);
    }
    }

    enum { X0 = 268, Y0 = 205, TOP = 146 };             // TOP: the status screen's window
    int level = (h.health > 0) ? (h.health - 1) / (h.maxHealth >> 2) : 0;
    if (level > 3) level = 3;
    // A sweep is 79 updates; each wave's head runs from -16, 15 columns lit
    // behind it, then 31 fading, the last wave's tail still going as the next
    // comes in.
    static int s_sweep = 79;
    static const char* s_wave = NULL;
    static const char* s_last = NULL;
    static int s_variant = 0;
    if (g_gamePaused == 0) s_sweep++;
    if (s_sweep >= 79) {
        s_sweep = 0;
        s_last = s_wave;
        s_variant = (s_variant + 1 + (rand() & 1)) & 3;
        s_wave = PTR_DAT_004b9278[(level << 2) | s_variant];
    }
    knife_page(X0, Y0, 48, 30, 64, 32, 48, 30, 555);
    // the word, as menu_draw_health_bar picks its row by the sweep
    int v = 0;
    if (level == 0) {
        const unsigned char* t = DAT_004b92e0;
        int n = 0;
        while (*t <= s_sweep) { t++; n++; }
        v = DAT_004b92f8[n] != 0 ? DAT_004b92f8[n] * 8 + 0x30 : -1;
    } else if (level == 1) {
        const unsigned char* t = DAT_004b92d8;
        int n = 0;
        while (*t <= s_sweep) { t++; n++; }
        v = DAT_004b92f0[n] != 0 ? DAT_004b92f0[n] * 8 + 0x18 : -1;
    }
    if (v >= 0) {
        const int i = (v == 0) ? 0 : (v - 0x18) / 8;
        knife_page(X0 + 16, Y0 + 22, 32, 8, (i / 4) * 32, 32 + (i % 4) * 8, 32, 8, 544);
    }
    float rgba[4] = { (float)DAT_004b92c8[level * 3] / 255.0f, (float)DAT_004b92c8[level * 3 + 1] / 255.0f,
                      (float)DAT_004b92c8[level * 3 + 2] / 255.0f, 1.0f };
    for (int pass = 0; pass < 2; pass++) {
        const char* wave = pass ? s_last : s_wave;
        const int head = s_sweep - 16 + (pass ? 79 : 0);
        if (wave == NULL) continue;
        for (int x = 0; x < 47; x++) {
            const int d = head - x;
            if (d < 0 || d > 46) continue;
            rgba[3] = (d <= 15) ? 1.0f : (float)(46 - d) / 31.0f;
            int a = knife_wave_y(wave, x) + 0xa2 - TOP, b = knife_wave_y(wave, x + 1) + 0xa2 - TOP;
            if (a > b) { const int c = a; a = b; b = c; }
            if (a < 0) a = 0;
            if (b > 29) b = 29;
            if (a <= b) Re1DcScreenShadeRgb(X0 + x, Y0 + a, 1, b - a + 1, rgba, 548);
        }
    }
}

// The fight's screen: Time and Score in Deadly Silence's lettering, nothing
// behind them; the hits and bonus pop up over a combo (the DS's panel has no
// room on the one screen).
static void knife_draw_hud(void)
{
    KnifeHud h;
    KnifeFight_Hud(&h);
    // A Rebirth door fight shows no time or score: Deadly Silence makes their
    // displays only in Master of Knifing (0x20895f0)
    if (g_knifeMode == 2) {
        knife_draw_status(h);
        return;
    }
    char text[32];
    const unsigned int s = h.frames / 30;
    const unsigned int cc = (h.frames % 30) * 100 / 30;
    knife_text("Time", 5, 3, 8, KNIFE_WHITE);
    snprintf(text, sizeof(text), "%02u:%02u.%02u", (s / 60) % 100, s % 60, cc);
    knife_text_right(text, 150, 3, 9, KNIFE_WHITE);
    knife_text("Score", 196, 3, 8, KNIFE_WHITE);
    snprintf(text, sizeof(text), "%u", h.score);
    knife_text_right(text, 315, 3, 9, KNIFE_WHITE);
    if (h.combo > 1) {
        snprintf(text, sizeof(text), "%u HITS", h.combo);
        knife_hits(text, 6, 22);
        const unsigned int m = (unsigned int)(h.multiplier * 100.0f + 0.5f);
        snprintf(text, sizeof(text), "x%u.%02u", m / 100, m % 100);
        knife_text(text, 84, 22, 9, KNIFE_WHITE);
    }
    knife_draw_status(h);
}

// The end of the room's start: the stage takes the room over.
void Knife_RoomStart(void)
{
    if (!g_knifeMode || s_slotCount == 0) return;
    s_viewShown = 0;                            // the room's fade-in sets its own camera first
    knife_load_cuts();
    memset(s_models, 0, sizeof(s_models));
    // The arm where Deadly Silence stands the player: at the origin
    // (0x208d3e8 clears +0x30..), its model's own root at the shoulder,
    // facing down the stage (angles 0). The eyes the slashes start from,
    // (0, -2079, 0) (0x211f9a8), are not where the arm is drawn.
    for (int i = 0; i < s_slotCount; i++) {
        KnifeSlot& s = s_slots[i];
        s.body = NULL;
        if (s.kind == KNIFE_ARM) {
            knife_place(s.e, 0, 0, 0, 0);
            knife_play(s.e, 0);
            s.live = 1;
        } else {
            s.live = 0;
        }
    }
    knife_load_sounds();
    knife_load_fx();
    KnifeFight_Start(s_fight, (int)sizeof(s_fight), (g_playerEntity.id & 1) ? 1 : 0, s_newRun != 0 || g_knifeMode == 2);
    s_newRun = 0;
    s_phase = KNIFE_START;
    s_phaseTimer = 0;
    s_started = 1;
}

// Every update, in place of the RE1 enemies' own code: the fight, then each
// body's entity put where the body is and posed at its frame.
void Knife_Update(void)
{
    if (!g_knifeMode || !s_started) return;
    // The stage's picture and camera, once the room is up (as PitView does):
    // set at the room's start, the room's own camera replaced them.
    static unsigned char s_shownForCamera = 0xFF;
    if ((!s_viewShown || s_shownForCamera != g_roomCameraId) &&
        (g_main_state_flags & MSF_DOOR_TRANSITION) == 0) {
        knife_show_stage();
        s_viewShown = 1;
        s_shownForCamera = g_roomCameraId;
    }
    // the camera every update: a room script's cut may set its own
    set_scene_render_param(s_fov);
    MatrixToCamera((MATRIX*)s_camera);
    KnifeFight_Update();
    knife_music_step();
    knife_run_update();
    Entity* const saved = ENTITY;
    for (int i = 0; i < s_slotCount; i++) {
        KnifeSlot& s = s_slots[i];
        // in view: what each RE1 enemy works out for itself every update
        // (is_entity_in_switch_zone) - and render_entity draws nothing
        // without - is always so on a stage's one camera
        s.e->has_enter_switch_zone = s.live;
        if (!s.live) continue;
        ENTITY = s.e;
        if (s.body != NULL) {
            const unsigned char* b = s.body;
            KnifeModelObject* m = knife_model(s.body);
            // the arm drawn its +0x4e higher (0x20a0348): the quake once Yawn shakes the room
            const int lift = (s.kind == KNIFE_ARM) ? *(const short*)(b + 0x4e) : 0;
            knife_place(s.e, *(const int*)(b + 0x30), *(const int*)(b + 0x34) - lift, *(const int*)(b + 0x38),
                        *(const short*)(b + 0x44));
            unsigned int f = (unsigned int)(m->state[0] >> 12);
            const unsigned int count = knife_anim_frames(s.e, s.e->animationId);
            if (count != 0 && f >= count) f = count - 1;
            s.e->animation_frame_id = (unsigned char)f;
            s.e->timing_control = 0;
            Joint_move(0, s.e->animHeader, s.e->animBase, (short)(m->blendStep != 0 ? m->blendStep : 0x1000));
            if (m->turned) {
                // the DS's node 1 (part 0) turned to the cut, its angles
                // seen from the converted model's side (y and z the other way)
                JointStruct* j = (JointStruct*)s.e->jointsStructs;
                j->rotation.x = 0;
                j->rotation.y = (short)-m->turnYaw;
                j->rotation.z = (short)-m->turnPitch;
                RotMatrix(&j->rotation, &j->transform);
            }
        } else {
            Joint_move(0, s.e->animHeader, s.e->animBase, 0x200);
        }
    }
    ENTITY = saved;
}

// ---- the DS's lighting ------------------------------------------------------------
// Each DS model's material says which hardware lights reach it and its
// ambient (dif_amb and polygon_attr in the NSBMD): the DS adds ambient x
// light colour for each light it takes, and has no light of its own besides.
// So the zombies and the arm, light 0 and no ambient, go black on the sides
// turned from that light; the Hunter takes every light. By model (s_knifeFile).
// A light's colour is the room's, through RE1's falloff as the PC has it
// (0x2071534 is update_entity_lighting), but kept to five bits a channel
// (0x20aee18: c >> 3), 31 full: where the PC takes 128 as full, the DS takes
// 255, so a stage lit at 127 is half as bright on the DS.
static const unsigned char s_knifeLights[KNIFE_MODELS]  = { 1, 0xf, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
static const unsigned char s_knifeAmbient[KNIFE_MODELS] = { 0,   0, 0, 0, 0, 9, 0, 0, 0, 0, 0 };   // of 31
static DWORD s_savedAmbient = 0;
static int   s_lightingChanged = 0;

void Knife_EntityLighting(Entity* e)
{
    if (!g_knifeMode || g_RdtPointer == NULL) return;
    int model = -1;
    for (int i = 0; i < s_slotCount; i++) {
        if (s_slots[i].e == e) { model = s_slots[i].model; break; }
    }
    if (model < 0 || model >= KNIFE_MODELS) return;
    const VECTOR* at = (const VECTOR*)((unsigned char*)e + 0x34);     // as render_entity lights it
    float* lights = (float*)g_d3dLightData;
    float amb[3] = { 0.0f, 0.0f, 0.0f };
    const float a = (float)s_knifeAmbient[model] / 31.0f;
    for (int i = 0; i < 3; i++) {
        float* colour = lights + i * 12 + 6;
        if ((s_knifeLights[model] & (1 << i)) == 0) {
            colour[0] = colour[1] = colour[2] = 0.0f;
            continue;
        }
        const RDT_Light* light = &g_RdtPointer->lights[i];
        int c[3] = { light->red, light->green, light->blue };
        if (light->lightType == 0) {
            const int dx = at->x - light->pos_x, dz = at->z - light->pos_z;
            const int radius = (unsigned short)light->radius;
            int atten = radius - SquareRoot0(dz * dz + dx * dx);
            if (atten < 0) atten = 0;
            for (int k = 0; k < 3; k++) c[k] = radius == 0 ? 0 : (unsigned char)(c[k] * atten / radius);
        }
        for (int k = 0; k < 3; k++) {
            colour[k] = (float)(c[k] >> 3) / 31.0f;
            amb[k] += a * colour[k];
        }
    }
    unsigned int packed = 0;
    for (int k = 0; k < 3; k++) {
        int v = (int)(amb[k] * 255.0f + 0.5f);
        if (v > 255) v = 255;
        packed |= (unsigned int)v << (16 - k * 8);
    }
    if (!s_lightingChanged) s_savedAmbient = g_d3dAmbientColor;
    s_lightingChanged = 1;
    g_d3dAmbientColor = packed;
}

void Knife_EntityLightingEnd(void)
{
    if (!s_lightingChanged) return;
    g_d3dAmbientColor = s_savedAmbient;
    s_lightingChanged = 0;
}

bool Knife_EntityHidden(Entity* e)
{
    if (!g_knifeMode) return false;
    for (int i = 0; i < s_slotCount; i++) {
        if (s_slots[i].e == e) return !s_slots[i].live;
    }
    return false;
}

// After the room's own masks: the cut-outs, sorted against the enemies by
// their depth like room masks (view z / 16 in the record).
// The knife's trail (0x208fba0): its quads as translucent untextured ribbons.
// The 3D effects: KFX.BIN (knife_fx.py), each corner rotated by the body's
// angles and scaled, DS axes turned to the game's, through the see-through
// quads with the effect's own picture (slots above the Tyrant's 249).
#define KNIFE_FX_SLOT 250
#define KNIFE_FX_COUNT 7
static const short s_fxSlot[KNIFE_FX_COUNT] = { 250, 251, 252, 253, 254, 255, 248 };
struct KnifeFx {
    int frames, triangles;
    const short* uv;
    const short* corners;
    const unsigned char* nodes;         // each triangle's model part
};
static KnifeFx s_fx[KNIFE_FX_COUNT];
static unsigned char* s_fxData = NULL;

static void knife_load_fx(void)
{
    if (s_fxData != NULL) return;
    s_fxData = (unsigned char*)malloc(0x34000);
    if (s_fxData == NULL) return;
    if (LoadFile(GAME_DATA_ROOT "knife\\kfx.bin", s_fxData, 0x20) == 0xFFFFFFFFu || memcmp(s_fxData, "KFX1", 4) != 0) {
        free(s_fxData);
        s_fxData = NULL;
        return;
    }
    if (LoadFile(GAME_DATA_ROOT "knife\\khud.bin", g_TimImageBuffer__bitmap, 0x20) != 0xFFFFFFFFu) {
        MarniHandle srv = MARNI_NULL_HANDLE;
        if (MarniCreateTexture(128, 64, 32, g_TimImageBuffer__bitmap, &srv) && srv != MARNI_NULL_HANDLE) {
            g_TexturePageSRV[247] = srv;
            g_TexturePageWidth[247] = 128;
            g_TexturePageHeight[247] = 64;
            g_TexturePageBpp[247] = 32;
        }
    }
    for (int i = 0; i < KNIFE_FX_COUNT; i++) {
        unsigned char* b = s_fxData + rd32(s_fxData + 8 + i * 4);
        const int w = rd16(b), h = rd16(b + 2);
        s_fx[i].frames = rd16(b + 4);
        s_fx[i].triangles = rd16(b + 6);
        const int slot = s_fxSlot[i];
        MarniHandle srv = MARNI_NULL_HANDLE;
        if (MarniCreateTexture(w, h, 32, b + 8, &srv) && srv != MARNI_NULL_HANDLE) {
            g_TexturePageSRV[slot] = srv;
            g_TexturePageWidth[slot] = w;
            g_TexturePageHeight[slot] = h;
            g_TexturePageBpp[slot] = 32;
        }
        s_fx[i].uv = (const short*)(b + 8 + w * h * 4);
        s_fx[i].corners = s_fx[i].uv + s_fx[i].triangles * 6;
        s_fx[i].nodes = (const unsigned char*)(s_fx[i].corners + s_fx[i].frames * s_fx[i].triangles * 9);
    }
}

static void knife_draw_fx(void)
{
    if (s_fxData == NULL) return;
    KnifeEffectShown e[16];
    const int n = KnifeFight_Effects(e, 16);
    for (int i = 0; i < n; i++) {
        const KnifeFx& fx = s_fx[e[i].fx];
        if (e[i].frame >= fx.frames) continue;
        const float scale = (e[i].scale != 0) ? (float)e[i].scale / 4096.0f : 1.0f;
        const float a = (float)e[i].pitch * 6.2831853f / 4096.0f, b = (float)e[i].yaw * 6.2831853f / 4096.0f;
        const float ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b);
        const float rgb[3] = { (float)(e[i].colour & 31) / 31.0f, (float)((e[i].colour >> 5) & 31) / 31.0f,
                               (float)((e[i].colour >> 10) & 31) / 31.0f };
        const short* c = fx.corners + e[i].frame * fx.triangles * 9;
        for (int t = 0; t < fx.triangles; t++, c += 9) {
            if (fx.nodes[t] == e[i].hideNode) continue;
            VECTOR p[4];
            int uv[4][2];
            for (int k = 0; k < 4; k++) {
                const int v = (k == 3) ? 2 : k;
                const float x = (float)c[v * 3] * scale, y = (float)c[v * 3 + 1] * scale, z = (float)c[v * 3 + 2] * scale;
                const float y1 = y * ca - z * sa, z1 = y * sa + z * ca;     // turned about x, then y
                const float x2 = x * cb + z1 * sb, z2 = z1 * cb - x * sb;
                p[k].x = e[i].x + (int)x2;
                p[k].y = e[i].y - (int)y1;
                p[k].z = e[i].z - (int)z2;
                p[k].pad = 0;
                uv[k][0] = fx.uv[t * 6 + v * 2];
                uv[k][1] = fx.uv[t * 6 + v * 2 + 1];
            }
            Re1DcWorldTextured(p, uv, s_fxSlot[e[i].fx], rgb, (float)e[i].alpha / 31.0f, (int)KNIFE_NEAR_Z);
        }
    }
    float rgba[4];
    if (KnifeFight_Flash(rgba)) Re1DcScreenShadeRgb(0, 0, 320, 240, rgba, 570);
}

// The shadows and Yawn's pool. On the DS (0x20758d4) one model, a white disc
// 353 world units a side at factor 1 (19.63 of the DS's world, which is an
// 18th of these), tinted, stretched by the two factors of 4096 and laid
// where the body is: here twelve corners joined across in five quads.
static void knife_draw_shadows(void)
{
    static const signed char ring[12][2] = {
        { 88, 24 }, { 64, 64 }, { 24, 88 }, { -24, 88 }, { -64, 64 }, { -88, 24 },
        { -88, -24 }, { -64, -64 }, { -24, -88 }, { 24, -88 }, { 64, -64 }, { 88, -24 },
    };
    KnifeShadow s[16];
    const int n = KnifeFight_Shadows(s, 16);
    static VECTOR quads[16 * 5][4];
    static float rgba[16 * 5][4];
    int count = 0;
    for (int i = 0; i < n; i++) {
        const float w = (float)s[i].width / 4096.0f * 353.0f / 100.0f;
        const float d = (float)s[i].depth / 4096.0f * 353.0f / 100.0f;
        for (int q = 0; q < 5; q++) {
            const int c[4] = { q, q + 1, 10 - q, 11 - q };
            for (int k = 0; k < 4; k++) {
                quads[count][k].x = s[i].x + (int)(ring[c[k]][0] * w);
                quads[count][k].y = s[i].y;
                quads[count][k].z = s[i].z + (int)(ring[c[k]][1] * d);
                quads[count][k].pad = 0;
            }
            rgba[count][0] = (float)(s[i].colour & 31) / 31.0f;
            rgba[count][1] = (float)((s[i].colour >> 5) & 31) / 31.0f;
            rgba[count][2] = (float)((s[i].colour >> 10) & 31) / 31.0f;
            rgba[count][3] = (float)s[i].alpha / 31.0f;
            count++;
        }
    }
    if (count != 0) Re1DcWorldQuads(quads, rgba, count, (int)KNIFE_NEAR_Z);
}

static void knife_draw_trail(void)
{
    VECTOR quads[9][4];
    float rgba[9][4];
    int count = 0;
    const int n = KnifeFight_TrailQuads();
    for (int i = 0; i < n && count < 9; i++) {
        int c[12];
        if (!KnifeFight_TrailQuad(i, c, rgba[count], &rgba[count][3])) continue;
        for (int k = 0; k < 4; k++) {
            quads[count][k].x = c[k * 3];
            quads[count][k].y = c[k * 3 + 1];
            quads[count][k].z = c[k * 3 + 2];
            quads[count][k].pad = 0;
        }
        count++;
    }
    if (count != 0) Re1DcWorldQuads(quads, rgba, count, (int)KNIFE_NEAR_Z);
}

bool Knife_TakesPad(void)
{
    return g_knifeMode != 0 && s_started && s_phase != KNIFE_LEAVING;
}

// The window breaking as a dog or crow comes in (0x207e8f0, 0x207f8d8):
// RE1's own glass, sprites 0x15 and 0x21, which is why the fights' host room
// is one with that window (room 108).
void KnifeEffect_Glass(const int* body, int yaw)
{
    static const unsigned char types[8] = { 0x15, 0x15, 0x15, 0x15, 0x15, 0x21, 0x21, 0x15 };
    static MATRIX s_where[8];                   // each burst's own: the effects keep the pointer
    static int s_next = 0;
    MATRIX* m = &s_where[s_next];
    s_next = (s_next + 1) & 7;
    RotMatrixY(yaw, m);
    m->t[0] = body[0];
    m->t[1] = body[1];
    m->t[2] = body[2];
    VECTOR p;
    p.x = 0x5dc; p.y = -0xb00; p.z = 0; p.pad = 0;
    for (int i = 0; i < 8; i++) Effect_CreateBillboard(types[i], (unsigned char)i, 0, m, &p, 0);
}

void KnifeEffect_Blood(int row, const int* at)
{
    VECTOR p;
    p.x = at[0]; p.y = at[1]; p.z = at[2]; p.pad = 0;
    Effect_CreateBillboard(0, (unsigned char)row, 0, NULL, &p, 0);
}

// The quake's move of the picture (0x20b87d4's scroll), from the DS's 192
// lines to the 240 here; the display image's origin moves it down.
int Knife_PictureShift(void)
{
    if (!g_knifeMode || !s_started) return 0;
    return -(KnifeFight_Quake() * 5 / 4);
}

// The pause (0x2089e94): PAUSE and its two choices, the cursor's choice lit
// (blinking once chosen), the other dimmed.
static void knife_draw_pause(void)
{
    int cursor = 0;
    bool lit = true;
    if (!KnifeFight_Pause(&cursor, &lit)) return;
    knife_strip(0, 0, 320, 240, 110);
    knife_text("PAUSE", 138, 92, 9, KNIFE_WHITE);
    static const char* const lines[2] = { "RETURN TO GAME", "QUIT GAME" };
    for (int i = 0; i < 2; i++) {
        const int x = 160 - (int)strlen(lines[i]) * 9 / 2;
        if (cursor == i && lit) knife_text(lines[i], x, 118 + i * 20, 9, KNIFE_GOLD);
        else knife_text(lines[i], x, 118 + i * 20, 9, KNIFE_DIM);
    }
}

void Knife_Draw(void)
{
    if (!g_knifeMode || !s_started) return;
    knife_draw_shadows();
    knife_draw_fx();
    knife_draw_trail();
    if (s_phase != KNIFE_LEAVING) knife_draw_hud();
    knife_draw_pause();
    if (!s_cutLoaded) return;
    const int shift = Knife_PictureShift();
    for (int i = 0; i < s_cutCount; i++) {
        const KnifeCut& c = s_cuts[i];
        display_texture_rect_mask(KNIFE_CUT_SLOT, c.x, c.y + shift, c.w, c.h, c.u, c.v, c.uw, c.vh,
                                  (unsigned int)c.depth * 16 + 500);   // as every other mask's key
    }
}

#endif
