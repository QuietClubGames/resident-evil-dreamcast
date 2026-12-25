// Extras.cpp - the Extras menu. Port addition, no original address.
//
// Opened from the Dreamcast title menu like Game Config (TitleScreen.cpp),
// which fades it in and out. Its screens are drawn over baked pictures from
// the disc (dreamcast/tools/make_extras_assets.py), with the title's menu
// font for headings and Game Config's small font for everything else, and
// they use the port's menu sounds, fades and pulse (MenuFeel.cpp). Moving
// between its own screens fades through black too.
//
// Every entry is open from the start; nothing is unlocked by play yet.
#include "../Globals.h"
#include "../system/AssetPath.h"
#include "../platform/platform.h"
#include "FileLoader.h"
#include "../marni/MarniSound.h"
#include "../marni/MarniXInput.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef RE1DC_DIRECT_OPENING_TEST

enum ExtrasScreen {
    EXTRAS_MENU,
    EXTRAS_COSTUMES,
    EXTRAS_VIEWER,
    EXTRAS_GALLERY,
    EXTRAS_MOVIES,
    EXTRAS_SOUND,
    EXTRAS_CREDITS,
};

struct ExtrasEntry {
    const char* name;           // menu font: capitals only
    const char* description;    // small font
    ExtrasScreen screen;
};
static const ExtrasEntry s_extrasEntries[] = {
    { "COSTUMES",      "CHOOSE WHAT EACH CHARACTER WEARS",   EXTRAS_COSTUMES },
    { "MODEL VIEWER",  "TURN, ZOOM AND ANIMATE THE MODELS",  EXTRAS_VIEWER   },
    { "ART GALLERY",   "ARTWORK FROM THE COLLECTION",        EXTRAS_GALLERY  },
    { "MOVIE THEATER", "WATCH THE GAME'S MOVIES",            EXTRAS_MOVIES   },
    { "SOUND TEST",    "MUSIC, SOUND EFFECTS AND VOICES",    EXTRAS_SOUND    },
    { "CREDITS",       "THE PEOPLE BEHIND THIS RELEASE",     EXTRAS_CREDITS  },
};
#define EXTRAS_ENTRY_COUNT ((int)(sizeof(s_extrasEntries) / sizeof(s_extrasEntries[0])))

// Colours as they appear on screen.
#define INK_R 232
#define INK_G 214
#define INK_B 186
#define GOLD_R 240
#define GOLD_G 196
#define GOLD_B 110
#define DIM_R 170
#define DIM_G 146
#define DIM_B 118

// The game's pad word (g_PlayerPadPressed), after the control type's mapping.
#define PADW_UP     0x1000
#define PADW_RIGHT  0x2000
#define PADW_DOWN   0x4000
#define PADW_LEFT   0x8000
#define PADW_ACTION 0x0080      // A
#define PADW_BACK   0x0840      // B (cancel), or Start
#define PADW_CANCEL 0x0040      // B alone

static ExtrasScreen s_screen = EXTRAS_MENU;
static ExtrasScreen s_nextScreen = EXTRAS_MENU;
static int s_switching = 0;          // fading out towards s_nextScreen
static int s_menuCursor = 0;
static int s_creditsPage = 0;

static bool extras_file_exists(const char* path)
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

static void extras_background(const char* path)
{
    LoadFile(path, g_TimImageBuffer__bitmap, 0x20);
    display_image(0, g_TimImageBuffer__bitmap, 320, 240);
}

// A page's own picture - the plain one with dark strips baked in behind its
// rows, as Game Options has (make_extras_assets.py) - or the plain one.
static void extras_page_background(const char* path)
{
    extras_background(extras_file_exists(path) ? path : GAME_DATA_ROOT "data\\extrasbg.pix");
}

static void extras_text(const char* text, short x, short y, int r, int g, int b)
{
    ConfigFont_Text(text, x, y, (unsigned char)r, (unsigned char)g, (unsigned char)b);
}

static void extras_text_right(const char* text, short right, short y, int r, int g, int b)
{
    extras_text(text, (short)(right - ConfigFont_Width(text)), y, r, g, b);
}

static void extras_text_centre(const char* text, short centre, short y, int r, int g, int b)
{
    extras_text(text, (short)(centre - ConfigFont_Width(text) / 2), y, r, g, b);
}

// The heading in Game Options' colours: the title lettering cream with a
// dark edge, as make_options_assets.py bakes GAME OPTIONS.
static void extras_heading(const char* text)
{
    TitleMenu_Heading(text, 12, 4, 128);
}

static void extras_help(const char* text)
{
    extras_text_right(text, 308, 225, 220, 204, 178);
}

// The selected entry, as Game Config marks its row: a pulsing gold frame
// round it, with ">" and the entry's text inside in the same gold. Also the
// colour to write the selected entry in (small-font lists).
#define SELECT_R 255
#define SELECT_G 236
#define SELECT_B 130
static void extras_select_frame(short x, short y, short w, short h, bool arrow = true)
{
    const unsigned char r = (unsigned char)MenuFeel_Pulse(SELECT_R);
    const unsigned char g = (unsigned char)MenuFeel_Pulse(SELECT_G);
    const unsigned char b = (unsigned char)MenuFeel_Pulse(SELECT_B);
    ConfigFont_Rect(x, y, w, 1, r, g, b);
    ConfigFont_Rect(x, (short)(y + h - 1), w, 1, r, g, b);
    ConfigFont_Rect(x, y, 1, h, r, g, b);
    ConfigFont_Rect((short)(x + w - 1), y, 1, h, r, g, b);
    if (arrow) extras_text(">", (short)(x + 5), (short)(y + (h - 11) / 2), r, g, b);
}

static void extras_select_text(const char* text, short x, short y)
{
    extras_text(text, x, y, MenuFeel_Pulse(SELECT_R), MenuFeel_Pulse(SELECT_G), MenuFeel_Pulse(SELECT_B));
}

// ---------------------------------------------------------------------------
// The menu
// ---------------------------------------------------------------------------
static int extras_menu_update(void)
{
    const DWORD pressed = g_PlayerPadPressed;
    const int cursor = s_menuCursor;
    if (pressed & PADW_UP)   s_menuCursor = (s_menuCursor + EXTRAS_ENTRY_COUNT - 1) % EXTRAS_ENTRY_COUNT;
    if (pressed & PADW_DOWN) s_menuCursor = (s_menuCursor + 1) % EXTRAS_ENTRY_COUNT;
    if (s_menuCursor != cursor) MenuFeel_Sound(MENU_SOUND_CURSOR);
    if (pressed & PADW_BACK) {                  // back to the title
        MenuFeel_Sound(MENU_SOUND_CANCEL);
        return 0;
    }
    if (pressed & PADW_ACTION) {
        MenuFeel_Sound(MENU_SOUND_DECIDE);
        s_nextScreen = s_extrasEntries[s_menuCursor].screen;
        s_switching = 1;
        MenuFeel_FadeOut();
    }
    return 1;
}

static void extras_menu_draw(void)
{
    extras_heading("EXTRAS");
    for (int i = 0; i < EXTRAS_ENTRY_COUNT; i++) {
        const short y = (short)(50 + i * 24);
        if (i == s_menuCursor) {
            extras_select_frame(10, (short)(y - 3), 180, 19);
            TitleMenu_Heading(s_extrasEntries[i].name, 26, y, (unsigned char)MenuFeel_Pulse(128));
        } else {
            // the headings' cream, a little dimmer than the chosen one
            TitleMenu_Heading(s_extrasEntries[i].name, 26, y, 100);
        }
    }
    extras_text(s_extrasEntries[s_menuCursor].description, 12, 200, INK_R, INK_G, INK_B);
    extras_help("A SELECT    B BACK");
}

// ---------------------------------------------------------------------------
// Credits
// ---------------------------------------------------------------------------
static bool extras_read_text(const char* path, char* buffer, int size);

// The pages are pictures baked from the owner's credits text
// (make_extras_assets.py, EXCREDn.PIX): a page of text is more letters than
// the game can queue as sprites in one frame (MAX_SPRITE_COMMANDS).
static int s_creditsPages = 0;

static void credits_show_page(void)
{
    char path[64];
    sprintf(path, GAME_DATA_ROOT "data\\excred%d.pix", s_creditsPage);
    if (extras_file_exists(path)) extras_background(path);
    else extras_background(GAME_DATA_ROOT "data\\extrasbg.pix");
}

static void credits_enter(void)
{
    char text[16];
    s_creditsPages = 0;
    if (extras_read_text(GAME_DATA_ROOT "data\\excred.txt", text, sizeof(text))) s_creditsPages = atoi(text);
    s_creditsPage = 0;
    credits_show_page();
}

static int credits_update(void)
{
    const DWORD pressed = g_PlayerPadPressed;
    if ((pressed & PADW_RIGHT) && s_creditsPage + 1 < s_creditsPages) {
        s_creditsPage++;
        MenuFeel_Sound(MENU_SOUND_CURSOR);
        credits_show_page();
    }
    if ((pressed & PADW_LEFT) && s_creditsPage > 0) {
        s_creditsPage--;
        MenuFeel_Sound(MENU_SOUND_CURSOR);
        credits_show_page();
    }
    return (pressed & PADW_BACK) == 0;
}

static void credits_draw(void)
{
    extras_heading("CREDITS");
    if (s_creditsPages == 0) extras_text_centre("NO CREDITS ON THIS DISC", 160, 110, DIM_R, DIM_G, DIM_B);
    if (s_creditsPages > 1) {
        char page[24];
        sprintf(page, "PAGE %d OF %d", s_creditsPage + 1, s_creditsPages);
        extras_text(page, 12, 225, DIM_R, DIM_G, DIM_B);
        extras_help("< > PAGE    B BACK");
    } else {
        extras_help("B BACK");
    }
}

// ---------------------------------------------------------------------------
// Lists read from the disc (make_extras_assets.py)
// ---------------------------------------------------------------------------
// Read a small text file into `buffer` (NUL-terminated); false if missing.
static bool extras_read_text(const char* path, char* buffer, int size)
{
    if (!extras_file_exists(path)) return false;
    const size_t got = LoadFile(path, g_TimImageBuffer__bitmap, 0x20);
    if (got == (size_t)-1) return false;
    const int n = (int)((got < (size_t)(size - 1)) ? got : (size_t)(size - 1));
    memcpy(buffer, g_TimImageBuffer__bitmap, n);
    buffer[n] = 0;
    return true;
}

// Next line of `text` at *at, without its end; NULL at the end.
static char* extras_next_line(char* text, int* at)
{
    if (text[*at] == 0) return NULL;
    char* line = text + *at;
    while (text[*at] != 0 && text[*at] != '\n') (*at)++;
    if (text[*at] == '\n') text[(*at)++] = 0;
    const int len = (int)strlen(line);
    if (len > 0 && line[len - 1] == '\r') line[len - 1] = 0;
    return line;
}

static void extras_time(char* out, int seconds)
{
    sprintf(out, "%d:%02d", seconds / 60, seconds % 60);
}

// Up and down repeat while held, as the game's own lists do. The held state
// is g_RawPadHeld: g_PlayerPadHeld is, despite its name, this update's
// presses again (PlayerPad_Update).
static int s_repeatTimer = 0;
static int extras_list_step(void)
{
    const DWORD pressed = g_PlayerPadPressed;
    const DWORD held = g_RawPadHeld;
    if (pressed & PADW_UP)   { s_repeatTimer = 0; return -1; }
    if (pressed & PADW_DOWN) { s_repeatTimer = 0; return 1; }
    if (held & (PADW_UP | PADW_DOWN)) {
        // The menus update 60 times a second: start after a third of a
        // second, then step 15 times a second.
        if (++s_repeatTimer > 20 && (s_repeatTimer & 3) == 0) return (held & PADW_UP) ? -1 : 1;
    } else {
        s_repeatTimer = 0;
    }
    return 0;
}

// Keep `cursor` inside a window of `rows` starting at *top.
static void extras_scroll(int cursor, int* top, int rows, int count)
{
    if (cursor < *top) *top = cursor;
    if (cursor >= *top + rows) *top = cursor - rows + 1;
    if (*top > count - rows) *top = count - rows;
    if (*top < 0) *top = 0;
}

// ---------------------------------------------------------------------------
// Movie Theater
// ---------------------------------------------------------------------------
struct ExtrasFilm {
    unsigned char fmv;
    unsigned short seconds;
    char title[30];
};
#define FILM_MAX 32
#define FILM_SHEET_SLOT 30          // EXMOVn.TIM go in texture slots 30..
#define FILM_SHEETS_MAX 8
#define FILM_ROWS 8
static ExtrasFilm s_films[FILM_MAX];
static int s_filmCount = 0;
static int s_filmCursor = 0;
static int s_filmTop = 0;
static int s_filmSheets = 0;
static int s_filmReturning = 0;     // a film was asked for: put the screen back afterwards

static void films_load_list(void)
{
    static char text[2048];
    s_filmCount = 0;
    if (!extras_read_text(GAME_DATA_ROOT "data\\exmovie.txt", text, sizeof(text))) return;
    int at = 0;
    char* line;
    while ((line = extras_next_line(text, &at)) != NULL && s_filmCount < FILM_MAX) {
        int fmv = 0, seconds = 0, used = 0;
        if (sscanf(line, "%d|%d|%n", &fmv, &seconds, &used) < 2 || used == 0) continue;
        ExtrasFilm& film = s_films[s_filmCount++];
        film.fmv = (unsigned char)fmv;
        film.seconds = (unsigned short)seconds;
        strncpy(film.title, line + used, sizeof(film.title) - 1);
        film.title[sizeof(film.title) - 1] = 0;
    }
}

static void films_enter(void)
{
    if (s_filmCount == 0) films_load_list();
    const unsigned char bank = g_TextureBankID;
    const unsigned char page = g_TextureCurrentPage;
    s_filmSheets = 0;
    for (int k = 0; k < FILM_SHEETS_MAX && k * 4 < s_filmCount; k++) {
        char path[64];
        sprintf(path, GAME_DATA_ROOT "data\\exmov%d.tim", k);
        if (!extras_file_exists(path)) break;
        LoadFile(path, g_TimImageBuffer__bitmap, 0x20);
        LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, FILM_SHEET_SLOT + k, 4, 0, 0, 0);
        s_filmSheets = k + 1;
    }
    g_TextureBankID = bank;
    g_TextureCurrentPage = page;
}

static void films_leave(void)
{
    for (int k = 0; k < s_filmSheets; k++) cleanup_texture_slot(FILM_SHEET_SLOT + k);
    s_filmSheets = 0;
}

static int films_update(void)
{
    if (s_filmReturning) {
        // Back from a film: the movie player took the screen.
        s_filmReturning = 0;
        extras_page_background(GAME_DATA_ROOT "data\\exfilmbg.pix");
    }
    const int step = extras_list_step();
    if (step != 0 && s_filmCount > 0) {
        s_filmCursor = (s_filmCursor + s_filmCount + step) % s_filmCount;
        MenuFeel_Sound(MENU_SOUND_CURSOR);
    }
    extras_scroll(s_filmCursor, &s_filmTop, FILM_ROWS, s_filmCount);
    if ((g_PlayerPadPressed & PADW_ACTION) && s_filmCount > 0) {
        MenuFeel_Sound(MENU_SOUND_DECIDE);
        g_selectedFmvId = s_films[s_filmCursor].fmv;
        g_main_state_flags |= MSF_FMV_REQUEST;
        s_filmReturning = 1;
    }
    return (g_PlayerPadPressed & PADW_BACK) == 0;
}

static void films_draw(void)
{
    extras_heading("MOVIE THEATER");
    if (s_filmCount == 0) {
        extras_text_centre("NO FILMS ON THIS DISC", 160, 110, DIM_R, DIM_G, DIM_B);
        extras_help("B BACK");
        return;
    }
    for (int row = 0; row < FILM_ROWS && s_filmTop + row < s_filmCount; row++) {
        const int i = s_filmTop + row;
        const short y = (short)(34 + row * 22);
        if (i == s_filmCursor) {
            extras_select_frame(4, (short)(y - 2), 160, 15);
            extras_select_text(s_films[i].title, 17, y);
        } else {
            extras_text(s_films[i].title, 17, y, INK_R, INK_G, INK_B);      // Game Options' cream
        }
    }
    if (s_filmTop > 0)                          extras_text("^", 80, 24, INK_R, INK_G, INK_B);
    if (s_filmTop + FILM_ROWS < s_filmCount)    extras_text("V", 80, 208, INK_R, INK_G, INK_B);

    // The still, in a thin frame, and the film's length under it.
    const short px = 172, py = 40, pw = 136, ph = 102;
    ConfigFont_Rect(px - 2, py - 2, pw + 4, 1, 110, 84, 56);
    ConfigFont_Rect(px - 2, py + ph + 1, pw + 4, 1, 110, 84, 56);
    ConfigFont_Rect(px - 2, py - 2, 1, ph + 4, 110, 84, 56);
    ConfigFont_Rect(px + pw + 1, py - 2, 1, ph + 4, 110, 84, 56);
    const int sheet = s_filmCursor / 4;
    const int cell = s_filmCursor % 4;
    if (sheet < s_filmSheets) {
        display_texture_rect(FILM_SHEET_SLOT + sheet, px, py, pw, ph,
                             (short)((cell % 2) * 128), (short)((cell / 2) * 96), 128, 96, 128, 2);
    }
    char length[24];
    char time[12];
    extras_time(time, s_films[s_filmCursor].seconds);
    sprintf(length, "LENGTH %s", time);
    extras_text(length, px, (short)(py + ph + 10), INK_R, INK_G, INK_B);
    extras_help("A PLAY    B BACK");
}

// ---------------------------------------------------------------------------
// Sound Test
// ---------------------------------------------------------------------------
struct ExtrasSound {
    char name[13];
    unsigned short seconds;
};
#define SOUND_MAX 1280
#define SOUND_LISTS 3
#define SOUND_ROWS 12
static const char* const s_soundListNames[SOUND_LISTS] = { "MUSIC", "EFFECTS", "VOICES" };
static const char* const s_soundFolders[SOUND_LISTS] = { "sound", "sound", "voice" };
static ExtrasSound s_sounds[SOUND_MAX];
static int s_soundStart[SOUND_LISTS];
static int s_soundCount[SOUND_LISTS];
static int s_soundLoaded = 0;
static int s_soundList = 0;
static int s_soundCursor[SOUND_LISTS];
static int s_soundTop[SOUND_LISTS];
static int s_soundBank = 0;         // the sound playing, 0 = none
static int s_soundPlaying = -1;     // its index in s_sounds
static DWORD s_soundStarted = 0;
static int s_soundSavedBgm = 0;

static void sounds_load_list(void)
{
    static char text[24576];
    s_soundLoaded = 1;
    int total = 0;
    int list = -1;
    for (int i = 0; i < SOUND_LISTS; i++) { s_soundStart[i] = 0; s_soundCount[i] = 0; }
    if (!extras_read_text(GAME_DATA_ROOT "data\\exsound.txt", text, sizeof(text))) return;
    int at = 0;
    char* line;
    while ((line = extras_next_line(text, &at)) != NULL) {
        if (line[0] == '#') {
            list++;
            if (list >= SOUND_LISTS) break;
            s_soundStart[list] = total;
            continue;
        }
        if (list < 0 || total >= SOUND_MAX) continue;
        char* bar = strchr(line, '|');
        if (bar == NULL) continue;
        *bar = 0;
        ExtrasSound& sound = s_sounds[total++];
        strncpy(sound.name, line, sizeof(sound.name) - 1);
        sound.name[sizeof(sound.name) - 1] = 0;
        sound.seconds = (unsigned short)atoi(bar + 1);
        s_soundCount[list]++;
    }
}

static void sounds_stop(void)
{
    if (s_soundBank != 0) {
        setSndStop(s_soundBank);
        destroySndBank(s_soundBank);
        if (g_BgmSoundBank == s_soundBank) g_BgmSoundBank = s_soundSavedBgm;
    }
    s_soundBank = 0;
    s_soundPlaying = -1;
}

static void sounds_play(int list, int index)
{
    sounds_stop();
    char path[64];
    sprintf(path, GAME_DATA_ROOT "%s\\%s.wav", s_soundFolders[list], s_sounds[index].name);
    const int bank = loadSndBankFromWav(path);
    if (bank == 0) return;
    pan_set(bank, 0);
    set_volume(bank, -1);
    // Music follows the Game Config music volume, as the game's own does.
    if (list == 0) {
        s_soundSavedBgm = g_BgmSoundBank;
        g_BgmSoundBank = bank;
    }
    // Music loops as the game plays it (SetSndSlot's loop flag repeats the
    // whole track without a gap, bgm_load_and_start); effects and voices
    // play once.
    SetSndSlot(bank, list == 0 ? 1 : 0);
    s_soundBank = bank;
    s_soundPlaying = index;
    s_soundStarted = plat_time_ms();
}

static void sounds_enter(void)
{
    if (!s_soundLoaded) sounds_load_list();
}

static void sounds_leave(void)
{
    sounds_stop();
}

static int sounds_update(void)
{
    const DWORD pressed = g_PlayerPadPressed;
    if (s_soundBank != 0 && getSndStat(s_soundBank) != 1) sounds_stop();     // finished
    if (pressed & (PADW_LEFT | PADW_RIGHT)) {
        s_soundList = (s_soundList + SOUND_LISTS + ((pressed & PADW_LEFT) ? -1 : 1)) % SOUND_LISTS;
        MenuFeel_Sound(MENU_SOUND_CURSOR);
    }
    const int count = s_soundCount[s_soundList];
    int& cursor = s_soundCursor[s_soundList];
    const int step = extras_list_step();
    if (step != 0 && count > 0) {
        cursor = (cursor + count + step) % count;
        MenuFeel_Sound(MENU_SOUND_CURSOR);
    }
    extras_scroll(cursor, &s_soundTop[s_soundList], SOUND_ROWS, count);
    if ((pressed & PADW_ACTION) && count > 0) {
        const int index = s_soundStart[s_soundList] + cursor;
        if (s_soundPlaying == index) sounds_stop();          // A again stops it
        else sounds_play(s_soundList, index);
    }
    if (pressed & PADW_BACK) sounds_stop();
    return (pressed & PADW_BACK) == 0;
}

static void sounds_draw(void)
{
    extras_heading("SOUND TEST");
    // The three lists as tabs.
    short x = 12;
    for (int i = 0; i < SOUND_LISTS; i++) {
        const short w = (short)(ConfigFont_Width(s_soundListNames[i]) + 12);
        if (i == s_soundList) {
            ConfigFont_Rect(x, 26, w, 13, 70, 40, 18);
            extras_text(s_soundListNames[i], (short)(x + 6), 27, 255, 240, 210);
        } else {
            extras_text(s_soundListNames[i], (short)(x + 6), 27, INK_R, INK_G, INK_B);
        }
        x = (short)(x + w + 4);
    }
    const int list = s_soundList;
    const int count = s_soundCount[list];
    if (count == 0) {
        extras_text_centre("NO SOUNDS LISTED ON THIS DISC", 160, 110, DIM_R, DIM_G, DIM_B);
        extras_help("B BACK");
        return;
    }
    char text[40];
    for (int row = 0; row < SOUND_ROWS && s_soundTop[list] + row < count; row++) {
        const int i = s_soundTop[list] + row;
        const ExtrasSound& sound = s_sounds[s_soundStart[list] + i];
        const short y = (short)(46 + row * 13);
        const bool on = (i == s_soundCursor[list]);
        const bool playing = (s_soundStart[list] + i == s_soundPlaying);
        sprintf(text, "%s", sound.name);
        for (char* c = text; *c; c++) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
        if (on) {
            extras_select_frame(4, (short)(y - 1), 124, 13);
            extras_select_text(text, 17, y);
        } else {
            extras_text(text, 17, y, playing ? GOLD_R : INK_R, playing ? GOLD_G : INK_G, playing ? GOLD_B : INK_B);
        }
        extras_time(text, sound.seconds);
        extras_text_right(text, 123, y, INK_R, INK_G, INK_B);
    }
    // Now playing, with how far it has got.
    const short px = 136;
    extras_text("NOW PLAYING", px, 50, INK_R, INK_G, INK_B);
    if (s_soundPlaying >= 0) {
        const ExtrasSound& sound = s_sounds[s_soundPlaying];
        sprintf(text, "%s", sound.name);
        for (char* c = text; *c; c++) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
        extras_text(text, px, 66, GOLD_R, GOLD_G, GOLD_B);
        int elapsed = (int)((plat_time_ms() - s_soundStarted) / 1000);
        if (s_soundPlaying < s_soundStart[0] + s_soundCount[0] && sound.seconds > 0) {
            elapsed %= sound.seconds;                  // music: round again
        } else if (elapsed > sound.seconds) {
            elapsed = sound.seconds;
        }
        const int fill = (sound.seconds > 0) ? 168 * elapsed / sound.seconds : 0;
        ConfigFont_Rect(px, 90, 170, 6, 40, 26, 14);
        ConfigFont_Rect(px + 1, 91, (short)fill, 4, GOLD_R, GOLD_G, GOLD_B);
        extras_time(text, elapsed);
        extras_text(text, px, 100, INK_R, INK_G, INK_B);
        extras_time(text, sound.seconds);
        extras_text_right(text, (short)(px + 170), 100, INK_R, INK_G, INK_B);
    } else {
        extras_text("-", px, 66, DIM_R, DIM_G, DIM_B);
    }
    extras_help("A PLAY/STOP  < > LIST  B BACK");
}

// ---------------------------------------------------------------------------
// The live character - shared by Costumes and the Model Viewer
// ---------------------------------------------------------------------------
// Drawn the way the original Option Mode draws the player in its framed
// window (OptionsMenu.cpp, options_menu / options_menu_render): three white
// lights, a fixed camera, the player stood at a fixed place in front of it.
// The model is loaded the way the game loads the player when a game starts
// (SetupCharacterData): texture page 7 of bank 0x16, LoadEntityModel, the
// bare-handed weapon file. g_playerEntity is put back as it was afterwards.
extern void InitScaMatrix(int param1, ScaMatrixData* scaData);
extern void SetWeaponBodyParts(unsigned char param1);
extern void LoadEntityModel(void);
extern void Object_DeleteAll(int a);
extern void InitPlayerEntity(void);
extern void options_render_entity(int ent);
extern void Re1DcSettingsSave(void);
// For creatures, loaded the way room_set loads a room's enemies (RoomInit.cpp).
extern void LoadEntityEMD(Entity* em, unsigned char entity_id);
extern void Entity_SetJoints(Entity* em, unsigned int param2);
extern void InitAnimStructure(void* animHeaderValue);
extern unsigned int SetupJointStructures(unsigned int param1);
extern void ResetJointTransforms(void);

static int s_modelLight0[4];
static int s_modelLight1[4];
static int s_modelLight2[4];
static unsigned char s_modelSavedEntity[sizeof(g_playerEntity)];
static unsigned char s_modelSavedEnemy[sizeof(Entity)];
static int s_modelSaved = 0;
static int s_modelLoaded = 0;
static int s_modelSavedBank = 0;
static int s_modelSavedPage = 0;
static Entity* s_model = NULL;          // the player entity, or the first enemy slot for a creature
static Entity* s_modelSavedCurrent = NULL;  // ENTITY as it was
static unsigned int s_modelMesh = 0;    // the model's TMD (an AnimDataHeader)
static int s_modelTurn = 10;            // added to the facing each update
static int s_faceOnHold = 0;            // Costumes: updates the model stays face on before it turns

// The moves the model can show: the animation tables it has (a player has the
// weapon file's and the model's own), less the one-frame poses.
struct ModelMove {
    unsigned int header;
    unsigned int base;
    unsigned char id;
};
#define MODEL_MOVES_MAX 96
static ModelMove s_moves[MODEL_MOVES_MAX];
static int s_moveCount = 0;
static int s_move = 0;

static void moves_add(unsigned int header, unsigned int base)
{
    if (header == 0 || base == 0) return;
    // Each entry is (frames, offset of its frame list); the first list starts
    // where the table ends.
    const unsigned short* table = (const unsigned short*)base;
    const int count = table[1] / 4;
    for (int i = 0; i < count && i < 256 && s_moveCount < MODEL_MOVES_MAX; i++) {
        if (table[i * 2] <= 1) continue;
        ModelMove& move = s_moves[s_moveCount++];
        move.header = header;
        move.base = base;
        move.id = (unsigned char)i;
    }
}

static void model_move_restart(void);

static void model_set_move(int move)
{
    s_move = move;
    model_move_restart();
    if (s_model == NULL || s_moveCount == 0) return;
    s_model->animationId = s_moves[move].id;
    s_model->animation_frame_id = 0;
    s_model->timing_control = 0;
    s_model->blend_counter = 0;
}

static void model_light(int* light, int x, int y, int z)
{
    light[0] = x;
    light[1] = y;
    light[2] = z;
    unsigned char* colour = (unsigned char*)&light[3];
    colour[0] = colour[1] = colour[2] = 0x80;
    colour[3] = 0;
}

static void model_begin(void)
{
    memcpy(s_modelSavedEntity, &g_playerEntity, sizeof(g_playerEntity));
    memcpy(s_modelSavedEnemy, &g_EnemiesList[0], sizeof(Entity));
    s_modelSavedCurrent = ENTITY;
    s_modelSaved = 1;
    s_modelLoaded = 0;
    s_model = NULL;
    s_moveCount = 0;
    s_modelSavedBank = g_TextureBankID;
    s_modelSavedPage = g_TextureCurrentPage;
    model_light(s_modelLight0, 100, 0x50, -780);
    model_light(s_modelLight1, -100, 0x50, -780);
    model_light(s_modelLight2, -100, 0, -780);
    FUN_0040ac80(0, s_modelLight0);
    FUN_0040ac80(1, s_modelLight1);
    FUN_0040ac80(2, s_modelLight2);
    setBackColor(409, 409, 409);
    set_scene_render_param(0xcf);
    MATRIX camera;
    memset(&camera, 0, sizeof(camera));
    camera.m[1][1] = 5000;
    MatrixToCamera(&camera);
    SetSubpixelOffset(0xa0, 0x78);
}

// Load `character`'s playable model (0 Chris, 1 Jill, 3 Rebecca) in costume
// `costume` (0 = the game's own; see ExtraCostume_*) holding `weapon`. Not
// Barry: his char12.emd has a mesh object fewer than a playable model needs
// (the bare hand a weapon replaces), so loading it as the player reads past
// its table - he is shown from his partner model (BARRY_MODEL) instead.
static void model_load(int character, int costume, int weapon)
{
    const int choice = (character == 3) ? 2 : character;     // g_costumeChoice index, none for Barry
    unsigned char kept = 0;
    if (character != 2) {
        kept = g_costumeChoice[choice];
        g_costumeChoice[choice] = (unsigned char)costume;
    }
    ENTITY = (Entity*)&g_playerEntity;
    InitPlayerEntity();
    g_playerEntity.id = (unsigned char)character;
    g_TextureCurrentPage = 7;
    g_TextureBankID = 0x16;
    Object_DeleteAll(0);
    LoadEntityModel();
    InitScaMatrix(0, &g_playerEntity.scaMatrixData);
    SetWeaponBodyParts(0xe);
    g_playerEntity.equippedWeaponId = (unsigned char)weapon;
    LoadEquippedWeaponAnimation((unsigned char)weapon, 0xe, (unsigned int)g_animationBuffer,
                                (unsigned int)g_animObjectBuffer);
    if (character != 2) g_costumeChoice[choice] = kept;
    g_TextureBankID = (unsigned char)s_modelSavedBank;
    g_TextureCurrentPage = (unsigned char)s_modelSavedPage;

    g_playerEntity.unk_8c = 0;
    g_playerEntity.attackAnim = 0;
    g_playerEntity.animation_frame_id = 0;
    g_playerEntity.unk_bf = 0;
    g_playerEntity.speed.x = 0;
    g_playerEntity.animationId = 1;
    g_playerEntity.animFrameId = 0;
    s_model = (Entity*)&g_playerEntity;
    s_modelMesh = g_playerEntity.modelLoadBuffer - 0xc;     // InitAnimStructure left it on the first object
    s_moveCount = 0;
    moves_add(g_playerEntity.jointMoveData0, g_playerEntity.jointMoveData1);    // the weapon file's
    moves_add(g_playerEntity.animHeader, g_playerEntity.animBase);              // the model's own
    s_modelLoaded = 1;
    model_move_restart();
}

// Where the original Option Mode stands the player, facing the camera: the
// Costumes screen's frame - raised COSTUME_RAISE pixels with the frame
// (make_extras_assets.py, RAISE), so its top lines up with the first outfit.
#define COSTUME_RAISE 15
// The facings that show a model face on to the camera, measured in the
// emulator. Straight ahead down the camera's axis is 0xC00 (0 is her left
// side, 0x400 her back, 0x800 her right), but neither screen stands the model
// on that axis, so it turns towards the camera by the angle it stands off it:
// the Costumes frame stands left of it (0xB00), the Model Viewer's stage right
// of it (0xCC0; atan(61 px / 207 projection) = 0xBB). The original Option
// Mode's 0xCE4 was a three-quarter view here, and with the turntable going she
// showed her side by the time she was seen.
#define MODEL_FACE_ON 0xB00
#define VIEW_FACE_ON  0xCC0
static void model_stand_in_frame(void)
{
    Entity* e = s_model;
    e->scaMatrixData.localMatrix.t[0] = 0x960;
    e->scaMatrixData.localMatrix.t[1] = 0x834 - COSTUME_RAISE * 5700 / 207;   // 207 / depth: the projection
    e->scaMatrixData.localMatrix.t[2] = -700;
    e->position.pad = 0;
    e->angle = MODEL_FACE_ON;
    e->angle_z = 0;
    s_faceOnHold = 180;     // held face on for 3 s, as the Model Viewer waits before it turns
}

// A creature or other character by its entity id (the enemy model table:
// enemy/em10<id>.emd), into the first enemy slot and the game's data buffer,
// as room_set loads a room's enemies. `tick` loads the Hunter's Tick model.
#define BARRY_MODEL 0x22            // em1022.emd, Barry as the partner
static void model_load_enemy(int id, int tick)
{
    Entity* enemy = &g_EnemiesList[0];
    void* const keptDest = g_loadDataDestPointer;
    const unsigned char keptPlayerId = g_playerEntity.id;
    ENTITY = enemy;
    memset(enemy, 0, sizeof(Entity));
    enemy->status_flags = 1;
    enemy->id = (unsigned char)id;
    g_playerEntity.id = 0;                  // the Chris-scenario copies of the files
    g_TextureBankID = 0x06;                 // where room_set puts enemies' textures
    g_TextureCurrentPage = 0x0a;
    Object_DeleteAll(0);
    g_loadDataDestPointer = g_DataBuffer;
    EnemyVariant_Request(tick);
    LoadEntityEMD(enemy, (unsigned char)(id + 4));
    EnemyVariant_Request(0);
    Entity_SetJoints(enemy, 0x7c);
    InitAnimStructure((void*)enemy->modelLoadBuffer);
    g_loadDataDestPointer = (void*)SetupJointStructures((unsigned int)g_loadDataDestPointer);
    ResetJointTransforms();
    InitScaMatrix(0, &enemy->scaMatrixData);
    g_loadDataDestPointer = keptDest;
    g_playerEntity.id = keptPlayerId;
    g_TextureBankID = (unsigned char)s_modelSavedBank;
    g_TextureCurrentPage = (unsigned char)s_modelSavedPage;
    s_model = enemy;
    s_modelMesh = enemy->modelLoadBuffer - 0xc;             // InitAnimStructure left it on the first object
    s_moveCount = 0;
    moves_add(enemy->animHeader, enemy->animBase);
    s_modelLoaded = 1;
    model_move_restart();
}

// Framing for the Model Viewer: the model is turned about the middle of its
// skeleton and stood far enough from the camera to fit the screen, from its
// joints in the first frame of its first move. The renderer projects with
// g_sceneRenderParam (0xcf, set by model_begin) over the depth.
#define MODEL_CAMERA_Z  5000        // model_begin's camera, looking down -z
#define MODEL_PROJECT   207
static int s_fitX = 0, s_fitY = 0, s_fitZ = 0;
static int s_fitDepth = 0;          // 0: the Costumes screen's fixed place instead

// Each point of the model's mesh in the pose its joints hold now, handed to
// `visit`: the mesh is one object per joint (the model's TMD, whose header
// model_load put in s_modelMesh), its vertices in that joint's space.
template <typename Visit>
static void model_each_vertex(Visit visit)
{
    const Entity* e = s_model;
    const AnimDataHeader* mesh = (const AnimDataHeader*)s_modelMesh;
    if (mesh == NULL || (mesh->resolved & 1) == 0) return;
    const int objects = (mesh->slotCount < e->jointCount) ? mesh->slotCount : e->jointCount;
    for (int i = 0; i < objects; i++) {
        const MATRIX& w = e->jointsStructs[i].world;
        const short* v = (const short*)mesh->slots[i].data0;
        const int count = mesh->slots[i].pad_04;
        if (v == NULL || count <= 0 || count > 4096) continue;
        for (int k = 0; k < count; k++, v += 4) {
            const int x = ((w.m[0][0] * v[0] + w.m[0][1] * v[1] + w.m[0][2] * v[2]) >> 12) + w.t[0];
            const int y = ((w.m[1][0] * v[0] + w.m[1][1] * v[1] + w.m[1][2] * v[2]) >> 12) + w.t[1];
            const int z = ((w.m[2][0] * v[0] + w.m[2][1] * v[1] + w.m[2][2] * v[2]) >> 12) + w.t[2];
            visit(x, y, z);
        }
    }
}

// Pose the model in frame `frame` of the current move, at the origin.
static void model_pose(int frame)
{
    Entity* e = s_model;
    ENTITY = e;
    e->animation_frame_id = (unsigned char)frame;
    e->timing_control = 0;
    e->blend_counter = 0;
    if (s_moveCount > 0) Joint_move(0, s_moves[s_move].header, s_moves[s_move].base, 0x400);
    EntityComputeJointWorldMatrices(0);
}

#define MODEL_FIT_SAMPLES 24        // frames of the move the fit looks at, spread over it

// Fit the current move: every pose it passes through stays on the stage.
static void model_fit(int topY, int bottomY, int width)
{
    Entity* e = s_model;
    const short angle = e->angle;
    e->angle = 0;
    e->scaMatrixData.localMatrix.t[0] = 0;
    e->scaMatrixData.localMatrix.t[1] = 0;
    e->scaMatrixData.localMatrix.t[2] = 0;
    int frames = 1;
    if (s_moveCount > 0) frames = ((const unsigned short*)s_moves[s_move].base)[s_moves[s_move].id * 2];
    if (frames < 1) frames = 1;
    if (frames > 255) frames = 255;
    const int samples = (frames < MODEL_FIT_SAMPLES) ? frames : MODEL_FIT_SAMPLES;
    // The box round the mesh in all those poses.
    int minX = 0x7fffffff, maxX = -0x7fffffff, minY = 0x7fffffff, maxY = -0x7fffffff;
    int minZ = 0x7fffffff, maxZ = -0x7fffffff;
    for (int sample = 0; sample < samples; sample++) {
        model_pose(sample * frames / samples);
        model_each_vertex([&](int x, int y, int z) {
            if (x < minX) minX = x;
            if (x > maxX) maxX = x;
            if (y < minY) minY = y;
            if (y > maxY) maxY = y;
            if (z < minZ) minZ = z;
            if (z > maxZ) maxZ = z;
        });
    }
    if (minX > maxX) {
        // No mesh to measure: the joints, with room for what hangs off them.
        minX = minY = minZ = 0x7fffffff;
        maxX = maxY = maxZ = -0x7fffffff;
        for (int i = 0; i < e->jointCount; i++) {
            const MATRIX& w = e->jointsStructs[i].world;
            if (w.t[0] < minX) minX = w.t[0];
            if (w.t[0] > maxX) maxX = w.t[0];
            if (w.t[1] < minY) minY = w.t[1];
            if (w.t[1] > maxY) maxY = w.t[1];
            if (w.t[2] < minZ) minZ = w.t[2];
            if (w.t[2] > maxZ) maxZ = w.t[2];
        }
        minY -= 300; maxY += 300; minX -= 300; maxX += 300; minZ -= 300; maxZ += 300;
    }
    s_fitX = (minX + maxX) / 2;
    s_fitY = (minY + maxY) / 2;
    s_fitZ = (minZ + maxZ) / 2;
    // Turning, it sweeps a circle round that middle.
    int radius = 0;
    for (int sample = 0; sample < samples; sample++) {
        model_pose(sample * frames / samples);
        model_each_vertex([&](int x, int, int z) {
            const float dx = (float)(x - s_fitX);
            const float dz = (float)(z - s_fitZ);
            const int r = (int)sqrtf(dx * dx + dz * dz);
            if (r > radius) radius = r;
        });
    }
    if (radius == 0) radius = ((maxX - minX) > (maxZ - minZ) ? (maxX - minX) : (maxZ - minZ)) / 2;
    const int height = (maxY - minY) * 105 / 100 + 60;
    radius = radius * 105 / 100 + 30;
    int depth = height * MODEL_PROJECT / (bottomY - topY);
    const int across = 2 * radius * MODEL_PROJECT / (width - 4);
    if (across > depth) depth = across;
    // Nearer than the depth of what sticks out towards the camera, and the
    // near clip (2 * the projection) cuts it.
    if (depth < radius + 2 * MODEL_PROJECT + 100) depth = radius + 2 * MODEL_PROJECT + 100;
    s_fitDepth = depth;
    model_set_move(s_move);
    e->angle = angle;
}

// Stand the fitted model `depth` from the camera with its middle at screen
// point (centreX, centreY), turned about that middle. The camera looks down
// -z with x mirrored: screen x = 160 - x * 207 / depth.
static void model_place(int depth, int centreX, int centreY)
{
    Entity* e = s_model;
    MATRIX turn;
    RotMatrix((SVECTOR*)((unsigned char*)e + 0x72), &turn);
    const int rx = (turn.m[0][0] * s_fitX + turn.m[0][2] * s_fitZ) >> 12;
    const int rz = (turn.m[2][0] * s_fitX + turn.m[2][2] * s_fitZ) >> 12;
    e->scaMatrixData.localMatrix.t[0] = -rx + (160 - centreX) * depth / MODEL_PROJECT;
    e->scaMatrixData.localMatrix.t[1] = -s_fitY + (centreY - 120) * depth / MODEL_PROJECT;
    e->scaMatrixData.localMatrix.t[2] = MODEL_CAMERA_Z - depth - rz;
}

// Playing a move. The menus update 60 times a second and the game's
// animations are made for its 30, so a frame is stepped every other update.
// A move whose last pose is not its first (an attack, a death) holds that last
// pose for a while before it starts again; one that comes back round (walking,
// standing) just loops. Which it is shows the first time it ends.
#define MODEL_HOLD_STEPS 45         // 1.5 s of held last pose, at 30 steps a second
#define MODEL_POSE_JOINTS 24
static int s_animTick = 0;
static int s_holdSteps = 0;
static int s_moveLoops = -1;        // -1 not known yet, 0 holds, 1 loops
static SVECTOR s_firstPose[MODEL_POSE_JOINTS];

static void model_move_restart(void)
{
    s_holdSteps = 0;
    s_moveLoops = -1;
    s_animTick = 0;
}

// One step of the current move (header/base: its table).
static void model_step(unsigned int header, unsigned int base)
{
    Entity* e = s_model;
    if (s_holdSteps > 0) {
        --s_holdSteps;
        return;
    }
    const int startFrame = e->animation_frame_id;
    const bool ended = Joint_move(0, header, base, 0x400) != 0;
    const int joints = e->jointCount < MODEL_POSE_JOINTS ? e->jointCount : MODEL_POSE_JOINTS;
    if (startFrame == 0 && !ended) {
        for (int i = 0; i < joints; i++) s_firstPose[i] = e->jointsStructs[i].rotation;
    }
    if (ended) {
        if (s_moveLoops < 0) {
            // The last pose against the first: a joint more than about 11
            // degrees out (0x80 of 0x1000) means it does not come back round.
            s_moveLoops = 1;
            for (int i = 0; i < joints && s_moveLoops; i++) {
                const SVECTOR& a = s_firstPose[i];
                const SVECTOR& b = e->jointsStructs[i].rotation;
                const short d[3] = { (short)((a.x - b.x) << 4), (short)((a.y - b.y) << 4),
                                     (short)((a.z - b.z) << 4) };
                for (int k = 0; k < 3; k++) {
                    if ((d[k] >> 4) > 0x80 || (d[k] >> 4) < -0x80) s_moveLoops = 0;
                }
            }
        }
        if (s_moveLoops == 0) s_holdSteps = MODEL_HOLD_STEPS;
    }
}

// Animate and draw the model. Call once an update, while the screen is up.
// `depth` 0 keeps it where it was put (the Costumes screen's frame).
static void model_draw_with(unsigned int header, unsigned int base, int depth, int centreX, int centreY)
{
    if (!s_modelLoaded || s_model == NULL) return;
    Entity* e = s_model;
    ENTITY = e;
    e->has_enter_switch_zone = 1;
    // EntityComputeJointWorldMatrices builds the body's rotation from the
    // facing each update.
    e->angle = (short)((e->angle + s_modelTurn) & 0xFFF);
    if (depth != 0) model_place(depth, centreX, centreY);
    if ((s_animTick++ & 1) == 0) model_step(header, base);
    EntityComputeJointWorldMatrices(0);
    EntityApplyLookAtRotation();
    options_render_entity((int)e);
}

static void model_draw_at(int depth, int centreX, int centreY)
{
    if (s_moveCount > 0) model_draw_with(s_moves[s_move].header, s_moves[s_move].base, depth, centreX, centreY);
    else if (s_model != NULL) model_draw_with(s_model->animHeader, s_model->animBase, depth, centreX, centreY);
}

// The Costumes screen: standing still, as the original Option Mode shows the
// player - move 1 of the weapon file's set (OptionsMenu.cpp). Barry, from
// his partner model, has the same standing move as its move 6. The floor
// shadow under him is part of the background picture (make_extras_assets.py,
// SHADOW): he always stands at the same place, x 0x960 and floor y 0x834
// less the raise, 5700 from the camera - screen (73, 181). A translucent 2D
// shadow queued
// under the 3D pass does not survive the PowerVR's list order.
#define BARRY_STANDING_MOVE 6
static void model_draw(void)
{
    if (!s_modelLoaded || s_model == NULL) return;
    Entity* e = s_model;
    unsigned int header, base;
    if (e == (Entity*)&g_playerEntity) {
        header = g_playerEntity.jointMoveData0;
        base = g_playerEntity.jointMoveData1;
        e->animationId = 1;
    } else {
        header = e->animHeader;
        base = e->animBase;
        e->animationId = BARRY_STANDING_MOVE;
    }
    model_draw_with(header, base, 0, 0, 0);
}

static void model_end(void)
{
    if (s_modelLoaded) Object_DeleteAll(0);
    s_modelLoaded = 0;
    s_model = NULL;
    s_moveCount = 0;
    if (s_modelSaved) {
        memcpy(&g_playerEntity, s_modelSavedEntity, sizeof(g_playerEntity));
        memcpy(&g_EnemiesList[0], s_modelSavedEnemy, sizeof(Entity));
        ENTITY = s_modelSavedCurrent;
    }
    s_modelSaved = 0;
    g_TextureBankID = (unsigned char)s_modelSavedBank;
    g_TextureCurrentPage = (unsigned char)s_modelSavedPage;
}

// ---------------------------------------------------------------------------
// Costumes
// ---------------------------------------------------------------------------
#define COSTUME_TABS 4
static const char* const s_costumeTabs[COSTUME_TABS] = { "CHRIS", "JILL", "BARRY", "REBECCA" };
#define OUTFITS_MAX 16
static int s_costumeTab = 0;
static int s_outfits[OUTFITS_MAX];      // costume numbers on offer, 0 = the game's own
static int s_outfitCount = 0;
static int s_outfitCursor = 0;
static int s_previewDelay = 0;          // updates until the highlighted outfit is loaded

static int costume_choice_index(int tab)
{
    return (tab == 3) ? 2 : (tab == 2) ? 3 : tab;     // Barry's is the fourth choice
}

static int costume_worn(int tab)
{
    const int c = costume_choice_index(tab);
    return (c < 0) ? 0 : g_costumeChoice[c];
}

// The outfits `character` (0 Chris, 1 Jill, 2 Barry, 3 Rebecca) can wear,
// into out[]: the game's own first, then its closet outfits, then the rest in
// table order. Returns how many.
static int outfits_for(int character, int* out)
{
    int count = 0;
    out[count++] = 0;
    const int c = costume_choice_index(character);
    if (c >= 0) {
        for (int pass = 0; pass < 2; pass++) {
            for (int costume = 1; costume <= ExtraCostume_Count() && count < OUTFITS_MAX; costume++) {
                const bool closet = strncmp(ExtraCostume_Name(costume), "CLOSET", 6) == 0;
                if (closet == (pass == 0) && ExtraCostume_Covers(costume, c)) out[count++] = costume;
            }
        }
    }
    return count;
}

static void costume_list(void)
{
    s_outfitCount = outfits_for(s_costumeTab, s_outfits);
    s_outfitCursor = 0;
    for (int i = 0; i < s_outfitCount; i++) {
        if (s_outfits[i] == costume_worn(s_costumeTab)) s_outfitCursor = i;
    }
    s_previewDelay = 1;
}

static void costumes_enter(void)
{
    extras_background(GAME_DATA_ROOT "data\\excostbg.pix");
    model_begin();
    costume_list();
}

static void costumes_leave(void)
{
    model_end();
}

static int costumes_update(void)
{
    if (s_faceOnHold > 0) {
        --s_faceOnHold;
        s_modelTurn = 0;
    } else {
        s_modelTurn = 10;
    }
    const DWORD pressed = g_PlayerPadPressed;
    // The triggers change character too, left and right as the D-pad's: read
    // from the pad itself (the game's word has no trigger bits), each pull once.
    static DWORD s_costumePadPrev = 0;
    const DWORD pad = g_pMasterInputState.joysticks[0].currPress;
    const DWORD padPressed = pad & ~s_costumePadPrev;
    s_costumePadPrev = pad;
    const bool tabLeft = (pressed & PADW_LEFT) || (padPressed & PAD_HW_LTRIG);
    const bool tabRight = (pressed & PADW_RIGHT) || (padPressed & PAD_HW_RTRIG);
    if (tabLeft != tabRight) {
        s_costumeTab = (s_costumeTab + COSTUME_TABS + (tabLeft ? -1 : 1)) % COSTUME_TABS;
        MenuFeel_Sound(MENU_SOUND_CURSOR);
        costume_list();
    }
    const int step = extras_list_step();
    if (step != 0 && s_outfitCount > 1) {
        s_outfitCursor = (s_outfitCursor + s_outfitCount + step) % s_outfitCount;
        MenuFeel_Sound(MENU_SOUND_CURSOR);
        s_previewDelay = 12;            // load once the cursor has come to rest
    }
    if (g_Re1DcViewerTest >= 4 && s_costumeTab != 2) {
        // Emulator checks: the outfit holding each weapon in turn, 3 s apart
        // (g_Re1DcViewerTest counts them: 4 + the weapon shown).
        static int s_weaponTestClock = 0;
        if (++s_weaponTestClock >= 180) {
            s_weaponTestClock = 0;
            const int weapon = (g_Re1DcViewerTest - 4) % 7 + 1;
            g_Re1DcViewerTest = 4 + weapon;
            model_load(s_costumeTab, s_outfits[s_outfitCursor], weapon);
            model_stand_in_frame();
        }
    }
    if (s_previewDelay > 0 && --s_previewDelay == 0) {
        if (s_costumeTab == 2) {
            // Barry in the outfit under the cursor: his partner model loads
            // through the costume lookup like any other's.
            const unsigned char kept = g_costumeChoice[3];
            g_costumeChoice[3] = (unsigned char)s_outfits[s_outfitCursor];
            model_load_enemy(BARRY_MODEL, 0);
            g_costumeChoice[3] = kept;
        } else {
            model_load(s_costumeTab, s_outfits[s_outfitCursor], 0);
        }
        model_stand_in_frame();
    }
    const int c = costume_choice_index(s_costumeTab);
    if ((pressed & PADW_ACTION) && c >= 0 && s_outfits[s_outfitCursor] != g_costumeChoice[c]) {
        MenuFeel_Sound(MENU_SOUND_DECIDE);
        ExtraCostume_Select(c, s_outfits[s_outfitCursor]);
        Re1DcSettingsSave();
    }
    return (pressed & PADW_BACK) == 0;
}

static void costumes_draw(void)
{
    // The portrait of the character whose outfits are on screen, on the
    // VMU's screen (dreamcast/port/vmu_screen_kos.cpp): tabs Chris, Jill,
    // Barry, Rebecca; its portraits Chris, Jill, Rebecca, Barry.
    extern void Re1DcVmuPortrait(int who);
    static const int kTabPortrait[COSTUME_TABS] = { 0, 1, 3, 2 };
    Re1DcVmuPortrait(kTabPortrait[s_costumeTab]);
    extras_heading("COSTUMES");
    model_draw();
    // The four characters.
    short x = 140;
    for (int i = 0; i < COSTUME_TABS; i++) {
        const short w = (short)(ConfigFont_Width(s_costumeTabs[i]) + 8);
        if (i == s_costumeTab) {
            ConfigFont_Rect(x, 26, w, 13, 70, 40, 18);
            extras_text(s_costumeTabs[i], (short)(x + 4), 27, 255, 240, 210);
        } else {
            extras_text(s_costumeTabs[i], (short)(x + 4), 27, DIM_R, DIM_G, DIM_B);
        }
        x = (short)(x + w + 3);
    }
    // The outfits on offer, the worn one marked.
    const int worn = costume_worn(s_costumeTab);
    for (int i = 0; i < s_outfitCount; i++) {
        const short y = (short)(50 + i * 17);
        const char* name = (s_outfits[i] == 0) ? "GAME DEFAULT" : ExtraCostume_Name(s_outfits[i]);
        const bool on = (i == s_outfitCursor);
        // Selected: Game Config's frame. The worn one's gold mark sits at
        // the frame's left, which leaves the names 164 pixels - the longest,
        // DS CHEERLEADER, is 154 in the menu font.
        if (on) extras_select_frame(132, (short)(y - 3), 182, 18, false);
        // Game Options' row style: cream, the highlighted one gold and pulsing.
        if (on) extras_text(name, 146, (short)(y + 3), MenuFeel_Pulse(GOLD_R), MenuFeel_Pulse(GOLD_G), MenuFeel_Pulse(GOLD_B));
        else    extras_text(name, 146, (short)(y + 3), INK_R, INK_G, INK_B);
        if (s_outfits[i] == worn) ConfigFont_Rect(137, (short)(y + 4), 5, 5, GOLD_R, GOLD_G, GOLD_B);
    }
    if (s_outfitCount <= 1) extras_text("NO OTHER OUTFITS YET", 146, 72, DIM_R, DIM_G, DIM_B);
    extras_text("GOLD MARK = WORN", 152, 200, DIM_R, DIM_G, DIM_B);
    extras_help("< > OR L R CHARACTER  A WEAR  B BACK");
}

// ---------------------------------------------------------------------------
// Model Viewer
// ---------------------------------------------------------------------------
// Every character and creature model of the game on a black stage, turning
// slowly; the pad turns it, zooms and steps through its moves, and the
// S.T.A.R.S. members change outfit and weapon. Up and down choose the model.
// Plant 42 is left out: its model (em1008) is only the vine that hangs from
// the ceiling; the plant itself is part of its room's picture.
// The triggers, X and Y are read from the pad itself: the game's pad word
// does not carry them (as the item viewer's zoom, MainMenu.cpp).
enum ViewerKind {
    VIEW_MEMBER,        // a playable model: id 0 Chris, 1 Jill, 3 Rebecca
    VIEW_ENEMY,         // an enemy-table model: enemy/em10<id>.emd
    VIEW_TICK,          // the Saturn's Tick, in place of the Hunter (EnemyVariant_Tick)
    VIEW_ZWESKER,       // the Saturn's zombie Wesker, battle/em1017.emd (the Battle Game's)
    VIEW_CREATURE,      // a creature made in Blender (RE1DC_CREATURE_FILE), when the disc has one
    VIEW_FEMALE,        // the female zombie (RE1DC_FEMALE_ZOMBIE_FILE), when the disc has her
    VIEW_PROTO,         // a 1995 prototype look, enemy/proto/em10<id>.emd (EnemyVariant_Proto)
    VIEW_PURPLE,        // the purple Hunter (RE1DC_PURPLE_HUNTER_FILE), when the disc has him
};
extern volatile int g_Re1DcViewerKind;
struct ViewerModel {
    unsigned char group;    // index into s_viewerGroups
    const char* listName;   // small font, at most 17 letters
    const char* name;       // menu font: capitals and spaces only
    const char* note;       // small font, or NULL
    unsigned char kind;
    unsigned char id;
};
static const char* const s_viewerGroups[] = { "S.T.A.R.S.", "CREATURES", "BOSSES" };
static const ViewerModel s_viewerModels[] = {
    { 0, "CHRIS",             "CHRIS",       "CHRIS REDFIELD",   VIEW_MEMBER, 0 },
    { 0, "JILL",              "JILL",        "JILL VALENTINE",   VIEW_MEMBER, 1 },
    { 0, "BARRY",             "BARRY",       "BARRY BURTON",     VIEW_ENEMY,  BARRY_MODEL },
    { 0, "REBECCA",           "REBECCA",     "REBECCA CHAMBERS", VIEW_MEMBER, 3 },
    { 0, "WESKER",            "WESKER",      "ALBERT WESKER",    VIEW_ENEMY,  0x24 },
    { 0, "RICHARD",           "RICHARD",     "RICHARD AIKEN",    VIEW_ENEMY,  0x27 },
    { 0, "ENRICO",            "ENRICO",      "ENRICO MARINI",    VIEW_ENEMY,  0x28 },
    { 1, "ZOMBIE WHITE COAT", "ZOMBIE",      "WHITE COAT",       VIEW_ENEMY,  0x00 },
    { 1, "ZOMBIE GREEN COAT", "ZOMBIE",      "GREEN COAT",       VIEW_ENEMY,  0x11 },
    { 1, "ZOMBIE NAKED",      "ZOMBIE",      "NAKED",            VIEW_ENEMY,  0x01 },
    { 1, "ZOMBIE TECHNICIAN", "ZOMBIE",      "TECHNICIAN",       VIEW_FEMALE, 0x00 },
    { 1, "ZOMBIE, 1995",      "ZOMBIE",      "1995 PROTOTYPE",   VIEW_PROTO,  0x00 },
    { 1, "CERBERUS",          "CERBERUS",    NULL,               VIEW_ENEMY,  0x02 },
    { 1, "CERBERUS, 1995",    "CERBERUS",    "1995 PROTOTYPE",   VIEW_PROTO,  0x02 },
    { 1, "CROW",              "CROW",        NULL,               VIEW_ENEMY,  0x05 },
    { 1, "WASP",              "WASP",        NULL,               VIEW_ENEMY,  0x07 },
    { 1, "ADDER",             "ADDER",       NULL,               VIEW_ENEMY,  0x0A },
    { 1, "WEB SPINNER",       "WEB SPINNER", NULL,               VIEW_ENEMY,  0x03 },
    { 1, "HUNTER",            "HUNTER",      NULL,               VIEW_ENEMY,  0x06 },
    { 1, "HUNTER, 1995",      "HUNTER",      "1995 PROTOTYPE",   VIEW_PROTO,  0x06 },
    { 1, "HUNTER, PURPLE",    "HUNTER",      "PURPLE",           VIEW_PURPLE, 0x06 },
    { 1, "TICK",              "TICK",        "FROM THE SATURN",  VIEW_TICK,   0x06 },
    { 1, "ZOMBIE WESKER",     "ZOMBIE WESKER", "FROM THE SATURN", VIEW_ZWESKER, 0x01 },
    { 1, "CHIMERA",           "CHIMERA",     NULL,               VIEW_ENEMY,  0x09 },
    { 1, "NEPTUNE",           "NEPTUNE",     NULL,               VIEW_ENEMY,  0x0B },
    { 2, "BLACK TIGER",       "BLACK TIGER", NULL,               VIEW_ENEMY,  0x04 },
    { 2, "BLACK TIGER, 1995", "BLACK TIGER", "1995 PROTOTYPE",   VIEW_PROTO,  0x04 },
    { 2, "YAWN, FIRST",       "YAWN",        "FIRST ENCOUNTER",  VIEW_ENEMY,  0x0D },
    { 2, "YAWN, SECOND",      "YAWN",        "SECOND ENCOUNTER", VIEW_ENEMY,  0x12 },
    { 2, "YAWN, 1995",        "YAWN",        "1995 PROTOTYPE",   VIEW_PROTO,  0x0D },
    { 2, "TYRANT, LAB",       "TYRANT",      "LABORATORY",       VIEW_ENEMY,  0x0C },
    { 2, "TYRANT, HELIPAD",   "TYRANT",      "HELIPAD",          VIEW_ENEMY,  0x10 },
    { 1, "TEST MODEL",        "TEST MODEL",  "FROM THE ADD-ON",  VIEW_CREATURE, 0x00 },
};
#define VIEWER_MODEL_COUNT ((int)(sizeof(s_viewerModels) / sizeof(s_viewerModels[0])))

// The weapons a member can be shown holding, by weapon number (the item id;
// LoadEquippedWeaponAnimation picks each character's own file for it).
struct ViewerWeapon {
    unsigned char id;
    const char* name;
};
static const ViewerWeapon s_viewerWeapons[] = {
    { 0, "NONE" }, { 1, "COMBAT KNIFE" }, { 2, "BERETTA" }, { 3, "SHOTGUN" },
    { 4, "COLT PYTHON" }, { 6, "FLAMETHROWER" }, { 7, "BAZOOKA" }, { 10, "ROCKET LAUNCHER" },
    { 0x6F, "INGRAM" }, { 0x70, "MINIMI" },
};
#define VIEWER_WEAPON_COUNT ((int)(sizeof(s_viewerWeapons) / sizeof(s_viewerWeapons[0])))

// The screen: the list of models down the left, the model on a stage to the
// right of it, its name and details under the stage, and the controls along
// the bottom.
#define VIEW_TOP      50            // the stage the model is fitted into
#define VIEW_BOTTOM   176
#define VIEW_LEFT     124
#define VIEW_RIGHT    318
#define VIEW_ZOOM_MIN 160           // 256 = fitted
#define VIEW_ZOOM_MAX 640
#define VIEW_LIST_X    4            // the list: its frame's left, width, first row, pitch
#define VIEW_LIST_W  118
#define VIEW_LIST_Y   28
#define VIEW_LIST_PITCH 12
#define VIEW_LIST_ROWS 12
#define VIEW_TURN_HELD 32           // facing per update while turned by hand (of 0x1000)
#define VIEW_TURN_IDLE 6            // and when left to turn by itself

static int s_viewerList[VIEWER_MODEL_COUNT];    // the models whose files are on the disc
static int s_viewerRows[VIEWER_MODEL_COUNT + 3];   // the list's rows: >= 0 a model, < 0 a heading (-1 - group)
static int s_viewerRowCount = 0;
static int s_viewerTop = 0;                     // first list row on screen
static int s_viewerCount = 0;
static int s_viewerCursor = 0;
static int s_viewerOutfits[OUTFITS_MAX];
static int s_viewerOutfitCount = 0;
static int s_viewerOutfit = 0;
static int s_viewerWeapon = 0;
static int s_viewerZoom = 256;
static int s_viewerIdle = 0;                    // updates since the pad last turned it
static int s_viewerLoadDelay = 0;
static DWORD s_viewerPadPrev = 0;

static const ViewerModel& viewer_model(void)
{
    return s_viewerModels[s_viewerList[s_viewerCursor]];
}

static bool viewer_model_on_disc(const ViewerModel& model)
{
    char path[64];
    if (model.kind == VIEW_MEMBER) return true;
    if (model.kind == VIEW_ZWESKER) return extras_file_exists(GAME_DATA_ROOT "battle\\em1017.emd");
    if (model.kind == VIEW_CREATURE) return extras_file_exists(GAME_DATA_ROOT RE1DC_CREATURE_FILE);
    if (model.kind == VIEW_FEMALE) return extras_file_exists(GAME_DATA_ROOT RE1DC_FEMALE_ZOMBIE_FILE);
    if (model.kind == VIEW_PURPLE) return extras_file_exists(GAME_DATA_ROOT RE1DC_PURPLE_HUNTER_FILE);
    if (model.kind == VIEW_PROTO) {
        sprintf(path, GAME_DATA_ROOT "enemy\\proto\\em10%02x.emd", model.id);
        return extras_file_exists(path);
    }
    sprintf(path, GAME_DATA_ROOT "enemy\\em10%02x.emd", (model.kind == VIEW_TICK) ? 0x16 : model.id);
    return extras_file_exists(path);
}

// Load the chosen model, showing `move` if it has that many.
static void viewer_load(int move)
{
    const ViewerModel& model = viewer_model();
    if (model.kind == VIEW_MEMBER) {
        model_load(model.id, s_viewerOutfits[s_viewerOutfit], s_viewerWeapons[s_viewerWeapon].id);
    } else {
        // EnemyVariant_Request: 1 the Tick, 2 zombie Wesker, 3 the add-on's test model, 4 the female
        // zombie, 6 a 1995 prototype look, 7 the purple Hunter
        model_load_enemy(model.id, model.kind == VIEW_TICK ? 1 : model.kind == VIEW_ZWESKER ? 2 :
                                   model.kind == VIEW_CREATURE ? 3 : model.kind == VIEW_FEMALE ? 4 :
                                   model.kind == VIEW_PROTO ? 6 : model.kind == VIEW_PURPLE ? 7 : 0);
    }
    model_set_move(move < s_moveCount ? move : 0);
    model_fit(VIEW_TOP, VIEW_BOTTOM, VIEW_RIGHT - VIEW_LEFT);
    s_model->angle = VIEW_FACE_ON;      // each model starts face on (an outfit or weapon change keeps the facing)
}

// A different model: its outfits, the game's own outfit and no weapon.
static void viewer_choose(void)
{
    const ViewerModel& model = viewer_model();
    s_viewerOutfitCount = (model.kind == VIEW_MEMBER) ? outfits_for(model.id, s_viewerOutfits) : 1;
    if (model.kind != VIEW_MEMBER) s_viewerOutfits[0] = 0;
    s_viewerOutfit = 0;
    s_viewerWeapon = 0;
    s_viewerZoom = 256;
    s_viewerLoadDelay = 12;             // load once the cursor has come to rest
}

static void viewer_enter(void)
{
    extras_background(GAME_DATA_ROOT "data\\exviewbg.pix");
    s_viewerCount = 0;
    s_viewerRowCount = 0;
    int group = -1;
    for (int i = 0; i < VIEWER_MODEL_COUNT; i++) {
        if (!viewer_model_on_disc(s_viewerModels[i])) continue;
        if (s_viewerModels[i].group != group) {
            group = s_viewerModels[i].group;
            s_viewerRows[s_viewerRowCount++] = -1 - group;
        }
        s_viewerRows[s_viewerRowCount++] = s_viewerCount;
        s_viewerList[s_viewerCount++] = i;
    }
    if (s_viewerCursor >= s_viewerCount) s_viewerCursor = 0;
    if (g_Re1DcViewerTest == 1) {               // test_viewer.ps1: on the creature made in Blender
        for (int k = 0; k < s_viewerCount; k++) {     // the add-on's test model, else the female zombie
            const unsigned char kind = s_viewerModels[s_viewerList[k]].kind;
            if (kind == VIEW_CREATURE || (kind == VIEW_FEMALE && s_viewerModels[s_viewerList[s_viewerCursor]].kind != VIEW_CREATURE)) {
                s_viewerCursor = k;
            }
        }
        for (int k = 0; k < s_viewerCount; k++) {    // or on the kind the test asks for
            if (g_Re1DcViewerKind != 0 && s_viewerModels[s_viewerList[k]].kind == g_Re1DcViewerKind) s_viewerCursor = k;
        }
        g_Re1DcViewerTest = 2;
    }
    s_viewerTop = 0;
    model_begin();
    s_modelTurn = VIEW_TURN_IDLE;
    s_viewerIdle = 0;
    s_viewerPadPrev = g_pMasterInputState.joysticks[0].currPress;
    viewer_choose();
    s_viewerLoadDelay = 1;
}

static void viewer_leave(void)
{
    model_end();
    s_modelTurn = 10;
}

static int viewer_update(void)
{
    const DWORD pressed = g_PlayerPadPressed;
    const DWORD held = g_RawPadHeld;            // the d-pad or the stick, held
    const DWORD pad = g_pMasterInputState.joysticks[0].currPress;
    const DWORD padPressed = pad & ~s_viewerPadPrev;
    s_viewerPadPrev = pad;
    // Y gives the pad word Start's bit (inventory, 0x0800), so here only B,
    // or Start read from the pad itself, goes back.
    const bool back = (pressed & PADW_CANCEL) != 0 || (padPressed & MARNI_XI_BTN_START) != 0;
    if (s_viewerCount == 0) return !back;

    const int step = extras_list_step();
    if (step != 0 && s_viewerCount > 1) {
        s_viewerCursor = (s_viewerCursor + s_viewerCount + step) % s_viewerCount;
        MenuFeel_Sound(MENU_SOUND_CURSOR);
        viewer_choose();
    }
    if (s_viewerLoadDelay > 0 && --s_viewerLoadDelay == 0) viewer_load(0);

    // Turning: left and right turn it while held (about half a turn a
    // second); left alone for three seconds it turns slowly by itself again.
    if (held & (PADW_LEFT | PADW_RIGHT)) {
        s_modelTurn = (held & PADW_LEFT) ? -VIEW_TURN_HELD : VIEW_TURN_HELD;
        s_viewerIdle = 0;
    } else if (++s_viewerIdle > 180) {
        s_modelTurn = VIEW_TURN_IDLE;
    } else {
        s_modelTurn = 0;
    }
    // Zoom on the triggers: the right brings it closer, as in the item viewer.
    if (pad & PAD_HW_RTRIG) s_viewerZoom += 4;      // about two seconds end to end
    if (pad & PAD_HW_LTRIG) s_viewerZoom -= 4;
    if (s_viewerZoom < VIEW_ZOOM_MIN) s_viewerZoom = VIEW_ZOOM_MIN;
    if (s_viewerZoom > VIEW_ZOOM_MAX) s_viewerZoom = VIEW_ZOOM_MAX;

    if (!s_modelLoaded || s_viewerLoadDelay > 0) return !back;
    if ((pressed & PADW_ACTION) && s_moveCount > 1) {
        model_set_move((s_move + 1) % s_moveCount);
        model_fit(VIEW_TOP, VIEW_BOTTOM, VIEW_RIGHT - VIEW_LEFT);   // each move framed for itself
        MenuFeel_Sound(MENU_SOUND_CURSOR);
    }
    const ViewerModel& model = viewer_model();
    if (model.kind == VIEW_MEMBER) {
        int change = 0;
        if ((padPressed & PAD_HW_RELOAD) && s_viewerOutfitCount > 1) {      // X: outfit
            s_viewerOutfit = (s_viewerOutfit + 1) % s_viewerOutfitCount;
            change = 1;
        }
        if (padPressed & MARNI_XI_BTN_Y) {                                  // Y: weapon
            s_viewerWeapon = (s_viewerWeapon + 1) % VIEWER_WEAPON_COUNT;
            change = 1;
        }
        if (change) {
            // Keep the facing and the move across the change.
            const short angle = s_model->angle;
            const int move = s_move;
            MenuFeel_Sound(MENU_SOUND_CURSOR);
            viewer_load(move);
            s_model->angle = angle;
        }
    }
    return !back;
}

static void viewer_draw(void)
{
    extras_heading("MODEL VIEWER");
    if (s_viewerCount == 0) {
        extras_text_centre("NO MODELS ON THIS DISC", 160, 110, DIM_R, DIM_G, DIM_B);
        extras_help("B BACK");
        return;
    }
    if (s_viewerLoadDelay == 0) {
        model_draw_at(s_fitDepth * 256 / s_viewerZoom, (VIEW_LEFT + VIEW_RIGHT) / 2, (VIEW_TOP + VIEW_BOTTOM) / 2);
    }

    // The list: the group headings, and the models under them. Scrolled to
    // keep the chosen one in view, with its heading when there is room.
    int cursorRow = 0;
    for (int row = 0; row < s_viewerRowCount; row++) {
        if (s_viewerRows[row] == s_viewerCursor) cursorRow = row;
    }
    if (cursorRow - 1 < s_viewerTop) s_viewerTop = cursorRow > 0 ? cursorRow - 1 : 0;
    if (cursorRow >= s_viewerTop + VIEW_LIST_ROWS) s_viewerTop = cursorRow - VIEW_LIST_ROWS + 1;
    for (int line = 0; line < VIEW_LIST_ROWS && s_viewerTop + line < s_viewerRowCount; line++) {
        const int row = s_viewerTop + line;
        const short y = (short)(VIEW_LIST_Y + line * VIEW_LIST_PITCH);
        const int entry = s_viewerRows[row];
        if (entry < 0) {
            extras_text(s_viewerGroups[-1 - entry], VIEW_LIST_X + 2, y, GOLD_R, GOLD_G, GOLD_B);
        } else if (entry == s_viewerCursor) {
            extras_select_frame(VIEW_LIST_X, (short)(y - 1), VIEW_LIST_W, 13);
            extras_select_text(s_viewerModels[s_viewerList[entry]].listName, VIEW_LIST_X + 14, y);
        } else {
            extras_text(s_viewerModels[s_viewerList[entry]].listName, VIEW_LIST_X + 14, y, DIM_R, DIM_G, DIM_B);
        }
    }
    if (s_viewerTop > 0) extras_text("^", VIEW_LIST_X + VIEW_LIST_W - 8, VIEW_LIST_Y - 10, DIM_R, DIM_G, DIM_B);
    if (s_viewerTop + VIEW_LIST_ROWS < s_viewerRowCount) {
        extras_text("V", VIEW_LIST_X + VIEW_LIST_W - 8,
                    VIEW_LIST_Y + VIEW_LIST_ROWS * VIEW_LIST_PITCH, DIM_R, DIM_G, DIM_B);
    }

    // What is shown: its name and group under the stage, the animation, and a
    // member's outfit and weapon over the stage's top right.
    const ViewerModel& model = viewer_model();
    char text[48];
    TitleMenu_Text(model.name, VIEW_LEFT + 4, 180, 128);
    sprintf(text, "%s%s%s", s_viewerGroups[model.group], model.note ? " - " : "", model.note ? model.note : "");
    extras_text(text, VIEW_LEFT + 4, 198, DIM_R, DIM_G, DIM_B);
    if (s_moveCount > 0) {
        sprintf(text, "ANIMATION %d/%d", s_move + 1, s_moveCount);
        extras_text_right(text, VIEW_RIGHT - 2, 183, INK_R, INK_G, INK_B);
    }
    if (model.kind == VIEW_MEMBER) {
        const int outfit = s_viewerOutfits[s_viewerOutfit];
        sprintf(text, "OUTFIT: %s", outfit == 0 ? "GAME DEFAULT" : ExtraCostume_Name(outfit));
        extras_text_right(text, VIEW_RIGHT - 2, 26, INK_R, INK_G, INK_B);
        sprintf(text, "WEAPON: %s", s_viewerWeapons[s_viewerWeapon].name);
        extras_text_right(text, VIEW_RIGHT - 2, 37, INK_R, INK_G, INK_B);
    }

    // The controls, in the pad's own terms.
    extras_text("UP/DOWN MODEL  LEFT/RIGHT TURN  TRIGGERS ZOOM", 12, 212, INK_R, INK_G, INK_B);
    if (model.kind == VIEW_MEMBER) {
        extras_help(s_viewerOutfitCount > 1 ? "A ANIMATION  X OUTFIT  Y WEAPON  B BACK"
                                            : "A ANIMATION  Y WEAPON  B BACK");
    } else {
        extras_help("A ANIMATION  B BACK");
    }
}

// ---------------------------------------------------------------------------
// Art Gallery
// ---------------------------------------------------------------------------
// The owner's pictures (make_extras_assets.py --gallery): each one whole,
// fitted to the screen on black (EXARTn.PIX), and as an 80x60 thumbnail,
// twelve to an 8-bit sheet (EXARTSn.TIM: three across, four down), with their
// titles in EXART.TXT. The grid shows one sheet's twelve at a time.
#define ART_MAX 120
#define ART_PER_PAGE 12
#define ART_SHEET_SLOT 30           // the Movie Theater's slots; the two are never up together
#define ART_COLUMNS 4
static char s_artTitles[ART_MAX][32];
static int s_artCount = 0;
static int s_artLoaded = 0;
static int s_artCursor = 0;
static int s_artSheet = -1;         // the page whose thumbnails are in the slot
static int s_artFull = 0;           // showing one picture whole
static int s_artHelp = 0;           // updates the help stays up over a whole picture

static void art_load_list(void)
{
    static char text[ART_MAX * 34];
    s_artLoaded = 1;
    s_artCount = 0;
    if (!extras_read_text(GAME_DATA_ROOT "data\\exart.txt", text, sizeof(text))) return;
    int at = 0;
    char* line;
    while ((line = extras_next_line(text, &at)) != NULL && s_artCount < ART_MAX) {
        if (line[0] == '#') continue;
        strncpy(s_artTitles[s_artCount], line, sizeof(s_artTitles[0]) - 1);
        s_artTitles[s_artCount][sizeof(s_artTitles[0]) - 1] = 0;
        s_artCount++;
    }
}

static void art_show_sheet(int page)
{
    if (page == s_artSheet) return;
    if (s_artSheet >= 0) cleanup_texture_slot(ART_SHEET_SLOT);
    s_artSheet = -1;
    char path[64];
    sprintf(path, GAME_DATA_ROOT "data\\exarts%d.tim", page);
    if (!extras_file_exists(path)) return;
    const unsigned char bank = g_TextureBankID;
    const unsigned char texPage = g_TextureCurrentPage;
    LoadFile(path, g_TimImageBuffer__bitmap, 0x20);
    LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, ART_SHEET_SLOT, 4, 0, 0, 0);
    g_TextureBankID = bank;
    g_TextureCurrentPage = texPage;
    s_artSheet = page;
}

static void art_show_picture(void)
{
    char path[64];
    sprintf(path, GAME_DATA_ROOT "data\\exart%d.pix", s_artCursor);
    if (extras_file_exists(path)) extras_background(path);
    s_artHelp = 150;
}

static void art_enter(void)
{
    if (!s_artLoaded) art_load_list();
    if (s_artCursor >= s_artCount) s_artCursor = 0;
    s_artFull = 0;
    s_artSheet = -1;
    if (s_artCount > 0) art_show_sheet(s_artCursor / ART_PER_PAGE);
}

static void art_leave(void)
{
    if (s_artSheet >= 0) cleanup_texture_slot(ART_SHEET_SLOT);
    s_artSheet = -1;
    s_artFull = 0;
}

static int art_update(void)
{
    const DWORD pressed = g_PlayerPadPressed;
    if (s_artCount == 0) return (pressed & PADW_BACK) == 0;
    if (s_artFull) {
        // One picture whole: left and right to the others, B back to the grid.
        if (s_artHelp > 0) s_artHelp--;
        int step = 0;
        if (pressed & PADW_LEFT)  step = -1;
        if (pressed & PADW_RIGHT) step = 1;
        if (step != 0 && s_artCount > 1) {
            s_artCursor = (s_artCursor + s_artCount + step) % s_artCount;
            MenuFeel_Sound(MENU_SOUND_CURSOR);
            art_show_picture();
        } else if (pressed & (PADW_UP | PADW_DOWN | PADW_ACTION)) {
            s_artHelp = 150;
        }
        if (pressed & PADW_BACK) {
            MenuFeel_Sound(MENU_SOUND_CANCEL);
            s_artFull = 0;
            extras_background(GAME_DATA_ROOT "data\\extrasbg.pix");
            art_show_sheet(s_artCursor / ART_PER_PAGE);     // it may have moved to another page
        }
        return 1;
    }
    const int cursor = s_artCursor;
    if (pressed & PADW_LEFT)  s_artCursor = (s_artCursor + s_artCount - 1) % s_artCount;
    if (pressed & PADW_RIGHT) s_artCursor = (s_artCursor + 1) % s_artCount;
    if (pressed & PADW_UP)    s_artCursor = (s_artCursor >= ART_COLUMNS) ? s_artCursor - ART_COLUMNS : s_artCursor;
    if (pressed & PADW_DOWN)  s_artCursor = (s_artCursor + ART_COLUMNS < s_artCount) ? s_artCursor + ART_COLUMNS : s_artCursor;
    if (s_artCursor != cursor) {
        MenuFeel_Sound(MENU_SOUND_CURSOR);
        art_show_sheet(s_artCursor / ART_PER_PAGE);
    }
    if (pressed & PADW_ACTION) {
        MenuFeel_Sound(MENU_SOUND_DECIDE);
        s_artFull = 1;
        art_show_picture();
    }
    return (pressed & PADW_BACK) == 0;
}

static void art_draw(void)
{
    if (s_artFull) {
        if (s_artHelp > 0) {
            ConfigFont_Rect(0, 219, 320, 21, 0, 0, 0);
            extras_text(s_artTitles[s_artCursor], 12, 225, INK_R, INK_G, INK_B);
            extras_help("< > PICTURE  B BACK");
        }
        return;
    }
    extras_heading("ART GALLERY");
    if (s_artCount == 0) {
        extras_text_centre("NO PICTURES ON THIS DISC", 160, 110, DIM_R, DIM_G, DIM_B);
        extras_help("B BACK");
        return;
    }
    const int page = s_artCursor / ART_PER_PAGE;
    const int pages = (s_artCount + ART_PER_PAGE - 1) / ART_PER_PAGE;
    for (int cell = 0; cell < ART_PER_PAGE; cell++) {
        const int i = page * ART_PER_PAGE + cell;
        if (i >= s_artCount) break;
        const short x = (short)(22 + (cell % ART_COLUMNS) * 72);
        const short y = (short)(32 + (cell / ART_COLUMNS) * 58);
        if (i == s_artCursor) {
            const int r = MenuFeel_Pulse(GOLD_R), g = MenuFeel_Pulse(GOLD_G), b = MenuFeel_Pulse(GOLD_B);
            ConfigFont_Rect((short)(x - 2), (short)(y - 2), 68, 2, (unsigned char)r, (unsigned char)g, (unsigned char)b);
            ConfigFont_Rect((short)(x - 2), (short)(y + 48), 68, 2, (unsigned char)r, (unsigned char)g, (unsigned char)b);
            ConfigFont_Rect((short)(x - 2), y, 2, 48, (unsigned char)r, (unsigned char)g, (unsigned char)b);
            ConfigFont_Rect((short)(x + 64), y, 2, 48, (unsigned char)r, (unsigned char)g, (unsigned char)b);
        } else {
            ConfigFont_Rect((short)(x - 1), (short)(y - 1), 66, 1, 110, 84, 56);
            ConfigFont_Rect((short)(x - 1), (short)(y + 48), 66, 1, 110, 84, 56);
            ConfigFont_Rect((short)(x - 1), y, 1, 48, 110, 84, 56);
            ConfigFont_Rect((short)(x + 64), y, 1, 48, 110, 84, 56);
        }
        if (s_artSheet == page) {
            display_texture_rect(ART_SHEET_SLOT, x, y, 64, 48,
                                 (short)((cell % 3) * 80), (short)((cell / 3) * 60), 80, 60, 128, 2);
        }
    }
    extras_text(s_artTitles[s_artCursor], 22, 206, INK_R, INK_G, INK_B);
    if (pages > 1) {
        char text[24];
        sprintf(text, "PAGE %d OF %d", page + 1, pages);
        extras_text(text, 12, 225, DIM_R, DIM_G, DIM_B);
    }
    extras_help("A VIEW  B BACK");
}

// ---------------------------------------------------------------------------
// Moving between the screens
// ---------------------------------------------------------------------------
static void screen_enter(ExtrasScreen screen)
{
    s_screen = screen;
    switch (screen) {
    case EXTRAS_CREDITS:
        credits_enter();
        break;
    case EXTRAS_MOVIES:
        extras_page_background(GAME_DATA_ROOT "data\\exfilmbg.pix");
        films_enter();
        break;
    case EXTRAS_COSTUMES:
        costumes_enter();
        break;
    case EXTRAS_VIEWER:
        viewer_enter();
        break;
    case EXTRAS_GALLERY:
        extras_background(GAME_DATA_ROOT "data\\extrasbg.pix");
        art_enter();
        break;
    case EXTRAS_SOUND:
        extras_page_background(GAME_DATA_ROOT "data\\exsoundbg.pix");
        sounds_enter();
        break;
    case EXTRAS_MENU:
        extras_page_background(GAME_DATA_ROOT "data\\exmenubg.pix");
        break;
    }
}

static void screen_leave(ExtrasScreen screen)
{
    switch (screen) {
    case EXTRAS_MOVIES: films_leave(); break;
    case EXTRAS_COSTUMES: costumes_leave(); break;
    case EXTRAS_VIEWER: viewer_leave(); break;
    case EXTRAS_GALLERY: art_leave(); break;
    case EXTRAS_SOUND:  sounds_leave(); break;
    default: break;
    }
}

static void screen_draw(void)
{
    switch (s_screen) {
    case EXTRAS_MENU:    extras_menu_draw(); break;
    case EXTRAS_CREDITS: credits_draw(); break;
    case EXTRAS_MOVIES:  films_draw(); break;
    case EXTRAS_COSTUMES: costumes_draw(); break;
    case EXTRAS_VIEWER:  viewer_draw(); break;
    case EXTRAS_GALLERY: art_draw(); break;
    case EXTRAS_SOUND:   sounds_draw(); break;
    }
}

// The screen can be offered: its files are on the disc.
int Extras_Available(void)
{
    return extras_file_exists(GAME_DATA_ROOT "data\\extrasbg.pix") &&
           extras_file_exists(GAME_DATA_ROOT "data\\conffont.tim");
}

volatile int g_Re1DcViewerTest = 0;
// An emulator check's model for the viewer test (a ViewerKind; 0 the creature).
volatile int g_Re1DcViewerKind = 0;

void Extras_Open(void)
{
    ConfigFont_Load();
    s_menuCursor = 0;
    s_switching = 0;
    if (g_Re1DcViewerTest == 1) {               // test_viewer.ps1: straight to the viewer
        s_menuCursor = 1;
        screen_enter(EXTRAS_VIEWER);
        return;
    }
    if (g_Re1DcViewerTest == 3) {               // emulator checks: Costumes, on Jill's worn outfit
        g_Re1DcViewerTest = 4;
        s_costumeTab = 1;
        screen_enter(EXTRAS_COSTUMES);
        return;
    }
    screen_enter(EXTRAS_MENU);
}

void Extras_Close(void)
{
    screen_leave(s_screen);
    s_screen = EXTRAS_MENU;
    ConfigFont_Free();
}

// One update: input, then drawing. Returns 0 once the Extras are left (the
// caller keeps calling Extras_Draw while it fades out).
int Extras_Update(void)
{
    if (s_switching) {
        // Fading out of one screen: switch at black, then fade the next in.
        if (MenuFeel_IsBlack()) {
            screen_leave(s_screen);
            screen_enter(s_nextScreen);
            s_switching = 0;
            MenuFeel_FadeIn();
        }
        screen_draw();
        return 1;
    }
    int stay = 1;
    switch (s_screen) {
    case EXTRAS_MENU:
        if (extras_menu_update() == 0) return 0;
        break;
    case EXTRAS_CREDITS:
        stay = credits_update();
        break;
    case EXTRAS_MOVIES:
        stay = films_update();
        break;
    case EXTRAS_COSTUMES:
        stay = costumes_update();
        break;
    case EXTRAS_SOUND:
        stay = sounds_update();
        break;
    case EXTRAS_VIEWER:
        stay = viewer_update();
        break;
    case EXTRAS_GALLERY:
        stay = art_update();
        break;
    }
    if (!stay) {                                // B on a screen: back to the menu
        MenuFeel_Sound(MENU_SOUND_CANCEL);
        s_nextScreen = EXTRAS_MENU;
        s_switching = 1;
        MenuFeel_FadeOut();
    }
    screen_draw();
    return 1;
}

void Extras_Draw(void)
{
    screen_draw();
}

// ---------------------------------------------------------------------------
// Extreme Battle's PLAYER SELECT (a title sub-screen after its menu's GAME
// START; TitleScreen.cpp, ExtremeMenu.cpp), made as Resident Evil 2's
// (BIO2DC.EXE 0xF86B4): every character stands on a wheel in the lab, the
// chosen one close in front, the next to the right further back, the rest
// behind; left and right turn the wheel. RE2's layout, RE1's art (the user's
// design): its pictures come from make_extreme_assets.py (data/exselbg.pix:
// the lab, the status screen's bars and the PLAYER SELECT plate along the
// top, and along the bottom one panel in the inventory's style - its bezel,
// its blue, a divider; data/exselpn.tim: the panel again, drawn over the
// models as RE2's boxes cover the characters' lower half; data/exseltx.tim:
// RE1's game text, the kits' pictures, the status screen's green digits and
// red arrows).
//
// RE2's wheel (its 0xF9E1C, 0xF9EE0): a character's place is an angle on a
// circle of radius 2250 about the scene's middle, x = sin * r, z = cos * r;
// the front place is 1024, nearest the camera, which stands at (5190, -2400,
// 780) looking at (0, -2000, 130), projection 300. A turn moves every angle
// 64 a frame (at 30 a second) towards its new place and eases each facing
// a sixteenth of the way there a frame, to the place's facing in RE2's table
// (1024: 0xE00, 0: 0xF40, 3072: 0x800, 2048: 0). RE1's people are RE2's
// size (hips 1807 up), so its numbers serve as they are. Five characters:
// places 819 apart.
// ---------------------------------------------------------------------------
#define XSEL_SLOT       31          // the text page (EXTRAS slots; never up together)
#define XSEL_PANEL_SLOT 30          // the boxes, drawn over the models
#define XSEL_COUNT      5
#define XSEL_STEP       819         // 4096 / 5
#define XSEL_FRONT      1024        // RE2's front place
#define XSEL_TURN       64          // RE2's, a frame (the select runs at the game's 30 updates a second)
#define XSEL_RADIUS     2250        // RE2's
#define XSEL_PROJECT    300         // RE2's projection
#define XSEL_FRONT_DEPTH 3042       // the front place's distance from the camera: full light
// The bottom panel and the text page are make_extreme_assets.py's (SEL_*):
// change both together.
#define XSEL_NAME_X     14          // the name, on the panel's left
#define XSEL_NAME_Y     157
#define XSEL_KIT_Y      175         // the kit's lines, under the panel's rule
#define XSEL_LINE       11
#define XSEL_LINES      5           // kit lines under the name
#define XSEL_GLYPH_H    14          // RE1's game text, 8x14 (fontus.tim)
#define XSEL_ICONS_X    183         // the kit's pictures, three by two, on the panel's right
#define XSEL_ICONS_Y    158
#define XSEL_ICON_DX    44
#define XSEL_ICON_DY    38
#define XSEL_ICONS_V    44          // on the text page: the pictures, a kit to a row
#define XSEL_DIGITS_V   196         // the green digits 0..9, 8x8
#define XSEL_ARROW_U    96          // the red arrows, 16x20, left then right
#define XSEL_ARROW_V    196
#define XSEL_ARROW_Y    108         // on the screen, at its edges
#define XSEL_TYPE_EVERY 1           // updates a letter: RE2 types about 30 a second
#define XSEL_CURSOR     127         // the block cursor's cell on the text page
#define XSEL_PANEL_X    0           // the panel, edge to edge (SEL_PANEL_Y, SEL_PANEL_H)
#define XSEL_PANEL_Y    148
#define XSEL_PANEL_W    320
#define XSEL_PANEL_H    92
#define XSEL_FLASH      24          // updates the white flash on a choice takes to fade (RE2: about 0.8 s)
#define XSEL_CHOSEN     28          // updates from a choice to the fade out (the raise and a short hold)

// The camera: RE2's (from, to, roll).
static const int s_xselCamera[8] = { 5190, -2400, 780, 0, -2000, 130, 0, 0 };

// Each stands holding their own weapon - a playable character's weapon file
// on the partner model (Re1DcPartnerHoldWeaponFile, CharacterNpc.cpp) - and
// idles as the player does standing still (player_behavior_00_idle): the
// model's own standing move 0 for 100 frames, then the weapon file's move 0
// once into its move 1, the looping idle. A choice plays the weapon file's
// move 5, the raise to aim, and holds it. Wesker has no weapon files:
// Chris's knife, from Chris's sheet. Barry's is the Colt Python of his
// weapon list (g_weaponPathTable block 2: Chris's files, W04), which his
// weapon sheet is made for - not his own W24.
#define XSEL_STILL_STEPS 100
#define XSEL_AIM_MOVE   5
#define XSEL_AIM_UP_MOVE 8          // Jill's bazooka: at the hip it would be behind the boxes
struct ExtremePick {
    const char* name;
    const char* kit[XSEL_LINES];
    unsigned char model;            // the partner model (enemy id): em10<id>.emd
    const char* weapon;             // the weapon file held
    unsigned char block;            // whose sheet the file is painted for
    unsigned char ready;            // playable in a run yet
    unsigned char aim;              // the weapon file's move on being chosen
    short count[6];                 // each picture's count, -1 none (the kit's, as the inventory shows it)
};
static const ExtremePick s_picks[XSEL_COUNT] = {
    { "Chris Redfield",
      { "Beretta M92F", "Remington M870", "Flamethrower", "Clips", "Shells" },
      0x20, "players/w03.emw", 0, 1, XSEL_AIM_MOVE, { 15, 7, 100, 30, 14, -1 } },                          // the shotgun
    { "Jill Valentine",
      { "Beretta M92F", "Grenade Launcher", "Explosive Rounds", "Acid Rounds", "Flame Rounds" },
      0x21, "players/w16.emw", 1, 1, XSEL_AIM_UP_MOVE, { 15, 6, 6, 6, 6, -1 } },                          // the bazooka (grenade launcher)
    { "Barry Burton",
      { "Colt Python .357", "Beretta M92F", "Magnum Rounds", "Clips", "F.Aid Spray" },
      0x22, "players/w04.emw", 2, 1, XSEL_AIM_MOVE, { 6, 15, 12, 30, -1, 5 } },                          // the Colt Python
    { "Rebecca Chambers",
      { "Beretta", "Remington M870", "Clips", "Shells", "F.Aid Spray x2" },
      0x23, "players/w3f.emw", 3, 1, XSEL_AIM_MOVE, { 15, 7, 30, 14, -1, -1 } },                          // Arrange's Beretta
    { "Albert Wesker",
      { "Combat Knife", "Beretta M92F", "Clips", "F.Aid Spray x3", "Ink Ribbon" },
      0x24, "players/w01.emw", 0, 1, XSEL_AIM_MOVE, { -1, 15, 30, -1, -1, -1 } },                          // Chris's knife
};

int  g_extremePick = -1;            // the character chosen: its select index, -1 none
static int s_xselCursor = 0;
static int s_xselPlace[XSEL_COUNT];     // each one's angle on the wheel now
static int s_xselPlaceTo[XSEL_COUNT];   // and where it is turning to
static int s_xselFacing[XSEL_COUNT];    // its facing now, x 16
static int s_xselFacingTo[XSEL_COUNT];
static int s_xselTyped = 0;         // updates since the text began
static int s_xselNotReady = 0;      // updates "not ready" stays up
static int s_xselChosen = 0;        // updates since a choice, 0 none
static int s_xselTick = 0;
static int s_xselLoaded = 0;
static unsigned char s_xselSaved[XSEL_COUNT][sizeof(Entity)];   // the enemy slots as they were
static void* s_xselDataEnd = NULL;  // the data buffer past the five models
// The texture banks' tables as the select found them: loading a model marks
// its banks (a redirect to its first bank, an allocated flag), and nothing
// clears the marks - left behind, the room after the select drew its masks
// (bank 0x10) from a character's texture.
static DWORD s_xselRedirect[32];
static DWORD s_xselAllocated[48];
static unsigned int s_xselMoveHeader[XSEL_COUNT];   // the moves each plays: its weapon file's
static unsigned int s_xselMoveBase[XSEL_COUNT];
static bool s_xselHeld = false;     // the chosen one's raise is done: held
static unsigned char s_xselPhase[XSEL_COUNT];   // 0 still, 1 into the idle, 2 the idle, 3 the aim
static int s_xselStill[XSEL_COUNT];             // frames of stillness left
extern bool Re1DcPartnerHoldWeaponFile(Entity* e, int block, const char* tablePath, unsigned int* emr,
                                       unsigned int* edd);
extern int g_Re1DcWeskerChrisSheet;

// The facing at a place: RE2's table, a turn round the wheel's full circle
// carrying the facing once round as well (so in between it eases the short way).
static int xsel_facing_at(int place)
{
    static const int at[5] = { 3904, 3584, 4096, 6144, 3904 + 4096 };    // places 0, 1024 .. 4096
    place &= 0xFFF;
    const int i = place / 1024;
    return (at[i] + (at[i + 1] - at[i]) * (place - i * 1024) / 1024) & 0xFFF;
}

static int xsel_wrap(int d)
{
    d &= 0xFFF;
    return d >= 0x800 ? d - 0x1000 : d;
}

// Each character's place for the cursor: the chosen one in front, the next
// to its right.
static void xsel_aim_wheel(void)
{
    for (int i = 0; i < XSEL_COUNT; i++) {
        s_xselPlaceTo[i] = (XSEL_FRONT + (s_xselCursor - i) * XSEL_STEP) & 0xFFF;
        s_xselFacingTo[i] = xsel_facing_at(s_xselPlaceTo[i]);
    }
}

static void xsel_text(const char* text, int count, short x, short y, unsigned char shade)
{
    for (; *text != 0 && count > 0; text++, count--, x += 8) {
        const int c = (unsigned char)*text;
        if (c <= 32 || c >= 128) continue;
        display_texture_rect(XSEL_SLOT, x, y, 8, XSEL_GLYPH_H, (short)(((c - 32) % 32) * 8),
                             (short)(((c - 32) / 32) * XSEL_GLYPH_H), 8, XSEL_GLYPH_H, shade, 1);
    }
}

// The five partner models, into the first five enemy slots and the game's
// data buffer, as room_set loads a room's enemies (each one's texture into
// the next free banks from 6). Only a model's mesh, moves and joints stay
// in the buffer - the next model is read over its texture.
// In ten steps (xsel_load_step: the five models, then their five weapon
// files), all run in the select's first update, behind black. The loader's running
// state (where the data buffer and the texture banks have got to) is kept
// between steps.
#define XSEL_LOAD_STEPS (2 * XSEL_COUNT)
static int s_xselLoadStep = 0;
static int s_xselLoadPending = 0;   // Open has run, the files are not read yet (2: a black frame first)
static void* s_xselLoadDest = NULL;
static unsigned char s_xselLoadBank = 0, s_xselLoadPage = 0;

static void xsel_load_begin(void)
{
    g_TextureBankID = 0x06;
    g_TextureCurrentPage = 0x0a;
    Object_DeleteAll(0);
    s_xselLoadDest = g_DataBuffer;
    s_xselLoadBank = 0x06;
    s_xselLoadPage = 0x0a;
    s_xselLoadStep = 0;
    for (int i = 0; i < XSEL_COUNT; i++) {
        memset(&g_EnemiesList[i], 0, sizeof(Entity));
        s_xselPhase[i] = 0;
        s_xselStill[i] = XSEL_STILL_STEPS;
    }
    g_TextureBankID = (unsigned char)s_modelSavedBank;
    g_TextureCurrentPage = (unsigned char)s_modelSavedPage;
    s_xselLoaded = 1;
}

// Is character `i` loaded far enough to be drawn?
static bool xsel_ready(int i)
{
    return s_xselLoadStep > i;
}

static void xsel_load_step(void)
{
    if (s_xselLoadStep >= XSEL_LOAD_STEPS) return;
    void* const keptDest = g_loadDataDestPointer;
    const unsigned char keptPlayerId = g_playerEntity.id;
    Entity* const keptEntity = ENTITY;
    g_playerEntity.id = 0;                  // the Chris-scenario copies of the files
    g_loadDataDestPointer = s_xselLoadDest;
    g_TextureBankID = s_xselLoadBank;
    g_TextureCurrentPage = s_xselLoadPage;
    const int step = s_xselLoadStep;
    if (step < XSEL_COUNT) {
        Entity* e = &g_EnemiesList[step];
        ENTITY = e;
        e->status_flags = 1;
        e->id = s_picks[step].model;
        g_Re1DcWeskerChrisSheet = 1;
        LoadEntityEMD(e, (unsigned char)(e->id + 4));
        g_Re1DcWeskerChrisSheet = 0;
        Entity_SetJoints(e, 0x7c);
        InitAnimStructure((void*)e->modelLoadBuffer);
        g_loadDataDestPointer = (void*)SetupJointStructures((unsigned int)g_loadDataDestPointer);
        ResetJointTransforms();
        InitScaMatrix(0, &e->scaMatrixData);
        e->animationId = 0;                 // the partners' standing move
        s_xselMoveHeader[step] = e->animHeader;
        s_xselMoveBase[step] = e->animBase;
    } else {
        // Its weapon, after all five models: read over the last model's
        // texture, which is already in video memory.
        const int i = step - XSEL_COUNT;
        Entity* e = &g_EnemiesList[i];
        ENTITY = e;
        unsigned int emr, edd;
        if (Re1DcPartnerHoldWeaponFile(e, s_picks[i].block, s_picks[i].weapon, &emr, &edd)) {
            s_xselMoveHeader[i] = emr;
            s_xselMoveBase[i] = edd;
            s_xselPhase[i] = 0;
            s_xselStill[i] = XSEL_STILL_STEPS;
            e->animationId = 0;
            e->animation_frame_id = 0;
        }
    }
    s_xselLoadStep++;
    s_xselLoadDest = g_loadDataDestPointer;
    s_xselLoadBank = g_TextureBankID;
    s_xselLoadPage = g_TextureCurrentPage;
    s_xselDataEnd = g_loadDataDestPointer;
    g_loadDataDestPointer = keptDest;
    g_playerEntity.id = keptPlayerId;
    g_TextureBankID = (unsigned char)s_modelSavedBank;
    g_TextureCurrentPage = (unsigned char)s_modelSavedPage;
    ENTITY = keptEntity;
}

int ExtremeSelect_Available(void)
{
    return extras_file_exists(GAME_DATA_ROOT "data\\exselbg.pix") &&
           extras_file_exists(GAME_DATA_ROOT "data\\exseltx.tim") &&
           extras_file_exists(GAME_DATA_ROOT "data\\exselpn.tim");
}

void ExtremeSelect_Open(void)
{
    // At the game's 30 updates a second, as RE2's select (its timings are its
    // frames'): five models every 60th of a second was more than a console's
    // model pass keeps up with, and the wheel crawled.
    extern volatile int g_Re1DcHalfRate;
    g_Re1DcHalfRate = 1;
    // Plain black behind the load (ExtremeSelect_Update): the background is
    // put up with the rest, once all is read.
    memset(g_TimImageBuffer__bitmap, 0, 320 * 240 * 2);
    display_image(0, g_TimImageBuffer__bitmap, 320, 240);
    const unsigned char bank = g_TextureBankID;
    const unsigned char page = g_TextureCurrentPage;
    LoadFile(GAME_DATA_ROOT "data\\exseltx.tim", g_TimImageBuffer__bitmap, 0x20);
    LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, XSEL_SLOT, 4, 0, 0, 0);
    LoadFile(GAME_DATA_ROOT "data\\exselpn.tim", g_TimImageBuffer__bitmap, 0x20);
    LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, XSEL_PANEL_SLOT, 4, 0, 0, 0);
    g_TextureBankID = bank;
    g_TextureCurrentPage = page;
    for (int i = 0; i < XSEL_COUNT; i++) memcpy(s_xselSaved[i], &g_EnemiesList[i], sizeof(Entity));
    memcpy(s_xselRedirect, g_textureBankRedirect, sizeof(s_xselRedirect));
    memcpy(s_xselAllocated, g_tmdTextureAllocated, sizeof(s_xselAllocated));
    model_begin();
    xsel_load_begin();
    s_xselLoadPending = 2;              // read in the second update (ExtremeSelect_Update)
    g_extremePick = -1;
    s_xselNotReady = 0;
    s_xselChosen = 0;
    s_xselTyped = 0;
    xsel_aim_wheel();
    for (int i = 0; i < XSEL_COUNT; i++) {
        s_xselPlace[i] = s_xselPlaceTo[i];
        s_xselFacing[i] = s_xselFacingTo[i] << 4;
    }
}

void ExtremeSelect_Close(void)
{
    extern volatile int g_Re1DcHalfRate;
    g_Re1DcHalfRate = 0;
    model_end();
    if (s_xselLoaded) {
        Object_DeleteAll(0);                // the five models' meshes and pages
        for (int i = 0; i < XSEL_COUNT; i++) memcpy(&g_EnemiesList[i], s_xselSaved[i], sizeof(Entity));
        memcpy(g_textureBankRedirect, s_xselRedirect, sizeof(s_xselRedirect));
        memcpy(g_tmdTextureAllocated, s_xselAllocated, sizeof(s_xselAllocated));
    }
    s_xselLoaded = 0;
    cleanup_texture_slot(XSEL_SLOT);
    cleanup_texture_slot(XSEL_PANEL_SLOT);
}

// Has every character reached its place?
static bool xsel_settled(void)
{
    for (int i = 0; i < XSEL_COUNT; i++) {
        if (s_xselPlace[i] != s_xselPlaceTo[i]) return false;
    }
    return true;
}

// 1 while it stays up; 0 to leave (a character chosen: g_extremePick, or B).
int ExtremeSelect_Update(void)
{
    if (s_xselLoadPending == 2) {
        // One whole black frame first (the fade, fully black, over nothing):
        // the frame that reached black was drawn a step short of it, and
        // left up for the reading it showed the menu faintly.
        s_xselLoadPending = 1;
        return 1;
    }
    if (s_xselLoadPending) {
        // Everything is read now, behind black, as RE2 does: the screen then
        // comes up whole and answers from its first frame. Read a file an
        // update while it showed, each read held the game for a fifth to
        // half a second - the wheel crept, a held direction repeated and A
        // went unheard for the first seconds. Not in ExtremeSelect_Open: it
        // runs in the update the menu's fade reaches black, before that
        // black frame is shown, so the half-faded menu stayed up instead.
        while (s_xselLoadStep < XSEL_LOAD_STEPS) xsel_load_step();
        extras_background(GAME_DATA_ROOT "data\\exselbg.pix");
        s_xselLoadPending = 0;
        // Its music, looping, as it fades in: "Barry's Conversation", the
        // game's own Sound/bgm_49.wav.
        Battle_PlayTrack("bgm_49", true);
    }
    const DWORD pressed = g_PlayerPadPressed;
    if (s_xselNotReady > 0) s_xselNotReady--;
    s_xselTyped++;
    if (s_xselChosen > 0) {
        // chosen: the flash, the character's draw, then the title fades out
        if (++s_xselChosen >= XSEL_CHOSEN) return 0;
    } else if (!xsel_settled()) {
    } else if (pressed & 0xA000) {                  // left / right: turn the wheel
        const int dir = (pressed & 0x2000) ? 1 : -1;
        s_xselCursor = (s_xselCursor + XSEL_COUNT + dir) % XSEL_COUNT;
        xsel_aim_wheel();
        s_xselTyped = 0;
        s_xselNotReady = 0;
        MenuFeel_Sound(MENU_SOUND_CURSOR);
    } else if (pressed & 0x0040) {                  // B: back
        MenuFeel_Sound(MENU_SOUND_CANCEL);
        return 0;
    } else if ((pressed & 0x0080) && s_xselLoadStep >= XSEL_LOAD_STEPS) {    // A: this one
        if (s_picks[s_xselCursor].ready) {
            // The choice lands at once: the music stops on the decide sound,
            // the white flash, and the chosen one raises their weapon.
            Battle_PlayTrack(NULL, false);
            MenuFeel_Sound(MENU_SOUND_EX_PICK);
            g_extremePick = s_xselCursor;
            s_xselChosen = 1;
            s_xselHeld = false;
            Entity* e = &g_EnemiesList[s_xselCursor];
            if (s_xselMoveHeader[s_xselCursor] != e->animHeader) {
                e->animationId = s_picks[s_xselCursor].aim;
                s_xselPhase[s_xselCursor] = 3;
            }
            e->animation_frame_id = 0;
            e->timing_control = 0;
            e->blend_counter = 0;
        } else {
            MenuFeel_Sound(MENU_SOUND_CANCEL);
            s_xselNotReady = 90;
        }
    }
    // The wheel turns: each place 64 an update the short way round to its
    // new one, each facing a 16th of the way (RE2's 0xF9EE0).
    for (int i = 0; i < XSEL_COUNT; i++) {
        const int d = xsel_wrap(s_xselPlaceTo[i] - s_xselPlace[i]);
        if (d > XSEL_TURN) s_xselPlace[i] = (s_xselPlace[i] + XSEL_TURN) & 0xFFF;
        else if (d < -XSEL_TURN) s_xselPlace[i] = (s_xselPlace[i] - XSEL_TURN) & 0xFFF;
        else s_xselPlace[i] = s_xselPlaceTo[i];
        const int f = xsel_wrap(s_xselFacingTo[i] - (s_xselFacing[i] >> 4)) << 4;
        s_xselFacing[i] = (s_xselFacing[i] + f / 16) & 0xFFFF;
    }
    ExtremeSelect_Draw();
    return 1;
}

// A frame of a character's moves: standing still, into the idle, the idle,
// or (chosen) the raise to aim, held once done.
static void xsel_step(int i, Entity* e)
{
    const bool weapon = s_xselMoveHeader[i] != e->animHeader;
    switch (s_xselPhase[i]) {
    case 0:
        Joint_move(0, e->animHeader, e->animBase, 0x400);
        if (weapon && --s_xselStill[i] <= 0) {
            s_xselPhase[i] = 1;
            e->animationId = 0;
            e->animation_frame_id = 0;
            e->timing_control = 0;
        }
        break;
    case 1:
        if (Joint_move(0, s_xselMoveHeader[i], s_xselMoveBase[i], 0x400) != 0) {
            s_xselPhase[i] = 2;
            e->animationId = 1;
            e->animation_frame_id = 0;
            e->timing_control = 0;
        }
        break;
    case 2:
        Joint_move(0, s_xselMoveHeader[i], s_xselMoveBase[i], 0x400);
        break;
    default:
        if (!s_xselHeld && Joint_move(0, s_xselMoveHeader[i], s_xselMoveBase[i], 0x400) != 0) s_xselHeld = true;
        break;
    }
}

// One character on the wheel: placed, stepped (every other update: the
// moves are made for 30 a second) and drawn, lit the less the further back.
static void xsel_draw_one(int i, bool step)
{
    Entity* e = &g_EnemiesList[i];
    ENTITY = e;
    const float a = (float)s_xselPlace[i] * (6.2831853f / 4096.0f);
    const int x = (int)(sinf(a) * XSEL_RADIUS);
    const int z = (int)(cosf(a) * XSEL_RADIUS);
    e->scaMatrixData.localMatrix.t[0] = x;
    e->scaMatrixData.localMatrix.t[1] = 0;
    e->scaMatrixData.localMatrix.t[2] = z;
    e->angle = (short)((s_xselFacing[i] >> 4) & 0xFFF);
    e->angle_z = 0;
    e->has_enter_switch_zone = 1;
    if (step) xsel_step(i, e);
    // The light: full at the front place, falling off as depth^1.5 behind it.
    const float dx = (float)(x - s_xselCamera[0]);
    const float dz = (float)(z - s_xselCamera[2]);
    const float depth = sqrtf(dx * dx + dz * dz);
    float level = (float)XSEL_FRONT_DEPTH / depth;
    level = level * sqrtf(level);
    if (level > 1.0f) level = 1.0f;
    const unsigned char shade = (unsigned char)(128.0f * level);
    unsigned char* colour[3] = { (unsigned char*)&s_modelLight0[3], (unsigned char*)&s_modelLight1[3],
                                 (unsigned char*)&s_modelLight2[3] };
    for (int k = 0; k < 3; k++) colour[k][0] = colour[k][1] = colour[k][2] = shade;
    FUN_0040ac80(0, s_modelLight0);
    FUN_0040ac80(1, s_modelLight1);
    FUN_0040ac80(2, s_modelLight2);
    const int ambient = (int)(409.0f * level);
    setBackColor(ambient, ambient, ambient);
    EntityComputeJointWorldMatrices(0);
    EntityApplyLookAtRotation();
    options_render_entity((int)e);
}

void ExtremeSelect_Draw(void)
{
    // RE2's camera and lights from it: three white lights along the view,
    // as the Option Mode's are along its own.
    set_scene_render_param(XSEL_PROJECT);
    MatrixToCamera((MATRIX*)s_xselCamera);
    SetSubpixelOffset(0xa0, 0x78);
    model_light(s_modelLight0, -786, 0x50, 2);
    model_light(s_modelLight1, -762, 0x50, -196);
    model_light(s_modelLight2, -762, 0, -196);
    const bool step = true;             // a move frame every update, at 30 a second
    s_xselTick++;
    if (s_xselLoaded) {
        for (int i = 0; i < XSEL_COUNT; i++) if (xsel_ready(i)) xsel_draw_one(i, step);
    }
    // The boxes over the models' lower half: the frame's first 256 columns
    // at the page's top, the rest below them.
    display_texture_rect(XSEL_PANEL_SLOT, XSEL_PANEL_X, XSEL_PANEL_Y, 256, XSEL_PANEL_H, 0, 0, 256, XSEL_PANEL_H,
                         128, 2);
    display_texture_rect(XSEL_PANEL_SLOT, XSEL_PANEL_X + 256, XSEL_PANEL_Y, XSEL_PANEL_W - 256, XSEL_PANEL_H, 0, 96,
                         XSEL_PANEL_W - 256, XSEL_PANEL_H, 128, 2);
    // The status screen's red arrows at the screen's edges, once the wheel
    // is still, pulsing as RE2's do.
    if (xsel_settled() && s_xselChosen == 0) {
        display_texture_rect(XSEL_SLOT, 4, XSEL_ARROW_Y, 16, 20, XSEL_ARROW_U, XSEL_ARROW_V, 16, 20,
                             MenuFeel_Pulse(128), 1);
        display_texture_rect(XSEL_SLOT, 300, XSEL_ARROW_Y, 16, 20, XSEL_ARROW_U + 16, XSEL_ARROW_V, 16, 20,
                             MenuFeel_Pulse(128), 1);
    }
    // The name and kit, typed a letter at a time behind a block cursor, as
    // RE2's; and the kit's icons.
    const ExtremePick& p = s_picks[s_xselCursor];
    const char* lines[1 + XSEL_LINES];
    int lineCount = 0;
    lines[lineCount++] = p.name;
    for (int i = 0; i < XSEL_LINES && p.kit[i] != NULL; i++) lines[lineCount++] = p.kit[i];
    // A line's end takes a letter's time; the cursor then waits at the
    // next line's start, and at the end of the last once all is typed.
    int left = s_xselTyped / XSEL_TYPE_EVERY;
    short cursorX = XSEL_NAME_X, cursorY = XSEL_NAME_Y;
    for (int i = 0; i < lineCount; i++) {
        const short y = (short)(i == 0 ? XSEL_NAME_Y : XSEL_KIT_Y + (i - 1) * XSEL_LINE);
        const int length = (int)strlen(lines[i]);
        if (left <= length || i + 1 == lineCount) {
            const int shown = left < length ? left : length;
            xsel_text(lines[i], shown, XSEL_NAME_X, y, 128);
            cursorX = (short)(XSEL_NAME_X + shown * 8);
            cursorY = y;
            break;
        }
        xsel_text(lines[i], length, XSEL_NAME_X, y, 128);
        left -= length + 1;
    }
    const int cc = XSEL_CURSOR - 32;
    display_texture_rect(XSEL_SLOT, cursorX, cursorY, 8, XSEL_GLYPH_H, (short)((cc % 32) * 8),
                         (short)((cc / 32) * XSEL_GLYPH_H), 8, XSEL_GLYPH_H, 128, 1);
    // The kit's pictures, each with its count in the status screen's green
    // digits at its lower right, as the inventory shows them.
    for (int i = 0; i < 6; i++) {
        const short x = (short)(XSEL_ICONS_X + (i % 3) * XSEL_ICON_DX);
        const short y = (short)(XSEL_ICONS_Y + (i / 3) * XSEL_ICON_DY);
        display_texture_rect(XSEL_SLOT, x, y, 40, 30, (short)(i * 40), (short)(XSEL_ICONS_V + s_xselCursor * 30), 40,
                             30, 128, 1);
        int n = p.count[i];
        for (short dx = 40 - 8; n >= 0; dx -= 8) {
            display_texture_rect(XSEL_SLOT, (short)(x + dx), (short)(y + 22), 8, 8, (short)((n % 10) * 8),
                                 XSEL_DIGITS_V, 8, 8, 128, 1);
            n /= 10;
            if (n == 0) break;
        }
    }
    if (s_xselNotReady > 0) {
        // A on one who cannot be played yet: said on the bar under the scene.
        const char* note = "Not playable yet";
        xsel_text(note, 99, (short)(160 - 8 * 16 / 2), 138, 128);
    }
    // The choice's flash: white added over everything, fading.
    if (s_xselChosen > 0 && s_xselChosen < XSEL_FLASH) {
        RectDrawDesc rect = g_FadingRect;
        rect.textureId = (unsigned int)(1 | 4) << 28;      // the game's white (added) fade
        rect.r = rect.g = rect.b = (unsigned char)(255 * (XSEL_FLASH - s_xselChosen) / XSEL_FLASH);
        draw_rect(&rect, 0, 0);
    }
}

#endif // RE1DC_DIRECT_OPENING_TEST
