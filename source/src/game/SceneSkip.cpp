// SceneSkip.cpp - port addition: Start skips an in-game scene.
//
// A scene is what the game marks as one: the player's control is off
// (g_message_flags 0x100) while the room's event scripts run. Each skippable
// part of a scene has an entry made by playing it through in the emulator
// (SceneSkipData.inc), and takes the same time, SKIP_BLACK_MS, whatever its
// length. A part with no entry cannot be skipped: Start does nothing there.
//
// An entry that ends the scene holds what it changes in the saved flags and
// the door record that puts the player where it ends. Start fades to black,
// stops the scripts, makes the changes and goes through that door without the
// door's film, so the room is built by the game's own room code.
//
// A scene that asks a question (Rebecca's, Barry's) is not skipped at all,
// in every mode (owner's decision, 22 Nov 2026): Deadly Silence's skip
// (0x2056ff0, the scenes it lets Start end) leaves out every one of them -
// on the DS running, Start in room 308's "Will you go with him?" does
// nothing - and the stop below was the riskiest part of the skip. The way
// that was agreed on 31 Oct is kept behind SKIP_QUESTION_SCENES:
// An entry that ends at a question cannot do that: the player has yet to
// answer. It holds a stop instead, the scripts, the people
// and the camera as they were when the question came up; the same fade, and
// the game asks the question. The answer picks the entry for the next Start.
// The game's item screen is a stop too (message SKIP_ITEM_STOP): once the
// picture is up the scripts go back on and the room action opening it runs.
// The lab's slide show is no script's: Start ends it with the projector's own
// finish, the same fade and black.
#include "../Globals.h"
#include "../marni/MarniXInput.h"
#include "../platform/platform.h"
#include <cstring>
#include <cstdint>

#ifdef RE1DC_DIRECT_OPENING_TEST

extern void play_sound_and_voice_effect(int type, int id);
extern int cmd_cut_lock_set(void);
extern int cmd_room_action(void);
extern int cmd_got_item(void);
extern bool Re1DcSlidesShowing(void);
extern int get_item_slot(unsigned char itemId);
extern unsigned int Flg_ck(int baseAddr, unsigned int bitIndex);

#define SKIP_BLACK_MS 3000u                 // Start to the fade back in
#define SKIP_ITEM_STOP 0xffffu              // SkipStop.message: the item screen, not a question
#define SKIP_QUESTION_SCENES 0              // 1: Start in a question scene goes to the question (31 Oct way)
// Off for the demo release (owner, 16 Dec 2026): the skip needs more work and a
// hardware test first. Start in a scene then does nothing, as in the original;
// films keep their own skip. 1 turns it back on.
#define SCENE_SKIP_ON 0

unsigned char g_sceneSkipping = 0;      // room_transition_load: no door film
unsigned char g_sceneSkipTotal = 0;     // how many skips have run (tests read it)
unsigned char* g_sceneRoomActionAt = NULL;  // the last room action in a script (the recorder reads it)
volatile unsigned char g_sceneStartLatch = 0;   // Start went down, seen at the blank (main_kos.cpp)
unsigned int g_sceneSkipRefused[3];     // why Start last did nothing: 1 not now, 2 no entry, 3 not yet, 4 asks a question; scripts seen; state

struct SkipChange {
    unsigned short offset;              // into g_BioCard
    unsigned char set;
    unsigned char clear;
};

// An event slot at a stop. Addresses are kept from the start of the room file.
struct SkipSlot {
    unsigned char active, state, stackDepth;
    unsigned char kind, index;          // the entity: as scd_event_cmd_set_entity
    int script;
    int returns[4], calls[4];
    short counts[4];
    unsigned char id;                   // an enemy's: who it was, in play (0: not checked)
};

struct SkipActor {
    unsigned char index;                // 0xff the player, or the enemy list's
    int x, y, z;
    short yaw;
    unsigned char id;                   // as SkipSlot.id
};

struct SkipStop {
    SkipSlot slots[8];
    unsigned char camera, cut;
    unsigned short message, pause, flags;   // the question, and g_message_flags under it
    unsigned char actorCount;
    const SkipActor* actors;
    int itemAction;                     // the room action that opens the item screen
    unsigned char door[0x18];           // a question in another room: the way in (else 0)
};

// An enemy as the scene left it, in the Entity bytes SKIP_ENEMY_KEEP names:
// its standing, place, facing, state and animation. Not its pointers, which
// the rebuilt room has made for this load.
#define SKIP_ENEMY_BYTES 159
struct SkipEnemy {
    unsigned char slot, id;
    unsigned char bytes[SKIP_ENEMY_BYTES];
};

static const struct { unsigned short at, length; } SKIP_ENEMY_KEEP[] = {
    { 0x00, 0x04 },     // status, id, behaviour flags, switch zone
    { 0x20, 0x20 },     // localMatrix: facing and place
    { 0x6C, 0x24 },     // position, angle, speed, state, health, hit state
    { 0xBC, 0x30 },     // death timer, animation and frame, timers, look-at
    { 0x163, 0x01 },    // the event its death starts
    { 0x166, 0x26 },    // waypoint, movement and combat state
};

// A room object or item model as the scene left it: localMatrix (0x20-0x3f)
// and position and rotation (0x6c-0x77), the same layout as an Entity's.
struct SkipObject {
    unsigned char item;                 // 0 g_omodel_table, 1 g_item_model_table
    unsigned char index;
    unsigned char bytes[44];
};

struct SkipScene {
    unsigned char arrange, stage, room, player, root;
    unsigned char answered, answer;     // questions answered so far, the last answer
    unsigned char record[0x18];         // the door out of the scene
    unsigned char changeCount;
    const SkipChange* changes;
    const SkipStop* stop;               // ends at a question, not through the door
    unsigned char stay;                 // the player ends where the scene found them
    unsigned short testOffset[3];       // the flags a scene branches on (0: none)...
    unsigned char testMask[3], testValue[3];    // ...and how they stood for this entry
    unsigned char takes;                // the item the scene takes from the bag
    unsigned char enemyCount;           // the enemies as the scene left them
    const SkipEnemy* enemies;
    unsigned char ends;                 // SKIP_ENDS_*: what the scene left on
    unsigned char objectCount;          // the room's objects as the scene left them
    const SkipObject* objects;
};
#define SKIP_ENDS_BARS 1                    // the cinema bars (MSF_INTENSITY_RAMP)
#define SKIP_ENDS_CAMERA 2                  // the camera held (MSF_CAMERA_LOCK)

#include "SceneSkipData.inc"

enum { SKIP_IDLE, SKIP_FADING, SKIP_HOLD, SKIP_SHOW, SKIP_LANDING };
#define SKIP_LANDING_UPDATES 30             // the room's setup takes about 10
static int s_state = SKIP_IDLE;
static const SkipScene* s_scene = NULL;
static DWORD s_prevPad = 0;
static unsigned int s_seen[2] = { 0, 0 };   // scripts run since control went
static signed char s_slotScript[8];         // the script each event slot began as
static unsigned char s_door[0x18];
static DWORD s_startedMs = 0;
static unsigned char s_asking = 0, s_answered = 0, s_answer = 0, s_itemShown = 0, s_controlOff = 0;
static unsigned char s_slides = 0;          // Start was pressed on the slide show
static unsigned char s_pending = 0;         // Start was pressed; the scene's people are not in place yet
struct SkipStop;
static const SkipStop* s_stopAfter = NULL;  // through a door first, then this question
static const SkipScene* s_landing = NULL;   // through the door: its enemies go back
static unsigned char s_landingFrames = 0;
static short s_foundAt[4];                  // where control went: x, y, z, yaw
static unsigned char s_foundStage = 0xff, s_foundRoom = 0xff, s_foundCamera = 0;

// ScdEventEntry_Init says which script each slot took.
void SceneSkip_ScriptStarted(int slot, int script)
{
    s_slotScript[slot] = (signed char)script;
}

static void skip_note_scripts(void)
{
    for (int i = 0; i < 8; i++) {
        const int script = s_slotScript[i];
        if (g_ScdEventTable[i].active != 0 && script >= 0 && script < 64) s_seen[script >> 5] |= 1u << (script & 31);
    }
}

static bool skip_allowed(void)
{
    return (g_message_flags & 0x100) == 0 && g_gamePaused == 0 && g_debugMenuOpen == 0 &&
           (g_openMenuFlag == 0 || g_openMenuFlag == 3) &&     // 3: the room's fade in, not a menu
           (g_main_state_flags &(MSF_MENU_PENDING | MSF_MENU_ACTIVE | MSF_PLAYER_DEAD | MSF_DOOR_TRANSITION |
                                  MSF_GAMEPLAY_ACTIVE)) == 0 &&
           (g_main_state_flags2 & MSF2_ATTRACT_DEMO) == 0 && g_battleMode == 0 && g_extremeBattle == 0 && g_knifeMode == 0;
}

static bool skip_already_made(const SkipScene* scene)
{
    const unsigned char* card = (const unsigned char*)&g_BioCard;
    for (int i = 0; i < scene->changeCount; i++) {
        const SkipChange& c = scene->changes[i];
        if ((card[c.offset] & c.set) != c.set || (card[c.offset] & c.clear) != 0) return false;
    }
    return true;
}

// A scene that plays differently by the story has an entry per version.
static bool skip_this_version(const SkipScene* scene)
{
    const unsigned char* card = (const unsigned char*)&g_BioCard;
    for (int i = 0; i < 3; i++) {
        if (scene->testOffset[i] != 0 &&
            (card[scene->testOffset[i]] & scene->testMask[i]) != scene->testValue[i]) return false;
    }
    return true;
}

static const SkipScene* skip_find(void)
{
    // A finished scene's script can still be running under the next one, so an
    // entry whose changes are all made already is the last choice, and one for
    // the scene's other version comes after that.
    const SkipScene* found = NULL;
    const SkipScene* other = NULL;
    for (int i = 0; i < SKIP_SCENE_COUNT; i++) {
        const SkipScene& s = s_skipScenes[i];
        if (s.arrange == (g_arrangeMode != 0 ? 1 : 0) && s.stage == g_stageId && s.room == g_roomId &&
            s.player == g_CharacterModelId && (s_seen[s.root >> 5] >> (s.root & 31)) & 1 &&
            s.answered == s_answered && (s_answered == 0 || s.answer == s_answer)) {
            if (!skip_this_version(&s)) {
                if (other == NULL) other = &s;
                continue;
            }
            if (!skip_already_made(&s)) return &s;
            if (found == NULL) found = &s;
        }
    }
    return found != NULL ? found : other;
}

// A scene asks a question if any part of it - this entry's scene: the same
// mode, room, player and starting event - stops at one in this room (not the
// item screen; taking an item is answered too, and those still skip). A scene whose question is in the next
// room (20D's into 20E) still skips: it goes through the door and the next
// room's scene plays and asks, nothing rebuilt mid-scene - and the DS lets
// Start end Chris's 20D scenes too.
static bool skip_asks_question(const SkipScene* scene)
{
    for (int i = 0; i < SKIP_SCENE_COUNT; i++) {
        const SkipScene& s = s_skipScenes[i];
        if (s.arrange != scene->arrange || s.stage != scene->stage || s.room != scene->room ||
            s.player != scene->player || s.root != scene->root) continue;
        if (s.stop != NULL && s.stop->message != SKIP_ITEM_STOP && s.stop->door[0x16] == 0) return true;
    }
    return false;
}

// The scene stops where it is: scripts, its text, its voice. And what it had
// decided by the end of this part goes into the saved flags.
static void skip_stop_scene(const SkipScene* scene)
{
    for (int i = 0; i < 8; i++) g_ScdEventTable[i].active = 0;
    g_menu_choice_id = (unsigned char)(g_menu_choice_id & 0x7f);
    play_sound_and_voice_effect(2, 0);
    g_main_state_flags &= ~MSF_VOICE_PLAYING;
    unsigned char* card = (unsigned char*)&g_BioCard;
    for (int i = 0; i < scene->changeCount; i++) {
        const SkipChange& c = scene->changes[i];
        card[c.offset] = (unsigned char)((card[c.offset] | c.set) & ~c.clear);
    }
    if (scene->takes != 0) {
        const int slot = get_item_slot(scene->takes);
        if (slot >= 0) {
            ((unsigned char*)g_ItemSlotsPointer)[slot * 2] = 0;
            rearrange_item_slots();
        }
    }
}

static void skip_through_door(const SkipScene* scene, const unsigned char* record)
{
    // The scene's last commands would have put its cinema bars away and let
    // the camera go; SKIP_LANDING puts back what it left on.
    g_main_state_flags &= ~(MSF_CAMERA_LOCK | MSF_INTENSITY_RAMP);
    g_spriteAnimIntensity = 0;

    // A scene moves the player by its scripts (entity state 8); stopped there,
    // the player would go on walking its moves. Back in the player's hands as
    // the scripts' own idle command (0x86) leaves them.
    Entity* player = (Entity*)&g_playerEntity;
    player->state = 1;
    player->ignore_player_flag = 0;
    player->action_behavior = 0;
    player->action_state = 0;
    player->hit_state = 0;

    // The way DebugRoomChange_Trigger goes through a door it made up.
    memcpy(s_door, record, sizeof(s_door));
    s_door[0x0B] |= 0x40;                       // no door sound
    if (scene->stay != 0 && s_foundStage == g_stageId && s_foundRoom == g_roomId) {
        s_door[0x0B] = (unsigned char)((s_door[0x0B] & 0xc0) | (s_foundCamera & 0x3f));
        memcpy(&s_door[0x0E], s_foundAt, sizeof(s_foundAt));
    }
    s_landing = scene->enemyCount != 0 ? scene : NULL;     // s_scene is this scene too
    s_landingFrames = 0;
    g_sceneSkipping = 1;
    g_sceneSkipTotal++;
    g_pendingDoorRecord = (int)s_door;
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
    Task_sleep(1);
    StMask(0, 0);
}

static Entity* skip_entity(int kind, int index)
{
    switch (kind) {
    case 0: return (Entity*)&g_playerEntity;
    case 1: return &g_EnemiesList[index];
    case 2: return (Entity*)g_omodel_table[index];
    default: return (Entity*)g_item_model_table[index];
    }
}

static void skip_restore_scripts(const SkipStop* stop)
{
    unsigned char* const rdt = (unsigned char*)g_RdtPointer;
    for (int i = 0; i < 8; i++) {
        const SkipSlot& from = stop->slots[i];
        ScdEventEntry& to = g_ScdEventTable[i];
        to.active = from.active;
        if (from.active == 0) continue;
        to.state = from.state;
        to.stackDepth = from.stackDepth;
        to.entity = skip_entity(from.kind, from.index);
        to.scriptPtr = rdt + from.script;
        for (int n = 0; n < 4; n++) {
            to.returnStack[n] = from.returns[n] != 0 ? (unsigned int)(uintptr_t)(rdt + from.returns[n]) : 0;
            to.callStack[n] = from.calls[n] != 0 ? (unsigned int)(uintptr_t)(rdt + from.calls[n]) : 0;
            to.counterStack[n] = from.counts[n];
        }
    }
}

// A stop hands the scene's scripts to people in play. A slot the room never set
// up (Barry's in Jill's hall, the scene gone off its own course) would have
// them drive an empty body. Someone else in the slot is fine: a scene can put
// its person there later (20E's Richard, after Start on its first frames).
static bool skip_enemy_is(int index, unsigned char id)
{
    return id == 0 || (index < 30 && (g_EnemiesList[index].status_flags & 1) != 0);
}

static bool skip_stop_fits(const SkipStop* stop)
{
    for (int i = 0; i < 8; i++) {
        const SkipSlot& s = stop->slots[i];
        if (s.active != 0 && s.kind == 1 && !skip_enemy_is(s.index, s.id)) return false;
    }
    for (int i = 0; i < stop->actorCount; i++) {
        const SkipActor& a = stop->actors[i];
        if (a.index != 0xff && !skip_enemy_is(a.index, a.id)) return false;
    }
    return true;
}

static void skip_open_item_screen(const SkipStop* stop)
{
    skip_restore_scripts(stop);
    g_ScdOpcodes = (unsigned char*)g_RdtPointer + stop->itemAction;
    if (*g_ScdOpcodes == 0x2d) cmd_got_item(); else cmd_room_action();
    g_message_flags |= 0x100;           // game_loop's way into the menu needs control on
    s_itemShown = 1;
}

static void skip_to_question(const SkipStop* stop)
{
    if (stop->message != SKIP_ITEM_STOP) skip_restore_scripts(stop);
    for (int i = 0; i < stop->actorCount; i++) {
        const SkipActor& a = stop->actors[i];
        Entity* e = a.index == 0xff ? (Entity*)&g_playerEntity : &g_EnemiesList[a.index];
        e->scaMatrixData.localMatrix.t[0] = a.x;
        e->scaMatrixData.localMatrix.t[1] = a.y;
        e->scaMatrixData.localMatrix.t[2] = a.z;
        e->position.x = (short)a.x;
        e->position.y = (short)a.y;
        e->position.z = (short)a.z;
        e->angle = a.yaw;
    }
    // The game's own command for a held camera.
    static unsigned char cameraCommand[2];
    cameraCommand[0] = 0x09;
    cameraCommand[1] = stop->camera;
    g_ScdOpcodes = cameraCommand;
    cmd_cut_lock_set();
    g_cutId = stop->cut;
    g_main_state_flags |= MSF_CAMERA_LOCK;

    g_message_flags = stop->flags;
    if (stop->message != SKIP_ITEM_STOP) set_message_display(stop->message, stop->pause);
    g_sceneSkipTotal++;
}

// The room is rebuilt as a later visit finds it; the enemies go back as the
// scene left them, Barry still there, the bodies where they fell. Only into an
// enemy the room made again in the same slot, once its own code has set it up.
static unsigned int skip_restore_enemies(const SkipScene* scene)
{
    unsigned int restored = 0, slots = 0;
    for (int i = 0; i < scene->enemyCount; i++) {
        const SkipEnemy& from = scene->enemies[i];
        // Only one the room set up again (cmd_enemy_set: status bit 0): a slot
        // it passed over keeps another room's leftovers, its body not loaded.
        // (g_enemy_count is no help: it reads 0 here.)
        if (from.slot >= 30 || from.id == 0 || g_EnemiesList[from.slot].id != from.id ||
            (g_EnemiesList[from.slot].status_flags & 1) == 0) continue;
        restored++;
        slots |= 1u << from.slot;
        Entity* e = &g_EnemiesList[from.slot];
        const short health = e->health;
        const unsigned char* bytes = from.bytes;
        for (unsigned int k = 0; k < sizeof(SKIP_ENEMY_KEEP) / sizeof(SKIP_ENEMY_KEEP[0]); k++) {
            memcpy((unsigned char*)e + SKIP_ENEMY_KEEP[k].at, bytes, SKIP_ENEMY_KEEP[k].length);
            bytes += SKIP_ENEMY_KEEP[k].length;
        }
        if (e->health > 0) e->health = health;      // hurt before the scene stays hurt
    }
    // For the tests: 0xE0000 + of how many, enemies in the room, put back.
    g_sceneSkipRefused[1] = 0xE0000u | ((unsigned int)scene->enemyCount << 12) |
                            ((unsigned int)g_enemy_count << 6) | restored;
    return slots;
}

// The room's objects (g_omodel_table) then its item models, by one number:
// only the room's own, the tables hold other rooms' leftovers past their counts.
static unsigned char* skip_object(int n)
{
    if (n < 9) return n < g_omodelCount ? (unsigned char*)g_omodel_table[n] : NULL;
    return n - 9 < g_ItemModelCount ? (unsigned char*)g_item_model_table[n - 9] : NULL;
}

// Where each stood at Start: the player's game, a block they pushed included.
static unsigned char s_objectsAt[17][44];
static unsigned int s_objectsNoted = 0;

// The story flags at Start (g_ScenarioFlags2, card 0x234-0x253, and
// g_ScenarioFlags, 0x2a0-0x2af).
static unsigned char s_storyAt[0x20 + 0x10];

static void skip_note_objects(void)
{
    const unsigned char* card = (const unsigned char*)&g_BioCard;
    memcpy(s_storyAt, card + 0x234, 0x20);
    memcpy(s_storyAt + 0x20, card + 0x2a0, 0x10);
    s_objectsNoted = 0;
    for (int n = 0; n < 17; n++) {
        const unsigned char* at = skip_object(n);
        if (at == NULL) continue;
        memcpy(s_objectsAt[n], at + 0x20, 32);
        memcpy(s_objectsAt[n] + 32, at + 0x6C, 12);
        s_objectsNoted |= 1u << n;
    }
}

// The rebuilt room's objects: one the scene moves goes where it leaves it; any
// other the load put somewhere else than it stood (617's block, on the spot
// the scene leaves the player) goes back. Only when the scene stays in its room.
static void skip_restore_objects(const SkipScene* scene)
{
    unsigned int moved = 0;
    for (int i = 0; i < scene->objectCount; i++) {
        const SkipObject& from = scene->objects[i];
        const int n = from.item == 0 ? from.index : 9 + from.index;
        unsigned char* to = n < 17 ? skip_object(n) : NULL;
        if (to == NULL) continue;
        memcpy(to + 0x20, from.bytes, 32);
        memcpy(to + 0x6C, from.bytes + 32, 12);
        moved |= 1u << n;
    }
    if ((s_door[0x0D] & 0xe0) != 0 || (s_door[0x0D] & 0x1f) != s_foundRoom) return;
    for (int n = 0; n < 17; n++) {
        unsigned char* to = skip_object(n);
        if (to == NULL || ((moved >> n) & 1) != 0 || ((s_objectsNoted >> n) & 1) == 0) continue;
        if (memcmp(to + 0x20, s_objectsAt[n], 32) == 0 && memcmp(to + 0x6C, s_objectsAt[n] + 32, 12) == 0) continue;
        memcpy(to + 0x20, s_objectsAt[n], 32);
        memcpy(to + 0x6C, s_objectsAt[n] + 32, 12);
    }
}

// The killed-enemy flags (g_EnemiesFlags, card 0x25c-0x27b): cmd_enemy_set
// passes over an enemy whose flag is set, so one the scene kills would not be
// in the rebuilt room at all.
#define SKIP_KILLED_FROM 0x25c
#define SKIP_KILLED_TO 0x27c

static void skip_killed_flags(const SkipScene* scene, bool set)
{
    unsigned char* card = (unsigned char*)&g_BioCard;
    for (int i = 0; i < scene->changeCount; i++) {
        const SkipChange& c = scene->changes[i];
        if (c.offset < SKIP_KILLED_FROM || c.offset >= SKIP_KILLED_TO) continue;
        card[c.offset] = set ? (unsigned char)((card[c.offset] | c.set) & ~c.clear)
                             : (unsigned char)(card[c.offset] & ~c.set);
    }
}

// room_transition_load, the old room's enemies written down (BuildEnemySnap),
// the new one not yet set up: those the scene kills load, alive; SKIP_LANDING
// marks them killed again and lays them as the scene left them.
//
// A scene that stays in its room comes back into it, so the room's enemies are
// set up from what BuildEnemySnap just wrote down (FUN_0048f330): as they were
// at Start, the spider the scene wakes still asleep, its body never loaded.
// The note is made the scene's end instead, so the room's own load sets them
// up that way and loads their bodies.
void SceneSkip_RoomLoading(void)
{
    if (s_landing == NULL) return;
    skip_killed_flags(s_landing, false);
    if ((s_door[0x0D] & 0xe0) != 0 || (s_door[0x0D] & 0x1f) != g_roomId) return;
    for (int i = 0; i < s_landing->enemyCount; i++) {
        const SkipEnemy& from = s_landing->enemies[i];
        if (from.slot >= 30) continue;
        const Entity& e = g_EnemiesList[from.slot];
        const unsigned char type = e.pad_160[1];
        if (e.id != from.id || (type & 0x80) != 0) continue;   // set up regardless
        for (int k = 0; k < 16; k++) {
            SavedEnemyState& note = g_savedEnemyStates[k];
            if (note.valid == 0 || note.roomId != g_roomId || note.enemyType != type) continue;
            // the kept bytes: status first, localMatrix from 4 (t at 24, 32), angle at 44
            int x, z;
            short angle;
            memcpy(&x, &from.bytes[24], 4);
            memcpy(&z, &from.bytes[32], 4);
            memcpy(&angle, &from.bytes[44], 2);
            note.statusFlags = (unsigned char)(from.bytes[0] & 0x0F);
            note.posX = (short)x;
            note.posZ = (short)z;
            note.angle = (unsigned short)angle;
            break;
        }
    }
}

// room_transition_load, the room up: the black lasts as long as every skip's.
void SceneSkip_HoldBlack(void)
{
    while (plat_time_ms() - s_startedMs < SKIP_BLACK_MS) Task_sleep(1);
}

static void skip_questions(void)
{
    const bool up = (g_menu_choice_id & 0x80) != 0 && g_MessageStateCounter == 4;
    if (up) {
        s_asking = 1;
    } else if (s_asking != 0 && (g_menu_choice_id & 0x80) == 0) {
        s_asking = 0;
        s_answered++;
        s_answer = (unsigned char)(g_menu_choice_id & 1);
    }
}

// Once an update, from game_loop.
void SceneSkip_Frame(void)
{
    const DWORD pad = g_pMasterInputState.joysticks[0].currPress;
    const DWORD pressed = (pad & ~s_prevPad) | (g_sceneStartLatch != 0 ? PAD_HW_PAUSE : 0);
    g_sceneStartLatch = 0;
    s_prevPad = pad;
    if (!SCENE_SKIP_ON) { (void)pressed; return; }
    g_sceneSkipRefused[2] = (unsigned int)s_state;
    skip_questions();
    switch (s_state) {
    case SKIP_FADING:
        MenuFeel_DrawFade();
        if (MenuFeel_IsBlack()) {
            const SkipScene* scene = s_scene;
            g_gamePaused = 0;
            if (s_slides != 0) {
                g_menu_choice_id = (unsigned char)(g_menu_choice_id & 0x7f);
                g_labSlidesFuncIndex = 2;       // lab_slides_finish, as after the last slide
                g_sceneSkipTotal++;
                s_state = SKIP_HOLD;
                return;
            }
            if (scene->stop != NULL && scene->stop->door[0x16] != 0) {
                // The question is in the next room (20E's Richard, asked in
                // 20D): through the scene's door, then the question there.
                skip_note_objects();
                skip_stop_scene(scene);
                s_stopAfter = scene->stop;
                s_state = SKIP_LANDING;
                skip_through_door(scene, scene->stop->door);
                return;
            }
            if (scene->stop != NULL && !skip_stop_fits(scene->stop)) {
                // Not the scene that was recorded: it carries on as it was.
                g_sceneSkipRefused[0] = 3;
                s_scene = NULL;
                MenuFeel_FadeIn();
                s_state = SKIP_SHOW;
                return;
            }
            skip_note_objects();
            skip_stop_scene(scene);
            if (scene->stop != NULL) {
                skip_to_question(scene->stop);
                s_state = SKIP_HOLD;
                return;
            }
            s_state = SKIP_LANDING;             // the fade stays black over the room load
            s_seen[0] = s_seen[1] = 0;
            s_answered = 0;
            skip_through_door(scene, scene->record);
        }
        return;
    case SKIP_LANDING:
        // The rebuilt room's own script sets its people up over its first
        // updates and then gives control back; until then it stays black, and
        // the player's pad stays out of it.
        g_PlayerDpadPressed = 0;
        g_PlayerDpadHeld = 0;
        MenuFeel_DrawFade();
        if (g_sceneSkipping != 0) return;
        if (s_stopAfter != NULL) {
            // Into the question's room: the room's own scene takes it from its
            // door, as walking in does, and asks the question itself (or opens
            // the item screen: Arrange's version, so nothing of ours opens it).
            s_stopAfter = NULL;
            s_landing = NULL;
            s_scene = NULL;
            MenuFeel_FadeIn();
            s_state = SKIP_SHOW;
            return;
        }
        if (g_message_flags == 0xffff || ++s_landingFrames >= SKIP_LANDING_UPDATES) {
            if (g_message_flags == 0xffff && s_scene != NULL) {
                // The scene's changes again: coming into the room clears some
                // flags a scene sets in it (the dining room's 0x7D), and played
                // through, no one came in. Each change is a set and a clear,
                // so making it twice changes nothing else.
                unsigned char* card = (unsigned char*)&g_BioCard;
                // A scene that stays in its room: played through, no one came
                // in, so the story flags are what they were at Start with the
                // scene's changes - not what coming in cleared (205's flag the
                // scene's first part set) or set (the dining room's on Barry
                // having left).
                if ((s_door[0x0D] & 0xe0) == 0 && (s_door[0x0D] & 0x1f) == s_foundRoom) {
                    memcpy(card + 0x234, s_storyAt, 0x20);
                    memcpy(card + 0x2a0, s_storyAt + 0x20, 0x10);
                }
                for (int i = 0; i < s_scene->changeCount; i++) {
                    const SkipChange& c = s_scene->changes[i];
                    if (c.offset >= SKIP_KILLED_FROM && c.offset < SKIP_KILLED_TO) continue;  // below
                    card[c.offset] = (unsigned char)((card[c.offset] | c.set) & ~c.clear);
                }
                skip_restore_objects(s_scene);
                // Where the scene leaves the player. Something it moved there
                // (617's block) pushes them off the spot as the room comes up;
                // played through, they stand on it.
                Entity* player = (Entity*)&g_playerEntity;
                short x, z;
                memcpy(&x, &s_door[0x0E], 2);
                memcpy(&z, &s_door[0x12], 2);
                player->scaMatrixData.localMatrix.t[0] = (int)(unsigned short)x;
                player->scaMatrixData.localMatrix.t[2] = (int)(unsigned short)z;
                player->position.x = x;
                player->position.z = z;
            }
            if (s_landing != NULL) {
                const unsigned int restored = g_message_flags == 0xffff ? skip_restore_enemies(s_landing) : 0;
                // Killed again; one loaded for it and not laid down after all
                // goes, as a later visit leaves it.
                skip_killed_flags(s_landing, true);
                for (int i = 0; i < 30; i++) {
                    Entity& e = g_EnemiesList[i];
                    if ((e.status_flags & 1) != 0 && ((restored >> i) & 1) == 0 && e.death_event_id != 0xff &&
                        Flg_ck((int)g_EnemiesFlags, e.death_event_id) != 0) e.status_flags = 0;
                }
            }
            s_landing = NULL;
            if (s_scene != NULL && (s_scene->ends & SKIP_ENDS_BARS) != 0) {
                g_main_state_flags |= MSF_INTENSITY_RAMP;
                g_spriteAnimIntensity = 0xF0;
            }
            if (s_scene != NULL && (s_scene->ends & SKIP_ENDS_CAMERA) != 0) g_main_state_flags |= MSF_CAMERA_LOCK;
            MenuFeel_FadeIn();
            s_state = SKIP_SHOW;
        }
        return;
    case SKIP_HOLD:
        g_PlayerDpadPressed = 0;                // nothing answers a question not yet seen
        MenuFeel_DrawFade();
        if (plat_time_ms() - s_startedMs >= SKIP_BLACK_MS) {
            MenuFeel_FadeIn();
            s_state = SKIP_SHOW;
        }
        return;
    case SKIP_SHOW:
        g_PlayerDpadPressed = 0;
        MenuFeel_DrawFade();
        if (!MenuFeel_Fading()) {
            s_state = SKIP_IDLE;
            s_slides = 0;
            if (s_scene != NULL && s_scene->stop != NULL && s_scene->stop->message == SKIP_ITEM_STOP) skip_open_item_screen(s_scene->stop);
        }
        return;
    default:
        break;
    }
    // A scene opening the item screen: control shows on while it is up, and
    // its closing counts as an answer, so the next Start skips what follows.
    const bool menuMode = (g_main_state_flags & 0xff00u) != 0;
    if (menuMode && s_controlOff != 0) s_itemShown = 1;
    if (s_itemShown != 0) {
        if (!menuMode) {
            s_itemShown = 0;
            s_answered++;
            s_answer = 0;
        }
        s_controlOff = 0;
        skip_note_scripts();
        return;
    }
    // Where the player stands while it is theirs: the frame a scene takes
    // control, its script may already have moved them for the scene.
    if ((g_message_flags & 0x100) != 0) {
        const Entity* player = (const Entity*)&g_playerEntity;
        s_foundAt[0] = (short)player->scaMatrixData.localMatrix.t[0];
        s_foundAt[1] = (short)player->scaMatrixData.localMatrix.t[1];
        s_foundAt[2] = (short)player->scaMatrixData.localMatrix.t[2];
        s_foundAt[3] = player->angle;
        s_foundStage = g_stageId;
        s_foundRoom = g_roomId;
        s_foundCamera = g_roomCameraId;
    }
    s_controlOff = (g_message_flags & 0x100) == 0;
    if ((g_message_flags & 0x100) != 0) {
        s_seen[0] = s_seen[1] = 0;
        s_answered = 0;
        s_asking = 0;
    }
    skip_note_scripts();
    if ((g_message_flags & 0x100) != 0) {
        s_pending = 0;
        return;
    }
    if (((pressed & PAD_HW_PAUSE) == 0 && s_pending == 0) || s_asking != 0) return;
    g_sceneSkipRefused[0] = 1;
    g_sceneSkipRefused[1] = s_seen[0];
    if (!skip_allowed()) return;
    g_sceneSkipRefused[0] = 2;
    s_slides = Re1DcSlidesShowing() ? 1 : 0;
    s_scene = s_slides != 0 ? NULL : skip_find();
    if (s_scene == NULL && s_slides == 0) return;
    if (!SKIP_QUESTION_SCENES && s_scene != NULL && skip_asks_question(s_scene)) {
        s_scene = NULL;
        s_pending = 0;
        g_sceneSkipRefused[0] = 4;              // a scene with a question: watched through, as on the DS
        return;
    }
    // Start pressed before the scene has put its people in place (20E's
    // Richard and Rebecca come in on its first updates): the skip waits for
    // them, then goes. A scene gone off its course never gets there.
    if (s_scene != NULL && s_scene->stop != NULL && s_scene->stop->door[0x16] == 0 && !skip_stop_fits(s_scene->stop)) {
        s_pending = 1;
        g_sceneSkipRefused[0] = 3;
        return;
    }
    s_pending = 0;
    g_sceneSkipRefused[0] = 0;
    s_state = SKIP_FADING;
    s_startedMs = plat_time_ms();
    g_gamePaused = 1;                           // the scene holds still while it fades
    MenuFeel_ClearFade();
    MenuFeel_FadeOut();
}

#endif // RE1DC_DIRECT_OPENING_TEST
