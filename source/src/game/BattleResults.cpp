// BattleResults.cpp - the Battle Game's SCORE and RANKING screens. Port
// addition, no original address.
//
// After the fifteenth room (BattleMode.cpp) the run ends here, as on the
// Saturn (RANKING.PRG, loaded at 0x0602B000; the figures below are its):
//
//  SCORE   what is left of each supply (handgun rounds, shells, magnum
//          rounds, first aid sprays, and for Jill the three grenade
//          rounds), the life left as a bar, the clear time, the rank and
//          the points;
//  RANKING each character's top ten, the run's row in yellow, and the
//          run's three letters entered there, the table saved at once;
//          the Saturn's closing questions ("Do you want to save?",
//          "Do you want to continue this game?") are left out, and the
//          action button returns to the title's BATTLE MODE menu.
//
// Points (0x602c3ac): each supply left times its worth - clip round 2,
// shell 6, magnum round 10, grenade round 15 (Jill's only), spray 150 -
// plus the life left as a percentage of the character's full health
// (140 Chris, 96 Jill), plus the seconds under the character's mark (720
// Chris, 420 Jill) and 50 more for each whole minute of them. The rank is
// "JIHGFEDCBAS"[points / 100], S from 1000 (0x6037b12).
//
// The pictures are the Saturn's (saturn/battle.py: battle/resultbg.pix, the
// backdrop as the Saturn shows it; battle/batfont.tim, its two fonts and the
// supply names), laid out on its 8-pixel text cells. The top tens are kept
// on the memory card in the settings file, RE1sys.dat, after the settings
// (settings_kos.cpp), written whenever a run makes the table. Earlier
// discs kept them in a file of their own, RE1bat.dat, which is still read
// when the settings file has none.
#include "../Globals.h"
#include "../system/AssetPath.h"
#include "FileLoader.h"
#include "../marni/MarniSystem.h"
#include "../marni/MarniDX.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef RE1DC_DIRECT_OPENING_TEST

extern bool Re1DcCardRead(const char* name, void* data, unsigned int size);
extern bool Re1DcSettingsBattleRanks(void* data, unsigned int size);
extern bool Re1DcSettingsSaveBattleRanks(const void* data, unsigned int size);

#define BATTLE_FONT_SLOT 14
extern void characterSelectionScreen(void);

// ---------------------------------------------------------------------------
// The run's figures, filled in by Battle_FinishRun before the screens.
// ---------------------------------------------------------------------------
struct BattleRun {
    unsigned char character;    // 0 Chris, 1 Jill
    unsigned short supply[7];   // clip, shells, magnum, spray, explosive, acid, flame
    unsigned short life;        // 0..100
    unsigned int time;          // 1/60 s
    unsigned short points;
    unsigned char rank;         // index into kRankLetters
};
static BattleRun s_run;
static const char kRankLetters[] = "JIHGFEDCBAS";

struct BattleRankEntry {
    char name[3];
    unsigned char rank;
    unsigned short points;
    unsigned short pad;
    unsigned int time;
};
struct BattleRanks {
    char magic[4];              // "RE1B"
    BattleRankEntry table[2][10];
};
static BattleRanks s_ranks;
static bool s_ranksLoaded = false;
static_assert(sizeof(BattleRanks) <= 256, "the top tens fit the settings file's 256 bytes for them");

static void ranks_default(void)
{
    memset(&s_ranks, 0, sizeof(s_ranks));
    memcpy(s_ranks.magic, "RE1B", 4);
    for (int c = 0; c < 2; c++) {
        for (int i = 0; i < 10; i++) {
            BattleRankEntry& e = s_ranks.table[c][i];
            memcpy(e.name, "CAP", 3);
            e.points = (unsigned short)(250 - 20 * i);
            e.rank = (unsigned char)(e.points / 100);
            e.time = (59 * 60 + 59) * 60;
        }
    }
}

static void ranks_load(void)
{
    if (s_ranksLoaded) return;
    s_ranksLoaded = true;
    if (Re1DcSettingsBattleRanks(&s_ranks, sizeof(s_ranks)) && memcmp(s_ranks.magic, "RE1B", 4) == 0)
        return;
    if (Re1DcCardRead("RE1bat.dat", &s_ranks, sizeof(s_ranks)) && memcmp(s_ranks.magic, "RE1B", 4) == 0)
        return;
    ranks_default();
}

// ---------------------------------------------------------------------------
// The figures.
// ---------------------------------------------------------------------------
static unsigned int count_items(const unsigned char* ids, int idCount)
{
    unsigned int total = 0;
    const ItemSlot* hands = g_ItemsSlots;
    const int slots = ((g_playerEntity.id & 3) == CHAR_JILL) ? 8 : 6;
    for (int i = 0; i < slots + 48; i++) {
        const ItemSlot& slot = (i < slots) ? hands[i] : g_itemboxSlots[i - slots];
        for (int k = 0; k < idCount; k++)
            if (slot.Id == ids[k]) total += slot.qty;
    }
    return total > 255 ? 255 : total;
}

void Battle_FinishRun(void)
{
    static const unsigned char clip[]   = { ITEM_BERETTA, ITEM_CLIP };
    static const unsigned char shells[] = { ITEM_SHOTGUN, ITEM_SHELLS };
    static const unsigned char magnum[] = { ITEM_COLT_PYTHON_MAG, ITEM_MAGNUM_ROUNDS };
    static const unsigned char spray[]  = { ITEM_FIRST_AID_SPRAY };
    static const unsigned char expl[]   = { ITEM_BAZOOKA_EXPLOSIVE, ITEM_EXPLOSIVE_ROUNDS };
    static const unsigned char acid[]   = { ITEM_BAZOOKA_ACID, ITEM_ACID_ROUNDS };
    static const unsigned char flame[]  = { ITEM_BAZOOKA_FLAME, ITEM_FLAME_ROUNDS };
    memset(&s_run, 0, sizeof(s_run));
    s_run.character = (unsigned char)(((g_playerEntity.id & 3) == CHAR_JILL) ? 1 : 0);
    s_run.supply[0] = (unsigned short)count_items(clip, 2);
    s_run.supply[1] = (unsigned short)count_items(shells, 2);
    s_run.supply[2] = (unsigned short)count_items(magnum, 2);
    s_run.supply[3] = (unsigned short)count_items(spray, 1);
    s_run.supply[4] = (unsigned short)count_items(expl, 2);
    s_run.supply[5] = (unsigned short)count_items(acid, 2);
    s_run.supply[6] = (unsigned short)count_items(flame, 2);
    const int full = s_run.character ? 96 : 140;
    const int health = g_playerEntity.health < 0 ? 0 : g_playerEntity.health;
    s_run.life = (unsigned short)((health > full ? full : health) * 100 / full);
    s_run.time = g_battleTime;

    unsigned int points = s_run.supply[0] * 2 + s_run.supply[1] * 6 + s_run.supply[2] * 10 +
                          s_run.supply[3] * 150 + s_run.life;
    if (s_run.character) points += (s_run.supply[4] + s_run.supply[5] + s_run.supply[6]) * 15;
    const int mark = s_run.character ? 420 : 720;
    int under = mark - (int)(s_run.time / 60);
    if (under < 0) under = 0;
    points += (unsigned int)(under + (under / 60) * 50);
    s_run.points = (unsigned short)(points > 65535 ? 65535 : points);
    s_run.rank = (unsigned char)(s_run.points / 100 > 10 ? 10 : s_run.points / 100);
}

// ---------------------------------------------------------------------------
// Drawing, on the Saturn's 8-pixel text cells.
// ---------------------------------------------------------------------------
struct Tint { unsigned char r, g, b; };
// The Saturn's text palettes (BATTLE.BIN +0x1430) as tints of the white one.
static const Tint kWhite  = { 128, 128, 128 };
static const Tint kGrey   = {  80,  80,  80 };
static const Tint kYellow = { 128, 128,   0 };
static const Tint kOlive  = {  80,  80,   0 };
static const Tint kGreen  = {   0, 108,   0 };
static const Tint kCyan   = {   0, 116, 116 };
static const Tint kOrange = { 128,  66,   0 };

static int glyph_code(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a';
    if (c >= '0' && c <= '9') return 26 + (c - '0');
    if (c == ':') return 37;
    if (c == '.') return 38;
    if (c == '-') return 39;
    return -1;
}

// The 16x16 font; '#' is its "pts".
static void big_text(const char* text, int cx, int cy, const Tint& t)
{
    short x = (short)(cx * 8);
    for (; *text; text++, x += 16) {
        const int code = (*text == '#') ? 39 : (*text == '.' || *text == '-') ? -1 : glyph_code(*text);
        if (code < 0) continue;
        display_texture_rect_rgb(BATTLE_FONT_SLOT, x, (short)(cy * 8), 16, 16,
                                 (short)((code % 16) * 16), (short)((code / 16) * 16), 16, 16,
                                 t.r, t.g, t.b, 2);
    }
}

// The 8x16 font.
static void small_text(const char* text, int cx, int cy, const Tint& t)
{
    short x = (short)(cx * 8);
    for (; *text; text++, x += 8) {
        const int code = glyph_code(*text);
        if (code < 0) continue;
        display_texture_rect_rgb(BATTLE_FONT_SLOT, x, (short)(cy * 8), 8, 16,
                                 (short)((code % 32) * 8), (short)(48 + (code / 32) * 16), 8, 16,
                                 t.r, t.g, t.b, 2);
    }
}

static void pts_after(int cx, int cy, const Tint& t)
{
    display_texture_rect_rgb(BATTLE_FONT_SLOT, (short)(cx * 8), (short)(cy * 8), 16, 16,
                             (short)((39 % 16) * 16), (short)((39 / 16) * 16), 16, 16, t.r, t.g, t.b, 2);
}

static void supply_name(int item, int cx, int cy, const Tint& t)
{
    display_texture_rect_rgb(BATTLE_FONT_SLOT, (short)(cx * 8), (short)(cy * 8), 112, 16,
                             (short)((item % 2) * 112), (short)(80 + (item / 2) * 16), 112, 16,
                             t.r, t.g, t.b, 2);
}

static void block(short x, short y, short w, short h, const Tint& t)
{
    display_texture_rect_rgb(BATTLE_FONT_SLOT, x, y, w, h, 0, 144, 16, 16, t.r, t.g, t.b, 2);
}

static void clock_text(char* out, unsigned int time)
{
    const unsigned int seconds = time / 60;
    sprintf(out, "%02u:%02u", (seconds / 60) % 100, seconds % 60);
}

static const Tint& rank_tint(int rank)
{
    if (rank >= 10) return kOrange;
    if (rank >= 7) return kYellow;
    return kOlive;
}

static void draw_score(int frame)
{
    const bool flash = (frame / 15) & 1;
    big_text("SCORE", 15, 2, kWhite);
    small_text(s_run.character ? "JILL" : "CHRIS", 18, 5, flash ? kWhite : kYellow);
    // Left column clip, shells, magnum, spray; right column (Jill) the
    // grenade rounds - the Saturn's order of WAPON3.BIN's names.
    static const unsigned char order[7] = { 0, 1, 2, 3, 4, 5, 6 };
    static const signed char cells[7][2] = { {2, 8}, {2, 10}, {2, 12}, {2, 14}, {21, 8}, {21, 10}, {21, 12} };
    for (int i = 0; i < 7; i++) {
        if (i >= 4 && !s_run.character) break;
        char n[8];
        sprintf(n, "%3u", (unsigned)s_run.supply[order[i]]);
        supply_name(i, cells[i][0], cells[i][1], kWhite);
        small_text(n, cells[i][0] + 14, cells[i][1], kWhite);
    }
    small_text("LIFE", 7, 17, kCyan);
    block(128, 136, (short)(128 * s_run.life / 100), 8, kYellow);
    block((short)(128 + 128 * s_run.life / 100), 135, 2, 10, kGreen);
    char t[16];
    small_text("CLEAR TIME", 7, 20, kCyan);
    clock_text(t, s_run.time);
    small_text(t, 28, 20, kWhite);
    small_text("RANK", 7, 24, kCyan);
    char r[2] = { kRankLetters[s_run.rank], 0 };
    big_text(r, 19, 24, flash ? kWhite : kYellow);
    char p[8];
    sprintf(p, "%4u", (unsigned)s_run.points);
    small_text(p, 27, 24, kWhite);
    pts_after(31, 24, kWhite);
}

static void draw_ranking(int newRow, const char* entry, int entryPos, int frame)
{
    static const char* const place[10] = { " 1ST", " 2ND", " 3RD", " 4TH", " 5TH",
                                           " 6TH", " 7TH", " 8TH", " 9TH", "10TH" };
    big_text("RANKING", 13, 1, kGrey);
    small_text(s_run.character ? "JILL" : "CHRIS", 18, 3, kWhite);
    for (int i = 0; i < 10; i++) {
        const BattleRankEntry& e = s_ranks.table[s_run.character][i];
        const int y = 6 + i * 2;
        const bool mine = (i == newRow);
        small_text(place[i], 6, y, mine ? kYellow : kGrey);
        char r[2] = { kRankLetters[e.rank > 10 ? 10 : e.rank], 0 };
        big_text(r, 13, y, rank_tint(e.rank));
        char p[8];
        sprintf(p, "%4u", (unsigned)e.points);
        small_text(p, 17, y, mine ? kYellow : kWhite);
        pts_after(21, y, mine ? kYellow : kWhite);
        char name[4] = { e.name[0], e.name[1], e.name[2], 0 };
        if (mine && entry) memcpy(name, entry, 3);
        small_text(name, 24, y, mine ? kYellow : kGreen);
        if (mine && entryPos >= 0 && entryPos < 3 && ((frame / 8) & 1))
            block((short)((24 + entryPos) * 8), (short)(y * 8 + 15), 8, 1, kYellow);
        char t[16];
        clock_text(t, e.time);
        small_text(t, 29, y, mine ? kYellow : kGrey);
    }
}

// ---------------------------------------------------------------------------
// The screens, as one task (from Battle_Update at the end of the run).
// ---------------------------------------------------------------------------
static bool pressed(DWORD bits) { return (g_PlayerPadPressed & bits) != 0; }

void battle_results_state(void)
{
    g_blockF9Flag = 1;
    g_main_state_flags = MSF_SCREEN_STANDALONE;
    Task_sleep(1);
    // The success theme the last room's clear started plays out first (at
    // most 20 s). The Saturn shows the player against black meanwhile;
    // this shows the black.
    for (int frame = 0; frame < 600 && Battle_TrackPlaying(); frame++)
        Task_sleep(1);
    sounds_reset();
    MenuFeel_LoadSounds();
    ranks_load();
    // The Saturn's music for these screens (SND/NAME.CDP), when its
    // recording is on the disc.
    Battle_PlayTrack("sat_name", true);

    const unsigned char bank = g_TextureBankID;
    const unsigned char page = g_TextureCurrentPage;
    LoadFile(GAME_DATA_ROOT "battle\\batfont.tim", g_TimImageBuffer__bitmap, 0x20);
    LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, BATTLE_FONT_SLOT, 4, 0, 0, 0);
    g_TextureBankID = bank;
    g_TextureCurrentPage = page;
    LoadFile(GAME_DATA_ROOT "battle\\resultbg.pix", g_TimImageBuffer__bitmap, 0x20);
    display_image(0, g_TimImageBuffer__bitmap, 320, 240);
    // The picture under the sprites, as the title shows its own.
    g_main_state_flags = MSF_SCREEN_REBUILD;

    // SCORE, until the action button.
    MenuFeel_FadeIn();
    for (int frame = 0;; frame++) {
        draw_score(frame);
        MenuFeel_DrawFade();
        if (frame > 30 && pressed(0x0880)) break;
        Task_sleep(1);
    }
    MenuFeel_Sound(MENU_SOUND_DECIDE);

    // RANKING: where the run goes, if it does.
    BattleRankEntry* table = s_ranks.table[s_run.character];
    int row = -1;
    for (int i = 0; i < 10; i++) {
        if (s_run.points > table[i].points ||
            (s_run.points == table[i].points && s_run.time < table[i].time)) {
            row = i;
            break;
        }
    }
    if (row >= 0) {
        memmove(&table[row + 1], &table[row], sizeof(table[0]) * (9 - row));
        table[row].points = s_run.points;
        table[row].rank = s_run.rank;
        table[row].time = s_run.time;
        memcpy(table[row].name, "AAA", 3);
        // The three letters: up / down change one, A the next, B the last.
        char name[3] = { 'A', 'A', 'A' };
        int pos = 0;
        static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.- ";
        const int count = (int)sizeof(letters) - 1;
        for (int frame = 0; pos < 3; frame++) {
            int at = (int)(strchr(letters, name[pos]) - letters);
            if (pressed(0x1000)) { at = (at + 1) % count; MenuFeel_Sound(MENU_SOUND_CURSOR); }
            if (pressed(0x4000)) { at = (at + count - 1) % count; MenuFeel_Sound(MENU_SOUND_CURSOR); }
            name[pos] = letters[at];
            if (pressed(0x0080) && frame > 10) { pos++; MenuFeel_Sound(MENU_SOUND_DECIDE); }
            else if (pressed(0x0040) && pos > 0) { pos--; MenuFeel_Sound(MENU_SOUND_CANCEL); }
            draw_ranking(row, name, pos, frame);
            Task_sleep(1);
        }
        memcpy(table[row].name, name, 3);
    }
    for (int frame = 0; frame < 45; frame++) {
        draw_ranking(row, NULL, -1, frame);
        Task_sleep(1);
    }

    // The Saturn asks "Do you want to save?" here, then "Do you want to
    // continue this game?" (YES plays another run with the same character).
    // The port asks neither (the user's choice): a run that made the table
    // is written at once, with the VMU's ACCESS sign, and the table stays up
    // until the action button, which goes back to the title's BATTLE MODE
    // menu, as losing does.
    if (row >= 0)
        Re1DcSettingsSaveBattleRanks(&s_ranks, sizeof(s_ranks));
    for (int frame = 0;; frame++) {
        draw_ranking(row, NULL, -1, frame);
        if (frame > 10 && pressed(0x0880)) break;
        Task_sleep(1);
    }
    MenuFeel_Sound(MENU_SOUND_DECIDE);

    MenuFeel_FadeOut();
    for (int i = 0; i < 20; i++) {
        draw_ranking(row, NULL, -1, i);
        MenuFeel_DrawFade();
        Task_sleep(1);
    }
    cleanup_texture_slot(BATTLE_FONT_SLOT);
    sounds_reset();
    g_blockF9Flag = 0;
    g_main_state_flags2 &= MSF2_RESET_KEEP_MASK;
    g_battleMode = 0;
    g_titleBattleReturn = 1;
    g_main_state_flags = MSF_SCREEN_STANDALONE;
    Task_chain((void*)title_state);
}

// ---------------------------------------------------------------------------
// The Battle Game's title (art by the owner, make_battle_title.py): BATTLE in
// from the left, GAME from the right, a flash as they meet, then GAME START
// and RANKING. A goes on to the character select, B back to BATTLE MODE.
// ---------------------------------------------------------------------------
#define LOGO_BATTLE_X 16
#define LOGO_GAME_X 180
#define LOGO_Y 3
#define LOGO_BATTLE_W 313
#define LOGO_GAME_W 251
#define LOGO_H 85
#define BT_LOGO_SLOT 246
#define BT_BATTLE_X  LOGO_BATTLE_X          // half the 640-wide logo's own places
#define BT_GAME_X    LOGO_GAME_X
#define BT_LOGO_Y    LOGO_Y
#define BT_SLIDE     18                     // updates to come in
#define BT_FLASH     14

static int s_btToSelect = 0;

// Asked once as the character select opens: come back here first?
bool Battle_ToSelect(void)
{
    const bool go = s_btToSelect != 0;
    s_btToSelect = 0;
    return go;
}

static void bt_picture(const char* path)
{
    LoadFile(path, g_TimImageBuffer__bitmap, 0x20);
    display_image(0, g_TimImageBuffer__bitmap, 320, 240);
    g_main_state_flags = MSF_SCREEN_REBUILD;
}

static void bt_logo_load(void)
{
    unsigned char* page = (unsigned char*)malloc(512 * 256 * 4);
    if (page == NULL) return;
    if (LoadFile(GAME_DATA_ROOT "battle\\btlogo.bin", page, 0x20) != 0xFFFFFFFFu) {
        MarniHandle srv = MARNI_NULL_HANDLE;
        if (MarniCreateTexture(512, 256, 32, page, &srv) && srv != MARNI_NULL_HANDLE) {
            g_TexturePageSRV[BT_LOGO_SLOT] = srv;
            g_TexturePageWidth[BT_LOGO_SLOT] = 512;
            g_TexturePageHeight[BT_LOGO_SLOT] = 256;
            g_TexturePageBpp[BT_LOGO_SLOT] = 32;
        }
    }
    free(page);
}

static void bt_logo_free(void)
{
    if (g_TexturePageSRV[BT_LOGO_SLOT] != MARNI_NULL_HANDLE) Marni_DX()->DestroyTexture(g_TexturePageSRV[BT_LOGO_SLOT]);
    g_TexturePageSRV[BT_LOGO_SLOT] = MARNI_NULL_HANDLE;
}

static void bt_logo_draw(int battleX, int gameX)
{
    static const float white[3] = { 1.0f, 1.0f, 1.0f };
    Re1DcScreenImage(BT_LOGO_SLOT, battleX, BT_LOGO_Y, LOGO_BATTLE_W / 2, LOGO_H / 2, 0, 0,
                     LOGO_BATTLE_W * 8, LOGO_H * 16, white, 1.0f, 540);
    Re1DcScreenImage(BT_LOGO_SLOT, gameX, BT_LOGO_Y, LOGO_GAME_W / 2, LOGO_H / 2, 0, 128 * 16,
                     LOGO_GAME_W * 8, (128 + LOGO_H) * 16, white, 1.0f, 540);
}

// The table for a character from the title: left and right change, A or B leaves.
static void bt_ranking(void)
{
    ranks_load();
    const unsigned char bank = g_TextureBankID;
    const unsigned char page = g_TextureCurrentPage;
    LoadFile(GAME_DATA_ROOT "battle\\batfont.tim", g_TimImageBuffer__bitmap, 0x20);
    LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, BATTLE_FONT_SLOT, 4, 0, 0, 0);
    g_TextureBankID = bank;
    g_TextureCurrentPage = page;
    bt_picture(GAME_DATA_ROOT "battle\\resultbg.pix");
    Task_sleep(1);
    s_run.character = 0;
    for (int frame = 0;; frame++) {
        if (pressed(0xA000)) { s_run.character ^= 1; MenuFeel_Sound(MENU_SOUND_CURSOR); }
        draw_ranking(-1, NULL, -1, frame);
        if (frame > 10 && pressed(0x08C0)) break;
        Task_sleep(1);
    }
    MenuFeel_Sound(MENU_SOUND_CANCEL);
    Task_sleep(1);
    cleanup_texture_slot(BATTLE_FONT_SLOT);
}

void Battle_TitleState(void)
{
    g_bGameActive = 0;                          // a menu: the pad as the menus read it
    g_blockF9Flag = 1;
    g_main_state_flags = MSF_SCREEN_STANDALONE;
    Task_sleep(1);
    bt_logo_load();
    Battle_PlayTrack("sat_name", true);
    bt_picture(GAME_DATA_ROOT "battle\\bttitle0.pix");
    Task_sleep(1);
    // Past their places, then back: they hit and settle.
    for (int frame = 0; frame <= BT_SLIDE + 6; frame++) {
        int offset;
        if (frame <= BT_SLIDE) {
            const int left = BT_SLIDE - frame;
            offset = 330 * left * left / (BT_SLIDE * BT_SLIDE) - 8 * frame / BT_SLIDE;
        } else {
            offset = -8 + 8 * (frame - BT_SLIDE) / 6;
        }
        bt_logo_draw(BT_BATTLE_X - offset, BT_GAME_X + offset);
        if (frame == BT_SLIDE) MenuFeel_Sound(MENU_SOUND_DECIDE);
        if (frame >= BT_SLIDE) {
            const float rgba[4] = { 1.0f, 1.0f, 1.0f, 0.9f * (float)(BT_FLASH - (frame - BT_SLIDE)) / (float)BT_FLASH };
            Re1DcScreenShadeRgb(0, 0, 320, 240, rgba, 530);
        }
        if (frame > 2 && pressed(0x08C0)) break;
        Task_sleep(1);
    }
    for (int frame = 6; frame < BT_FLASH; frame++) {
        const float rgba[4] = { 1.0f, 1.0f, 1.0f, 0.9f * (float)(BT_FLASH - frame) / (float)BT_FLASH };
        bt_logo_draw(BT_BATTLE_X, BT_GAME_X);
        Re1DcScreenShadeRgb(0, 0, 320, 240, rgba, 530);
        Task_sleep(1);
    }
    int row = 0;
    for (;;) {
        bt_picture(row ? GAME_DATA_ROOT "battle\\bttitle2.pix" : GAME_DATA_ROOT "battle\\bttitle1.pix");
        for (int frame = 0;; frame++) {
            bt_logo_draw(BT_BATTLE_X, BT_GAME_X);
            if (frame > 0 && pressed(0x5000)) { row ^= 1; MenuFeel_Sound(MENU_SOUND_CURSOR); break; }
            if (frame > 0 && pressed(0x0040)) {
                MenuFeel_Sound(MENU_SOUND_CANCEL);
                Battle_PlayTrack(NULL, false);
                bt_logo_free();
                g_battleMode = 0;
                g_blockF9Flag = 0;
                g_titleBattleReturn = 1;
                g_main_state_flags = MSF_SCREEN_STANDALONE;
                Task_chain((void*)title_state);
                return;
            }
            if (frame > 0 && pressed(0x0880)) {
                MenuFeel_Sound(MENU_SOUND_DECIDE);
                Task_sleep(1);
                if (row == 1) {
                    bt_ranking();
                    break;
                }
                bt_logo_free();
                g_blockF9Flag = 0;
                s_btToSelect = 1;
                g_main_state_flags = MSF_SCREEN_STANDALONE;
                Task_chain((void*)characterSelectionScreen);
                return;
            }
            Task_sleep(1);
        }
    }
}

#endif // RE1DC_DIRECT_OPENING_TEST
