// ExtremeMenu.cpp - Extreme Battle's own menu. Port addition, no original
// address.
//
// The title's BATTLE MODE -> EXTREME BATTLE opens it (TitleScreen.cpp, title
// sub-screen 3), as Resident Evil 2's Extreme Battle has its own menu (its
// BIO2DC.EXE 0x118E48): LOAD GAME, GAME START, RESULT, EXIT over the mode's
// picture, under the "Extreme Battle" logo. The picture is the owner's
// (data/exmenu.pix); the logo is RE2's own (data/exlogo.tim, its glow turned
// green; dreamcast/tools/make_extreme_assets.py makes both). As in RE2 the
// two words slide in from either side and flash as they meet, then settle in
// one line, at RE2's own pace (below); here the glow then breathes slowly.
// The glow is drawn added onto the picture (display_texture_rect_add), so it
// lights what is under it. The entries are in Resident Evil's own title
// lettering (the owner's design: the green logo kept, the menu RE1's).
// LOAD GAME and RESULT come with mid-run saves and the records: shown, not
// chosen yet.
#include "../Globals.h"
#include "FileLoader.h"
#include "../system/AssetPath.h"
#include "../platform/platform.h"
#include <cstdio>

#ifdef RE1DC_DIRECT_OPENING_TEST

#define EXMENU_LOGO_SLOT 30         // Extras' and Game Options' slot: never up together
#define EXMENU_ENTRIES   4
// Its timings are RE2's, measured from the owner's recording (60 updates a
// second): the picture fades up from black before the logo, the words slide
// in and flash as they meet, the entries are there at once. GAME START: a
// white flash, the picture darkening under the bright logo, the other
// entries going, then logo and GAME START fading slowly out - about 3.9 s
// from the press to black. The owner wanted it to land harder and go
// sooner: GAME START's impact (MENU_SOUND_EX_START), the white flash, then
// black in about 0.7 s, as the player select's choice goes.
#define EXMENU_PICTURE   36         // updates the picture takes to fade up (0.6 s)
#define EXMENU_SLIDE     30         // updates the words take to come in (0.5 s)
#define EXMENU_FLASH     6          // updates the meeting flash lasts
#define EXMENU_IN        (EXMENU_PICTURE + EXMENU_SLIDE + EXMENU_FLASH)
#define EXOUT_FLASH      15         // GAME START's white flash (0.25 s)
#define EXOUT_DARK       15         // the picture darkening under the logo (0.25 s)
#define EXOUT_DARK_LEVEL 200
#define EXMENU_SHADE     115        // the picture at 55% under the logo (the owner's chosen mock-up)
#define EXMENU_ROW_Y     150        // the entries, in the title's own lettering, a row each
#define EXMENU_ROW_GAP   19
#define EXOUT_OTHERS_AT  6          // the other entries fade from here...
#define EXOUT_OTHERS     12         // ...over this
#define EXOUT_FADE_AT    15         // then everything fades out, once the flash has gone...
#define EXOUT_FADE       27         // ...over 0.45 s

static const bool s_exEnabled[EXMENU_ENTRIES] = { false, true, false, true };

// The logo page: "Extreme" in rows 0..82, "Battle" in 83..170 (as
// make_extreme_assets.py prints them), and where each settles.
struct ExLogoPart {
    short u, v, w, h;               // on the page
    short x, y;                     // on the screen, settled
};
static const ExLogoPart s_exLogo[2] = {
    { 0, 0, 184, 83, 2, 14 },       // Extreme
    { 0, 83, 132, 88, 184, 14 },    // Battle
};

static int  s_exTime = 0;           // updates since the menu came up
static int  s_exCursor = 1;
static bool s_exStart = false;
static int  s_exOut = 0;            // updates since GAME START, 0 before

// A full-screen rect over the menu: the black fade (front: over the logo, or
// behind: between the picture and the logo) or the white flash.
static void exmenu_rect(bool white, int level, bool front)
{
    if (level <= 0) return;
    if (level > 255) level = 255;
    RectDrawDesc rect = g_FadingRect;
    rect.textureId = (unsigned int)((white ? 1 : 2) | 4) << 28;
    rect.r = rect.g = rect.b = (unsigned char)level;
    if (!white && level >= 255) {               // full black: the opaque fill
        rect.textureId = 0;
        rect.r = rect.g = rect.b = 0;
    }
    if (front) draw_rect(&rect, 0, 0);
    else draw_rect(&rect, 3, 1);                // under the logo and entries, as the pause's dim
}

static bool exmenu_file_exists(const char* path)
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

int ExtremeMenu_Available(void)
{
    return exmenu_file_exists(GAME_DATA_ROOT "data\\exmenu.pix") &&
           exmenu_file_exists(GAME_DATA_ROOT "data\\exlogo.tim") &&
           exmenu_file_exists(GAME_DATA_ROOT "data\\conffont.tim");
}

void ExtremeMenu_Open(void)
{
    const unsigned char bank = g_TextureBankID;
    const unsigned char page = g_TextureCurrentPage;
    LoadFile(GAME_DATA_ROOT "data\\exlogo.tim", g_TimImageBuffer__bitmap, 0x20);
    LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, EXMENU_LOGO_SLOT, 4, 0, 0, 0);
    g_TextureBankID = bank;
    g_TextureCurrentPage = page;
    LoadFile(GAME_DATA_ROOT "data\\exmenu.pix", g_TimImageBuffer__bitmap, 0x20);
    display_image(0, g_TimImageBuffer__bitmap, 320, 240);
    // Its music (Sound/ex_menu.wav, RE1's unused track 2; saturn/battle_music.py
    // --extreme), played once as the screen comes up, as RE2's mode does.
    Battle_PlayTrack("ex_menu", false);
    s_exTime = 0;
    s_exCursor = 1;
    s_exStart = false;
    s_exOut = 0;
}

void ExtremeMenu_Close(void)
{
    cleanup_texture_slot(EXMENU_LOGO_SLOT);
    if (!s_exStart) Battle_PlayTrack(NULL, false);     // back to the title: its music stops
}

// GAME START was chosen: the title starts the run once the menu has faded.
bool ExtremeMenu_StartChosen(void)
{
    return s_exStart;
}

// 1 while the menu stays up, 0 to leave it (GAME START or EXIT, or B).
int ExtremeMenu_Update(void)
{
    s_exTime++;
    if (s_exOut > 0) {
        // GAME START chosen: RE2's slow way out, then the title takes over
        // (its own fade finds the screen already black).
        if (++s_exOut > EXOUT_FADE_AT + EXOUT_FADE) return 0;
        ExtremeMenu_Draw();
        return 1;
    }
    const DWORD pressed = g_PlayerPadPressed;
    if (s_exTime >= EXMENU_IN) {
        const int before = s_exCursor;
        if (pressed & 0x1000) s_exCursor = (s_exCursor + EXMENU_ENTRIES - 1) % EXMENU_ENTRIES;
        if (pressed & 0x4000) s_exCursor = (s_exCursor + 1) % EXMENU_ENTRIES;
        if (s_exCursor != before) MenuFeel_Sound(MENU_SOUND_CURSOR);
        if (pressed & 0x0040) {                         // B: back to the title
            MenuFeel_Sound(MENU_SOUND_CANCEL);
            return 0;
        }
        if (pressed & 0x0080) {                         // A
            if (!s_exEnabled[s_exCursor]) {
                MenuFeel_Sound(MENU_SOUND_CANCEL);      // not there yet
            } else if (s_exCursor == 1) {
                MenuFeel_Sound(MENU_SOUND_EX_START);
                s_exStart = true;
                s_exOut = 1;
            } else {
                MenuFeel_Sound(MENU_SOUND_CANCEL);
                return 0;                               // EXIT
            }
        }
    }
    ExtremeMenu_Draw();
    return 1;
}

void ExtremeMenu_Draw(void)
{
    const int t = s_exTime;
    const int out = s_exOut;
    // The picture fading up, before anything else shows.
    if (t < EXMENU_PICTURE) {
        const int level = 255 * (EXMENU_PICTURE - t) / EXMENU_PICTURE;
        exmenu_rect(false, level > EXMENU_SHADE ? level : EXMENU_SHADE, false);
        return;
    }
    // The picture held at 55% under the logo; after GAME START it darkens.
    int dark = EXMENU_SHADE;
    if (out > 0) {
        const int o = out < EXOUT_DARK ? out : EXOUT_DARK;
        dark += (EXOUT_DARK_LEVEL - EXMENU_SHADE) * o / EXOUT_DARK;
    }
    exmenu_rect(false, dark, false);
    // The words slide in from either side, flash as they meet, then settle;
    // the glow then breathes between 3/4 and full.
    const int ts = t - EXMENU_PICTURE;
    unsigned char shade = 128;
    bool flash = false;
    for (int i = 0; i < 2; i++) {
        const ExLogoPart& p = s_exLogo[i];
        short x = p.x;
        if (ts < EXMENU_SLIDE) {
            const int from = (i == 0) ? -p.w : 320;
            x = (short)(from + (p.x - from) * ts / EXMENU_SLIDE);
        } else if (ts < EXMENU_SLIDE + EXMENU_FLASH) {
            flash = true;
        } else if (out == 0) {
            shade = (unsigned char)MenuFeel_Pulse(128);
            if (shade < 96) shade = 96;
        }
        display_texture_rect_add(EXMENU_LOGO_SLOT, x, p.y, p.w, p.h, p.u, p.v, p.w, p.h, shade, 2);
        if (flash) {
            // the meeting flash: the word added again, fading out
            const int left = EXMENU_SLIDE + EXMENU_FLASH - ts;
            display_texture_rect_add(EXMENU_LOGO_SLOT, x, p.y, p.w, p.h, p.u, p.v, p.w, p.h,
                                     (unsigned char)(128 * left / EXMENU_FLASH), 2);
        }
    }
    if (t < EXMENU_IN) return;
    // The entries, centred under the logo, in Resident Evil's own title
    // lettering (menufont.tim, which the title keeps loaded - the owner's
    // design: the green logo kept, the menu RE1's), there at once as RE2's,
    // shaded as the title's menu: the chosen one pulsing, the others half,
    // the ones not there yet darker. After GAME START the others fade away.
    static const char* const s_exText[EXMENU_ENTRIES] = { "LOAD GAME", "GAME START", "RESULT", "EXIT" };
    for (int i = 0; i < EXMENU_ENTRIES; i++) {
        int level = (i == s_exCursor) ? (out > 0 ? 128 : MenuFeel_Pulse(128)) : (s_exEnabled[i] ? 64 : 40);
        if (out > 0 && i != s_exCursor) {
            const int o = out - EXOUT_OTHERS_AT;
            if (o >= EXOUT_OTHERS) continue;
            if (o > 0) level = level * (EXOUT_OTHERS - o) / EXOUT_OTHERS;
        }
        const short y = (short)(EXMENU_ROW_Y + i * EXMENU_ROW_GAP);
        TitleMenu_Text(s_exText[i], (short)((320 - TitleMenu_Width(s_exText[i])) / 2), y, (unsigned char)level);
    }
    if (out > 0) {
        // GAME START's white flash, then everything fading slowly to black.
        if (out < EXOUT_FLASH) exmenu_rect(true, 255 * (EXOUT_FLASH - out) / EXOUT_FLASH, true);
        if (out > EXOUT_FADE_AT) exmenu_rect(false, 255 * (out - EXOUT_FADE_AT) / EXOUT_FADE, true);
    }
}

#endif // RE1DC_DIRECT_OPENING_TEST
