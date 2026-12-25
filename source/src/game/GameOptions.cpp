// GameOptions.cpp - the Game Options screen and the options it sets. Port
// addition, no original address.
//
// Opened from NEW GAME's choice on the title (TitleScreen.cpp). The screen is
// Game Config's (GameConfig.cpp) in red, without the controller: the fixed
// part - background, heading, option names, every choice unlit, the portrait
// preview's frame - is one picture, data/optionbg.pix, built by
// dreamcast/tools/make_options_assets.py, which shares the positions below.
// This file draws over it only what changes, with Game Config's small font
// (data/conffont.tim): the lit choices, the cursor, the line explaining the
// highlighted option and the portrait preview.
//
// The options are the rules a new game starts with (g_newGameOptions, kept in
// the settings file, settings_kos.cpp). A new game copies them into
// g_gameOptions (Re1DcGameOptionsStart), which is saved with the game in the
// save file's spare block - the original zeroes 0x43D..0x800 and never reads
// it - so a game keeps the rules it was started with whatever the screen says
// later. A save without them (made before them, or a PC-format preset) plays
// with the defaults. The portraits are not a game's rules: they apply at
// once.
//
// BATTLE MODE's choice opens the same screen in blue as Battle Options: the
// Battle Game's and Extreme Battle's own rules (g_newBattleOptions), with the
// rows that matter there (kBattleRows) and their own PORTRAITS
// (g_optBattlePortraits). A battle run starts with those, any other new game
// with Game Options'; neither screen changes the other's.
#include "../Globals.h"
#include "../marni/MarniSystem.h"
#include "FileLoader.h"
#include "../system/AssetPath.h"
#include "../platform/platform.h"
#include <cstdio>
#include <cstring>

#ifdef RE1DC_DIRECT_OPENING_TEST

Re1DcGameOptions g_newGameOptions = { 1, 1, 1, 0, 0, 0, 0, 0, 1, 1 };
Re1DcGameOptions g_gameOptions = { 1, 1, 1, 0, 0, 0, 0, 0, 1, 1 };
unsigned char g_optPortraits = 0;
Re1DcGameOptions g_newBattleOptions = { 1, 1, 1, 0, 0, 0, 0, 0, 1, 1 };
unsigned char g_optBattlePortraits = 0;
unsigned char g_titleDoubleAmmo = 0;
unsigned char g_rebirthSaved = 0;

void Re1DcGameOptionsDefaults(Re1DcGameOptions* options)
{
    options->difficulty = 1;
    options->enemyVariety = 1;
    options->arrangeHandgun = 1;
    options->fastDoors = 0;
    options->freeSaving = 0;
    options->doubleAmmo = 0;
    options->injuryMovement = 0;
    options->discardType = 0;
    options->grabEscape = 1;
    options->prototype = 1;
}

// The SAVING row's rule (the owner, 20 Dec 2026), for the main game:
//   1 RIBBONS - every character finds ink ribbons and the typewriter spends
//     one, Jill's first game included (the PC game gives her free saves and
//     takes the ribbons out of her rooms until the game is cleared once);
//   2 FREE - no ink ribbons in the rooms for anyone, the typewriter saves
//     without one.
//   0 - the PC game's own rule: the battle modes (their own kits) and
//     REBIRTH MODE (Deadly Silence's rules).
int Re1DcSavingRule(void)
{
    if (g_battleMode != 0 || g_extremeBattle != 0 || Rebirth_Active()) return 0;
    return g_gameOptions.freeSaving != 0 ? 2 : 1;
}

// What follows g_gameOptions: the Arrange handgun's switch (MenuData.cpp).
static void game_options_apply(void)
{
    g_optArrangeHandgun = g_gameOptions.arrangeHandgun ? 1 : 0;
}

// A character's full health, given the PC's (140 Chris, 96 Jill, 88
// Rebecca), as the Director's Cut sets it (SLUS_005.51 0x800299b4 for Chris
// and Jill, 0x80044344 for Rebecca): DIFFICULTY EASY gives its Beginner's
// 180 / 150 / 140; an Arrange game its Arrange's 100 / 70 / 64. The
// Director's Cut never has both; here Easy, the player's own choice, wins.
// Easy is Battle Options' too; Arrange's is never a battle's.
int Re1DcFullHealth(int normal)
{
    if (g_gameOptions.difficulty == 0) {
        switch (normal) {
        case 140: return 180;
        case 96:  return 150;
        case 88:  return 140;
        default:  return normal;
        }
    }
    if (Rebirth_Active()) {
        // Deadly Silence's Rebirth: its health table 0x211e0e4, column 2
        // (0x2070f28 takes it while the Rebirth bit 0x20000 is set) - Chris
        // 120, Jill 96, Rebecca 88.
        return normal == 140 ? 120 : normal;
    }
    if (g_arrangeMode != 0 && g_battleMode == 0 && g_extremeBattle == 0) {
        switch (normal) {
        case 140: return 100;
        case 96:  return 70;
        case 88:  return 64;
        default:  return normal;
        }
    }
    return normal;
}

// A new game takes the screen's options, and from the title whether it is
// the Director's Cut's green Arrange: ARRANGE MODE with RIGHT held on it
// until it turns green (TitleScreen.cpp; the Director's Cut's TITLE.EXE sets
// its flag 0x10000 the same way), which doubles the ammunition picked up.
static bool battle_run(void)
{
    return g_battleMode != 0 || g_extremeBattle != 0;
}

// Rows whose files are not on this disc (the Disc Builder adds them only
// with the game they come from): shown greyed, NOT ON THIS DISC, and off in
// play. Read once, when first wanted.
static void options_rows_on_disc(void);
static unsigned char s_rowOff[11];

void Re1DcGameOptionsStart(void)
{
    g_gameOptions = g_newGameOptions;
    if (battle_run()) {
        // Battle Options' rows; the rest, not on that screen, as by default.
        g_gameOptions = g_newBattleOptions;
        g_gameOptions.arrangeHandgun = 1;
        g_gameOptions.freeSaving = 0;
        g_gameOptions.discardType = 0;
    }
    if (Rebirth_Active()) {
        // REBIRTH MODE plays by Deadly Silence's rules, not the screen's (the
        // owner's choice): none of the port's additions, the Director's Cut's
        // Arrange game as the DS has it.
        Re1DcGameOptionsDefaults(&g_gameOptions);
        g_gameOptions.enemyVariety = 0;
        g_gameOptions.grabEscape = 0;
        g_gameOptions.prototype = 0;
    }
    options_rows_on_disc();
    if (s_rowOff[1]) g_gameOptions.enemyVariety = 0;
    if (s_rowOff[6]) g_gameOptions.injuryMovement = 0;
    if (s_rowOff[7]) g_gameOptions.grabEscape = 0;
    if (s_rowOff[8]) g_gameOptions.prototype = 0;
    g_gameOptions.doubleAmmo = (unsigned char)(g_arrangeMode != 0 && g_battleMode == 0 && g_extremeBattle == 0 &&
                                                g_titleDoubleAmmo != 0);
    g_titleDoubleAmmo = 0;
    Rebirth_NewGame();
    game_options_apply();
}

// The save file's spare block: "RO", a version, then the options. Version 2
// added doubleAmmo, 3 injuryMovement, 4 discardType, 5 grabEscape (older
// saves play with it on, the default), 6 prototype (older saves: rare), 7
// whether the game is REBIRTH MODE (the card's RUNSTAT_ARRANGE says Arrange;
// this says which of the two).
#define OPTIONS_AT      0x7F0
#define OPTIONS_VERSION 7

void Re1DcGameOptionsWrite(char* saveFile)
{
    unsigned char* p = (unsigned char*)saveFile + OPTIONS_AT;
    p[0] = 'R';
    p[1] = 'O';
    p[2] = OPTIONS_VERSION;
    p[3] = g_gameOptions.difficulty;
    p[4] = g_gameOptions.enemyVariety;
    p[5] = g_gameOptions.arrangeHandgun;
    p[6] = g_gameOptions.fastDoors;
    p[7] = g_gameOptions.freeSaving;
    p[8] = g_gameOptions.doubleAmmo;
    p[9] = g_gameOptions.injuryMovement;
    p[10] = g_gameOptions.discardType;
    p[11] = g_gameOptions.grabEscape;
    p[12] = g_gameOptions.prototype;
    p[13] = (unsigned char)(g_arrangeMode == 2 ? 1 : 0);
    Rebirth_SaveWrite(saveFile);        // its door fights and flag bank 14 (Rebirth.cpp)
}

void Re1DcGameOptionsRead(const char* saveFile, int size)
{
    const unsigned char* p = (const unsigned char*)saveFile + OPTIONS_AT;
    Re1DcGameOptionsDefaults(&g_gameOptions);
    g_rebirthSaved = 0;
    if (size >= OPTIONS_AT + 8 && p[0] == 'R' && p[1] == 'O' && p[2] >= 1) {
        g_gameOptions.difficulty = (unsigned char)(p[3] <= 2 ? p[3] : 1);
        g_gameOptions.enemyVariety = (unsigned char)(p[4] <= 2 ? p[4] : 1);
        g_gameOptions.arrangeHandgun = (unsigned char)(p[5] != 0);
        g_gameOptions.fastDoors = (unsigned char)(p[6] != 0);
        g_gameOptions.freeSaving = (unsigned char)(p[7] != 0);
        if (p[2] >= 2 && size >= OPTIONS_AT + 9) g_gameOptions.doubleAmmo = (unsigned char)(p[8] != 0);
        if (p[2] >= 3 && size >= OPTIONS_AT + 10) g_gameOptions.injuryMovement = (unsigned char)(p[9] != 0);
        if (p[2] >= 4 && size >= OPTIONS_AT + 11) g_gameOptions.discardType = (unsigned char)(p[10] <= 2 ? p[10] : 0);
        if (p[2] >= 5 && size >= OPTIONS_AT + 12) g_gameOptions.grabEscape = (unsigned char)(p[11] != 0);
        if (p[2] >= 6 && size >= OPTIONS_AT + 13) g_gameOptions.prototype = (unsigned char)(p[12] <= 2 ? p[12] : 1);
        if (p[2] >= 7 && size >= OPTIONS_AT + 14) g_rebirthSaved = (unsigned char)(p[13] != 0);
    }
    Rebirth_SaveRead(saveFile, size);
    game_options_apply();
}

// ---------------------------------------------------------------------------
// The portraits: the status screen's page (texture slot 9, loaded at power-on
// by load_global_assets) from the port's Data/Statface.tim (type A) or the
// PC's own, Data/StatfacB.tim (type B). Barry's cell (id 2) holds the
// owner's Barry in both (make_statface.py). An Extreme Battle run as Wesker,
// who plays as Chris (id 0: EntityModelLoader.cpp, costume_of), shows
// Data/StatfacW.tim instead - the port's sheet with Wesker in Chris's cell -
// or under type B Data/StatfaWB.tim, the live-action one.
// ---------------------------------------------------------------------------
static bool data_file_present(const char* name)
{
    char resolved[260];
    char normalized[260];
    const char* path = ResolveAssetRoot(name, resolved, sizeof(resolved));
    path = plat_normalize_path(path, normalized, sizeof(normalized));
    FILE* file = fopen(path, "rb");
    if (file == NULL) return false;
    fclose(file);
    return true;
}

static const char* s_portraitLoaded = NULL;     // the sheet now in slot 9

// The PORTRAITS choice for what is being played: a battle's from Battle
// Options, anything else's from Game Options.
static unsigned char portraits_type(void)
{
    return battle_run() ? g_optBattlePortraits : g_optPortraits;
}

const char* Re1DcPortraitFile(void)
{
    static const char wesker[] = GAME_DATA_ROOT "data\\statfacw.tim";
    static const char weskerB[] = GAME_DATA_ROOT "data\\statfawb.tim";
    if (g_extremeBattle != 0 && g_extremePick == 4) {
        if (portraits_type() != 0 && data_file_present(weskerB)) return weskerB;
        if (data_file_present(wesker)) return wesker;
    }
    return (portraits_type() != 0) ? GAME_DATA_ROOT "data\\statfacb.tim" : GAME_DATA_ROOT "data\\statface.tim";
}

// The sheet to load, remembered as the one in slot 9 (load_global_assets).
const char* Re1DcPortraitLoad(void)
{
    s_portraitLoaded = Re1DcPortraitFile();
    return s_portraitLoaded;
}

// The character select's cards follow the same choice
// (CharacterSelectionScreen.cpp): the port's Data/Select_b.tim or the PC's
// own, Data/SelCardB.tim - the port's when the PC's is not on the disc.
const char* Re1DcSelectCardFile(void)
{
    static const char pcCards[] = GAME_DATA_ROOT "data\\selcardb.tim";
    if (portraits_type() != 0 && data_file_present(pcCards)) return pcCards;
    return GAME_DATA_ROOT "data\\select_b.tim";
}

static void portraits_reload(void)
{
    const unsigned char bank = g_TextureBankID;
    const unsigned char page = g_TextureCurrentPage;
    LoadFile(Re1DcPortraitLoad(), g_DataBuffer, 0x20);
    LoadTexturePage(g_DataBuffer, 0x1C, 0, 9, 0, 0, 0, 0);     // as load_global_assets does
    g_TextureBankID = bank;
    g_TextureCurrentPage = page;
}

// A game starting (game_start, new or loaded): the sheet its player wants -
// Wesker's for his run, the chosen type's again after it.
void Re1DcPortraitsFollowRun(void)
{
    if (s_portraitLoaded != Re1DcPortraitFile()) portraits_reload();
}

// ---------------------------------------------------------------------------
// The screen. Positions shared with make_options_assets.py.
// ---------------------------------------------------------------------------
#define OPTIONS_ROWS    11
#define OPTIONS_ROW0    28
#define OPTIONS_PITCH   14
#define OPTIONS_BOX_X0  146
#define OPTIONS_BOX_W   52
#define OPTIONS_BOX_GAP 4
#define OPTIONS_PORTRAIT_X 258      // the picture inside the frame (256, 148)
#define OPTIONS_PORTRAIT_Y 150
#define OPTIONS_NOTE_Y  201
#define PORTRAIT_A_SLOT 30          // Extras' slots; the two screens are never up together
#define PORTRAIT_B_SLOT 31

static const unsigned char kGold[3]    = { 255, 214, 140 };
// Each screen's colours, [0] Game Options' red, [1] Battle Options' blue
// (make_options_assets.py's THEMES for the rest).
static const unsigned char kInk[2][3]     = { { 240, 222, 216 }, { 216, 228, 240 } };
static const unsigned char kLitFill[2][3] = { { 150,  32,  28 }, {  28,  62, 150 } };
static const unsigned char kLitEdge[2][3] = { { 245, 190, 178 }, { 178, 202, 245 } };
static const unsigned char kLitInk[2][3]  = { { 255, 245, 240 }, { 240, 245, 255 } };

// A greyed row's strip and ink, and what its line says it needs.
static const unsigned char kOffFill[2][3] = { { 34, 14, 12 }, { 12, 18, 34 } };
static const unsigned char kOffInk[3]     = { 120, 110, 106 };
static const char* const s_rowNeeds[OPTIONS_ROWS] = {
    "", "NEEDS THE SEGA SATURN DISC.", "NEEDS THE DIRECTOR'S CUT.", "", "", "",
    "NEEDS RESIDENT EVIL 3.", "NEEDS RESIDENT EVIL 3.", "NEEDS THE 1995 PROTOTYPE.", "", "",
};

static const char* const s_optionNames[OPTIONS_ROWS] = {
    "DIFFICULTY", "ENEMY VARIETY", "ARRANGE HANDGUN", "DOORS", "SAVING", "DISCARD TYPE", "INJURY MOVEMENT",
    "GRAB ESCAPE", "1995 PROTOTYPE", "PORTRAITS", "BLOOD COLOR",
};
static const char* const s_optionChoices[OPTIONS_ROWS][3] = {
    { "EASY", "NORMAL", "HARD" },
    { "OFF", "SOME", "ALL" },
    { "CUSTOM", "BERETTA", NULL },
    { "NORMAL", "FAST", NULL },
    { "RIBBONS", "FREE", NULL },
    { "ORIGINAL", "ASK", "AUTO" },
    { "ON", "OFF", NULL },
    { "ON", "OFF", NULL },
    { "OFF", "RARE", "ALL" },
    { "TYPE A", "TYPE B", NULL },
    { "RED", "GREEN", NULL },
};
// The line under the options, for the highlighted one: two lines at most.
static const char* const s_optionNotes[OPTIONS_ROWS][2] = {
    { "EASY: MORE HEALTH (DIRECTOR'S CUT BEGINNER).", "HARD: THE TOUGHER US DAMAGE." },
    { "SOME ENEMIES MAY BE SWAPPED FOR VARIANTS", "FROM THE SEGA SATURN VERSION." },
    { "ARRANGE ONLY: THE DIRECTOR'S CUT'S CUSTOM", "HANDGUN, OR THE BERETTA." },
    { "FAST: SHORTER DOOR ANIMATIONS BETWEEN ROOMS.", "" },
    { "RIBBONS: FIND INK RIBBONS TO SAVE. FREE: NO", "RIBBONS, THE TYPEWRITER ALWAYS SAVES." },
    { "ITEMS NO LONGER NEEDED: ORIGINAL ASKS ON THE", "STATUS SCREEN, ASK IN THE ROOM (RE2/RE3)." },
    { "ON: HURT CHARACTERS HOLD THEIR SIDE AND LIMP", "AND SLOW DOWN, AS IN RESIDENT EVIL 3." },
    { "ON: MASH BUTTONS WHEN A ZOMBIE GRABS YOU TO", "SHOVE IT OFF BEFORE IT BITES (RE3)." },
    { "EARLY LOOKS OF FIVE ENEMIES FROM THE 1995", "PROTOTYPE. RARE: ONE OR TWO A PLAYTHROUGH." },
    { "PORTRAITS AND SELECT CARDS: TYPE A THE NEW", "ONES, TYPE B THE PC'S ORIGINALS." },
    { "GREEN: THE RED BLOOD TURNS GREEN, AS DEADLY", "SILENCE'S BLOOD COLOR OPTION. EVERY MODE." },
};

// Battle Options' rows, as the rows above: DIFFICULTY, ENEMY VARIETY, DOORS,
// INJURY MOVEMENT, GRAB ESCAPE, 1995 PROTOTYPE, PORTRAITS (make_options_assets.py
// BATTLE_ROWS). Each screen's order: 1995 PROTOTYPE under ENEMY VARIETY, clear of
// the portrait's frame, which its third choice would run into lower down.
#define BATTLE_ROWS 8
static const unsigned char kBattleRows[BATTLE_ROWS] = { 0, 1, 8, 3, 6, 7, 10, 9 };
static const unsigned char kGameRows[OPTIONS_ROWS] = { 0, 1, 8, 2, 3, 4, 5, 6, 7, 10, 9 };

static int s_optionsBattle = 0;         // the screen up: 0 Game Options, 1 Battle Options
static int s_optionsCursor = 0;
static int s_optionsWho = 0;            // the preview's character: 0 Chris, 1 Jill

void GameOptions_SetBattle(int battle)
{
    s_optionsBattle = battle != 0;
}

static int options_rows(void) { return s_optionsBattle ? BATTLE_ROWS : OPTIONS_ROWS; }

// The screen's row `line` as a row of the tables above.
static int option_row(int line) { return s_optionsBattle ? kBattleRows[line] : kGameRows[line]; }

static Re1DcGameOptions* options_shown(void) { return s_optionsBattle ? &g_newBattleOptions : &g_newGameOptions; }
static unsigned char* portraits_shown(void) { return s_optionsBattle ? &g_optBattlePortraits : &g_optPortraits; }

static int option_count(int row) { return s_optionChoices[row][2] != NULL ? 3 : 2; }

static int option_value(int row)
{
    const Re1DcGameOptions* o = options_shown();
    switch (row) {
    case 0:  return o->difficulty;
    case 1:  return o->enemyVariety;
    case 2:  return o->arrangeHandgun ? 0 : 1;
    case 3:  return o->fastDoors;
    case 4:  return o->freeSaving;
    case 5:  return o->discardType;
    case 6:  return o->injuryMovement ? 0 : 1;
    case 7:  return o->grabEscape ? 0 : 1;
    case 8:  return o->prototype;
    case 10: return g_optBloodGreen ? 1 : 0;
    default: return *portraits_shown();
    }
}

static void option_set(int row, int value)
{
    Re1DcGameOptions* o = options_shown();
    const unsigned char v = (unsigned char)value;
    switch (row) {
    case 0:  o->difficulty = v; break;
    case 1:  o->enemyVariety = v; break;
    case 2:  o->arrangeHandgun = (unsigned char)(v == 0); break;
    case 3:  o->fastDoors = v; break;
    case 4:  o->freeSaving = v; break;
    case 5:  o->discardType = v; break;
    case 6:  o->injuryMovement = (unsigned char)(v == 0); break;
    case 7:  o->grabEscape = (unsigned char)(v == 0); break;
    case 8:  o->prototype = v; break;
    case 10: g_optBloodGreen = v; break;
    default: *portraits_shown() = v; break;
    }
}

static bool options_file_exists(const char* path)
{
    char resolved[260];
    char normalized[260];
    const char* filePath = ResolveAssetRoot(path, resolved, sizeof(resolved));
    filePath = plat_normalize_path(filePath, normalized, sizeof(normalized));
    FILE* file = fopen(filePath, "rb");
    if (file == NULL) return false;
    fclose(file);
    return true;
}

static void options_rows_on_disc(void)
{
    static unsigned char read = 0;
    if (read) return;
    read = 1;
    s_rowOff[1] = !options_file_exists(GAME_DATA_ROOT "enemy\\em1016.emd") &&
                  !options_file_exists(GAME_DATA_ROOT "enemy\\em1018.emd");
    s_rowOff[2] = !options_file_exists(GAME_DATA_ROOT "arrange\\files.txt");
    s_rowOff[6] = !options_file_exists(GAME_DATA_ROOT "players\\injury0.emr");
    s_rowOff[7] = !options_file_exists(GAME_DATA_ROOT "players\\grab0.emr");
    s_rowOff[8] = !options_file_exists(GAME_DATA_ROOT "enemy\\proto\\em1000.emd");
}

int GameOptions_Available(void)
{
    return options_file_exists(GAME_DATA_ROOT "data\\optionbg.pix") &&
           options_file_exists(GAME_DATA_ROOT "data\\conffont.tim");
}

int BattleOptions_Available(void)
{
    return options_file_exists(GAME_DATA_ROOT "data\\battlebg.pix") &&
           options_file_exists(GAME_DATA_ROOT "data\\conffont.tim");
}

static void portrait_page(const char* file, int slot)
{
    if (!options_file_exists(file)) return;
    const unsigned char bank = g_TextureBankID;
    const unsigned char page = g_TextureCurrentPage;
    LoadFile(file, g_TimImageBuffer__bitmap, 0x20);
    LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, slot, 4, 0, 0, 0);
    g_TextureBankID = bank;
    g_TextureCurrentPage = page;
}

void GameOptions_Open(void)
{
    portrait_page(GAME_DATA_ROOT "data\\statface.tim", PORTRAIT_A_SLOT);
    portrait_page(GAME_DATA_ROOT "data\\statfacb.tim", PORTRAIT_B_SLOT);
    LoadFile(s_optionsBattle ? GAME_DATA_ROOT "data\\battlebg.pix" : GAME_DATA_ROOT "data\\optionbg.pix",
             g_TimImageBuffer__bitmap, 0x20);
    display_image(0, g_TimImageBuffer__bitmap, 320, 240);
    ConfigFont_Load();
    options_rows_on_disc();
    s_optionsCursor = 0;
    s_optionsWho = (int)((plat_time_ms() >> 3) & 1);   // Chris or Jill, for this visit
}

extern void Re1DcSettingsSave(void);

void GameOptions_Close(void)
{
    ConfigFont_Free();
    cleanup_texture_slot(PORTRAIT_A_SLOT);
    cleanup_texture_slot(PORTRAIT_B_SLOT);
    // The status screen's sheet as the choices now ask (a run starting
    // checks again, Re1DcPortraitsFollowRun).
    Re1DcPortraitsFollowRun();
    Re1DcSettingsSave();
}

int GameOptions_Update(void)
{
    const DWORD pressed = g_PlayerPadPressed;
    const int cursor = s_optionsCursor;
    const int rows = options_rows();
    if (pressed & 0x1000) s_optionsCursor = (s_optionsCursor + rows - 1) % rows;
    if (pressed & 0x4000) s_optionsCursor = (s_optionsCursor + 1) % rows;
    if (s_optionsCursor != cursor) MenuFeel_Sound(MENU_SOUND_CURSOR);
    if ((pressed & 0xA000) && s_rowOff[option_row(s_optionsCursor)]) {
        MenuFeel_Sound(MENU_SOUND_CANCEL);       // not on this disc
    } else if (pressed & 0xA000) {
        const int row = option_row(s_optionsCursor);
        const int n = option_count(row);
        const int before = option_value(row);
        int after = before + ((pressed & 0x8000) ? -1 : 1);
        if (after < 0) after = 0;
        if (after > n - 1) after = n - 1;
        if (after != before) {
            option_set(row, after);
            MenuFeel_Sound(MENU_SOUND_CURSOR);
        }
    }
    if (pressed & 0x0840) {                     // cancel, or Start / Y
        MenuFeel_Sound(MENU_SOUND_CANCEL);
        return 0;
    }
    GameOptions_Draw();
    return 1;
}

void GameOptions_Draw(void)
{
    const int c = s_optionsBattle;
    for (int line = 0; line < options_rows(); line++) {
        const int row = option_row(line);
        const short y = (short)(OPTIONS_ROW0 + line * OPTIONS_PITCH);
        if (s_rowOff[row]) {
            // greyed: the strip covered, the name dim, NOT ON THIS DISC for the choices
            ConfigFont_Rect(8, (short)(y - 2), 304, 14, kOffFill[c][0], kOffFill[c][1], kOffFill[c][2]);
            ConfigFont_Text(s_optionNames[row], 24, y, kOffInk[0], kOffInk[1], kOffInk[2]);
            ConfigFont_Text("NOT ON THIS DISC", OPTIONS_BOX_X0, y, kOffInk[0], kOffInk[1], kOffInk[2]);
        }
        if (line == s_optionsCursor) {
            const unsigned char r = (unsigned char)MenuFeel_Pulse(kGold[0]);
            const unsigned char g = (unsigned char)MenuFeel_Pulse(kGold[1]);
            const unsigned char b = (unsigned char)MenuFeel_Pulse(kGold[2]);
            ConfigFont_Rect(8, (short)(y - 2), 304, 1, r, g, b);
            ConfigFont_Rect(8, (short)(y + 11), 304, 1, r, g, b);
            ConfigFont_Rect(8, (short)(y - 2), 1, 14, r, g, b);
            ConfigFont_Rect(311, (short)(y - 2), 1, 14, r, g, b);
            ConfigFont_Text(">", 12, y, r, g, b);
            ConfigFont_Text(s_optionNames[row], 24, y, r, g, b);
        }
        if (s_rowOff[row]) continue;
        const int lit = option_value(row);
        const short x = (short)(OPTIONS_BOX_X0 + lit * (OPTIONS_BOX_W + OPTIONS_BOX_GAP));
        const char* word = s_optionChoices[row][lit];
        ConfigFont_Rect(x, (short)(y - 1), OPTIONS_BOX_W, 12, kLitFill[c][0], kLitFill[c][1], kLitFill[c][2]);
        ConfigFont_Rect(x, (short)(y - 1), OPTIONS_BOX_W, 1, kLitEdge[c][0], kLitEdge[c][1], kLitEdge[c][2]);
        ConfigFont_Rect(x, (short)(y + 10), OPTIONS_BOX_W, 1, kLitEdge[c][0], kLitEdge[c][1], kLitEdge[c][2]);
        ConfigFont_Rect(x, (short)(y - 1), 1, 12, kLitEdge[c][0], kLitEdge[c][1], kLitEdge[c][2]);
        ConfigFont_Rect((short)(x + OPTIONS_BOX_W - 1), (short)(y - 1), 1, 12,
                        kLitEdge[c][0], kLitEdge[c][1], kLitEdge[c][2]);
        ConfigFont_Text(word, (short)(x + OPTIONS_BOX_W / 2 - ConfigFont_Width(word) / 2), y,
                        kLitInk[c][0], kLitInk[c][1], kLitInk[c][2]);
    }
    for (int line = 0; line < 2; line++) {
        const int noteRow = option_row(s_optionsCursor);
        const char* note = s_rowOff[noteRow] ? (line == 0 ? s_rowNeeds[noteRow] : "ADD IT WITH THE DISC BUILDER.")
                                             : s_optionNotes[noteRow][line];
        ConfigFont_Text(note, (short)(160 - ConfigFont_Width(note) / 2),
                        (short)(OPTIONS_NOTE_Y + line * 11), kInk[c][0], kInk[c][1], kInk[c][2]);
    }
    // The preview: the status screen's 30x30 portrait at one and a half
    // times, Chris (0,0) or Jill (32,0) of the 64x64 page.
    const int slot = (*portraits_shown() != 0) ? PORTRAIT_B_SLOT : PORTRAIT_A_SLOT;
    display_texture_rect(slot, OPTIONS_PORTRAIT_X, OPTIONS_PORTRAIT_Y, 45, 45,
                         (short)(s_optionsWho * 32), 0, 30, 30, 128, 2);
}

#endif // RE1DC_DIRECT_OPENING_TEST
