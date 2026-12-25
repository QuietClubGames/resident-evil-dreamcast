// ============================================================================
// RebirthInventory.cpp - port addition (RE1DC_DIRECT_OPENING_TEST).
//
// REBIRTH MODE's status screen looks like Deadly Silence's lower-screen
// inventory (the owner's mock-up D, Research/DS_Rebirth/mockups): the DS's
// own pictures, taken from melonDS captures by
// dreamcast/tools/ds/rebirth_inventory.py into REBIRTH/RBINV.BIN and scaled
// 1.25 to fill the 320x240 screen. This file only owns those pictures; what
// goes where (the items, cursor, commands, ECG) is the PC menu's own logic in
// MainMenu.cpp, which draws them here instead of over its own frame.
//
// RBINV.BIN: "RBIV", u16 piece count, u16 0, the background (512x256 RGBA,
// the screen at 0,0), the pieces (512x256 RGBA), then per piece u16 u, v, w,
// h and s16 x, y (its place on the 320x240 screen).
//
// The items in the boxes are the DS's own pictures too (RebirthInv_Icons*,
// below): REBIRTH/RBICONS.BIN, taken off the cartridge by
// dreamcast/tools/ds/rebirth_item_icons.py.
// ============================================================================
#include "../Globals.h"
#include "FileLoader.h"
#include "../system/AssetPath.h"
#include "../platform/platform.h"
#include "SpriteRenderer.h"
#include "../marni/MarniSystem.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include "../../dreamcast/port/texture_convert.h"   // Re1DcIndexedSource

#ifdef RE1DC_DIRECT_OPENING_TEST

#define RBINV_BG_SLOT     236          // clear of the knife fight's 224/247.., the slides' 240.. and the Tyrant's 249
#define RBINV_PIECE_SLOT  237
#define RBINV_PAGE_BYTES  (512 * 256 * 4)
#define RBINV_MAX_PIECES  32

struct RbPiece { unsigned short u, v, w, h; short x, y; };

static int s_state = 0;                 // 0 not tried, 1 loaded, -1 missing, -2 short of memory this time
static RbPiece s_piece[RBINV_MAX_PIECES];
static int s_pieces = 0;

// The pages go straight from the disc into video memory a band of rows at a
// time (Re1DcCreateTextureBanded): the whole 1 MB file in one buffer, or even
// one 512 KB page, is more than the heap of a loaded room has in one piece,
// and then the PC's screen showed for the rest of the game. Short of memory
// or video memory, it is tried again the next time the screen opens; a
// missing or wrong file is not.
unsigned int Re1DcCreateTextureBanded(int width, int height, int band, int format,
                                      bool (*rows)(void* ctx, int y, int count, uint8_t* rgba), void* ctx);

struct RbPageRead { int file; size_t at; };

static bool rbinv_rows(void* ctx, int y, int count, uint8_t* rgba)
{
    const RbPageRead* r = (const RbPageRead*)ctx;
    return plat_file_read_at(r->file, r->at + (size_t)y * 512 * 4, rgba, (size_t)count * 512 * 4);
}

// `format`: what the texture converter makes of the page, read once (the
// background's alpha is only 0 or 255: ARGB1555; the pieces' has 138 levels:
// ARGB4444 - REBIRTH/RBINV.BIN from rebirth_inventory.py).
static bool rbinv_page_from(int slot, int file, size_t at, Re1DcTextureFormat format)
{
    RbPageRead r = { file, at };
    const MarniHandle srv = Re1DcCreateTextureBanded(512, 256, 16, format, rbinv_rows, &r);
    if (srv == MARNI_NULL_HANDLE) return false;
    g_TexturePageSRV[slot] = srv;
    g_TexturePageWidth[slot] = 512;
    g_TexturePageHeight[slot] = 256;
    g_TexturePageBpp[slot] = 32;
    return true;
}

static void rbinv_page_free(int slot)
{
    if (g_TexturePageSRV[slot] != MARNI_NULL_HANDLE && Marni_DX() != NULL)
        Marni_DX()->DestroyTexture(g_TexturePageSRV[slot]);
    g_TexturePageSRV[slot] = MARNI_NULL_HANDLE;
    g_TexturePageWidth[slot] = 0;
    g_TexturePageHeight[slot] = 0;
    g_TexturePageBpp[slot] = 0;
}

extern unsigned char g_totalInventorySlots;     // MainMenu.cpp
static int s_bgSix = -1;                // the background in RBINV_BG_SLOT: 0 eight boxes, 1 six, -1 none
static bool s_bgTried = false;          // a change of it failed while the screen is open

// The background for the character's box count: the DS draws a six-slot
// character's screen on one of its own (0x20c2844 picks by count == 8),
// REBIRTH/RBINV6.BIN; the eight-slot one is RBINV.BIN's. Made again only when
// the count changes.
static bool rbinv_background(void)
{
    const int six = g_totalInventorySlots != 8;
    if (s_bgSix == six) return true;
    if (s_bgTried) return false;
    s_bgTried = true;
    rbinv_page_free(RBINV_BG_SLOT);
    s_bgSix = -1;
    char resolved[260];
    size_t size = 0;
    const int file = plat_file_open_read(ResolveAssetRoot(six ? GAME_DATA_ROOT "rebirth\\rbinv6.bin" : GAME_DATA_ROOT "rebirth\\rbinv.bin",
                                                          resolved, sizeof(resolved)), &size);
    if (file < 0) return false;
    unsigned char head[8];
    const bool ok = size >= 8 + RBINV_PAGE_BYTES && plat_file_read_at(file, 0, head, 8) &&
                    memcmp(head, six ? "RBI6" : "RBIV", 4) == 0 &&
                    rbinv_page_from(RBINV_BG_SLOT, file, 8, RE1DC_ARGB1555);
    plat_file_close(file);
    if (ok) {
        s_bgSix = six;
        s_bgTried = false;
    }
    return ok;
}

bool RebirthInv_Ready(void)
{
    if (s_state == 1) return rbinv_background();
    if (s_state != 0) return false;
    s_state = -1;
    char resolved[260];
    size_t size = 0;
    const int file = plat_file_open_read(ResolveAssetRoot(GAME_DATA_ROOT "rebirth\\rbinv.bin", resolved, sizeof(resolved)), &size);
    if (file < 0) return false;
    unsigned char head[8];
    if (size < 8 + 2 * RBINV_PAGE_BYTES || !plat_file_read_at(file, 0, head, 8) || memcmp(head, "RBIV", 4) != 0) {
        plat_file_close(file);
        return false;
    }
    int pieces = *(unsigned short*)(head + 4);
    if (pieces > RBINV_MAX_PIECES) pieces = RBINV_MAX_PIECES;
    if (size < 8 + 2 * RBINV_PAGE_BYTES + pieces * sizeof(RbPiece) ||
        !plat_file_read_at(file, 8 + 2 * RBINV_PAGE_BYTES, s_piece, pieces * sizeof(RbPiece))) {
        plat_file_close(file);
        return false;
    }
    s_pieces = pieces;
    const bool ok = rbinv_page_from(RBINV_PIECE_SLOT, file, 8 + RBINV_PAGE_BYTES, RE1DC_ARGB4444);
    plat_file_close(file);
    if (ok && rbinv_background()) {
        s_state = 1;
        return true;
    }
    rbinv_page_free(RBINV_BG_SLOT);
    rbinv_page_free(RBINV_PIECE_SLOT);
    s_bgSix = -1;
    s_state = -2;                       // tried again when the screen next opens (RebirthInv_IconsFree)
    return false;
}

// One textured rectangle of a page onto the screen, in display_texture's
// ordering (key = depth*16 + 500: lower draws on top).
static void rbinv_quad(int slot, int x, int y, int w, int h, int u, int v, int uw, int vh,
                       unsigned int key, float r, float g, float b, float alpha)
{
    if (g_SpriteQueueCount >= MAX_SPRITE_COMMANDS - 1) return;
    TextureDraw* cmd = &g_SpriteCommandBuffer[g_SpriteQueueCount];
    memset(cmd, 0, sizeof(*cmd));
    cmd->type = 10;
    cmd->sortClass = SPRITE_CLASS_NORMAL;
    cmd->r = r; cmd->g = g; cmd->b = b;
    cmd->alpha = alpha;
    cmd->x0 = (short)x;
    cmd->y0 = (short)y;
    cmd->x1 = (short)(x + w - 1);
    cmd->y1 = (short)(y + h - 1);
    cmd->u0 = (unsigned short)u;
    cmd->v0 = (unsigned short)v;
    cmd->u1 = (unsigned short)(u + uw - 1);
    cmd->v1 = (unsigned short)(v + vh - 1);
    cmd->depthSort = key;
    cmd->extraFlags = slot;
    if ((g_RenderDisableFlags & 0x21) == 0) g_SpriteQueueCount++;
}

// The whole screen, behind everything - the item viewer's 3D model too
// (the >= 0x10000 commands draw before the 3D pass).
void RebirthInv_Background(void)
{
    if (s_state <= 0) return;
    rbinv_quad(RBINV_BG_SLOT, 0, 0, 320, 240, 0, 0, 320, 240, 0x10100, 1.0f, 1.0f, 1.0f, 1.0f);
}

// A piece at its own place, moved by (dx, dy).
void RebirthInv_Piece(int id, int dx, int dy, unsigned int key)
{
    if (s_state <= 0 || id < 0 || id >= s_pieces) return;
    const RbPiece& p = s_piece[id];
    rbinv_quad(RBINV_PIECE_SLOT, p.x + dx, p.y + dy, p.w, p.h, p.u, p.v, p.w, p.h, key, 1.0f, 1.0f, 1.0f, 1.0f);
}

// A piece's place on the screen.
void RebirthInv_PieceRect(int id, short* x, short* y, short* w, short* h)
{
    if (s_state <= 0 || id < 0 || id >= s_pieces) { *x = *y = *w = *h = 0; return; }
    *x = s_piece[id].x; *y = s_piece[id].y; *w = (short)s_piece[id].w; *h = (short)s_piece[id].h;
}

// Any loaded page (the portrait's) stretched onto a rectangle, tinted.
void RebirthInv_Stretch(int slot, int x, int y, int w, int h, int u, int v, int uw, int vh,
                        unsigned int key, float r, float g, float b, float alpha)
{
    rbinv_quad(slot, x, y, w, h, u, v, uw, vh, key, r, g, b, alpha);
}

// Darken a rectangle (the slots a six-slot character does not have): one
// opaque texel from the middle of the first piece, its colour multiplied to
// black, at the given alpha.
void RebirthInv_Shade(int x, int y, int w, int h, unsigned int key, float alpha)
{
    if (s_state <= 0) return;
    const RbPiece& p = s_piece[0];
    rbinv_quad(RBINV_PIECE_SLOT, x, y, w, h, p.u + p.w / 2, p.v + p.h / 2, 1, 1, key, 0.0f, 0.0f, 0.0f, alpha);
}

// Move every command queued since `mark` from a PC-sized drawing at (ox, oy)
// to (tx, ty), scaled by (sx, sy): the PC's item icons, counts and ECG are
// drawn by its own code and then put into the DS's bigger boxes.
void RebirthInv_Map(int mark, float ox, float oy, float sx, float sy, float tx, float ty)
{
    for (int i = mark; i < g_SpriteQueueCount; i++) {
        TextureDraw* c = &g_SpriteCommandBuffer[i];
        if (c->type == 10) {
            const float x0 = tx + (c->x0 - ox) * sx, x1 = tx + (c->x1 + 1 - ox) * sx;
            const float y0 = ty + (c->y0 - oy) * sy, y1 = ty + (c->y1 + 1 - oy) * sy;
            c->x0 = (short)floorf(x0 + 0.5f);
            c->y0 = (short)floorf(y0 + 0.5f);
            c->x1 = (short)(floorf(x1 + 0.5f) - 1);
            c->y1 = (short)(floorf(y1 + 0.5f) - 1);
        } else if (c->type == 11) {
            c->x0 = (short)floorf(tx + (c->x0 - ox) * sx + 0.5f);
            c->x1 = (short)floorf(tx + (c->x1 - ox) * sx + 0.5f);
            c->y0 = (short)floorf(ty + (c->y0 - oy) * sy + 0.5f);
            c->y1 = (short)floorf(ty + (c->y1 - oy) * sy + 0.5f);
        }
    }
}

// ============================================================================
// The DS's item pictures. Deadly Silence's inventory (0x20c1b68) draws each
// held item with 0x20c18b4: the item's row of 0x211de34 names a 48x32
// picture (4 bits a texel, data/cpac_2d.bin block 1) and its 16 colours
// (block 0), loaded for that box only when the box's item changes
// (0x213b89c keeps what each box holds); the box's OBJ cell puts the picture
// 2 texels left of the layout's x (block 3 entry 4, OBJ bank 12). The round
// window draws the equipped item's box again at (200, 80).
//
// RBICONS.BIN: "RBIC", u16 items (by the DS's number), u16 pictures, u16
// palettes, s8 cell x, s8 cell y, u8 width, u8 height, u16 0; per item u8 picture,
// u8 palette (0xFF: none); the pictures (width*height/2 bytes, the left
// texel in the low half); the palettes (16 u16, red in bits 0-4).
//
// Here, as on the DS, only the held items' pictures are made: up to eight,
// each with its own sixteen colours, in one 8-bit 128x128 page (slot
// RBINV_ICON_SLOT, 32 KB of video memory once converted), made again when a
// box's item changes. The file (40 KB) stays loaded while the screen is
// open; RebirthInv_IconsFree (the menu's close) lets both go.
// ============================================================================
#define RBINV_ICON_SLOT   238          // next to the screen's own 236/237
#define RBICON_PAGE       128
#define RBICON_PLACES     8
#define RBICON_W          48
#define RBICON_H          32
#define RBICON_FILE_MAX   (48 * 1024)

static unsigned char* s_iconFile = NULL;
static int s_iconState = 0;             // 0 not tried, 1 loaded, -1 missing
static unsigned char s_iconHeld[RBICON_PLACES];  // the DS item each place holds (0 none)
static bool s_iconPage = false;         // the page is made
static bool s_iconFailed = false;       // it could not be made: the PC's pictures until the screen closes

// The DS's number for one of our items, 0 for none. A Rebirth game is an
// Arrange one, whose numbers are the Director's Cut's but for the Lockpick
// and the first Moon Crest half, which the port swaps (arrange.py DC_ITEMS,
// MenuData.cpp Re1DcApplyArrangeHalves): ours 0x31 is the DS's 0x0D, ours
// 0x0D (a half) the DS's 0x31. Item 4 is the DS's custom handgun only while
// it is Arrange's handgun; the PC's own items 4 and 0x0D (the Python with
// dum-dums, its rounds) have no DS picture.
static unsigned char rbicon_ds_item(unsigned char item)
{
    if (item == 0x31) return 0x0D;
    if (item == 0x0D) return Re1DcArrangeHalfA(item) ? 0x31 : 0;
    if (item == 0x04 && !Re1DcArrangeHandgunActive()) return 0;
    if (item == 0x32 && g_arrangeMode == 0) return 0;
    return item;
}

static bool rbicon_file(void)
{
    if (s_iconState != 0) return s_iconState > 0;
    s_iconState = -1;
    s_iconFile = (unsigned char*)malloc(RBICON_FILE_MAX);
    if (s_iconFile == NULL) return false;
    const size_t got = LoadFileBounded(GAME_DATA_ROOT "rebirth\\rbicons.bin", s_iconFile, RBICON_FILE_MAX);
    if (got == 0xFFFFFFFFu || got < 16 || memcmp(s_iconFile, "RBIC", 4) != 0 ||
        s_iconFile[12] != RBICON_W || s_iconFile[13] != RBICON_H) {
        free(s_iconFile);
        s_iconFile = NULL;
        return false;
    }
    s_iconState = 1;
    return true;
}

// An item's picture and colours in the file, false for none.
static bool rbicon_lookup(unsigned char dsItem, const unsigned char** pixels, const unsigned short** colours)
{
    const unsigned short items = *(unsigned short*)(s_iconFile + 4);
    const unsigned short pictures = *(unsigned short*)(s_iconFile + 6);
    const unsigned short palettes = *(unsigned short*)(s_iconFile + 8);
    if (dsItem == 0 || dsItem >= items) return false;
    const unsigned char pic = s_iconFile[16 + dsItem * 2], pal = s_iconFile[17 + dsItem * 2];
    if (pic >= pictures || pal >= palettes) return false;
    const unsigned char* base = s_iconFile + 16 + items * 2;
    *pixels = base + pic * (RBICON_W * RBICON_H / 2);
    *colours = (const unsigned short*)(base + pictures * (RBICON_W * RBICON_H / 2) + pal * 32);
    return true;
}

// Make the page for the boxes' items (`pairs`: item, count per box).
void RebirthInv_IconsSync(const unsigned char* pairs, int count)
{
    if (s_iconFailed || !rbicon_file()) return;
    unsigned char want[RBICON_PLACES];
    bool same = s_iconPage;
    for (int i = 0; i < RBICON_PLACES; i++) {
        const unsigned char* px;
        const unsigned short* pal;
        want[i] = i < count ? rbicon_ds_item(pairs[i * 2]) : 0;
        if (want[i] != 0 && !rbicon_lookup(want[i], &px, &pal)) want[i] = 0;
        if (want[i] != s_iconHeld[i]) same = false;
    }
    if (same) return;

    // place i at (64 * (i & 1), 32 * (i >> 1)), its colours at i*16+1..15;
    // texel 0 is the see-through one everywhere
    unsigned char* page = (unsigned char*)malloc(RBICON_PAGE * RBICON_PAGE);
    if (page == NULL) { s_iconFailed = true; return; }
    uint32_t clut[256];
    memset(page, 0, RBICON_PAGE * RBICON_PAGE);
    memset(clut, 0, sizeof(clut));
    for (int i = 0; i < RBICON_PLACES; i++) {
        const unsigned char* px;
        const unsigned short* pal;
        s_iconHeld[i] = want[i];
        if (want[i] == 0 || !rbicon_lookup(want[i], &px, &pal)) continue;
        for (int c = 1; c < 16; c++) {
            const unsigned short v = pal[c];
            const uint32_t r = (v & 31) * 255 / 31, g = ((v >> 5) & 31) * 255 / 31, b = ((v >> 10) & 31) * 255 / 31;
            clut[i * 16 + c] = 0xFF000000u | (b << 16) | (g << 8) | r;
        }
        unsigned char* dst = page + (RBICON_H * (i >> 1)) * RBICON_PAGE + 64 * (i & 1);
        for (int y = 0; y < RBICON_H; y++) {
            for (int x = 0; x < RBICON_W; x++) {
                const unsigned char b = px[y * (RBICON_W / 2) + (x >> 1)];
                const unsigned char t = (x & 1) ? (b >> 4) : (b & 15);
                dst[y * RBICON_PAGE + x] = t ? (unsigned char)(i * 16 + t) : 0;
            }
        }
    }
    Re1DcIndexedSource source = { page, clut };
    MarniDX* dx = Marni_DX();
    bool ok = false;
    if (dx != NULL && g_TexturePageSRV[RBINV_ICON_SLOT] != MARNI_NULL_HANDLE)
        ok = dx->UpdateTexturePixels(g_TexturePageSRV[RBINV_ICON_SLOT], &source, RBICON_PAGE, RBICON_PAGE, 8) != 0;
    if (!ok) {
        // still in this frame's draws: DestroyTexture lets it go after them
        if (dx != NULL && g_TexturePageSRV[RBINV_ICON_SLOT] != MARNI_NULL_HANDLE)
            dx->DestroyTexture(g_TexturePageSRV[RBINV_ICON_SLOT]);
        g_TexturePageSRV[RBINV_ICON_SLOT] = MARNI_NULL_HANDLE;
        MarniHandle srv = MARNI_NULL_HANDLE;
        ok = MarniCreateTexture(RBICON_PAGE, RBICON_PAGE, 8, &source, &srv) && srv != MARNI_NULL_HANDLE;
        if (ok) {
            g_TexturePageSRV[RBINV_ICON_SLOT] = srv;
            g_TexturePageWidth[RBINV_ICON_SLOT] = RBICON_PAGE;
            g_TexturePageHeight[RBINV_ICON_SLOT] = RBICON_PAGE;
            g_TexturePageBpp[RBINV_ICON_SLOT] = 8;
        }
    }
    free(page);
    s_iconPage = ok;
    if (!ok) {
        memset(s_iconHeld, 0, sizeof(s_iconHeld));
        s_iconFailed = true;
    }
}

// Box `place` has a DS picture made.
bool RebirthInv_IconHas(int place)
{
    return s_iconPage && s_iconFile != NULL && place >= 0 && place < RBICON_PLACES && s_iconHeld[place] != 0;
}

// Box `place`'s DS picture, the box's OBJ at (dsX, dsY) on the DS's lower
// screen, 1.25 times bigger like the rest of it; false when it has none (the
// PC's picture is drawn instead).
bool RebirthInv_Icon(int place, int dsX, int dsY, unsigned int key)
{
    if (!RebirthInv_IconHas(place)) return false;
    const float x0 = (dsX + (signed char)s_iconFile[10]) * 1.25f, y0 = (dsY + (signed char)s_iconFile[11]) * 1.25f;
    const int x = (int)floorf(x0 + 0.5f), y = (int)floorf(y0 + 0.5f);
    const int w = (int)floorf(x0 + RBICON_W * 1.25f + 0.5f) - x, h = (int)floorf(y0 + RBICON_H * 1.25f + 0.5f) - y;
    rbinv_quad(RBINV_ICON_SLOT, x, y, w, h, 64 * (place & 1), RBICON_H * (place >> 1), RBICON_W, RBICON_H,
               key, 1.0f, 1.0f, 1.0f, 1.0f);
    return true;
}

// The screen has closed: the page and the file go.
void RebirthInv_IconsFree(void)
{
    if (g_TexturePageSRV[RBINV_ICON_SLOT] != MARNI_NULL_HANDLE && Marni_DX() != NULL)
        Marni_DX()->DestroyTexture(g_TexturePageSRV[RBINV_ICON_SLOT]);
    g_TexturePageSRV[RBINV_ICON_SLOT] = MARNI_NULL_HANDLE;
    g_TexturePageWidth[RBINV_ICON_SLOT] = 0;
    g_TexturePageHeight[RBINV_ICON_SLOT] = 0;
    g_TexturePageBpp[RBINV_ICON_SLOT] = 0;
    s_iconPage = false;
    s_iconFailed = false;
    memset(s_iconHeld, 0, sizeof(s_iconHeld));
    free(s_iconFile);
    s_iconFile = NULL;
    if (s_iconState > 0) s_iconState = 0;      // read again next time (a missing file stays missing)
    s_bgTried = false;                         // a failed change of background: tried again next time
    if (s_state == -2) s_state = 0;            // the screen pages: short of memory last time, try again
}

#endif
