// ============================================================================
// RebirthPuzzle.cpp - port addition (RE1DC_DIRECT_OPENING_TEST).
//
// REBIRTH MODE's puzzles: Deadly Silence's touch screens (its room-script
// command 0x53 KIND PARAM opens one, 0x54 tests the result), each ported from
// the DS's own code (Research/DS_Rebirth/PUZZLES.md; addresses below) and
// drawn from its own pictures, taken from melonDS captures by the tools in
// dreamcast/tools/ds (rebirth_chest.py ...). On the DS a screen runs beside
// the game on the touch screen while the room's event waits; here it covers
// the screen and runs every update from the game loop, beside the PC's own
// interactive screens (InteractiveScreen.cpp).
//
// The stylus is the pad: the analogue stick moves a pointer (the DS's own
// touch-hand icon), the d-pad jumps it between the screen's touch spots, A is
// the stylus on the screen, B is the back arrow (the owner's choice,
// 2026-11-06). The DS's screen is 256x192; here it is drawn 1.25 times
// bigger, filling the 320x240 screen.
// ============================================================================
#include "../Globals.h"
#include "FileLoader.h"
#include "../system/AssetPath.h"
#include "../platform/platform.h"
#include "SpriteRenderer.h"
#include "PrintText.h"
#include "../marni/MarniSystem.h"
#include "../marni/MarniSound.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifdef RE1DC_DIRECT_OPENING_TEST

extern int g_knifeStickX, g_knifeStickY;    // the stick, -128..127 (input_kos.cpp)
extern unsigned int g_knifePadButtons;      // the controller's own button bits
#define PZ_A     0x0004
#define PZ_B     0x0002
#define PZ_UP    0x0010
#define PZ_DOWN  0x0020
#define PZ_LEFT  0x0040
#define PZ_RIGHT 0x0080

#define PZ_SLOT_BG   230
#define PZ_SLOT_ART  231
#define PZ_SLOT_SPR  232

// The keys: lower draws on top; all under 0x10000 so they draw after the
// room's 3D, over it.
#define PZ_KEY_BG     0xF800
#define PZ_KEY_GEM    0xF700
#define PZ_KEY_HANDS  0xF600
#define PZ_KEY_HUB    0xF500
#define PZ_KEY_TOP    0xF400
#define PZ_KEY_CURSOR 0xF000

static int s_kind = 0;              // the screen up (0 none)
static int s_param = 0;
static int s_result = 0;            // 0x213daa8+0x24f: what 0x54 tests
static int s_frame = 0;

// The pad as the DS's touch screen.
static int s_cursorX = 128 << 8, s_cursorY = 96 << 8;     // DS px, 24.8
static bool s_touch = false, s_touchBefore = false;
static unsigned int s_padBefore = 0;
static unsigned int s_padOwn = 0;   // d-pad directions the screen uses itself (no pointer jumps)

int g_rebirthPuzzleTest = 0;
int g_rebirthPzTexFail = 0;          // the last picture that would not load (w << 20 | h << 8 | slot)        // the harness: kind << 8 | param opens a screen

// ---------------------------------------------------------------------------
// pictures and sounds
// ---------------------------------------------------------------------------
static bool pz_texture(int slot, const char* name, int w, int h)
{
    if (g_TexturePageSRV[slot] != MARNI_NULL_HANDLE && Marni_DX() != NULL) {
        Marni_DX()->DestroyTexture(g_TexturePageSRV[slot]);
        g_TexturePageSRV[slot] = MARNI_NULL_HANDLE;
    }
    unsigned char* data = (unsigned char*)malloc(w * h * 4);
    if (data == NULL) return false;
    char path[64];
    sprintf(path, GAME_DATA_ROOT "rebirth\\%s", name);
    bool ok = false;
    if (LoadFileBounded(path, data, (size_t)w * h * 4) != 0xFFFFFFFFu) {
        MarniHandle srv = MARNI_NULL_HANDLE;
        if (MarniCreateTexture(w, h, 32, data, &srv) && srv != MARNI_NULL_HANDLE) {
            g_TexturePageSRV[slot] = srv;
            g_TexturePageWidth[slot] = w;
            g_TexturePageHeight[slot] = h;
            g_TexturePageBpp[slot] = 32;
            ok = true;
        }
    }
    free(data);
    if (!ok) g_rebirthPzTexFail = (w << 20) | (h << 8) | (slot & 0xff);   // the harness reads it
    return ok;
}

// A 512x256 sheet (the clock's hands, the scale's, the sword's) as two
// 256x256 pages: `slot` the left half, PZ_SLOT_WIDE the right. The file is
// read a band of rows at a time, one half a pass, so no block bigger than a
// half page is needed: the whole sheet (512 KB) and its 16-bit copy (256 KB)
// at once were more than the Dreamcast's memory had to spare by the time
// every Rebirth screen was in (10 Nov). The drawing below sends each piece
// to its half.
#define PZ_SLOT_WIDE 233
static int s_wideSlot = -1;

static bool pz_texture_wide(int slot, const char* name)
{
    char path[64], resolved[260];
    sprintf(path, GAME_DATA_ROOT "rebirth\\%s", name);
    bool ok = true;
    s_wideSlot = -1;
    for (int half = 0; half < 2 && ok; half++) {
        const int to = half ? PZ_SLOT_WIDE : slot;
        if (g_TexturePageSRV[to] != MARNI_NULL_HANDLE && Marni_DX() != NULL) {
            Marni_DX()->DestroyTexture(g_TexturePageSRV[to]);
            g_TexturePageSRV[to] = MARNI_NULL_HANDLE;
        }
        unsigned char* page = (unsigned char*)malloc(256 * 256 * 4);
        unsigned char* band = (unsigned char*)malloc(16 * 2048);
        size_t size = 0;
        const int file = plat_file_open_read(ResolveAssetRoot(path, resolved, sizeof(resolved)), &size);
        ok = page != NULL && band != NULL && file >= 0 && size == 512 * 256 * 4;
        for (int y = 0; ok && y < 256; y += 16) {
            ok = plat_file_read_at(file, (size_t)y * 2048, band, 16 * 2048);
            for (int r = 0; ok && r < 16; r++) memcpy(page + (size_t)(y + r) * 1024, band + r * 2048 + half * 1024, 1024);
        }
        if (file >= 0) plat_file_close(file);
        free(band);
        if (ok) {
            MarniHandle srv = MARNI_NULL_HANDLE;
            ok = MarniCreateTexture(256, 256, 32, page, &srv) && srv != MARNI_NULL_HANDLE;
            if (ok) {
                g_TexturePageSRV[to] = srv;
                g_TexturePageWidth[to] = 256;
                g_TexturePageHeight[to] = 256;
                g_TexturePageBpp[to] = 32;
            }
        }
        free(page);
        if (!ok) g_rebirthPzTexFail = (512 << 20) | (256 << 8) | (to & 0xff);   // the harness reads it
    }
    if (ok) s_wideSlot = slot;
    return ok;
}

static void pz_textures_free(void)
{
    for (int slot = PZ_SLOT_BG; slot <= PZ_SLOT_SPR; slot++) {
        if (g_TexturePageSRV[slot] != MARNI_NULL_HANDLE && Marni_DX() != NULL)
            Marni_DX()->DestroyTexture(g_TexturePageSRV[slot]);
        g_TexturePageSRV[slot] = MARNI_NULL_HANDLE;
    }
    if (g_TexturePageSRV[PZ_SLOT_WIDE] != MARNI_NULL_HANDLE && Marni_DX() != NULL)
        Marni_DX()->DestroyTexture(g_TexturePageSRV[PZ_SLOT_WIDE]);
    g_TexturePageSRV[PZ_SLOT_WIDE] = MARNI_NULL_HANDLE;
    s_wideSlot = -1;
}

#define PZ_SOUNDS 8
static int s_soundNumber[PZ_SOUNDS];
static int s_soundBank[PZ_SOUNDS];

static void pz_sounds_free(void)
{
    for (int i = 0; i < PZ_SOUNDS; i++) {
        if (s_soundBank[i] != 0) destroySndBank(s_soundBank[i]);
        s_soundBank[i] = 0;
        s_soundNumber[i] = 0;
    }
}

static void pz_sound_load(int number)               // SEQ_SE_STAGE number
{
    for (int i = 0; i < PZ_SOUNDS; i++) {
        if (s_soundNumber[i] == 0) {
            char path[64];
            sprintf(path, GAME_DATA_ROOT "rebirth\\st%03d.wav", number);
            s_soundNumber[i] = number;
            s_soundBank[i] = loadSndBankFromWav(path);
            return;
        }
    }
}

static void pz_sound(int number)                    // 0x20b82fc
{
    for (int i = 0; i < PZ_SOUNDS; i++) {
        if (s_soundNumber[i] == number && s_soundBank[i] != 0) {
            set_volume(s_soundBank[i], 0);
            pan_set(s_soundBank[i], 0);
            SetSndSlot(s_soundBank[i], 0);
            return;
        }
    }
}

// A sound of the screen's own (the gramophone's song and voices): `tag`
// names it for pz_sound and the calls below.
static void pz_sound_file(int tag, const char* name)
{
    for (int i = 0; i < PZ_SOUNDS; i++) {
        if (s_soundNumber[i] == 0) {
            char path[64];
            sprintf(path, GAME_DATA_ROOT "rebirth\\%s", name);
            s_soundNumber[i] = tag;
            s_soundBank[i] = loadSndBankFromWav(path);
            return;
        }
    }
}

static int pz_bank(int tag)
{
    for (int i = 0; i < PZ_SOUNDS; i++)
        if (s_soundNumber[i] == tag) return s_soundBank[i];
    return 0;
}

extern void Re1DcSoundRate(int bank, int percent);  // audio_kos.cpp

// ---------------------------------------------------------------------------
// drawing (DS px; x1.25 on the screen)
// ---------------------------------------------------------------------------
// The light the next sprites are drawn in (the valve's alarm; white elsewhere).
static float s_tintR = 1.0f, s_tintG = 1.0f, s_tintB = 1.0f;
static bool s_pzAdd = false;        // the next sprites add onto what is under them

static void pz_quad(int slot, float x, float y, float w, float h, int u, int v, int uw, int vh,
                    unsigned int key, float alpha = 1.0f, float shade = 1.0f)
{
    if (s_wideSlot >= 0 && slot == s_wideSlot && u + uw > 256) {   // a 512-wide sheet's right half
        if (u >= 256) {
            slot = PZ_SLOT_WIDE;
            u -= 256;
        } else {                                    // across both halves: each its part
            const int left = 256 - u;
            const float wl = w * (float)left / (float)uw;
            pz_quad(slot, x, y, wl, h, u, v, left, vh, key, alpha, shade);
            pz_quad(PZ_SLOT_WIDE, x + wl, y, w - wl, h, 0, v, uw - left, vh, key, alpha, shade);
            return;
        }
    }
    if (g_SpriteQueueCount >= MAX_SPRITE_COMMANDS - 1) return;
    TextureDraw* cmd = &g_SpriteCommandBuffer[g_SpriteQueueCount];
    memset(cmd, 0, sizeof(*cmd));
    cmd->type = 10;
    cmd->sortClass = SPRITE_CLASS_NORMAL;
    cmd->r = shade * s_tintR;
    cmd->g = shade * s_tintG;
    cmd->b = shade * s_tintB;
    cmd->alpha = alpha;
    const int x0 = (int)floorf(x * 1.25f + 0.5f), y0 = (int)floorf(y * 1.25f + 0.5f);
    const int x1 = (int)floorf((x + w) * 1.25f + 0.5f), y1 = (int)floorf((y + h) * 1.25f + 0.5f);
    cmd->x0 = (short)x0;
    cmd->y0 = (short)y0;
    cmd->x1 = (short)(x1 - 1);
    cmd->y1 = (short)(y1 - 1);
    cmd->u0 = (unsigned short)u;
    cmd->v0 = (unsigned short)v;
    cmd->u1 = (unsigned short)(u + uw - 1);
    cmd->v1 = (unsigned short)(v + vh - 1);
    cmd->depthSort = key;
    cmd->extraFlags = slot;
    if (s_pzAdd) cmd->spriteFlags |= SPRITE_FLAG_ADDITIVE;
    if ((g_RenderDisableFlags & 0x21) == 0) g_SpriteQueueCount++;
}

// Columns p0..p1 of a size x size square of a page (the square's left edge
// at texel u - p0), its middle at (cx, cy) on the DS screen, turned by
// `angle` (0x10000 a turn, anticlockwise as the DS's), then squashed by
// (sx, sy).
static void pz_square_part(int slot, int texW, int texH, int u, int v, int size, float cx, float cy,
                           float sx, float sy, int angle, unsigned int key, bool tinted, int p0, int p1)
{
    if (g_SpriteQueueCount >= MAX_SPRITE_COMMANDS - 1) return;
    TextureDraw* cmd = &g_SpriteCommandBuffer[g_SpriteQueueCount];
    memset(cmd, 0, sizeof(*cmd));
    cmd->type = 12;
    cmd->sortClass = SPRITE_CLASS_NORMAL;
    cmd->r = tinted ? s_tintR : 1.0f;
    cmd->g = tinted ? s_tintG : 1.0f;
    cmd->b = tinted ? s_tintB : 1.0f;
    cmd->alpha = 1.0f;
    cmd->extraFlags = slot;
    cmd->depthSort = key;
    const float a = (float)angle * (6.2831853f / 65536.0f);
    const float c = cosf(a), s = sinf(a), h = size * 0.5f;
    // corners in ring order: top left, top right, bottom right, bottom left
    const float l = -h + p0, r = -h + p1;
    const float ox[4] = { l, r, r, l }, oy[4] = { -h, -h, h, h };
    short* xs[4] = { &cmd->x0, &cmd->x1, &cmd->x2, &cmd->x3 };
    short* ys[4] = { &cmd->y0, &cmd->y1, &cmd->y2, &cmd->y3 };
    for (int k = 0; k < 4; k++) {
        // anticlockwise on a screen whose y runs down
        const float rx = (ox[k] * c + oy[k] * s) * sx, ry = (-ox[k] * s + oy[k] * c) * sy;
        *xs[k] = (short)floorf((cx + rx) * 1.25f + 0.5f);
        *ys[k] = (short)floorf((cy + ry) * 1.25f + 0.5f);
    }
    const int u0 = u * 4096 / texW, u1 = (u + p1 - p0) * 4096 / texW;
    const int v0 = v * 4096 / texH, v1 = (v + size) * 4096 / texH;
    cmd->u0 = (short)u0; cmd->v0 = (short)v0;
    cmd->u1 = (short)u1; cmd->v1 = (short)v0;
    cmd->u2 = (short)u1; cmd->v2 = (short)v1;
    cmd->u3 = (short)u0; cmd->v3 = (short)v1;
    cmd->wz0 = cmd->wz1 = cmd->wz2 = cmd->wz3 = 16;
    if ((g_RenderDisableFlags & 0x21) == 0) g_SpriteQueueCount++;
}

static void pz_square(int slot, int texW, int texH, int u, int v, int size, float cx, float cy,
                      float sx, float sy, int angle, unsigned int key, bool tinted)
{
    if (s_wideSlot >= 0 && slot == s_wideSlot && texW == 512 && u + size > 256) {   // see pz_texture_wide
        if (u >= 256) {
            pz_square_part(PZ_SLOT_WIDE, 256, texH, u - 256, v, size, cx, cy, sx, sy, angle, key, tinted, 0, size);
        } else {
            pz_square_part(slot, 256, texH, u, v, size, cx, cy, sx, sy, angle, key, tinted, 0, 256 - u);
            pz_square_part(PZ_SLOT_WIDE, 256, texH, 0, v, size, cx, cy, sx, sy, angle, key, tinted, 256 - u, size);
        }
        return;
    }
    if (s_wideSlot >= 0 && slot == s_wideSlot && texW == 512) texW = 256;    // all in the left half
    pz_square_part(slot, texW, texH, u, v, size, cx, cy, sx, sy, angle, key, tinted, 0, size);
}

// A size x size square of a page, its middle at (cx, cy) on the DS screen,
// turned by `angle` (0x10000 a turn, anticlockwise as the DS's).
static void pz_turned(int slot, int texW, int texH, int u, int v, int size, float cx, float cy,
                      int angle, unsigned int key)
{
    pz_square(slot, texW, texH, u, v, size, cx, cy, 1.0f, 1.0f, angle, key, true);
}

// The same, then squashed by (sx, sy) (drawn untinted).
static void pz_turned_squashed(int slot, int texW, int texH, int u, int v, int size, float cx, float cy,
                               float sx, float sy, int angle, unsigned int key)
{
    pz_square(slot, texW, texH, u, v, size, cx, cy, sx, sy, angle, key, false);
}

// The pointer: the DS's touch-hand icon, in the screen's sprite page (CHSPR
// at 200,48; a screen with its own page says where its copy is).
static int s_cursorU = 200, s_cursorV = 48;
static void pz_cursor(void)
{
    pz_quad(PZ_SLOT_SPR, (s_cursorX >> 8) - 4, (s_cursorY >> 8) - 2, 16, 15, s_cursorU, s_cursorV, 26, 24, PZ_KEY_CURSOR);
}

// ---------------------------------------------------------------------------
// the pad as a stylus
// ---------------------------------------------------------------------------
struct PzSpot { short x, y; };

// The stick moves the pointer, the d-pad jumps it to the nearest spot that
// way, A held is the stylus down.
static void pz_pad(const PzSpot* spots, int count)
{
    const unsigned int pad = g_knifePadButtons;
    const unsigned int pressed = pad & ~s_padBefore;
    s_padBefore = pad;
    int sx = g_knifeStickX, sy = g_knifeStickY;
    if (sx > -16 && sx < 16) sx = 0;
    if (sy > -16 && sy < 16) sy = 0;
    // Ours, not the DS's (the owner's choice, 19 Nov 2026 - the DS has a
    // stylus): full tilt is 3 DS px an update, and held over a quarter of a
    // second it speeds up to 6 (a whole screen in under a second).
    static int s_stickHeld = 0;
    if (sx != 0 || sy != 0) { if (s_stickHeld < 60) s_stickHeld++; } else s_stickHeld = 0;
    const int speed = 6 + (s_stickHeld > 15 ? ((s_stickHeld - 15) / 5 < 6 ? (s_stickHeld - 15) / 5 : 6) : 0);
    s_cursorX += sx * speed;
    s_cursorY += sy * speed;
    const unsigned int dirs = pressed & (PZ_UP | PZ_DOWN | PZ_LEFT | PZ_RIGHT) & ~s_padOwn;
    if (dirs != 0 && count > 0) {
        const int cx = s_cursorX >> 8, cy = s_cursorY >> 8;
        int best = -1, bestScore = 0;
        for (int i = 0; i < count; i++) {
            const int dx = spots[i].x - cx, dy = spots[i].y - cy;
            int along = 0, across = 0;
            if (dirs & PZ_RIGHT) { along = dx;  across = dy; }
            if (dirs & PZ_LEFT)  { along = -dx; across = dy; }
            if (dirs & PZ_DOWN)  { along = dy;  across = dx; }
            if (dirs & PZ_UP)    { along = -dy; across = dx; }
            if (along <= 4) continue;
            const int score = along + 2 * (across < 0 ? -across : across);
            if (best < 0 || score < bestScore) { best = i; bestScore = score; }
        }
        if (best >= 0) {
            s_cursorX = spots[best].x << 8;
            s_cursorY = spots[best].y << 8;
        }
    }
    if (s_cursorX < 0) s_cursorX = 0;
    if (s_cursorY < 0) s_cursorY = 0;
    if (s_cursorX > (255 << 8)) s_cursorX = 255 << 8;
    if (s_cursorY > (191 << 8)) s_cursorY = 191 << 8;
    s_touchBefore = s_touch;
    s_touch = (pad & PZ_A) != 0;
}
static int pz_tx(void) { return s_cursorX >> 8; }
static int pz_ty(void) { return s_cursorY >> 8; }
static bool pz_tapped(void) { return s_touch && !s_touchBefore; }

// A message the DS shows over a touch screen (0x2092dd4: the room's own text,
// PUZZLES.md): pages of two lines in the game's font, each line centred on
// the PC's message box rows; A turns the page (the DS: a touch). The screen
// waits under it, as the DS's input tests do (0x213ad84). The DS's ellipsis
// is the PC's '.' glyph (0x79), as rebirth_puzzles.py turns it.
static const unsigned char* const* s_say = NULL;    // two lines a page (NULL: an empty line)
static int s_sayLines = 0, s_sayAt = 0;

static void pz_say(const unsigned char* const* lines, int count)
{
    s_say = lines;
    s_sayLines = count;
    s_sayAt = 0;
}

static void pz_say_draw(void)
{
    // on a dark band (the ladder's touch screen goes black under it on the
    // DS): a texel of the screen's picture (opaque) drawn black
    pz_quad(PZ_SLOT_BG, 0, 140, 256, 32, 0, 0, 1, 1, PZ_KEY_TOP, 0.75f, 0.0f);
    for (int k = 0; k < 2 && s_sayAt + k < s_sayLines; k++) {
        const unsigned char* t = s_say[s_sayAt + k];
        if (t == NULL) continue;
        int n = 0;
        while (t[n] != 0x01) n++;
        PrintFormattedText((short)(160 - n * 4), (short)(0xb4 + 0x10 * k), 0, t);
    }
}

// After pz_pad: true while a message is up (the tap that closes it is its own too).
static bool pz_saying(void)
{
    if (s_say == NULL) return false;
    if (pz_tapped()) s_sayAt += 2;
    if (s_sayAt >= s_sayLines) { s_say = NULL; return true; }
    pz_say_draw();
    return true;
}

// The screens' messages (room 504's 0x0e, 50F / 511's 0x0a, 20D's 0x1b / 0x1c).
static constexpr auto s_sayFs0 = STR("Operating Instructions:");
static constexpr auto s_sayFs1 = STR("Light all blue buttons to activate.");
static constexpr auto s_sayFs2 = STR("Red lamps deactive");
static constexpr auto s_sayFs3 = STR("blue buttons directly below.");
static const unsigned char* const s_sayFs[4] = { s_sayFs0, s_sayFs1, s_sayFs2, s_sayFs3 };
static constexpr auto s_sayLd0 = STR("Place 2 wires. When all");
static constexpr auto s_sayLd1 = STR("graphs extend into the red.");
static constexpr auto s_sayLd2 = STR(".the electricity");
static constexpr auto s_sayLd3 = STR("will be powered on.");
static const unsigned char* const s_sayLd[4] = { s_sayLd0, s_sayLd1, s_sayLd2, s_sayLd3 };
static constexpr auto s_sayCpSaved = STR("Richard is breathing again.");
static constexpr auto s_sayCpLost = STR("You were too late.");
static const unsigned char* const s_sayCp[2][2] = { { NULL, s_sayCpSaved }, { NULL, s_sayCpLost } };

// The DS's sin/cos (0x1ff8000 / 0x1ff8010): 4096 = 1, an angle of 0x10000 a turn.
static int pz_sin(int a) { return (int)lrintf(sinf((float)(a & 0xffff) * (6.2831853f / 65536.0f)) * 4096.0f); }
static int pz_cos(int a) { return pz_sin(a + 0x4000); }
// 0x20fef58: the angle of (x, y) as the touch tests make it (y up from the
// middle, x to the left), 0..0xffff.
static int pz_atan2(int x, int y)
{
    int a = (int)lrintf(atan2f((float)x, (float)y) * (65536.0f / 6.2831853f));
    return a & 0xffff;
}

// ===========================================================================
// Kind 8 - the chest lock (0x20cdf20; PUZZLES.md)
// ===========================================================================
static const unsigned char s_chLayoutOf[12] = { 1, 4, 3, 9, 11, 8, 2, 0, 5, 6, 7, 10 };   // 0x2125fa4
static const unsigned char s_chLayout[12][4] = {                                         // 0x2126064
    { 5, 1, 3, 1 }, { 5, 2, 3, 4 }, { 5, 1, 4, 1 }, { 5, 2, 4, 4 }, { 6, 1, 3, 7 }, { 6, 2, 4, 10 },
    { 6, 1, 5, 7 }, { 6, 1, 4, 7 }, { 8, 4, 3, 13 }, { 8, 2, 4, 18 }, { 8, 4, 4, 13 }, { 8, 3, 6, 21 },
};
static const unsigned char s_chRing5[5] = { 3, 1, 7, 5, 0 };                   // 0x2125f6c
static const unsigned char s_chRing6[6] = { 3, 2, 1, 7, 5, 0 };                // 0x2125f74
static const unsigned char s_chRing8[8] = { 3, 2, 1, 6, 7, 5, 4, 0 };          // 0x2125f84
static const unsigned char s_chGems5[4][5] = {                                 // 0x2125ffc
    { 0, 3, 5, 7, 1 }, { 7, 5, 0, 1, 3 }, { 1, 5, 3, 0, 7 }, { 7, 5, 1, 0, 3 },
};
static const unsigned char s_chGems6[4][6] = {                                 // 0x2126010
    { 0, 1, 2, 5, 7, 3 }, { 1, 7, 5, 0, 3, 2 }, { 0, 1, 5, 2, 3, 7 }, { 0, 1, 3, 5, 7, 2 },
};
static const unsigned char s_chGems8[4][8] = {                                 // 0x2126044
    { 7, 0, 3, 2, 4, 6, 1, 5 }, { 7, 2, 3, 5, 4, 6, 1, 0 }, { 4, 0, 7, 5, 1, 6, 3, 2 }, { 0, 4, 5, 3, 2, 6, 7, 1 },
};
// The other hands of a set (0x2126094: layout + 1, angle back from hand A).
static const short s_chExtra[16][2] = {
    { 1, 13107 }, { 2, 26214 }, { 3, 13107 }, { 4, 26214 }, { 5, 10922 }, { 6, 21844 }, { 7, 10922 }, { 8, 10922 },
    { 9, 8192 }, { 9, 32766 }, { 9, -8192 }, { 10, 16384 }, { 11, 8192 }, { 11, 32766 }, { 11, -8192 }, { 12, 24576 },
};
// picture part -> the hand set's file (rebirth_chest.py CHHn)
static int ch_hand_file(int part)
{
    static const unsigned char parts[7] = { 1, 4, 7, 10, 13, 18, 21 };
    for (int i = 0; i < 7; i++) if (parts[i] == part) return i;
    return 0;
}

static struct {
    int layout, places, gap, moves, movesLeft;
    unsigned char gem[8];
    int handAngle;      // block[1], 16.16 (the hands' angle in its top half)
    int touchAngle;     // block[0], 16.16
    int spin;           // the hub's turn while the gems swap (scene +0x10)
    int sub;            // +0x21: 0 idle, 1 swapping, 2 dragging, 3 settling
    int state;          // +0x20: 1 play, 2 solved, 3 quit
    int timer;          // +0x26
    int resetPressed;   // +0x1c
    int doneTimer;      // +0x1f
} s_ch;

static int ch_ring(int k)                           // 0x20cd394 mode 0
{
    if (s_ch.places == 5) return s_chRing5[k];
    if (s_ch.places == 6) return s_chRing6[k];
    return s_chRing8[k];
}

static int ch_start_gem(int k)                      // 0x20cd394 mode 1
{
    if (s_ch.layout < 4) return s_chGems5[s_ch.layout][k];
    if (s_ch.layout < 8) return s_chGems6[s_ch.layout - 4][k];
    return s_chGems8[s_ch.layout - 8][k];
}

static int ch_place_angle(int k) { return (k * 0x10000 / s_ch.places) & 0xffff; }   // 0x20cd348

static void ch_restart(void)
{
    for (int k = 0; k < s_ch.places; k++) s_ch.gem[k] = (unsigned char)ch_start_gem(k);
    s_ch.movesLeft = s_ch.moves;
}

static bool ch_solved(void)                         // 0x20cd71c
{
    for (int k = 0; k < s_ch.places; k++) if (s_ch.gem[k] != ch_ring(k)) return false;
    return true;
}

static int ch_wrap(int k)                           // 0x20cd200
{
    while (k < 0) k += s_ch.places;
    while (k >= s_ch.places) k -= s_ch.places;
    return k;
}

static void ch_swap(int a, int b)                   // 0x20cd234
{
    const unsigned char t = s_ch.gem[a];
    s_ch.gem[a] = s_ch.gem[b];
    s_ch.gem[b] = t;
}

static void ch_do_swap(void)                        // 0x20cd264
{
    const int angle = (s_ch.handAngle >> 16) & 0xffff;
    int b = 0;
    while (b < s_ch.places && ch_place_angle(b) != angle) b++;
    if (b >= s_ch.places) b = 0;
    if (s_ch.gap == 4) {
        ch_swap(b, ch_wrap(b + 4));
        ch_swap(ch_wrap(b + 1), ch_wrap(b - 1));
    } else {
        ch_swap(b, ch_wrap(b - s_ch.gap));
    }
}

// Is the pointer on a hand (0x20cd51c / 0x20cd470: a 26 px box round the
// point 55 px out along each hand)?
static bool ch_on_hand(void)
{
    if (!s_touch) return false;
    const int angle = (s_ch.handAngle >> 16) & 0xffff;
    for (int i = -1; i < 16; i++) {
        int off = 0;
        if (i >= 0) {
            if (s_chExtra[i][0] != s_ch.layout + 1) continue;
            off = s_chExtra[i][1];
        }
        const int cx = 0x80 - ((pz_sin(angle - off) * 0x370) >> 16);
        const int cy = 0x60 - ((pz_cos(angle - off) * 0x370) >> 16);
        const int dx = pz_tx() - cx, dy = pz_ty() - cy;
        if (dx >= -26 && dx <= 26 && dy >= -26 && dy <= 26) return true;
    }
    return false;
}

static bool ch_in_circle(int x, int y, int r)
{
    const int dx = pz_tx() - x, dy = pz_ty() - y;
    return dx * dx + dy * dy <= r * r;
}

static void ch_open(int param)                      // 0x20cdcbc
{
    memset(&s_ch, 0, sizeof(s_ch));
    s_ch.layout = s_chLayoutOf[param < 12 ? param : 0];
    s_ch.places = s_chLayout[s_ch.layout][0];
    s_ch.gap = s_chLayout[s_ch.layout][1];
    s_ch.moves = s_chLayout[s_ch.layout][2];
    s_ch.state = 1;
    ch_restart();
    char name[16];
    sprintf(name, "chbg%d.raw", s_ch.places);
    pz_texture(PZ_SLOT_BG, name, 256, 256);
    sprintf(name, "chh%d.raw", ch_hand_file(s_chLayout[s_ch.layout][3]));
    pz_texture(PZ_SLOT_ART, name, 128, 128);
    pz_texture(PZ_SLOT_SPR, "chspr.raw", 256, 128);
    pz_sound_load(0xba);
    pz_sound_load(0xbb);
    pz_sound_load(0xbc);
    pz_sound_load(0xbd);
    s_cursorX = 0x80 << 8;
    s_cursorY = 0x60 << 8;
}

static void ch_idle(void)                           // 0x20cda4c
{
    if (pz_tapped() && pz_tx() >= 214 && pz_ty() >= 162) {      // the back arrow (button +0x50)
        s_ch.state = 3;
        return;
    }
    if (pz_tapped() && ch_in_circle(0x80, 0x60, 0x10)) {        // the centre orb (0x2125fb0 spot 0)
        s_ch.sub = 1;
        return;
    }
    if (pz_tapped() && ch_in_circle(0x18, 0x17, 0x16)) {        // RESET (spot 1)
        s_ch.resetPressed = 1;
        s_ch.timer = 0xf;
        pz_sound(0xbd);
        return;
    }
    if (s_touch && ch_on_hand()) {
        s_ch.touchAngle = (int)((unsigned int)pz_atan2((0x80 - pz_tx()) * 0x1000, (0x60 - pz_ty()) * 0x1000) << 16);
        s_ch.sub = 2;
    }
}

static void ch_spin(void)                           // 0x20cd978
{
    s_ch.spin += 0x1000;
    if (s_ch.spin == 0x7000) {
        s_ch.spin = 0;
        s_ch.movesLeft--;
        if (s_ch.movesLeft == 0) s_ch.timer = 0x1e;
        ch_do_swap();
        pz_sound(0xbc);
        if (ch_solved()) s_ch.state = 2;
        s_ch.sub = 0;
    }
}

static void ch_drag(void)                           // 0x20cd864
{
    if (!s_touch || !ch_on_hand()) {
        s_ch.sub = 3;
        return;
    }
    const int target = pz_atan2((0x80 - pz_tx()) * 0x1000, (0x60 - pz_ty()) * 0x1000);
    int steps = 0;
    for (;;) {
        const unsigned int d = ((unsigned int)target << 16) - (unsigned int)s_ch.touchAngle + 0x2222000u;
        if (d < 0x4444000u) break;
        const int step = ((int)d > 0) ? 0x2222000 : (int)0xfddde000;
        s_ch.handAngle = (int)((unsigned int)s_ch.handAngle + (unsigned int)step);
        s_ch.touchAngle = (int)((unsigned int)s_ch.touchAngle + (unsigned int)step);
        steps++;
    }
    if (steps != 0) {
        if (steps > 4) pz_sound(0xba);
        pz_sound(0xba);
    }
}

static void ch_settle(void)                         // 0x20cd77c
{
    const int q = 0x10000 / s_ch.places;
    const int a = (s_ch.handAngle >> 16) & 0xffff;
    const int nearest = (((a + q / 2) / q) % s_ch.places) * q;
    const int diff = (int)((unsigned int)s_ch.handAngle - ((unsigned int)nearest << 16));
    const unsigned int ad = diff < 0 ? 0u - (unsigned int)diff : (unsigned int)diff;
    if (ad > 0x4444000u) {
        const int step = diff >= 0 ? (int)0xfbbbc000 : 0x4444000;
        s_ch.handAngle = (int)((unsigned int)s_ch.handAngle + (unsigned int)step);
        s_ch.touchAngle = (int)((unsigned int)s_ch.touchAngle + (unsigned int)step);
    } else {
        s_ch.sub = 0;
        s_ch.handAngle = (int)((unsigned int)nearest << 16);
        s_ch.touchAngle = s_ch.handAngle;
    }
}

static void ch_play(void)                           // 0x20cdb44
{
    if (s_ch.timer != 0) {
        s_ch.timer--;
        return;
    }
    if (s_ch.movesLeft == 0 || s_ch.resetPressed == 1) {
        if (s_ch.resetPressed != 1) pz_sound(0xbd);
        s_ch.resetPressed = 0;
        ch_restart();
    }
    switch (s_ch.sub) {
    case 0: ch_idle(); break;
    case 1: ch_spin(); break;
    case 2: ch_drag(); break;
    case 3: ch_settle(); break;
    }
}

static void ch_draw(void)
{
    pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
    for (int k = 0; k < s_ch.places; k++) {
        const float a = (float)ch_place_angle(k) * (6.2831853f / 65536.0f);
        const float x = 127.5f - 64.5f * sinf(a), y = 96.0f - 64.5f * cosf(a);
        pz_quad(PZ_SLOT_SPR, x - 8, y - 8, 16, 16, 48 + 16 * s_ch.gem[k], 0, 16, 16, PZ_KEY_GEM);
    }
    const int angle = (s_ch.handAngle >> 16) & 0xffff;
    pz_turned(PZ_SLOT_ART, 128, 128, 0, 0, 128, 128.0f, 94.5f, angle, PZ_KEY_HANDS);
    pz_turned(PZ_SLOT_SPR, 256, 128, 0, 0, 48, 128.0f, 94.5f, angle + s_ch.spin, PZ_KEY_HUB);
    const int digit = s_ch.movesLeft < 0 ? 0 : (s_ch.movesLeft > 6 ? 6 : s_ch.movesLeft);
    pz_quad(PZ_SLOT_SPR, 214, 11, 28, 28, 28 * digit, 48, 28, 28, PZ_KEY_TOP);
}

static const PzSpot s_chSpots[] = {
    { 0x80, 0x60 }, { 0x18, 0x17 }, { 232, 176 },
};

// One update; true while the screen stays up.
static bool ch_frame(void)
{
    PzSpot spots[3 + 8];
    int count = 0;
    for (unsigned int i = 0; i < sizeof(s_chSpots) / sizeof(s_chSpots[0]); i++) spots[count++] = s_chSpots[i];
    {
        const int angle = (s_ch.handAngle >> 16) & 0xffff;   // hand A's grip
        spots[count].x = (short)(0x80 - ((pz_sin(angle) * 0x370) >> 16));
        spots[count].y = (short)(0x60 - ((pz_cos(angle) * 0x370) >> 16));
        count++;
    }
    pz_pad(spots, count);
    if ((g_knifePadButtons & PZ_B) != 0 && s_ch.state == 1 && s_ch.sub == 0) s_ch.state = 3;   // B: the back arrow
    if (s_ch.state == 1) {
        ch_play();
    } else if (s_ch.state == 2) {                   // 0x20cdc14
        if (s_ch.doneTimer == 0) s_ch.doneTimer = 0x14;
        else if (--s_ch.doneTimer == 0) {
            s_result = 1;                           // 0x20b5540(1)
            pz_sound(0xbb);
            return false;
        }
    } else {
        return false;                               // quit: the result stays 0
    }
    ch_draw();
    pz_cursor();
    return true;
}

// ===========================================================================
// Kind 6 - the grandfather clock (0x20cbce8; PUZZLES.md)
// ===========================================================================
// The face is a picture, the hands two models turned about the middle; here
// the hands are sprites cut from captures (rebirth_clock.py: CLBG.RAW, and
// CLSPR.RAW with the minute hand and its knob as it is and while held, the
// hour hand at 3:00, and the opening message's strip).
#define CL_PX 127.5f
#define CL_PY 95.5f
#define CL_STEP 0x4444000u          // a minute of the minute hand (2^32 a turn)

static struct {
    int minutes;        // 0x213b890+0x26: 0..719, the time from 12:00
    int target;         // hands+0x28
    int chimes;         // hands+0x2c
    unsigned int angle; // hands+0x20: the minute hand, anticlockwise
    unsigned int grip;  // hands+0x24: where the stylus holds it
    int hour;           // hands+0x14: the hour hand's angle (16 bits)
    bool held;          // +0x25
    bool big;           // +0x274 = 0x3ccc (the minute hand drawn bigger)
    int delay;          // +0x24: updates after letting go before the time counts
    int timer;          // +0x26 while chiming
    int sub;            // +0x21: 0 play, 1 chiming
    int state;          // +0x20: 1 play, 2 closing
    int closeTimer;
    bool message;       // "The clock chimed 3 times..." up (play waits)
} s_cl;

static void cl_hands(void)                          // 0x20cb5fc
{
    const int h = s_cl.minutes / 60, m = s_cl.minutes - h * 60;
    int a = 0;
    if (h != 0) a = (short)(a - (short)((unsigned int)(h * 0x15554000) >> 16));
    if (m != 0) a = (short)(a - (short)((unsigned int)(m * 0x5b5555) >> 16));
    s_cl.hour = a;
}

// Is the stylus on the minute hand's tip (0x20cb6b0: a box of +-reach round
// the point 80 px out)?
static bool cl_on_tip(int reach)
{
    if (!s_touch) return false;
    const int a = (int)(s_cl.angle >> 16);
    const int cx = 0x80 - ((pz_sin(a) * 0x500) >> 16);
    const int cy = 0x60 - ((pz_cos(a) * 0x500) >> 16);
    const int dx = pz_tx() - cx, dy = pz_ty() - cy;
    return dx >= -reach && dx <= reach && dy >= -reach && dy <= reach;
}

static void cl_open(int param)                      // 0x20cbad8
{
    memset(&s_cl, 0, sizeof(s_cl));
    s_cl.minutes = 0xf0;                            // 4:00
    s_cl.angle = 0u - (unsigned int)s_cl.minutes * CL_STEP;
    s_cl.state = 1;
    if (param == 1) { s_cl.target = 0x177; s_cl.chimes = 1; }          // 6:15
    else if (param == 2) { s_cl.target = 0x1ec; s_cl.chimes = 1; }     // 8:12
    else { s_cl.target = 0xb4; s_cl.chimes = 3; s_cl.message = true; } // 3:00, 0x2092dd4(0x1d)
    cl_hands();
    pz_texture(PZ_SLOT_BG, "clbg.raw", 256, 256);
    pz_texture_wide(PZ_SLOT_ART, "clspr.raw");
    pz_texture(PZ_SLOT_SPR, "chspr.raw", 256, 128);  // the pointer
    pz_sound_load(0x0d);
    pz_sound_load(0xc8);
    pz_sound_load(0xd9);
    s_cursorX = 0x80 << 8;
    s_cursorY = 0x60 << 8;
}

static void cl_turn(void)                           // 0x20cb75c
{
    s_cl.big = false;
    if (s_cl.held) {
        s_cl.delay = 0x1e;
        if (!s_touch) {
            s_cl.held = false;
            pz_sound(0xd9);
            return;
        }
        s_cl.big = true;
        const unsigned int target = (unsigned int)pz_atan2((0x80 - pz_tx()) * 0x1000, (0x60 - pz_ty()) * 0x1000) << 16;
        bool moved = false;
        unsigned int d = target - s_cl.grip + CL_STEP;
        while (d >= 2 * CL_STEP) {
            moved = true;
            if ((int)d < 1) {                       // behind: the time goes on
                s_cl.angle -= CL_STEP;
                s_cl.grip -= CL_STEP;
                s_cl.minutes = s_cl.minutes == 0x2cf ? 0 : s_cl.minutes + 1;
            } else {
                s_cl.angle += CL_STEP;
                s_cl.grip += CL_STEP;
                s_cl.minutes = s_cl.minutes == 0 ? 0x2cf : s_cl.minutes - 1;
            }
            d = target - s_cl.grip + CL_STEP;
        }
        cl_hands();
        if (moved) pz_sound(0xc8);
        if (!cl_on_tip(0x32)) {
            s_cl.held = false;
            pz_sound(0xd9);
        }
    } else if (cl_on_tip(0x1c) && pz_tapped()) {
        s_cl.held = true;
        s_cl.big = true;
        s_cl.grip = (unsigned int)pz_atan2((0x80 - pz_tx()) * 0x1000, (0x60 - pz_ty()) * 0x1000) << 16;
    }
}

static bool cl_set(void)                            // 0x20cb94c
{
    if (s_cl.delay != 0) {
        s_cl.delay--;
        return false;
    }
    if (s_cl.minutes != s_cl.target) return false;
    s_result = 1;                                   // 0x20b5540(1)
    return true;
}

static void cl_draw(void)
{
    pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
    if (s_cl.message) pz_quad(PZ_SLOT_ART, 0, 160, 256, 32, 0, 192, 256, 32, PZ_KEY_TOP);
    // the hour hand's picture points at 3, a quarter turn on
    pz_turned(PZ_SLOT_ART, 512, 256, 354, 0, 121, CL_PX, CL_PY, s_cl.hour + 0x4000, PZ_KEY_HANDS);
    pz_turned(PZ_SLOT_ART, 512, 256, s_cl.big ? 177 : 0, 0, 177, CL_PX, CL_PY, (int)(s_cl.angle >> 16), PZ_KEY_HUB);
}

static bool cl_frame(void)
{
    PzSpot spots[2];
    const int a = (int)(s_cl.angle >> 16);          // the minute hand's tip, the back arrow
    spots[0].x = (short)(0x80 - ((pz_sin(a) * 0x4c0) >> 16));
    spots[0].y = (short)(0x60 - ((pz_cos(a) * 0x4c0) >> 16));
    spots[1].x = 232;
    spots[1].y = 176;
    const unsigned int pressed = g_knifePadButtons & ~s_padBefore;
    pz_pad(spots, 2);
    if (s_cl.state == 1 && s_cl.sub == 0) {
        if (s_cl.message) {                         // the message waits for a touch
            if (pz_tapped() || (pressed & PZ_B)) s_cl.message = false;
        } else if ((pz_tapped() && pz_tx() >= 214 && pz_ty() >= 162) || ((pressed & PZ_B) && !s_cl.held)) {
            s_cl.state = 2;                         // the back arrow (button +0x48): the result stays 0
        } else {                                    // 0x20cba1c
            cl_turn();
            if (cl_set()) {
                s_cl.timer = 0x1e;
                s_cl.sub = 1;
            }
        }
    } else if (s_cl.state == 1) {                   // 0x20cb9a4: the chimes
        const int t = s_cl.timer--;
        if (t == 0) {
            if (s_cl.chimes == 0) {
                s_cl.state = 2;
            } else {
                s_cl.chimes--;
                s_cl.timer = s_cl.chimes == 0 ? 0x3c : 0x1e;
                pz_sound(0x0d);
            }
        }
    } else {                                        // 0x20d5298: 20 updates, then close
        if (s_cl.closeTimer == 0) s_cl.closeTimer = 0x14;
        else if (--s_cl.closeTimer == 0) return false;
    }
    cl_draw();
    if (!s_cl.message) pz_cursor();
    return true;
}

// ===========================================================================
// Kind 9 - the balance scale (0x20cee30; PUZZLES.md)
// ===========================================================================
// The wall, shelf and stand are a picture, the scale and gems are models; here
// sprites cut from captures (rebirth_scale.py: SCBG.RAW still picture,
// SCFRONT.RAW the parts the scale goes behind, SCSPR.RAW the pans, the beam
// with its needle, the gems, the pointer). Positions are the DS's: screen
// px in 16.16, the pans' heights in 3D units (0x19a a pixel).
#define SC_PIVOT_X 128.0f
#define SC_PIVOT_Y 86.0f
#define SC_NONE 0xff

struct ScGem {
    int x, y;           // +0x24/+0x28: 16.16 (the screen px in the top half)
    int vx, vy;         // +0x2c/+0x30
    int spin;           // +0x14/+0x16/+0x18 (turned together)
    unsigned char weight, bounce, pan, kind;    // +0x34, +0x35, +0x36; the picture
    unsigned short sound;                       // +0x38: landing on a pan
};
static struct {
    ScGem gem[5];
    int panOff[2];      // +0x12c/+0x130: left, right
    int target, tilt;   // +0x138/+0x13c
    unsigned char sum[2], held, count, spinTimer, atEnd, wobbles, side;
    int speed;          // +0x148
    int sub;            // +0x21: 0 play, 1 waiting, 2 wobbling
    int state;          // +0x20: 1 play, 2 closing
    int timer, closeTimer;
} s_sc;

// 0x212f67c: the gems by character (0x213b890+5; Chris's, Jill's):
// model, x, y, sound, weight. Models 0x19f red, 0x1a0 green, 0x1a1 blue, 0x1a2 gold.
static const unsigned short s_scGems[2][5][5] = {
    { { 0x19f, 64, 152, 0xae, 3 }, { 0x1a0, 96, 152, 0xd2, 1 }, { 0x1a1, 128, 152, 0xd1, 2 },
      { 0x19f, 176, 152, 0xae, 3 }, { 0x1a2, 208, 152, 0xaf, 5 } },
    { { 0x1a0, 64, 152, 0xd2, 1 }, { 0x1a0, 96, 152, 0xd2, 1 }, { 0x1a1, 128, 152, 0xd1, 2 },
      { 0x1a2, 176, 152, 0xaf, 5 }, { 0x19f, 208, 152, 0xae, 3 } },
};

static int sc_px(int v) { return (short)((unsigned int)v >> 16); }     // the top half, as the DS reads it
static void sc_set_px(int* v, int px) { *v = (int)(((unsigned int)*v & 0xffffu) | ((unsigned int)(unsigned short)px << 16)); }

static void sc_open(void)                           // 0x20ceb98
{
    memset(&s_sc, 0, sizeof(s_sc));
    s_sc.held = SC_NONE;
    s_sc.state = 1;
    const int who = g_SelectedCharactedId & 1;
    for (int i = 0; i < 5; i++) {
        ScGem& g = s_sc.gem[i];
        const unsigned short* e = s_scGems[who][i];
        g.x = e[1] << 16;
        g.y = e[2] << 16;
        g.sound = e[3];
        g.weight = (unsigned char)e[4];
        g.pan = SC_NONE;
        g.kind = (unsigned char)(e[0] - 0x19f);
    }
    pz_texture(PZ_SLOT_BG, "scbg.raw", 256, 256);
    pz_texture(PZ_SLOT_ART, "scfront.raw", 256, 256);
    pz_texture_wide(PZ_SLOT_SPR, "scspr.raw");
    s_cursorU = 300;
    s_cursorV = 128;
    static const int sounds[] = { 0xac, 0xad, 0xae, 0xaf, 0xb0, 0xd1, 0xd2, 0xda };
    for (unsigned int i = 0; i < sizeof(sounds) / sizeof(sounds[0]); i++) pz_sound_load(sounds[i]);
    s_cursorX = 0x80 << 8;
    s_cursorY = 0x60 << 8;
}

static bool sc_on(const ScGem& g)                   // 0x20ce580: within 12 px
{
    if (!s_touch) return false;
    const int dx = pz_tx() - sc_px(g.x), dy = pz_ty() - sc_px(g.y);
    return dx >= -12 && dx <= 12 && dy >= -12 && dy <= 12;
}

static void sc_drag(void)                           // 0x20ce1e4
{
    if (s_sc.held == SC_NONE) {
        if (!pz_tapped()) return;
        for (int i = 0; i < 5; i++) {
            if (sc_on(s_sc.gem[i])) {
                s_sc.gem[i].vy = 0;
                s_sc.gem[i].vx = 0;
                s_sc.gem[i].pan = SC_NONE;
                s_sc.held = (unsigned char)i;
                s_sc.spinTimer = 0x1e;
                return;
            }
        }
    } else if (s_touch) {
        ScGem& g = s_sc.gem[s_sc.held];
        sc_set_px(&g.x, pz_tx());
        sc_set_px(&g.y, pz_ty());
        if (s_sc.spinTimer != 0) {
            s_sc.spinTimer--;
            g.spin += 0x800;
        }
        if (sc_px(g.y) < 0x88) g.bounce = 1;
    } else {
        s_sc.held = SC_NONE;
    }
}

static void sc_clamp(void)                          // 0x20ce164
{
    for (int i = 0; i < 5; i++) {
        ScGem& g = s_sc.gem[i];
        if (sc_px(g.x) < 0x10) sc_set_px(&g.x, 0x10);
        if (sc_px(g.x) > 0xf0) sc_set_px(&g.x, 0xf0);
        if (i == s_sc.held && sc_px(g.y) > 0x98) sc_set_px(&g.y, 0x98);
    }
}

static bool sc_land(int i)                          // 0x20ce87c: onto a pan
{
    ScGem& g = s_sc.gem[i];
    const int x = sc_px(g.x);
    if (x < 0x36 || x >= 0xcb || (x >= 0x6b && x <= 0x95)) return false;
    const int k = x > 0x95 ? 1 : 0;
    const int h = s_sc.panOff[k] / 0x19a;
    const int y = sc_px(g.y);
    if (!(0x40 - h < y && y < 0x4a - h)) return false;
    sc_set_px(&g.y, 0x40 - h);
    g.pan = (unsigned char)k;
    g.vy = 0;
    pz_sound(g.sound);
    return true;
}

static void sc_fall(void)                           // 0x20ce36c
{
    for (int i = 0; i < 5; i++) {
        ScGem& g = s_sc.gem[i];
        if (!((sc_px(g.y) < 0x98 || g.vy != 0) && g.pan == SC_NONE && i != s_sc.held)) continue;
        g.spin += 0x1000;
        if (g.vy < 0x80000) g.vy += 0x10000;
        if (!sc_land(i)) {
            g.y += g.vy;
            g.x += g.vx;
        }
        if (sc_px(g.y) > 0x98 && g.vy > 0) {
            g.y = (int)((unsigned int)g.y & 0xffff0000u);      // the bottom half cleared
            if (g.bounce == 0) {
                g.vy = 0;
                pz_sound(0xad);
            } else {                                           // dropped from high: it bounces
                g.vy = (int)0xfff80000;
                g.vx = rand() & 0x3ffff;
                g.bounce = 0;
                if (rand() & 1) g.vx = -g.vx;
                pz_sound(0xac);
            }
        }
    }
}

static void sc_weigh(void)                          // 0x20ce5d0
{
    s_sc.sum[0] = s_sc.sum[1] = 0;
    s_sc.count = 0;
    for (int i = 0; i < 5; i++) {
        ScGem& g = s_sc.gem[i];
        if (g.pan == SC_NONE) continue;
        sc_set_px(&g.y, 0x40 - s_sc.panOff[g.pan] / 0x19a);
        s_sc.sum[g.pan] = (unsigned char)(s_sc.sum[g.pan] + g.weight);
        s_sc.count++;
    }
}

static void sc_tip(int speed)                       // 0x20ce688
{
    if (s_sc.sum[0] == s_sc.sum[1]) s_sc.target = 0;
    else if (s_sc.sum[0] < s_sc.sum[1]) s_sc.target = -0xe0 + s_sc.sum[0] * 0x10;
    else s_sc.target = 0xe0 - s_sc.sum[1] * 0x10;
    if (s_sc.tilt == s_sc.target) {
        s_sc.atEnd = 0;
    } else {
        if (s_sc.tilt < s_sc.target) {
            s_sc.tilt += speed;
            if (s_sc.tilt == 0xe0) s_sc.atEnd = 1;
        } else {
            s_sc.tilt -= speed;
            if (s_sc.tilt == -0xe0) s_sc.atEnd = 1;
        }
        if (s_sc.atEnd) pz_sound(0xb0);
    }
    const int t = s_sc.tilt / 0x10;
    s_sc.panOff[0] = -(t * 0x19a);
    s_sc.panOff[1] = t * 0x19a;
}

static void sc_wobble(void)                         // 0x20ce97c: the beam swings to rest
{
    sc_weigh();
    s_sc.sum[s_sc.side] = 0xe;
    s_sc.sum[s_sc.side ^ 1] = (unsigned char)(0xe - s_sc.wobbles * 2);
    sc_tip(s_sc.speed);
    if (s_sc.tilt == s_sc.target || s_sc.atEnd) {
        if (s_sc.wobbles == 0) {
            pz_sound(0xda);
            s_sc.sub = 1;
        } else {
            s_sc.side ^= 1;
            s_sc.wobbles--;
            if (s_sc.speed != 4) s_sc.speed /= 2;
        }
    }
}

static void sc_draw(void)
{
    pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
    // the beam and needle, turned (the tilt is in 4096ths of a turn)
    pz_turned(PZ_SLOT_SPR, 512, 256, 160, 0, 112, SC_PIVOT_X, SC_PIVOT_Y, s_sc.tilt * 16, PZ_KEY_GEM);
    const int t = s_sc.tilt / 0x10;
    pz_quad(PZ_SLOT_SPR, 38, (float)(40 + t), 80, 64, 0, 0, 80, 64, PZ_KEY_HANDS);
    pz_quad(PZ_SLOT_SPR, 138, (float)(40 - t), 80, 64, 80, 0, 80, 64, PZ_KEY_HANDS);
    pz_quad(PZ_SLOT_ART, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_HUB);
    // the gems (the DS tumbles their models; here the picture turns)
    for (int i = 0; i < 5; i++) {
        const ScGem& g = s_sc.gem[i];
        pz_turned(PZ_SLOT_SPR, 512, 256, 24 * g.kind, 128, 24, (float)sc_px(g.x), (float)sc_px(g.y), -(g.spin & 0xffff), PZ_KEY_TOP);
    }
}

static bool sc_frame(void)
{
    PzSpot spots[8];
    int count = 0;
    for (int i = 0; i < 5; i++) {
        spots[count].x = (short)sc_px(s_sc.gem[i].x);
        spots[count].y = (short)sc_px(s_sc.gem[i].y);
        count++;
    }
    spots[count].x = 80;  spots[count].y = 48; count++;      // above the pans, to let go over them
    spots[count].x = 176; spots[count].y = 48; count++;
    spots[count].x = 232; spots[count].y = 176; count++;     // the back arrow
    const unsigned int pressed = g_knifePadButtons & ~s_padBefore;
    pz_pad(spots, count);
    if (s_sc.state == 1) {
        if (s_sc.sub == 0) {                        // 0x20ceaa4
            if ((pz_tapped() && pz_tx() >= 214 && pz_ty() >= 162 && s_sc.held == SC_NONE) ||
                ((pressed & PZ_B) && s_sc.held == SC_NONE)) {
                s_sc.state = 2;                     // the back arrow (button +0x164): the result stays 0
            } else {
                sc_drag();
                sc_clamp();
                sc_fall();
                sc_weigh();
                sc_tip(0x10);
                if (s_sc.count == 5 && s_sc.target == 0) {      // 0x20ce94c: all five on, level
                    s_sc.timer = 0x1e;
                    s_sc.sub = 2;
                    s_sc.wobbles = 4;
                    s_sc.speed = 0x10;
                    s_sc.side = s_sc.tilt < s_sc.target ? 0 : 1;
                }
            }
        } else if (s_sc.sub == 2) {
            sc_wobble();
        } else {                                    // 0x20cea64
            const int t = s_sc.timer--;
            if (t == 0) {
                s_result = 1;                       // 0x20b5540(1)
                s_sc.state = 2;
            }
        }
    } else {                                        // 0x20d5298: 20 updates, then close
        if (s_sc.closeTimer == 0) s_sc.closeTimer = 0x14;
        else if (--s_sc.closeTimer == 0) return false;
    }
    sc_draw();
    pz_cursor();
    return true;
}

// ===========================================================================
// Kind 0xB - the candles (0x20d087c; PUZZLES.md)
// ===========================================================================
// Three candles to blow out together (one relights 70 + 50 updates after it
// goes out). The DS listens to its microphone (0x20b736c); here A tapped
// steadily is the breath (the owner's choice, 2026-11-06): each tap adds to a
// level that dies away, read where the DS reads the microphone. The wall is
// a picture blended from light to dark as candles go out, the flames sprites
// (rebirth_candles.py: CNLIGHT.RAW, CNDARK.RAW, CNSPR.RAW).
#define CN_TAP   60         // the level a tap adds (port: the breath; 4 taps a second reach 120)
#define CN_FADE  6          // the level lost each update
#define CN_TOP   160

struct CnAnim { const unsigned char* cells; int count; bool loop; };
// the DS's animations (0x2126314; cell, updates)
static const unsigned char s_cnA0[] = { 0x0, 4, 0x1, 4, 0x2, 4 };                 // burning
static const unsigned char s_cnA1[] = { 0x3, 2, 0x4, 1, 0x5, 1, 0x6, 1 };        // flickering
static const unsigned char s_cnA2[] = { 0xB, 1, 0xC, 1 };                         // blown out
static const unsigned char s_cnA3[] = { 0xD, 5, 0xE, 5, 0xF, 10, 0x10, 10 };      // the wick glowing
static const unsigned char s_cnA4[] = { 0x5, 1, 0x3, 1, 0x4, 1 };                 // catching again
static const unsigned char s_cnA5[] = { 0xE, 10, 0xD, 10 };                       // dying (solved)
static const CnAnim s_cnAnims[6] = {
    { s_cnA0, 3, true }, { s_cnA1, 4, true }, { s_cnA2, 2, false },
    { s_cnA3, 4, true }, { s_cnA4, 3, false }, { s_cnA5, 2, false },
};
static const unsigned char s_cnPlace[3][2] = { { 47, 108 }, { 214, 109 }, { 131, 75 } };   // 0x21262ac
static const unsigned char s_cnNeed[3] = { 100, 110, 120 };                               // 0x212629c

struct CnCandle {
    unsigned char out, input, state, sub;   // +0..+3
    short timer;                            // +6
    unsigned char need, done;               // +8, +9 (its animation over)
    int cell;                               // +0xc (-1 none)
    int anim, frame, wait;                  // the animation playing
};
static struct {
    CnCandle c[3];
    int current;        // block+0
    int end;            // +0x1d: 1 all out, 2 quit
    int light;          // +0x1e: 0x20 .. 0
    int outCount;       // +0x1f
    int state, sub, sub2, timer;
    int level;          // the breath
} s_cn;

static void cn_anim(CnCandle& c, int a)             // 0x20cffb0
{
    c.anim = a;
    c.frame = 0;
    c.wait = s_cnAnims[a].cells[1];
    c.cell = s_cnAnims[a].cells[0];
    c.done = 0;
}

static void cn_anim_step(CnCandle& c)
{
    if (c.cell < 0) return;
    if (--c.wait > 0) return;
    const CnAnim& a = s_cnAnims[c.anim];
    if (++c.frame >= a.count) {
        if (!a.loop) { c.cell = -1; c.done = 1; return; }
        c.frame = 0;
    }
    c.cell = a.cells[c.frame * 2];
    c.wait = a.cells[c.frame * 2 + 1];
}

static void cn_go(CnCandle& c, int state)           // 0x20d02ec
{
    c.state = (unsigned char)state;
    c.sub = 0;
    c.timer = 0;
}

static void cn_candle(CnCandle& c)                  // 0x20d0300
{
    static const unsigned char mask[6] = { 3, 3, 12, 12, 0, 0 };      // 0x21262a4
    c.input &= mask[c.state];
    int to = 0;
    if (c.input == 1) to = 1;
    else if (c.input == 2) to = 2;
    else if (c.input == 4) to = 4;
    else if (c.input == 8) to = 5;
    if (to != 0 && to != c.state) cn_go(c, to);
    switch (c.state) {
    case 0:                                         // 0x20d02bc
        if (c.sub == 0) { c.sub = 1; cn_anim(c, 0); }
        break;
    case 1:                                         // 0x20d0248
        if (c.sub == 0) { c.sub = 1; c.timer = 0xf; cn_anim(c, 1); }
        else if (c.sub == 1) {
            if (c.input == 1) c.timer = 0xf;
            if (--c.timer == 0) cn_go(c, 0);
        }
        break;
    case 2:                                         // 0x20d018c
        if (c.sub == 0) { c.sub = 1; cn_anim(c, 2); }
        else if (c.sub == 1) {
            if (c.cell == -1) {
                c.out = 1;
                c.timer = 0x46;
                s_cn.outCount++;
                c.sub = 2;
                pz_sound(0xbf);
            }
        } else if (s_cn.end != 1 && --c.timer == 0) {
            cn_go(c, 3);
        }
        break;
    case 3:                                         // 0x20d00fc
        if (c.sub == 0) { c.sub = 1; c.timer = 0x32; cn_anim(c, 3); }
        else if (c.sub == 1 && s_cn.end != 1 && --c.timer == 0) {
            c.out = 0;
            s_cn.outCount--;
            cn_go(c, 4);
        }
        break;
    case 4:                                         // 0x20d00a0
        if (c.sub == 0) { c.sub = 1; cn_anim(c, 4); pz_sound(0xbe); }
        else if (c.sub == 1 && c.done == 1) cn_go(c, 0);
        break;
    case 5:                                         // 0x20d0050
        if (c.sub == 0) { c.out = 1; s_cn.outCount++; c.sub = 1; cn_anim(c, 5); }
        break;
    }
    c.input = 0;
}

static void cn_open(void)                           // 0x20d0718
{
    memset(&s_cn, 0, sizeof(s_cn));
    for (int i = 0; i < 3; i++) {
        s_cn.c[i].need = s_cnNeed[i];
        s_cn.c[i].cell = -1;
    }
    s_cn.light = 0x20;
    s_cn.state = 1;
    pz_texture(PZ_SLOT_BG, "cndark.raw", 256, 256);
    pz_texture(PZ_SLOT_ART, "cnlight.raw", 256, 256);
    pz_texture(PZ_SLOT_SPR, "cnspr.raw", 256, 128);
    s_cursorU = 200;
    s_cursorV = 64;
    pz_sound_load(0xbe);
    pz_sound_load(0xbf);
    s_cursorX = 0x80 << 8;
    s_cursorY = 0x60 << 8;
}

static int cn_first_lit(void)                       // 0x20d03c0
{
    for (int i = 0; i < 3; i++) if (s_cn.c[i].out == 0) return i;
    return -1;
}

static void cn_play(void)                           // 0x20d0400
{
    const int v = s_cn.level;                       // 0x20b736c: the microphone
    const int first = cn_first_lit();
    if (first < 0) {
        s_cn.end = 1;
        s_cn.state = 2;
        s_cn.sub = 0;
        return;
    }
    if (v < 6) {
        CnCandle& cur = s_cn.c[s_cn.current];
        if (cur.out == 1) s_cn.current = first;
        else if (first != s_cn.current && cur.timer == 0) s_cn.current = first;
    }
    CnCandle& cur = s_cn.c[s_cn.current];
    if (v >= cur.need) cur.input = 2;
    else if (v > 0x27) cur.input = 1;
}

static void cn_draw(void)
{
    pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
    pz_quad(PZ_SLOT_ART, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_GEM, (float)s_cn.light / 32.0f);
    for (int i = 0; i < 3; i++) {
        const int cell = s_cn.c[i].cell;
        if (cell < 0) continue;
        pz_quad(PZ_SLOT_SPR, (float)(s_cnPlace[i][0] - 11), (float)(s_cnPlace[i][1] - 30), 22, 28,
                22 * (cell % 11), 28 * (cell / 11), 22, 28, PZ_KEY_HANDS);
    }
}

static bool cn_frame(void)
{
    static const PzSpot spots[] = { { 232, 176 } };
    const unsigned int pressed = g_knifePadButtons & ~s_padBefore;
    pz_pad(spots, 1);
    const bool onArrow = pz_tx() >= 214 && pz_ty() >= 162;
    // the breath: A tapped steadily (not on the back arrow)
    if (s_cn.level > 0) s_cn.level = s_cn.level > CN_FADE ? s_cn.level - CN_FADE : 0;
    if ((pressed & PZ_A) && !onArrow) s_cn.level = s_cn.level + CN_TAP > CN_TOP ? CN_TOP : s_cn.level + CN_TAP;
    if (s_cn.state == 1) {                          // 0x20d053c
        if ((pz_tapped() && onArrow) || (pressed & PZ_B)) {      // the back arrow (button +0x3d0)
            for (int i = 0; i < 3; i++) s_cn.c[i].input = 4;
            s_cn.end = 2;
            s_cn.state = 2;
            s_cn.sub = 0;
        } else {
            cn_play();
        }
    } else if (s_cn.state == 2) {                   // 0x20d06e8
        if (s_cn.sub == 0) {                        // 0x20d0668
            if (s_cn.end == 2) {
                s_cn.sub = 2;
            } else {
                for (int i = 0; i < 3; i++) if (s_cn.c[i].cell != -1) s_cn.c[i].input = 8;
                s_result = 1;                       // 0x20b5540(1)
                s_cn.timer = 0x2d;
                s_cn.sub = 1;
            }
        } else if (s_cn.sub == 1) {                 // 0x20d0600: dark, then 45 updates
            if (s_cn.sub2 == 0) { if (s_cn.light == 0) s_cn.sub2 = 1; }
            else if (--s_cn.timer == 0) s_cn.state = 3;
        } else {                                    // 0x20d058c: the first candle's animation over, 20 updates
            if (s_cn.sub2 == 0) { if (s_cn.c[0].done == 1) { s_cn.timer = 0x14; s_cn.sub2 = 1; } }
            else if (--s_cn.timer == 0) s_cn.state = 3;
        }
    } else {
        return false;                               // 0x20d056c: closed
    }
    for (int i = 0; i < 3; i++) cn_candle(s_cn.c[i]);
    // 0x20cfef4: the wall's light follows the candles out (in the drawing, each frame)
    const int target = s_cn.outCount == 0 ? 0x20 : s_cn.outCount == 1 ? 0x18 : s_cn.outCount == 2 ? 0x10 : 0;
    if (s_cn.light < target) s_cn.light++;
    else if (s_cn.light > target) s_cn.light--;
    for (int i = 0; i < 3; i++) cn_anim_step(s_cn.c[i]);
    cn_draw();
    pz_cursor();
    return true;
}

// ===========================================================================
// Kind 0xD - the valve (0x20d2c74; PUZZLES.md)
// ===========================================================================
// A wheel turned by circling the stylus (anticlockwise, fast: a 24-degree
// step an update or more), which runs on and springs back when let go; two
// whole turns light a lamp, four lamps close it. The whole DS screen is 3D
// lit by a pulsing alarm light; here pictures (rebirth_valve.py: VLBG.RAW,
// VLSPR.RAW) drawn in that light. Port: while A holds the wheel the stick's
// direction puts the pointer on a circle round the hub (circling the stick is
// circling the stylus; the free pointer is too slow for it).
#define VL_HUB_X 158
#define VL_HUB_Y 86

static const unsigned short s_vlPulse[37] = {                                  // 0x2126550
    0x7bdf, 0x739f, 0x6b5f, 0x631f, 0x5adf, 0x529f, 0x4a5f, 0x421f, 0x39df, 0x319f, 0x295f, 0x295f,
    0x295f, 0x295f, 0x295f, 0x295f, 0x295f, 0x295f, 0x295f, 0x319f, 0x39df, 0x421f, 0x4a5f, 0x529f,
    0x5adf, 0x631f, 0x6b5f, 0x739f, 0x739f, 0x739f, 0x739f, 0x739f, 0x739f, 0x739f, 0x739f, 0x739f, 0x739f,
};

static struct {
    unsigned int touch, prev;   // block+0, +4: the stylus's angle now and last update
    unsigned int angle;         // +8: the wheel
    int input;                  // +0xd0
    int vel;                    // +0xd4
    int turns;                  // +0x1d
    int lamps;                  // +0x1c
    int state, sub, sub2, timer;
    int pulseOn, pulse, pulseHold;          // +0x24, +0xe2, +0xe3
    unsigned short light;                   // the alarm's colour now
    int steam, steamCount, steamWait;       // +0xe4, +0xe5, +0xe6
    int want, playing, repeat;              // +0xf0, +0xf2, +0xee: the turning click
} s_vl;

static bool vl_on_wheel(void)                       // 0x20d2468 (taken as within 100 px of the hub)
{
    const int dx = pz_tx() - VL_HUB_X, dy = pz_ty() - VL_HUB_Y;
    return dx * dx + dy * dy <= 100 * 100;
}

static unsigned int vl_touch_angle(void)
{
    return (unsigned int)pz_atan2((VL_HUB_X - pz_tx()) * 0x1000, (VL_HUB_Y - pz_ty()) * 0x1000) << 16;
}

static void vl_spin(int input)                      // 0x20d23f0
{
    int v = (int)0xfe666800;
    if (input >= 0) {
        v = (int)0xff258ccd;
        if (input != 0) v = s_vl.vel + (s_vl.vel >= 0x888800 ? 0xaec28 : 0x15d851);
    }
    if (input < v) v = input;
    if (v > 0x6666000) v = 0x6666000;
    s_vl.vel = v;
}

static void vl_lamps(void) { s_vl.lamps = s_vl.turns >> 1; if (s_vl.lamps > 4) s_vl.lamps = 4; }   // 0x20d2368

static void vl_open(void)                           // 0x20d2804
{
    memset(&s_vl, 0, sizeof(s_vl));
    s_vl.state = 1;
    s_vl.pulseOn = 1;
    s_vl.steamWait = 3;
    s_vl.light = s_vlPulse[0];
    pz_texture(PZ_SLOT_BG, "vlbg.raw", 256, 256);
    pz_texture(PZ_SLOT_SPR, "vlspr.raw", 256, 256);
    s_cursorU = 64;
    s_cursorV = 128;
    static const int sounds[] = { 0xd0, 0xd7, 0xd6, 0x76 };
    for (unsigned int i = 0; i < 4; i++) pz_sound_load(sounds[i]);
    s_cursorX = (VL_HUB_X + 50) << 8;
    s_cursorY = VL_HUB_Y << 8;
}

static void vl_click(int k)                         // 0x20d1f7c
{
    s_vl.want = k == 1 ? 0xd0 : k == 2 ? 0xd7 : 0;
}

static void vl_physics(void)                        // 0x20d21b8
{
    const unsigned int now = s_vl.angle >> 16;
    if (s_vl.vel < 1 && s_vl.turns == 0) {
        if (now == 0) return;
        if (now < 0x500) { s_vl.angle = 0; s_vl.prev = 0; return; }
    }
    const unsigned int was = s_vl.angle >> 16;
    s_vl.angle += (unsigned int)s_vl.vel;
    const unsigned int is = s_vl.angle >> 16;
    if (s_vl.vel >= 1) {                            // 0x20d2390: past 0xf000 going on
        if (is > 0xf000 && was < 0xf001) {
            s_vl.turns++;
            if (s_vl.turns != 0 && (s_vl.turns & 1) == 0) pz_sound(0xd6);
        }
        vl_lamps();
        vl_click(1);
    } else if (s_vl.vel < 0) {                      // 0x20d217c: back past it
        if (was > 0xefff && is < 0xf000) { s_vl.turns--; vl_lamps(); }
        vl_click(2);
    } else {
        vl_click(0);
    }
}

static void vl_sound(void)                          // 0x20d1ec8: the click, again every 13 / 11 updates
{
    const int rep = s_vl.want == 0xd0 ? 0xd : s_vl.want == 0xd7 ? 0xb : 0xff;
    if (s_vl.want == s_vl.playing) {
        if (s_vl.repeat == 0) {
            if (s_vl.playing != 0) { s_vl.repeat = rep; pz_sound(s_vl.playing); }
        } else {
            s_vl.repeat--;
        }
    } else {
        s_vl.repeat = rep;
        s_vl.playing = s_vl.want;
        if (s_vl.playing != 0) pz_sound(s_vl.playing);
    }
}

static void vl_draw(void)
{
    const float g = 0.19f + 0.81f * (float)((s_vl.light >> 5) & 31) / 30.0f;
    const float b = 0.19f + 0.81f * (float)((s_vl.light >> 10) & 31) / 30.0f;
    s_tintR = 1.0f; s_tintG = g > 1.0f ? 1.0f : g; s_tintB = b > 1.0f ? 1.0f : b;
    pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
    {
        // the gas along the floor (0x20d1fc0 gives its model the room's gas
        // light, Rebirth_GasLight): added over the screen in that light
        // alone - the alarm's pulse does not light it (rebirth_valve.py)
        extern unsigned short Rebirth_GasLight(void);
        const unsigned short gas = Rebirth_GasLight();
        const float pr = s_tintR, pg = s_tintG, pb = s_tintB;
        s_tintR = (float)(gas & 31) / 31.0f;
        s_tintG = (float)((gas >> 5) & 31) / 31.0f;
        s_tintB = (float)((gas >> 10) & 31) / 31.0f;
        s_pzAdd = true;
        pz_quad(PZ_SLOT_SPR, 0, 150, 256, 42, 0, 160, 256, 42, PZ_KEY_BG - 0x10);
        s_pzAdd = false;
        s_tintR = pr; s_tintG = pg; s_tintB = pb;
    }
    pz_turned(PZ_SLOT_SPR, 256, 256, 0, 0, 128, (float)VL_HUB_X, (float)VL_HUB_Y, (int)(s_vl.angle >> 16), PZ_KEY_GEM);
    pz_quad(PZ_SLOT_SPR, VL_HUB_X - 64, VL_HUB_Y - 64, 128, 128, 128, 0, 128, 128, PZ_KEY_HANDS);
    for (int k = 0; k < s_vl.lamps; k++)            // from the bottom socket up
        pz_quad(PZ_SLOT_SPR, 47 - 12, 129 - 12 - k * 32.67f, 24, 24, 0, 128, 24, 24, PZ_KEY_HUB);
    s_tintR = s_tintG = s_tintB = 1.0f;
}

static bool vl_frame(void)
{
    // the stick round the hub while A holds the wheel (port), else the pointer
    if (s_touch && vl_on_wheel() && (g_knifeStickX * g_knifeStickX + g_knifeStickY * g_knifeStickY) > 48 * 48) {
        const float a = atan2f((float)g_knifeStickY, (float)g_knifeStickX);
        s_cursorX = (int)((VL_HUB_X + 50.0f * cosf(a)) * 256.0f);
        s_cursorY = (int)((VL_HUB_Y + 50.0f * sinf(a)) * 256.0f);
        const int sx = g_knifeStickX, sy = g_knifeStickY;
        g_knifeStickX = g_knifeStickY = 0;          // the stick placed it: it does not also move it
        pz_pad(NULL, 0);
        g_knifeStickX = sx; g_knifeStickY = sy;
    } else {
        static const PzSpot spots[] = { { VL_HUB_X + 50, VL_HUB_Y } };
        pz_pad(spots, 1);
    }
    if (s_vl.state == 1) {                          // 0x20d260c
        extern void Rebirth_GasPuzzle(void);
        Rebirth_GasPuzzle();                        // 0x20d1fc0: the room's gas (RebirthPlayer.cpp)
        if ((short)g_playerEntity.health < 0) {     // 0x20d1fc0: the player died meanwhile
            s_vl.state = 3;
        } else if (s_vl.sub == 0) {                 // 0x20d2580: take hold
            vl_click(0);
            int in = -1;
            if (pz_tapped() && vl_on_wheel()) {
                s_vl.prev = vl_touch_angle();
                s_vl.sub = 1;
                in = 0;
            }
            s_vl.input = in;
            vl_spin(in);
        } else {                                    // 0x20d2490: holding
            int in = 0;
            bool skip = false;
            if (s_touch) {
                if (!vl_on_wheel()) { s_vl.sub = 0; skip = true; }
                else {
                    s_vl.touch = vl_touch_angle();
                    const int d = (int)(s_vl.touch - s_vl.prev);
                    if (d < 0) { s_vl.sub = 0; skip = true; }       // turned back: let go
                    else {
                        if ((unsigned int)(d + 0x1111000) >= 0x2222000u) in = d;
                        s_vl.prev = s_vl.touch;
                    }
                }
            } else {
                s_vl.sub = 0;
            }
            if (!skip) {
                s_vl.input = in;
                vl_spin(in);
            }
            if (!skip && s_vl.lamps == 4) {         // 0x20d234c
                s_vl.state = 2;
                s_vl.sub = 0;
                g_rebirthBank12[1] &= ~(0x80000000u >> (0x3e & 31));   // 0x20b3a00(bank C, 0x3e)
            }
        }
    } else if (s_vl.state == 2) {                   // 0x20d27d4
        if (s_vl.sub == 0) {                        // 0x20d274c: the lamps flash 45 updates
            if (s_vl.sub2 == 0) { s_vl.vel = 0; s_vl.input = 0; s_vl.timer = 0x2d; s_vl.sub2 = 1; }
            else {
                s_vl.lamps = (s_vl.timer & 1) ? 4 : 0;          // 0x20d2040
                if (--s_vl.timer == 0) { s_vl.sub = 1; s_vl.sub2 = 0; }
            }
        } else if (s_vl.sub == 1) {                 // 0x20d26dc: the alarm runs to its end
            if (s_vl.sub2 == 0) { pz_sound(0x76); s_vl.sub2 = 1; }
            else if (s_vl.pulseHold == s_vl.pulse) { s_vl.pulseOn = 0; s_vl.sub = 2; s_vl.sub2 = 0; }
        } else {                                    // 0x20d2664
            if (s_vl.sub2 == 0) {
                s_vl.sub2 = 1;
                s_vl.steam = 1;
                g_rebirthBank12[0] &= ~(0x80000000u >> 0xb);     // 0x20b3a00(bank C, 0xb)
            } else if (s_vl.steamCount > 0x27) {
                s_result = 1;                       // 0x20b5540(1)
                s_vl.state = 3;
            }
        }
    } else {
        return false;                               // 0x20d2654: closed
    }
    // the drawing's own update (0x20d2290)
    if (s_vl.pulseOn == 1) {                        // 0x20d210c
        s_vl.light = s_vlPulse[s_vl.pulse];
        s_vl.pulseHold = 0x24;
        if (++s_vl.pulse > 0x24) s_vl.pulse = 0;
    }
    if (s_vl.steam == 1 && --s_vl.steamWait == 0) { s_vl.steamCount++; s_vl.steamWait = 3; }   // 0x20d2084
    vl_physics();
    vl_sound();
    vl_draw();
    pz_cursor();
    return true;
}

// ===========================================================================
// Kind 0x13 - the sword in the door (0x20d510c; PUZZLES.md)
// ===========================================================================
// Rub the sword's grip up and down (more than 4 px an update, inside a
// circle that grows and drifts as it loosens) until it is loose (112 rubs),
// then pull it down sharply (more than 24 px in an update). The DS's door and
// sword are 3D; here the door and boxes of it cut from captures, the sword
// further out at each sixteen rubs (rebirth_sword.py: SWBG.RAW, SWSPR.RAW).
// Port: while A holds the grip the stick moves the pointer up to 24 px round
// where it took hold (rocking it rubs; a sharp flick down pulls).
#define SW_BOX_X 70
#define SW_BOX_Y 78

static struct {
    unsigned int count;         // +0x60
    short cx, cy, tilt, limit;  // +0x64, +0x66, +0x68, +0x6a
    unsigned char radius, stage, meter;     // +0x6c, +0x6d, +0x6e
    short prevX, prevY;         // +0x70, +0x72
    short pull;                 // 0x213ba90+0x70 while it comes out
    int sub, state, timer, closeTimer;
    bool grip;                  // port: A took hold here
    int gripX, gripY;
} s_sw;

static bool sw_in_circle(int x, int y)              // 0x20d4790
{
    const int dx = x - s_sw.cx, dy = y - s_sw.cy;
    return (unsigned int)(dx * dx + dy * dy) <= (unsigned int)s_sw.radius * s_sw.radius;
}

static void sw_open(void)                           // 0x20d4cb0
{
    memset(&s_sw, 0, sizeof(s_sw));
    s_sw.cx = 100;
    s_sw.cy = 0x68;
    s_sw.radius = 0x10;
    s_sw.prevX = s_sw.prevY = -1;
    s_sw.limit = 0x18;
    s_sw.state = 1;
    pz_texture(PZ_SLOT_BG, "swbg.raw", 256, 256);
    pz_texture_wide(PZ_SLOT_SPR, "swspr.raw");
    s_cursorU = 400;
    s_cursorV = 200;
    pz_sound_load(0xc6);
    pz_sound_load(199);
    s_cursorX = 100 << 8;
    s_cursorY = 0x68 << 8;
}

static void sw_touch(void)                          // 0x20d47cc
{
    const int tx = pz_tx(), ty = pz_ty();
    if (s_sw.prevX == -1) {
        if (!pz_tapped() && sw_in_circle(tx, ty)) { s_sw.prevX = (short)tx; s_sw.prevY = (short)ty; }
        return;
    }
    if (!s_touch) { s_sw.prevX = s_sw.prevY = -1; return; }
    if (s_sw.stage < 2) {
        if (sw_in_circle(s_sw.prevX, s_sw.prevY)) {
            const int dy = s_sw.prevY - ty, dx = s_sw.prevX - tx;
            if ((unsigned int)(dx * dx + dy * dy) > 0x10) {
                s_sw.count++;
                s_sw.tilt = (short)(s_sw.tilt + dy);
                if (dy < 1) {
                    if (-s_sw.tilt == s_sw.limit || -s_sw.limit < s_sw.tilt) s_sw.meter = (unsigned char)(s_sw.meter - dy);
                    else s_sw.tilt = (short)-s_sw.limit;
                } else {
                    if (s_sw.limit < s_sw.tilt) s_sw.tilt = s_sw.limit;
                    else s_sw.meter = (unsigned char)(s_sw.meter + dy);
                }
                s_sw.radius = (unsigned char)((s_sw.count >> 3) + 0x10);
                if (s_sw.meter > 0x10) {
                    if (s_sw.cx != 0x50) s_sw.cx--;
                    if (s_sw.cy != 0x90) s_sw.cy++;
                    s_sw.meter = 0;
                    pz_sound(0xc6);
                }
            }
        }
    } else {
        const int dy = ty - s_sw.prevY;
        if (dy > 0x18) {                            // pulled
            s_sw.stage = 3;
            s_sw.pull = (short)0xf400;
            pz_sound(199);
        }
        if (dy != 0) {
            s_sw.tilt = (short)(s_sw.tilt - dy);
            if (dy < 1) {
                if (s_sw.limit < s_sw.tilt) s_sw.tilt = s_sw.limit;
                else s_sw.meter = (unsigned char)(s_sw.meter - dy);
            } else {
                if (-s_sw.tilt == s_sw.limit || -s_sw.limit < s_sw.tilt) s_sw.meter = (unsigned char)(s_sw.meter + dy);
                else s_sw.tilt = (short)-s_sw.limit;
            }
            if (s_sw.meter > 0x10) { s_sw.meter = 0; pz_sound(0xc6); }
        }
    }
    s_sw.prevX = (short)tx;
    s_sw.prevY = (short)ty;
}

static void sw_draw(void)
{
    pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
    int k = (int)(s_sw.count / 16);
    if (k > 9) k = 9;
    const int cell = k * 2 + (s_sw.tilt < 0 ? 1 : 0);
    if (s_sw.sub >= 1) {                            // coming out: the door without it, the sword fading
        pz_quad(PZ_SLOT_SPR, SW_BOX_X, SW_BOX_Y, 56, 66, 112, 132, 56, 66, PZ_KEY_GEM);
        if (s_sw.sub == 1) {
            const float a = (float)(s_sw.pull + 0x4000) / (float)(0x4000 - 0xc00);
            pz_quad(PZ_SLOT_SPR, SW_BOX_X, SW_BOX_Y, 56, 66, 56 * (cell % 9), 66 * (cell / 9), 56, 66, PZ_KEY_HANDS,
                    a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a));
        }
    } else {
        pz_quad(PZ_SLOT_SPR, SW_BOX_X, SW_BOX_Y, 56, 66, 56 * (cell % 9), 66 * (cell / 9), 56, 66, PZ_KEY_HANDS);
    }
}

static bool sw_frame(void)
{
    // port: while A holds the grip the stick places the pointer round it
    if (s_touch && s_sw.grip) {
        s_cursorX = (s_sw.gripX + g_knifeStickX * 24 / 128) << 8;
        s_cursorY = (s_sw.gripY + g_knifeStickY * 24 / 128) << 8;
        const int sx = g_knifeStickX, sy = g_knifeStickY;
        g_knifeStickX = g_knifeStickY = 0;
        pz_pad(NULL, 0);
        g_knifeStickX = sx; g_knifeStickY = sy;
        if (!s_touch) s_sw.grip = false;
    } else {
        PzSpot spots[2] = { { s_sw.cx, s_sw.cy }, { 232, 176 } };
        pz_pad(spots, 2);
        if (pz_tapped() && sw_in_circle(pz_tx(), pz_ty())) {
            s_sw.grip = true;
            s_sw.gripX = pz_tx();
            s_sw.gripY = pz_ty();
        }
    }
    const unsigned int pressedB = g_knifePadButtons & PZ_B;
    if (s_sw.state == 1) {                          // 0x20d4c54
        if (s_sw.sub == 0) {                        // 0x20d4b04
            if (s_sw.stage < 3) {
                static const unsigned int need[3] = { 0x70, 0x10, 0 };    // 0x2126760
                s_sw.stage = 2;
                for (int i = 0; s_sw.count < need[i]; i++) s_sw.stage--;
                sw_touch();
            } else {
                s_sw.sub = 1;
            }
            if (s_sw.sub == 0 && ((pz_tapped() && pz_tx() >= 214 && pz_ty() >= 162) || (pressedB && !s_touch)))
                s_sw.state = 2;                     // the back arrow (button +0xbc): the result stays 0
        } else if (s_sw.sub == 1) {                 // 0x20d4aac: it comes out
            if (s_sw.pull <= -0x4000) { s_sw.timer = 0x3c; s_sw.sub = 2; }
            else { s_sw.tilt = (short)(s_sw.tilt - 0x200); s_sw.pull = (short)(s_sw.pull - 0x200); }
        } else {                                    // 0x20d4a6c
            const int t = s_sw.timer--;
            if (t == 0) { s_result = 1; s_sw.state = 2; }
        }
    } else {                                        // 0x20d5298: 20 updates, then close
        if (s_sw.closeTimer == 0) s_sw.closeTimer = 0x14;
        else if (--s_sw.closeTimer == 0) return false;
    }
    sw_draw();
    pz_cursor();
    return true;
}

// ===========================================================================
// Kind 1 - the number pad (0x20c4d34; PUZZLES.md)
// ===========================================================================
// Nine lamps over nine buttons: a button flips its lamp and the ones beside
// it (0x21257c0); all nine lit opens it. Pictures from captures
// (rebirth_pad.py: PDBG.RAW, PDSPR.RAW).
static const unsigned short s_pdFlip[9] = { 0x00b, 0x017, 0x026, 0x059, 0x0ba, 0x134, 0x0c8, 0x1d0, 0x1a0 };   // 0x21257c0
static const unsigned short s_pdStart[4] = { 0x100, 0x159, 0x13a, 0x135 };                                     // 0x2125764
static const unsigned char s_pdLamp[9][2] = { { 91, 2 }, { 120, 2 }, { 149, 2 }, { 91, 26 }, { 120, 26 }, { 149, 26 },
                                              { 91, 50 }, { 120, 50 }, { 149, 50 } };                         // 0x21257ac
static const unsigned char s_pdButton[9][2] = { { 70, 81 }, { 116, 81 }, { 162, 81 }, { 70, 120 }, { 116, 120 },
                                                { 162, 120 }, { 70, 159 }, { 116, 159 }, { 162, 159 } };      // 0x21257f0
static const unsigned char s_pdSpiral[9][2] = { { 0, 30 }, { 1, 25 }, { 2, 16 }, { 5, 8 }, { 8, 6 }, { 7, 4 }, { 6, 2 },
                                                { 3, 1 }, { 4, 0 } };                                         // 0x2125798

static struct {
    unsigned short lamps;       // +0x26
    int touched, held;          // +0x1e, +0x1f
    int count, spiral;          // +0x24, +0x25
    int sub, state, closeTimer;
} s_pd;

static void pd_open(void)                           // 0x20c4bac
{
    memset(&s_pd, 0, sizeof(s_pd));
    // the DS's own choice: the character, and bank 0 0x1e (0x20b39e4)
    const unsigned int* bank0 = (const unsigned int*)&g_ScenarioFlags;
    const int set = (bank0[0] & (0x80000000u >> 0x1e)) != 0;
    const int which = ((g_SelectedCharactedId & 1) ? 2 : 0) + (set ? 0 : 1);
    s_pd.lamps = s_pdStart[which];
    s_pd.state = 1;
    pz_texture(PZ_SLOT_BG, "pdbg.raw", 256, 256);
    pz_texture(PZ_SLOT_SPR, "pdspr.raw", 256, 128);
    s_cursorU = 200;
    s_cursorV = 96;
    pz_sound_load(0x69);
    pz_sound_load(0xd5);
    pz_sound_load(0x6a);
    s_cursorX = 132 << 8;
    s_cursorY = 136 << 8;
}

static int pd_button_at(int x, int y)               // 0x20133a8: the button touched
{
    for (int i = 0; i < 9; i++)
        if (x >= s_pdButton[i][0] && x < s_pdButton[i][0] + 32 && y >= s_pdButton[i][1] && y < s_pdButton[i][1] + 32) return i;
    return 9;
}

static void pd_draw(void)                           // 0x20c47e8
{
    pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
    for (int i = 0; i < 9; i++)
        if (s_pd.lamps & (1 << i)) pz_quad(PZ_SLOT_SPR, s_pdLamp[i][0], s_pdLamp[i][1], 16, 16, 0, 0, 16, 16, PZ_KEY_GEM);
    if (s_pd.held != 0 && s_pd.touched < 9)
        pz_quad(PZ_SLOT_SPR, s_pdButton[s_pd.touched][0], s_pdButton[s_pd.touched][1], 32, 32,
                32 * (s_pd.touched % 8), 32 + 32 * (s_pd.touched / 8), 32, 32, PZ_KEY_HANDS);
}

static bool pd_frame(void)
{
    PzSpot spots[10];
    for (int i = 0; i < 9; i++) { spots[i].x = (short)(s_pdButton[i][0] + 16); spots[i].y = (short)(s_pdButton[i][1] + 16); }
    spots[9].x = 232; spots[9].y = 176;
    const unsigned int pressed = g_knifePadButtons & ~s_padBefore;
    pz_pad(spots, 10);
    if (s_pd.state == 1) {                          // 0x20c49c4
        if (s_pd.sub == 0) {                        // 0x20c4938
            if ((pz_tapped() && pz_tx() >= 214 && pz_ty() >= 162) || (pressed & PZ_B)) {
                s_pd.state = 3;                     // the back arrow: the result stays 0
            } else if (pz_tapped()) {
                const int b = pd_button_at(pz_tx(), pz_ty());
                s_pd.touched = b;
                if (b < 9) {
                    s_pd.lamps ^= s_pdFlip[b];
                    s_pd.held = 10;
                    s_pd.sub = 1;
                    pz_sound(0x69);
                }
            }
        } else if (--s_pd.held == 0) {              // 0x20c48d0
            if (s_pd.lamps == 0x1ff) {
                s_pd.count = 0x1e;
                pz_sound(0xd5);
                s_pd.state = 2;
                s_pd.sub = 0;
            } else {
                s_pd.sub = 0;
            }
        }
    } else if (s_pd.state == 2) {                   // 0x20c4b7c
        if (s_pd.sub == 0) {                        // 0x20c4b2c: the lamps flash
            s_pd.count--;
            s_pd.lamps ^= 0xffff;
            if (s_pd.count == 0) { s_pd.lamps = 0x1ff; s_pd.count = 8; s_pd.sub = 1; }
        } else if (s_pd.sub == 1) {                 // 0x20c4ab8: then go out in a spiral
            if (--s_pd.count == 0) {
                const int k = s_pd.spiral++;
                s_pd.lamps &= (unsigned short)~(1 << s_pdSpiral[k][0]);    // 0x200e998
                s_pd.count = s_pdSpiral[k][1];
                if (s_pd.count == 0) s_pd.sub = 2;
            }
        } else {                                    // 0x20c4a5c
            s_pd.count++;
            if (s_pd.count == 0xf) pz_sound(0x6a);
            else if (s_pd.count == 0x1e) { s_result = 1; s_pd.state = 3; }
        }
    } else {                                        // 0x20c49f4: 20 updates, then close
        if (s_pd.closeTimer == 0) s_pd.closeTimer = 0x14;
        else if (--s_pd.closeTimer == 0) return false;
    }
    pd_draw();
    pz_cursor();
    return true;
}

// ===========================================================================
// Kind 4 - the number lock (0x20cad8c; PUZZLES.md)
// ===========================================================================
// Nine windows in three groups take the numbers 1-9, each once; six sums
// light when they hold (15 across the ends and in each group, 8 and 3
// across the joins). Pictures from captures (rebirth_lock.py: NLBG.RAW,
// NLSPR.RAW). The DS's d-pad left/right move the window being set
// (its pad bits 1 and 0, 0x211db1c), as here.
static const unsigned char s_nlCell[9] = { 13, 37, 61, 97, 121, 145, 181, 205, 229 };                 // 0x2125c44
static const unsigned char s_nlSolution[9] = { 8, 4, 3, 5, 9, 1, 2, 6, 7 };                          // 0x2125c50
static const unsigned char s_nlSumAt[6][2] = { { 118, 9 }, { 34, 93 }, { 118, 93 }, { 202, 93 }, { 80, 21 }, { 163, 21 } };   // 0x2125c6c
static const unsigned char s_nlSum[6][4] = { { 0, 8, 9, 15 }, { 0, 1, 2, 15 }, { 3, 4, 5, 15 }, { 6, 7, 8, 15 },
                                             { 2, 3, 9, 8 }, { 5, 6, 9, 3 } };                        // 0x2125c94
static const unsigned char s_nlButton[11][2] = { { 11, 118 }, { 37, 118 }, { 63, 118 }, { 89, 118 }, { 115, 118 },
                                                 { 141, 118 }, { 167, 118 }, { 193, 118 }, { 219, 118 },
                                                 { 93, 158 }, { 139, 158 } };                       // 0x2125ccc, 24x24
#define NL_EMPTY 0x80

static struct {
    unsigned char colour;       // +0: 1 green, 2 red (solved)
    unsigned char window;       // +1: the window being set (NL_EMPTY none)
    unsigned char cell[10];     // +2: the numbers (NL_EMPTY none); [9] is +0xb, always 0
    unsigned char lit[6];       // +0xc
    unsigned char look[11][2];  // +0x12: 0 up, 1 pressed (counted), 2 down (its number is in)
    signed char last, repeat, touched;  // +0x29, +0x2a, +0x2b
    int number;                 // 0x213b890+0x1e
    bool back;                  // +0x1f
    int state, sub, count;      // +0x20, +0x21, +0x26
} s_nl;

static void nl_open(void)                           // 0x20cac34
{
    memset(&s_nl, 0, sizeof(s_nl));
    for (int i = 0; i < 9; i++) s_nl.cell[i] = NL_EMPTY;
    s_nl.window = 0;
    s_nl.colour = 1;
    s_nl.last = s_nl.touched = -1;
    if (g_SelectedCharactedId & 1) {                // Jill: the middle 9 is in already
        s_nl.cell[4] = 9;
        s_nl.look[8][0] = 2;
    }
    s_nl.state = 1;
    pz_texture(PZ_SLOT_BG, "nlbg.raw", 256, 256);
    pz_texture(PZ_SLOT_SPR, "nlspr.raw", 256, 256);
    s_cursorU = 200;
    s_cursorV = 200;
    s_padOwn = PZ_LEFT | PZ_RIGHT;
    pz_sound_load(0xb1);
    pz_sound_load(0xb2);
    pz_sound_load(0xd8);
    pz_sound_load(0xd6);
    pz_sound_load(0x76);
    s_cursorX = 0x94 << 8;                          // 0x20c36b8(0x94, 0xac)
    s_cursorY = 0xac << 8;
}

static int nl_button_at(int x, int y)               // 0x20133c0: the button under the stylus
{
    for (int i = 0; i < 11; i++)
        if (x >= s_nlButton[i][0] && x < s_nlButton[i][0] + 24 && y >= s_nlButton[i][1] && y < s_nlButton[i][1] + 24) return i;
    return -1;
}

// What was pressed this update (0x20ca83c): d-pad left 9, right 10, else the
// button touched (a new touch, or the same one held); held, it repeats after
// 8 updates, then every 4.
static int nl_input(void)
{
    const unsigned int pad = g_knifePadButtons;
    int id;
    if (pad & PZ_LEFT) id = 9;
    else if (pad & PZ_RIGHT) id = 10;
    else {
        id = s_touch ? nl_button_at(pz_tx(), pz_ty()) : -1;
        if (s_nl.touched != id && !pz_tapped()) id = -1;
        s_nl.touched = (signed char)id;
    }
    const int before = s_nl.last;
    s_nl.last = (signed char)id;
    if (id == before) {
        if (--s_nl.repeat == 0) s_nl.repeat = 4;
        else id = -1;
    } else {
        s_nl.repeat = 8;
    }
    return id;
}

static void nl_look(int i, bool down)               // 0x20ca9cc
{
    if (down) {
        const int other = i == 9 ? 10 : (i == 10 ? 9 : i);
        s_nl.look[other][0] = 0;
        s_nl.look[i][1] = 0;
        s_nl.look[i][0] = 1;
    } else {
        s_nl.look[i][0] = 0;
    }
}

static int nl_next(int dir, int at)                 // 0x20ca464
{
    if (at == 0 && dir == -1) return 8;
    if (at == 8 && dir == 1) return 0;
    return (at + dir) & 0xff;
}

static int nl_find(int n)                           // 0x20ca49c: the window holding n
{
    int at = s_nl.window;
    for (;;) {
        at = nl_next(1, at);
        if (s_nl.cell[at] == n) return at;
        if (at == s_nl.window) return -1;
    }
}

static void nl_place(void)                          // 0x20ca930
{
    pz_sound(0xb2);
    const int n = s_nl.number + 1, at = s_nl.window;
    const int was = nl_find(n);
    const int old = s_nl.cell[at];
    if (old != NL_EMPTY) nl_look(old - 1, false);
    if (was != -1) s_nl.cell[was] = NL_EMPTY;
    s_nl.cell[at] = (unsigned char)n;
    nl_look(s_nl.number, true);
}

static void nl_sums(void)                           // 0x20ca720
{
    for (int k = 0; k < 6; k++) {
        const unsigned char before = s_nl.lit[k];
        s_nl.lit[k] = s_nlSum[k][3] == s_nl.cell[s_nlSum[k][0]] + s_nl.cell[s_nlSum[k][1]] + s_nl.cell[s_nlSum[k][2]];
        if (s_nl.lit[k] == 1 && before != 1) pz_sound(0xd8);
    }
}

static bool nl_solved(void)                         // 0x20ca7d4
{
    for (int i = 0; i < 9; i++)
        if (s_nlSolution[i] != s_nl.cell[i]) return false;
    s_result = 1;                                   // 0x20b5540(1)
    pz_sound(0xd6);
    return true;
}

static void nl_draw(void)                           // 0x20ca508
{
    pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
    for (int i = 0; i < 9; i++)
        if (s_nl.cell[i] != NL_EMPTY)
            pz_quad(PZ_SLOT_SPR, s_nlCell[i], 47, 16, 24, 16 * (s_nl.cell[i] - 1), s_nl.colour == 2 ? 24 : 0, 16, 24, PZ_KEY_GEM);
    for (int i = 0; i < 11; i++) {
        bool down = s_nl.look[i][0] == 2;
        if (s_nl.look[i][0] == 1) {
            if (s_nl.look[i][1]++ > 7) s_nl.look[i][0] = i < 9 ? 2 : 0;
            down = true;
        }
        if (down)
            pz_quad(PZ_SLOT_SPR, s_nlButton[i][0], s_nlButton[i][1], 24, 25, i < 9 ? 24 * i : 24 * (i - 9), i < 9 ? 96 : 128,
                    24, 25, PZ_KEY_GEM);
    }
    if (s_nl.window != NL_EMPTY)
        pz_quad(PZ_SLOT_SPR, s_nlCell[s_nl.window] - 8, 40, 32, 40, 0, 48, 32, 40, PZ_KEY_HANDS);
    for (int k = 0; k < 6; k++)
        if (s_nl.lit[k]) pz_quad(PZ_SLOT_SPR, s_nlSumAt[k][0], s_nlSumAt[k][1], 24, 16, 32 + 24 * k, 48, 24, 16, PZ_KEY_GEM);
}

static bool nl_frame(void)
{
    PzSpot spots[12];
    for (int i = 0; i < 11; i++) { spots[i].x = (short)(s_nlButton[i][0] + 12); spots[i].y = (short)(s_nlButton[i][1] + 12); }
    spots[11].x = 232; spots[11].y = 176;
    const unsigned int pressed = g_knifePadButtons & ~s_padBefore;
    pz_pad(spots, 12);
    if (s_nl.state == 1) {                          // 0x20caa5c
        if ((pz_tapped() && pz_tx() >= 214 && pz_ty() >= 162) || (pressed & PZ_B)) {
            s_nl.back = true;                       // the back arrow (button +0x44): the result stays 0
            s_nl.state = 3;
        } else {
            const int id = nl_input();
            if (id != -1) {
                nl_look(id, true);
                if (id > 8) {                       // 0x20ca8f8: the next window that way
                    pz_sound(0xb1);
                    s_nl.window = (unsigned char)nl_next(id == 9 ? -1 : 1, s_nl.window);
                } else {
                    s_nl.number = id;
                    nl_place();
                    nl_sums();
                    if (nl_solved()) s_nl.state = 2;
                }
            }
        }
    } else if (s_nl.state == 2) {                   // 0x20cab60: the answer blinks red
        if (s_nl.sub == 0) {
            s_nl.count = 0x28;
            s_nl.colour = 2;
            s_nl.window = NL_EMPTY;
            s_nl.sub = 1;
        }
        if (--s_nl.count == 0) {
            pz_sound(0x76);
            s_nl.state = 3;
        }
        for (int i = 0; i < 9; i++) s_nl.cell[i] = (s_nl.count % 2 == 0) ? NL_EMPTY : s_nlSolution[i];
    } else {
        return false;                               // 0x20cab28: closes
    }
    nl_draw();
    pz_cursor();
    return true;
}

// ===========================================================================
// Kind 5 - five switches (0x20cb564; PUZZLES.md)
// ===========================================================================
// Five presses to turn all five switches on; a press turns its switch on,
// then knocks off the ones its row of 0x2125d38 leaves out (per character).
// Out of presses: the lamps flash and it starts again. Pictures from
// captures (rebirth_switches.py: FSBG.RAW, FSSPR.RAW).
static const unsigned char s_fsLamp[5] = { 0x1a, 0x47, 0x74, 0xa1, 0xce };       // 0x2125d00, y 0x2c
static const unsigned char s_fsSwitch[5] = { 0x1b, 0x48, 0x75, 0xa2, 0xcf };     // 0x2125d4c, y 0x59, 24x40
static const unsigned char s_fsKeep[2][5] = { { 0x1b, 0x07, 0x1f, 0x1e, 0x17 },   // 0x2125d38: Chris
                                              { 0x0f, 0x1f, 0x1e, 0x1b, 0x1d } }; // Jill

static struct {
    signed char lamp[5];        // block +0..+4: a lamp's flash
    signed char wait;           // block +5: out of presses
    int touched;                // block +6
    unsigned char before, timer, on, blink;    // +0x1c, +0x1d, +0x1e, +0x1f
    int state, sub, step;       // +0x20, +0x21, +0x22
    int left;                   // +0x24: presses left
} s_fs;

static void fs_open(void)                           // 0x20cb450
{
    memset(&s_fs, 0, sizeof(s_fs));
    s_fs.left = 5;
    s_fs.state = 1;
    s_fs.sub = 1;                                   // sub 0 (0x20cb2a8) only waits for the fade in
    pz_texture(PZ_SLOT_BG, "fsbg.raw", 256, 256);
    pz_texture(PZ_SLOT_SPR, "fsspr.raw", 256, 128);
    s_cursorU = 200;
    s_cursorV = 96;
    pz_sound_load(0xd4);
    pz_sound_load(0x7a);
    pz_sound_load(0xb3);
    pz_sound_load(0xd5);
    s_cursorX = 0x97 << 8;                          // 0x20c36b8(0x97, 0xad)
    s_cursorY = 0xad << 8;
    pz_say(s_sayFs, 4);                             // 0x2092dd4(0xe)
}

static void fs_draw(void)                           // 0x20cadbc
{
    pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
    for (int i = 0; i < 5; i++) {
        const bool lit = s_fs.lamp[i] != 0;
        if (lit && !(s_fs.left == 0 && s_fs.state == 2)) s_fs.lamp[i]--;
        if (lit) pz_quad(PZ_SLOT_SPR, s_fsLamp[i], 44, 24, 24, 24 * i, 24, 24, 24, PZ_KEY_GEM);
    }
    for (int i = 0; i < 5; i++)
        if (s_fs.on & (1 << i)) pz_quad(PZ_SLOT_SPR, s_fsSwitch[i], 88, 24, 44, 24 * i, 48, 24, 44, PZ_KEY_GEM);
    const bool red = s_fs.on != 0x1f && s_fs.left == 0 && s_fs.wait < 1;
    pz_quad(PZ_SLOT_SPR, 121, 8, 16, 24, red ? 96 : 16 * s_fs.left, 0, 16, 24, PZ_KEY_GEM);
}

static bool fs_frame(void)
{
    PzSpot spots[6];
    for (int i = 0; i < 5; i++) { spots[i].x = (short)(s_fsSwitch[i] + 12); spots[i].y = 0x59 + 20; }
    spots[5].x = 232; spots[5].y = 176;
    const unsigned int pressed = g_knifePadButtons & ~s_padBefore;
    pz_pad(spots, 6);
    if (pz_saying()) { fs_draw(); return true; }    // the instructions (0x20cb450: message 0x0e)
    if (s_fs.state == 1 && s_fs.sub == 1) {         // 0x20cb170
        if ((pz_tapped() && pz_tx() >= 214 && pz_ty() >= 162) || (pressed & PZ_B)) {
            s_fs.state = 3;                         // the back arrow (button +0x20): the result stays 0
        } else if (s_fs.left == 0) {                // out of presses
            if (--s_fs.wait == 0) {
                for (int i = 0; i < 5; i++) s_fs.lamp[i] = 0x14;
                pz_sound(0xb3);
            } else if (s_fs.wait < 1 && s_fs.lamp[0] == 0) {
                s_fs.on = 0;
                s_fs.left = 5;
                pz_sound(0x7a);
            }
        } else {
            s_fs.touched = 0xff;                    // 0x20133a8: the switch touched
            if (pz_tapped())
                for (int i = 0; i < 5; i++)
                    if (pz_tx() >= s_fsSwitch[i] && pz_tx() < s_fsSwitch[i] + 24 && pz_ty() >= 0x59 && pz_ty() < 0x59 + 40)
                        s_fs.touched = i;
            if (s_fs.touched < 5 && (s_fs.on & (1 << s_fs.touched)) == 0) {
                pz_sound(0xd4);
                s_fs.sub = 2;
                s_fs.step = 0;
            }
        }
    } else if (s_fs.state == 1 && s_fs.sub == 2) {  // 0x20cafb8
        const int sw = s_fs.touched;
        const unsigned char keep = s_fsKeep[g_SelectedCharactedId & 1][sw];
        bool check = true;
        if (s_fs.step == 0) {
            if (--s_fs.left == 0) s_fs.wait = 0x1e;
            s_fs.timer = 0xf;
            s_fs.step = 1;
            s_fs.before = s_fs.on;
            s_fs.on |= (unsigned char)(1 << sw);
            check = false;
        } else if (s_fs.step == 1) {
            if (--s_fs.timer != 0) {
                check = false;
            } else {
                s_fs.on &= keep;
                const unsigned char off = s_fs.before & (s_fs.before ^ s_fs.on);
                for (int u = 0; u < 5; u++) {
                    s_fs.lamp[u] = 0;
                    if (off & (1 << u)) { s_fs.lamp[u] = 10; pz_sound(0x7a); }
                    if ((keep & (1 << u)) == 0) s_fs.lamp[u] = 10;
                }
                if (s_fs.on == 0x1f) {
                    pz_sound(0xd5);
                    s_fs.state = 2;
                    s_fs.sub = s_fs.step = 0;
                    check = false;
                } else {
                    s_fs.step = 2;
                }
            }
        }
        if (check) {                                // step 2: the lamps done, the next press
            bool dark = true;
            for (int u = 0; u < 5; u++) if (s_fs.lamp[u] != 0) dark = false;
            if (dark) { s_fs.sub = 1; s_fs.step = 0; }
        }
    } else if (s_fs.state == 2) {                   // 0x20cb350: the lamps blink
        bool blink = true;
        if (s_fs.step == 0) { s_fs.blink = 10; s_fs.step = 1; }
        if (s_fs.step == 1) {
            if (--s_fs.blink == 0) { s_fs.blink = 10; s_fs.step = 2; }
        } else if (s_fs.step == 2) {
            if (--s_fs.blink == 0) { s_fs.blink = 10; s_fs.step = 3; }
            blink = false;
        } else {
            if (--s_fs.blink == 0) { s_result = 1; s_fs.state = 3; }
        }
        if (blink)                                  // 0x20cb2fc
            for (int u = 0; u < 5; u++) s_fs.lamp[u] = (s_fs.blink % 2 == 0) ? 1 : 0;
    } else if (s_fs.state == 3) {
        return false;                               // 0x20d5298: closes
    }
    fs_draw();
    pz_cursor();
    return true;
}

// ===========================================================================
// Kind 0xA - the knife game on the grave (0x20cfec4; PUZZLES.md)
// ===========================================================================
// Six rounds: round r lights r + 1 of the six holes round the hand; stab
// them all before the time runs out. A miss or the time starts again from
// round 0; the hand itself hurts (4). The hand and the knife are 3D on the
// DS; here pictures from captures (rebirth_grave.py: GVBG/GVSPR/GVHND.RAW),
// the knife moved along the DS's path (an approximation of its 3D look).
static const unsigned char s_gvHole[6][2] = { { 64, 128 }, { 73, 67 }, { 106, 38 }, { 150, 37 }, { 180, 83 }, { 189, 140 } };   // 0x2126238
static const unsigned short s_gvWait[6] = { 240, 240, 210, 180, 150, 90 };                                                  // 0x21261a4
static const unsigned char s_gvBar[6] = { 70, 61, 52, 43, 34, 25 };                                                        // 0x2126194
#define GV_TIP_X 30                 // the knife's tip in its picture (rebirth_grave.py)
#define GV_TIP_Y 75

static struct {
    unsigned char hole[6];          // block +3 per hole: 0 stabbed, 1 lit, 2 out
    short touchX[8], touchY[8];     // +0xf8: where each stab goes
    int round;                      // +0x11b
    int stabs, fail, knifeDone, knifePhase;     // +0x11c, +0x11d, +0x11e, +0x11f
    int knifeY, knifeSpeed;         // 0x213b890+0x264 (DS units, 2 px each), +0x14c
    int timer;                      // 0x213b890+0x26
    int state, sub;                 // +0x20, +0x21
    int handFrame;
    int askPage, askNo;             // the question: its page (0, 1), "No" chosen
} s_gv;

// The DS's question (room 70C's message 0x1d, both characters): a page, then
// "Touch the gravestone?" with Yes / No, drawn with the game's font where
// the PC's own message box puts its text and its Yes/No row (0x004557b0).
static constexpr auto s_gvAsk0 = STR("Touch the grave, take up");
static constexpr auto s_gvAsk1 = STR("the sword, and be brave!");
static constexpr auto s_gvAsk2 = STR("Touch the gravestone?");
static constexpr auto s_gvYesNo = STR("Yes  No");
static constexpr auto s_gvCursor = STR("\x02");

static int s_gvHandShown = -1;                      // the hand picture loaded

static void gv_open(void)                           // 0x20cfafc
{
    memset(&s_gv, 0, sizeof(s_gv));
    for (int i = 0; i < 6; i++) s_gv.hole[i] = 2;
    s_gv.state = 1;                                 // 0x20cf9e8: the grave, and the DS's question (message 0x1d):
    s_gv.sub = 0;                                   // A on Yes yes, on No / B / the back arrow no
    pz_texture(PZ_SLOT_BG, "gvgrv.raw", 256, 256);
    s_gvHandShown = -1;
    pz_texture(PZ_SLOT_SPR, "gvspr.raw", 256, 256);
    s_cursorU = 200;
    s_cursorV = 200;
    pz_sound_load(0xb4);
    pz_sound_load(0xb5);
    pz_sound_load(0xb6);
    pz_sound_load(0xd3);
    pz_sound_load((g_SelectedCharactedId & 1) ? 0xc4 : 0xc5);     // 0x2126200 + 0x16, at the hand (0x20cf910)
    s_cursorX = 0xae << 8;                          // 0x20c36b8(0xae, 4 / 6)
    s_cursorY = ((g_SelectedCharactedId & 1) ? 6 : 4) << 8;
}

static void gv_knife(void)                          // 0x20cefd0
{
    if (s_gv.knifeDone == s_gv.stabs) { s_gv.knifePhase = 0; return; }
    if (s_gv.knifePhase == 0) { s_gv.knifePhase = 1; s_gv.knifeSpeed = 4; }
    const int k = s_gv.knifeDone & 7;
    const int bottom = s_gv.touchY[k] / 2 - 0x30, top = (s_gv.touchY[k] - 0x50) / 2 - 0x30;
    switch (s_gv.knifePhase) {
    case 1:                                         // over the spot
        s_gv.knifeY = top;
        s_gv.knifePhase = 2;
        break;
    case 2:                                         // down
        s_gv.knifeY += s_gv.knifeSpeed;
        if (s_gv.knifeY > bottom) { s_gv.knifeY = bottom; s_gv.knifePhase = 3; }
        else if ((s_gv.knifeSpeed += 4) > 0x30) s_gv.knifeSpeed = 0x30;
        break;
    case 3:                                         // up again
        s_gv.knifeY -= s_gv.knifeSpeed;
        if (s_gv.knifeY < top) { s_gv.knifeY = top; s_gv.knifeDone++; s_gv.knifePhase = 0; }
        else s_gv.knifeSpeed += 4;
        break;
    }
}

static int gv_spot(int x, int y)                    // 0x20133d8 over 0x2126238: -1 none, 0-5 a hole, 6 the hand
{
    for (int i = 0; i < 6; i++) {
        const int dx = x - s_gvHole[i][0], dy = y - s_gvHole[i][1];
        if (dx >= -14 && dx <= 14 && dy >= -14 && dy <= 14) return i;
    }
    if (x >= 128 - 40 && x <= 128 + 40 && y >= 168 - 40 && y <= 168 + 40) return 6;
    return -1;
}

static void gv_draw(void)                           // 0x20cee90
{
    pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
    if (s_gv.sub == 3) {                            // the knife in the hand
        const int f = s_gv.handFrame < 3 ? 0 : s_gv.handFrame < 7 ? 1 : s_gv.handFrame < 11 ? 2 : 3;
        if (s_gvHandShown != f) {                   // one picture at a time (video memory is short)
            char name[16];
            sprintf(name, "gvhn%d.raw", f);
            pz_texture(PZ_SLOT_ART, name, 256, 256);
            s_gvHandShown = f;
        }
        pz_quad(PZ_SLOT_ART, 40, 0, 176, 176, 0, 0, 176, 176, PZ_KEY_GEM);
    }
    for (int i = 0; i < 6; i++) {
        if (s_gv.hole[i] == 1) pz_quad(PZ_SLOT_SPR, s_gvHole[i][0] - 10, s_gvHole[i][1] - 10, 20, 20, 20 * i, 0, 20, 20, PZ_KEY_GEM);
        else if (s_gv.hole[i] == 0) pz_quad(PZ_SLOT_SPR, s_gvHole[i][0] - 10, s_gvHole[i][1] - 10, 20, 20, 20 * i, 20, 20, 20, PZ_KEY_GEM);
    }
    for (int i = 0; i < s_gv.round && i < 6; i++) pz_quad(PZ_SLOT_SPR, 16, s_gvBar[i], 8, 8, 0, 64, 8, 8, PZ_KEY_GEM);
    if (s_gv.knifePhase >= 2) {
        const int k = s_gv.knifeDone & 7;
        const int tipY = s_gv.touchY[k] + 2 * (s_gv.knifeY - (s_gv.touchY[k] / 2 - 0x30));
        pz_quad(PZ_SLOT_SPR, s_gv.touchX[k] - GV_TIP_X, tipY - GV_TIP_Y, 64, 96, 128, 64, 64, 96, PZ_KEY_HANDS);
    } else if (s_gv.sub != 3) {
        pz_quad(PZ_SLOT_SPR, 229, 0, 18, 28, 200, 160, 18, 28, PZ_KEY_HANDS);   // resting
    }
}

static bool gv_frame(void)
{
    PzSpot spots[8];
    for (int i = 0; i < 6; i++) { spots[i].x = s_gvHole[i][0]; spots[i].y = s_gvHole[i][1]; }
    spots[6].x = 232; spots[6].y = 176;
    spots[7].x = 128; spots[7].y = 168;
    const unsigned int pressed = g_knifePadButtons & ~s_padBefore;
    s_padOwn = s_gv.state == 1 ? (PZ_LEFT | PZ_RIGHT) : 0;    // Yes / No on the question
    // Ours, not the DS's (the owner's choice, 19 Nov 2026): while a round is
    // on, the d-pad jumps the knife straight to a lit hole - the nearest lit
    // one that way, else the nearest lit one - as a stylus reaches any hole
    // at once and the last rounds give 3 seconds for six.
    const bool gvHelp = s_gv.state == 2 && s_gv.sub == 1;
    if (gvHelp) s_padOwn = PZ_UP | PZ_DOWN | PZ_LEFT | PZ_RIGHT;
    pz_pad(spots, 8);
    if (gvHelp && (pressed & (PZ_UP | PZ_DOWN | PZ_LEFT | PZ_RIGHT)) != 0) {
        const int cx = pz_tx(), cy = pz_ty();
        int best = -1, bestScore = 0, near = -1, nearScore = 0;
        for (int i = 0; i < 6; i++) {
            if (s_gv.hole[i] != 1) continue;
            const int dx = s_gvHole[i][0] - cx, dy = s_gvHole[i][1] - cy;
            const int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
            if (adx + ady <= 4) continue;                   // the hole it is on
            if (near < 0 || adx + ady < nearScore) { near = i; nearScore = adx + ady; }
            int along = 0, across = 0;
            if (pressed & PZ_RIGHT) { along = dx;  across = ady; }
            if (pressed & PZ_LEFT)  { along = -dx; across = ady; }
            if (pressed & PZ_DOWN)  { along = dy;  across = adx; }
            if (pressed & PZ_UP)    { along = -dy; across = adx; }
            if (along <= 4) continue;
            const int score = along + 2 * across;
            if (best < 0 || score < bestScore) { best = i; bestScore = score; }
        }
        if (best < 0) best = near;
        if (best >= 0) {
            s_cursorX = s_gvHole[best][0] << 8;
            s_cursorY = s_gvHole[best][1] << 8;
        }
    }
    const bool back = (pz_tapped() && pz_tx() >= 214 && pz_ty() >= 162) || (pressed & PZ_B);
    if (s_gv.state == 1) {                          // the question
        if (back) return false;
        if (s_gv.askPage == 1 && (pressed & PZ_LEFT)) s_gv.askNo = 0;
        if (s_gv.askPage == 1 && (pressed & PZ_RIGHT)) s_gv.askNo = 1;
        if (pz_tapped() && s_gv.askPage == 0) {     // the next page
            s_gv.askPage = 1;
        } else if (pz_tapped() && s_gv.askNo) {     // no: 0x20cf9e8 closes
            return false;
        } else if (pz_tapped()) {                   // yes: 0x20cf910, the hand
            pz_texture(PZ_SLOT_BG, "gvbg.raw", 256, 256);
            pz_sound((g_SelectedCharactedId & 1) ? 0xc4 : 0xc5);
            s_gv.state = 2;
        }
        pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
        if (s_gv.state == 1 && s_gv.askPage == 0) {
            PrintFormattedText(0x30, 0xb4, 0, s_gvAsk0);
            PrintFormattedText(0x30, 0xc4, 0, s_gvAsk1);
        } else if (s_gv.state == 1) {
            PrintFormattedText(0x30, 0xb4, 0, s_gvAsk2);
            PrintFormattedText(0xd8, 0xc4, 0, s_gvYesNo);
            PrintFormattedText(s_gv.askNo ? 0xf8 : 0xd0, 0xc4, 0, s_gvCursor);
        }
        pz_cursor();
        return true;
    }
    if (s_gv.state == 2) {
        switch (s_gv.sub) {
        case 0: {                                   // 0x20cf700: a round
            if (back) { s_gv.state = 3; break; }
            s_gv.timer = s_gvWait[s_gv.round];
            s_gv.stabs = s_gv.fail = s_gv.knifeDone = 0;
            for (int i = 0; i < 6; i++) s_gv.hole[i] = 2;
            for (int n = 0; n <= s_gv.round; n++) {
                int h;
                do h = rand() % 6; while (s_gv.hole[h] == 1);
                s_gv.hole[h] = 1;
            }
            s_gv.sub = 1;
            pz_sound(0xb4);
            break;
        }
        case 1:                                     // 0x20cf4d0: stab them
            gv_knife();
            if (back) { s_gv.state = 3; break; }
            if (s_gv.timer-- == 0) { s_gv.sub = 2; s_gv.fail = 1; }
            if (pz_tapped()) {
                const int k = s_gv.stabs & 7;
                s_gv.touchX[k] = (short)pz_tx();
                s_gv.touchY[k] = (short)pz_ty();
                const int spot = gv_spot(pz_tx(), pz_ty());
                if (spot == 6) {                    // the hand
                    s_gv.sub = 3;
                    s_gv.fail = 1;
                    s_gv.stabs++;
                    s_gv.handFrame = 0;
                    pz_sound(0xb5);
                    g_playerEntity.health -= 4;     // 0x20ad71c(0xff, 4)
                    break;
                }
                if (spot < 0 || s_gv.hole[spot] != 1) {
                    s_gv.sub = 2;
                    s_gv.fail = 1;
                } else {
                    s_gv.hole[spot] = 0;
                    s_gv.touchX[k] = s_gvHole[spot][0];
                    s_gv.touchY[k] = s_gvHole[spot][1];
                }
                s_gv.stabs++;
                pz_sound(s_gv.fail ? 0xd3 : 0xb6);
            }
            if (s_gv.round < s_gv.stabs) s_gv.sub = 2;
            break;
        case 2:                                     // 0x20cf438: the knife back, then the next round
            if (s_gv.knifeDone != s_gv.stabs) { gv_knife(); break; }
            if (!s_gv.fail) {
                if (++s_gv.round > 5) {
                    s_result = 1;                   // 0x20b5540(1)
                    s_gv.timer = 0x1e;
                    s_gv.sub = 4;
                    break;
                }
            } else {
                s_gv.round = 0;
            }
            s_gv.sub = 0;
            break;
        case 3:                                     // 0x20cf28c: the knife in the hand
            if (g_playerEntity.health < 0) { s_gv.state = 3; break; }
            if (++s_gv.handFrame >= 14) {           // the hand's flinch: 0xe000 at 0x1000 an update
                s_gv.knifeDone = s_gv.stabs;
                s_gv.knifePhase = 0;
                s_gv.sub = 2;
                s_gv.fail = 1;
            }
            break;
        case 4:                                     // 0x20cf1d4: solved, the holes blink
            if (s_gv.timer-- == 0) {
                for (int i = 0; i < 6; i++) s_gv.hole[i] = 0;
                s_gv.state = 3;
                break;
            }
            for (int i = 0; i < 6; i++) s_gv.hole[i] = (s_gv.timer & 1) == 0 ? 2 : 0;
            if (s_gv.timer == 10 || s_gv.timer == 15) pz_sound(0xb4);
            break;
        }
    } else {
        return false;                               // 0x20cfa88: closes
    }
    gv_draw();
    pz_cursor();
    return true;
}

// ===========================================================================
// Kind 0xF - the gramophone (0x20d4550; PUZZLES.md)
// ===========================================================================
// Turn the record by hand at the right speed: its song plays (faster or
// slower with the turning) and the gauge rises; when a part of the song
// ends with the gauge at 800 or more it is solved, else back to the start.
// The DS's record is 3D; here its label turns (rebirth_record.py) over the
// picture, squashed as the DS's view of it.
#define RC_NONE 5
static struct {
    unsigned short last;           // +0x20: the angle grabbed at
    unsigned short progress;       // +0x22: the song so far, 0..0x100
    unsigned short angle;          // +0x24: the record's
    int total;                     // +0x28
    int pitch;                     // +0x2c
    int part;                      // +0x30: the part playing (RC_NONE none)
    int meter;                     // +0x34: 0..1000
    int meterStep;                 // +0x38
    bool started;                  // +0x3c
    short speed;                   // +0x3e
    bool grabbed;                  // 0x213b890+0x25
    int state, sub;
} s_rc;

static void rc_play(int part)                       // 0x20b7f44
{
    const int bank = pz_bank(0x1000 + part);
    if (bank == 0) return;
    for (int i = 0; i < 5; i++) if (i != part && pz_bank(0x1000 + i)) setSndStop(pz_bank(0x1000 + i));
    set_volume(bank, 0);
    pan_set(bank, 0);
    SetSndSlot(bank, 0);
}

static void rc_stop(void)                           // 0x20b7ef0
{
    for (int i = 0; i < 5; i++) if (pz_bank(0x1000 + i)) setSndStop(pz_bank(0x1000 + i));
    s_rc.part = RC_NONE;
}

static bool rc_playing(int part)                    // 0x20b7c6c
{
    const int bank = part < RC_NONE ? pz_bank(0x1000 + part) : 0;
    return bank != 0 && g_pDirectSound != NULL && g_pDirectSound->GetStatus(bank) != 0;
}

static void rc_open(void)                           // 0x20d4204
{
    memset(&s_rc, 0, sizeof(s_rc));
    s_rc.part = RC_NONE;
    s_rc.state = 1;
    pz_texture(PZ_SLOT_BG, "rcbg.raw", 256, 256);
    pz_texture(PZ_SLOT_SPR, "rcspr.raw", 256, 256);
    s_cursorU = 200;
    s_cursorV = 200;
    char name[16];
    for (int i = 0; i < 5; i++) {                   // 0x20b7fd4(i, i + 1): BGM_TIKUONKI .. BGM_REB
        sprintf(name, "rcpart%d.wav", i);
        pz_sound_file(0x1000 + i, name);
    }
    const bool jill = (g_SelectedCharactedId & 1) != 0;
    pz_sound_file(0x2000, jill ? "rcvc0b01.wav" : "rcvc0b00.wav");   // +0x40: solved
    pz_sound_file(0x2001, jill ? "rcvc0701.wav" : "rcvc0704.wav");   // +0x42: too slow
    s_cursorX = 0xae << 8;                          // 0x20c36b8(0xae, 0)
    s_cursorY = 0;
}

static void rc_turn(int p)                          // 0x20d3b28
{
    s_rc.meterStep = 5;
    s_rc.angle = (unsigned short)(s_rc.angle + p);
    s_rc.total += p;
    if (s_rc.total < 0) s_rc.total = 0;
    if (p < 0) {
        if (s_rc.progress == 0) {
            if (s_rc.part != RC_NONE) rc_stop();
        } else if (s_rc.part != 4) {
            rc_play(4);
            s_rc.part = 4;
        }
        s_rc.meterStep = -10;
        p = -p;
    } else {
        if (s_rc.part > 3) {
            s_rc.part = 0;
            if (s_rc.progress > 0x40) {
                s_rc.part = 1;
                if (s_rc.progress > 0x80) {
                    s_rc.part = 2;
                    if (s_rc.progress > 0xc0) s_rc.part = 3;
                }
            }
            s_rc.started = true;
            rc_play(s_rc.part);
        }
        s_rc.meterStep = 5;
    }
    s_rc.pitch = 100;
    if (p < 0x129) {
        if (p < 0x68) { s_rc.pitch -= p / 4 + 1; s_rc.meterStep = -10; }
    } else {
        s_rc.pitch += (p - 0x128) / 4 + 1;
        s_rc.meterStep = -10;
    }
    if (s_rc.part != RC_NONE && s_rc.pitch <= 400) Re1DcSoundRate(pz_bank(0x1000 + s_rc.part), s_rc.pitch);   // 0x20b7be4
}

static void rc_song(void)                           // 0x20d3d38: a part ended -> the check
{
    s_rc.progress = (unsigned short)(s_rc.total / 0x180);
    if (s_rc.progress < 0x101) {
        if (s_rc.part < 4 && !s_rc.started && !rc_playing(s_rc.part)) s_rc.sub++;
    } else {
        s_rc.progress = 0x100;
        if (!rc_playing(s_rc.part)) s_rc.sub++;
    }
}

static unsigned short rc_angle(int x, int y)        // 0x20fef58((0x80 - x), (0x50 - y))
{
    const float a = atan2f((float)(0x80 - x), (float)(0x50 - y));
    return (unsigned short)(int)lrintf(a * (65536.0f / 6.2831853f));
}

static bool rc_on_record(void)                      // 0x20d3dd0: held on the record, not its middle
{
    if (!s_touch) return false;
    const int dx = pz_tx() - 0x80, dy = pz_ty() - 0x50;
    if (dx >= -0x14 && dx <= 0x14 && dy >= -0x14 && dy <= 0x14) return false;    // 0x21266f0: spot 0
    return dx >= -0x4c && dx <= 0x4c && dy >= -0x4c && dy <= 0x4c;               // spot 1
}

static void rc_input(void)                          // 0x20d3e34
{
    if (s_rc.grabbed) {
        if (rc_on_record()) {
            const unsigned short now = rc_angle(pz_tx(), pz_ty());
            int was = now;
            if (0xd000 < now || 0xd000 < s_rc.last) {
                was = (now - 0x8000) & 0xffff;
                s_rc.last = (unsigned short)(s_rc.last - 0x8000);
            }
            int sp = ((int)s_rc.last - was) / 0x10;
            s_rc.speed = (short)sp;
            if (s_rc.speed > 0x200) s_rc.speed = 0x200;
            if (s_rc.speed < -0x200) s_rc.speed = -0x200;
            if ((unsigned int)(sp + 0x10) < 0x21) {
                if (s_rc.part != RC_NONE) rc_stop();
                s_rc.meterStep = -10;
            } else {
                rc_turn(s_rc.speed);
            }
            s_rc.last = now;
        } else {
            s_rc.grabbed = false;
            if (s_rc.part != RC_NONE) rc_stop();
        }
    } else if (!pz_tapped()) {                      // let go: it slows by 16 an update
        if (s_rc.speed == 0) {
            if (s_rc.part != RC_NONE) rc_stop();
        } else if (s_rc.speed > 0x10) {
            s_rc.speed -= 0x10;
            rc_turn(s_rc.speed);
        } else if (s_rc.speed < -0x10) {
            s_rc.speed += 0x10;
            rc_turn(s_rc.speed);
        } else {
            s_rc.speed = 0;
        }
        s_rc.meterStep = -10;
    } else if (rc_on_record()) {                    // taken hold of
        s_rc.grabbed = true;
        s_rc.last = rc_angle(pz_tx(), pz_ty());
        s_rc.speed = 0;
    }
    rc_song();
}

static void rc_draw(void)                           // 0x20d393c
{
    pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
    // the label (126.5, 81), radii 28.5 x 24, from a circle of 30 in a 64 square;
    // the record turns clockwise as seen as +0x24 grows
    pz_turned_squashed(PZ_SLOT_SPR, 256, 256, 0, 0, 64, 126.5f, 81.0f, 28.5f / 30.0f, 24.0f / 30.0f,
                       -(int)s_rc.angle, PZ_KEY_GEM);
    pz_quad(PZ_SLOT_SPR, 98, 56, 62, 52, 64, 0, 62, 52, PZ_KEY_HANDS);           // the arm over it
    if (s_rc.meter > 799) pz_quad(PZ_SLOT_SPR, 32, 24, 16, 16, 64, 64, 16, 16, PZ_KEY_GEM);
    // the needle (captured at 1000) turned by (meter - 1000) * 0x1a, clockwise as it rises
    pz_turned(PZ_SLOT_SPR, 256, 256, 0, 64, 64, 40.0f, 32.0f, (1000 - s_rc.meter) * 0x1a, PZ_KEY_HANDS);
}

static bool rc_frame(void)
{
    PzSpot spots[3] = { { 0x80, 0x50 - 0x30 }, { 0x80 + 0x30, 0x50 }, { 232, 176 } };
    const unsigned int pressed = g_knifePadButtons & ~s_padBefore;
    // the stick round the record while A holds it (port, as the valve's): its
    // direction puts the pointer on the record 45 x 35 from the middle
    if (s_touch && s_rc.grabbed && (g_knifeStickX * g_knifeStickX + g_knifeStickY * g_knifeStickY) > 48 * 48) {
        const float a = atan2f((float)g_knifeStickY, (float)g_knifeStickX);
        s_cursorX = (int)((0x80 + 45.0f * cosf(a)) * 256.0f);
        s_cursorY = (int)((0x50 + 35.0f * sinf(a)) * 256.0f);
        const int sx = g_knifeStickX, sy = g_knifeStickY;
        g_knifeStickX = g_knifeStickY = 0;          // the stick placed it: it does not also move it
        pz_pad(NULL, 0);
        g_knifeStickX = sx; g_knifeStickY = sy;
    } else {
        pz_pad(spots, 3);
    }
    if (s_rc.state == 1) {
        if (s_rc.sub == 0) {                        // 0x20d4138
            s_rc.started = false;                   // 0x20d41c8
            if ((pz_tapped() && pz_tx() >= 214 && pz_ty() >= 162) || (pressed & PZ_B)) {
                s_rc.state = 2;                     // the back arrow (button +0x5c): the result stays 0
            } else {
                rc_input();
                s_rc.meter += s_rc.meterStep;
                if (s_rc.meter > 1000) s_rc.meter = 1000;
                if (s_rc.meter < 0) s_rc.meter = 0;
            }
        } else {                                    // 0x20d40ac: a part has ended
            if (s_rc.meter < 800) {
                s_rc.sub = 0;
                s_rc.progress = 0;
                s_rc.total = 0;
                s_rc.meter = 0;
                s_rc.speed = 0;
                s_rc.grabbed = false;
                pz_sound(0x2001);                   // 0x20b6820(+0x42): too slow
            } else {
                s_result = 1;                       // 0x20b5540(1)
                s_rc.state = 2;
                pz_sound(0x2000);                   // 0x20b6820(+0x40)
            }
        }
    } else {
        rc_stop();
        return false;                               // 0x20d5298: closes
    }
    rc_draw();
    pz_cursor();
    return true;
}

// ===========================================================================
// Kind 0xC - CPR on Richard (0x20d1e00; PUZZLES.md)
// ===========================================================================
// Breathe into Richard: each breath filled to 800-999 (+14) or 500-799 (+8)
// keeps him alive, his life drains 1 every 75 updates; too much (1000)
// makes him cough and costs life. Above 69 he comes round. The DS listens to
// its microphone; here A tapped steadily is the breath (as the candles').
// The DS's 3D scene is pictures (rebirth_cpr.py), an approximation.
// Each breath too hard costs more of his life than the last (0x2126398).
static const unsigned char s_cpPen[4] = { 7, 10, 25, 35 };
static struct {
    int level;                  // the port's breath (taps), as the candles'
    int mic;                    // +0xec
    int breath, score, life;    // +0xee, +0xf0, +0xf2
    int lifeTimer;              // +0xf4
    int penalties;              // +0xf5
    int word;                   // +0xfa (0xff none)
    int blowing;                // 0x213b890+0x1f
    int anim, animStep, animTime;  // +0x44, +0x45, the picture's clock
    int end;                    // 0x213b890+0x24: 1 saved, 2 lost
    int wait;                   // 0x213b890+0x25 / +0x26
    int state, sub, frame;
} s_cp;

static int s_cpShown = -1;                          // the scene picture loaded (cp_show)

static void cp_open(void)                           // 0x20d1acc
{
    memset(&s_cp, 0, sizeof(s_cp));
    s_cp.life = 0x1e;
    s_cp.lifeTimer = 0x4b;
    s_cp.word = 0xff;
    s_cp.state = 1;
    pz_texture(PZ_SLOT_BG, (g_SelectedCharactedId & 1) ? "cpbgj.raw" : "cpbg.raw", 256, 256);
    pz_texture(PZ_SLOT_SPR, "cpmon.raw", 256, 256);
    s_cpShown = -1;
    s_cursorU = 200;
    s_cursorV = 200;
    pz_sound_load(0xcc);
    pz_sound_file(0x2000, "cpvc299.wav");
    s_cursorX = 0xba << 8;                          // 0x20c36b8(0xba, 0)
    s_cursorY = 0;
}

// One whole screen at a time (video memory is short): -1 the picture at rest,
// else CPMV0-7 (leaning in twice, the cough twice, Richard coming round x4).
static void cp_show(int k)
{
    if (k < 0) {
        pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
        return;
    }
    if (s_cpShown != k) {
        char name[16];
        sprintf(name, (g_SelectedCharactedId & 1) ? "cpmvj%d.raw" : "cpmv%d.raw", k);   // Jill's own scene
        pz_texture(PZ_SLOT_ART, name, 256, 256);
        s_cpShown = k;
    }
    pz_quad(PZ_SLOT_ART, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
}

static void cp_anim(int a) { s_cp.anim = a; s_cp.animStep = 0; s_cp.animTime = 0; }   // 0x20d1614

static void cp_score(void)                          // 0x20d09d4: a breath ended
{
    int add = 0;
    const int f = s_cp.score;
    if (f == 0) return;
    if (f < 1000 && s_cp.breath < 1000) {
        if (f >= 800) add = 0xe;
        else if (f >= 500) add = 8;
    } else {
        if (s_cp.penalties > 3) s_cp.penalties = 3;
        const int pen = s_cpPen[s_cp.penalties++];
        if (s_cp.life < pen) { s_cp.life = 0; s_cp.end = 2; s_cp.state = 2; s_cp.sub = 0; return; }
        s_cp.life -= pen;
    }
    s_cp.life += add;
    s_cp.score = 0;
    if (s_cp.life > 0x45) { s_cp.end = 1; s_cp.state = 2; s_cp.sub = 0; }
}

static void cp_update(void)                         // 0x20d1634: the character, every update
{
    static const unsigned char allow[5] = { 9, 9, 8, 9, 9 };       // 0x212639c
    s_cp.blowing &= allow[s_cp.anim];
    int want = 0;
    if (s_cp.blowing == 1) want = 1;
    else if (s_cp.blowing == 8) want = s_cp.end == 1 ? 3 : 0;
    if (want != 0 && want != s_cp.anim) cp_anim(want);
    s_cp.animTime++;
    switch (s_cp.anim) {
    case 0:                                         // 0x20d1564: at rest
        if (s_cp.animStep == 0 && s_cp.end == 1) { s_cp.wait = 0x32; s_cp.animStep = 1; }
        else if (s_cp.animStep == 1 && --s_cp.wait == 0) s_cp.animStep = 2;
        break;
    case 1:                                         // 0x20d14c8: blowing
        if (s_cp.blowing == 1) {
            const int add = s_cp.mic < 3 ? 10 : s_cp.mic * 3;   // 0x20d0ad0
            s_cp.breath += add;
            s_cp.score += add;
            if (s_cp.breath > 1000) s_cp.breath = 1000;
            if (s_cp.breath == 1000) { cp_anim(2); pz_sound(0xcc); }
        } else {
            cp_anim(3);
        }
        break;
    case 2:                                         // 0x20d1450: the cough, 0x3c000 .. 0x4e000
        if (s_cp.animTime >= 18) cp_anim(1);
        break;
    case 3:                                         // 0x20d13a8: breathing out
        if (s_cp.breath < 0x20) { s_cp.breath = 0; if (s_cp.animTime > 6) cp_anim(0); }
        else s_cp.breath -= 0x20;
        break;
    }
    if (s_cp.end == 0) {
        if (s_cp.anim != 1) cp_score();
        s_cp.word = s_cp.score >= 800 ? 5 : s_cp.score >= 500 ? 4 : 0xff;       // 0x20d0914
    }
    s_cp.blowing = 0;
}

static void cp_draw(void)                           // 0x20d1040
{
    // the scene: at rest, leaning in (blowing), the cough, coming round
    if (s_cp.state == 2 && s_cp.end == 1) cp_show(4 + (s_cp.frame < 10 ? 0 : s_cp.frame < 20 ? 1 : s_cp.frame < 30 ? 2 : 3));
    else if (s_cp.anim == 1 || (s_cp.anim == 3 && s_cp.animTime < 6)) cp_show(s_cp.anim == 1 && s_cp.animTime > 4 ? 1 : 0);
    else if (s_cp.anim == 2) cp_show(s_cp.animTime < 6 ? 2 : 3);
    else cp_show(-1);
    // the monitor: a heartbeat in 30 pictures, coloured by life (0x20d0fd4)
    if (s_cp.life >= 27) { s_tintR = 1.0f; s_tintG = 1.0f; s_tintB = 1.0f; }
    else if (s_cp.life >= 15) { s_tintR = 1.0f; s_tintG = 0.55f; s_tintB = 0.4f; }
    else { s_tintR = 1.0f; s_tintG = 0.2f; s_tintB = 0.2f; }
    const int k = s_cp.life == 0 ? 14 : (s_cp.frame / 2) % 15;
    pz_quad(PZ_SLOT_SPR, 178, 16, 64, 42, 64 * (k % 4), 42 * (k / 4), 64, 42, PZ_KEY_GEM);
    s_tintR = s_tintG = s_tintB = 1.0f;
    if (s_cp.word == 4) pz_quad(PZ_SLOT_SPR, 208, 42, 32, 16, 0, 176, 32, 16, PZ_KEY_HANDS);
    else if (s_cp.word == 5) pz_quad(PZ_SLOT_SPR, 208, 42, 32, 16, 32, 176, 32, 16, PZ_KEY_HANDS);
    else if (s_cp.word == 6 || s_cp.anim == 2) pz_quad(PZ_SLOT_SPR, 208, 42, 32, 16, 64, 176, 32, 16, PZ_KEY_HANDS);
}

static bool cp_frame(void)
{
    static const PzSpot spots[] = { { 232, 176 } };
    const unsigned int pressed = g_knifePadButtons & ~s_padBefore;
    pz_pad(spots, 1);
    // the breath: A tapped steadily (port), read where the DS reads its microphone
    if (s_cp.level > 0) s_cp.level = s_cp.level > CN_FADE ? s_cp.level - CN_FADE : 0;
    if (pressed & PZ_A) s_cp.level = s_cp.level + CN_TAP > CN_TOP ? CN_TOP : s_cp.level + CN_TAP;
    s_cp.frame++;
    if (s_cp.state == 1) {                          // 0x20d1760
        if (s_cp.lifeTimer == 0) {                  // 0x20d0964: life drains
            if (s_cp.life == 0) { s_cp.end = 2; s_cp.state = 2; s_cp.sub = 0; }
            else { s_cp.life--; s_cp.lifeTimer = 0x4b; }
        } else {
            s_cp.lifeTimer--;
        }
        s_cp.mic = (s_cp.level > 127 ? 127 : s_cp.level) * 11 / 0x7f;
        if (s_cp.mic > 1) s_cp.blowing = 1;
    }
    if (s_cp.state == 2) {                          // 0x20d18a0 .. 0x20d1808: saved or lost
        if (s_cp.sub == 0) {
            s_cp.blowing = 8;
            s_cp.wait = 0x78;
            s_cp.frame = 0;
            pz_say(s_sayCp[s_cp.end == 2 ? 1 : 0], 2);   // 0x2092dd4(0x1c / 0x1b)
            if (s_cp.end == 2) {
                s_cp.word = 7;
            } else {
                pz_sound(0x2000);                   // 0x20b6820(0x299)
                s_result = 1;                       // 0x20b5540(1)
            }
            s_cp.sub = 1;
        } else if (s_cp.end == 2 ? --s_cp.wait == 0 : s_cp.frame >= 30 + 60) {
            return false;                           // 0x20d17e0: closes
        }
    }
    cp_update();
    cp_draw();
    if (s_cp.state == 2 && s_say != NULL) pz_say_draw();
    pz_cursor();
    return true;
}

// ===========================================================================
// Kind 0xE - darts (0x20d38e4; PUZZLES.md)
// ===========================================================================
// Three bull's-eyes with the darts in hand (the counter, then the one held).
// The DS's two screens become one (the owner's choice, 7 Nov): its board
// fills the screen; the port's aim mark is moved with the stick and A
// throws (a port control - the DS flicks the dart up its touch screen); the
// dart flies up to the mark at the DS's speed and is judged by its rules.
static const unsigned char s_dtLamp[3] = { 0x28, 0x48, 0x68 };   // 0x2126674 (x 0xe4)
#define DT_TIP_X 11                 // the dart's tip in its picture (rebirth_darts.py)
#define DT_TIP_Y 2
static struct {
    int left;                   // +0xea: darts besides the one in hand
    int bulls;                  // +0xee
    unsigned char lamp[3];      // +3 of each lamp
    short stuckX[10], stuckY[10];
    int stuck;                  // +0xed
    int x, y, aimY;             // the dart in flight (+0x4e, +0x50)
    int timer;                  // 0x213b890+0x26
    int state, sub;
} s_dt;

static void dt_open(void)                           // 0x20d3618
{
    memset(&s_dt, 0, sizeof(s_dt));
    s_dt.left = 9;
    s_dt.timer = 0x1e;
    s_dt.state = 1;
    pz_texture(PZ_SLOT_BG, "dtbg.raw", 256, 256);
    pz_texture(PZ_SLOT_SPR, "dtspr.raw", 256, 256);
    s_cursorU = 200;                                // the aim mark is the pointer here
    s_cursorV = 200;
    pz_sound_load(0xc0);
    pz_sound_load(0xc1);
    pz_sound_load(0xc2);
    pz_sound_load(0xdb);
    const bool jill = (g_SelectedCharactedId & 1) != 0;   // 0x2126688
    pz_sound_file(0x2000, jill ? "dtvc0285.wav" : "dtvc0288.wav");    // +0xf0: thrown
    pz_sound_file(0x2001, jill ? "dtvc0286.wav" : "dtvc0289.wav");    // +0xf2: out of darts
    pz_sound_file(0x2002, jill ? "dtvc0287.wav" : "dtvc028a.wav");    // +0xf4: bull's-eye
    s_cursorX = 0x80 << 8;
    s_cursorY = 0x56 << 8;
}

static bool dt_within(int r)                        // 0x20d2e28
{
    const int dx = s_dt.x - 0x80, dy = s_dt.y - 0x56;
    return dx * dx + dy * dy <= r * r;
}

static void dt_next(void)                           // 0x20d311c
{
    if (s_dt.left == 0) {
        s_dt.sub = 4;
        pz_sound(0x2001);
    } else {
        s_dt.left--;
        s_dt.sub = 0;
    }
}

static void dt_draw(void)                           // 0x20d2d6c / 0x20d2cb8
{
    pz_quad(PZ_SLOT_BG, 0, 0, 256, 192, 0, 0, 256, 192, PZ_KEY_BG);
    for (int i = 0; i < 3; i++)
        if (s_dt.lamp[i]) pz_quad(PZ_SLOT_SPR, 0xe4 - 8, s_dtLamp[i] - 8, 16, 16, 32, 0, 16, 16, PZ_KEY_GEM);
    for (int i = 0; i < s_dt.stuck; i++)
        pz_quad(PZ_SLOT_SPR, s_dt.stuckX[i] - DT_TIP_X, s_dt.stuckY[i] - DT_TIP_Y, 20, 26, 0, 0, 20, 26, PZ_KEY_GEM);
    if (s_dt.sub == 2 || s_dt.sub == 3)
        pz_quad(PZ_SLOT_SPR, s_dt.x - DT_TIP_X, s_dt.y - DT_TIP_Y, 20, 26, 0, 0, 20, 26, PZ_KEY_HANDS);
    const int n = s_dt.left;                        // the touch screen's counter, hand and back arrow
    pz_quad(PZ_SLOT_SPR, 4, 128, 48, 30, 48 * (n % 4), 64 + 32 * (n / 4), 48, 30, PZ_KEY_GEM);
    pz_quad(PZ_SLOT_SPR, 4, 160, 30, 30, 0, 192, 30, 30, PZ_KEY_GEM);
    pz_quad(PZ_SLOT_SPR, 222, 160, 30, 30, 32, 192, 30, 30, PZ_KEY_GEM);
}

static bool dt_frame(void)
{
    const unsigned int pressed = g_knifePadButtons & ~s_padBefore;
    s_padOwn = PZ_UP | PZ_DOWN | PZ_LEFT | PZ_RIGHT;
    pz_pad(NULL, 0);
    if (s_dt.state != 1) return false;              // 0x20d5298: closes
    switch (s_dt.sub) {
    case 0:                                         // 0x20d3594: aiming
        if ((pz_tapped() && pz_tx() >= 214 && pz_ty() >= 162) || (pressed & PZ_B)) { s_dt.state = 2; break; }
        if (pz_tapped()) {                          // thrown: up from the bottom edge to the mark
            s_dt.x = pz_tx();
            s_dt.aimY = pz_ty();
            s_dt.y = 0xc0;
            s_dt.sub = 2;
            pz_sound(0x2000);
        }
        break;
    case 2:                                         // 0x20d3364: flying (0x18000 an update)
        if (s_dt.y - 0x18 > s_dt.aimY) {
            s_dt.y -= 0x18;
            break;
        }
        s_dt.y = s_dt.aimY;
        if (dt_within(0x4c)) {
            if (s_dt.stuck < 10) { s_dt.stuckX[s_dt.stuck] = (short)s_dt.x; s_dt.stuckY[s_dt.stuck] = (short)s_dt.y; s_dt.stuck++; }
            if (dt_within(8)) {
                pz_sound(0x2002);
                s_dt.lamp[s_dt.bulls++] = 1;
                if (s_dt.bulls == 3) {
                    s_result = 1;                   // 0x20b5540
                    s_dt.sub = 4;
                    pz_sound(0xdb);
                    break;
                }
                pz_sound(0xc2);
            }
            pz_sound(0xc0);
            dt_next();
        } else {
            s_dt.sub = 3;
            pz_sound(0xc1);
        }
        break;
    case 3:                                         // 0x20d332c: off the board, it falls
        if (s_dt.y < 0xc0) s_dt.y += 8;
        else dt_next();
        break;
    case 4:                                         // 0x20d326c: the end (the lamps blink when won)
        if (s_dt.timer-- == 0) {
            s_dt.state = 2;
            break;
        }
        if (s_dt.bulls == 3)
            for (int i = 0; i < 3; i++) s_dt.lamp[i] = (s_dt.timer & 1) == 0;
        break;
    }
    dt_draw();
    if (s_dt.sub == 0) pz_quad(PZ_SLOT_SPR, (s_cursorX >> 8) - 10, (s_cursorY >> 8) - 10, 21, 21, 200, 200, 21, 21, PZ_KEY_CURSOR);
    return true;
}

// ===========================================================================
// Kind 7 - power ladder (0x20ccf40; PUZZLES.md)
// ===========================================================================
// A ghost-leg ladder: each numbered source at the bottom runs up its wire,
// crossing at every rung, to a plug; each meter shows the two plugs under it
// added up and all must read 9. The player draws up to two rungs of their
// own from one wire to the next (wrong: they are taken away again). The
// DS's two screens become one (the owner's choice, 7 Nov): its top screen
// (the meters) squashed into a strip along the top, its touch screen (the
// ladder) full width below (rebirth_ladder.py). Param: Jill 0 / 1, Chris
// 2 / 3 (rooms 50F / 511).
static const unsigned char s_ldSrc[4][8][2] = {                  // 0x2125e24: (x, value)
    { { 42, 2 }, { 62, 3 }, { 114, 4 }, { 134, 5 }, { 186, 6 }, { 206, 7 }, { 0, 9 }, { 0, 0 } },
    { { 42, 5 }, { 62, 6 }, { 114, 3 }, { 134, 2 }, { 186, 4 }, { 206, 7 }, { 0, 9 }, { 0, 0 } },
    { { 30, 7 }, { 50, 5 }, { 86, 3 }, { 106, 1 }, { 142, 2 }, { 162, 4 }, { 198, 6 }, { 218, 8 } },
    { { 30, 1 }, { 50, 7 }, { 86, 2 }, { 106, 3 }, { 142, 8 }, { 162, 5 }, { 198, 4 }, { 218, 6 } } };
static const unsigned char s_ldRungCount[4] = { 9, 9, 10, 10 };
static const unsigned char s_ldRung[4][10][4] = {                // 0x2125e54: (frame, x, y, the wire on its left)
    { { 2, 68, 21, 1 }, { 2, 140, 21, 3 }, { 0, 192, 37, 4 }, { 0, 48, 69, 0 }, { 2, 140, 69, 3 }, { 0, 48, 96, 0 },
      { 0, 120, 96, 2 }, { 2, 68, 120, 1 }, { 2, 140, 120, 3 } },
    { { 2, 68, 20, 1 }, { 0, 192, 32, 4 }, { 0, 48, 64, 0 }, { 2, 140, 64, 3 }, { 0, 48, 96, 0 }, { 2, 140, 112, 3 },
      { 2, 68, 112, 1 }, { 0, 48, 120, 0 }, { 0, 192, 120, 4 } },
    { { 0, 204, 20, 6 }, { 0, 36, 32, 0 }, { 1, 168, 37, 5 }, { 0, 204, 64, 6 }, { 1, 56, 64, 1 }, { 0, 148, 64, 4 },
      { 0, 36, 69, 0 }, { 0, 92, 96, 2 }, { 0, 204, 120, 6 }, { 1, 112, 120, 3 } },
    { { 0, 204, 32, 6 }, { 0, 148, 32, 4 }, { 0, 92, 56, 2 }, { 0, 204, 64, 6 }, { 0, 148, 69, 4 }, { 0, 36, 69, 0 },
      { 0, 92, 69, 2 }, { 1, 168, 80, 5 }, { 1, 56, 85, 1 }, { 1, 112, 120, 3 } } };
static const unsigned char s_ldWireX[2][10] = {                  // 0x2125e14: 0, the wires' x, 0
    { 0, 45, 65, 117, 137, 189, 209, 0 }, { 0, 33, 55, 89, 111, 145, 167, 201, 221, 0 } };
static const unsigned char s_ldMeterX[2][4] = { { 48, 120, 192, 0 }, { 36, 92, 148, 204 } };   // 0x2125e34
#define LD_TOP_Y0 10                            // the top screen's rows shown from (its frame above)
#define LD_SB 0.6f                              // the touch screen's height on ours
#define LD_TOP_H (192.0f - 192.0f * LD_SB)      // the top screen's strip
#define LD_ST (LD_TOP_H / (192 - LD_TOP_Y0))
static struct {
    int param;                  // +0x570
    unsigned char y[9][16], side[9][16], count[9];   // +0x460 per wire (0x22): (y, side) pairs, count +0x481
    unsigned char value[8];     // +0x57c: each source's number
    unsigned char out[9];       // +0x480 per wire: the number that reaches its top
    unsigned char target[4], shown[4];       // +0x574, +0x578
    unsigned char rungFrame[3], rungX[3], rungY[3];  // +0x42c: the player's rungs
    int rungs;                  // +0x573
    bool drag;                  // +0x572
    int startX, startY, nowX, nowY;          // +0x450 .. +0x456
    int banner;                 // +0x584: 1 CONNECTED, 2 FAILED
    int timer;                  // 0x213b890+0x26
    int state, sub;
} s_ld;

static bool ld_within(int a, int b, int c) { return (unsigned int)(c + (a - b)) <= (unsigned int)(c << 1); }   // 0x20cbd18

static void ld_insert(int w, int y, int side)       // 0x20cbd34: kept in order down the wire
{
    int n = s_ld.count[w];
    for (;;) {
        if (n == 0) { s_ld.y[w][0] = (unsigned char)y; s_ld.side[w][0] = (unsigned char)(side | 0x80); break; }
        if (s_ld.y[w][n - 1] < y) { s_ld.y[w][n] = (unsigned char)y; s_ld.side[w][n] = (unsigned char)(side | 0x80); break; }
        s_ld.y[w][n] = s_ld.y[w][n - 1];
        s_ld.side[w][n] = s_ld.side[w][n - 1];
        n--;
    }
    s_ld.count[w]++;
}

static void ld_open(void)                           // 0x20ccacc
{
    memset(&s_ld, 0, sizeof(s_ld));
    const int p = s_param & 3;
    s_ld.param = p;
    for (int i = 0; i < 8; i++) s_ld.value[i] = s_ldSrc[p][i][1];
    for (int i = 0; i < s_ldRungCount[p]; i++) {
        const unsigned char* r = s_ldRung[p][i];
        const int w = r[3];
        s_ld.y[w][s_ld.count[w]] = r[2]; s_ld.side[w][s_ld.count[w]++] = 1;
        s_ld.y[w + 1][s_ld.count[w + 1]] = r[2]; s_ld.side[w + 1][s_ld.count[w + 1]++] = 2;
    }
    s_ld.state = 1;
    char name[16];
    sprintf(name, "ldbot%d.raw", p);
    pz_texture(PZ_SLOT_BG, name, 256, 256);
    pz_texture(PZ_SLOT_ART, p < 2 ? "ldtopa.raw" : "ldtopb.raw", 256, 256);
    pz_texture(PZ_SLOT_SPR, "ldspr.raw", 256, 256);
    s_cursorU = 200;
    s_cursorV = 200;
    pz_sound_load(0xb7);
    pz_sound_load(0xb8);
    pz_sound_load(0xb9);
    s_cursorX = 0xaf << 8;                          // 0x20c36b8(0xaf, 0)
    pz_say(s_sayLd, 4);                             // 0x2092dd4(10)
    s_cursorY = (int)(LD_TOP_H * 256.0f);
}

static bool ld_carry(void)                          // 0x20cc5b8: each source up its wire; all 9?
{
    for (int c = 0; c < 8; c++) {
        int w = c, n = s_ld.count[w];
        while (n != 0) {
            const int y = s_ld.y[w][n - 1];
            w += (s_ld.side[w][n - 1] & 1) ? 1 : -1;
            n = s_ld.count[w];
            do {
                if (n == 0) break;
                n--;
            } while (s_ld.y[w][n] != y);
        }
        s_ld.out[w] = s_ld.value[c];
    }
    for (int m = 0; m < 4; m++)
        if (s_ld.shown[m] != 9 || s_ld.target[m] != 9) return false;
    return true;
}

static bool ld_settled(void)                        // 0x20cc578
{
    for (int m = 0; m < 4; m++)
        if (s_ld.shown[m] != s_ld.target[m]) return false;
    return true;
}

static void ld_meters(void)                         // 0x20cc2e8 (the top screen, every update)
{
    for (int c = 0; c < 8; c += 2) {
        const int m = c >> 1;
        s_ld.target[m] = (unsigned char)(s_ld.out[c] + s_ld.out[c + 1]);
        if (s_ld.shown[m] != s_ld.target[m]) s_ld.shown[m] += s_ld.target[m] < s_ld.shown[m] ? -1 : 1;
    }
}

static void ld_rung(int touchX)                     // 0x20cbe0c: a drag reaching the next wire
{
    if (!s_ld.drag) return;
    const unsigned char* wx = s_ldWireX[s_ld.param < 2 ? 0 : 1];
    int i = 0;
    const unsigned char* p1 = wx;
    for (;;) {
        if (p1[1] == 0) { s_ld.drag = false; return; }
        if (ld_within(s_ld.startX, p1[1], 8)) break;
        i++;
        p1++;
    }
    int x = 0;
    if (p1[0] != 0 && touchX <= p1[0]) { i--; s_ld.drag = false; x = p1[0]; }
    if (p1[2] != 0 && p1[2] <= touchX) { s_ld.drag = false; x = p1[1]; }
    const int y = s_ld.startY - 3;
    for (int k = s_ld.count[i]; k != 0; k--)        // not within 8 of another rung's end
        if (ld_within(s_ld.y[i][k - 1], y, 8)) s_ld.drag = true;
    for (int k = s_ld.count[i + 1]; k != 0; k--)
        if (ld_within(s_ld.y[i + 1][k - 1], y, 8)) s_ld.drag = true;
    if (s_ld.drag) return;
    ld_insert(i, y, 1);
    ld_insert(i + 1, y, 2);
    const int r = s_ld.rungs;
    s_ld.rungX[r] = (unsigned char)(x + 3);
    s_ld.rungY[r] = (unsigned char)y;
    if ((i & 1) == 0) s_ld.rungFrame[r] = 0;
    else if (s_ld.param < 2) s_ld.rungFrame[r] = 2;
    else { s_ld.rungFrame[r] = 1; s_ld.rungX[r] -= 2; }
    s_ld.rungs++;
    pz_sound(0xb9);
}

static void ld_take_back(void)                      // 0x20cc694: the player's rungs taken away
{
    s_ld.rungs = 0;
    s_ld.banner = 0;
    for (int w = 0; w < 8; w++)
        for (int k = s_ld.count[w]; k != 0; k--)
            if (s_ld.side[w][k - 1] & 0x80) {
                for (int j = k - 1; j + 1 < s_ld.count[w]; j++) { s_ld.y[w][j] = s_ld.y[w][j + 1]; s_ld.side[w][j] = s_ld.side[w][j + 1]; }
                s_ld.count[w]--;
            }
    s_ld.sub = 0;
}

// The DS's top screen squashed into the strip, its touch screen below.
static float ld_top_y(float y) { return (y - LD_TOP_Y0) * LD_ST; }
static float ld_bot_y(float y) { return LD_TOP_H + y * LD_SB; }

static void ld_draw(void)                           // 0x20cc3cc, the top screen's 0x20cc2e8
{
    pz_quad(PZ_SLOT_ART, 0, 0, 256, LD_TOP_H, 0, LD_TOP_Y0, 256, 192 - LD_TOP_Y0, PZ_KEY_BG);
    const int meters = s_ld.param < 2 ? 3 : 4;
    for (int m = 0; m < meters; m++)
        for (int i = 0; i < s_ld.shown[m] && i < 16; i++) {
            const int k = i < 4 ? 0 : i < 8 ? 1 : 2;
            pz_quad(PZ_SLOT_SPR, s_ldMeterX[s_ld.param < 2 ? 0 : 1][m], ld_top_y((float)(0x90 - 8 * i)), 16, 6 * LD_ST,
                    64 + 16 * k, 0, 16, 6, PZ_KEY_GEM);
        }
    pz_quad(PZ_SLOT_BG, 0, LD_TOP_H, 256, 192 * LD_SB, 0, 0, 256, 192, PZ_KEY_BG);
    static const unsigned char cellW[3] = { 24, 40, 56 };
    for (int r = 0; r < s_ld.rungs; r++) {
        const int f = s_ld.rungFrame[r];
        pz_quad(PZ_SLOT_SPR, (float)(s_ld.rungX[r] - 4), ld_bot_y(s_ld.rungY[r]), cellW[f], 8 * LD_SB, 0, 8 * f, cellW[f], 8, PZ_KEY_GEM);
    }
    if (s_ld.rungs != 0)
        pz_quad(PZ_SLOT_SPR, 136, ld_bot_y(166), 16, 12 * LD_SB, s_ld.rungs == 2 ? 144 : 128, 0, 16, 12, PZ_KEY_GEM);
    if (s_ld.banner != 0)
        pz_quad(PZ_SLOT_SPR, 16, ld_bot_y(58), 224, 32 * LD_SB, 0, s_ld.banner == 1 ? 32 : 64, 224, 32, PZ_KEY_HANDS);
    if (s_ld.drag) {                                // 0x20cc1d0: a white line from the touch to the stylus
        const int dx = s_ld.nowX - s_ld.startX, dy = s_ld.nowY - s_ld.startY;
        const int n = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
        for (int k = 0; k <= n; k++) {
            const float x = s_ld.startX + (n ? (float)dx * k / n : 0.0f), y = s_ld.startY + (n ? (float)dy * k / n : 0.0f);
            pz_quad(PZ_SLOT_SPR, x, ld_bot_y(y), 1, 1, 160, 0, 4, 4, PZ_KEY_HANDS);
        }
    }
}

static bool ld_frame(void)
{
    const unsigned int pressed = g_knifePadButtons & ~s_padBefore;
    s_padOwn = PZ_UP | PZ_DOWN | PZ_LEFT | PZ_RIGHT;
    pz_pad(NULL, 0);
    // the d-pad left / right: the pointer to the next wire that way, at the
    // same height (port: held with A, the rung is drawn across)
    if (pressed & (PZ_LEFT | PZ_RIGHT)) {
        const unsigned char* wx = s_ldWireX[s_ld.param < 2 ? 0 : 1];
        int best = -1;
        for (int i = 1; wx[i] != 0; i++) {
            const int d = (int)wx[i] - pz_tx();
            if ((pressed & PZ_RIGHT) ? d > 2 : d < -2)
                if (best < 0 || ((pressed & PZ_RIGHT) ? wx[i] < best : wx[i] > best)) best = wx[i];
        }
        if (best >= 0) s_cursorX = best << 8;
    }
    if (s_ld.state != 1) return false;              // 0x20d5298: closes
    if (pz_saying()) { ld_meters(); ld_draw(); return true; }   // the instructions (message 0x0a)
    const int tx = pz_tx();
    const float fy = ((float)pz_ty() - LD_TOP_H) / LD_SB;
    const int ty = fy < 0.0f ? -1 : (int)fy;        // on the touch screen
    switch (s_ld.sub) {
    case 0:                                         // 0x20cc818
        if ((pz_tapped() && tx >= 214 && ty >= 156) || (pressed & PZ_B)) { s_ld.state = 2; break; }
        if (s_ld.rungs < 2) {
            if (s_touch) {
                if (pz_tapped() && ty < 0x78 && ty > 0x14) {
                    s_ld.startX = tx;
                    s_ld.startY = ty;
                    s_ld.drag = true;
                }
                s_ld.nowX = tx;
                s_ld.nowY = ty;
                if (!ld_within(s_ld.startY, ty, 0x10)) s_ld.drag = false;
            } else {
                s_ld.startX = s_ld.startY = s_ld.nowX = s_ld.nowY = 0;
                s_ld.drag = false;
            }
            ld_rung(tx);
        } else if (ld_settled() && !ld_carry()) {   // two rungs, the meters still, not 9s
            s_ld.timer = 0x1e;
            s_ld.sub = 1;
            s_ld.banner = 2;                        // FAILED (0xe79f)
            pz_sound(0xb8);
        }
        if (s_ld.sub == 0 && ld_carry()) {
            s_ld.timer = 0x5a;
            pz_sound(0xb7);
            s_result = 1;                           // 0x20b5540(1)
            s_ld.sub = 2;
            s_ld.banner = 1;                        // CONNECTED (0xe79e)
        }
        break;
    case 1:                                         // 0x20cc694
        if (s_ld.timer-- == 0) ld_take_back();
        break;
    case 2:                                         // 0x20cc7d4
        if (--s_ld.timer == 0) { s_ld.timer = 1; s_ld.state = 2; }
        break;
    }
    ld_meters();
    ld_draw();
    pz_cursor();
    return true;
}

// ===========================================================================
// the screens
// ===========================================================================
static void pz_close(void)
{
    s_kind = 0;
    pz_textures_free();
    // the sounds stay until the next screen: the last one may still be playing
}

void Rebirth_PuzzleOpen(int kind, int param)        // command 0x53 (0x20b24f4)
{
    pz_sounds_free();
    s_kind = kind;
    s_param = param;
    s_result = 0;
    s_frame = 0;
    s_padBefore = g_knifePadButtons;
    s_touch = s_touchBefore = true;                 // the button that opened it is not a touch
    s_cursorU = 200;                                // the pointer in CHSPR, unless the screen moves it
    s_cursorV = 48;
    s_padOwn = 0;
    s_say = NULL;
    s_wideSlot = -1;
    switch (kind) {
    case 4: nl_open(); break;
    case 5: fs_open(); break;
    case 0xA: gv_open(); break;
    case 0xF: rc_open(); break;
    case 0xC: cp_open(); break;
    case 0xE: dt_open(); break;
    case 7: ld_open(); break;
    case 6: cl_open(param); break;
    case 9: sc_open(); break;
    case 0xB: cn_open(); break;
    case 0xD: vl_open(); break;
    case 0x13: sw_open(); break;
    case 1: pd_open(); break;
    case 8: ch_open(param); break;
    default: s_kind = 0; break;                     // not ported yet: nothing opens
    }
}

int Rebirth_PuzzleResult(void) { return s_result; }
bool Rebirth_PuzzleShowing(void) { return s_kind != 0; }
bool Rebirth_PuzzleTakesPad(void) { return s_kind != 0; }

void Rebirth_PuzzleFrame(void)
{
    if (g_rebirthPuzzleTest != 0 && s_kind == 0) {
        Rebirth_PuzzleOpen(g_rebirthPuzzleTest >> 8, g_rebirthPuzzleTest & 0xff);
        g_rebirthPuzzleTest = 0;
    }
    if (s_kind == 0) return;
    s_frame++;
    bool up = false;
    switch (s_kind) {
    case 6: up = cl_frame(); break;
    case 9: up = sc_frame(); break;
    case 0xB: up = cn_frame(); break;
    case 0xD: up = vl_frame(); break;
    case 0x13: up = sw_frame(); break;
    case 1: up = pd_frame(); break;
    case 4: up = nl_frame(); break;
    case 5: up = fs_frame(); break;
    case 0xA: up = gv_frame(); break;
    case 0xF: up = rc_frame(); break;
    case 0xC: up = cp_frame(); break;
    case 0xE: up = dt_frame(); break;
    case 7: up = ld_frame(); break;
    case 8: up = ch_frame(); break;
    }
    if (!up) pz_close();
}

// ===========================================================================
// The puzzles' rooms: what the DS adds to a room for its puzzle
// (REBIRTH/RBPUZ.BIN, dreamcast/tools/ds/rebirth_puzzles.py): start-up lines
// run after the room's own, per-update lines run after its own, the events
// they start appended to the room's event table, the messages they show put
// at the top of the room's message numbers, and its object models in the
// object slots past the room's own.
// ===========================================================================
extern void run_command_functions(unsigned char* scd_opcodes);

// Until 1 Dec 2026 both buffers were kept for good at 196 KB each from the
// first room that had a file. The room's file (up to 167 KB) is wanted only
// while Rebirth_PuzzleRoom sets the room up, so it is read into a buffer that
// is given back at the end of that; the room's copy is cut down to what it
// holds and given back at the next room.
static unsigned char* s_pzFile = NULL;          // the room's file, during Rebirth_PuzzleRoom only
static unsigned char* s_pzWork = NULL;          // this room's copies (relocated, processed in place)
static unsigned int s_pzWorkSize = 0;           // the bytes of s_pzWork in use
#define PZ_FILE 0x30000
#define PZ_WORK 0x30000
static unsigned char* s_pzMain = NULL;          // this room's per-update chain
static const unsigned char* s_pzMsg[16];
static int s_pzMsgCount = 0;
static unsigned char* s_pzEvents[96];           // the room's events, then the DS's
static int s_pzObjPairs[9 * 2];
static int s_pzItemPairs[8 * 2];
alignas(4) static unsigned char s_pzObjRec[9][0xa4];
alignas(4) static unsigned char s_pzItemRec[0xa4];
static int s_pzObjFrom = 9, s_pzObjTo = 0;      // the extra object slots in use
static bool s_pzItemShown = false;              // item slot 7 has a model (the clock's shells)
extern bool Rebirth_ItemModel(unsigned char item, unsigned char* work, unsigned int cap, unsigned int* tmd, unsigned int* tim);

// The chests' room-items flags (rebirth_puzzles.py CHEST_FLAGS), chest N = 1..6.
static const unsigned char s_chestFlag[6] = { 237, 238, 241, 249, 231, 254 };

static unsigned int pz_rd16(const unsigned char* p) { return p[0] | (p[1] << 8); }
static unsigned int pz_rd32(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned int)p[3] << 24); }

// REBIRTH/RBPUZ.BIN lists the rooms that have a puzzle file; each room's own
// file (PZsRR.BIN) is read on entering it, bounded by its buffer.
alignas(4) static unsigned char s_pzIndex[0x200];
static int s_pzIndexState = 0;                  // 0 not read, 1 read, -1 missing
// Is this address inside the room's Rebirth record (an event lifted from the
// DS room, in the DS's own bytes)? RebirthScene.cpp: a pose command there
// already carries the DS scene number.
bool Rebirth_PuzzleOwns(const unsigned char* p)
{
    // the events run from the room's copy (s_pzWork, Rebirth_PuzzleRoom),
    // not from the file as read
    return s_pzWork != NULL && p >= s_pzWork && p < s_pzWork + s_pzWorkSize;
}

static bool pz_file(void)
{
    if (s_pzIndexState == 0) {
        const size_t n = LoadFileBounded(GAME_DATA_ROOT "rebirth\\rbpuz.bin", s_pzIndex, sizeof(s_pzIndex));
        s_pzIndexState = (n != (size_t)-1 && n >= 8 && memcmp(s_pzIndex, "RBPX", 4) == 0) ? 1 : -1;
    }
    if (s_pzIndexState != 1) return false;
    const int rooms = (int)pz_rd16(s_pzIndex + 4);
    bool listed = false;
    for (int i = 0; i < rooms && 8 + i * 2 + 1 < (int)sizeof(s_pzIndex); i++)
        if (s_pzIndex[8 + i * 2] == g_stageId && s_pzIndex[8 + i * 2 + 1] == g_roomId) listed = true;
    if (!listed) return false;
    if (s_pzFile == NULL) s_pzFile = (unsigned char*)malloc(PZ_FILE);
    if (s_pzFile == NULL) return false;
    char path[64];
    sprintf(path, GAME_DATA_ROOT "rebirth\\pz%d%02x.bin", g_stageId, g_roomId);
    const size_t size = LoadFileBounded(path, s_pzFile, PZ_FILE);
    return size != (size_t)-1 && memcmp(s_pzFile, "RBPZ", 4) == 0;
}

// The room's file given back (Rebirth_PuzzleRoom's way out, whichever it takes).
static void pz_file_done(void)
{
    free(s_pzFile);
    s_pzFile = NULL;
}

// Bank 0xE bits 1..6 say an open chest still holds its item; the DS sets them
// in its own code (not found), so here they follow the item: open (bank 0xC
// bit N) and the item's flag still set (not taken).
static void pz_chest_flags(void)
{
    for (int n = 1; n <= 6; n++) {
        const unsigned int mask = 0x80000000u >> n;
        const bool open = (g_rebirthBank12[0] & mask) != 0;
        const bool inside = Flg_ck((int)&g_roomItemsFlags, s_chestFlag[n - 1]) != 0;
        if (open && inside) g_rebirthBank14[0] |= mask;
        else g_rebirthBank14[0] &= ~mask;
    }
}

static void pz_room(void);
void Rebirth_PuzzleRoom(void)
{
    s_pzMain = NULL;
    s_pzMsgCount = 0;
    s_pzObjFrom = 9;
    s_pzObjTo = 0;
    s_pzItemShown = false;
    // the last room's copies: its events, messages and models went with it
    free(s_pzWork);
    s_pzWork = NULL;
    s_pzWorkSize = 0;
    if (!Rebirth_Active() || g_knifeMode != 0) return;
    if (pz_file()) pz_room();
    pz_file_done();
}

static void pz_room(void)
{
    pz_chest_flags();
    const int who = g_SelectedCharactedId & 1;
    const int records = pz_rd16(s_pzFile + 4), models = pz_rd16(s_pzFile + 6);
    const unsigned char* rec = NULL;
    unsigned int recSize = 0;
    unsigned char shownItem = 0;
    for (int i = 0; i < records; i++) {
        const unsigned char* e = s_pzFile + 8 + i * 12;
        if (e[0] != g_stageId || e[1] != g_roomId || (e[2] != 2 && e[2] != who)) continue;
        shownItem = e[3];
        rec = s_pzFile + pz_rd32(e + 4);
        recSize = pz_rd32(e + 8);
        break;
    }
    if (rec == NULL) return;
    s_pzWork = (unsigned char*)malloc(PZ_WORK);
    if (s_pzWork == NULL || recSize > PZ_WORK / 2) return;
    s_pzWorkSize = PZ_WORK;
    memcpy(s_pzWork, rec, recSize);             // relocated and processed in place: a fresh copy each time
    unsigned char* r = s_pzWork;
    const unsigned int initLen = pz_rd16(r), mainLen = pz_rd16(r + 2);
    const int nEvents = r[4], nMsgs = r[5], nModels = r[6], nRelocs = r[7], nPatches = r[8];
    unsigned char* init = r + 10;
    unsigned char* mainChain = init + initLen;
    unsigned char* p = mainChain + mainLen;
    unsigned char* events[32];
    for (int i = 0; i < nEvents && i < 32; i++) {
        const unsigned int n = pz_rd16(p);
        events[i] = p + 2;
        p += 2 + n + (n & 1);
    }
    for (int i = 0; i < nMsgs && i < 16; i++) {
        const unsigned int n = pz_rd16(p);
        s_pzMsg[i] = p + 2;
        p += 2 + n + (n & 1);
    }
    s_pzMsgCount = nMsgs < 16 ? nMsgs : 16;
    unsigned char* modelList = p;
    p += nModels * 4;
    // the room's events, then the DS's
    int roomEvents = 0;
    unsigned char** own = (unsigned char**)g_RoomEventScripts;
    while (own != NULL && own[roomEvents] != NULL && roomEvents < 96 - 33) {
        s_pzEvents[roomEvents] = own[roomEvents];
        roomEvents++;
    }
    for (int i = 0; i < nEvents && i < 32; i++) s_pzEvents[roomEvents + i] = events[i];
    s_pzEvents[roomEvents + (nEvents < 32 ? nEvents : 32)] = NULL;
    g_RoomEventScripts = (unsigned char*)s_pzEvents;
    // relocations: event numbers after the room's, messages from 0x3F down
    for (int i = 0; i < nRelocs; i++, p += 4) {
        const int kind = p[0], where = p[1];
        const unsigned int off = pz_rd16(p + 2);
        if (where >= 2 && where - 2 >= nEvents) continue;
        unsigned char* base = where == 0 ? init : where == 1 ? mainChain : events[where - 2];
        if (kind == 0) base[off] = (unsigned char)(base[off] + roomEvents);
        else base[off] = (unsigned char)((base[off] & 0xC0) | (0x3F - (base[off] & 0x3F)));
    }
    // the room's own per-update lines the DS keeps to Classic: each if made to
    // test CLASSIC (bank 5 0x2E clear, false here) over its whole length, so
    // the game jumps past it (the room file is loaded afresh on each entry)
    for (int i = 0; i < nPatches; i++, p += 8) {
        const unsigned int off = pz_rd16(p + 2), len = pz_rd16(p + 4);
        if (p[0] == 2) {                            // our event `off` runs the DS's event `len` instead
            if ((int)off < roomEvents && (int)len < nEvents && len < 32) s_pzEvents[off] = events[len];
            continue;
        }
        if (p[0] == 3) {                            // our event `off`'s voice_play at `len` speaks the DS's recording
            const unsigned int id = pz_rd16(p + 6);
            if ((int)off < roomEvents) {
                unsigned char* b = own[off] + len;
                if (b[0] == 0x1E) { b[2] = (unsigned char)id; b[3] = (unsigned char)(id >> 8); }
            }
            continue;
        }
        if (p[0] != 1 || g_RdtPointer->scd_opcodes == NULL || len < 6 || len > 257) continue;
        unsigned char* b = g_RdtPointer->scd_opcodes + off;
        if (b[0] != 0x01) continue;
        b[1] = (unsigned char)(len - 2);
        b[2] = 0x04; b[3] = 0x05; b[4] = 0x2E; b[5] = 0x01;
    }
    // object models past the room's own
    const int ownObjects = g_RdtPointer->omodel_slot_count;
    const int* ownPairs = (const int*)g_RdtPointer->object_models;
    memset(s_pzObjPairs, 0, sizeof(s_pzObjPairs));
    for (int i = 0; i < ownObjects && i < 9; i++) {
        s_pzObjPairs[i * 2] = ownPairs[i * 2];
        s_pzObjPairs[i * 2 + 1] = ownPairs[i * 2 + 1];
    }
    unsigned char* copy = s_pzWork + ((recSize + 3) & ~3u);
    for (int i = 0; i < nModels; i++) {
        const int slot = modelList[i * 4], m = (int)pz_rd16(modelList + i * 4 + 2);
        if (slot < ownObjects || slot >= 9 || m >= models) continue;
        const unsigned char* me = s_pzFile + 8 + records * 12 + m * 16;
        const unsigned int to = pz_rd32(me), tn = pz_rd32(me + 4), io = pz_rd32(me + 8), in = pz_rd32(me + 12);
        if ((unsigned int)(copy - s_pzWork) + tn + in + 8 > PZ_WORK) break;
        memcpy(copy, s_pzFile + to, tn);
        s_pzObjPairs[slot * 2] = (int)(uintptr_t)copy;
        copy += (tn + 3) & ~3u;
        memcpy(copy, s_pzFile + io, in);
        s_pzObjPairs[slot * 2 + 1] = (int)(uintptr_t)copy;
        copy += (in + 3) & ~3u;
        memset(s_pzObjRec[slot], 0, 0xa4);
        g_omodel_table[slot] = s_pzObjRec[slot];
        if (slot < s_pzObjFrom) s_pzObjFrom = slot;
        if (slot + 1 > s_pzObjTo) s_pzObjTo = slot + 1;
    }
    g_RdtPointer->object_models = (unsigned char*)s_pzObjPairs;
    // item slot 7: a chest's hidden item (an empty model), or the PC's model
    // of an item that is seen (the clock's shells)
    memset(s_pzItemPairs, 0, sizeof(s_pzItemPairs));
    const int* ownItems = (const int*)g_RdtPointer->item_models;
    for (int i = 0; i < g_RdtPointer->item_count && i < 7; i++) {
        s_pzItemPairs[i * 2] = ownItems[i * 2];
        s_pzItemPairs[i * 2 + 1] = ownItems[i * 2 + 1];
    }
    if (shownItem != 0) {
        unsigned int tmd = 0, tim = 0;
        const unsigned int used = (unsigned int)(copy - s_pzWork);
        if (Rebirth_ItemModel(shownItem, copy, PZ_WORK - used, &tmd, &tim)) {
            s_pzItemPairs[7 * 2] = (int)tmd;
            s_pzItemPairs[7 * 2 + 1] = (int)tim;
            s_pzItemShown = true;
            extern unsigned int Rebirth_ItemModelBytes(void);
            copy += (Rebirth_ItemModelBytes() + 3) & ~3u;
        }
    }
    // The copy cut down to what it holds. A block made smaller stays where it
    // is (KOS's realloc splits it and frees the rest), so everything pointing
    // into it still does.
    {
        const unsigned int used = (unsigned int)(copy - s_pzWork);
        unsigned char* const fit = (unsigned char*)realloc(s_pzWork, used);
        if (fit == s_pzWork) s_pzWorkSize = used;
        else if (fit != NULL) plat_fatal("The Rebirth puzzle room's copy moved");
    }
    memset(s_pzItemRec, 0, sizeof(s_pzItemRec));
    g_item_model_table[7] = s_pzItemRec;
    unsigned char* const savedItems = g_RdtPointer->item_models;
    g_RdtPointer->item_models = (unsigned char*)s_pzItemPairs;
    run_command_functions(init);
    g_RdtPointer->item_models = savedItems;
    if (mainLen > 2) s_pzMain = mainChain;
}

// After the room's own per-update script (GameLoop).
void Rebirth_PuzzleRoomUpdate(void)
{
    if (s_pzMain != NULL && Rebirth_Active()) run_command_functions(s_pzMain);
}

// set_message_display (RoomInit.cpp): a room message the puzzle brought.
const unsigned char* Rebirth_PuzzleMessage(int index)
{
    const int k = 0x3F - index;
    if (!Rebirth_Active() || k < 0 || k >= s_pzMsgCount) return NULL;
    return s_pzMsg[k];
}

// render_room_objects (TmdRenderer.cpp): item slot 7 when it has a model.
unsigned char* Rebirth_PuzzleItem(void)
{
    if (!s_pzItemShown || g_RdtPointer->item_count > 7 || g_item_model_table[7] != s_pzItemRec) return NULL;
    return s_pzItemRec;
}

// render_room_objects (TmdRenderer.cpp): the extra object slots.
unsigned char* Rebirth_PuzzleObject(int slot)
{
    if (slot < s_pzObjFrom || slot >= s_pzObjTo || slot >= 9 || g_omodel_table[slot] != s_pzObjRec[slot]) return NULL;
    return s_pzObjRec[slot];
}

#endif
