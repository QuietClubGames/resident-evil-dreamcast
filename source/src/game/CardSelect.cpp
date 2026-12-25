// ============================================================================
// CardSelect.cpp - port addition, no original address.
//
// The memory card screen: which card the settings and saves go to, laid out
// as Resident Evil 3's Dreamcast one (ports A-D across, sockets 1-2 down, a
// VMU picture for each card plugged in, and "don't use a memory card"), in
// the port's menu look. It comes up by itself at power-on, before the Capcom
// logo (logos_state, CardSelect_RunAtBoot), when no card held
// the settings file at power-on (dreamcast/port/main_kos.cpp,
// g_Re1DcCardPick), and from Game Config's MEMORY CARD row. Its pictures:
// Data/CARDBG.PIX (the owner's picture, darkened, with the heading and
// letters) and Data/CARDVMU.TIM (RE3's VMU picture), both made by
// dreamcast/tools/make_card_assets.py.
// ============================================================================
#include "../Globals.h"
#include "FileLoader.h"
#include "../system/AssetPath.h"
#include "../platform/platform.h"
#include <cstdio>
#include <cstring>

#ifdef RE1DC_DIRECT_OPENING_TEST

extern int g_Re1DcCardPick;
extern unsigned int Re1DcCardsPresent(void);
extern int Re1DcCardFreeBlocks(int slot);
extern int Re1DcCardInUse(void);
extern bool Re1DcCardChoose(int slot);
extern void Re1DcCardNone(void);

// Shared with make_card_assets.py.
static const short kCols[4] = { 80, 133, 186, 239 };   // ports A..D, the card's centre
static const short kRowsY[2] = { 58, 112 };             // sockets 1, 2: the card's top
#define CARD_W 27
#define CARD_H 48
#define NONE_Y 163
#define MESSAGE_Y 190
#define CARD_SLOT 30                // Extras' and Game Options' slot: never up together

static const unsigned char kInk[3]  = { 240, 226, 200 };
static const unsigned char kDim[3]  = { 150, 140, 125 };
static const unsigned char kGold[3] = { 255, 214, 140 };
static const unsigned char kRed[3]  = { 240, 120, 100 };

#define CURSOR_NONE 8               // "don't use a memory card"
static int s_cursor = 0;            // a slot (port * 2 + socket), or CURSOR_NONE
static unsigned int s_present = 0;  // the slots holding a card
static int s_free = -2;             // the cursor's card's free blocks (-1 unreadable, -2 not asked)
static int s_poll = 0;              // frames to the next look at the cards
static int s_error = 0;             // 1 writing failed, until the cursor moves
static int s_fromConfig = 0;        // opened from Game Config: B goes back
static int s_done = 0;

// A save takes this many blocks (the PC save's 2690 bytes, the header and
// its icon); the settings file fewer. Shown when a card is too full.
#define SAVE_BLOCKS 8

int CardSelect_Wanted(void)
{
    return g_Re1DcCardPick != 0;
}

int CardSelect_Available(void)
{
    char resolved[260];
    char normalized[260];
    const char* path = plat_normalize_path(ResolveAssetRoot(GAME_DATA_ROOT "data\\cardbg.pix", resolved,
                                                            sizeof(resolved)), normalized, sizeof(normalized));
    FILE* file = fopen(path, "rb");
    if (file == NULL) return 0;
    fclose(file);
    return 1;
}

// The cards in slot order, then "none": the cursor walks this list.
static int cursor_list(int* out)
{
    int n = 0;
    for (int slot = 0; slot < 8; slot++)
        if (s_present & (1u << slot)) out[n++] = slot;
    out[n++] = CURSOR_NONE;
    return n;
}

static void look_at_cards(void)
{
    const unsigned int present = Re1DcCardsPresent();
    if (present != s_present) {
        s_present = present;
        s_free = -2;
        if (s_cursor != CURSOR_NONE && (s_present & (1u << s_cursor)) == 0) {
            int list[9];
            cursor_list(list);
            s_cursor = list[0];
        }
    }
    if (s_cursor != CURSOR_NONE && s_free == -2) s_free = Re1DcCardFreeBlocks(s_cursor);
}

void CardSelect_Open(int fromConfig)
{
    LoadFile(GAME_DATA_ROOT "data\\cardbg.pix", g_TimImageBuffer__bitmap, 0x20);
    display_image(0, g_TimImageBuffer__bitmap, 320, 240);
    const unsigned char bank = g_TextureBankID;
    const unsigned char page = g_TextureCurrentPage;
    LoadFile(GAME_DATA_ROOT "data\\cardvmu.tim", g_TimImageBuffer__bitmap, 0x20);
    LoadTexturePage(g_TimImageBuffer__bitmap, bank, 0, CARD_SLOT, 4, 0, 0, 0);
    g_TextureBankID = bank;
    g_TextureCurrentPage = page;
    if (!fromConfig) ConfigFont_Load();    // Game Config has it loaded already
    s_fromConfig = fromConfig;
    s_done = 0;
    s_error = 0;
    s_present = 0xFFFFFFFFu;        // look at the cards now
    s_cursor = Re1DcCardInUse();
    if (s_cursor < 0) s_cursor = 0;
    s_poll = 0;
    look_at_cards();
}

void CardSelect_Close(void)
{
    if (!s_fromConfig) ConfigFont_Free();
    cleanup_texture_slot(CARD_SLOT);
}

// One update: input, then drawing. Returns 0 once a choice is made or, from
// Game Config, it is left.
int CardSelect_Update(void)
{
    if (s_done) {
        CardSelect_Draw();
        return 0;
    }
    if (--s_poll <= 0) {
        s_poll = 30;                // a card plugged in or pulled out shows within half a second
        look_at_cards();
    }
    const DWORD pressed = g_PlayerPadPressed;
    int list[9];
    const int n = cursor_list(list);
    int at = 0;
    while (at < n - 1 && list[at] != s_cursor) at++;
    int moved = at;
    if (pressed & (0x1000 | 0x8000)) moved = (at + n - 1) % n;     // up, left
    if (pressed & (0x4000 | 0x2000)) moved = (at + 1) % n;         // down, right
    if (moved != at) {
        s_cursor = list[moved];
        s_free = -2;
        s_error = 0;
        look_at_cards();
        MenuFeel_Sound(MENU_SOUND_CURSOR);
    }
    if (pressed & 0x0080) {                     // A
        if (s_cursor == CURSOR_NONE) {
            MenuFeel_Sound(MENU_SOUND_DECIDE);
            Re1DcCardNone();
            s_done = 1;
        } else if (s_free >= 0 && Re1DcCardChoose(s_cursor)) {
            MenuFeel_Sound(MENU_SOUND_DECIDE);
            s_done = 1;
        } else {
            MenuFeel_Sound(MENU_SOUND_CANCEL);
            s_error = 1;
        }
    }
    if (s_fromConfig && (pressed & 0x0040) != 0) {  // B: back, the card unchanged
        MenuFeel_Sound(MENU_SOUND_CANCEL);
        s_done = 1;
    }
    CardSelect_Draw();
    return s_done ? 0 : 1;
}

static void text_centre(const char* text, short y, const unsigned char* c)
{
    ConfigFont_Text(text, (short)(160 - ConfigFont_Width(text) / 2), y, c[0], c[1], c[2]);
}

static void corner_frame(short x0, short y0, short x1, short y1, unsigned char r, unsigned char g, unsigned char b)
{
    const short arm = 7;
    ConfigFont_Rect(x0, y0, arm, 2, r, g, b);      ConfigFont_Rect(x0, y0, 2, arm, r, g, b);
    ConfigFont_Rect((short)(x1 - arm), y0, arm, 2, r, g, b);
    ConfigFont_Rect((short)(x1 - 2), y0, 2, arm, r, g, b);
    ConfigFont_Rect(x0, (short)(y1 - 2), arm, 2, r, g, b);
    ConfigFont_Rect(x0, (short)(y1 - arm), 2, arm, r, g, b);
    ConfigFont_Rect((short)(x1 - arm), (short)(y1 - 2), arm, 2, r, g, b);
    ConfigFont_Rect((short)(x1 - 2), (short)(y1 - arm), 2, arm, r, g, b);
}

void CardSelect_Draw(void)
{
    const unsigned char pr = (unsigned char)MenuFeel_Pulse(kGold[0]);
    const unsigned char pg = (unsigned char)MenuFeel_Pulse(kGold[1]);
    const unsigned char pb = (unsigned char)MenuFeel_Pulse(kGold[2]);
    for (int slot = 0; slot < 8; slot++) {
        if ((s_present & (1u << slot)) == 0) continue;
        const short x = (short)(kCols[slot / 2] - CARD_W / 2);
        const short y = kRowsY[slot % 2];
        display_texture_rect(CARD_SLOT, x, y, CARD_W, CARD_H, 0, 0, 54, 96, 128, 2);
        if (slot == s_cursor) corner_frame((short)(x - 4), (short)(y - 3), (short)(x + CARD_W + 4),
                                           (short)(y + CARD_H + 3), pr, pg, pb);
    }
    const bool none = s_cursor == CURSOR_NONE;
    const char* noneText = "DON'T USE A MEMORY CARD";
    ConfigFont_Text(noneText, (short)(160 - ConfigFont_Width(noneText) / 2), NONE_Y,
                    none ? pr : kDim[0], none ? pg : kDim[1], none ? pb : kDim[2]);

    char line1[48], line2[64];
    const unsigned char* c1 = kInk;
    line2[0] = 0;
    if (s_present == 0) {
        strcpy(line1, "NO MEMORY CARD IS INSERTED.");
        strcpy(line2, "INSERT ONE, OR PLAY WITHOUT SAVING.");
    } else if (none) {
        strcpy(line1, "PLAY WITHOUT SAVING?");
        strcpy(line2, "YOU WILL BE ASKED AGAIN NEXT TIME.");
    } else if (s_free < 0) {
        c1 = kRed;
        strcpy(line1, "THIS VMU HAS NOT BEEN FORMATTED.");
        strcpy(line2, "FORMAT IT IN THE DREAMCAST'S MEMORY CARD MENU.");
    } else if (s_error) {
        c1 = kRed;
        strcpy(line1, "THE MEMORY CARD IS FULL.");
        sprintf(line2, "%d BLOCKS FREE. PICK ANOTHER CARD.", s_free);
    } else {
        sprintf(line1, "VISUAL MEMORY UNIT %c-%d%s", 'A' + s_cursor / 2, s_cursor % 2 + 1,
                s_cursor == Re1DcCardInUse() ? " (IN USE)" : "");
        sprintf(line2, "%d BLOCKS FREE.%s", s_free, s_free < SAVE_BLOCKS ? " TOO FEW TO SAVE A GAME." : "");
    }
    text_centre(line1, MESSAGE_Y, c1);
    text_centre(line2, (short)(MESSAGE_Y + 14), kDim);
    text_centre(s_fromConfig ? "D-PAD SELECT   A OK   B BACK" : "D-PAD SELECT   A OK", 229, kDim);
}

// At power-on, before the Capcom logo (logos_state): when no card held the
// settings, the screen until a choice is made, faded in and out.
void CardSelect_RunAtBoot(void)
{
    if (!CardSelect_Wanted() || !CardSelect_Available() || g_Re1DcViewerTest != 0) return;
    setMenuScreenOffset(320, 240, 0, 0, 1);
    CenterScreenOrigin();
    g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_REBUILD;
    CardSelect_Open(0);
    MenuFeel_FadeIn();
    int closing = 0;
    for (;;) {
        if (!closing && CardSelect_Update() == 0) {
            closing = 1;
            MenuFeel_FadeOut();
        } else if (closing) {
            CardSelect_Draw();
        }
        MenuFeel_DrawFade();
        if (closing && MenuFeel_IsBlack()) break;
        Task_sleep(1);
    }
    CardSelect_Close();
    MenuFeel_ClearFade();
    memset(g_TimImageBuffer__bitmap, 0, 320 * 240 * 2);
    display_image(0, g_TimImageBuffer__bitmap, 320, 240);
    g_main_state_flags = (g_main_state_flags & ~MSF_SCREEN_MODE_MASK) | MSF_SCREEN_STANDALONE;
    g_PlayerPadPressed = 0;
    Task_sleep(1);
}

#endif // RE1DC_DIRECT_OPENING_TEST
