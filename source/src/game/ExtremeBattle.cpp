// ExtremeBattle.cpp - Extreme Battle, after Resident Evil 2's. Port addition,
// no original address.
//
// The title's BATTLE MODE -> EXTREME BATTLE (TitleScreen.cpp) sets
// g_extremeBattle and starts a new game as usual. The run is RE1 played
// backwards through the real rooms, in three stages (the design is
// Research/RE2_Extreme_Battle/DESIGN.md):
//
//  1. the laboratory, from the Tyrant's room (513) up to the fountain lift;
//  2. the caves and the guardhouse, ending on the battery lift up to the
//     garden;
//  3. the mansion: find the four chemicals, then out of the front doors.
//
// Unlike the Battle Game (BattleMode.cpp), which plays its own copies of
// rooms in a fixed order, Extreme Battle plays the PC's rooms with their own
// doors; what makes them a battle (no story scenes, the run's enemies and
// supplies) is set here as the run goes.
//
// Built so far: the start - the character's kit in hands of eight slots,
// the Tyrant's room, the briefing over black - and the run's clock.
#include "../Globals.h"
#include "PrintText.h"
#include <stdlib.h>
#include <string.h>

#ifdef RE1DC_DIRECT_OPENING_TEST

extern void Flg_on(int baseAddr, unsigned int bitIndex);    // 0x00473ef0 (CmdFunctions.cpp)
extern void FUN_00473f10(int* baseAddr, unsigned int bitIndex);  // clears a flag (CmdFunctions.cpp)
extern unsigned int Flg_ck(int baseAddr, unsigned int bitIndex);

int           g_extremeBattle = 0;
unsigned char g_extremeLevel = 1;      // 1..3
unsigned int  g_extremeTime = 0;       // the run's time so far, 1/60 s

// The kits (DESIGN.md, "Starting kits"): {item, count} pairs ending in 0.
// Every kit ends with the level's ink ribbons (5 / 3 / 1), put in by
// Extreme_NewGame.
static const unsigned char s_kitChris[] = {
    ITEM_BERETTA, 15, ITEM_SHOTGUN, 7, ITEM_FLAMETHROWER, 100,
    ITEM_CLIP, 30, ITEM_SHELLS, 14, ITEM_FIRST_AID_SPRAY, 1, 0,
};
// Rebecca's handgun is Arrange's Beretta (item 4: Re1DcArrangeHandgunActive,
// MenuData.cpp), as the user chose.
static const unsigned char s_kitRebecca[] = {
    ITEM_COLT_PYTHON_DUM, 15, ITEM_SHOTGUN, 7, ITEM_CLIP, 30, ITEM_SHELLS, 14,
    ITEM_FIRST_AID_SPRAY, 1, ITEM_FIRST_AID_SPRAY, 1, ITEM_GREEN_HERB, 1, 0,
};
// Barry's and Wesker's, as PLAYER SELECT lists them (DESIGN.md): Barry the
// magnum and its rounds; Wesker the knife, a Beretta and three sprays.
static const unsigned char s_kitBarry[] = {
    ITEM_COLT_PYTHON_MAG, 6, ITEM_BERETTA, 15, ITEM_MAGNUM_ROUNDS, 12, ITEM_CLIP, 30,
    ITEM_FIRST_AID_SPRAY, 1, 0,
};
static const unsigned char s_kitWesker[] = {
    ITEM_KNIFE, 0, ITEM_BERETTA, 15, ITEM_CLIP, 30,
    ITEM_FIRST_AID_SPRAY, 1, ITEM_FIRST_AID_SPRAY, 1, ITEM_FIRST_AID_SPRAY, 1, 0,
};
static const unsigned char s_kitJill[] = {
    ITEM_BERETTA, 15, ITEM_BAZOOKA_EXPLOSIVE, 6, ITEM_EXPLOSIVE_ROUNDS, 6,
    ITEM_ACID_ROUNDS, 6, ITEM_FLAME_ROUNDS, 6, ITEM_FIRST_AID_SPRAY, 1, 0,
};

// Story flags for single rooms: on while the player is in that room, off
// everywhere else, set just before the room's start-up script reads them
// (Extreme_RoomStart). {stage, room, bank (0 g_ScenarioFlags, 1
// g_ScenarioFlags2), flag}.
//  0-37 the lab's Tyrant fight is over: in the Tyrant's room (5-13) Wesker
//       lies dead and the scene with him and the Tyrant does not start
//       (ROOM5130's start-up script), and in the room before it (5-14)
//       Wesker does not walk ahead. Left on in the rest of the lab, it
//       brings the self-destruct escape's zombies and scenes.
//  1-37, 1-38 in Plant 42's room (4-0C): the plant and its vines are there
//       to fight, with no scene (clear, it grabs the player and the partner
//       runs in; ROOM40C0's start-up script).
//  1-00, 1-02, 1-03 in the second-visit main hall (6-06): none of its three
//       scenes (Wesker and the partner on the return, ROOM6060).
//  0-0F in the tiger statue room (6-0D): the blue jewel is in, the statue
//       has turned and its Wind Crest - a chemical's spot - can be taken
//       (ROOM60D0; 0-0E is the red jewel's side).
struct ExtremeRoomFlag {
    unsigned char stage, room, bank, flag;
};
static const ExtremeRoomFlag s_roomFlags[] = {
    { 4, 0x13, 0, 0x37 },
    { 4, 0x14, 0, 0x37 },
    { 3, 0x0C, 1, 0x37 },
    { 3, 0x0C, 1, 0x38 },
    { 5, 0x06, 1, 0x00 },
    { 5, 0x06, 1, 0x02 },
    { 5, 0x06, 1, 0x03 },
    { 5, 0x0D, 0, 0x0F },
};

// Story flags set for the whole run, at its start: {bank (0 g_ScenarioFlags,
// 1 g_ScenarioFlags2, as the room scripts number them), flag, value}. A
// script's bit_test passes when the flag differs from its third byte
// (cmd_bit_test returns flag ^ value, and `if` runs on nonzero).
//  1-C0 set: no partner follows (Chris's Rebecca: ROOM5140/5150/50C0/5050
//       place her and start her scenes while it is clear).
//  1-4B clear: the other S.T.A.R.S. member is not in the lab (ROOM5020/5000
//       place Jill while it is set).
//  0-1B, 0-1C, 0-1D set: the wolf and eagle medals are in the fountain and
//       it is drained (ROOM3050: its used_item_tests set 1B/1C, and both set
//       drains it, 1D). Stage 2 starts riding its lift up from the lab into
//       the basin, so it must be drained: without them the room came up full
//       with the player standing in it - its walls and the steps out are
//       switched by these - and there was no way out.
//  0-30 set: the winch lift between the Falls (3-02) and the courtyard pool
//       (3-01) waits at the bottom, as the original leaves it once the
//       player has ridden it down to the caves (ROOM3010's event 8 sets it,
//       ROOM3020's ride up clears it). Clear, it was up in the courtyard and
//       the Falls had no way up to it. The pool itself stays full (0-2F
//       clear): drained, ROOM3020 pours its water down the caves' ladder the
//       player climbs out by - full is how the original has it whenever the
//       caves are reached.
//  0-44 set: the guardhouse corridor's door into Plant 42's room (4-08 door
//       3) is there. Clear, ROOM4080 puts "It won't move at all. It seems
//       to be obstructed from the opposite side." in its place; the
//       original sets it only once the player is inside that room
//       (ROOM40C0's start-up script), reached the other way, through the
//       aqua ring - so the run's only way to the battery was shut.
//  0-21 set: that corridor's number panel is solved (InteractiveScreen.cpp,
//       passcode_panel_animation_finish), so its locked side door (4-08
//       door 1) opens as every door does in RE2's mode.
//  0-3D set: the caves' boulder (2-0B) has already rolled. ROOM30B0 is the
//       only room that reads it: clear, the room is set for the chase from
//       the Falls side, with collision boxes 0 and 1 standing across the
//       passage the run comes up from the tiger's cave - an invisible wall
//       (emulator: stopped at z 8920). Set, its start-up script turns those
//       boxes off (boundary_set), as after the chase.
//  1-47 set: the hexagonal crank has been turned in 2-07 (ROOM3070's event
//       sets it when the crank is used at its hole); only that room reads it,
//       and clear, its way on to the Falls stays shut.
struct ExtremeFlag {
    unsigned char bank, flag, value;
};
static const ExtremeFlag s_startFlags[] = {
    { 1, 0xC0, 1 },
    { 1, 0x4B, 0 },
    { 0, 0x1B, 1 },
    { 0, 0x1C, 1 },
    { 0, 0x1D, 1 },
    { 0, 0x30, 1 },
    { 0, 0x44, 1 },
    { 0, 0x21, 1 },
    { 0, 0x3D, 1 },
    { 1, 0x47, 1 },
};

static void extreme_flag(unsigned char bank, unsigned char flag, unsigned char value)
{
    int* base = (int*)(bank == 0 ? g_ScenarioFlags : g_ScenarioFlags2);
    if (value != 0) Flg_on((int)base, flag);
    else FUN_00473f10(base, flag);
}

// Where the run starts: the Tyrant's room (stage 5 room 13), at the back of
// the lab in front of the tank he breaks out of (his enemy_set there: x
// 10700, z 7000, facing 0xC00 - towards +z), facing the same way.
#define EXTREME_START_STAGE 4
#define EXTREME_START_ROOM  0x13
#define EXTREME_START_X     10700
#define EXTREME_START_Z     9000
#define EXTREME_START_ANGLE 0xC00
#define EXTREME_START_CAMERA 2          // RC5132: the tank in view (the room changes camera only on crossing its zones)
static int s_startCamera = 0;

// The briefing, typed over black as the first room loads (DESIGN.md,
// "Text"), then the first stage's goal.
static constexpr auto s_extremeBriefing = STR(
    "\\s\\nRaccoon Forest,\\nJuly 1998.\\pT"
    "\\s\\nUmbrella's secret laboratory\\nlies beneath the Spencer\\nmansion.\\pT"
    "\\s\\nIts researchers are dead,\\nbut their work is not.\\pT"
    "\\s\\nThe T-virus was never stored\\nin one place.\\pT"
    "\\s\\nIts four components are\\nhidden somewhere inside\\nthe mansion.\\pT"
    "\\s\\nFind all four and combine\\nthem into a complete sample.\\pT"
    "\\s\\nThen get out of that\\nmansion alive.\\pT"
    "\\s\\nWhatever Umbrella created\\nis still down there\\nwith you...\\pT"
    "\\s\\nEscape the laboratory!\\dT");

bool Extreme_LoadingMessage(void)
{
    if (g_extremeBattle == 0 || (g_main_state_flags & MSF_CONTINUE_GAME) != 0) return false;
    set_message_display(0x5b, 0);
    g_MessagePtr = (unsigned char*)s_extremeBriefing.bytes;
    return true;
}

// The stages. A stage ends on reaching the next one's first area: the lab
// on the fountain lift up into the courtyard (stage 3 of the PC's numbering,
// index 2), the caves and guardhouse on the battery lift up to the garden.
// Each end is shown over the paused room as RE2 does: STAGE CLEAR,
// the clear time, and the next goal (DESIGN.md, "Stage goals").
static unsigned char s_extremeStage = 1;        // 1..3
static unsigned int  s_extremeSplit[4];         // the time each stage ended at
static int           s_roomUpdates = 0;         // updates since the room came up
static unsigned char s_lastStage = 0xFF, s_lastRoom = 0xFF;
static unsigned char s_clearText[160];
// The id the stage messages are shown under (their text replaced): any global
// message but the loading ones, 0x5B..0x5D, which a button press cuts short
// without giving the game its message flags back (main_loop).
#define EXTREME_MESSAGE_ID 0x43
static unsigned char s_goalPending = 0;          // STAGE CLEAR is up; the goal follows

static const char* const s_stageGoal[4] = {
    "", "Escape the laboratory!", "Find a way back to the mansion!", "Obtain the 4 chemicals!",
};

// The time as the Battle Game's clock writes it: 05'32".
static int extreme_put_time(unsigned char* out, int at, unsigned int time)
{
    const unsigned int seconds = time / 60;
    const unsigned int minutes = seconds / 60 > 99 ? 99 : seconds / 60;
    out[at++] = pft_detail::encodeChar((unsigned char)('0' + minutes / 10));
    out[at++] = pft_detail::encodeChar((unsigned char)('0' + minutes % 10));
    out[at++] = pft_detail::encodeChar(0x27);
    out[at++] = pft_detail::encodeChar((unsigned char)('0' + (seconds % 60) / 10));
    out[at++] = pft_detail::encodeChar((unsigned char)('0' + seconds % 10));
    out[at++] = pft_detail::encodeChar('"');
    return at;
}

static int extreme_put_text(unsigned char* out, int at, const char* text)
{
    while (*text != 0 && at < (int)sizeof(s_clearText) - 16) out[at++] = pft_detail::encodeChar((unsigned char)*text++);
    return at;
}

// STAGE CLEAR for the stage just ended, with its time, then the next goal,
// each page waiting for the action button.
static void extreme_stage_clear(void)
{
    s_extremeSplit[s_extremeStage] = g_extremeTime;
    s_extremeStage++;
    int at = 0;
    at = extreme_put_text(s_clearText, at, "STAGE CLEAR!");
    s_clearText[at++] = 0x02;                                   // new line
    at = extreme_put_text(s_clearText, at, "CLEAR TIME  ");
    at = extreme_put_time(s_clearText, at, g_extremeTime);
    s_clearText[at++] = 0x01;                                   // the end,
    s_clearText[at++] = 0x00;                                   // on the button
    set_message_display(EXTREME_MESSAGE_ID, 0xff);
    g_MessagePtr = s_clearText;
    s_goalPending = 1;
}

// The next stage's goal, once STAGE CLEAR has been dismissed.
static void extreme_stage_goal(void)
{
    int at = 0;
    s_clearText[at++] = 0x02;
    at = extreme_put_text(s_clearText, at, s_stageGoal[s_extremeStage]);
    s_clearText[at++] = 0x01;
    s_clearText[at++] = 0x00;
    set_message_display(EXTREME_MESSAGE_ID, 0xff);
    g_MessagePtr = s_clearText;
    s_goalPending = 0;
}

// The four chemicals (DESIGN.md, "Vials"): one always in the lesson room
// (7-0C, Yawn's second fight), the other three in 3 of 7 rooms picked at
// random as the run starts. In those rooms one of the room's own pick-ups
// becomes the chemical (Extreme_RoomItem), so the spot is one the player can
// reach - and keeps whatever guards it (the crow gallery's switches, the
// armor room's vents). The lesson room has no pick-up of its own: it gets a
// new one on the floor where Yawn is placed (Extreme_RoomPlace). Until the
// vial model is made the chemicals borrow the lab's bottles (MenuData.cpp,
// Re1DcApplyExtremeItems).
struct ExtremeChemSpot {
    unsigned char stage, room, item;    // the room's pick-up that becomes the chemical (0: a new one)
};
static const ExtremeChemSpot s_chemSpots[8] = {
    { 6, 0x0C, 0 },                     // lesson room (always)
    { 5, 0x17, ITEM_STAR_CREST },       // crow gallery
    { 5, 0x0D, ITEM_WIND_CREST },       // tiger statue room (turned: s_roomFlags)
    { 5, 0x0F, ITEM_MUSIC_NOTES },      // bar
    { 5, 0x19, ITEM_MAGNUM_ROUNDS },    // 1F study
    { 6, 0x05, ITEM_SUN_CREST },        // armor room
    { 6, 0x15, ITEM_SHELLS },           // trophy room
    { 6, 0x1C, ITEM_DESK_KEY },         // B1 kitchen
};
static const unsigned char s_chemicals[4] = { ITEM_UMB_NO2, ITEM_UMB_NO4, ITEM_UMB_NO7, ITEM_UMB_NO13 };
static unsigned char s_chemAt[8];       // the chemical each spot holds this run, 0 none

static void extreme_roll_chemicals(void)
{
    unsigned char order[4] = { 0, 1, 2, 3 };
    for (int i = 3; i > 0; i--) {
        const int j = rand() % (i + 1);
        const unsigned char t = order[i]; order[i] = order[j]; order[j] = t;
    }
    unsigned char spots[7] = { 1, 2, 3, 4, 5, 6, 7 };
    for (int i = 6; i > 0; i--) {
        const int j = rand() % (i + 1);
        const unsigned char t = spots[i]; spots[i] = spots[j]; spots[j] = t;
    }
    memset(s_chemAt, 0, sizeof(s_chemAt));
    s_chemAt[0] = s_chemicals[order[0]];
    for (int i = 0; i < 3; i++) s_chemAt[spots[i]] = s_chemicals[order[i + 1]];
}

// The chemical this room's spot holds this run, or 0.
static int extreme_room_spot(void)
{
    for (int i = 0; i < 8; i++) {
        if (s_chemAt[i] != 0 && s_chemSpots[i].stage == g_stageId && s_chemSpots[i].room == g_roomId) return i;
    }
    return -1;
}

// The lesson room's new pick-up: a record laid out as cmd_item_model_set's
// operands from +2 (zone x/z/w/d, item, count, model slot, parent, model
// position, ... +0x14 its taken flag, +0x15 the check's probe flags), on the
// floor where its Yawn stands. Its taken flag is one of g_roomItemsFlags'
// that no room uses.
#define EXTREME_LESSON_FLAG  0xF8
#define EXTREME_PICKUP_SLOT  0x17       // the room action table's last entry
#define EXTREME_PICKUP_MODEL 7          // an item model slot the room leaves empty
static unsigned char s_lessonRecord[0x18];


// ---------------------------------------------------------------------------
// The end of the run (DESIGN.md, "The final fight" and "The front doors").
// Entering the second-visit main hall (6-06) with all four chemicals - mixed
// or not - brings the heliport Tyrant (id 0x10) up through the floor: its own
// eruption entrance, placed by an enemy_set built here as the technician's is
// (Extreme_RoomPlace). While it lives every way out of the hall is shut
// (Extreme_DoorHeld, from door_try_enter). It dies to any weapon: below 201
// health it plays its rocket-launcher death (Extreme_FinalTyrant, from
// tyrant_update) instead of waiting for the rocket. The front doors (the
// hall's room action 3, taken over here) then end the run once the sample
// is mixed: the last STAGE CLEAR, the ending, and back to BATTLE MODE.
// ---------------------------------------------------------------------------
#define EXTREME_TYRANT_FLAG 241                 // its killed flag: no room uses it
#define EXTREME_HALL_STAGE  5
#define EXTREME_HALL_ROOM   0x06
static unsigned char s_tyrantHere = 0;          // the Tyrant was placed in the hall this visit
static unsigned char s_ending = 0;              // 1 STAGE CLEAR up, 2 the ending up, 3 done

static constexpr auto s_msgNoSample  = STR("I can't leave without\\nthe T-virus sample.");
static constexpr auto s_msgPartial   = STR("The sample isn't\\ncomplete yet.");
static constexpr auto s_msgMixFirst  = STR("I should finish mixing\\nthe sample first.");
static constexpr auto s_msgCantLeave = STR("I can't turn my back\\non it now!");
static constexpr auto s_msgEnding = STR(
    "\\s\\nMission complete!!\\pT"
    "\\s\\nThe T-virus sample is secure.\\pT"
    "\\s\\nWith it, the world will learn\\nwhat Umbrella has been hiding...\\pT"
    "\\s\\nCONGRATULATIONS\\p ");

static void extreme_say(const unsigned char* text)
{
    set_message_display(EXTREME_MESSAGE_ID, 0xff);
    g_MessagePtr = (unsigned char*)text;
}

// How many of the four the player holds: a chemical counts one, the 2/4 and
// 3/4 samples two and three, the T-virus four.
static int extreme_chemicals_held(bool* mixed)
{
    int n = 0;
    *mixed = false;
    for (int i = 0; i < 8; i++) {
        switch (g_ItemsSlots[i].Id) {
        case ITEM_UMB_NO2: case ITEM_UMB_NO4: case ITEM_UMB_NO7: case ITEM_UMB_NO13: n += 1; break;
        case ITEM_YELLOW6: n += 2; break;
        case ITEM_NP003: n += 3; break;
        case ITEM_VJOLT: n += 4; *mixed = true; break;
        default: break;
        }
    }
    return n;
}

static bool extreme_in_hall(void)
{
    return g_extremeBattle != 0 && g_stageId == EXTREME_HALL_STAGE && g_roomId == EXTREME_HALL_ROOM;
}

static bool extreme_tyrant_dead(void)
{
    return Flg_ck((int)g_EnemiesFlags, EXTREME_TYRANT_FLAG) != 0;
}

// Room_LoadEnemySoundBanks: the Tyrant is about to be placed in this room.
bool Extreme_HallTyrantComing(void)
{
    bool mixed;
    return extreme_in_hall() && !extreme_tyrant_dead() && extreme_chemicals_held(&mixed) >= 4;
}

// tyrant_update: the hall's Tyrant takes its rocket death below 201 health.
bool Extreme_FinalTyrant(const Entity* e)
{
    return extreme_in_hall() && e->death_event_id == EXTREME_TYRANT_FLAG;
}

// door_try_enter: no way out of the hall while the Tyrant lives.
bool Extreme_DoorHeld(void)
{
    if (!extreme_in_hall() || s_tyrantHere == 0 || extreme_tyrant_dead()) return false;
    if ((g_menu_choice_id & 0x80) == 0) extreme_say(s_msgCantLeave.bytes);
    return true;
}

static void extreme_place_tyrant(void)
{
    bool mixed;
    s_tyrantHere = 0;
    if (extreme_tyrant_dead() || extreme_chemicals_held(&mixed) < 4) return;
    if ((g_EnemiesList[0].status_flags & 1) != 0) return;     // the slot is taken
    static unsigned char set[0x16];
    memset(set, 0, sizeof(set));
    set[0] = 0x1B;
    set[1] = 0x10;                        // the heliport Tyrant
    set[2] = 0x00;
    set[3] = EXTREME_TYRANT_FLAG;
    set[4] = 0x01;
    set[5] = 0x02;
    const unsigned short angle = 0x400, x = 22000, z = 12000;  // the middle of the floor, in the entrances' view
    set[8] = (unsigned char)angle;  set[9] = (unsigned char)(angle >> 8);
    set[12] = (unsigned char)x;     set[13] = (unsigned char)(x >> 8);
    set[16] = (unsigned char)z;     set[17] = (unsigned char)(z >> 8);
    set[0x12] = 0x00;
    set[0x15] = 0x00;
    unsigned char* saved = g_ScdOpcodes;
    g_ScdOpcodes = set;
    cmd_enemy_set();
    g_ScdOpcodes = saved;
    s_tyrantHere = 1;
}

// The front doors (room action 3): only they end the run.
static void extreme_front_doors(void)
{
    const int x = g_playerEntity.scaMatrixData.localMatrix.t[0];
    const int z = g_playerEntity.scaMatrixData.localMatrix.t[2];
    if (x < 14600 || x > 19800 || z < 800 || z > 3600) return;
    if ((g_PlayerDpadPressed & 0x80) == 0 || (g_menu_choice_id & 0x80) != 0) return;
    if ((g_message_flags & 0x104) != 0x104) return;
    bool mixed;
    const int held = extreme_chemicals_held(&mixed);
    if (held < 4) {
        extreme_say(held == 0 ? s_msgNoSample.bytes : s_msgPartial.bytes);
        return;
    }
    if (!extreme_tyrant_dead()) {
        extreme_say(s_msgCantLeave.bytes);
        return;
    }
    if (!mixed) {
        extreme_say(s_msgMixFirst.bytes);
        return;
    }
    s_ending = 1;
    extreme_stage_clear();
    s_goalPending = 0;
}

// The player's slots: eight for everyone, as in RE2's Extreme Battle. The
// status screen sizes the inventory from the character (MainMenu.cpp);
// Chris's slots seven and eight run on into Rebecca's, as Jill's do.
bool Extreme_EightSlots(void)
{
    return g_extremeBattle != 0;
}

// A new run: the kit in hand, the Tyrant's room. Called by InitializeGame
// after the new game's own setup (InitPlayerData).
void Extreme_NewGame(void)
{
    g_arrangeMode = 0;
    g_extremeTime = 0;
    s_extremeStage = 1;
    s_goalPending = 0;
    s_ending = 0;
    s_tyrantHere = 0;
    extreme_roll_chemicals();
    memset(s_extremeSplit, 0, sizeof(s_extremeSplit));
    if (g_extremeLevel < 1 || g_extremeLevel > 3) g_extremeLevel = 1;
    ItemSlot* hands = g_ItemsSlots;
    for (int i = 0; i < 8; i++) {
        hands[i].Id = 0;
        hands[i].qty = 0;
    }
    memset(g_itemboxSlots, 0, sizeof(g_itemboxSlots));
    // (Rebecca's eight slots hold her two herbs as one: the ribbons take the last.)
    const int who = g_playerEntity.id & 3;
    // Wesker plays as Chris (id 0) in his own body (EntityModelLoader.cpp,
    // costume_of); Barry is id 2.
    const unsigned char* kit = (g_extremePick == 4) ? s_kitWesker : (who == CHAR_JILL) ? s_kitJill :
                               (who == 3) ? s_kitRebecca : (who == 2) ? s_kitBarry : s_kitChris;
    static const short health[4] = { 140, 96, 140, 88 };
    // Battle Options' DIFFICULTY EASY: the Director's Cut's Beginner health
    // (GameOptions.cpp, Re1DcFullHealth).
    g_playerEntity.health = (short)Re1DcFullHealth(health[who]);
    g_PlayerHealthCopy = g_playerEntity.health;
    int slot = 0;
    for (; kit[slot * 2] != 0 && slot < 7; slot++) {
        hands[slot].Id = kit[slot * 2];
        hands[slot].qty = kit[slot * 2 + 1];
    }
    static const unsigned char ribbons[4] = { 0, 5, 3, 1 };
    hands[slot].Id = ITEM_INK_RIBBONS;
    hands[slot].qty = ribbons[g_extremeLevel];
    slot++;
    g_TotalHeldItems = (unsigned char)slot;
    g_ItemSlotsBitmask = 0;
    for (int i = 0; i < slot; i++) {
        g_ItemSlotIndices[i] = (unsigned char)i;
        g_ItemSlotsBitmask |= 1u << i;
    }
    g_EquippedItemId = 0;                       // empty-handed, as a new game starts
    g_playerEntity.equippedWeaponId = 0;
    for (unsigned int i = 0; i < sizeof(s_startFlags) / sizeof(s_startFlags[0]); i++) {
        extreme_flag(s_startFlags[i].bank, s_startFlags[i].flag, s_startFlags[i].value);
    }
    // The lab terminal's first door released (JOHN / ADA / MOLE, ComputerLab.cpp
    // cl_cmd_unlock: lock 0x25): the visual data room's door in 5-03, which
    // ROOM5030's start-up script turns into a locked message while it is clear.
    // Its other door (0x26, the MO disk room) stays locked, as the user chose.
    Flg_on((int)g_LocksFlags, 0x25);
    g_stageId = EXTREME_START_STAGE;
    g_roomId = EXTREME_START_ROOM;
    g_playerEntity.position.x = EXTREME_START_X;
    g_playerEntity.position.z = EXTREME_START_Z;
    g_playerEntity.directionAngle = EXTREME_START_ANGLE;
    s_startCamera = EXTREME_START_CAMERA;
}

// The camera the run's first room starts on, once (RoomInit.cpp); 0 after.
int Extreme_StartCamera(void)
{
    const int camera = (g_extremeBattle != 0) ? s_startCamera : 0;
    s_startCamera = 0;
    return camera;
}

// Before a room's start-up script runs (room_set): its story flags.
void Extreme_RoomStart(void)
{
    if (g_extremeBattle == 0) return;
    const int n = (int)(sizeof(s_roomFlags) / sizeof(s_roomFlags[0]));
    for (int i = 0; i < n; i++) extreme_flag(s_roomFlags[i].bank, s_roomFlags[i].flag, 0);
    // No radio call from Brad: bank-1 flag 2F is "Brad is calling" - the
    // second-visit mansion's rooms (ROOM6000/6020/6030) play his call
    // (voice 0x85) when it is set, then clear it. Kept clear before every
    // room's script, whatever raised it.
    extreme_flag(1, 0x2F, 0);
    for (int i = 0; i < n; i++) {
        if (s_roomFlags[i].stage == g_stageId && s_roomFlags[i].room == g_roomId) {
            extreme_flag(s_roomFlags[i].bank, s_roomFlags[i].flag, 1);
        }
    }
}

// A room's pick-up as its start-up script places it (cmd_item_model_set;
// op is the command, item id at +10, count at +11): the run's own items in
// place of the story's.
//  Plant 42's room (4-0C): the fireplace's Helmet Key is the battery for
//  the lift up to the garden (DESIGN.md, "Battery").
// False when the pick-up has no place in Extreme Battle and is left out: as
// in RE2's mode a room holds only supplies - ammunition, ink ribbons, herbs
// and sprays - and the run's own items, the battery (Plant 42's fireplace)
// and the chemicals (their spots). Keys, crests, files, maps, weapons and the
// lab's own bottles (which would pass for the chemicals) are not there.
bool Extreme_RoomItem(unsigned char* op)
{
    if (g_extremeBattle == 0) return true;
    if (g_stageId == 3 && g_roomId == 0x0C && op[10] == ITEM_HELMET_KEY) {
        op[10] = ITEM_BATTERY;
        op[11] = 1;
        return true;
    }
    // An MO disk (the user's choice) is ammunition for the character's
    // strongest gun, a normal pick-up's amount: shells for Chris and Rebecca,
    // explosive rounds for Jill, magnum rounds for Barry, clips for Wesker.
    if (op[10] == ITEM_MO_DISK) {
        const int who = g_playerEntity.id & 3;
        if (g_extremePick == 4)      { op[10] = ITEM_CLIP;             op[11] = 15; }
        else if (who == CHAR_JILL)   { op[10] = ITEM_EXPLOSIVE_ROUNDS; op[11] = 6; }
        else if (who == 2)           { op[10] = ITEM_MAGNUM_ROUNDS;    op[11] = 6; }
        else                         { op[10] = ITEM_SHELLS;           op[11] = 7; }
        return true;
    }
    const int spot = extreme_room_spot();
    if (spot > 0 && op[10] == s_chemSpots[spot].item) {
        op[10] = s_chemAt[spot];
        op[11] = 1;
        return true;
    }
    // The Black Tiger's cave keeps its knife: the web over the way on is cut
    // only by the knife, fire or grenades (SpiderWeb.cpp), and a character
    // without them would be shut in.
    if (g_stageId == 2 && g_roomId == 0x0C && op[10] == ITEM_KNIFE) return true;
    const unsigned char item = op[10];
    return (item >= ITEM_CLIP && item <= ITEM_FLAME_ROUNDS) || item == ITEM_INK_RIBBONS ||
           (item >= ITEM_FIRST_AID_SPRAY && item <= ITEM_MIX_2GREEN_RED && item != ITEM_SERUM);
}

// The Black Tiger's cave (2-0C): the run comes in from 2-0D through door 1,
// where the room's web stands (ROOM30C0's enemy_set, killed flag 0x8A, and
// its scripts switch door 1 off until the flag is up). In Extreme Battle the
// web stands over the way on instead - door 0, to 2-0B - so the fight cannot
// be walked past: it has to be cut or burnt (SpiderWeb.cpp, knife and fire
// only). The same web, so its model loads as the room loads it: its
// enemy_set is moved before it runs (Extreme_EnemySet) to 1500 behind where
// the player comes in from 2-0B (10700, 12500) - as it stands 1500 behind
// the arrival from 2-0D - facing the other way. Door 1 is switched back on
// and door 0 off until the flag is up.
#define EXTREME_TIGER_WEB_FLAG 0x8A
static unsigned char s_webDoorHandler = 0;      // door 0's room action handler, while switched off

static bool extreme_in_tiger_cave(void)
{
    return g_stageId == 2 && g_roomId == 0x0C;
}

// cmd_enemy_set, before it reads its operands (op is the command).
void Extreme_EnemySet(unsigned char* op)
{
    if (g_extremeBattle == 0 || !extreme_in_tiger_cave()) return;
    if (op[1] != 0x13 || op[3] != EXTREME_TIGER_WEB_FLAG) return;
    const unsigned short angle = 0x0400, x = 10700, z = 14000;
    op[8] = (unsigned char)angle;  op[9] = (unsigned char)(angle >> 8);
    op[12] = (unsigned char)x;     op[13] = (unsigned char)(x >> 8);
    op[16] = (unsigned char)z;     op[17] = (unsigned char)(z >> 8);
}

// After the cave's start-up script: the doors the other way round.
static void extreme_web_doors(void)
{
    s_webDoorHandler = 0;
    if (Flg_ck((int)g_EnemiesFlags, EXTREME_TIGER_WEB_FLAG) != 0) return;   // gone already
    g_RoomActionTable[1 * 0xC] = 1;                 // door 1: door_try_enter again
    g_RoomActionTable[1 * 0xC + 1] = 0x81;
    s_webDoorHandler = g_RoomActionTable[0];
    g_RoomActionTable[0] = 0;
}

// Once an update in the tiger's cave: door 0 back once the web is gone.
static void extreme_web_door(void)
{
    if (s_webDoorHandler != 0 && Flg_ck((int)g_EnemiesFlags, EXTREME_TIGER_WEB_FLAG) != 0) {
        g_RoomActionTable[0] = s_webDoorHandler;
        s_webDoorHandler = 0;
    }
}

// After a room's start-up script (room_set): the run's own new pick-ups.
void Extreme_RoomPlace(void)
{
    if (g_extremeBattle == 0) return;
    if (extreme_in_tiger_cave()) {
        extreme_web_doors();
        return;
    }
    if (extreme_in_hall()) {
        extreme_place_tyrant();
        g_RoomActionTable[3 * 0xC] = 0;          // the front doors are the run's (extreme_front_doors)
        return;
    }
    if (extreme_room_spot() != 0) return;
    if (Flg_ck((int)g_roomItemsFlags, EXTREME_LESSON_FLAG) == 0) return;     // taken
    unsigned char* r = s_lessonRecord;
    memset(r, 0, sizeof(s_lessonRecord));
    const unsigned short x = 12500, z = 10650, w = 1000, d = 1000;
    r[0] = (unsigned char)x; r[1] = (unsigned char)(x >> 8);
    r[2] = (unsigned char)z; r[3] = (unsigned char)(z >> 8);
    r[4] = (unsigned char)w; r[5] = (unsigned char)(w >> 8);
    r[6] = (unsigned char)d; r[7] = (unsigned char)(d >> 8);
    r[8] = s_chemAt[0];
    r[9] = 1;
    r[10] = EXTREME_PICKUP_MODEL;
    r[11] = 0xFF;
    r[0x14] = EXTREME_LESSON_FLAG;
    r[0x15] = 0x81;
    unsigned char* model = (unsigned char*)g_item_model_table[EXTREME_PICKUP_MODEL];
    if (model != NULL) {
        model[0] = 0;
        model[0x86] = 0;
        model[0x87] = 0;
    }
    unsigned char* entry = &g_RoomActionTable[EXTREME_PICKUP_SLOT * 0xC];
    memset(entry, 0, 0xC);
    entry[0] = 4;                                   // room_check_actions[4]: a pick-up
    entry[1] = r[0x15];
    *(unsigned short*)(entry + 4) = EXTREME_PICKUP_MODEL;
    *(unsigned short*)(entry + 6) = EXTREME_LESSON_FLAG;
    *(unsigned char**)(entry + 8) = r;
    if (entry > (unsigned char*)g_RoomActionTail) g_RoomActionTail = entry;
}

// Once an update, from game_loop while the room runs: the run's clock and
// the end of a stage.
void Extreme_Update(void)
{
    if (g_extremeBattle == 0) return;
    if ((g_main_state_flags & MSF_PLAYER_DEAD) == 0 && g_extremeTime < 0x7FFFFFF0) {
        g_extremeTime += 2;                                     // 30 updates a second
    }
    if (g_stageId != s_lastStage || g_roomId != s_lastRoom) {
        s_lastStage = g_stageId;
        s_lastRoom = g_roomId;
        s_roomUpdates = 0;
    }
    s_roomUpdates++;
    if (extreme_in_tiger_cave()) extreme_web_door();
    // Stage 1 ends in the courtyard (stage index 2), once the room is up, no
    // message is showing and the game is running freely again: the ride up
    // is a scripted scene across two rooms, which clears g_message_flags'
    // 0x04 (enemies and messages) and 0x100 (the player's control).
    // Stage 2 ends in the garden (3-00), reached from the Falls only by the
    // battery lift: the water gate path stays shut, the pool never drained.
    const bool stageEnd = (s_extremeStage == 1 && g_stageId == 2) ||
                          (s_extremeStage == 2 && g_stageId == 2 && g_roomId == 0x00);
    if (s_ending != 0) {
        // The run's end: STAGE CLEAR, then the ending, then BATTLE MODE.
        if ((g_menu_choice_id & 0x80) != 0) return;
        if (s_ending == 1) {
            s_ending = 2;
            extreme_say(s_msgEnding.bytes);
        } else if (s_ending == 2) {
            s_ending = 3;
            g_titleBattleReturn = 1;
            g_resetGameFlag = 1;
        }
        return;
    }
    if (stageEnd && s_roomUpdates > 15 && (g_menu_choice_id & 0x80) == 0 &&
        (g_message_flags & 0x104) == 0x104) {
        extreme_stage_clear();
    } else if (s_goalPending != 0 && (g_menu_choice_id & 0x80) == 0) {
        extreme_stage_goal();
    } else if (extreme_in_hall()) {
        extreme_front_doors();
    }
}

#endif // RE1DC_DIRECT_OPENING_TEST
