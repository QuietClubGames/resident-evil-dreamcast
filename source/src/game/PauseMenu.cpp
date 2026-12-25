// PauseMenu.cpp - the Dreamcast's pause screen. Port addition, no original
// address.
//
// Start during play pauses the game (input_kos.cpp reports Start as
// PAD_HW_PAUSE while a game runs; Y keeps the status screen). The scene stays
// on screen, frozen and dimmed, under PAUSED in the title menu's lettering
// (data/menufont.tim); A brings up the choices, sliding up and fading in:
// RESUME, GAME CONFIG, EXIT GAME. Start or B goes back. GAME CONFIG opens the
// title's Game Config screen in place of the scene (GameConfig.cpp); its
// settings are the game's own globals, so they apply the moment they change
// and are saved to the card as it closes. EXIT GAME asks first, then returns
// to the title - a Battle Game or Extreme Battle to its BATTLE MODE menu.
//
// While paused, game_loop runs no room script, enemy, player or clock
// (g_gamePaused) and the pad reaches nothing but this screen, and the sound
// is held where it is: every sound playing as it opens stops advancing and
// carries on from that point on resuming (Re1DcAudioHold, audio_kos.cpp),
// while the screen's own clicks still play. Game Config lets the game's
// sound go on, so a volume change is heard.
#include "../Globals.h"
#include "FileLoader.h"
#include "../system/AssetPath.h"
#include "../platform/platform.h"
#include "../marni/MarniXInput.h"
#include <cstdio>
#include <cstring>

#ifdef RE1DC_DIRECT_OPENING_TEST

int g_gamePaused = 0;               // game_loop holds the game while set
int g_pauseHidesScene = 0;          // Game Config is up: no scene drawn
int g_pauseConfigOpen = 0;          // Game Config is up: the pad reaches it

#define PAUSE_FONT_SLOT  13         // free during play (the status screen's map pages use 12-15 when it is up)
#define PAUSE_CELL_W     18         // menufont.tim's cells, as the title's (TitleScreen.cpp)
#define PAUSE_CELL_H     13
#define PAUSE_SPACE      6
#define PAUSE_SLIDE      12         // updates the choices take to come in
#define PAUSE_ENTRIES    3

enum PauseState {
    PAUSE_CLOSED,
    PAUSE_TITLE,                    // PAUSED
    PAUSE_CHOICES,                  // RESUME / GAME CONFIG / EXIT GAME
    PAUSE_CONFIRM,                  // EXIT GAME? NO / YES
    PAUSE_TO_CONFIG,                // fading to Game Config
    PAUSE_CONFIG,
    PAUSE_FROM_CONFIG,              // fading back from it
    PAUSE_EXITING,                  // fading to the title
};

static int s_state = PAUSE_CLOSED;
static int s_cursor = 0;
static int s_confirm = 0;           // 0 NO, 1 YES
static int s_slide = 0;             // updates since the choices were asked for
static int s_font = 0;              // menufont.tim loaded
static DWORD s_prevPad = 0;
static unsigned char s_glyphLeft[26];
static unsigned char s_glyphWidth[26];

static const char* const s_entries[PAUSE_ENTRIES] = { "RESUME", "GAME CONFIG", "EXIT GAME" };

static void pause_measure(const unsigned char* tim)
{
    const unsigned int clutBytes = (unsigned int)tim[8] | ((unsigned int)tim[9] << 8) |
                                   ((unsigned int)tim[10] << 16) | ((unsigned int)tim[11] << 24);
    const unsigned char* block = tim + 8 + clutBytes;
    const int rowBytes = (block[8] | (block[9] << 8)) * 2;
    const int rows = block[10] | (block[11] << 8);
    const unsigned char* texels = block + 12;
    for (int glyph = 0; glyph < 26; glyph++) {
        const int x0 = (glyph % 13) * PAUSE_CELL_W;
        const int y0 = (glyph / 13) * PAUSE_CELL_H;
        int left = PAUSE_CELL_W, right = -1;
        for (int y = 0; y < PAUSE_CELL_H && y0 + y < rows; y++) {
            for (int x = 0; x < PAUSE_CELL_W; x++) {
                const int px = x0 + x;
                if ((px >> 1) >= rowBytes) break;
                const unsigned char pair = texels[(y0 + y) * rowBytes + (px >> 1)];
                if (((px & 1) ? (pair >> 4) : (pair & 15)) == 0) continue;
                if (x < left) left = x;
                if (x > right) right = x;
            }
        }
        s_glyphLeft[glyph] = (unsigned char)((right < 0) ? 0 : left);
        s_glyphWidth[glyph] = (unsigned char)((right < 0) ? 0 : right - left + 1);
    }
}

static void pause_font_load(void)
{
    s_font = 0;
    const unsigned char bank = g_TextureBankID;
    const unsigned char page = g_TextureCurrentPage;
    if (LoadFile(GAME_DATA_ROOT "data\\menufont.tim", g_TimImageBuffer__bitmap, 0x20) == 0xFFFFFFFFu) return;
    pause_measure((const unsigned char*)g_TimImageBuffer__bitmap);
    LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, PAUSE_FONT_SLOT, 4, 0, 0, 0);
    g_TextureBankID = bank;
    g_TextureCurrentPage = page;
    s_font = (g_TexturePageSRV[PAUSE_FONT_SLOT + 0xF] != NULL) ? 1 : 0;
}

static short pause_width(const char* text)
{
    short width = 0;
    for (; *text != 0; text++) {
        if (*text >= 'A' && *text <= 'Z') width += (short)(s_glyphWidth[*text - 'A'] + 1);
        else width += PAUSE_SPACE;
    }
    return (short)(width > 0 ? width - 1 : 0);
}

// `text` centred on x 160, in menufont.tim's letters at `shade` (128 = as drawn).
static void pause_text(const char* text, short y, int shade)
{
    if (!s_font) return;
    if (shade < 0) shade = 0;
    if (shade > 255) shade = 255;
    short x = (short)(160 - pause_width(text) / 2);
    for (; *text != 0; text++) {
        if (*text < 'A' || *text > 'Z') {
            x += PAUSE_SPACE;
            continue;
        }
        const int glyph = *text - 'A';
        const short width = s_glyphWidth[glyph];
        if (width != 0) {
            display_texture_rect(PAUSE_FONT_SLOT, x, y, width, PAUSE_CELL_H,
                                 (short)((glyph % 13) * PAUSE_CELL_W + s_glyphLeft[glyph]),
                                 (short)((glyph / 13) * PAUSE_CELL_H), width, PAUSE_CELL_H,
                                 (unsigned char)shade, 1);
        }
        x += (short)(width + 1);
    }
}

// The scene darkened under the words: the game's black fade at `level`,
// behind the lettering (draw_rect's depth 3 * 16 + 500).
static void pause_dim(int level)
{
    RectDrawDesc rect = g_FadingRect;
    rect.textureId = (unsigned int)(2 | 4) << 28;
    rect.r = rect.g = rect.b = (unsigned char)level;
    draw_rect(&rect, 3, 1);
}

// Pause may open where the status screen may (game_loop's own test), and not
// during an attract demo, a door, death or the debug menu.
static bool pause_allowed(void)
{
    return g_playerEntity.isBeingAttackedFlag == 0 && (g_message_flags & 0x100) != 0 &&
           (g_message_flags & 0x40) != 0 && (g_main_state_flags & MSF_MENU_ACTIVE) == 0 &&
           (g_main_state_flags & (MSF_MENU_PENDING | MSF_PLAYER_DEAD | MSF_DOOR_TRANSITION)) == 0 &&
           g_openMenuFlag == 0 && g_debugMenuOpen == 0 &&
           (g_main_state_flags2 & MSF2_ATTRACT_DEMO) == 0;
}

extern void Re1DcAudioHold(bool hold);       // dreamcast/port/audio_kos.cpp
extern void Re1DcAudioDropHeld(void);
static void pause_sound(bool held)
{
    Re1DcAudioHold(held);
}

static void pause_close(void)
{
    pause_sound(false);
    cleanup_texture_slot(PAUSE_FONT_SLOT);
    s_font = 0;
    s_state = PAUSE_CLOSED;
    g_gamePaused = 0;
    g_pauseHidesScene = 0;
    g_pauseConfigOpen = 0;
}

// Once an update, from game_loop. Returns whether the game is paused.
int PauseMenu_Frame(void)
{
    const DWORD pad = g_pMasterInputState.joysticks[0].currPress;
    const DWORD pressed = pad & ~s_prevPad;
    s_prevPad = pad;
    const bool start = (pressed & PAD_HW_PAUSE) != 0;
    const bool a = (pressed & MARNI_XI_BTN_A) != 0;
    const bool b = (pressed & MARNI_XI_BTN_B) != 0;
    const bool up = (pressed & 1) != 0;
    const bool down = (pressed & 2) != 0;

    switch (s_state) {
    case PAUSE_CLOSED:
        if (!start || !pause_allowed()) return 0;
        // The menus' fade may still be at black from the screen that started
        // the game (Extreme Battle's player select fades out with it, and
        // nothing clears it in play): drawn below, it hid the whole pause.
        MenuFeel_ClearFade();
        pause_font_load();
        s_state = PAUSE_TITLE;
        g_gamePaused = 1;
        pause_sound(true);
        MenuFeel_Sound(MENU_SOUND_DECIDE);
        break;
    case PAUSE_TITLE:
        if (start || b) {
            MenuFeel_Sound(MENU_SOUND_CANCEL);
            pause_close();
            return 0;
        }
        if (a) {
            MenuFeel_Sound(MENU_SOUND_DECIDE);
            s_state = PAUSE_CHOICES;
            s_cursor = 0;
            s_slide = 0;
        }
        break;
    case PAUSE_CHOICES:
        if (s_slide < PAUSE_SLIDE) s_slide++;
        if (start) {
            MenuFeel_Sound(MENU_SOUND_CANCEL);
            pause_close();
            return 0;
        }
        if (b) {
            MenuFeel_Sound(MENU_SOUND_CANCEL);
            s_state = PAUSE_TITLE;
            break;
        }
        if (up || down) {
            s_cursor = (s_cursor + PAUSE_ENTRIES + (up ? -1 : 1)) % PAUSE_ENTRIES;
            MenuFeel_Sound(MENU_SOUND_CURSOR);
        }
        if (a) {
            MenuFeel_Sound(MENU_SOUND_DECIDE);
            if (s_cursor == 0) {
                pause_close();
                return 0;
            } else if (s_cursor == 1) {
                s_state = PAUSE_TO_CONFIG;
                MenuFeel_FadeOut();
            } else {
                s_state = PAUSE_CONFIRM;
                s_confirm = 0;
            }
        }
        break;
    case PAUSE_CONFIRM:
        if (b || start) {
            MenuFeel_Sound(MENU_SOUND_CANCEL);
            s_state = PAUSE_CHOICES;
            break;
        }
        if (up || down) {
            s_confirm ^= 1;
            MenuFeel_Sound(MENU_SOUND_CURSOR);
        }
        if (a) {
            if (s_confirm == 0) {
                MenuFeel_Sound(MENU_SOUND_CANCEL);
                s_state = PAUSE_CHOICES;
            } else {
                MenuFeel_Sound(MENU_SOUND_DECIDE);
                s_state = PAUSE_EXITING;
                MenuFeel_FadeOut();
            }
        }
        break;
    case PAUSE_TO_CONFIG:
        if (MenuFeel_IsBlack()) {
            GameConfig_Open();              // the game's sound stays held: its own clicks still play
            g_pauseHidesScene = 1;
            g_pauseConfigOpen = 1;
            s_state = PAUSE_CONFIG;
            MenuFeel_FadeIn();
        }
        break;
    case PAUSE_CONFIG:
        if (GameConfig_Update() == 0) {
            g_pauseConfigOpen = 0;
            s_state = PAUSE_FROM_CONFIG;
            MenuFeel_FadeOut();
        }
        MenuFeel_DrawFade();
        return 1;
    case PAUSE_FROM_CONFIG:
        GameConfig_Draw();
        MenuFeel_DrawFade();
        if (MenuFeel_IsBlack()) {
            GameConfig_Close();
            g_pauseHidesScene = 0;
            display_room_camera_bg();
            s_state = PAUSE_CHOICES;
            MenuFeel_FadeIn();
        }
        return 1;
    case PAUSE_EXITING:
        if (MenuFeel_IsBlack()) {
            // Back to the title's menu (no film, no PRESS START): a Battle Game or
            // Extreme Battle to BATTLE MODE.
            // The screen stays black - no scene, the held sound dropped - until
            // game_loop's reset hands over to the title (PauseMenu_Reset).
            if (g_resetGameFlag == 0) {
                g_titleBattleReturn = (g_battleMode != 0 || g_extremeBattle != 0 || g_knifeMode == 1) ? 1 : 4;   // knife mode 2: a Rebirth door fight
                Re1DcAudioDropHeld();
                g_pauseHidesScene = 1;
                g_resetGameFlag = 1;
            }
            MenuFeel_DrawFade();
            return 1;
        }
        break;
    }
    PauseMenu_Draw();
    return 1;
}

// game_loop's reset (g_resetGameFlag) after EXIT GAME: the pause is put away
// as the title takes over; the title fades in from the black it left.
void PauseMenu_Reset(void)
{
    if (s_state == PAUSE_CLOSED) return;
    pause_close();
    MenuFeel_ClearFade();
}

void PauseMenu_Draw(void)
{
    if (s_state == PAUSE_CLOSED || s_state == PAUSE_CONFIG || s_state == PAUSE_FROM_CONFIG) return;
    pause_dim(200);
    if (s_state == PAUSE_TITLE) {
        pause_text("PAUSED", 96, MenuFeel_Pulse(128));
        pause_text("A  OPTIONS     START  RESUME", 200, 72);
    } else if (s_state == PAUSE_CONFIRM || s_state == PAUSE_EXITING) {   // the question stays as it fades
        pause_text("EXIT GAME", 80, 128);
        pause_text("UNSAVED PROGRESS", 104, 88);
        pause_text("WILL BE LOST", 120, 88);
        pause_text("NO", 150, s_confirm == 0 ? MenuFeel_Pulse(128) : 56);
        pause_text("YES", 168, s_confirm == 1 ? MenuFeel_Pulse(128) : 56);
    } else {
        // PAUSED moves up as the choices rise into place and fade in.
        const int t = s_slide;
        pause_text("PAUSED", (short)(96 - 32 * t / PAUSE_SLIDE), 128);
        for (int i = 0; i < PAUSE_ENTRIES; i++) {
            const short y = (short)(104 + i * 20 + 24 * (PAUSE_SLIDE - t) / PAUSE_SLIDE);
            int shade = (i == s_cursor) ? MenuFeel_Pulse(128) : 64;
            shade = shade * t / PAUSE_SLIDE;
            pause_text(s_entries[i], y, shade);
        }
    }
    MenuFeel_DrawFade();
}

#endif // RE1DC_DIRECT_OPENING_TEST
