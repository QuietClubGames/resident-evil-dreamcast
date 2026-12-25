// TitleScreen.cpp - Title screen rendering and state management
// All functions decompiled from Ghidra with original addresses
#include "../Globals.h"
#include "../marni/MarniSystem.h"
#include "../marni/PSXTexture.h"
#include "FileLoader.h"
#include "SpriteRenderer.h"
#include "SFXIds.h"
#include <cstdio>
#include <cstdlib>
#include "../system/AssetPath.h"
#include "../platform/platform.h"
#include <cstring>

extern void logos_state(void);

// ============================================================================
// Dreamcast title menu - port addition, no original address.
//
// The original draws the menu from two ready-made panels of t_start.tim,
// "NEW GAME" lit or "LOAD GAME" lit, each with the copyright lines under it.
// When data/menufont.tim is on the disc (dreamcast/tools/make_menu_font.py)
// this build instead types its entries in that font, so that more of them can
// be added:
//
//        NEW GAME   LOAD GAME
//      BATTLE MODE  GAME CONFIG
//             EXTRAS
//
// The font sheet is 26 capitals in 18x13 cells, 13 to a row, in the colours
// of the selected entry: a face and a shadow. The other entries are the same
// letters darkened. Each letter's width is read off the sheet when it is
// loaded and the text is set proportionally. The copyright lines are still
// the original art, cut out of the NEW GAME panel.
//
// An entry that leads nowhere is shown dim and the cursor passes over it;
// g_titleSelectionId keeps its original meaning (1 = new game, 2 = load) for
// the code that leaves the title.
// ============================================================================
#ifdef RE1DC_DIRECT_OPENING_TEST
#define TITLE_FONT_SLOT 13
#define TITLE_HEADING_SLOT 48      // the sheet again in the headings' colours (TitleMenu_Heading)

struct TitleMenuEntry {
    const char*   text;
    unsigned char row;
    unsigned char enabled;
};
static const TitleMenuEntry s_titleMenu[5] = {
    { "NEW GAME",    0, 1 },
    { "LOAD GAME",   0, 1 },
    { "BATTLE MODE", 1, 1 },
    { "GAME CONFIG", 1, 1 },
    { "EXTRAS",      2, 1 },
};
#define TITLE_ENTRY_BATTLE 2
#define TITLE_ENTRY_CONFIG 3
#define TITLE_ENTRY_EXTRAS 4
static bool title_menu_enabled(int i);
// The cursor: an index into s_titleMenu. g_titleSelectionId follows it for
// the two original entries and is left at 1 on the others.
static int s_titleCursor = 0;
// Where the title is with the Game Config screen.
#define TITLE_CONFIG_CLOSED     0
#define TITLE_CONFIG_FADING_OUT 1   // the title fading to black, Game Config next
#define TITLE_CONFIG_OPEN       2
#define TITLE_CONFIG_CLOSING    3   // Game Config fading to black, the title next
#define TITLE_CONFIG_RETURNING  4   // the title fading back in
#define TITLE_CONFIG_LEAVING    5   // the title fading to black, a battle's own title next
static unsigned char s_titleConfigOpen = TITLE_CONFIG_CLOSED;
static unsigned char s_titleHasConfig = 0;   // its files are on the disc
static unsigned char s_titleHasExtras = 0;   // Extras' files are on the disc
static unsigned char s_titleHasOptions = 0;  // Game Options' files are on the disc
static unsigned char s_titleHasRebirth = 0;  // REBIRTH MODE's Data/REBIRTH.BIN is on the disc
static unsigned char s_titleHasBattleOptions = 0;  // and Battle Options'
// The modes whose files the Disc Builder put on this disc. One that is not
// there is shown greyed: the cursor can reach it, choosing it says no.
static unsigned char s_titleHasArrange = 0;      // arrange/files.txt (the Director's Cut)
static unsigned char s_titleHasBattleGame = 0;   // battle/files.txt (the Saturn disc)
static unsigned char s_titleHasExtreme = 0;      // Extreme Battle's menu
static unsigned char s_titleHasKnife = 0;        // knife/kfx.bin (Deadly Silence)
static unsigned char s_titleQuietStart = 0;  // a game is starting from a sub-screen (UpdateTitleTextSprite)
static unsigned char s_titleSubScreen = 0;   // which screen the states below are about: 0 Game Config, 1 Extras, 2 Game Options,
                                             // 3 Extreme Battle's menu (ExtremeMenu.cpp),
                                             // 4 its PLAYER SELECT (Extras.cpp)
static const short s_titleMenuRowY[3] = { 162, 178, 194 };
static unsigned char s_titleMenuFont = 0;    // menufont.tim is loaded

// NEW GAME asks which game: the original, or the Director's Cut's Arrange
// mode (g_arrangeMode, read by whatever Arrange changes). BATTLE MODE asks
// which battle: so far the Saturn's Battle Game (g_battleMode,
// BattleMode.cpp). The choice replaces the menu until it is made, or B goes
// back to it.
static unsigned char s_titleModeMenu = 0;    // the mode choice is up
static unsigned char s_titleBattleCursor = 0;   // the battle last chosen: coming back lands on it
static unsigned char s_titleModeKind = 0;    // 0 NEW GAME's, 1 BATTLE MODE's
static unsigned char s_titleModeCursor = 0;  // the entry chosen
// NEW GAME's choice is a grid of two rows of two: the two games, then
// REBIRTH MODE (Rebirth.cpp: g_arrangeMode 2, chosen like the others - it can
// be highlighted but not chosen while REBIRTH.BIN is missing) and the Game
// Options screen (GameOptions.cpp), whose rules a new Original or Arrange game
// takes.
// BATTLE MODE's: the two battles, then Battle Options under them (the same
// screen in blue, the battles' own rules).
#define TITLE_MODE_REBIRTH 2
#define TITLE_MODE_OPTIONS 3
#define TITLE_MODE_BATTLE_OPTIONS 3
#define TITLE_MODE_KNIFING 2
static const char* const s_titleModeText[2][4] = {
    { "ORIGINAL MODE", "ARRANGE MODE", "REBIRTH MODE", "GAME OPTIONS" },
    { "BATTLE GAME", "EXTREME BATTLE", "KNIFE MASTER", "OPTIONS" },
};
static int title_mode_count(void)
{
    int n = 0;
    while (n < 4 && s_titleModeText[s_titleModeKind][n] != NULL) n++;
    return n;
}
static bool title_mode_enabled(int i);
static bool title_battle_greyed(void);
// The Director's Cut's green Arrange: RIGHT held on ARRANGE MODE for 90 of
// the menu's frames in all turns it green, and chosen green it doubles the
// ammunition found (GameOptions.cpp). Its TITLE.EXE counts 0x5A down from
// when the mode choice opens, only while RIGHT is held on Arrange. Here, at
// the owner's wish, letting go and holding RIGHT for as long again turns it
// back (s_titleGreenHeld waits for the button to be let go between turns).
#define TITLE_MODE_ARRANGE 1
#define TITLE_GREEN_FRAMES 90
static short s_titleGreenTime = TITLE_GREEN_FRAMES;
static unsigned char s_titleGreen = 0;
static unsigned char s_titleGreenHeld = 0;
static bool title_mode_green(int i)
{
    return s_titleModeKind == 0 && i == TITLE_MODE_ARRANGE && s_titleGreen != 0;
}

#define TITLE_FONT_CELL_W 18
#define TITLE_FONT_CELL_H 13
#define TITLE_FONT_SPACE  6                  // width of a space between words
static unsigned char s_titleGlyphLeft[26];   // first used column of each cell
static unsigned char s_titleGlyphWidth[26];  // used columns, 0 = no such letter

// Find where each letter sits in its cell, from the 4-bit TIM as loaded.
static void title_menu_measure(const unsigned char* tim)
{
    const unsigned int clutBytes = (unsigned int)tim[8] | ((unsigned int)tim[9] << 8) |
                                   ((unsigned int)tim[10] << 16) | ((unsigned int)tim[11] << 24);
    const unsigned char* block = tim + 8 + clutBytes;
    const int rowBytes = (block[8] | (block[9] << 8)) * 2;
    const int rows = block[10] | (block[11] << 8);
    const unsigned char* texels = block + 12;
    for (int glyph = 0; glyph < 26; glyph++) {
        const int x0 = (glyph % 13) * TITLE_FONT_CELL_W;
        const int y0 = (glyph / 13) * TITLE_FONT_CELL_H;
        int left = TITLE_FONT_CELL_W, right = -1;
        for (int y = 0; y < TITLE_FONT_CELL_H && y0 + y < rows; y++) {
            for (int x = 0; x < TITLE_FONT_CELL_W; x++) {
                const int px = x0 + x;
                if ((px >> 1) >= rowBytes) break;
                const unsigned char pair = texels[(y0 + y) * rowBytes + (px >> 1)];
                if (((px & 1) ? (pair >> 4) : (pair & 15)) == 0) continue;
                if (x < left)  left = x;
                if (x > right) right = x;
            }
        }
        s_titleGlyphLeft[glyph]  = (unsigned char)((right < 0) ? 0 : left);
        s_titleGlyphWidth[glyph] = (unsigned char)((right < 0) ? 0 : right - left + 1);
    }
}

// Width of `text` as title_menu_text sets it.
static short title_menu_width(const char* text)
{
    short width = 0;
    for (; *text != 0; text++) {
        if (*text >= 'A' && *text <= 'Z') width += (short)(s_titleGlyphWidth[*text - 'A'] + 1);
        else                              width += TITLE_FONT_SPACE;
    }
    return (short)(width > 0 ? width - 1 : 0);
}

static bool title_file_exists(const char* path)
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

static void title_menu_text_rgb(const char* text, short x, short y, unsigned char r, unsigned char g, unsigned char b)
{
    for (; *text != 0; text++) {
        if (*text < 'A' || *text > 'Z') {
            x += TITLE_FONT_SPACE;
            continue;
        }
        const int glyph = *text - 'A';
        const short width = s_titleGlyphWidth[glyph];
        if (width != 0) {
            display_texture_rect_rgb(TITLE_FONT_SLOT, x, y, width, TITLE_FONT_CELL_H,
                                     (short)((glyph % 13) * TITLE_FONT_CELL_W + s_titleGlyphLeft[glyph]),
                                     (short)((glyph / 13) * TITLE_FONT_CELL_H),
                                     width, TITLE_FONT_CELL_H, r, g, b, 2);
        }
        x += (short)(width + 1);
    }
}

static void title_menu_text(const char* text, short x, short y, unsigned char shade)
{
    title_menu_text_rgb(text, x, y, shade, shade, shade);
}

// The screen the title hands over to: Game Config (0), Extras (1) or, from
// NEW GAME's choice, Game Options (2).
static void title_sub_open(void)
{
    if (s_titleSubScreen == 5) CardSelect_Open(0);
    else if (s_titleSubScreen == 4) ExtremeSelect_Open();
    else if (s_titleSubScreen == 3) ExtremeMenu_Open();
    else if (s_titleSubScreen == 2) GameOptions_Open();
    else if (s_titleSubScreen != 0) Extras_Open();
    else GameConfig_Open();
}
static int title_sub_update(void)
{
    if (s_titleSubScreen == 5) return CardSelect_Update();
    if (s_titleSubScreen == 4) return ExtremeSelect_Update();
    if (s_titleSubScreen == 3) return ExtremeMenu_Update();
    if (s_titleSubScreen == 2) return GameOptions_Update();
    return (s_titleSubScreen != 0) ? Extras_Update() : GameConfig_Update();
}
static void title_sub_draw(void)
{
    if (s_titleSubScreen == 5) CardSelect_Draw();
    else if (s_titleSubScreen == 4) ExtremeSelect_Draw();
    else if (s_titleSubScreen == 3) ExtremeMenu_Draw();
    else if (s_titleSubScreen == 2) GameOptions_Draw();
    else if (s_titleSubScreen != 0) Extras_Draw();
    else GameConfig_Draw();
}
static void title_sub_close(void)
{
    if (s_titleSubScreen == 5) CardSelect_Close();
    else if (s_titleSubScreen == 4) ExtremeSelect_Close();
    else if (s_titleSubScreen == 3) ExtremeMenu_Close();
    else if (s_titleSubScreen == 2) GameOptions_Close();
    else if (s_titleSubScreen != 0) Extras_Close();
    else GameConfig_Close();
}

// The menu font for the port's other menus (Extras.cpp): drawn only while
// the title has it loaded. Shade 128 is the sheet's own colours.
void TitleMenu_Text(const char* text, short x, short y, unsigned char shade)
{
    if (s_titleMenuFont != 0) title_menu_text(text, x, y, shade);
}

// Extras' headings: the same letters from the heading copy of the sheet
// (TITLE_HEADING_SLOT), cream with a dark brown edge as Game Options bakes
// its own heading (make_options_assets.py) - the sheet's grey cannot be
// lightened by tinting. Shade 128 is its own colours.
void TitleMenu_Heading(const char* text, short x, short y, unsigned char shade)
{
    if (s_titleMenuFont == 0) return;
    const bool cream = g_TexturePageSRV[TITLE_HEADING_SLOT + 0xF] != NULL;
    for (; *text != 0; text++) {
        if (*text < 'A' || *text > 'Z') {
            x += TITLE_FONT_SPACE;
            continue;
        }
        const int glyph = *text - 'A';
        const short width = s_titleGlyphWidth[glyph];
        if (width != 0) {
            display_texture_rect(cream ? TITLE_HEADING_SLOT : TITLE_FONT_SLOT, x, y, width, TITLE_FONT_CELL_H,
                                 (short)((glyph % 13) * TITLE_FONT_CELL_W + s_titleGlyphLeft[glyph]),
                                 (short)((glyph / 13) * TITLE_FONT_CELL_H),
                                 width, TITLE_FONT_CELL_H, shade, 2);
        }
        x += (short)(width + 1);
    }
}

short TitleMenu_Width(const char* text)
{
    return title_menu_width(text);
}

// selected: index into s_titleMenu. brightness: 128 = normal.
static void title_menu_draw(int selected, unsigned char brightness)
{
    const short gap = 18;
    // The mode choice: two to a row, each row centred, as the menu is.
    for (int row = 0; s_titleModeMenu != 0 && row * 2 < title_mode_count(); row++) {
        const int first = row * 2;
        const int last = (first + 1 < title_mode_count()) ? first + 1 : first;
        short width = -gap;
        for (int i = first; i <= last; i++) width += title_menu_width(s_titleModeText[s_titleModeKind][i]) + gap;
        short x = (short)((320 - width) / 2);
        for (int i = first; i <= last; i++) {
            const char* text = s_titleModeText[s_titleModeKind][i];
            int shade = (i == s_titleModeCursor) ? (brightness == 128 ? MenuFeel_Pulse(128) : 128)
                                                 : (title_mode_enabled(i) ? 64 : 40);
            shade = shade * brightness / 128;
            if (i == s_titleModeCursor && title_mode_green(i)) {
                // The green of the game's own green text (the font's second
                // palette, 0x18F010 at its brightest), on the light letters.
                title_menu_text_rgb(text, x, s_titleMenuRowY[row], (unsigned char)(shade * 3 / 16),
                                    (unsigned char)(shade * 9 / 8), (unsigned char)(shade / 8));
            } else {
                title_menu_text(text, x, s_titleMenuRowY[row], (unsigned char)shade);
            }
            x += title_menu_width(text) + gap;
        }
    }
    for (int row = 0; s_titleModeMenu == 0 && row < 3; row++) {
        short width = -gap;
        for (int i = 0; i < 5; i++) {
            if (s_titleMenu[i].row == row) width += title_menu_width(s_titleMenu[i].text) + gap;
        }
        short x = (short)((320 - width) / 2);
        for (int i = 0; i < 5; i++) {
            if (s_titleMenu[i].row != row) continue;
            // The sheet is the selected entry's colours; half of that is the
            // owner's darker alphabet, used for the rest. Entries that lead
            // nowhere yet are a little darker still.
            const bool enabled = title_menu_enabled(i) && !(i == TITLE_ENTRY_BATTLE && title_battle_greyed());
            // The selected entry pulses slowly while the menu is still
            // (brightness 128); the title's own fades scale it as before.
            int shade = (i == selected) ? (brightness == 128 ? MenuFeel_Pulse(128) : 128)
                                        : (enabled ? 64 : 40);
            shade = shade * brightness / 128;
            title_menu_text(s_titleMenu[i].text, x, s_titleMenuRowY[row], (unsigned char)shade);
            x += title_menu_width(s_titleMenu[i].text) + gap;
        }
    }

    // The two copyright lines: rows 128..152 of the sheet, where the NEW GAME
    // panel (rows 83..152, drawn at y 166) puts them.
    TextureDesc* td = &g_TextureDesc;
    td->flags = 0x10000000;
    td->texU = 0;
    td->screenX = -130;
    td->texturePage = g_titleTexturePageData[1];
    td->width = 256;
    td->texV = 128;
    td->height = 25;
    td->screenY = 91;
    td->colorMulR = brightness;
    td->colorMulG = brightness;
    td->colorMulB = brightness;
    td->clutX = 0;
    td->pivotX = 0;
    td->pivotY = 0;
    td->clutY = 0x1E0;
    display_texture(td, 2, 12, 1);
}

// Move the cursor one step; dx/dy are -1, 0 or 1, the way the menu looks:
// left / right along the row; up / down to the row above or below, onto the
// entry in the same column (or the row's last, when it is shorter). It stops
// at the edges rather than going round. Disabled entries are passed over.
static bool title_menu_enabled(int i)
{
    return s_titleMenu[i].enabled != 0 && (i != TITLE_ENTRY_CONFIG || s_titleHasConfig != 0) &&
           (i != TITLE_ENTRY_EXTRAS || s_titleHasExtras != 0);
}

static bool title_mode_enabled(int i)
{
    if (s_titleModeKind != 0) {
        if (i == 0) return s_titleHasBattleGame != 0;
        if (i == 1) return s_titleHasExtreme != 0;
        if (i == TITLE_MODE_KNIFING) return s_titleHasKnife != 0;
        return s_titleHasBattleOptions != 0;
    }
    if (i == TITLE_MODE_ARRANGE) return s_titleHasArrange != 0;
    if (i == TITLE_MODE_REBIRTH) return s_titleHasRebirth != 0;
    if (i == TITLE_MODE_OPTIONS) return s_titleHasOptions != 0;
    return true;
}

// BATTLE MODE with none of its battles on the disc: greyed, not entered.
static bool title_battle_greyed(void)
{
    return s_titleHasBattleGame == 0 && s_titleHasExtreme == 0 && s_titleHasKnife == 0;
}

static int title_menu_move(int from, int dx, int dy)
{
    // The entries of each row, in order, and the cursor's column.
    int rows[3][5], counts[3] = { 0, 0, 0 }, column = 0;
    for (int i = 0; i < 5; i++) {
        if (!title_menu_enabled(i) && i != from) continue;
        const int r = s_titleMenu[i].row;
        if (i == from) column = counts[r];
        rows[r][counts[r]++] = i;
    }
    const int row = s_titleMenu[from].row;
    if (dx != 0) {
        const int n = counts[row];
        for (int c = column + dx; c >= 0 && c < n; c += dx) {
            const int i = rows[row][c];
            if (title_menu_enabled(i)) return i;
        }
        return from;
    }
    if (dy != 0) {
        for (int r = row + dy; r >= 0 && r < 3; r += dy) {
            if (counts[r] == 0) continue;
            const int c = column < counts[r] ? column : counts[r] - 1;
            if (title_menu_enabled(rows[r][c])) return rows[r][c];
        }
    }
    return from;
}
#endif

// ============================================================================
// set_display_resolution (0x00401000)
// ============================================================================
void set_display_resolution(int w, int h, int mode)
{
    g_displayWidth = w;
    g_displayHeight = h;
    g_displayMode = mode;
}

// ============================================================================
// check_save_files_exist (0x00494190)
// Returns 1 if any save files exist, 0 otherwise.
// ============================================================================
int check_save_files_exist(void)
{
    char path[260];
    for (int i = 1; i <= 8; i++) {
        sprintf(path, SAVE_FILE_NAME_FORMAT, GetSaveRoot(), i);
#ifdef RE1DC_DIRECT_OPENING_TEST
        // One directory read for all eight slots (main_kos.cpp), instead of
        // eight failed opens that each read the memory card's directory.
        extern bool Re1DcSaveFileExists(const char* path);
        if (!Re1DcSaveFileExists(path)) continue;
#endif
        FILE* f = fopen(path, "rb");
        if (f != NULL) {
            fclose(f);
            return 1;
        }
    }
    return 0;
}

// ============================================================================
// title_setup_texture_pages (0x00470970)
// Creates texture pages for button prompt images.
// ============================================================================
void title_setup_texture_pages(int slot, int mode)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    // The Dreamcast draws display_image through g_displayImageSRV, not these
    // legacy CMarniBits page handles. With valid legacy page data, this
    // routine can create up to two extra VRAM textures on a background change
    // but discards their returned handles, so they cannot be released. Keep
    // the original bookkeeping value without that unreachable allocation.
    g_titleTextureSlotId = slot;
    (void)mode;
    return;
#endif
    // Same legacy-descriptor caveat as TextureLoader: these tables are indexed
    // by slot * 0x37C and the port's stand-ins are a few KB, so the room-load
    // calls (load_room_bg passes the camera index, 0..7) run off the end. The
    // DX11 path takes page state from the g_TexturePage* arrays, so reads that
    // fall out of range can yield 0 - but the destroy loop's writes must not
    // happen at all.
    int slotBase = slot * 0x37C;
    const bool cntOk   = (size_t)slotBase / sizeof(DWORD)
                         < sizeof(g_VideoDriverArray_814) / sizeof(DWORD);
    const bool tableOk = (size_t)slotBase + 8 * sizeof(DWORD) <= sizeof(g_TexturePageTable_DAT);
    const bool dataOk  = (size_t)slotBase + 2 * 0x68 <= sizeof(g_VideoDriverArray_4d0);

    int pageCount = cntOk ? g_VideoDriverArray_814[slotBase / 4] : 0;
    if (pageCount != 0 && tableOk) {
        DWORD* pageTable = (DWORD*)((BYTE*)&g_TexturePageTable_DAT + slotBase);
        for (int i = 0; i < pageCount; i++) {
            if ((size_t)slotBase + (size_t)(i + 1) * sizeof(DWORD)
                > sizeof(g_TexturePageTable_DAT)) {
                break;
            }
            if (pageTable[i] != 0) {
                destroy_texture_page(pageTable[i]);
                pageTable[i] = 0;
            }
        }
    }

    if (dataOk) {
        BYTE* pageData = (BYTE*)&g_VideoDriverArray_4d0 + slotBase;
        for (int i = 0; i < 2; i++) {
            int handle = create_texture_page(pageData, (mode != 0) ? 26 : 10);
            if (handle == 0) break;
            pageData += 0x68;
        }
    }

    g_titleTextureSlotId = slot;
}

// ============================================================================
// init_title_screen (0x004306e0)
// ============================================================================
void init_title_screen(void)
{
    g_bGameActive = 0;
    set_display_resolution(320, 240, 0);

    g_roomCameraId = 0;

    LoadFile(GAME_DATA_ROOT "data\\title.pix", g_TimImageBuffer__bitmap, 0x20);
    display_image(0, g_TimImageBuffer__bitmap, 320, 240);

    title_setup_texture_pages(0, 1);

    //empty_00470960(0);

    const char* buttonTexPath;
    if (!g_bPadConnected) {
        buttonTexPath = GAME_DATA_ROOT "data\\t_press.tim";
    } else {
        buttonTexPath = GAME_DATA_ROOT "data\\t_start.tim";
    }
    LoadFile(buttonTexPath, g_TimImageBuffer__bitmap, 0x20);

    g_titleTexturePageData[4] = 26;
    g_titleTexturePageData[0] = 8;
    g_TextureCurrentPage = 26;
    g_TextureBankID = 8;
    LoadTexturePage(g_TimImageBuffer__bitmap, 8, 0, 12, 4, 0, 0, 0);

#ifdef RE1DC_DIRECT_OPENING_TEST
    // The menu font, when the disc has it; without it the original panels
    // are drawn. Loaded after the button sheet so the bank ids above stand.
    s_titleMenuFont = 0;
    if (title_file_exists(GAME_DATA_ROOT "data\\menufont.tim")) {
        const unsigned char bank = g_TextureBankID;
        const unsigned char page = g_TextureCurrentPage;
        LoadFile(GAME_DATA_ROOT "data\\menufont.tim", g_TimImageBuffer__bitmap, 0x20);
        title_menu_measure((const unsigned char*)g_TimImageBuffer__bitmap);
        LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, TITLE_FONT_SLOT, 4, 0, 0, 0);
        g_TextureBankID = bank;
        g_TextureCurrentPage = page;
        s_titleMenuFont = (g_TexturePageSRV[TITLE_FONT_SLOT + 0xF] != NULL) ? 1 : 0;
        // The heading copy: the 4-bit sheet's palette entry 1 (the face) and
        // 2 (the edge) recoloured, after the TIM's 8-byte header and the
        // palette block's 12 (make_menu_font.py lays it out).
        LoadFile(GAME_DATA_ROOT "data\\menufont.tim", g_TimImageBuffer__bitmap, 0x20);
        unsigned short* palette = (unsigned short*)((unsigned char*)g_TimImageBuffer__bitmap + 8 + 12);
        palette[1] = (unsigned short)(30 | 28 << 5 | 27 << 10);    // Game Options' face, 245 228 222
        palette[2] = (unsigned short)(5 | 3 << 5 | 1 << 10);       // a dark brown edge, 40 24 8
        LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, TITLE_HEADING_SLOT, 4, 0, 0, 0);
        g_TextureBankID = bank;
        g_TextureCurrentPage = page;
    }
    s_titleHasConfig = (unsigned char)(GameConfig_Available() != 0);
    s_titleHasExtras = (unsigned char)(Extras_Available() != 0);
    s_titleHasOptions = (unsigned char)(GameOptions_Available() != 0);
    s_titleHasRebirth = (unsigned char)(Rebirth_Available() ? 1 : 0);
    s_titleHasBattleOptions = (unsigned char)(BattleOptions_Available() != 0);
    s_titleHasArrange = (unsigned char)title_file_exists(GAME_DATA_ROOT "arrange\\files.txt");
    s_titleHasBattleGame = (unsigned char)title_file_exists(GAME_DATA_ROOT "battle\\files.txt");
    s_titleHasExtreme = (unsigned char)(ExtremeMenu_Available() != 0);
    s_titleHasKnife = (unsigned char)title_file_exists(GAME_DATA_ROOT "knife\\kfx.bin");
    s_titleConfigOpen = TITLE_CONFIG_CLOSED;
    s_titleQuietStart = 0;
    s_titleModeMenu = 0;
    s_titleModeCursor = 0;
    MenuFeel_ClearFade();
    MenuFeel_LoadSounds();      // cursor, decide, cancel: read now, not on the first press
#endif
    g_titleTexturePageData[1] = g_TextureBankID;
    g_titleLoopFlag = 1;
    g_titleTexturePageData[5] = g_TextureCurrentPage;
    g_titleTexturePageData[2] = g_titleTexturePageData[1];
    g_titleTexturePageData[6] = g_titleTexturePageData[5];

    {
        char dbg[256];
        sprintf(dbg, "[INIT] LoadTexturePage done, SRV[27]=%p\n", g_TexturePageSRV[27]);
        OutputDebugStringA(dbg);
    }


    if (check_save_files_exist()) {
        g_titleSelectionId = 2;
#ifdef RE1DC_DIRECT_OPENING_TEST
        s_titleCursor = 1;
#endif
        g_main_state_flags &= ~MSF_SCREEN_MODE_MASK;
        return;
    }
    g_titleSelectionId = 1;
#ifdef RE1DC_DIRECT_OPENING_TEST
    s_titleCursor = 0;
#endif
    g_main_state_flags &= ~MSF_SCREEN_MODE_MASK;
}

// ============================================================================
// set_scene_render_param (0x0040a8e0)
// ============================================================================
void set_scene_render_param(int value)
{
    g_sceneRenderParam = value;
}

// ============================================================================
// title_exit_loop (0x00430e10)
// ============================================================================
void title_exit_loop(void)
{
    g_titleLoopFlag = 0;
    g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_STANDALONE;
}

// ============================================================================
// fade_update (0x0047b950)
// ============================================================================
void fade_update(void)
{
    if (g_fading_state <= 0 && g_fading_counter != 0) {
        if (g_fading_counter <= 0) {
            g_fading_state = 0x7FFF;
        } else {
            g_fading_state = 0;
        }
    }
}

// ============================================================================
// read_sidewinder_pad (0x00497e30)
// Original: return g_pMasterInputState.field466_0x200 (joystick[0].currPress)
// ============================================================================
int read_sidewinder_pad(void)
{
    return g_pMasterInputState.joysticks[0].currPress;
}

// ============================================================================
// TitleTextPosData and UpdateTitleTextSprite
// ============================================================================
struct TitleTextPosData {
    int vramY;
    int sprHeight;
    int screenY;
};

static const TitleTextPosData g_titleTextPosTable[3] = {
    { 0,  54, 24 },  // index 0: "PRESS ANY BUTTON"
    { 83, 70,  8 },  // index 1: "NEW GAME"
    { 175,70,  8 },  // index 2: "LOAD GAME"
};

// ============================================================================
// UpdateTitleTextSprite (0x00430d40)
// ============================================================================
void UpdateTitleTextSprite(unsigned char brightness, unsigned char selectionId)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Leaving for a game from Extreme Battle's menu: the screen stays black,
    // with no title words flashing up during the closing fades.
    if (s_titleQuietStart) return;
    // Panels 1 and 2 are the menu: type it in the menu font instead.
    if (s_titleMenuFont != 0 && selectionId != 0) {
        title_menu_draw(s_titleCursor, brightness);
        return;
    }
#endif
    TextureDesc* td = &g_TextureDesc;

    td->flags = 0x10000000;
    if (brightness != 0x80) {
        td->flags = 0x40000000;
    }

    const TitleTextPosData* entry = &g_titleTextPosTable[selectionId];

    td->texU = 0;
    td->screenX = -130;
    td->texturePage = g_titleTexturePageData[selectionId];
    td->width = 256;
    td->texV = (unsigned char)entry->vramY;
    td->height = entry->sprHeight;
    td->screenY = entry->screenY + 38;
    // g_titleCurrentSprH = (float)entry->sprHeight;

    td->colorMulR = brightness;
    td->clutX = 0;
    td->colorMulG = brightness;
    td->pivotX = 0;
    td->pivotY = 0;
    td->colorMulB = brightness;

    td->clutY = 0x1E0;

    display_texture(td, 2, 12, 1);
}

// ============================================================================
// update_title_options (0x00430810)
// ============================================================================
void update_title_options(void)
{
	DWORD sidewinderPress = 0;
	DWORD sidewinderState = 0;
	if (g_bPadConnected) {
		sidewinderState = read_sidewinder_pad();
		sidewinderPress = sidewinderState & 0x10000 & ~g_PlayerPadHeldPrev;
	}
	g_PlayerPadHeldPrev = sidewinderState;
#ifdef RE1DC_DIRECT_OPENING_TEST
	// Port addition: test_viewer.ps1 (g_Re1DcViewerTest) gets past PRESS
	// START by itself; the menu then opens Extras (case 2 below).
	if ((g_Re1DcViewerTest == 1 || g_Re1DcViewerTest == 3) && g_titleMode == 0) sidewinderPress = 0x10000;
#endif

    if (g_titleMode != 0) {
        if (g_titleMode != 1) return;

        switch (g_titleOptionsFading) {
        case 0:
            g_titleOptionsFading = 1;
            g_fade_type_id = 2;
            g_fading_counter = 0xFC00;
            g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_REBUILD;
            fade_update();
            return;

        case 1:
            if (g_fading_state < 0) {
                g_titleOptionsFading = 2;
                g_titleDemoTime = 0x708;
            }
            UpdateTitleTextSprite(128, g_titleSelectionId);
            return;

	case 2:
#ifdef RE1DC_DIRECT_OPENING_TEST
		// Game Config or Extras takes the title's place until it is left,
		// with a fade to black and back each way (MenuFeel.cpp); the title
		// picture then goes back up and the idle count restarts.
		switch (s_titleConfigOpen) {
		case TITLE_CONFIG_FADING_OUT:
			UpdateTitleTextSprite(128, g_titleSelectionId);
			MenuFeel_DrawFade();
			if (MenuFeel_IsBlack()) {
				title_sub_open();
				s_titleConfigOpen = TITLE_CONFIG_OPEN;
				MenuFeel_FadeIn();
			}
			return;
		case TITLE_CONFIG_OPEN:
			if (title_sub_update() == 0) {
				title_sub_draw();
				s_titleConfigOpen = TITLE_CONFIG_CLOSING;
				MenuFeel_FadeOut();
			}
			MenuFeel_DrawFade();
			return;
		case TITLE_CONFIG_CLOSING:
			title_sub_draw();
			MenuFeel_DrawFade();
			// Extreme Battle: GAME START on its menu opens PLAYER SELECT,
			// whose B goes back to the menu.
			if (MenuFeel_IsBlack() && ((s_titleSubScreen == 3 && ExtremeMenu_StartChosen() &&
			                            ExtremeSelect_Available()) ||
			                           (s_titleSubScreen == 4 && g_extremePick < 0))) {
				title_sub_close();
				s_titleSubScreen = (unsigned char)(s_titleSubScreen == 3 ? 4 : 3);
				title_sub_open();
				s_titleConfigOpen = TITLE_CONFIG_OPEN;
				MenuFeel_FadeIn();
				return;
			}
			if (MenuFeel_IsBlack() && ((s_titleSubScreen == 3 && ExtremeMenu_StartChosen()) ||
			                           (s_titleSubScreen == 4 && g_extremePick >= 0))) {
				// A character chosen: the new game starts as from the menu
				// below, with the screen already black.
				title_sub_close();
				memset(g_TimImageBuffer__bitmap, 0, 320 * 240 * 2);
				display_image(0, g_TimImageBuffer__bitmap, 320, 240);
				s_titleQuietStart = 1;
				s_titleConfigOpen = TITLE_CONFIG_CLOSED;
				s_titleModeMenu = 0;
				g_arrangeMode = 0;
				g_battleMode = 0;
				g_extremeBattle = 1;
				g_knifeMode = 0;
				g_titleDoubleAmmo = 0;
				// No title voice ("Resident Evil"): the pick has had its
				// own sound (the decide, ExtremeSelect_Update), as RE2's.
				// And no title flash: the new game's white flash (states
				// 6-8) came after the select had already faded to black, a
				// white screen over nothing; the title's last, dark step (9's
				// fade) leads out of the title from the black as it is.
				g_titleOptionsFading = 4;
				g_fade_type_id = 2;
				g_fading_counter = 0x270;
				fade_update();
				g_bGameActive = 2;
				return;
			}
			if (MenuFeel_IsBlack()) {
				title_sub_close();
				LoadFile(GAME_DATA_ROOT "data\\title.pix", g_TimImageBuffer__bitmap, 0x20);
				display_image(0, g_TimImageBuffer__bitmap, 320, 240);
				s_titleConfigOpen = TITLE_CONFIG_RETURNING;
				MenuFeel_FadeIn();
				g_titleDemoTime = 0x708;
			}
			return;
		case TITLE_CONFIG_RETURNING:
			UpdateTitleTextSprite(128, g_titleSelectionId);
			MenuFeel_DrawFade();
			if (!MenuFeel_Fading()) s_titleConfigOpen = TITLE_CONFIG_CLOSED;
			return;
		case TITLE_CONFIG_LEAVING:
			UpdateTitleTextSprite(128, g_titleSelectionId);
			MenuFeel_DrawFade();
			if (MenuFeel_IsBlack()) {
				memset(g_TimImageBuffer__bitmap, 0, 320 * 240 * 2);
				display_image(0, g_TimImageBuffer__bitmap, 320, 240);
				MenuFeel_ClearFade();
				s_titleConfigOpen = TITLE_CONFIG_CLOSED;
				s_titleModeMenu = 0;
				g_bGameActive = 2;
				title_exit_loop();
				g_main_state_flags &= MSF_SCREEN_MODE_MASK;
			}
			return;
		default:
			break;
		}
		// test_viewer.ps1 (the Blender add-on) sets g_Re1DcViewerTest from
		// the emulator: Extras opens as if chosen.
		if ((g_Re1DcViewerTest == 1 || g_Re1DcViewerTest == 3) && s_titleHasExtras && s_titleMenuFont != 0) s_titleCursor = TITLE_ENTRY_EXTRAS;
		if (s_titleMenuFont != 0 &&
		    (s_titleCursor == TITLE_ENTRY_CONFIG || s_titleCursor == TITLE_ENTRY_EXTRAS) &&
		    ((g_PlayerPadPressed & 0xeff) != 0 || ((g_Re1DcViewerTest == 1 || g_Re1DcViewerTest == 3) && s_titleHasExtras))) {
			s_titleSubScreen = (unsigned char)(s_titleCursor == TITLE_ENTRY_EXTRAS);
			MenuFeel_Sound(MENU_SOUND_DECIDE);
			s_titleConfigOpen = TITLE_CONFIG_FADING_OUT;
			MenuFeel_FadeOut();
			UpdateTitleTextSprite(128, g_titleSelectionId);
			MenuFeel_DrawFade();
			return;
		}
		// NEW GAME: which game, original or Arrange. BATTLE MODE: which battle.
		if (s_titleMenuFont != 0 && (s_titleCursor == 0 || s_titleCursor == TITLE_ENTRY_BATTLE) &&
		    s_titleModeMenu == 0 && (g_PlayerPadPressed & 0xeff) != 0) {
			if (s_titleCursor == TITLE_ENTRY_BATTLE && title_battle_greyed()) {
				MenuFeel_Sound(MENU_SOUND_CANCEL);          // none of the battles on this disc
				UpdateTitleTextSprite(128, g_titleSelectionId);
				return;
			}
			MenuFeel_Sound(MENU_SOUND_DECIDE);
			s_titleModeMenu = 1;
			s_titleModeKind = (unsigned char)(s_titleCursor == TITLE_ENTRY_BATTLE);
			s_titleModeCursor = 0;
			s_titleGreenTime = TITLE_GREEN_FRAMES;
			s_titleGreen = 0;
			s_titleGreenHeld = 0;
			g_titleDemoTime = 0x708;
			UpdateTitleTextSprite(128, g_titleSelectionId);
			return;
		}
		if (s_titleModeMenu != 0) {
			g_titleDemoTime = 0x708;
			if (g_PlayerPadPressed & 0x0040) {                  // B: back to the menu
				MenuFeel_Sound(MENU_SOUND_CANCEL);
				s_titleModeMenu = 0;
				UpdateTitleTextSprite(128, g_titleSelectionId);
				return;
			}
			if ((g_PlayerPadPressed & 0xF000) && title_mode_count() > 1) {
				// left / right across the row, up / down to the other row,
				// stopping at the edges: RIGHT on ARRANGE MODE stays there,
				// which the green Arrange needs.
				const int before = s_titleModeCursor;
				if ((g_PlayerPadPressed & 0x2000) && (s_titleModeCursor & 1) == 0 && s_titleModeCursor + 1 < title_mode_count()) s_titleModeCursor++;
				else if ((g_PlayerPadPressed & 0x8000) && (s_titleModeCursor & 1) != 0) s_titleModeCursor--;
				else if ((g_PlayerPadPressed & 0x4000) && s_titleModeCursor + 2 < title_mode_count()) s_titleModeCursor += 2;
				// a shorter second row (BATTLE OPTIONS alone): down from
				// either entry above reaches it
				else if ((g_PlayerPadPressed & 0x4000) && s_titleModeCursor < 2 && title_mode_count() > 2) s_titleModeCursor = 2;
				else if ((g_PlayerPadPressed & 0x1000) && s_titleModeCursor >= 2) s_titleModeCursor -= 2;
				if (s_titleModeCursor != before) MenuFeel_Sound(MENU_SOUND_CURSOR);
			}
			if ((g_RawPadHeld & 0x2000) == 0) {
				s_titleGreenTime = TITLE_GREEN_FRAMES;    // let go: the next hold starts again
				s_titleGreenHeld = 0;
			} else if (s_titleModeKind == 0 && s_titleModeCursor == TITLE_MODE_ARRANGE &&
			           s_titleGreenHeld == 0 && --s_titleGreenTime <= 0) {
				s_titleGreen ^= 1;
				s_titleGreenHeld = 1;
				s_titleGreenTime = TITLE_GREEN_FRAMES;
				MenuFeel_Sound(MENU_SOUND_DECIDE);
			}
			UpdateTitleTextSprite(128, g_titleSelectionId);
			if ((g_PlayerPadPressed & 0xeff & ~0x0040u) == 0) return;
			if (!title_mode_enabled(s_titleModeCursor)) {
				MenuFeel_Sound(MENU_SOUND_CANCEL);          // not there yet
				return;
			}
			if (s_titleModeKind == 1) s_titleBattleCursor = s_titleModeCursor;
			// EXTREME BATTLE has its own menu first, as RE2's does
			// (ExtremeMenu.cpp); its GAME START comes back here to start.
			if (s_titleModeKind == 1 && s_titleModeCursor == 1 && ExtremeMenu_Available()) {
				MenuFeel_Sound(MENU_SOUND_DECIDE);
				s_titleSubScreen = 3;
				s_titleConfigOpen = TITLE_CONFIG_FADING_OUT;
				MenuFeel_FadeOut();
				MenuFeel_DrawFade();
				return;
			}
			if ((s_titleModeKind == 0 && s_titleModeCursor == TITLE_MODE_OPTIONS) ||
			    (s_titleModeKind == 1 && s_titleModeCursor == TITLE_MODE_BATTLE_OPTIONS)) {
				MenuFeel_Sound(MENU_SOUND_DECIDE);
				GameOptions_SetBattle(s_titleModeKind);
				s_titleSubScreen = 2;
				s_titleConfigOpen = TITLE_CONFIG_FADING_OUT;
				MenuFeel_FadeOut();
				MenuFeel_DrawFade();
				return;
			}
			g_titleDoubleAmmo = (unsigned char)title_mode_green(s_titleModeCursor);
			// NEW GAME's entry is the mode: 0 Original, 1 Arrange, 2 Rebirth
			// (an Arrange game with Deadly Silence's additions, Rebirth.cpp).
			g_arrangeMode = (s_titleModeKind == 0) ? s_titleModeCursor : 0;
			g_battleMode = (s_titleModeKind == 1 && s_titleModeCursor == 0) ? 1 : 0;
			g_extremeBattle = (s_titleModeKind == 1 && s_titleModeCursor == 1) ? 1 : 0;
			g_knifeMode = (s_titleModeKind == 1 && s_titleModeCursor == TITLE_MODE_KNIFING) ? 1 : 0;
			// BATTLE GAME and KNIFE MASTER have their own titles too: the same
			// quick fade as EXTREME BATTLE's, not the new game's flash below.
			if (g_battleMode != 0 || g_knifeMode != 0) {
				MenuFeel_Sound(MENU_SOUND_DECIDE);
				s_titleConfigOpen = TITLE_CONFIG_LEAVING;
				MenuFeel_FadeOut();
				MenuFeel_DrawFade();
				return;
			}
			// ...and the new game starts as below.
		} else {
			g_arrangeMode = 0;
			g_battleMode = 0;
			g_extremeBattle = 0;
			g_knifeMode = 0;
			g_titleDoubleAmmo = 0;
		}
#endif
		UpdateTitleTextSprite(128, g_titleSelectionId);

		if ((g_PlayerPadPressed & 0xeff) || sidewinderPress) {
#ifdef RE1DC_DIRECT_OPENING_TEST
			// the battles take the menu's plain choice, not the title's voice
			if (g_battleMode != 0 || g_knifeMode != 0 || g_extremeBattle != 0) MenuFeel_Sound(MENU_SOUND_DECIDE);
			else
#endif
			play_sfx(SFX_BANKS, SFX_TITLE_EVIL01);
			play_sfx(SFX_BANKS, 1); // null sfx
			g_titleOptionsFading = 6;
			g_fade_type_id = 1;
			g_fading_counter = 0x7F00;
			fade_update();
			g_bGameActive = 2;
			return;
		}

#ifdef RE1DC_DIRECT_OPENING_TEST
		// The typed menu is a grid: left/right (0x8000/0x2000) as well as
		// up/down (0x1000/0x4000) move the cursor.
		if (s_titleMenuFont != 0 && (g_PlayerPadPressed & 0xF000) != 0) {
			const int dx = (g_PlayerPadPressed & 0x2000) ? 1 : (g_PlayerPadPressed & 0x8000) ? -1 : 0;
			const int dy = (g_PlayerPadPressed & 0x4000) ? 1 : (g_PlayerPadPressed & 0x1000) ? -1 : 0;
			const int before = s_titleCursor;
			s_titleCursor = title_menu_move(s_titleCursor, dx, dy);
			if (s_titleCursor != before) MenuFeel_Sound(MENU_SOUND_CURSOR);
			g_titleSelectionId = (s_titleCursor == 1) ? 2 : 1;
			g_titleDemoTime = 0x708;
		} else
#endif
		if (g_PlayerPadPressed & 0x5100) {
			if (!(g_PlayerPadPressed & 0x1100)) {
				if (g_titleSelectionId == 2) g_titleSelectionId = 0;
				g_titleSelectionId++;
			} else {
				g_titleSelectionId--;
				if (g_titleSelectionId == 0) {
					g_titleSelectionId = 2;
					g_titleDemoTime = 0x708;
					goto demo_reset;
				}
			}
			g_titleDemoTime = 0x708;
		}

	demo_reset:
            g_titleDemoTime--;
            if (g_titleDemoTime != 0) break;

            g_titleOptionsFading = 3;
            g_fade_type_id = 2;
            g_fading_counter = 0x400;
            fade_update();
            return;

        case 3:
            if (g_fading_state < 0) {
                g_titleSelectionId = 0;
                title_exit_loop();
                return;
            }
            UpdateTitleTextSprite(128, g_titleSelectionId);
            if ((g_PlayerPadPressed & 0xeff) == 0) {
                return;
            }
            g_titleOptionsFading = 0;
            g_fading_counter = 0xF000;
            return;

        case 4:
            if (g_fading_state < 0) {
                title_exit_loop();
                g_main_state_flags &= MSF_SCREEN_MODE_MASK;
                return;
            }
            UpdateTitleTextSprite(128, g_titleSelectionId);

        case 6:
            if (g_fading_state < 0) {
                g_titleOptionsFading = 7;
                g_fade_type_id = 1;
                g_fading_counter = 0xC000;
                fade_update();
                UpdateTitleTextSprite(128, g_titleSelectionId);
                return;
            }

        case 8:
            if (g_fading_state < 0) {
                g_titleOptionsFading = 9;
                g_fade_type_id = 1;
                g_fading_counter = 0xF800;
                fade_update();
                UpdateTitleTextSprite(128, g_titleSelectionId);
                return;
            }
            break;

        case 7:
            if (g_fading_state < 0) {
                g_titleOptionsFading = 8;
                g_fade_type_id = 1;
                g_fading_counter = 0x8000;
                fade_update();
                UpdateTitleTextSprite(0x80, g_titleSelectionId);
                return;
            }

        case 9:
            if (g_fading_state < 0) {
                g_titleOptionsFading = 4;
                g_fade_type_id = 2;
                g_fading_counter = 0x270;
                fade_update();
                UpdateTitleTextSprite(0x80, g_titleSelectionId);
                return;
            }

        default:
            break;
        }

        UpdateTitleTextSprite(0x80, g_titleSelectionId);
        return;
    }

    switch (g_titleOptionsFading) {
        case 0:
            g_titleOptionsFading = 1;
            g_titleDemoTime = 0x80;
            goto option_selected;
        case 1:
    option_selected:
            g_titleDemoTime -= 4;
            UpdateTitleTextSprite(-0x80 - (char)g_titleDemoTime, 0);
            if (g_titleDemoTime == 0) {
                g_titleOptionsFading = 2;
                g_titleDemoTime = 0x708;
            }
            if ((g_PlayerPadPressed & 0xeff) || sidewinderPress) {
                g_titleOptionsFading = 2;
                g_titleDemoTime = 0x708;
            }
            break;

        case 2:
            g_titleDemoTime--;
            UpdateTitleTextSprite(0x80, 0);
            if (g_titleDemoTime == 0) {
                g_titleOptionsFading = 3;
                g_fade_type_id = 2;
                g_fading_counter = 0x400;
                fade_update();
            }
            if ((g_PlayerPadPressed & 0xeff) || sidewinderPress) {
                g_titleMode = 1;
                g_titleOptionsFading = 2;
            }
            break;

        case 3:
            if (g_fading_state > 0x7B80) {
                g_fading_state = 0x7FFF;
                g_fading_counter = 0;
                g_titleSelectionId = 0;
                g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_STANDALONE;
                title_exit_loop();
            }
            if ((g_PlayerPadPressed & 0xeff) || sidewinderPress) {
                g_titleOptionsFading = 2;
                g_fading_state = -1;
                g_titleDemoTime = 0x708;
            }
            UpdateTitleTextSprite(0x80, 0);
            break;

        case 4:
            UpdateTitleTextSprite(0x80, 0);
            if (g_fading_state > 0x7B80) {
                g_titleMode = 1;
                g_titleOptionsFading = 0;
                g_fading_state = 0x7FFF;
                g_fading_counter = 0;
                g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_STANDALONE;
            }
            break;
    }
}

// ============================================================================
// title_state (0x00430470)
// Title screen state: displays title, waits for player selection,
// then chains to game_start, logos_state, or characterSelectionScreen.
// ============================================================================
void title_state(void)
{
    int i;

	g_main_state_flags &= ~MSF_INTENSITY_RAMP;
	g_PlayerPadHeldPrev = 0;
	g_PlayerPadHeld = 0;
	g_RawPadHeld = 0;
	g_PlayerPadPressed = 0;
	g_playingGameFlag = 0;
	g_menu_choice_id = 0;

    setMenuScreenOffset(320, 240, 0, 0, 0);
    CenterScreenOrigin();
    clear_textures();
    set_scene_render_param(0xc0);
    sounds_reset();

    g_loadDataDestPointer = g_DataBuffer;
    LoadSoundBank(BANK_TITLE, g_DataBuffer);

    g_fading_state = -1;
    g_titleLoopFlag = 0;
    g_SpecialRoomLightState = 0xFFFF;
    g_titleMode = 0;
    g_titleOptionsFading = 0;

    init_title_screen();

    // Opt-in unattended reference run for the Dreamcast opening port.
    // This skips only menus and movies; game_start still runs normally.
    if (std::getenv("RE1_OPENING_AUTORUN")) {
        Task_chain((void*)characterSelectionScreen);
        return;
    }

    // empty_00497c10(0);
    // empty_0040abb0((void*)0, 0, 0, 0);

    g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_STANDALONE;
    // 0x0047b950 call site: the original calls 0x00483510 here, a stub that
    // just returns 0 - call dropped

    setMenuScreenOffset(320, 240, 0, 0, 1);
    Task_sleep(1);

#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: after a Battle Game is lost, open on the menu (no intro
    // film, no PRESS START) with BATTLE MODE's choice up and BATTLE GAME on
    // it, so another try is one press away. B on the character select comes
    // back the same way to the choice it was reached from:
    // g_titleBattleReturn 1 BATTLE MODE, 2 NEW GAME (ORIGINAL MODE),
    // 3 NEW GAME (ARRANGE MODE); 4 the menu itself, on NEW GAME (EXIT GAME
    // from the pause, PauseMenu.cpp).
    const unsigned char returnTo = g_titleBattleReturn;
    const bool battleReturn = returnTo != 0 && s_titleMenuFont != 0;
    g_titleBattleReturn = 0;
    if (battleReturn) {
        g_titleMode = 1;
        g_titleOptionsFading = 0;
        s_titleCursor = (returnTo == 1) ? TITLE_ENTRY_BATTLE : 0;
        g_titleSelectionId = 1;
        s_titleModeMenu = (unsigned char)(returnTo != 4);
        s_titleModeKind = (unsigned char)(returnTo == 1);
        s_titleModeCursor = (returnTo == 1) ? s_titleBattleCursor : (unsigned char)(returnTo == 3);
    }
    if (!battleReturn && g_fmvPlayCount < 1) {
#else
    if (g_fmvPlayCount < 1) {
#endif
        g_selectedFmvId = 0;
        g_fmvDataPointer = g_loadDataDestPointer;
        g_fmvPlayCount = 0x10;
        g_main_state_flags = g_main_state_flags | MSF_FMV_REQUEST;
        Task_sleep(1);
    }

    g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_REBUILD;
    Task_sleep(1);

    do {
        update_title_options();
        Task_sleep(1);
    } while (g_titleLoopFlag != 0);

    // legacy gpu wait
    if (g_GPU_VENDOR_ID == 1) {
        for (i = 180; i != 0; i--) {
            Task_sleep(1);
        }
    }

    cleanup_texture_slot(12);
#ifdef RE1DC_DIRECT_OPENING_TEST
    cleanup_texture_slot(TITLE_FONT_SLOT);
#endif

    switch (g_titleSelectionId) {
    case 0:
        nullsub_0047eb80();
        g_main_state_flags2 |= MSF2_ATTRACT_DEMO;
        Task_chain((void*)game_start);
        Task_chain((void*)logos_state);
        return;

    case 1:
        nullsub_0047eb80();
        Task_chain((void*)characterSelectionScreen);

    case 2:
    case 3:
        g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_STANDALONE;
        LoadSaveGameState(1, 0x80180000, 0, 1, 0);
        g_loadSaveStateFlag = 0;
        Game_timer = g_gameTimerSnapshot;
        g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_STANDALONE;
        nullsub_0047eb80();
        Task_chain((void*)game_start);

    default:
        return;
    }
}

// nullsub_0047eb80 - empty no-op in the original PC build.
// likely a PS1 version function stripped during the PC port.
void nullsub_0047eb80(void) { }
