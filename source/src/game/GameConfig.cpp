// GameConfig.cpp - the Game Config screen. Port addition, no original address.
//
// Opened from the Dreamcast title menu (TitleScreen.cpp). The fixed part of
// the screen - background, heading, the controller with a line from each
// control, the setting names and every choice in its unlit state - is one
// picture, data/configbg.pix, built by dreamcast/tools/make_config_assets.py.
// This file draws over it only what changes: the label at the end of each
// controller line (they follow the control type), the lit choice of each
// setting, the lit volume steps and the cursor. The positions here are shared
// with that tool.
//
// All of it is drawn from one small sheet, data/conffont.tim: a fixed-width
// alphabet, and a solid block that is stretched into the boxes and bars.
//
// The settings are the g_opt* globals. Leaving the screen writes them to the
// memory card's settings file if they changed (dreamcast/port/settings_kos.cpp).
#include "../Globals.h"
#include "../marni/MarniSystem.h"
#include "FileLoader.h"
#include "../system/AssetPath.h"
#include "../platform/platform.h"
#include <cstdio>
#include <cstring>

#ifdef RE1DC_DIRECT_OPENING_TEST

#define CONFIG_FONT_SLOT 14
#define CONFIG_ROWS      8
#define CONFIG_ROW0      119        // y of the first setting's text
#define CONFIG_PITCH     13
#define CONFIG_CARD_ROW  7          // MEMORY CARD: opens the memory card screen (CardSelect.cpp)
static int s_configCard = 0;        // that screen is up in this one's place

// Colours as they appear on screen; the sprite multiplier is half of each
// (128 leaves the sheet's white unchanged).
struct ConfigColour { unsigned char r, g, b; };
static const ConfigColour kInk      = { 215, 232, 220 };
static const ConfigColour kGold     = { 255, 236, 130 };
static const ConfigColour kLitFill  = {  40, 120,  96 };
static const ConfigColour kLitEdge  = { 190, 225, 200 };
static const ConfigColour kLitInk   = { 245, 255, 245 };
static const ConfigColour kStepLit  = { 120, 215, 170 };

static int s_configCursor = 0;

static void config_text(const char* text, short x, short y, const ConfigColour& colour)
{
    for (; *text != 0; text++, x += 6) {
        int c = (unsigned char)*text;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c <= ' ' || c > '^') continue;
        const int cell = c - 32;
        display_texture_rect_rgb(CONFIG_FONT_SLOT, x, y, 6, 11,
                                 (short)((cell % 16) * 8), (short)((cell / 16) * 12), 6, 11,
                                 (unsigned char)(colour.r / 2), (unsigned char)(colour.g / 2),
                                 (unsigned char)(colour.b / 2), 2);
    }
}

static short config_text_width(const char* text)
{
    return (short)(strlen(text) * 6);
}

// A flat rectangle, stretched from the solid block in the sheet's last cell.
static void config_rect(short x, short y, short w, short h, const ConfigColour& colour)
{
    display_texture_rect_rgb(CONFIG_FONT_SLOT, x, y, w, h, 122, 38, 4, 8,
                             (unsigned char)(colour.r / 2), (unsigned char)(colour.g / 2),
                             (unsigned char)(colour.b / 2), 2);
}

static void config_frame(short x, short y, short w, short h, const ConfigColour& colour)
{
    config_rect(x, y, w, 1, colour);
    config_rect(x, (short)(y + h - 1), w, 1, colour);
    config_rect(x, y, 1, h, colour);
    config_rect((short)(x + w - 1), y, 1, h, colour);
}

// What each control does under each control type, in the order the picture's
// lines are listed: L, stick, d-pad, Start on the left; R, Y, B, A, X on the
// right. input_kos.cpp is where the types are carried out.
static const char* const s_configLabels[4][9] = {
    { "MAP  L", "MOVE  STICK", "MOVE  D-PAD", "PAUSE  START",
      "R  AIM", "Y  STATUS", "B  RUN / CANCEL", "A  ACTION / FIRE", "X  RELOAD" },
    { "MAP  L", "MOVE  STICK", "MOVE  D-PAD", "PAUSE  START",
      "R  AIM", "Y  STATUS", "B  RELOAD", "A  ACTION / FIRE", "X  RUN / CANCEL" },
    { "AIM  L", "MOVE  STICK", "MOVE  D-PAD", "PAUSE  START",
      "R  FIRE", "Y  STATUS", "B  RUN / CANCEL", "A  ACTION", "X  RELOAD" },
    { "AIM  L", "MOVE  STICK", "MOVE  D-PAD", "PAUSE  START",
      "R  FIRE", "Y  STATUS", "B  RELOAD", "A  ACTION", "X  RUN / CANCEL" },
};
static const short s_configLabelY[9] = { 28, 46, 64, 98, 28, 42, 56, 76, 96 };

static const char* const s_configRowNames[CONFIG_ROWS] = {
    "CONTROL TYPE", "AUTO AIM", "QUICK TURN", "RELOAD BUTTON", "SOUND",
    "MUSIC VOLUME", "EFFECTS VOLUME", "MEMORY CARD",
};
static const char* const s_configChoices[5][2] = {
    { "", "" }, { "ON", "OFF" }, { "ON", "OFF" }, { "ON", "OFF" }, { "STEREO", "MONO" },
};

// Which of a two-way setting's boxes is lit: 0 = the left one.
static int config_choice(int row)
{
    switch (row) {
    case 1:  return g_aimReticleEnabled != 0 ? 0 : 1;
    case 2:  return g_optQuickTurn    != 0 ? 0 : 1;
    case 3:  return g_optReloadButton != 0 ? 0 : 1;
    default: return g_optSoundMono    != 0 ? 1 : 0;
    }
}

static void config_change(int row, int step)
{
    switch (row) {
    case 0: g_optControlType = (g_optControlType + 4 + step) & 3; break;
    // Auto aim is the original's own switch for the aim's turn to the nearest
    // enemy in front (g_aimReticleEnabled, on in the shipped game).
    case 1: g_aimReticleEnabled = (step < 0) ? 1 : 0; break;
    case 2: g_optQuickTurn    = (step < 0) ? 1 : 0; break;
    case 3: g_optReloadButton = (step < 0) ? 1 : 0; break;
    case 4: g_optSoundMono    = (step < 0) ? 0 : 1; break;
    case 5:
        g_optMusicVolume += step;
        if (g_optMusicVolume < 0)  g_optMusicVolume = 0;
        if (g_optMusicVolume > 10) g_optMusicVolume = 10;
        break;
    case 6:
        g_optEffectsVolume += step;
        if (g_optEffectsVolume < 0)  g_optEffectsVolume = 0;
        if (g_optEffectsVolume > 10) g_optEffectsVolume = 10;
        break;
    }
}

static bool config_file_exists(const char* path)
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

// The screen can be offered: both of its files are on the disc.
int GameConfig_Available(void)
{
    return config_file_exists(GAME_DATA_ROOT "data\\configbg.pix") &&
           config_file_exists(GAME_DATA_ROOT "data\\conffont.tim");
}

// The small font (data/conffont.tim), shared with the Extras screens
// (Extras.cpp): load it before drawing with it, free it when leaving.
void ConfigFont_Load(void)
{
    const unsigned char bank = g_TextureBankID;
    const unsigned char page = g_TextureCurrentPage;
    LoadFile(GAME_DATA_ROOT "data\\conffont.tim", g_TimImageBuffer__bitmap, 0x20);
    LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, CONFIG_FONT_SLOT, 4, 0, 0, 0);
    g_TextureBankID = bank;
    g_TextureCurrentPage = page;
}

void ConfigFont_Free(void)
{
    cleanup_texture_slot(CONFIG_FONT_SLOT);
}

void ConfigFont_Text(const char* text, short x, short y, unsigned char r, unsigned char g, unsigned char b)
{
    const ConfigColour colour = { r, g, b };
    config_text(text, x, y, colour);
}

void ConfigFont_Rect(short x, short y, short w, short h, unsigned char r, unsigned char g, unsigned char b)
{
    const ConfigColour colour = { r, g, b };
    config_rect(x, y, w, h, colour);
}

short ConfigFont_Width(const char* text)
{
    return config_text_width(text);
}

// Put the screen up in place of the caller's picture. The caller restores its
// own picture after GameConfig_Update reports the screen closed.
void GameConfig_Open(void)
{
    LoadFile(GAME_DATA_ROOT "data\\configbg.pix", g_TimImageBuffer__bitmap, 0x20);
    display_image(0, g_TimImageBuffer__bitmap, 320, 240);
    ConfigFont_Load();
    s_configCursor = 0;
    s_configCard = 0;
}

extern void Re1DcSettingsSave(void);

void GameConfig_Close(void)
{
    ConfigFont_Free();
    Re1DcSettingsSave();
}

// One update of the screen: input, then drawing. Returns 0 once it is left
// (the caller keeps calling GameConfig_Draw while it fades the screen out).
// Moving and changing a value click (cursor.wav), as the status screen does;
// leaving plays cancel.wav (MenuFeel.cpp).
int GameConfig_Update(void)
{
    if (s_configCard) {
        if (CardSelect_Update() == 0) {
            CardSelect_Close();
            s_configCard = 0;
            LoadFile(GAME_DATA_ROOT "data\\configbg.pix", g_TimImageBuffer__bitmap, 0x20);
            display_image(0, g_TimImageBuffer__bitmap, 320, 240);
        }
        return 1;
    }
    const DWORD pressed = g_PlayerPadPressed;
    const int cursor = s_configCursor;
    if (pressed & 0x1000) s_configCursor = (s_configCursor + CONFIG_ROWS - 1) % CONFIG_ROWS;
    if (pressed & 0x4000) s_configCursor = (s_configCursor + 1) % CONFIG_ROWS;
    if (s_configCursor != cursor) MenuFeel_Sound(MENU_SOUND_CURSOR);
    if (s_configCursor == CONFIG_CARD_ROW && (pressed & (0xA000 | 0x0080)) != 0 && CardSelect_Available()) {
        MenuFeel_Sound(MENU_SOUND_DECIDE);
        CardSelect_Open(1);
        s_configCard = 1;
        CardSelect_Draw();
        return 1;
    }
    if ((pressed & 0xA000) && s_configCursor != CONFIG_CARD_ROW) {
        const int before[7] = { g_optControlType, g_aimReticleEnabled, g_optQuickTurn, g_optReloadButton,
                                g_optSoundMono, g_optMusicVolume, g_optEffectsVolume };
        config_change(s_configCursor, (pressed & 0x8000) ? -1 : 1);
        const int after[7] = { g_optControlType, g_aimReticleEnabled, g_optQuickTurn, g_optReloadButton,
                               g_optSoundMono, g_optMusicVolume, g_optEffectsVolume };
        if (memcmp(before, after, sizeof(before)) != 0) MenuFeel_Sound(MENU_SOUND_CURSOR);
    }
    if (pressed & 0x0840) {                     // cancel, or Start / Y
        MenuFeel_Sound(MENU_SOUND_CANCEL);
        return 0;
    }
    GameConfig_Draw();
    return 1;
}

void GameConfig_Draw(void)
{
    if (s_configCard) {
        CardSelect_Draw();
        return;
    }
    // The controller's labels for the chosen type.
    const char* const* labels = s_configLabels[g_optControlType & 3];
    for (int i = 0; i < 9; i++) {
        const char* label = labels[i];
#ifdef RE1DC_DIRECT_OPENING_TEST
        // REBIRTH MODE: L is the quick knife under types A and B (the map
        // shortcut is off there; RebirthPlayer.cpp) - the owner's call, 19 Nov 2026.
        if (i == 0 && (g_optControlType & 3) < 2 && Rebirth_Active()) label = "KNIFE  L";
#endif
        const short x = (i < 4) ? (short)(104 - config_text_width(label)) : 216;
        config_text(label, x, s_configLabelY[i], kInk);
    }

    for (int row = 0; row < CONFIG_ROWS; row++) {
        const short y = (short)(CONFIG_ROW0 + row * CONFIG_PITCH);
        if (row == s_configCursor) {
            const ConfigColour pulse = { (unsigned char)MenuFeel_Pulse(kGold.r),
                                         (unsigned char)MenuFeel_Pulse(kGold.g),
                                         (unsigned char)MenuFeel_Pulse(kGold.b) };
            config_frame(8, (short)(y - 1), 304, 13, pulse);
            config_text(">", 14, y, pulse);
            config_text(s_configRowNames[row], 26, y, pulse);
        }
        if (row == 0) {
            char name[8];
            sprintf(name, "TYPE %c", 'A' + (g_optControlType & 3));
            config_text(name, (short)(229 - config_text_width(name) / 2), y, kLitInk);
        } else if (row <= 4) {
            const int lit = config_choice(row);
            const short x = (short)(lit == 0 ? 176 : 232);
            const char* word = s_configChoices[row][lit];
            config_rect(x, y, 50, 12, kLitFill);
            config_frame(x, y, 50, 12, kLitEdge);
            config_text(word, (short)(x + 25 - config_text_width(word) / 2), (short)(y + 1), kLitInk);
        } else if (row == CONFIG_CARD_ROW) {
            extern int Re1DcCardInUse(void);
            const int slot = Re1DcCardInUse();
            char name[12];
            if (slot < 0) strcpy(name, "NONE");
            else sprintf(name, "VMU %c-%d", 'A' + slot / 2, slot % 2 + 1);
            config_text(name, (short)(229 - config_text_width(name) / 2), y, kLitInk);
        } else {
            const int level = (row == 5) ? g_optMusicVolume : g_optEffectsVolume;
            for (int step = 0; step < level; step++) {
                config_rect((short)(177 + step * 11), (short)(y + 3), 7, 6, kStepLit);
            }
        }
    }
}

#endif // RE1DC_DIRECT_OPENING_TEST
