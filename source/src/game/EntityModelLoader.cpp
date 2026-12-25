// EntityModelLoader.cpp - Entity/player model and animation loading (decompiled)
#include "../Globals.h"
#include "../marni/MarniSystem.h"
#include "../marni/PSXTexture.h"
#include "FileLoader.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "../system/AssetPath.h"
#include "../platform/platform.h"
#ifdef RE1DC_VERBOSE_HUD
static unsigned int s_openingEmdLoads[6] = {};
static int s_openingEmdLoadCount = 0;
void OpeningEmdLoadsForDiagnostics(unsigned int* out) {
    if (out) for (int i = 0; i < 6; ++i) out[i] = s_openingEmdLoads[i];
}
#endif

// ============================================================================
// Extern data declarations (not yet extracted to Globals.h)
// ============================================================================
// g_entityModelBuffer / g_entityModelBuffer2 are declared in Globals.h as
// references into one contiguous 108544-byte region - see the note there.
extern DWORD g_animObjectBuffer[0x680];        // 0x00c133c0
extern DWORD DAT_004d2bd8;                     // 0x004d2bd8 - special model flag
extern DWORD DAT_004d2bf4;                     // 0x004d2bf4 - TMD processing flag
extern void SetAnimSlot(AnimSlot* slots, int slotPtr, int index);         // TmdAnimation.cpp
extern unsigned int* CreateAnimObject(int slotPtr, unsigned int* param2); // TmdAnimation.cpp
extern DWORD g_tmdAsyncData;                   // 0x008fc424 - TMD async data
extern DWORD DAT_004c1a2c;                     // 0x004c1a2c
extern DWORD DAT_00ae9f04;                     // 0x00ae9f04
extern BYTE  g_textureQueueData[40];           // 0x00d22740
extern DWORD g_animSlotIndex;                  // 0x008f8c78
extern DWORD g_textureBankRedirect[32];        // 0x00aae2b0
extern DWORD g_bCostumeVariant;                     // 0x004d6444

// Player/weapon angle globals
extern int g_weaponAngle_Special;              // 0x004c2028
extern int g_weaponAngle_PrimX;                // 0x004c202c
extern int g_weaponAngle_PrimY;                // 0x004c2030
extern int g_weaponAngle_PrimZ;                // 0x004c2034
extern int g_weaponAngle_Sec1X;                // 0x004c2038
extern int g_weaponAngle_Sec1Y;                // 0x004c203c
extern int g_weaponAngle_Sec1Z;                // 0x004c2040
extern int g_weaponAngle_Sec2X;                // 0x004c2044
extern int g_weaponAngle_Sec2Y;                // 0x004c2048
extern int g_weaponAngle_Sec2Z;                // 0x004c204c

extern DWORD g_scaDataTable[4];                // SCA collision data table

// Forward declarations for functions in other files
void InitPlayerEntity(void);
void Object_DeleteAll(int a);
void ComplexTmdObjectSetup(int* param_1);
unsigned int AsyncCreateTmdObject(unsigned int param1, unsigned int param2, unsigned int param3);
int __stdcall VideoDriver_ClearState348(void* obj, void* context);

// ============================================================================
// EMD model path table (0x004c1320)
// 1802 bytes total = 106 entries of 17 bytes, two 53-entry blocks
// (block 0 = Chris scenario, block 1 = Jill scenario).
// Indexed by: base + ((characterId & 1) * 0x35 + entity_id) * 0x11
//
// Each block is 4 player models + 22 enemy models + **10** filler entries +
// 17 character models. The filler run matters: an earlier revision had 9, which
// shifted every character model from index 35 up by one (entity id 37 - Jill -
// loaded Barry's em1022) and put the second block's base one entry early, so the
// Jill scenario was misaligned throughout. Verified against 0x004c1320: index 26
// through 35 are em100a, index 36 is em1020, index 53 is char10, index 79
// through 88 are em110a and index 89 is em1020.
// ============================================================================
static const char g_emdPathTable[106][17] = {
    //  Player
    "enemy/char10.emd", // chris
    "enemy/char11.emd", // jill
    "enemy/char12.emd", // barry
    "enemy/char13.emd", // rebecca
    // Enemies
    "enemy/em1000.emd", // zombie (white coat)
    "enemy/em1001.emd", // naked zombie
    "enemy/em1002.emd", // cerberus
    "enemy/em1003.emd", // Web spinner (big spider)
    "enemy/em1004.emd", // Black Tiger (giant spider)
    "enemy/em1005.emd", // crow
    "enemy/em1006.emd", // hunter
    "enemy/em1007.emd", // wasp
    "enemy/em1008.emd", // Plant 42
    "enemy/em1009.emd", // chimera
    "enemy/em100a.emd", // adder (regular size snake enemy)
    "enemy/em100b.emd", // neptune (zombie shark)
    "enemy/em100c.emd", // Tyrant
    "enemy/em100d.emd", // Yawn (Giant snake)
    "enemy/em100e.emd", // Plant 42 roots
    "enemy/em100f.emd", // Monster plant
    "enemy/em1010.emd", // Tyrant 2
    "enemy/em1011.emd", // Zombie (green coat)
    "enemy/em1012.emd", // Yawn (second encounter)
    "enemy/em1013.emd", // Spider web
    // NPCs
    "enemy/em1014.emd", // Chris's right arm (used for computer keyboard typing)
    "enemy/em1015.emd", // Chris's left arm (used for computer keyboard typing)
    "enemy/em100a.emd",
    "enemy/em100a.emd",
    "enemy/em100a.emd",
    "enemy/em100a.emd",
    "enemy/em100a.emd",
    "enemy/em100a.emd",
    "enemy/em100a.emd",
    "enemy/em100a.emd",
    "enemy/em100a.emd",
    "enemy/em100a.emd", // 10th filler - index 35
    "enemy/em1020.emd", // chris (regular model) - index 36
    "enemy/em1021.emd", // jill (regular model)
    "enemy/em1022.emd", // barry (regular model)
    "enemy/em1023.emd", // rebecca (regular model)
    "enemy/em1024.emd", // wesker (regular model)
    "enemy/em1025.emd", // Kenneth's corpse
    "enemy/em1026.emd", // Forest's corpse
    "enemy/em1027.emd", // Richard
    "enemy/em1028.emd", // Enrico
    "enemy/em1029.emd", // Kenneth's corpse, devoured state - ROOM1041 intro swaps
                        // slot 1 between ids 37/41/37 at the same X/Z; texture is
                        // em1025's face with extra gore (hanging eye)
    "enemy/em102a.emd", // Barry dying model (Lab exit cutscene)
    "enemy/em102b.emd", // Barry, cutscene anim variant (texture identical to em1022)
    "enemy/em102c.emd", // Rebecca, cutscene anim variant (texture identical to em1023)
    "enemy/em102d.emd", // Barry, cutscene anim variant (texture identical to em1022)
    "enemy/em102e.emd", // Wesker, cutscene anim variant (texture identical to em1024)
    "enemy/em1030.emd", // Chris, alternative outfit 1
    "enemy/em1032.emd", // Chris, alternative outfit 2

    // Jill offset
    "enemy/char10.emd",
    "enemy/char11.emd",
    "enemy/char12.emd",
    "enemy/char13.emd",
    "enemy/em1100.emd", // zombie (white coat)
    "enemy/em1101.emd",
    "enemy/em1102.emd",
    "enemy/em1103.emd",
    "enemy/em1104.emd",
    "enemy/em1105.emd",
    "enemy/em1106.emd",
    "enemy/em1107.emd",
    "enemy/em1108.emd",
    "enemy/em1109.emd",
    "enemy/em110a.emd",
    "enemy/em110b.emd",
    "enemy/em110c.emd",
    "enemy/em110d.emd",
    "enemy/em110e.emd",
    "enemy/em110f.emd",
    "enemy/em1110.emd",
    "enemy/em1111.emd",
    "enemy/em1112.emd",
    "enemy/em1113.emd",
    "enemy/em1114.emd",
    "enemy/em1115.emd",
    "enemy/em110a.emd",
    "enemy/em110a.emd",
    "enemy/em110a.emd",
    "enemy/em110a.emd",
    "enemy/em110a.emd",
    "enemy/em110a.emd",
    "enemy/em110a.emd",
    "enemy/em110a.emd",
    "enemy/em110a.emd",
    "enemy/em110a.emd", // 10th filler - index 88
    "enemy/em1020.emd", // index 89
    "enemy/em1021.emd",
    "enemy/em1022.emd",
    "enemy/em1023.emd",
    "enemy/em1024.emd",
    "enemy/em1025.emd",
    "enemy/em1026.emd",
    "enemy/em1027.emd",
    "enemy/em1028.emd",
    "enemy/em1029.emd",
    "enemy/em102a.emd",
    "enemy/em102b.emd",
    "enemy/em102c.emd",
    "enemy/em102d.emd",
    "enemy/em102e.emd",
    "enemy/em1031.emd", // Jill (alternative outfit 1)
    "enemy/em1033.emd", // Jill (alternative outfit 2)
};

// ============================================================================
// Weapon animation path table (0x004c1ca8)
// 0xe entries per character block, each entry is 0x10 (16) bytes
// Block 0: Chris, Block 1: Jill, Block 2: ?, Block 3: Rebecca
// Indexed by: base + (weapon_id + (characterId & 3) * 0xe) * 0x10
// ============================================================================
static const char g_weaponPathTable[][0xe][16] = {
    {   // Chris block (characterId & 3 == 0)
        "players/w00.emw",
        "players/w01.emw",
        "players/w02.emw",
        "players/w03.emw",
        "players/w04.emw",
        "players/w04.emw",
        "players/w05.emw",
        "players/w06.emw",
        "players/w06.emw",
        "players/w06.emw",
        "players/w07.emw",
        "players/w0b.emw",
        "players/w18.emw",
        "players/w08.emw",
    },
    {   // Jill block (characterId & 3 == 1)
        "players/w10.emw",
        "players/w11.emw",
        "players/w12.emw",
        "players/w13.emw",
        "players/w14.emw",
        "players/w14.emw",
        "players/w15.emw",
        "players/w16.emw",
        "players/w16.emw",
        "players/w16.emw",
        "players/w17.emw",
        "players/w1b.emw",
        "players/w18.emw",
        "players/w08.emw",
    },
    {   // characterId & 3 == 2 (unused in RE1)
        "players/w00.emw",
        "players/w01.emw",
        "players/w02.emw",
        "players/w03.emw",
        "players/w04.emw",
        "players/w04.emw",
        "players/w05.emw",
        "players/w06.emw",
        "players/w06.emw",
        "players/w06.emw",
        "players/w07.emw",
        "players/w0b.emw",
        "players/w18.emw",
        "players/w08.emw",
    },
    {   // Rebecca block (characterId & 3 == 3)
        "players/w30.emw",
        "players/w11.emw",
        "players/w32.emw",
        "players/w13.emw",
        "players/w14.emw",
        "players/w14.emw",
        "players/w15.emw",
        "players/w16.emw",
        "players/w16.emw",
        "players/w16.emw",
        "players/w17.emw",
        "players/w1b.emw",
        "players/w18.emw",
        "players/w08.emw",
    }
};

// TMD texture header struct — defined in TmdAnimation.cpp, declared here for extern visibility
#pragma pack(push, 1)
struct TmdTextureHeader {
    int   count;       short field_04;    short field_06;
    short field_08;    short field_0A;    int   dataPtr;
    short field_10;    short field_12;    short field_14;
    short field_16;    int   ptr_10;
};
#pragma pack(pop)

// ============================================================================
// TMD animation functions — defined in TmdAnimation.cpp
// ============================================================================
extern void ResolveAnimPointers(unsigned char* data);
extern void SetAnimSlot(AnimSlot* slots, int slotPtr, int index);
extern unsigned int FindMinClutDepth(AnimSlot* slot);
extern unsigned int* CreateAnimObject(int slotPtr, unsigned int* param2);
extern unsigned int ProcessTmdTextures(char param1, unsigned int* param2, int param3, int param4);
extern void ClearTmdProcessingFlag(void);
extern void SetSpriteBufferFlag(void);
extern unsigned char QueueTextureForProcessing(char param1, unsigned char param2);
extern void ParseTmdTextureHeader(void* data, TmdTextureHeader* header);
extern void TmdProcessingCallback(void);
extern void ProcessTmdAsync(unsigned int param1);

// ============================================================================
// FUN_00462790 (0x00462790) - Adjust weapon animation positions
// Bakes a fixed rotation into the three special-weapon aim motions (5 = aim
// neutral, 6 = aim down, 7 = aim up) of the freshly loaded w18/w08.EMW so the
// rocket launcher / machinegun arms line up with the weapon model.
// param1: 0 = w18 (rocket launcher, joints 10+11), 1 = w08 (MINIMI, one axis).
//
// EMW/EMR header (all u16): +0 armature offset, +2 FRAME DATA BASE, +4 joint
// count, +6 FRAME STRIDE. For every w*.EMW that is 100 / 176 / 15 / 104, so
// frame f lives at animBuffer + 104*f + 176 and the +0x42..+0x4c / +0x64
// writes below are joint angles inside that frame.
// ============================================================================
void AdjustWeaponAnimationPositions(int param1)
{
    unsigned int animBuffer = g_playerEntity.jointMoveData0;
    unsigned int animEnd = g_playerEntity.jointMoveData1;
    int local_8 = 5;

    do {
        unsigned int uVar5 = *(unsigned int*)(animEnd + local_8 * 4);
        unsigned int* puVar6 = (unsigned int*)((((int)uVar5 >> 16) & 0xFFFFFFFC) + animEnd);
        for (unsigned int count = uVar5 & 0xFFFF; count != 0; count--) {
            unsigned int uVar4 = *puVar6;
            puVar6++;
            // 0x004627db/0x004627e4: MOV EDX,[ECX+4] / SAR EDX,0x10 and
            // MOV EAX,[ECX] / SAR EAX,0x10 - the original loads the DWORDs at
            // +4 and +0 and keeps their HIGH halves, i.e. the u16 at +6 (frame
            // stride, 104) and the u16 at +2 (frame base, 176). Ghidra renders
            // those as "*(short *)(animBuffer + 2) >> 16", which as C is a
            // short promoted to int then shifted right 16 - always 0 - so every
            // frame collapsed onto offset 0 and the angles were added to the
            // EMR armature header instead of to the aim frames.
            int stride = (int)*(short*)(animBuffer + 6);
            int base   = (int)*(short*)(animBuffer + 2);
            int offset = (stride * (int)(uVar4 & 0xFFFF) + base) & 0xFFFFFFFC;
            if (param1 == 0) {
                short* psVar1;
                psVar1 = (short*)(animBuffer + offset + 0x42);
                *psVar1 = *psVar1 + (short)((g_weaponAngle_PrimX << 12) / 360);
                psVar1 = (short*)(animBuffer + offset + 0x44);
                *psVar1 = *psVar1 + (short)((g_weaponAngle_PrimY << 12) / 360);
                psVar1 = (short*)(animBuffer + offset + 0x46);
                *psVar1 = *psVar1 + (short)((g_weaponAngle_PrimZ << 12) / 360);
                if (local_8 == 6) {
                    psVar1 = (short*)(animBuffer + offset + 0x48);
                    *psVar1 = *psVar1 + (short)((g_weaponAngle_Sec2X << 12) / 360);
                    psVar1 = (short*)(animBuffer + offset + 0x4a);
                    *psVar1 = *psVar1 + (short)((g_weaponAngle_Sec2Y << 12) / 360);
                    psVar1 = (short*)(animBuffer + offset + 0x4c);
                    *psVar1 = *psVar1 + (short)((g_weaponAngle_Sec2Z << 12) / 360);
                } else {
                    psVar1 = (short*)(animBuffer + offset + 0x48);
                    *psVar1 = *psVar1 + (short)((g_weaponAngle_Sec1X << 12) / 360);
                    psVar1 = (short*)(animBuffer + offset + 0x4a);
                    *psVar1 = *psVar1 + (short)((g_weaponAngle_Sec1Y << 12) / 360);
                    psVar1 = (short*)(animBuffer + offset + 0x4c);
                    *psVar1 = *psVar1 + (short)((g_weaponAngle_Sec1Z << 12) / 360);
                }
            } else {
                short* psVar1 = (short*)(animBuffer + offset + 100);
                *psVar1 = *psVar1 + (short)((g_weaponAngle_Special << 12) / 360);
            }
        }
        local_8++;
    } while (local_8 < 8);
}

// ============================================================================
// FUN_0048bc60 (0x0048bc60) - Set joint count and joint structs pointer
// Reads the joint count from the animation header (+4 byte) and sets up
// the joints_structs pointer at the current g_loadDataDestPointer.
// ============================================================================
void Entity_SetJoints(Entity* em, unsigned int param2)
{
    unsigned char jointCount = *(unsigned char*)(em->animHeader + 4);
    em->jointCount = jointCount;
    em->jointsStructs = (JointStruct*)g_loadDataDestPointer;
    g_loadDataDestPointer = (void*)((unsigned int)g_loadDataDestPointer + (param2 & 0xFFFC) * jointCount);
}

// ============================================================================
// FUN_0048b6b0 (0x0048b6b0) - Initialize animation structure
// Resolves pointers in animation data and sets up initial animation state.
// ============================================================================
void InitAnimStructure(void* animHeaderValue)
{
    AnimDataHeader* header = (AnimDataHeader*)animHeaderValue;
    ResolveAnimPointers(&header->resolved);
    SetAnimSlot(header->slots, (int)&ENTITY->unk_0c, 0);
    *(DWORD*)&ENTITY->unk_10 = (DWORD)&ENTITY->scaMatrixData;
    ENTITY->blend_counter = 0;
}

// ============================================================================
// FUN_0048b9e0 (0x0048b9e0) - Set up joint structures
// Iterates through all joints and initializes them with animation data.
// Returns the next available pointer after animation object data.
// ============================================================================
unsigned int SetupJointStructures(unsigned int param1)
{
    unsigned char local_1 = 0;
    JointStruct* joint = ENTITY->jointsStructs;
    unsigned int uVar2 =     ENTITY->modelLoadBuffer;
    unsigned char jointCount = ENTITY->jointCount;

    if (jointCount == 0) {
        return param1;
    }

    do {
        SetAnimSlot((AnimSlot*)uVar2, (int)&joint->anim_field, local_1);
        joint->index = local_1;
        joint->flags = 3;
        joint->data_ptr = &joint->scale_flag;
        joint->field_1c = 0;
        joint->scale_flag = 1;
        joint->anim_object = 0;
        joint->field_02 = 0;
        joint->anim_field = 0;
        param1 = (unsigned int)CreateAnimObject((int)&joint->anim_field, (unsigned int*)param1);

        if (ENTITY->id == 0x29) {
            switch (local_1) {
                case 4:
                case 5:
                case 7:
                case 8:
                    joint->flags = 0;
                    break;
            }
        }

        joint++;
        local_1++;
    } while (local_1 < jointCount);

    return param1;
}

// ============================================================================
// FUN_0048bad0 (0x0048bad0) - Reset joint transforms to identity
// Sets all joint transforms to identity matrix and initial joint positions.
// ============================================================================
void ResetJointTransforms(void)
{
    unsigned char jointCount = ENTITY->jointCount;
    short* psVar2 = (short*)(ENTITY->animHeader + 8);
    JointStruct* joint = ENTITY->jointsStructs;

    ENTITY->lookAtJointIdx = 1;

    for (; jointCount != 0; jointCount--) {
        joint->transform = g_identityMatrixData;
        joint->transform.t[0] = (int)*psVar2;
        joint->transform.t[1] = (int)psVar2[1];
        joint->transform.t[2] = (int)psVar2[2];
        joint->rotation.x = 0;
        joint->rotation.y = 0;
        joint->rotation.z = 0;
        joint->rotDeltaX = 0;
        joint->rotDeltaY = 0;
        joint->rotDeltaZ = 0;
        psVar2 += 3;
        joint++;
    }
}

// ============================================================================
// InitScaMatrix (0x00483520) - Initialize SCA collision matrix data
// Sets up a 3x3 SCA collision response matrix with identity values.
// param1: owner pointer (set as back-reference at scaMatrixData->owner if non-zero)
// param2: destination ScaMatrixData buffer (scaMatrixData field of Entity/PlayerEntity)
// ============================================================================
void InitScaMatrix(int param1, ScaMatrixData* scaData)
{
    scaData->field_00 = 0;
    scaData->owner = (unsigned int)param1;
    if (param1 != 0) {
        *(unsigned int**)(param1 + 0x4c) = (unsigned int*)scaData;
    }
    scaData->field_4c = 0;

    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            unsigned short val = (unsigned short)(-(i == j) & 0x1000);
            scaData->localMatrix.m[i][j] = val;
            scaData->worldMatrix.m[i][j] = val;
        }
        scaData->localMatrix.t[i] = 0;
        scaData->worldMatrix.t[i] = 0;
    }
}

// ============================================================================
// Extra costumes - port addition, no original address.
//
// The original has two alternate outfits per character, reached through
// MSF2_COSTUME_VARIANT and g_bCostumeVariant below. An extra costume is a
// folder on the disc, costume/<folder>/, holding replacement character models
// under the file names of the models they stand in for: char10/char11/char13
// for the playable Chris, Jill and Rebecca, and em1020/em1021/em1023/em102c
// for the same three as the partner the other scenario meets. A folder holds
// whichever of those its costume has; the rest keep the game's own file, so a
// costume made for one character leaves the others alone. Each character has
// its own choice (g_costumeChoice).
//
// The models are ordinary EMDs that keep the standard animation frames and
// use the character's weapon files, as the original's alternate outfits do -
// unless the folder has its own (w00.emw ...): a weapon file is the hand and
// gun mesh, textured from the character's sheet, so a costume whose sheet is
// laid out differently brings weapon meshes that match it
// (ExtraCostumeWeapon). The Deadly Silence outfits are made that way by
// dreamcast/tools/ds/costume.py from the owner's cartridge.
// The Director's Cut set comes from that release's disc, where the playable
// ones are named EM1032/EM1033 - on PC those are different costumes, which is
// why none of these can simply sit in enemy/. The others are community
// models; dreamcast/CREDITS.md names their authors.
// ============================================================================
struct ExtraCostume {
    const char* folder;
    const char* name;      // as the debug menu shows it
};
static const ExtraCostume s_extraCostumes[] = {
    { "dc",       "DIRECTORS CUT" },    // 1: Chris, Jill, Rebecca and partners
    { "saturn",   "SATURN" },           // 2: Chris
    { "hunk",     "HUNK" },             // 3: Chris
    { "re3",      "RE THREE" },         // 4: Jill (the menu font has no digits)
    { "regina",   "REGINA" },           // 5: Jill
    { "alice",    "ALICE" },            // 6: Jill (the owner's red dress, which bends with her legs: DressDeform.cpp; was Lady Hunk)
    { "dsninja",  "DS NINJA" },         // 7: Chris and partner, own weapon models
    { "dspolice", "DS POLICE" },        // 8: Jill and partner, own weapon models
    { "dscheer",  "DS CHEERLEADER" },   // 9: Rebecca and partner, own weapon models
    // The PC game's own alternate outfits (enemy/em1030..em1033), copied into
    // folders by make_extras_assets.py so they are chosen like the rest
    // rather than through the closet's in-game flags (MSF2_COSTUME_VARIANT).
    { "closet",   "CLOSET ONE" },       // 10: Chris (em1030), Jill (em1031)
    { "closet2",  "CLOSET TWO" },       // 11: Chris (em1032), Jill (em1033)
    // Folders for the owner's own models (dreamcast/tools/model/emdtool.py,
    // dreamcast/MODELS.md): whatever of the files below a folder has, it
    // dresses; an empty one is not offered.
    { "custom1",  "CUSTOM ONE" },       // 12
    { "custom2",  "CUSTOM TWO" },       // 13
    { "custom3",  "CUSTOM THREE" },     // 14
    { "custom4",  "CUSTOM FOUR" },      // 15
    // The owner's own outfits, made in Blender (2026-10-22). After the
    // custom folders so the settings file's earlier numbers stay as they were.
    { "nurse",    "NURSE" },            // 16: Rebecca and partner
    { "zero",     "ZERO" },             // 17: Rebecca and partner (Resident Evil 0)
    { "agent",    "AGENT" },            // 18: Barry (partner model em1022)
    // Extreme Battle's Wesker: Chris's moves on Wesker's body
    // (model/make_extreme_people.py), worn only for a run as him - not
    // offered as a costume (ExtraCostume_Covers).
    { "xwesker",  "WESKER" },           // 19: Chris
    // The trial edition's (15 Jan 1996) grey dress, enemy/em102e.emd on that
    // disc, finished by the owner in Blender (2026-11-06). After WESKER so
    // the settings file's earlier numbers stay as they were.
    { "cocktail", "COCKTAIL" },         // 20: Jill
    // REBIRTH MODE's Chris and Jill: Deadly Silence's own models and weapons
    // (dreamcast/tools/ds/rebirth_players.py), worn in Rebirth by whoever
    // has no costume chosen - not offered as a costume.
    { "rebirth",  "REBIRTH" },          // 21: Chris, Jill, Rebecca and their partner models
    { "rbcloset", "REBIRTH CLOSET" },   // 22: the DS's CLOSET ONE (Chris em3000, Jill em3100)
};
#define COSTUME_XWESKER 19
#define COSTUME_REBIRTH 21
#define COSTUME_RBCLOSET 22
#define EXTRA_COSTUME_COUNT ((int)(sizeof(s_extraCostumes) / sizeof(s_extraCostumes[0])))

// The models a costume may replace, and whose each one is (index into
// g_costumeChoice: 0 Chris, 1 Jill, 2 Rebecca, 3 Barry). The first three are
// the playable models, in character order; Barry is never played, so his
// costumes dress his partner model, em1022.
#define COSTUME_MODEL_COUNT 8
static const char* const s_costumeModelFiles[COSTUME_MODEL_COUNT] = {
    "char10.emd", "char11.emd", "char13.emd",
    "em1020.emd", "em1021.emd", "em1023.emd", "em102c.emd",
    "em1022.emd",
};
static const unsigned char s_costumeModelCharacter[COSTUME_MODEL_COUNT] = {
    0, 1, 2, 0, 1, 2, 2, 3,
};
#define COSTUME_BARRY_MODEL 7

// The costume `character` wears now (0 the game's own): their choice - but
// in Extreme Battle a run as Wesker dresses Chris as him, whatever Chris's
// own choice, which stays as it was.
static int costume_of(int character)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    if (character == 0 && g_extremeBattle != 0 && g_extremePick == 4) return COSTUME_XWESKER;
    // REBIRTH MODE dresses everyone as Deadly Silence does: a DS outfit
    // chosen stays (Chris's DS NINJA 7, Jill's DS POLICE 8, Rebecca's DS
    // CHEERLEADER 9), CLOSET ONE (10) is the DS's own version of it, and
    // anything else is the DS's default (owner, 2026-11-06).
    if (character <= 2 && Rebirth_Active()) {
        const int chosen = g_costumeChoice[character];
        if (chosen == 7 + character) return chosen;
        if (chosen == 10 && character <= 1) return COSTUME_RBCLOSET;
        return COSTUME_REBIRTH;
    }
#endif
    return g_costumeChoice[character];
}

// Which of those files each costume's folder has. Looked up once per
// costume, so a room that loads several models does not go back to the disc
// directory for each; LoadFile retries and reports an error for a file that
// is not there, which is why this asks first.
static unsigned char s_costumeProbed[EXTRA_COSTUME_COUNT];
static unsigned char s_costumeHasFile[EXTRA_COSTUME_COUNT][COSTUME_MODEL_COUNT];

static void ExtraCostumePath(char* out, int costume, int model)
{
    sprintf(out, "%scostume/%s/%s", GAME_DATA_ROOT,
            s_extraCostumes[costume - 1].folder, s_costumeModelFiles[model]);
}

static bool ExtraCostumeFileExists(const char* path)
{
    char resolved[260];
    char normalized[260];
    const char* filePath = ResolveAssetRoot(path, resolved, sizeof(resolved));
    filePath = plat_normalize_path(filePath, normalized, sizeof(normalized));
    FILE* file = fopen(filePath, "rb");
    if (file != NULL) fclose(file);
    return file != NULL;
}

static void ExtraCostumeProbe(int costume)
{
    if (s_costumeProbed[costume - 1] != 0) return;
    for (int model = 0; model < COSTUME_MODEL_COUNT; model++) {
        char path[260];
        ExtraCostumePath(path, costume, model);
        s_costumeHasFile[costume - 1][model] = ExtraCostumeFileExists(path);
    }
    s_costumeProbed[costume - 1] = 1;
}

int ExtraCostume_Count(void)
{
    return EXTRA_COSTUME_COUNT;
}

const char* ExtraCostume_Name(int costume)
{
    if (costume < 1 || costume > EXTRA_COSTUME_COUNT) return "GAME DEFAULT";
    return s_extraCostumes[costume - 1].name;
}

// Does the costume have a playable model for this character (Barry: his
// partner model)?
int ExtraCostume_Covers(int costume, int character)
{
    if (costume < 1 || costume > EXTRA_COSTUME_COUNT) return 0;
    if (character < 0 || character >= COSTUME_CHARACTERS) return 0;
    if (costume == COSTUME_XWESKER) return 0;          // Extreme Battle's own, not a costume to choose
    if (costume == COSTUME_REBIRTH || costume == COSTUME_RBCLOSET) return 0;   // REBIRTH MODE's own
    ExtraCostumeProbe(costume);
    return s_costumeHasFile[costume - 1][(character == 3) ? COSTUME_BARRY_MODEL : character];
}

// Give `character` a costume (0 = the game's own). Each character's choice
// is their own: a costume that also has models for the others (the
// Director's Cut, the closet outfits) dresses only the one it was chosen for.
void ExtraCostume_Select(int character, int costume)
{
    if (character < 0 || character >= COSTUME_CHARACTERS) return;
    if (costume < 0 || costume > EXTRA_COSTUME_COUNT) costume = 0;
    g_costumeChoice[character] = (unsigned char)costume;
    g_playerCostumeReload = 1;
}

// If its character's costume replaces the model `tablePath` names (an entry
// of g_emdPathTable, "enemy/<file>"), write its path to `out` and return true.
static bool ExtraCostumeReplaces(const char* tablePath, char* out)
{
    const char* file = strrchr(tablePath, '/');
    file = (file != NULL) ? file + 1 : tablePath;
    for (int model = 0; model < COSTUME_MODEL_COUNT; model++) {
        if (strcmp(file, s_costumeModelFiles[model]) != 0) continue;
        const int costume = costume_of(s_costumeModelCharacter[model]);
        if (costume < 1 || costume > EXTRA_COSTUME_COUNT) return false;
        ExtraCostumeProbe(costume);
        if (s_costumeHasFile[costume - 1][model] == 0) return false;
        ExtraCostumePath(out, costume, model);
        return true;
    }
    return false;
}

// If the player's costume has its own copy of the weapon file `tablePath`
// names (an entry of g_weaponPathTable, "players/<file>"), write its path to
// `out` and return true. `block` is the table's character block
// (g_playerEntity.id & 3: Chris, Jill, unused, Rebecca).
static unsigned char s_costumeWeaponKnown[EXTRA_COSTUME_COUNT][4][0xe];    // 0 not asked, 1 no, 2 yes
static bool ExtraCostumeWeapon(int block, int weapon, const char* tablePath, char* out)
{
    // Block 2 is Barry's (g_costumeChoice[3]), Rebecca's is block 3.
    const int character = (block == 3) ? 2 : (block == 2) ? 3 : block;
    if (character < 0 || character >= COSTUME_CHARACTERS || weapon < 0 || weapon >= 0xe) return false;
    const int costume = costume_of(character);
    if (costume < 1 || costume > EXTRA_COSTUME_COUNT) return false;
    const char* file = strrchr(tablePath, '/');
    file = (file != NULL) ? file + 1 : tablePath;
    sprintf(out, "%scostume/%s/%s", GAME_DATA_ROOT, s_extraCostumes[costume - 1].folder, file);
    unsigned char& known = s_costumeWeaponKnown[costume - 1][block][weapon];
    if (known == 0) known = ExtraCostumeFileExists(out) ? 2 : 1;
    return known == 2;
}

#ifdef RE1DC_DIRECT_OPENING_TEST
// If the player's costume folder has `file` (DressDeform.cpp's dress.dat),
// write its path to `out` and return true.
bool Re1DcCostumePlayerFile(const char* file, char* out)
{
    const int block = g_playerEntity.id & 3;
    const int character = (block == 3) ? 2 : (block == 2) ? 3 : block;
    if (character < 0 || character >= COSTUME_CHARACTERS) return false;
    const int costume = costume_of(character);
    if (costume < 1 || costume > EXTRA_COSTUME_COUNT) return false;
    sprintf(out, "%scostume/%s/%s", GAME_DATA_ROOT, s_extraCostumes[costume - 1].folder, file);
    return ExtraCostumeFileExists(out);
}
#endif

#ifdef RE1DC_DIRECT_OPENING_TEST
// ============================================================================
// Weapon sheets - port addition, no original address.
//
// A weapon file is the hand and the gun in one mesh, textured from the
// character's sheet, so a costume painted differently gave its weapons
// whatever it has in those places - and the game's own outfits do the same
// with a weapon painted for another character's sheet (Chris's Ingram,
// Jill's MINIMI, the weapons Rebecca borrows from Jill).
// dreamcast/tools/make_weapon_sheets.py makes each character a weapon
// sheet, players/char10w.tim (Chris), char11w.tim (Jill) and char13w.tim
// (Rebecca), and each costume its own under the same name in its folder:
// page 0 the guns, in the colours of the sheet each was painted for; page 1
// the hands, in the costume's skin or gloves, at the places the weapons'
// hand pixels have on page 0.
//
// The sheet is the player's second texture page, beside the body's in bank
// 0x16 (TmdProcessingCallback stores it; ObjectCleanupCallback keeps it),
// its palettes two CLUT rows past the body's. A weapon then takes its
// texture page and rows from that offset (ProcessTmdTextures with page 9,
// not 7), so CreateTmdObjectInternal binds it to the weapon sheet, and its
// hand piece is moved to page 1 and the second palette (WeaponHandToSheet).
// Where the tool had to move a weapon's pixels on a character's sheet (two
// weapons painted for different sheets wanting the same place), it writes
// that character's copy of the weapon file, players/w08j.emw and the like,
// which is read in place of the shared one. A costume's own weapon files
// (the Deadly Silence and Saturn outfits) are made for its body's sheet and
// keep it. With no sheet on the disc, or under the original's own closet
// outfits, everything is as the original has it.
// ============================================================================
#define WEAPON_SHEET_BYTES 66592    // a 256x256 8-bit TIM with two 256-colour palettes
#define WEAPON_SHEET_BANKS 32       // g_objectCountArray's banks
static const char* const s_weaponSheetFiles[4] = { "char10w.tim", "char11w.tim", "char12w.tim", "char13w.tim" };
static const char s_weaponCopyLetter[4] = { 'c', 'j', 'b', 'r' };
static unsigned char s_weaponSheetKnown[EXTRA_COSTUME_COUNT + 1][4];   // 0 not asked, 1 no, 2 yes
static void* s_weaponSheetPending = NULL;   // read, waiting for TmdProcessingCallback
static int s_weaponSheetPendingBank = -1;   // the texture bank it was read for
static unsigned char s_weaponSheetLoaded[WEAPON_SHEET_BANKS];   // the bank's next page holds one

// The weapon sheet for character block `block` (0 Chris, 1 Jill, 2 Barry,
// 3 Rebecca) drawn in costume `costume` (0 the game's own): the costume's if
// its folder has one, else the character's.
static bool WeaponSheetPath(int block, int costume, char* out)
{
    if (block < 0 || block > 3 || s_weaponSheetFiles[block] == NULL) return false;
    if (costume >= 1 && costume <= EXTRA_COSTUME_COUNT) {
        sprintf(out, "%scostume/%s/%s", GAME_DATA_ROOT, s_extraCostumes[costume - 1].folder,
                s_weaponSheetFiles[block]);
        unsigned char& known = s_weaponSheetKnown[costume][block];
        if (known == 0) known = ExtraCostumeFileExists(out) ? 2 : 1;
        if (known == 2) return true;
    }
    sprintf(out, "%splayers/%s", GAME_DATA_ROOT, s_weaponSheetFiles[block]);
    unsigned char& known = s_weaponSheetKnown[0][block];
    if (known == 0) known = ExtraCostumeFileExists(out) ? 2 : 1;
    return known == 2;
}

// Read the weapon sheet for a character model LoadEntityEMD is loading into
// texture bank `bank`, to be stored beside its texture when that is
// (Re1DcTakeWeaponSheet). `costume` is the costume whose model is being
// loaded, 0 for the game's own; `block` -1 for a model with no sheet.
static void WeaponSheetPrepare(int block, int costume, int bank)
{
    free(s_weaponSheetPending);
    s_weaponSheetPending = NULL;
    s_weaponSheetPendingBank = -1;
    char path[260];
    if (block < 0 || !WeaponSheetPath(block, costume, path)) return;
    char resolved[260];
    char normalized[260];
    const char* filePath = ResolveAssetRoot(path, resolved, sizeof(resolved));
    filePath = plat_normalize_path(filePath, normalized, sizeof(normalized));
    unsigned char* buffer = (unsigned char*)malloc(WEAPON_SHEET_BYTES);
    if (buffer == NULL) return;
    const size_t size = plat_file_read_into(filePath, buffer, WEAPON_SHEET_BYTES);
    if (size != WEAPON_SHEET_BYTES || *(unsigned int*)buffer != 0x10 || (buffer[4] & 8) == 0) {
        free(buffer);
        return;
    }
    s_weaponSheetPending = buffer;
    s_weaponSheetPendingBank = bank;
}

// The weapon sheet read for the model whose texture is being stored in
// `bank`, if any; the caller frees it once stored.
void* Re1DcTakeWeaponSheet(int bank)
{
    if (s_weaponSheetPending == NULL || s_weaponSheetPendingBank != bank) return NULL;
    void* sheet = s_weaponSheetPending;
    s_weaponSheetPending = NULL;
    s_weaponSheetPendingBank = -1;
    return sheet;
}

void Re1DcSetWeaponSheetLoaded(int bank, int loaded)
{
    if (bank >= 0 && bank < WEAPON_SHEET_BANKS) s_weaponSheetLoaded[bank] = (unsigned char)loaded;
}

int g_Re1DcWeskerChrisSheet = 0;   // see LoadEntityEMD: set by Extras.cpp's select

int Re1DcWeaponSheetLoaded(int bank)
{
    return bank >= 0 && bank < WEAPON_SHEET_BANKS && s_weaponSheetLoaded[bank] != 0;
}

// Texture pages the player's bank holds: the body's, and the weapon sheet.
int Re1DcPlayerTexturePages(void)
{
    return s_weaponSheetLoaded[0x16] ? 2 : 1;
}

// The character's own copy of the weapon file `tablePath` names, if the tool
// made one (players/w08j.emw for players/w08.emw, players/ws232r.tmd for
// players/ws232.tmd). Remembers which copies the disc has.
#define WEAPON_COPY_PATHS 48
static char s_weaponCopyAsked[WEAPON_COPY_PATHS][20];
static unsigned char s_weaponCopyHas[WEAPON_COPY_PATHS];
static int s_weaponCopyCount = 0;
// Whether a costume folder has the weapon copy at `path` (asked once each).
#define COSTUME_COPY_PATHS 32
static char s_costumeCopyAsked[COSTUME_COPY_PATHS][64];
static unsigned char s_costumeCopyHas[COSTUME_COPY_PATHS];
static int s_costumeCopyCount = 0;
static bool weapon_copy_known(const char* path)
{
    const char* key = path + strlen(GAME_DATA_ROOT);
    if (strlen(key) >= sizeof(s_costumeCopyAsked[0])) return false;
    for (int i = 0; i < s_costumeCopyCount; i++) {
        if (strcmp(s_costumeCopyAsked[i], key) == 0) return s_costumeCopyHas[i] != 0;
    }
    const bool has = ExtraCostumeFileExists(path);
    if (s_costumeCopyCount < COSTUME_COPY_PATHS) {
        strcpy(s_costumeCopyAsked[s_costumeCopyCount], key);
        s_costumeCopyHas[s_costumeCopyCount++] = has ? 1 : 0;
    }
    return has;
}
bool Re1DcWeaponCopyPath(int block, const char* tablePath, char* out)
{
    if (block < 0 || block > 3 || s_weaponCopyLetter[block] == 0) return false;
    const char* dot = strrchr(tablePath, '.');
    if (dot == NULL || dot - tablePath > 15) return false;
    char copy[20];
    sprintf(copy, "%.*s%c%s", (int)(dot - tablePath), tablePath, s_weaponCopyLetter[block], dot);
    // The player's costume's own copy first: a costume on another body has
    // Chris's copies fitted to its skeleton in its folder (make_weapon_sheets
    // .py, FIT_FOLDERS - Extreme Battle's Wesker).
    {
        const int character = (block == 3) ? 2 : (block == 2) ? 3 : block;
        const int costume = costume_of(character);
        if (costume >= 1 && costume <= EXTRA_COSTUME_COUNT) {
            const char* name = strrchr(copy, '/');
            name = (name != NULL) ? name + 1 : copy;
            sprintf(out, "%scostume/%s/%s", GAME_DATA_ROOT, s_extraCostumes[costume - 1].folder, name);
            if (weapon_copy_known(out)) return true;
        }
    }
    sprintf(out, "%s%s", GAME_DATA_ROOT, copy);
    for (int i = 0; i < s_weaponCopyCount; i++) {
        if (strcmp(s_weaponCopyAsked[i], copy) == 0) return s_weaponCopyHas[i] != 0;
    }
    const bool has = ExtraCostumeFileExists(out);
    if (s_weaponCopyCount < WEAPON_COPY_PATHS) {
        strcpy(s_weaponCopyAsked[s_weaponCopyCount], copy);
        s_weaponCopyHas[s_weaponCopyCount++] = has ? 1 : 0;
    }
    return has;
}

// Move a weapon mesh's hand to the weapon sheet's second page and palette.
// `mesh` is the weapon's mesh header after ProcessTmdTextures has added the
// character's texture bank `bank` and the weapon sheet's CLUT rows. The hand is the
// largest piece of the mesh - the textured triangles joined by shared
// vertices (the first, on a tie) - as make_weapon_sheets.py decides it.
#define WEAPON_HAND_MAX_PRIMS 256
#define WEAPON_HAND_MAX_VERTS 1024
void Re1DcWeaponHandToSheet(unsigned int* mesh, int bank)
{
    if (mesh[2] == 0) return;
    const unsigned int* object = mesh + 3;
    unsigned int* prims = (unsigned int*)object[4];
    const unsigned int primCount = object[5];
    const unsigned int vertCount = object[1];
    if (primCount == 0 || primCount > WEAPON_HAND_MAX_PRIMS || vertCount > WEAPON_HAND_MAX_VERTS) return;

    unsigned int* packet[WEAPON_HAND_MAX_PRIMS];
    unsigned short parent[WEAPON_HAND_MAX_PRIMS];
    unsigned short owner[WEAPON_HAND_MAX_VERTS];
    memset(owner, 0xFF, sizeof(owner));
    unsigned int* p = prims;
    for (unsigned int i = 0; i < primCount; i++) {
        packet[i] = p;
        parent[i] = (unsigned short)i;
        p += ((*p >> 8) & 0xFF) + 1;
    }
    for (unsigned int i = 0; i < primCount; i++) {
        if (packet[i][0] != 0x34000609u) continue;
        const unsigned char* bytes = (const unsigned char*)packet[i];
        for (int k = 0; k < 3; k++) {
            const unsigned int v = (unsigned int)(bytes[18 + k * 4] | (bytes[19 + k * 4] << 8));
            if (v >= vertCount) continue;
            if (owner[v] == 0xFFFF) {
                owner[v] = (unsigned short)i;
                continue;
            }
            unsigned int a = i, b = owner[v];
            while (parent[a] != a) a = parent[a];
            while (parent[b] != b) b = parent[b];
            if (a != b) {
                if (a < b) parent[b] = (unsigned short)a;
                else parent[a] = (unsigned short)b;
            }
        }
    }
    unsigned short size[WEAPON_HAND_MAX_PRIMS];
    memset(size, 0, sizeof(size));
    for (unsigned int i = 0; i < primCount; i++) {
        if (packet[i][0] != 0x34000609u) continue;
        unsigned int r = i;
        while (parent[r] != r) r = parent[r];
        parent[i] = (unsigned short)r;      // each piece is named by its first triangle
        ++size[r];
    }
    unsigned int best = WEAPON_HAND_MAX_PRIMS;
    for (unsigned int i = 0; i < primCount; i++) {
        if (size[i] != 0 && (best == WEAPON_HAND_MAX_PRIMS || size[i] > size[best])) best = i;
    }
    if (best == WEAPON_HAND_MAX_PRIMS) return;
    for (unsigned int i = 0; i < primCount; i++) {
        if (packet[i][0] != 0x34000609u || parent[i] != best) continue;
        // Page 0 of the bank only: the texture page is the file's plus the bank.
        const unsigned int tsb = packet[i][2] >> 16;
        if (((tsb - (unsigned int)bank) & 0x1F) != 0) continue;
        packet[i][1] += 0x40u << 16;    // the next CLUT row
        packet[i][2] += 1u << 16;       // the next texture page
    }
}
#endif

// ============================================================================
// The Tick - port addition, no original address.
//
// The Saturn release puts Ticks where the other versions have Hunters in the
// underground: the Hunter's skeleton, animations and behaviour under a
// different body. dreamcast/tools/saturn/convert.py makes a PC-format model
// of one from the owner's Saturn disc, enemy/em1016.emd (em1116.emd for the
// Jill scenario's table), and when the disc has it each Hunter in the
// underground may be a Tick instead.
//
// Which ones is settled once a playthrough by g_BioCard.enemyRoll, a byte
// that is padding in the original save: one roll in five makes them all
// Hunters, one in five all Ticks, and the rest decide each enemy by its
// room and its place in the room's enemy list - so a given Hunter is the
// same creature every time its room is entered, and after a save and load.
// The mansion's Hunters are never changed.
// ============================================================================
#define ENEMY_ID_HUNTER 6
static signed char   s_tickOnDisc = -1;
static unsigned char s_tickRequest = 0;

int EnemyVariant_Tick(const Entity* enemy, int index)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    if (enemy->id != ENEMY_ID_HUNTER || g_stageId != STAGE_COURTYARD) return 0;
    if ((g_main_state_flags2 & MSF2_ATTRACT_DEMO) != 0) return 0;
    if (s_tickOnDisc < 0) {
        char path[260];
        sprintf(path, "%senemy/em1%c16.emd", GAME_DATA_ROOT, (g_playerEntity.id & 1) ? '1' : '0');
        char resolved[260];
        char normalized[260];
        const char* filePath = ResolveAssetRoot(path, resolved, sizeof(resolved));
        filePath = plat_normalize_path(filePath, normalized, sizeof(normalized));
        FILE* file = fopen(filePath, "rb");
        s_tickOnDisc = (file != NULL) ? 1 : 0;
        if (file != NULL) fclose(file);
    }
    if (s_tickOnDisc == 0) return 0;
    // The game's ENEMY VARIETY option (GameOptions.cpp): off, every one, or
    // the playthrough's roll below.
    if (g_gameOptions.enemyVariety == 0) return 0;
    if (g_gameOptions.enemyVariety == 2) return 1;
    if (g_BioCard.enemyRoll == 0) {
        // Not from rand(): the game's own sequence must not be disturbed.
        g_BioCard.enemyRoll = (unsigned char)(1 + (plat_time_ms() * 2654435761u >> 16) % 255);
    }
    const unsigned int roll = g_BioCard.enemyRoll;
    if (roll % 5 == 0) return 0;
    if (roll % 5 == 1) return 1;
    unsigned int mix = roll * 2654435761u + (unsigned int)g_roomId * 40503u + (unsigned int)index * 9973u;
    mix ^= mix >> 15;
    mix *= 2246822519u;
    mix ^= mix >> 13;
    return (int)(mix & 1);
#else
    (void)enemy;
    (void)index;
    return 0;
#endif
}

// Port addition: the female zombie - the user's own model, made with the
// Blender add-on as a zombie (its skeleton, moves and ways), kept on the disc
// as RE1DC_FEMALE_ZOMBIE_FILE. She is one placed enemy, not a stand-in: the
// laboratory's visual data room (B2, the slide room, stage 5 room 4), where
// the original has none, gets her as a white-coat zombie in enemy slot 0
// (Re1DcPlaceTechnician, after the room's own script). Her killed flag is
// enemy flag RE1DC_TECHNICIAN_FLAG (240): no enemy of the PC or Arrange rooms
// uses it and no room script tests it, so once killed she stays dead.
// Never in the Battle Game, the attract demo, or without her file.
static signed char s_femaleOnDisc = -1;

static bool FemaleOnDisc(void)
{
    if (s_femaleOnDisc < 0) {
        char path[260];
        sprintf(path, "%s%s", GAME_DATA_ROOT, RE1DC_FEMALE_ZOMBIE_FILE);
        char resolved[260];
        char normalized[260];
        const char* filePath = ResolveAssetRoot(path, resolved, sizeof(resolved));
        filePath = plat_normalize_path(filePath, normalized, sizeof(normalized));
        FILE* file = fopen(filePath, "rb");
        s_femaleOnDisc = (file != NULL) ? 1 : 0;
        if (file != NULL) fclose(file);
    }
    return s_femaleOnDisc != 0;
}

// Her room in play (whether or not she is still alive).
bool Re1DcTechnicianRoom(void)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    return g_stageId == STAGE_LABORATORY && g_roomId == ROOM_VISUAL_DATA_ROOM && !g_battleMode;
#else
    return false;
#endif
}

// The slide projector is showing in her room: the room script raises the
// interactive-screen flag for it and lab_slides_finish (LabSlides.cpp) clears
// it. (g_labSlidesFuncIndex is no good for this: the finish leaves it at 2
// until the next screen opens.) While it shows she is neither updated nor
// drawn (GameLoop.cpp), and she carries on the moment the player is back.
bool Re1DcSlidesShowing(void)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    return Re1DcTechnicianRoom() &&
           Flg_ck((int)g_ScenarioFlags, SCENARIO_FLAG_INTERACTIVE_SCREEN) != 0;
#else
    return false;
#endif
}

// A room script has the player (the vent's switch: the wall turning to show
// the power room key's place). Enemies freeze for a message box by
// themselves (zombie_update tests g_message_flags 0x04), but not for a
// scripted scene, and this room had none to freeze: its scripts clear
// g_message_flags 0x100, the player's "in control" bit, for the scene and set
// it again at the end. She waits, still drawn, until then.
bool Re1DcTechnicianHeld(void)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    return Re1DcTechnicianRoom() && (g_message_flags & 0x100) == 0;
#else
    return false;
#endif
}

// Her room's walking zones. The original room has no enemy and one small
// zone by the screen, so a zombie there walked straight at the player and
// stalled against the table. Four zones in a ring round the table and its
// chairs (from the room's collision boxes: table x 5490-8820 z 5364-11862,
// chairs out to x 5202 and 9144) let zone_path_find (0x0045f970) lead her
// round either end: 0 the screen end, 1 the right aisle, 2 the door end,
// 3 the left aisle; each record {x1, z1, x2, z2, unused, neighbour bits}.
// The shared-edge midpoints the walk heads for - (3735,5364), (10494,5364),
// (10719,11862), (3735,11862) - are clear of the pillar, the stand by the
// left wall and the chairs.
alignas(4) static unsigned short s_technicianZones[1 + 4 * 6] = {
    4,                                              // count (low byte), pad
    0,     0,     11844, 5364,  0, 0x0A,            // 0: screen end  -> 1, 3
    9144,  5364,  12294, 11862, 0, 0x05,            // 1: right aisle -> 0, 2
    0,     11862, 12294, 16000, 0, 0x0A,            // 2: door end    -> 1, 3
    2268,  5364,  5202,  11862, 0, 0x05,            // 3: left aisle  -> 0, 2
};

void Re1DcTechnicianZones(void)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    if (Re1DcTechnicianRoom() && FemaleOnDisc() && g_RdtPointer != NULL) {
        g_RdtPointer->walk_zones = (unsigned char*)s_technicianZones;
    }
#endif
}

// Whether the room being set up is hers and she is still to be met.
bool Re1DcTechnicianHere(void)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    if (g_stageId != STAGE_LABORATORY || g_roomId != ROOM_VISUAL_DATA_ROOM) return false;
    if (g_battleMode) return false;
    if ((g_main_state_flags2 & MSF2_ATTRACT_DEMO) != 0) return false;
    if (Flg_ck((int)g_EnemiesFlags, RE1DC_TECHNICIAN_FLAG) != 0) return false;
    return FemaleOnDisc();
#else
    return false;
#endif
}

// Puts her in the room as the room script's enemy_set (opcode 0x1B) would:
// a white-coat zombie (id 0) with the laboratory zombies' behaviour (4) and
// two collision boxes, as room 503's, on the floor between the door and the
// screen. Called by room_set after the room's init script.
void Re1DcPlaceTechnician(void)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    if (!Re1DcTechnicianHere()) return;
    if ((g_EnemiesList[0].status_flags & 1) != 0) return;     // the slot is taken
    static unsigned char set[0x16];
    memset(set, 0, sizeof(set));
    set[0] = 0x1B;
    set[1] = 0x00;                        // white-coat zombie
    set[2] = 0x04;                        // behaviour, as the lab's zombies
    set[3] = RE1DC_TECHNICIAN_FLAG;       // killed flag
    set[4] = 0x01;                        // set up afresh on every entry
    set[5] = 0x02;                        // collision boxes
    const unsigned short angle = RE1DC_TECHNICIAN_ANGLE;
    const unsigned short x = (unsigned short)RE1DC_TECHNICIAN_X;
    const unsigned short z = (unsigned short)RE1DC_TECHNICIAN_Z;
    set[8] = (unsigned char)angle;  set[9] = (unsigned char)(angle >> 8);
    set[12] = (unsigned char)x;     set[13] = (unsigned char)(x >> 8);
    set[16] = (unsigned char)z;     set[17] = (unsigned char)(z >> 8);
    set[0x12] = 0x00;                     // enemy slot 0
    set[0x15] = 0x00;                     // sound group 0 (slots 0-9)
    unsigned char* saved = g_ScdOpcodes;
    g_ScdOpcodes = set;
    cmd_enemy_set();
    g_ScdOpcodes = saved;
#endif
}

int EnemyVariant_Female(const Entity* enemy, int index)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    (void)index;
    return (g_stageId == STAGE_LABORATORY && g_roomId == ROOM_VISUAL_DATA_ROOM &&
            !g_battleMode && enemy->death_event_id == RE1DC_TECHNICIAN_FLAG &&
            FemaleOnDisc()) ? 1 : 0;
#else
    (void)enemy;
    (void)index;
    return 0;
#endif
}

// ============================================================================
// The 1995 prototype's enemies - port addition, no original address.
//
// dreamcast/tools/make_prototype_enemies.py puts the looks of the 1995-08-04
// sample's white-coat zombie (another head, dark curly hair), Cerberus (a
// clean Doberman), Black Tiger (orange and brown), Hunter (yellow-brown) and
// first Yawn (plain reddish scales) on the PC's own files - their skeletons
// and moves - as enemy/proto/em1<c><id>.emd. Each stays its kind in every
// other way: the aim, its sounds, damage, behaviour and scenes all go by its
// kind, not its look. The second Yawn keeps its wounded head and skin.
//
// GAME OPTIONS' 1995 PROTOTYPE (Battle Options' for a battle): ALL gives
// every one of the five its prototype look. RARE keeps them rare - with
// g_BioCard.enemyRoll (the playthrough's roll, the Tick's too) it picks one
// spot, two half the time, for each of the zombie, Cerberus and Hunter, from
// every one the rooms' start-up scripts place (kProtoSpots, made by the same
// tool's --spots from the PC rooms), and the Black Tiger and first Yawn, met
// once each, have it one playthrough in three. A spot is the stage, room,
// character's room file and enemy slot, so it is the same enemy after a save
// and load. The room where Kenneth is eaten has no zombie spots, so the first
// zombie is always the one everyone remembers. A Hunter that is a Tick
// (EnemyVariant_Tick, asked first) stays a Tick. Never in the attract demo.
// ============================================================================
struct ProtoSpot { unsigned char kind, stage, room, player, slot; };
static const ProtoSpot kProtoSpots[] = {
    { 0x00, 0, 0x01, 0, 0 },
    { 0x00, 0, 0x01, 0, 1 },
    { 0x00, 0, 0x01, 0, 2 },
    { 0x00, 0, 0x01, 1, 0 },
    { 0x00, 0, 0x01, 1, 1 },
    { 0x00, 0, 0x01, 1, 2 },
    { 0x00, 0, 0x03, 0, 0 },
    { 0x00, 0, 0x03, 0, 1 },
    { 0x00, 0, 0x03, 0, 2 },
    { 0x00, 0, 0x03, 1, 0 },
    { 0x00, 0, 0x03, 1, 2 },
    { 0x00, 0, 0x07, 0, 0 },
    { 0x00, 0, 0x07, 1, 0 },
    { 0x02, 0, 0x08, 0, 0 },
    { 0x02, 0, 0x08, 0, 1 },
    { 0x02, 0, 0x08, 1, 0 },
    { 0x02, 0, 0x08, 1, 1 },
    { 0x00, 0, 0x0B, 0, 0 },
    { 0x00, 0, 0x0B, 1, 0 },
    { 0x00, 0, 0x0E, 0, 0 },
    { 0x00, 0, 0x0E, 1, 0 },
    { 0x00, 0, 0x11, 0, 0 },
    { 0x00, 0, 0x11, 1, 0 },
    { 0x06, 0, 0x12, 0, 0 },
    { 0x06, 0, 0x12, 1, 0 },
    { 0x02, 0, 0x14, 0, 0 },
    { 0x02, 0, 0x14, 0, 1 },
    { 0x02, 0, 0x14, 1, 0 },
    { 0x02, 0, 0x14, 1, 1 },
    { 0x02, 0, 0x1A, 0, 0 },
    { 0x02, 0, 0x1A, 1, 0 },
    { 0x00, 1, 0x01, 0, 0 },
    { 0x00, 1, 0x01, 0, 1 },
    { 0x00, 1, 0x01, 0, 2 },
    { 0x00, 1, 0x01, 1, 0 },
    { 0x00, 1, 0x01, 1, 1 },
    { 0x00, 1, 0x01, 1, 2 },
    { 0x00, 1, 0x02, 0, 0 },
    { 0x00, 1, 0x02, 0, 1 },
    { 0x06, 1, 0x02, 0, 0 },
    { 0x06, 1, 0x02, 0, 1 },
    { 0x00, 1, 0x02, 1, 0 },
    { 0x00, 1, 0x02, 1, 1 },
    { 0x06, 1, 0x02, 1, 0 },
    { 0x06, 1, 0x02, 1, 1 },
    { 0x06, 1, 0x07, 0, 0 },
    { 0x06, 1, 0x07, 0, 1 },
    { 0x06, 1, 0x07, 1, 0 },
    { 0x06, 1, 0x07, 1, 1 },
    { 0x00, 1, 0x0B, 0, 0 },
    { 0x00, 1, 0x0B, 0, 1 },
    { 0x00, 1, 0x0B, 1, 0 },
    { 0x00, 1, 0x0B, 1, 1 },
    { 0x00, 1, 0x0E, 0, 1 },
    { 0x00, 1, 0x0E, 1, 0 },
    { 0x02, 2, 0x00, 0, 0 },
    { 0x02, 2, 0x00, 0, 1 },
    { 0x02, 2, 0x00, 0, 2 },
    { 0x02, 2, 0x00, 1, 0 },
    { 0x02, 2, 0x00, 1, 1 },
    { 0x02, 2, 0x00, 1, 2 },
    { 0x02, 2, 0x02, 0, 0 },
    { 0x02, 2, 0x02, 0, 1 },
    { 0x02, 2, 0x02, 0, 2 },
    { 0x02, 2, 0x02, 1, 0 },
    { 0x02, 2, 0x02, 1, 1 },
    { 0x02, 2, 0x02, 1, 2 },
    { 0x02, 2, 0x04, 0, 0 },
    { 0x02, 2, 0x04, 0, 1 },
    { 0x02, 2, 0x04, 0, 2 },
    { 0x02, 2, 0x04, 1, 0 },
    { 0x02, 2, 0x04, 1, 1 },
    { 0x02, 2, 0x04, 1, 2 },
    { 0x06, 2, 0x08, 0, 0 },
    { 0x06, 2, 0x08, 0, 1 },
    { 0x06, 2, 0x08, 1, 0 },
    { 0x06, 2, 0x08, 1, 1 },
    { 0x06, 2, 0x09, 0, 0 },
    { 0x06, 2, 0x09, 0, 1 },
    { 0x06, 2, 0x09, 1, 1 },
    { 0x06, 2, 0x09, 1, 2 },
    { 0x06, 2, 0x0A, 0, 1 },
    { 0x06, 2, 0x0A, 0, 2 },
    { 0x06, 2, 0x0B, 0, 0 },
    { 0x06, 2, 0x0B, 0, 1 },
    { 0x06, 2, 0x0B, 1, 0 },
    { 0x06, 2, 0x0B, 1, 1 },
    { 0x00, 3, 0x01, 0, 0 },
    { 0x00, 3, 0x01, 0, 1 },
    { 0x00, 3, 0x01, 1, 0 },
    { 0x00, 3, 0x01, 1, 1 },
    { 0x00, 3, 0x07, 0, 0 },
    { 0x00, 3, 0x07, 1, 0 },
    { 0x00, 3, 0x0B, 0, 0 },
    { 0x00, 3, 0x0B, 1, 0 },
    { 0x00, 4, 0x03, 0, 0 },
    { 0x00, 4, 0x03, 0, 1 },
    { 0x00, 4, 0x03, 0, 2 },
    { 0x00, 4, 0x03, 1, 0 },
    { 0x00, 4, 0x03, 1, 1 },
    { 0x00, 4, 0x03, 1, 2 },
    { 0x00, 4, 0x0C, 0, 1 },
    { 0x00, 4, 0x0C, 0, 2 },
    { 0x00, 4, 0x0C, 0, 3 },
    { 0x00, 4, 0x0C, 1, 1 },
    { 0x00, 4, 0x0C, 1, 2 },
    { 0x06, 5, 0x01, 0, 1 },
    { 0x06, 5, 0x01, 0, 2 },
    { 0x06, 5, 0x01, 1, 0 },
    { 0x06, 5, 0x01, 1, 1 },
    { 0x06, 5, 0x03, 0, 0 },
    { 0x06, 5, 0x03, 0, 1 },
    { 0x06, 5, 0x03, 1, 0 },
    { 0x06, 5, 0x03, 1, 1 },
    { 0x06, 5, 0x04, 0, 0 },
    { 0x06, 5, 0x04, 0, 1 },
    { 0x06, 5, 0x04, 1, 0 },
    { 0x06, 5, 0x04, 1, 1 },
    { 0x00, 5, 0x07, 0, 0 },
    { 0x00, 5, 0x07, 1, 0 },
    { 0x06, 5, 0x09, 0, 0 },
    { 0x06, 5, 0x09, 1, 0 },
    { 0x06, 5, 0x0A, 0, 0 },
    { 0x06, 5, 0x0A, 1, 0 },
    { 0x06, 5, 0x0B, 0, 0 },
    { 0x06, 5, 0x0B, 1, 0 },
    { 0x00, 5, 0x0E, 0, 0 },
    { 0x00, 5, 0x0E, 1, 0 },
    { 0x00, 5, 0x11, 0, 0 },
    { 0x00, 5, 0x11, 1, 0 },
    { 0x06, 5, 0x12, 0, 0 },
    { 0x06, 5, 0x12, 1, 0 },
    { 0x02, 5, 0x14, 0, 0 },
    { 0x02, 5, 0x14, 0, 1 },
    { 0x02, 5, 0x14, 1, 0 },
    { 0x02, 5, 0x14, 1, 1 },
    { 0x06, 5, 0x1A, 0, 0 },
    { 0x06, 5, 0x1A, 1, 0 },
    { 0x06, 6, 0x01, 0, 0 },
    { 0x06, 6, 0x01, 0, 1 },
    { 0x06, 6, 0x01, 1, 0 },
    { 0x00, 6, 0x02, 0, 0 },
    { 0x00, 6, 0x02, 0, 1 },
    { 0x06, 6, 0x02, 0, 0 },
    { 0x06, 6, 0x02, 0, 1 },
    { 0x00, 6, 0x02, 1, 0 },
    { 0x00, 6, 0x02, 1, 1 },
    { 0x06, 6, 0x02, 1, 0 },
    { 0x06, 6, 0x02, 1, 1 },
    { 0x06, 6, 0x04, 0, 0 },
    { 0x06, 6, 0x04, 0, 1 },
    { 0x06, 6, 0x04, 1, 0 },
    { 0x06, 6, 0x06, 0, 1 },
    { 0x06, 6, 0x07, 0, 0 },
    { 0x06, 6, 0x07, 0, 1 },
    { 0x06, 6, 0x07, 1, 0 },
    { 0x06, 6, 0x07, 1, 1 },
    { 0x00, 6, 0x0B, 0, 0 },
    { 0x00, 6, 0x0B, 0, 1 },
    { 0x00, 6, 0x0B, 1, 0 },
    { 0x00, 6, 0x0B, 1, 1 },
    { 0x00, 6, 0x16, 0, 0 },
    { 0x00, 6, 0x16, 0, 1 },
    { 0x00, 6, 0x16, 1, 0 },
    { 0x00, 6, 0x16, 1, 1 },
    { 0x00, 6, 0x1B, 0, 0 },
    { 0x00, 6, 0x1B, 1, 0 },
    { 0x00, 6, 0x1C, 0, 0 },
    { 0x00, 6, 0x1C, 1, 0 },
};
#define PROTO_SPOT_COUNT ((int)(sizeof(kProtoSpots) / sizeof(kProtoSpots[0])))
static signed char s_protoOnDisc = -1;

static bool proto_on_disc(void)
{
    if (s_protoOnDisc < 0) {
        char path[260];
        sprintf(path, "%senemy/proto/em1000.emd", GAME_DATA_ROOT);
        char resolved[260];
        char normalized[260];
        const char* filePath = ResolveAssetRoot(path, resolved, sizeof(resolved));
        filePath = plat_normalize_path(filePath, normalized, sizeof(normalized));
        FILE* file = fopen(filePath, "rb");
        s_protoOnDisc = (file != NULL) ? 1 : 0;
        if (file != NULL) fclose(file);
    }
    return s_protoOnDisc != 0;
}

// The playthrough's own number for a kind.
static unsigned int proto_mix(int kind)
{
    unsigned int mix = (unsigned int)g_BioCard.enemyRoll * 2246822519u + (unsigned int)kind * 0x9E3779B9u + 0x7F4A7C15u;
    mix ^= mix >> 13;
    mix *= 3266489917u;
    mix ^= mix >> 16;
    return mix;
}

// The playthrough's spot `which` (0 or 1) of `kind` among the character's: an
// index into kProtoSpots, or -1. The two are never the same spot.
static int proto_pick(int kind, int player, int which)
{
    int count = 0;
    for (int i = 0; i < PROTO_SPOT_COUNT; i++) count += kProtoSpots[i].kind == kind && kProtoSpots[i].player == player;
    if (count < 2) return -1;
    const unsigned int mix = proto_mix(kind);
    const int first = (int)(mix % (unsigned int)count);
    const int pick = which == 0 ? first : (first + 1 + (int)((mix >> 8) % (unsigned int)(count - 1))) % count;
    int n = 0;
    for (int i = 0; i < PROTO_SPOT_COUNT; i++) {
        if (kProtoSpots[i].kind != kind || kProtoSpots[i].player != player) continue;
        if (n++ == pick) return i;
    }
    return -1;
}

int EnemyVariant_Proto(const Entity* enemy, int index)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    const int kind = enemy->id;
    if (kind != 0x00 && kind != 0x02 && kind != 0x04 && kind != 0x06 && kind != 0x0D) return 0;
    if ((g_main_state_flags2 & MSF2_ATTRACT_DEMO) != 0) return 0;
    if (g_gameOptions.prototype == 0 || !proto_on_disc()) return 0;
    if (g_gameOptions.prototype == 2) return 1;
    if (g_BioCard.enemyRoll == 0) {
        // Not from rand(): the game's own sequence must not be disturbed.
        g_BioCard.enemyRoll = (unsigned char)(1 + (plat_time_ms() * 2654435761u >> 16) % 255);
    }
    if (kind == 0x04 || kind == 0x0D) return (proto_mix(kind) >> 4) % 3 == 0;
    const int player = (g_main_state_flags & MSF_CHAR_VARIANT) ? 1 : 0;
    const int picks = ((proto_mix(kind) >> 20) & 1) ? 2 : 1;
    for (int which = 0; which < picks; which++) {
        const int i = proto_pick(kind, player, which);
        if (i >= 0 && kProtoSpots[i].stage == g_stageId && kProtoSpots[i].room == g_roomId &&
            kProtoSpots[i].slot == index) return 1;
    }
    return 0;
#else
    (void)enemy;
    (void)index;
    return 0;
#endif
}

// Which model an enemy stands in with: 1 the Tick, 4 the female zombie, 6 its
// 1995 prototype look, 0 its own.
int EnemyVariant_Of(const Entity* enemy, int index)
{
    if (EnemyVariant_Tick(enemy, index)) return 1;
    if (EnemyVariant_Female(enemy, index)) return 4;
    if (EnemyVariant_Proto(enemy, index)) return 6;
    return 0;
}

// The next LoadEntityEMD of a Hunter loads the Tick instead (1) or not (0);
// 2 loads the Battle Game's zombie Wesker and 3 the creature made in Blender
// (RE1DC_CREATURE_FILE), whatever the entity; 4 the female zombie; 5 the
// entity's own file, kept apart (the Battle Game's gold Tyrant); 6 a 1995
// prototype look; 7 the purple Hunter (RE1DC_PURPLE_HUNTER_FILE).
void EnemyVariant_Request(int tick)
{
    s_tickRequest = (unsigned char)tick;
}

// ============================================================================
// LoadEntityEMD (0x00462370) - Load entity EMD model file
// Loads the EMD 3D model for the player or enemy entity.
// Sets up animation data, texture references, and model geometry pointers.
// ============================================================================
#ifdef RE1DC_DIRECT_OPENING_TEST
// REBIRTH MODE's copy of a model (rebirth/<file>), if the disc has one; each
// file asked about once.
static bool RebirthModelPath(const char* tablePath, char* out)
{
    static char s_asked[32][16];
    static unsigned char s_has[32];
    static int s_count = 0;
    const char* file = strrchr(tablePath, '/');
    file = (file != NULL) ? file + 1 : tablePath;
    sprintf(out, "%srebirth/%s", GAME_DATA_ROOT, file);
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_asked[i], file) == 0) return s_has[i] != 0;
    }
    const bool has = ExtraCostumeFileExists(out);
    if (s_count < 32 && strlen(file) < 16) {
        strcpy(s_asked[s_count], file);
        s_has[s_count] = has ? 1 : 0;
        s_count++;
    }
    return has;
}
#endif

void LoadEntityEMD(Entity* em, unsigned char entity_id)
{
    unsigned char bVar5 = g_TextureBankID;
    unsigned char bVar6 = g_TextureCurrentPage;
    // Port addition: the model this entity stands for, before the original's
    // own alternate outfit below renames the player's.
    const char* costumeKey = g_emdPathTable[(g_playerEntity.id & 1) * 53 + entity_id];
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition, "Weapon sheets": whether this is one of the original's
    // own closet outfits for the player, which keep the original's weapons.
    const bool originalOutfit = (g_main_state_flags2 & MSF2_COSTUME_VARIANT) != 0 && entity_id < 2;
#endif

    if ((g_main_state_flags2 & MSF2_COSTUME_VARIANT) != 0 && entity_id < 2) {
        entity_id = (unsigned char)g_bCostumeVariant + 0x33;
    }

    sprintf(FILE_PATH, "%s%s",
            GAME_DATA_ROOT,
            g_emdPathTable[(g_playerEntity.id & 1) * 53 + entity_id]);
    // Port addition: an extra costume replaces whichever file the original
    // picked, standard or alternate. Everything after the load is unchanged.
    {
        char costumePath[260];
        const bool costumed = ExtraCostumeReplaces(costumeKey, costumePath);
        if (costumed) {
            strcpy(FILE_PATH, costumePath);
        }
#ifdef RE1DC_DIRECT_OPENING_TEST
        // REBIRTH MODE: Deadly Silence's models for the cast and the enemies
        // (rebirth/, dreamcast/tools/ds/rebirth_cast.py) - moving as ours.
        else if (Rebirth_Active() && bVar5 != 0x16 && RebirthModelPath(costumeKey, costumePath)) {
            strcpy(FILE_PATH, costumePath);
        }
#endif
#ifdef RE1DC_DIRECT_OPENING_TEST
        // Port addition: a character who holds weapons - the player (bank
        // 0x16), or Chris, Jill or Rebecca as the partner - brings the
        // weapon sheet of the outfit being loaded.
        int sheetBlock = -1;
        if (bVar5 == 0x16) {
            if (!originalOutfit) sheetBlock = g_playerEntity.id & 3;
        } else if (em->id == 0x20 || em->id == 0x21 || em->id == 0x22 || em->id == 0x23) {
            sheetBlock = em->id - 0x20;             // Chris, Jill, Barry, Rebecca as partners
        }
        // Extreme Battle's PLAYER SELECT gives Wesker Chris's knife: drawn
        // from Chris's sheet, which Wesker's partner model is loaded with
        // only there (Extras.cpp; his own handgun is painted on his own).
        extern int g_Re1DcWeskerChrisSheet;
        if (em->id == 0x24 && g_Re1DcWeskerChrisSheet != 0) sheetBlock = 0;
        int sheetCostume = 0;
        if (costumed && sheetBlock >= 0) {
            const int character = (sheetBlock == 3) ? 2 : (sheetBlock == 2) ? 3 : sheetBlock;
            sheetCostume = costume_of(character);
        }
        WeaponSheetPrepare(sheetBlock, sheetCostume, bVar5);
#endif
    }
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: Arrange mode's characters the PC never had. The model
    // table's entries past the spider web (ids 0x16..0x1F) are placeholders
    // on PC; the Director's Cut has a model for some of them - id 0x16 is
    // Forest's zombie, em1016 (em1116 in Jill's game) - which arrange.py puts
    // in arrange/enemy/ as dc1016.emd: em1016 is the Saturn's Tick, which
    // Arrange keeps.
    extern bool Re1DcArrangeHas(const char* path);
    if (g_arrangeMode != 0 && entity_id >= 4 + 0x16 && entity_id < 4 + 0x20) {
        char arranged[64];
        sprintf(arranged, "%senemy/dc1%c%02x.emd", GAME_DATA_ROOT,
                (g_playerEntity.id & 1) ? '1' : '0', entity_id - 4);
        if (Re1DcArrangeHas(arranged)) strcpy(FILE_PATH, arranged);
    }
#endif
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: the Battle Game's zombie Wesker (RoomInit.cpp asks for
    // variant 2), the Saturn's em1017/em1117 that battle.py converts.
    if (s_tickRequest == 2) {
        sprintf(FILE_PATH, "%sbattle\\em1%c17.emd", GAME_DATA_ROOT, (g_playerEntity.id & 1) ? '1' : '0');
    }
    // Port addition: a creature made in Blender, for the Extras model viewer
    // (variant 3; the add-on's "Show in the model viewer" writes the file).
    if (s_tickRequest == 3) {
        sprintf(FILE_PATH, "%s%s", GAME_DATA_ROOT, RE1DC_CREATURE_FILE);
    }
    // Port addition: the female zombie in a zombie's place (variant 4).
    if (s_tickRequest == 4) {
        sprintf(FILE_PATH, "%s%s", GAME_DATA_ROOT, RE1DC_FEMALE_ZOMBIE_FILE);
    }
    // Port addition: an enemy's 1995 prototype look (variant 6, EnemyVariant_Proto).
    if (s_tickRequest == 6) {
        sprintf(FILE_PATH, "%senemy/proto/em1%c%02x.emd", GAME_DATA_ROOT,
                (g_playerEntity.id & 1) ? '1' : '0', entity_id - 4);
    }
    // Port addition: the purple Hunter (variant 7), one file for both players.
    if (s_tickRequest == 7) {
        sprintf(FILE_PATH, "%s%s", GAME_DATA_ROOT, RE1DC_PURPLE_HUNTER_FILE);
    }
    // Port addition: Master of Knifing's models (variants 8 on, KnifeMode.cpp).
    if (s_tickRequest >= 8) {
        const char* knifeFile = Knife_ModelFile(s_tickRequest);
        if (knifeFile != NULL) sprintf(FILE_PATH, "%sknife\\%s", GAME_DATA_ROOT, knifeFile);
    }
#endif
    // Port addition: the Tick's model in place of the Hunter's ("...06.emd").
    if (s_tickRequest == 1 && entity_id == ENEMY_ID_HUNTER + 4) {
        char* number = strstr(FILE_PATH, "06.emd");
        if (number != NULL) number[0] = '1';
    }
    SetSpriteBufferFlag();

    unsigned int fileSize = LoadFile(FILE_PATH, g_loadDataDestPointer, 32);
    int data_pointer = (int)g_loadDataDestPointer;
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: the Battle Game's gold Tyrant (GAME5 0x603bd0a calls
    // 0x603a680 on its palette): every colour of the model's CLUT moved red
    // +4, green +3, blue -5 of 31, clamped. 0x0000 is left alone - it is
    // the PC's transparent colour, and the Saturn's sprites leave it out too.
    //
    // The Saturn's own Tyrant palette (EM100C.EMD's last section) has the
    // same tones as the PC's, so the shift gives the same colours on both -
    // but the Saturn draws the model warmer than the PC's lighting does: in
    // a recording of the Saturn game its gold Tyrant's pixels run red :
    // green : blue 1 : 0.78 : 0.31 (mid-bright) and 1 : 0.85 : 0.44
    // (bright), against 1 : 0.96 : 0.55 and 1 : 0.98 : 0.64 here, which read
    // as olive beside the Saturn's orange gold. So after the shift red is
    // taken 1.2 times and blue 0.75 times (clamped), which brings those to
    // 1 : 0.80 : 0.34 and 1 : 0.82 : 0.40.
    if (Battle_IsGoldTyrant(em) && entity_id == 0x0C + 4 && fileSize != (unsigned int)-1) {
        const unsigned char* file = (const unsigned char*)data_pointer;
        const unsigned int timAt = *(const unsigned int*)(file + (fileSize & ~3u) - 4);
        unsigned char* tim = (unsigned char*)data_pointer + timAt;
        if (timAt + 20 < fileSize && tim[0] == 0x10 && (tim[4] & 8) != 0) {
            const unsigned int clutBytes = tim[8] | (tim[9] << 8) | (tim[10] << 16) | ((unsigned int)tim[11] << 24);
            unsigned short* clut = (unsigned short*)(tim + 20);
            for (unsigned int k = 0; k < (clutBytes - 12) / 2; k++) {
                const unsigned short c = clut[k];
                if (c == 0) continue;
                int r = (c & 31) + 4, g = ((c >> 5) & 31) + 3, b = ((c >> 10) & 31) - 5;
                r = r > 31 ? 31 : r;
                g = g > 31 ? 31 : g;
                b = b < 0 ? 0 : b;
                r = (r * 77 + 32) >> 6;                     // x 1.2
                r = r > 31 ? 31 : r;
                b = (b * 48 + 32) >> 6;                     // x 0.75
                clut[k] = (unsigned short)((c & 0x8000) | r | (g << 5) | (b << 10));
            }
        }
    }
#endif

    if ((g_main_state_flags2 & MSF2_COSTUME_VARIANT) != 0 && (unsigned int)g_bCostumeVariant - entity_id == -51) {
        entity_id = g_playerEntity.id & 1;
    }
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition from the Director's Cut's model loader (0x80023ad0,
    // SLUS_005.51): in an Arrange game, once Forest's model (id 0x16) is
    // read, the entity becomes an ordinary zombie (id 0) - one the aim, the
    // weapons' damage tables and the hit reactions all know.
    if (g_arrangeMode != 0 && entity_id == 0x16 + 4) {
        ENTITY->id = 0;
    }
#endif

    unsigned int* puVar2 = (unsigned int*)(((fileSize & 0xFFFFFFFC) - 0x14) + data_pointer);
    g_loadDataDestPointer = (void*)(data_pointer + (*(unsigned int*)(((fileSize & 0xFFFFFFFC) - 4) + data_pointer) & 0xFFFFFFFC));

    unsigned char entityType = ENTITY->id;
    if (entityType > 0x1f) {
        unsigned short uVar7 = (unsigned short)g_TextureCurrentPage;
        ENTITY->attacking_direction = (char)uVar7;
        ENTITY->dir_control_flags = (char)(uVar7 >> 8);
        *(unsigned short*)&ENTITY->texBank = (unsigned short)g_TextureBankID;
    }

    DAT_004d2bd8 = 0;
    switch (entity_id) {
        case 7:
        case 8:
        case 11:
        case 13:
        case 23:
            ClearTmdProcessingFlag();
            break;
        case 18:
            DAT_004d2bd8 = 1;
            break;
    }

    ProcessTmdAsync((unsigned int)g_loadDataDestPointer);

    if ((DAT_004c1a2c >> (entityType & 0x1f) & 1) != 0) {
        QueueTextureForProcessing(bVar6, entityType);
    }

    int texDataPtr = (puVar2[3] & 0xFFFFFFFC) + data_pointer;
    em->modelLoadBuffer = texDataPtr;
    ProcessTmdTextures(2, (unsigned int*)texDataPtr, bVar5, bVar6);
#ifdef RE1DC_VERBOSE_HUD
    if (s_openingEmdLoadCount < 3) {
        AnimDataHeader* mesh = (AnimDataHeader*)texDataPtr;
        int index = s_openingEmdLoadCount++;
        s_openingEmdLoads[index * 2] = entity_id;
        s_openingEmdLoads[index * 2 + 1] = mesh->slots[0].data2
            ? *(unsigned int*)mesh->slots[0].data2 : 0;
    }
#endif
    em->animBase = (puVar2[2] & 0xFFFFFFFC) + data_pointer;
    em->animHeader = (puVar2[1] & 0xFFFFFFFC) + data_pointer;

    if (*puVar2 != 0) {
        g_playerEntity.emdScratchPtr1 = data_pointer;
        g_playerEntity.emdScratchPtr2 = (*puVar2 & 0xFFFFFFFC) + data_pointer;
    }
#ifdef RE1DC_DIRECT_OPENING_TEST
    RebirthEnemy_ModelLoaded(entityType);   // REBIRTH MODE: the DS zombie's moves, behind a room's first zombie
#endif
}

// ============================================================================
// LoadEntityModel (0x0048b630) - Load entity 3D model
// Loads the EMD model for the current entity, sets up joint data,
// animation structures, and resets transforms.
// ============================================================================
void LoadEntityModel(void)
{
    void* data_pointer_bkp = g_loadDataDestPointer;

    g_playerEntity.modelLoadBuffer = (DWORD)&g_entityModelBuffer;
    g_loadDataDestPointer = &g_entityModelBuffer;

    LoadEntityEMD(ENTITY, g_playerEntity.id & 3);

    Entity_SetJoints(ENTITY, sizeof(JointStruct));

    g_loadDataDestPointer = data_pointer_bkp;

    InitAnimStructure((void*)g_playerEntity.modelLoadBuffer);

    g_playerEntity.jointCount++;

    SetupJointStructures((unsigned int)&g_entityModelBuffer2);

    g_playerEntity.jointCount--;

    ResetJointTransforms();
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: the costume's dress, if it has one (DressDeform.cpp).
    extern void Re1DcDressLoad(void);
    Re1DcDressLoad();
#endif
}

// ============================================================================
// LoadEquippedWeaponAnimation (0x00462620)
// Loads the animation file for the currently equipped weapon.
// Sets up weapon model geometry, texture, and animation data.
// ============================================================================
#ifdef RE1DC_DIRECT_OPENING_TEST
// ============================================================================
// REBIRTH MODE's quick knife (RebirthGun.inc): Deadly Silence shows the knife
// in the hand whatever weapon is held (the player's +10, the weapon drawn,
// set apart from the one equipped). Here the knife's file is loaded beside
// the weapon held, into buffers of its own, and the right hand's model is
// switched between the two.
// ============================================================================
struct RebirthHand { int field; int slot; void* object; int f1c; };
static unsigned char* s_rbKnifeBuf = NULL;
static DWORD* s_rbKnifeObj = NULL;
static RebirthHand s_rbHandKnife, s_rbHandHeld;
static bool s_rbHasKnife = false, s_rbLoadingKnife = false;
static int s_rbShown = 0;

static void rebirth_hand_take(RebirthHand& h)
{
    const JointStruct* j = &g_playerEntity.jointsStructs[0xe];
    h.field = j->anim_field;
    h.slot = j->anim_slot_ptr;
    h.object = j->anim_object;
    h.f1c = j->field_1c;
}

static void rebirth_hand_put(const RebirthHand& h)
{
    JointStruct* j = &g_playerEntity.jointsStructs[0xe];
    j->anim_field = h.field;
    j->anim_slot_ptr = h.slot;
    j->anim_object = h.object;
    j->field_1c = h.f1c;
}

// 1: the knife in the hand; 0: the weapon held.
void Rebirth_HandShow(int knife)
{
    knife = knife ? 1 : 0;
    if (!s_rbHasKnife || knife == s_rbShown) return;
    rebirth_hand_put(knife ? s_rbHandKnife : s_rbHandHeld);
    s_rbShown = knife;
}
#endif

void LoadEquippedWeaponAnimation(unsigned char weapon_id, unsigned char param_2, unsigned int anim_buffer, unsigned int param_4)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    if (!s_rbLoadingKnife && param_2 == 0xe) {
        s_rbHasKnife = false;
        s_rbShown = 0;
        if (weapon_id != 1 && Rebirth_PlayerDS()) {
            if (s_rbKnifeBuf == NULL) {
                s_rbKnifeBuf = (unsigned char*)malloc(sizeof(g_animationBuffer));
                s_rbKnifeObj = (DWORD*)malloc(sizeof(g_animObjectBuffer));
            }
            if (s_rbKnifeBuf != NULL && s_rbKnifeObj != NULL) {
                s_rbLoadingKnife = true;
                LoadEquippedWeaponAnimation(1, 0xe, (unsigned int)(uintptr_t)s_rbKnifeBuf, (unsigned int)(uintptr_t)s_rbKnifeObj);
                s_rbLoadingKnife = false;
                rebirth_hand_take(s_rbHandKnife);
                s_rbHasKnife = true;
            }
        }
    }
#endif
    JointStruct* joint = &g_playerEntity.jointsStructs[param_2];

    if (weapon_id > 0x6e) {
        weapon_id = 0xd - (weapon_id == 0x6f);
    }

    sprintf(FILE_PATH, "%s%s",
            GAME_DATA_ROOT,
            g_weaponPathTable[g_playerEntity.id & 3][weapon_id]);
    // Port addition: a costume's own copy of the weapon, made for its sheet.
    bool ownCopy = false;
    {
        char costumePath[260];
        if (ExtraCostumeWeapon(g_playerEntity.id & 3, weapon_id,
                               g_weaponPathTable[g_playerEntity.id & 3][weapon_id], costumePath)) {
            strcpy(FILE_PATH, costumePath);
            ownCopy = true;
        }
    }
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: drawn from the weapon sheet (see "Weapon sheets"), in
    // the character's own copy of the file where it has one.
    const bool fromWeaponSheet = !ownCopy && Re1DcWeaponSheetLoaded(0x16);
    if (fromWeaponSheet) {
        const char* tablePath = g_weaponPathTable[g_playerEntity.id & 3][weapon_id];
        // Arrange's handgun (item 4, which fires as the Beretta - MenuData.cpp)
        // has its own model, as in the Director's Cut's model loader
        // (0x80023e94, SLUS_005.51): Chris's and Jill's Beretta mesh painted
        // differently (W0F, W1F). Its paint is only on the weapon sheet, so
        // only with one. The Beretta itself keeps its own.
        static signed char s_arrangeHandgun[4] = { -1, -1, -1, -1 };    // -1 not asked, 0 no, 1 yes
        const int block = g_playerEntity.id & 3;
        const unsigned char* slots = (const unsigned char*)g_ItemSlotsPointer;
        const bool handgunEquipped = Re1DcArrangeHandgunActive() && g_EquippedItemId != 0 && slots != NULL &&
                                     slots[(g_EquippedItemId - 1) * 2] == ITEM_COLT_PYTHON_DUM;
        if (handgunEquipped && block != 2 && weapon_id == ITEM_BERETTA) {
            // Rebecca's (W3F) is the port's: Jill's paint on her own handgun.
            static const char* const handgun[4] = { "players/w0f.emw", "players/w1f.emw", NULL, "players/w3f.emw" };
            if (s_arrangeHandgun[block] < 0) {
                char path[260];
                sprintf(path, "%s%s", GAME_DATA_ROOT, handgun[block]);
                s_arrangeHandgun[block] = ExtraCostumeFileExists(path) ? 1 : 0;
            }
            if (s_arrangeHandgun[block] > 0) {
                tablePath = handgun[block];
                sprintf(FILE_PATH, "%s%s", GAME_DATA_ROOT, tablePath);
            }
        }
        char copyPath[260];
        if (Re1DcWeaponCopyPath(block, tablePath, copyPath)) {
            strcpy(FILE_PATH, copyPath);
        }
    }
#else
    (void)ownCopy;
#endif
    SetSpriteBufferFlag();

    unsigned int fileSize = LoadFile(FILE_PATH, (void*)anim_buffer, 32);
    g_playerEntity.jointMoveData0 = anim_buffer;

    unsigned int* puVar1 = (unsigned int*)(((fileSize & 0xFFFFFFFC) - 8) + (int)anim_buffer);
    g_playerEntity.jointMoveData1 = (*puVar1 & 0xFFFFFFFC) + (int)anim_buffer;

    if (weapon_id > 0xb) {
        AdjustWeaponAnimationPositions(weapon_id - 0xc);
    }

    if (weapon_id == 0) {
        joint->anim_slot_ptr = g_playerEntity.weaponPartAnimSlot;
        joint->anim_object = (void*)g_playerEntity.weaponPartAnimObject;
    } else {
        joint->anim_slot_ptr = (puVar1[1] & 0xFFFFFFFC) + (int)anim_buffer;
        unsigned char prevPage = g_TextureCurrentPage;
        unsigned char prevBank = g_TextureBankID;
        g_TextureCurrentPage = 7;
        g_TextureBankID = 0x16;
#ifdef RE1DC_DIRECT_OPENING_TEST
        if (fromWeaponSheet) {
            // The weapon sheet's rows are two past the body's.
            ProcessTmdTextures(2, (unsigned int*)joint->anim_slot_ptr, 0x16, 9);
            Re1DcWeaponHandToSheet((unsigned int*)joint->anim_slot_ptr, 0x16);
        } else {
            ProcessTmdTextures(2, (unsigned int*)joint->anim_slot_ptr, 0x16, 7);
        }
#else
        ProcessTmdTextures(2, (unsigned int*)joint->anim_slot_ptr, 0x16, 7);
#endif
        g_TextureBankID = prevBank;
        g_TextureCurrentPage = prevPage;
        joint->anim_slot_ptr += 0xc;
        joint->anim_object = (void*)param_4;
    }

    CreateAnimObject((int)&joint->anim_field, (unsigned int*)joint->anim_object);
#ifdef RE1DC_DIRECT_OPENING_TEST
    if (!s_rbLoadingKnife && param_2 == 0xe) rebirth_hand_take(s_rbHandHeld);
    Re1DcInjuryPrepare();       // the hurt moves, for Injury Movement (PlayerAnimations.cpp)
#endif
}

// ============================================================================
// FUN_00459da0 (0x00459da0) - Set body part pointers for current weapon
// Sets the weaponPartAnimSlot/weaponPartAnimObject body part data from the joints at the given index.
// param1: joint index (0xe for player, selects which body part handles weapon)
// ============================================================================
void SetWeaponBodyParts(unsigned char param1)
{
    JointStruct* joint = &ENTITY->jointsStructs[param1];
    ENTITY->weaponPartAnimSlot = joint->anim_slot_ptr;
    ENTITY->weaponPartAnimObject = (unsigned int)joint->anim_object;
}

// ============================================================================
// FUN_00429d30 (0x00429d30) - Clear animation timing values
// Clears two 16-bit values at 0x7b8 and 0x7ba within the joint data buffer.
// ============================================================================
void ClearAnimTiming(void)
{
    JointStruct* joints = g_playerEntity.jointsStructs;
    joints[15].velZ = 0;
    joints[15].rotDeltaX = 0;
}

// ============================================================================
// SetupCharacterData (0x00494fc0)
// Sets up the player character: loads the player model, weapon animation,
// initializes position from last safe position, and sets up SCA collision data.
// Called from InitializeGame() after loading bio_card.dat and item images.
// ============================================================================
void SetupCharacterData(void)
{
    ENTITY = reinterpret_cast<Entity*>(&g_playerEntity);
    InitPlayerEntity();
    g_TextureCurrentPage = 7;
    g_TextureBankID = 0x16;
    Object_DeleteAll(0);
    LoadEntityModel();
    InitScaMatrix(0, &g_playerEntity.scaMatrixData);
    SetWeaponBodyParts(0xe);
    g_playerEntity.equippedWeaponId = 0;
    if (g_EquippedItemId != 0) {
        // this is faithfull to original code
        // itembox slots length is 48 slots, the character item slots is expected to be after the itembox slots array
        g_playerEntity.equippedWeaponId = g_itemboxSlots[g_EquippedItemId + 47].Id;
#ifdef RE1DC_DIRECT_OPENING_TEST
        g_playerEntity.equippedWeaponId = Re1DcWeaponOfItem(g_playerEntity.equippedWeaponId);
#endif
    }
    LoadEquippedWeaponAnimation(
        g_playerEntity.equippedWeaponId, 0xe, (unsigned int)g_animationBuffer, (unsigned int)&g_animObjectBuffer);

    // The original copies the position into the matrix translation here
    // (0x0049508e: t[0] = position.x, t[2] = position.z, t[1] = 0) — this was
    // missing from the port. Without it the matrix keeps InitScaMatrix's zero
    // translation, and the first-frame player_state_init sync (position = t[0])
    // overwrites the position set by the save load with (0,0).
    g_playerEntity.scaMatrixData.localMatrix.t[0] = (long)g_playerEntity.position.x;
    g_playerEntity.scaMatrixData.localMatrix.t[2] = (long)g_playerEntity.position.z;
    g_playerEntity.posY = 0;
    g_playerEntity.scaMatrixData.localMatrix.t[1] = 0;
    g_playerEntity.jointsStructs[1].rotDeltaX = 0;
    g_playerEntity.jointsStructs[1].rotDeltaY = 0;
    g_playerEntity.jointsStructs[1].rotDeltaZ = 0x10;
    g_playerEntity.Sca_info = g_scaDataTable[(g_playerEntity.id & 1) * 2];
    ClearAnimTiming();
}

// ============================================================================
// set_player_animations_functions (0x00409a00)
// Populates the player animation function pointer table at g_playerAnimFunctions
// These function pointers are indexed by g_playerEntity.animFrameId * 4
// and dispatched by FUN_00495290 during gameplay.
// ============================================================================
void set_player_animations_functions(void)
{
    g_playerAnimFunctions[0]   = (void*)player_anim_attack_recoil;       // 0x00437a80 @ offset 0x00
    g_playerAnimFunctions[40]  = (void*)player_anim_simple_recovery;     // 0x0049abb0 @ offset 0xA0
    g_playerAnimFunctions[24]  = (void*)player_anim_multi_attack;        // 0x00430130 @ offset 0x60
    g_playerAnimFunctions[44]  = (void*)player_anim_dispatch_4c2ac8;     // 0x004196d0 @ offset 0xB0
    g_playerAnimFunctions[7]   = (void*)player_anim_crawling;            // 0x0048f060 @ offset 0x1C
    g_playerAnimFunctions[27]  = (void*)player_anim_set_attacked_flag;   // 0x00469400 @ offset 0x6C
    g_playerAnimFunctions[46]  = (void*)player_anim_dispatch_4ba360;     // 0x00468e10 @ offset 0xB8
    g_playerAnimFunctions[28]  = (void*)player_anim_dispatch_4c10b0;     // 0x0043b980 @ offset 0x70
    g_playerAnimFunctions[30]  = (void*)player_anim_poison_death;        // 0x004401c0 @ offset 0x78
    g_playerAnimFunctions[49]  = (void*)player_anim_death_billboard;     // 0x00440230 @ offset 0xC4
    g_playerAnimFunctions[31]  = (void*)player_anim_limb_physics;        // 0x00424fb0 @ offset 0x7C
    g_playerAnimFunctions[50]  = (void*)player_anim_enemy_interact;      // 0x00424de0 @ offset 0xC8
    g_playerAnimFunctions[51]  = (void*)player_anim_death_alt;           // 0x004088f0 @ offset 0xCC
    g_playerAnimFunctions[34]  = (void*)player_anim_dispatch_4b1a90;     // 0x0045c460 @ offset 0x88
    Task_sleep(1);
}

// (0x0048b9e0) - Set up joint animation structures for an entity
// Iterates through all joints, initializes animation slots, and creates
// animation objects. Used by main_menu before Joint_move to set up the
// player model's joint data from the EMD animation header.
void SetupJointStructures(void* buf)
{
    unsigned int* paramBuf = (unsigned int*)buf;
    unsigned char jointIdx = 0;
    JointStruct* joint = ENTITY->jointsStructs;
    void* modelLoadBuffer = (void*)ENTITY->modelLoadBuffer;
    unsigned char count = ENTITY->jointCount;

    if (count == 0) return;

    do {
        // Link animation slot data for this joint
        SetAnimSlot((AnimSlot*)modelLoadBuffer, (int)&joint->anim_field, jointIdx);

        // Initialize joint fields
        joint->index = jointIdx;
        joint->flags = 3;
        joint->data_ptr = &joint->scale_flag;
        joint->field_1c = 0;
        joint->scale_flag = 1;
        joint->anim_object = NULL;
        joint->field_02 = 0;
        joint->anim_field = 0;

        // Create animation object in the buffer
        paramBuf = CreateAnimObject((int)&joint->anim_field, paramBuf);

        // Special case: entity ID 0x29 disables certain joints
        if (ENTITY->id == 0x29) {
            switch (jointIdx) {
            case 4: case 5: case 7: case 8:
                joint->flags = 0;
            }
        }

        joint++;
        jointIdx++;
    } while (jointIdx < count);
}

