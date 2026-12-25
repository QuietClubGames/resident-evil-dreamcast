// KOS/PVR implementation of the PC engine's MarniDX drawing boundary.
// This is an isolated live-engine target; the replay CDI uses its old renderer.
#include "../../src/marni/MarniDX.h"
#include "../../src/Globals.h"
#include "../../src/game/Types.h"
#include "texture_convert.h"
#include "../../src/platform/platform.h"
#include <kos.h>
#include <dc/pvr.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern volatile uint32_t g_Re1DcPvrPhase;
extern volatile uint32_t g_Re1DcTextureFailCount;
extern volatile uint32_t g_Re1DcLastVramFree;

namespace {
constexpr int kWidth = 640;
constexpr int kHeight = 480;
constexpr int kMaxTextures = 2048;
// One frame's geometry has to fit the PowerVR tile accelerator's vertex
// buffer (pvr_init_params_t::vertex_buf_size below). KOS only dbglog()s an
// ASIC_EVT_PVR_ISP_OUTOFMEM overflow, and an emulator does not model it, so a
// frame that exceeds the buffer loses polygons on real hardware only.
//
// Every triangle is submitted as its own three-vertex strip. The TA stores a
// strip as three parameter words (ISP/TSP, TSP, texture control) followed by
// six words per vertex for this vertex type (x, y, z, u, v, packed colour, no
// offset colour): 12 + 3 * 24 = 84 bytes. That figure comes from the hardware
// documentation, not from a measurement on this build - the diagnostic
// overlay shows the TA's own measured peak (pvr_get_stats) beside the peak
// budgeted here, and the two should agree. If the measured value is larger,
// raise this constant.
//
// The queue is sized from the same budget, so it can never accept more than
// the hardware holds, and it is allocated once at start-up instead of growing
// (and fragmenting the heap) as scenes get busier.
constexpr size_t kVertexBufferBytes = 512 * 1024;
constexpr size_t kTaBytesPerTriangle = 12 + 3 * 24;
constexpr size_t kTaReserveBytes = 1024; // end-of-list markers, safety margin
constexpr int kMaxTriangles =
    (int)((kVertexBufferBytes - kTaReserveBytes) / kTaBytesPerTriangle);
constexpr size_t kQueuedBytesPerTriangle = 3 * sizeof(pvr_vertex_t);

struct TextureSlot {
    pvr_ptr_t vram;
    int width, height, paddedWidth, paddedHeight;
    // Source texel held at VRAM texel (0, 0): non-zero when the converter
    // trimmed a transparent border (see re1dc_prepare_texture).
    int cropX, cropY;
    uint32_t format;
    unsigned int opaquePercent;
    // Extent of the source rectangle in VRAM, and whether it was imposed by
    // the caller (Re1DcSetNextTextureRegion). Texels outside an imposed
    // rectangle were never uploaded, so users must be checked against it;
    // outside a trimmed one they are transparent and need no check.
    int keptWidth, keptHeight;
    bool exactRegion;
};

// One-shot instructions for the next CreateTexture call, set by the model
// texture code around the driver call that reaches it.
struct NextTextureHint {
    bool region;
    int x, y, width, height;
    MarniHandle replace;   // re-upload under this live handle instead of a new one
};
static NextTextureHint s_nextTexture = {};

struct TextureEvent {
    uint32_t sequence, handle, bytes;
    uint16_t width, height;
    int16_t pageSlot;
    char kind;
};
static TextureEvent s_textureEvents[12] = {};
static uint32_t s_textureEventSequence = 0;

static int page_owner(MarniHandle handle) {
    for(int i = 0; i < 256; ++i)
        if(g_TexturePageSRV[i] == handle) return i;
    return -1; // model, font, background, or a page not yet assigned
}

static void record_texture_event(char kind, MarniHandle handle,
                                 const TextureSlot &slot) {
    TextureEvent &event = s_textureEvents[s_textureEventSequence % 12];
    event.sequence = ++s_textureEventSequence;
    event.handle = handle;
    event.bytes = (uint32_t)slot.paddedWidth * slot.paddedHeight * 2;
    event.width = (uint16_t)slot.width;
    event.height = (uint16_t)slot.height;
    event.pageSlot = (int16_t)page_owner(handle);
    event.kind = kind;
}

// A queued triangle is three wire-format vertices (in Impl::vertices, which
// pvr_prim() reads straight through the store queues) plus this 16-byte
// material record in a parallel array.
struct DrawState {
    pvr_ptr_t texture;
    uint32_t format;
    uint16_t textureWidth, textureHeight;
    uint8_t list, filter, blend, depthBits; // depthBits: 1 = test, 2 = write
};
static_assert(sizeof(pvr_vertex_t) == 32,
              "Queued PVR vertices must stay one 32-byte store-queue block");
static_assert(sizeof(DrawState) == 16, "DrawState is compared with memcmp");

static MarniDX *s_backend = nullptr;
static unsigned int s_lastModelQueued = 0;
static unsigned int s_lastInvalidTextures = 0;
static uint32_t s_totalInvalidTextures = 0;
static uint32_t s_totalCreates = 0;
static uint32_t s_totalDestroys = 0;
static uint32_t s_liveBytes = 0;
static uint32_t s_peakLiveBytes = 0;
static uint32_t s_retiredBytes = 0;
static uint32_t s_allocNoSlot = 0;
static uint32_t s_allocNoSpace = 0;
static uint32_t s_allocRejected = 0;
static uint32_t s_allocConvertFailed = 0;
static uint32_t s_lastPvrWaitMs = 0;
static uint32_t s_lastPvrSubmitMs = 0;
static uint32_t s_lastPvrListCalls[3] = {};
static uint32_t s_trimmedBytes = 0;         // VRAM not spent on transparent borders (live)
static uint32_t s_droppedTriangles = 0;     // refused: frame budget exhausted
static uint32_t s_peakTaBytes = 0;          // largest budgeted frame so far
static uint32_t s_lastOpaqueUnderlays = 0;  // 2D fills promoted to the OP list
static uint32_t s_lastOrderedModels = 0;    // cutout model triangles kept in order
static unsigned int s_lastFullScreenCount = 0;
static unsigned int s_lastFullScreenColor = 0;
static unsigned int s_lastFullScreenTexture = 0;
static bool s_inTmdSubmission = false;
static unsigned int s_modelDrawInfo[4] = {};
static unsigned int s_lastModelDrawInfo[4] = {};

static int byte_color(float channel) {
    int value = (int)(channel * 255.0f + 0.5f);
    return value < 0 ? 0 : (value > 255 ? 255 : value);
}

static uint32_t vertex_color(const float *channels) {
    return ((uint32_t)byte_color(channels[3]) << 24) |
           ((uint32_t)byte_color(channels[0]) << 16) |
           ((uint32_t)byte_color(channels[1]) << 8) |
           (uint32_t)byte_color(channels[2]);
}

static uint32_t pvr_format(Re1DcTextureFormat format) {
    if(format == RE1DC_RGB565) return PVR_TXRFMT_RGB565;
    if(format == RE1DC_ARGB1555) return PVR_TXRFMT_ARGB1555;
    return PVR_TXRFMT_ARGB4444;
}

// What a width x height image costs when uploaded whole (power-of-two padded,
// 16 bits per texel) - the baseline for the trimming statistic.
static uint32_t full_padded_bytes(int width, int height) {
    uint32_t w = 8, h = 8;
    while((int)w < width) w <<= 1;
    while((int)h < height) h <<= 1;
    return w * h * 2;
}

static bool same_material(const DrawState &a, const DrawState &b) {
    return memcmp(&a, &b, sizeof(DrawState)) == 0;
}
}

unsigned int Re1DcLastModelQueued(void) { return s_lastModelQueued; }
unsigned int Re1DcLastInvalidTextures(void) { return s_lastInvalidTextures; }
void Re1DcLastPvrTimings(uint32_t *waitMs, uint32_t *submitMs,
                         uint32_t *listCalls) {
    if(waitMs) *waitMs = s_lastPvrWaitMs;
    if(submitMs) *submitMs = s_lastPvrSubmitMs;
    if(listCalls) memcpy(listCalls, s_lastPvrListCalls, sizeof(s_lastPvrListCalls));
}
void Re1DcLastFullScreen(unsigned int *count, unsigned int *color,
                         unsigned int *texture) {
    if(count) *count = s_lastFullScreenCount;
    if(color) *color = s_lastFullScreenColor;
    if(texture) *texture = s_lastFullScreenTexture;
}
void Re1DcSetTmdSubmission(bool active) { s_inTmdSubmission = active; }


// The PowerVR's own error events, counted since boot for the overlay: ISP
// out of memory, strip buffer halt, object list (OPB) out of memory, TA
// input error, TA input overflow. On a console each loses polygons without
// any other sign; emulators do not raise them.
static volatile uint32_t s_pvrErrors[5];
static void count_pvr_error(uint32_t code, void *) {
    switch(code) {
    case ASIC_EVT_PVR_ISP_OUTOFMEM:     ++s_pvrErrors[0]; break;
    case ASIC_EVT_PVR_STRIP_HALT:       ++s_pvrErrors[1]; break;
    case ASIC_EVT_PVR_OPB_OUTOFMEM:     ++s_pvrErrors[2]; break;
    case ASIC_EVT_PVR_TA_INPUT_ERR:     ++s_pvrErrors[3]; break;
    case ASIC_EVT_PVR_TA_INPUT_OVERFLOW: ++s_pvrErrors[4]; break;
    }
}
static void watch_pvr_errors() {
    static const uint16_t events[5] = {
        ASIC_EVT_PVR_ISP_OUTOFMEM, ASIC_EVT_PVR_STRIP_HALT,
        ASIC_EVT_PVR_OPB_OUTOFMEM, ASIC_EVT_PVR_TA_INPUT_ERR,
        ASIC_EVT_PVR_TA_INPUT_OVERFLOW,
    };
    for(int i = 0; i < 5; ++i) {
        asic_evt_set_handler(events[i], count_pvr_error, nullptr);
        asic_evt_enable(events[i], ASIC_IRQ_DEFAULT);
    }
}
void Re1DcPvrErrors(uint32_t out[5]) {
    for(int i = 0; i < 5; ++i) out[i] = s_pvrErrors[i];
}
// Frame-budget and draw-order counters for the opt-in hardware overlay.
// out[0] bytes the TA used for its largest frame (KOS statistic, measured)
// out[1] vertex-buffer bytes available per frame
// out[2] largest frame as budgeted by this backend
// out[3] triangles refused since boot because a frame was full
// out[4] opaque 2D fills moved beneath the 3D pass last frame
// out[5] cutout model triangles kept in submission order last frame
// VRAM currently saved by not uploading transparent texture borders or the
// unused half of a two-palette model page.
uint32_t Re1DcTrimmedTextureBytes(void) { return s_trimmedBytes; }

// Upload only this rectangle of the next texture created. See
// Re1DcArmPaletteRegion (ObjectManager.cpp) for the one caller and why it is
// entitled to; CMarniDirect3DTMD::Create verifies every user afterwards.
void Re1DcSetNextTextureRegion(int x, int y, int width, int height) {
    s_nextTexture.region = true;
    s_nextTexture.x = x;
    s_nextTexture.y = y;
    s_nextTexture.width = width;
    s_nextTexture.height = height;
}
// Make the next texture created replace the pixels of a live handle, whole.
// Everything already holding that handle keeps working.
void Re1DcSetNextTextureReplaces(unsigned int handle) {
    s_nextTexture = {};
    s_nextTexture.replace = (MarniHandle)handle;
}
void Re1DcClearNextTextureHint(void) { s_nextTexture = {}; }
static uint32_t s_regionFallbacks = 0;
uint32_t Re1DcTextureRegionFallbacks(void) { return s_regionFallbacks; }
void Re1DcRenderBudgetStats(uint32_t out[6]) {
    if(!out) return;
    pvr_stats_t stats;
    memset(&stats, 0, sizeof(stats));
    pvr_get_stats(&stats);
    out[0] = (uint32_t)stats.vtx_buffer_used_max;
    out[1] = (uint32_t)kVertexBufferBytes;
    out[2] = s_peakTaBytes;
    out[3] = s_droppedTriangles;
    out[4] = s_lastOpaqueUnderlays;
    out[5] = s_lastOrderedModels;
}
void Re1DcLastModelDrawInfo(unsigned int* out) {
    if(out) memcpy(out, s_lastModelDrawInfo, sizeof(s_lastModelDrawInfo));
}

// A run of queued triangles with one draw state: triangles [first, first +
// count) of the frame's queue. Consecutive triangles with the same state
// share a run, so the state is stored, and compared at Present, once per
// run instead of once per triangle; Present sends each run as one header
// (when the state differs from the list's previous run) and its vertices -
// the same packets, in the same order, as walking the triangles did.
struct DrawRun {
    DrawState state;
    int first, count;
};

struct MarniDX::Impl {
    TextureSlot slots[kMaxTextures];
    pvr_vertex_t *vertices;   // callCapacity * 3, 32-byte aligned
    DrawRun *runs;            // callCapacity (one triangle per run at most)
    int runCount;
    int callCount, callCapacity;
    size_t taBytes;           // vertex-buffer bytes budgeted for this frame
    int lastInList[3];        // last queued call per hardware list, or -1
    // Painter-order bookkeeping for the fixed OP -> PT -> TR list order.
    bool opaquePrefix;        // nothing blended or 3D queued yet this frame
    bool seen3D;              // a 3D triangle has been queued this frame
    bool blendedUnderlay;     // a blended 2D quad was queued beneath the 3D
    bool maskSeen;            // a room mask was queued this frame (append_triangles_3d)
    unsigned int opaqueUnderlays, orderedModels;
    pvr_ptr_t retired[kMaxTextures];
    int retiredCount;
    MarniHandle white, font;
    int fontWidth, fontHeight;
    float clearR, clearG, clearB;
    bool ready, overflow;
    unsigned int frameNumber, modelRequested, modelQueued, invalidTextures;
    unsigned int fullScreenCount, fullScreenColor, fullScreenTexture;
};

static void log_texture_failure_context(const MarniDX::Impl *p) {
    if(!p) return;
    printf("RE1 PVR: recent texture events (C=create D=destroy, page=-1 other/unassigned)\n");
    for(unsigned int i = 0; i < 12; ++i) {
        const TextureEvent &e = s_textureEvents[(s_textureEventSequence + i) % 12];
        if(e.sequence)
            printf(" %c#%lu h=%lu %ux%u bytes=%lu page=%d\n",
                   e.kind, (unsigned long)e.sequence, (unsigned long)e.handle,
                   (unsigned)e.width, (unsigned)e.height,
                   (unsigned long)e.bytes, (int)e.pageSlot);
    }
    MarniHandle biggest[3] = {};
    for(MarniHandle h = 1; h < kMaxTextures; ++h) {
        const TextureSlot &s = p->slots[h];
        if(!s.vram) continue;
        uint32_t bytes = (uint32_t)s.paddedWidth * s.paddedHeight * 2;
        for(int k = 0; k < 3; ++k) {
            const TextureSlot &prior = p->slots[biggest[k]];
            uint32_t priorBytes = (uint32_t)prior.paddedWidth * prior.paddedHeight * 2;
            if(bytes > priorBytes) {
                for(int j = 2; j > k; --j) biggest[j] = biggest[j - 1];
                biggest[k] = h;
                break;
            }
        }
    }
    for(int i = 0; i < 3 && biggest[i]; ++i) {
        const TextureSlot &s = p->slots[biggest[i]];
        printf("RE1 PVR: large h=%lu %dx%d alloc=%lu page=%d\n",
               (unsigned long)biggest[i], s.width, s.height,
               (unsigned long)((uint32_t)s.paddedWidth * s.paddedHeight * 2),
               page_owner(biggest[i]));
    }
}

// Sample only at a room transition or once per second. "Page" means a live
// handle referenced by g_TexturePageSRV; "other" includes owned model/font
// textures, so it must not be interpreted as a leak by itself.
void Re1DcTextureStats(uint32_t out[16]) {
    if(!out) return;
    memset(out, 0, 16 * sizeof(uint32_t));
    MarniDX *backend = Marni_DX();
    if(!backend || !backend->m_pImpl) return;
    const MarniDX::Impl *p = backend->m_pImpl;
    bool pageHandle[kMaxTextures] = {};
    for(unsigned int i = 0; i < 256; ++i) {
        MarniHandle handle = g_TexturePageSRV[i];
        if(handle > 0 && handle < kMaxTextures) pageHandle[handle] = true;
    }
    for(int i = 1; i < kMaxTextures; ++i) {
        const TextureSlot &slot = p->slots[i];
        if(!slot.vram) continue;
        uint32_t bytes = (uint32_t)slot.paddedWidth * slot.paddedHeight * 2;
        ++out[0]; out[1] += bytes;
        if(pageHandle[i]) { ++out[2]; out[3] += bytes; }
    }
    out[4] = (uint32_t)p->retiredCount;
    out[5] = s_retiredBytes;
    out[6] = (uint32_t)pvr_mem_available();
    out[7] = s_totalCreates;
    out[8] = s_totalDestroys;
    out[9] = s_totalInvalidTextures;
    out[10] = s_peakLiveBytes;
    out[11] = s_allocNoSlot;
    out[12] = s_allocNoSpace;
    out[13] = s_allocRejected;
    out[14] = s_allocConvertFailed;
    out[15] = (uint32_t)p->callCapacity *
              (uint32_t)(kQueuedBytesPerTriangle + sizeof(DrawRun));
}

// What VRAM holds for a texture handle, read back from the PowerVR's memory:
// out[0] 1 if the handle has VRAM, out[1] its format (0 RGB565, 1 ARGB1555,
// 2 ARGB4444), out[2] its texels' highest alpha (0..15 for ARGB4444, 0/1
// for ARGB1555), out[3] how many texels have any alpha, out[4]/[5] its
// padded size. For the overlay: a texture that is there but blank shows here.
void Re1DcTextureProbe(unsigned int handle, uint32_t out[6]) {
    memset(out, 0, 6 * sizeof(uint32_t));
    MarniDX *backend = Marni_DX();
    if(!backend || !backend->m_pImpl || handle == 0 || handle >= (unsigned)kMaxTextures)
        return;
    const TextureSlot &slot = backend->m_pImpl->slots[handle];
    if(!slot.vram) return;
    out[0] = 1;
    out[1] = slot.format == PVR_TXRFMT_RGB565 ? 0 : slot.format == PVR_TXRFMT_ARGB1555 ? 1 : 2;
    out[4] = (uint32_t)slot.paddedWidth;
    out[5] = (uint32_t)slot.paddedHeight;
    const volatile uint16_t *texels = (const volatile uint16_t *)slot.vram;
    const int count = slot.paddedWidth * slot.paddedHeight;
    for(int i = 0; i < count; ++i) {
        const uint16_t texel = texels[i];
        const uint32_t alpha = out[1] == 2 ? (texel >> 12) : out[1] == 1 ? (texel >> 15) : 1;
        if(alpha > out[2]) out[2] = alpha;
        if(alpha) ++out[3];
    }
}

// VRAM budget at the same sampling points as Re1DcTextureStats. "Other" is
// deliberately not called a leak: it includes models, font, the white fallback,
// and any legacy handle that is not in the direct page/background tables.
void Re1DcTextureFootprint(uint32_t out[5]) {
    if(!out) return;
    memset(out, 0, 5 * sizeof(uint32_t));
    MarniDX *backend = Marni_DX();
    if(!backend || !backend->m_pImpl) return;
    const MarniDX::Impl *p = backend->m_pImpl;
    bool pageHandle[kMaxTextures] = {};
    for(unsigned int i = 0; i < 256; ++i) {
        MarniHandle handle = g_TexturePageSRV[i];
        if(handle > 0 && handle < kMaxTextures) pageHandle[handle] = true;
    }
    for(int i = 1; i < kMaxTextures; ++i) {
        const TextureSlot &slot = p->slots[i];
        if(!slot.vram) continue;
        const uint32_t padded = (uint32_t)slot.paddedWidth * slot.paddedHeight * 2;
        const uint32_t logical = (uint32_t)slot.width * slot.height * 2;
        out[0] += logical;
        if(padded > logical) out[1] += padded - logical; // a trimmed texture is smaller
        if((MarniHandle)i == g_displayImageSRV) out[2] += padded;
        else if(!pageHandle[i]) { ++out[3]; out[4] += padded; }
    }
}

// KOS pvr_wait_ready() only waits for the tile accelerator. The previous
// frame can still be sampling texture VRAM during the render phase.
// 16-bit texels into video memory in the PVR's twiddled order, as
// pvr_txr_load_ex(..., PVR_TXRLOAD_16BPP) lays them out, but a 32x32 square
// at a time: the square is twiddled in a RAM buffer and sent through the
// store queues (pvr_txr_load). KOS's own writes each texel to video memory
// on its own - a 512x256 room background took 0.21 s of every camera cut in
// the emulator (Room.cpp cut_set). In an aligned power-of-two square the
// twiddled order is one run: the square's first texel's place plus its own.
// Width and height powers of two; anything under 32 a side goes KOS's way.
static void re1dc_load_twiddled16(const uint16_t *src, pvr_ptr_t dst, int w, int h) {
    if(w < 32 || h < 32) {
        pvr_txr_load_ex((void *)src, dst, w, h, PVR_TXRLOAD_16BPP);
        return;
    }
#define RE1DC_TW(x) ( (x&1)|((x&2)<<1)|((x&4)<<2)|((x&8)<<3)|((x&16)<<4)|                       ((x&32)<<5)|((x&64)<<6)|((x&128)<<7)|((x&256)<<8)|((x&512)<<9) )
#define RE1DC_TWO(x, y) ( RE1DC_TW((y)) | (RE1DC_TW((x)) << 1) )
    static uint16_t square[32 * 32] __attribute__((aligned(32)));
    static uint16_t place[32];                  // RE1DC_TW of 0..31, x's part shifted
    static bool placed = false;
    if(!placed) {
        for(uint32_t i = 0; i < 32; ++i) place[i] = (uint16_t)RE1DC_TW(i);
        placed = true;
    }
    const uint32_t min = (uint32_t)(w < h ? w : h);
    const uint32_t mask = min - 1;
    uint16_t *const vtex = (uint16_t *)dst;
    for(int ty = 0; ty < h; ty += 32) {
        for(int tx = 0; tx < w; tx += 32) {
            const uint16_t *row = src + (size_t)ty * w + tx;
            for(int y = 0; y < 32; ++y, row += w) {
                const uint32_t py = place[y];
                for(int x = 0; x < 32; ++x)
                    square[py | (place[x] << 1)] = row[x];
            }
            const uint32_t at = RE1DC_TWO((uint32_t)tx & mask, (uint32_t)ty & mask) +
                                ((uint32_t)tx / min + (uint32_t)ty / min) * min * min;
            pvr_txr_load(square, vtex + at, sizeof(square));
        }
    }
#undef RE1DC_TWO
#undef RE1DC_TW
}

// texture_convert.cpp's next_texture_size: the power of two (8..1024) a side pads to.
static int re1dc_pow2_up(int size) {
    int result = 8;
    while(result < size && result < 1024) result <<= 1;
    return result >= size ? result : 0;
}

// The same for a picture of the PS1's 16-bit RGB555 (a room background):
// converted to RGB565 as re1dc_prepare_texture converts it (green widened
// as g * 255 / 31 >> 2) on the way into each square, the padding past the
// picture's right and bottom edges repeating its last column and row as
// that function pads it - with no full-size copy in RAM between.
static void re1dc_load_twiddled_rgb555(const uint16_t *src, int sw, int sh, pvr_ptr_t dst,
                                       int w, int h) {
#define RE1DC_TW(x) ( (x&1)|((x&2)<<1)|((x&4)<<2)|((x&8)<<3)|((x&16)<<4)|                       ((x&32)<<5)|((x&64)<<6)|((x&128)<<7)|((x&256)<<8)|((x&512)<<9) )
#define RE1DC_TWO(x, y) ( RE1DC_TW((y)) | (RE1DC_TW((x)) << 1) )
    static uint16_t square[32 * 32] __attribute__((aligned(32)));
    static uint16_t place[32];
    static uint8_t green[32];
    static bool made = false;
    if(!made) {
        for(uint32_t i = 0; i < 32; ++i) {
            place[i] = (uint16_t)RE1DC_TW(i);
            green[i] = (uint8_t)((i * 255 / 31) >> 2);
        }
        made = true;
    }
    const uint32_t min = (uint32_t)(w < h ? w : h);
    const uint32_t mask = min - 1;
    uint16_t *const vtex = (uint16_t *)dst;
    for(int ty = 0; ty < h; ty += 32) {
        for(int tx = 0; tx < w; tx += 32) {
            for(int y = 0; y < 32; ++y) {
                const int sy = ty + y < sh ? ty + y : sh - 1;
                const uint16_t *row = src + (size_t)sy * sw;
                const uint32_t py = place[y];
                for(int x = 0; x < 32; ++x) {
                    const int sx = tx + x < sw ? tx + x : sw - 1;
                    const uint32_t c = row[sx];
                    square[py | (place[x] << 1)] =
                        (uint16_t)(((c & 31) << 11) | (green[(c >> 5) & 31] << 5) | ((c >> 10) & 31));
                }
            }
            const uint32_t at = RE1DC_TWO((uint32_t)tx & mask, (uint32_t)ty & mask) +
                                ((uint32_t)tx / min + (uint32_t)ty / min) * min * min;
            pvr_txr_load(square, vtex + at, sizeof(square));
        }
    }
#undef RE1DC_TWO
#undef RE1DC_TW
}

static bool wait_for_texture_idle() {
    if(pvr_wait_ready() != 0 || pvr_wait_render_done() != 0) {
        printf("RE1 PVR: texture lifetime wait failed\n");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Movie frames (video_kos.cpp). A movie owns the screen while it plays: its
// picture lives in one 512x256 RGB565 texture, and each new frame is its own
// scene - a single full-screen quad - outside the game's draw queue.
// ---------------------------------------------------------------------------
static pvr_ptr_t s_movieTexture = nullptr;
static const int kMovieTextureWidth = 512;
static const int kMovieTextureHeight = 256;

bool Re1DcMovieSurfaceCreate(void) {
    if(!s_backend || !s_backend->m_pImpl || !s_backend->m_pImpl->ready) return false;
    if(!s_movieTexture)
        s_movieTexture = pvr_mem_malloc((size_t)kMovieTextureWidth * kMovieTextureHeight * 2);
    if(s_movieTexture)
        memset(s_movieTexture, 0, (size_t)kMovieTextureWidth * kMovieTextureHeight * 2);
    return s_movieTexture != nullptr;
}

void Re1DcMovieSurfaceDestroy(void) {
    if(!s_movieTexture) return;
    // The last movie scene may still be rendering from this texture.
    wait_for_texture_idle();
    pvr_mem_free(s_movieTexture);
    s_movieTexture = nullptr;
}

// `pixels` is width x height RGB565, at most 512x256.
void Re1DcMoviePresent(const uint16_t *pixels, int width, int height) {
    if(!s_movieTexture || !pixels || width <= 0 || height <= 0 ||
       width > kMovieTextureWidth || height > kMovieTextureHeight)
        return;
    // Do not rewrite the texture under a render that is still sampling it.
    wait_for_texture_idle();
    uint16_t *texels = (uint16_t *)s_movieTexture;
    for(int y = 0; y < height; ++y)
        memcpy(texels + (size_t)y * kMovieTextureWidth,
               pixels + (size_t)y * width, (size_t)width * 2);

    pvr_wait_ready();
    pvr_set_bg_color(0.0f, 0.0f, 0.0f);
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    {
        pvr_poly_cxt_t context;
        alignas(32) pvr_poly_hdr_t header;
        // The movies are 320x240 and the screen 640x480: each texel is
        // exactly four pixels, as the PC version shows them.
        pvr_poly_cxt_txr(&context, PVR_LIST_OP_POLY,
                         PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED,
                         kMovieTextureWidth, kMovieTextureHeight,
                         s_movieTexture, PVR_FILTER_NEAREST);
        context.gen.culling = PVR_CULLING_NONE;
        context.txr.uv_clamp = PVR_UVCLAMP_UV;
        context.depth.comparison = PVR_DEPTHCMP_ALWAYS;
        context.depth.write = PVR_DEPTHWRITE_DISABLE;
        pvr_poly_compile(&header, &context);
        pvr_prim(&header, sizeof(header));

        const float u = (float)width / (float)kMovieTextureWidth;
        const float v = (float)height / (float)kMovieTextureHeight;
        const float corner[4][4] = {
            {0.0f, 0.0f, 0.0f, 0.0f}, {640.0f, 0.0f, u, 0.0f},
            {0.0f, 480.0f, 0.0f, v},  {640.0f, 480.0f, u, v},
        };
        alignas(32) pvr_vertex_t vertex[4];
        for(int i = 0; i < 4; ++i) {
            vertex[i].flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
            vertex[i].x = corner[i][0];
            vertex[i].y = corner[i][1];
            vertex[i].z = 1.0f;
            vertex[i].u = corner[i][2];
            vertex[i].v = corner[i][3];
            vertex[i].argb = 0xffffffff;
            vertex[i].oargb = 0;
        }
        pvr_prim(vertex, sizeof(vertex));
    }
    pvr_list_finish();
    // The other two lists the backend enabled must be closed as well.
    pvr_list_begin(PVR_LIST_TR_POLY);
    pvr_list_finish();
    pvr_list_begin(PVR_LIST_PT_POLY);
    pvr_list_finish();
    pvr_scene_finish();
}

MarniDX::MarniDX() : m_pImpl(new Impl{}) {}
MarniDX::~MarniDX() { Destroy(); delete m_pImpl; }
MarniDX *Marni_DX() { return s_backend; }
MarniDX *MarniDX_Create() {
    if(!s_backend) s_backend = new MarniDX();
    return s_backend;
}
void MarniDX_DestroyGlobal() {
    delete s_backend;
    s_backend = nullptr;
}

BOOL MarniDX::Create(HWND, int, int, BOOL, int *outWidth, int *outHeight) {
    if(!m_pImpl || m_pImpl->ready) return m_pImpl && m_pImpl->ready;
    const pvr_init_params_t params = {
        {PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_32,
         PVR_BINSIZE_0, PVR_BINSIZE_16},
        // The PC renderer has already sorted room masks, shadows and actor
        // triangles into a single painter sequence. Disable PVR translucent
        // autosort or its per-tile ordering undoes that work.
        512 * 1024, 0, 0, 1, 3, 0
    };
    if(pvr_init(&params) != 0) return FALSE;
    watch_pvr_errors();
    const uint8_t white[4] = {255, 255, 255, 255};
    m_pImpl->white = CreateTexture(1, 1, 32, white, nullptr, nullptr);
    // pvr_prim() needs 32-byte-aligned source vertices. Reserve the whole
    // frame queue now: a later failure here would silently drop geometry.
    m_pImpl->vertices = (pvr_vertex_t *)memalign(
        32, (size_t)kMaxTriangles * kQueuedBytesPerTriangle);
    m_pImpl->runs = (DrawRun *)malloc(
        (size_t)kMaxTriangles * sizeof(DrawRun));
    if(!m_pImpl->white || !m_pImpl->vertices || !m_pImpl->runs) {
        free(m_pImpl->vertices);
        free(m_pImpl->runs);
        m_pImpl->vertices = nullptr;
        m_pImpl->runs = nullptr;
        pvr_shutdown();
        return FALSE;
    }
    m_pImpl->callCapacity = kMaxTriangles;
    m_pImpl->callCount = 0;
    m_pImpl->runCount = 0;
    m_pImpl->taBytes = 0;
    m_pImpl->lastInList[0] = m_pImpl->lastInList[1] = m_pImpl->lastInList[2] = -1;
    m_pImpl->opaquePrefix = true;
    m_pImpl->seen3D = m_pImpl->blendedUnderlay = m_pImpl->maskSeen = false;
    m_pImpl->ready = true;
    if(outWidth) *outWidth = kWidth;
    if(outHeight) *outHeight = kHeight;
    return TRUE;
}

void MarniDX::Destroy() {
    Impl *p = m_pImpl;
    if(!p) return;
    if(p->ready && !wait_for_texture_idle()) return;
    for(int i = 1; i < kMaxTextures; ++i) {
        if(p->slots[i].vram) pvr_mem_free(p->slots[i].vram);
        p->slots[i] = {};
    }
    for(int i = 0; i < p->retiredCount; ++i)
        pvr_mem_free(p->retired[i]);
    p->retiredCount = 0;
    s_retiredBytes = 0;
    free(p->vertices);
    free(p->runs);
    p->vertices = nullptr;
    p->runs = nullptr;
    p->runCount = 0;
    p->callCount = p->callCapacity = 0;
    if(p->ready) pvr_shutdown();
    p->ready = false;
}

BOOL MarniDX::IsReady() const { return m_pImpl && m_pImpl->ready; }
void MarniDX::GetBackBufferSize(DWORD *width, DWORD *height) const {
    if(width) *width = IsReady() ? kWidth : 0;
    if(height) *height = IsReady() ? kHeight : 0;
}
int MarniDX::ChangeDisplayMode(DWORD width, DWORD height, BOOL) {
    // The retail output is fixed at 640x480; the PC game's logical 320x240
    // resolution is scaled by MarniGetRenderScale, not a hardware mode switch.
    return IsReady() && width == kWidth && height == kHeight;
}
int MarniDX::HandleWindowMessage(HWND, UINT, WPARAM, LPARAM) { return 1; }
unsigned int MarniDX::QueryVideoMemory(BOOL) const {
    return (unsigned int)pvr_mem_available();
}
void MarniDX::EnumerateDisplayModes(DisplayModeInfo *modes, int max,
                                    int *count) {
    if(count) *count = max > 0 ? 1 : 0;
    if(modes && max > 0) modes[0] = {kWidth, kHeight, 16, 60, 0};
}
void MarniDX::EnumerateAdapters(D3DRendererInfo *renderers, int max,
                                int *count) {
    if(count) *count = max > 0 ? 1 : 0;
    if(renderers && max > 0) {
        memset(&renderers[0], 0, sizeof(renderers[0]));
        strncpy(renderers[0].name, "Dreamcast PowerVR2",
                sizeof(renderers[0].name) - 1);
    }
}

MarniHandle MarniDX::CreateTexture(int width, int height, int bpp,
                                   const void *source, int *outWidth,
                                   int *outHeight) {
    if(!m_pImpl) return MARNI_NULL_HANDLE;
    // The hint is for this call only, whatever its outcome.
    const NextTextureHint hint = s_nextTexture;
    s_nextTexture = {};
    const Re1DcTextureRegion region = {hint.x, hint.y, hint.width, hint.height};
    Re1DcTexturePixels converted;
    if(!re1dc_prepare_texture_region(width, height, bpp, source,
                                     hint.region ? &region : nullptr,
                                     &converted)) {
        ++g_Re1DcTextureFailCount;
        ++s_allocConvertFailed;
        printf("RE1 PVR: texture conversion failed %dx%d bpp=%d\n",
               width, height, bpp);
        return MARNI_NULL_HANDLE;
    }
    const size_t bytes = (size_t)converted.paddedWidth *
                         converted.paddedHeight * 2;
    const bool replacing = hint.replace != MARNI_NULL_HANDLE &&
                           hint.replace < kMaxTextures &&
                           m_pImpl->slots[hint.replace].vram != nullptr;
    MarniHandle handle = replacing ? hint.replace : MARNI_NULL_HANDLE;
    for(MarniHandle i = 1; !handle && i < kMaxTextures; ++i) {
        if(!m_pImpl->slots[i].vram) { handle = i; break; }
    }
    const size_t available = pvr_mem_available();
    pvr_ptr_t vram = handle && bytes <= available
                   ? pvr_mem_malloc(bytes) : nullptr;
    if(!vram) {
        ++g_Re1DcTextureFailCount;
        if(!handle) ++s_allocNoSlot;
        else if(bytes > available) ++s_allocNoSpace;
        else ++s_allocRejected;
        g_Re1DcLastVramFree = (uint32_t)pvr_mem_available();
        // Repeated failures can happen every frame. Report the first few and
        // then powers of two so serial output does not become the bottleneck.
        const uint32_t failures = g_Re1DcTextureFailCount;
        if(failures <= 3 || (failures & (failures - 1)) == 0) {
            printf("RE1 PVR: texture allocation rejected %dx%d bytes=%lu "
                   "available=%lu handle=%lu reason=%s\n", width, height,
                   (unsigned long)bytes, (unsigned long)available,
                   (unsigned long)handle,
                   !handle ? "slots" : bytes > available ? "space" : "allocator");
            log_texture_failure_context(m_pImpl);
        }
        free(converted.pixels);
        return MARNI_NULL_HANDLE;
    }
    re1dc_load_twiddled16(converted.pixels, vram, converted.paddedWidth,
                          converted.paddedHeight);
    RE1DC_COUNT(RE1DC_COUNTER_TEXTURES, 1);
    g_Re1DcLastVramFree = (uint32_t)pvr_mem_available();
    unsigned int opaquePercent = 0;
#ifdef RE1DC_VERBOSE_HUD
    unsigned int opaquePixels = 0;
    for(int y = 0; y < converted.cropHeight; ++y)
        for(int x = 0; x < converted.cropWidth; ++x) {
            uint16_t pixel = converted.pixels[(size_t)y * converted.paddedWidth + x];
            if(converted.format == RE1DC_RGB565 ||
               (converted.format == RE1DC_ARGB1555 && (pixel & 0x8000)) ||
               (converted.format == RE1DC_ARGB4444 && (pixel & 0xF000)))
                ++opaquePixels;
        }
    opaquePercent = (100u * opaquePixels) /
                    ((unsigned int)width * (unsigned int)height);
#endif
    free(converted.pixels);
    TextureSlot &slot = m_pImpl->slots[handle];
    if(replacing) {
        // Same handle, new pixels: release the old allocation the way
        // DestroyTexture does, since this frame's queue or the frame being
        // rendered may still sample it.
        const uint32_t oldBytes = (uint32_t)slot.paddedWidth * slot.paddedHeight * 2;
        const bool canRetire = m_pImpl->retiredCount < kMaxTextures;
        if(canRetire && (m_pImpl->callCount ||
                         (m_pImpl->ready && !wait_for_texture_idle()))) {
            m_pImpl->retired[m_pImpl->retiredCount++] = slot.vram;
            s_retiredBytes += oldBytes;
        } else {
            pvr_mem_free(slot.vram);
        }
        s_trimmedBytes -= full_padded_bytes(slot.width, slot.height) - oldBytes;
        s_liveBytes -= oldBytes;
        ++s_totalDestroys;
    }
    slot = {vram, width, height, converted.paddedWidth,
            converted.paddedHeight, converted.cropX, converted.cropY,
            pvr_format(converted.format), opaquePercent};
    slot.keptWidth = converted.cropWidth;
    slot.keptHeight = converted.cropHeight;
    slot.exactRegion = hint.region && converted.cropWidth == hint.width &&
                       converted.cropHeight == hint.height &&
                       converted.cropX == hint.x && converted.cropY == hint.y &&
                       (hint.width != width || hint.height != height);
    s_trimmedBytes += full_padded_bytes(width, height) - (uint32_t)bytes;
    ++s_totalCreates;
    s_liveBytes += (uint32_t)bytes;
    if(s_liveBytes > s_peakLiveBytes) s_peakLiveBytes = s_liveBytes;
    record_texture_event('C', handle, slot);
    if(outWidth) *outWidth = width;
    if(outHeight) *outHeight = height;
    return handle;
}

// True unless the texture holds only an imposed rectangle of its image and the
// given UV bounds (normalised over the whole image) reach a texel outside it.
// PS1 UVs are texel indices, so the last valid one is origin + extent - 1.
bool Re1DcTextureCoversUV(unsigned int handle, float u0, float v0,
                          float u1, float v1) {
    MarniDX *backend = Marni_DX();
    if(!backend || !backend->m_pImpl || !handle || handle >= kMaxTextures)
        return true;
    const TextureSlot &slot = backend->m_pImpl->slots[handle];
    if(!slot.vram || !slot.exactRegion) return true;
    const float slack = 0.01f;
    return u0 * slot.width >= slot.cropX - slack &&
           v0 * slot.height >= slot.cropY - slack &&
           u1 * slot.width <= slot.cropX + slot.keptWidth - 1 + slack &&
           v1 * slot.height <= slot.cropY + slot.keptHeight - 1 + slack;
}
void Re1DcCountTextureRegionFallback(void) { ++s_regionFallbacks; }

// A texture made from 32-bit RGBA rows handed over a band at a time, so the
// whole image is never in RAM (REBIRTH's status screen pages, 512 KB each,
// where the heap of a loaded room has no such piece). rows(ctx, y, count, rgba)
// fills `count` rows from row y; they are converted as
// re1dc_prepare_texture_region converts and twiddled straight into video
// memory as pvr_txr_load_ex does. `format` is the Re1DcTextureFormat that
// function would choose for the image (a disc read is slow and the caller
// knows its picture), or -1 to read the rows twice, the first time to choose
// it the same way. Width and height must be powers of two; nothing is
// trimmed. Returns the handle, 0 on failure.
unsigned int Re1DcCreateTextureBanded(int width, int height, int band, int format,
                                      bool (*rows)(void *ctx, int y, int count, uint8_t *rgba),
                                      void *ctx) {
    MarniDX *backend = Marni_DX();
    if(!backend || !backend->m_pImpl || !rows || band <= 0 ||
       width < 8 || height < 8 || width > 1024 || height > 1024 ||
       (width & (width - 1)) || (height & (height - 1)))
        return MARNI_NULL_HANDLE;
    uint8_t *rgba = (uint8_t *)malloc((size_t)width * band * 4);
    if(!rgba) {
        ++g_Re1DcTextureFailCount;
        ++s_allocConvertFailed;
        return MARNI_NULL_HANDLE;
    }
    Re1DcTextureFormat chosen = RE1DC_RGB565;
    for(int y = 0; format < 0 && y < height; y += band) {
        const int count = height - y < band ? height - y : band;
        if(!rows(ctx, y, count, rgba)) { free(rgba); return MARNI_NULL_HANDLE; }
        for(int i = 0; i < width * count; ++i) {
            const uint8_t alpha = rgba[i * 4 + 3];
            if(alpha != 255)
                chosen = alpha == 0 && chosen != RE1DC_ARGB4444 ? RE1DC_ARGB1555 : RE1DC_ARGB4444;
        }
    }
    if(format >= 0) chosen = (Re1DcTextureFormat)format;
    const size_t bytes = (size_t)width * height * 2;
    MarniHandle handle = MARNI_NULL_HANDLE;
    for(MarniHandle i = 1; !handle && i < kMaxTextures; ++i) {
        if(!backend->m_pImpl->slots[i].vram) { handle = i; break; }
    }
    const size_t available = pvr_mem_available();
    pvr_ptr_t vram = handle && bytes <= available ? pvr_mem_malloc(bytes) : nullptr;
    if(!vram) {
        ++g_Re1DcTextureFailCount;
        if(!handle) ++s_allocNoSlot;
        else if(bytes > available) ++s_allocNoSpace;
        else ++s_allocRejected;
        g_Re1DcLastVramFree = (uint32_t)pvr_mem_available();
        free(rgba);
        return MARNI_NULL_HANDLE;
    }
#define RE1DC_TWIDTAB(x) ( (x&1)|((x&2)<<1)|((x&4)<<2)|((x&8)<<3)|((x&16)<<4)| \
                           ((x&32)<<5)|((x&64)<<6)|((x&128)<<7)|((x&256)<<8)|((x&512)<<9) )
#define RE1DC_TWIDOUT(x, y) ( RE1DC_TWIDTAB((y)) | (RE1DC_TWIDTAB((x)) << 1) )
    uint16_t *vtex = (uint16_t *)vram;
    const uint32_t min = width < height ? (uint32_t)width : (uint32_t)height;
    const uint32_t mask = min - 1;
    for(int y = 0; y < height; y += band) {
        const int count = height - y < band ? height - y : band;
        if(!rows(ctx, y, count, rgba)) {
            pvr_mem_free(vram);
            free(rgba);
            return MARNI_NULL_HANDLE;
        }
        for(int r = 0; r < count; ++r) {
            const uint32_t yy = (uint32_t)(y + r);
            for(uint32_t x = 0; x < (uint32_t)width; ++x) {
                const uint8_t *p = rgba + ((size_t)r * width + x) * 4;
                const int cr = p[0], cg = p[1], cb = p[2], ca = p[3];
                uint16_t pixel;
                if(chosen == RE1DC_RGB565)
                    pixel = (uint16_t)(((cr >> 3) << 11) | ((cg >> 2) << 5) | (cb >> 3));
                else if(chosen == RE1DC_ARGB1555)
                    pixel = (uint16_t)(((ca >= 128) << 15) | ((cr >> 3) << 10) | ((cg >> 3) << 5) | (cb >> 3));
                else
                    pixel = (uint16_t)(((ca >> 4) << 12) | ((cr >> 4) << 8) | ((cg >> 4) << 4) | (cb >> 4));
                vtex[RE1DC_TWIDOUT(x & mask, yy & mask) + (x / min + yy / min) * min * min] = pixel;
            }
        }
    }
#undef RE1DC_TWIDOUT
#undef RE1DC_TWIDTAB
    free(rgba);
    RE1DC_COUNT(RE1DC_COUNTER_TEXTURES, 1);
    g_Re1DcLastVramFree = (uint32_t)pvr_mem_available();
    TextureSlot &slot = backend->m_pImpl->slots[handle];
    slot = {vram, width, height, width, height, 0, 0, pvr_format(chosen), 0};
    slot.keptWidth = width;
    slot.keptHeight = height;
    slot.exactRegion = false;
    ++s_totalCreates;
    s_liveBytes += (uint32_t)bytes;
    if(s_liveBytes > s_peakLiveBytes) s_peakLiveBytes = s_liveBytes;
    record_texture_event('C', handle, slot);
    return handle;
}

MarniHandle MarniDX::CreateTextureFromBits(CMarniBits *bits) {
    if(!bits || !bits->m_pPixelData) return MARNI_NULL_HANDLE;
    return CreateTexture(bits->m_width, bits->m_height, bits->m_bitDepth,
                         bits->m_pPixelData, nullptr, nullptr);
}

BOOL MarniDX::UpdateTexturePixels(MarniHandle handle, const void *source,
                                  int width, int height, int bpp) {
    if(!m_pImpl || !handle || handle >= kMaxTextures || !source) return FALSE;
    TextureSlot &old = m_pImpl->slots[handle];
    if(!old.vram || old.width != width || old.height != height) return FALSE;
    // A queued DrawCall may still need the old pixels later this frame.
    extern uint32_t g_Re1DcCutUs[10];
    g_Re1DcCutUs[9] = 2;
    if(m_pImpl->callCount) return FALSE;
    uint32_t at = (uint32_t)timer_us_gettime64();
    // A 16-bit picture (the room's background at every camera cut): straight
    // from the PS1 pixels into the same footprint, no converted copy in RAM.
    if(bpp == 16 && old.paddedWidth == re1dc_pow2_up(width) &&
       old.paddedHeight == re1dc_pow2_up(height) &&
       old.format == pvr_format(RE1DC_RGB565)) {
        if(m_pImpl->ready && !wait_for_texture_idle()) return FALSE;
        g_Re1DcCutUs[7] = (uint32_t)timer_us_gettime64() - at; at = (uint32_t)timer_us_gettime64();
        re1dc_load_twiddled_rgb555((const uint16_t *)source, width, height, old.vram,
                                   old.paddedWidth, old.paddedHeight);
        g_Re1DcCutUs[8] = (uint32_t)timer_us_gettime64() - at;
        g_Re1DcCutUs[6] = 0;
        g_Re1DcCutUs[9] = 3;
        old.cropX = old.cropY = 0;
        return TRUE;
    }
    Re1DcTexturePixels converted;
    if(!re1dc_prepare_texture(width, height, bpp, source, &converted))
        return FALSE;
    g_Re1DcCutUs[6] = (uint32_t)timer_us_gettime64() - at; at = (uint32_t)timer_us_gettime64();
    // The new pixels may trim to a different allocation than the old ones;
    // only an identical footprint can be rewritten in place. Otherwise the
    // caller falls back to destroy + create.
    if(converted.paddedWidth != old.paddedWidth ||
       converted.paddedHeight != old.paddedHeight ||
       (m_pImpl->ready && !wait_for_texture_idle())) {
        free(converted.pixels);
        return FALSE;
    }
    g_Re1DcCutUs[7] = (uint32_t)timer_us_gettime64() - at; at = (uint32_t)timer_us_gettime64();
    re1dc_load_twiddled16(converted.pixels, old.vram, converted.paddedWidth,
                          converted.paddedHeight);
    g_Re1DcCutUs[8] = (uint32_t)timer_us_gettime64() - at;
    g_Re1DcCutUs[9] = 1;
    old.cropX = converted.cropX;
    old.cropY = converted.cropY;
    old.format = pvr_format(converted.format);
    free(converted.pixels);
    return TRUE;
}

void MarniDX::GetTextureSize(MarniHandle handle, int *width, int *height) const {
    if(width) *width = 0;
    if(height) *height = 0;
    if(!m_pImpl || !handle || handle >= kMaxTextures ||
       !m_pImpl->slots[handle].vram) return;
    if(width) *width = m_pImpl->slots[handle].width;
    if(height) *height = m_pImpl->slots[handle].height;
}
void MarniDX::DestroyTexture(MarniHandle handle) {
    if(!m_pImpl || !handle || handle >= kMaxTextures) return;
    TextureSlot &slot = m_pImpl->slots[handle];
    if(!slot.vram) return;
    const uint32_t bytes = (uint32_t)slot.paddedWidth * slot.paddedHeight * 2;
    if(m_pImpl->callCount && m_pImpl->retiredCount < kMaxTextures) {
        m_pImpl->retired[m_pImpl->retiredCount++] = slot.vram;
        s_retiredBytes += bytes;
    }
    else {
        // The preceding submitted frame may still be reading this VRAM.
        if(m_pImpl->ready && !wait_for_texture_idle()) {
            if(m_pImpl->retiredCount < kMaxTextures) {
                m_pImpl->retired[m_pImpl->retiredCount++] = slot.vram;
                s_retiredBytes += bytes;
            }
            else
                return; // keep the slot rather than free live VRAM
        } else {
            pvr_mem_free(slot.vram);
        }
    }
    record_texture_event('D', handle, slot);
    s_trimmedBytes -= full_padded_bytes(slot.width, slot.height) - bytes;
    slot = {};
    ++s_totalDestroys;
    s_liveBytes -= bytes;
    g_Re1DcLastVramFree = (uint32_t)pvr_mem_available();
}
MarniHandle MarniDX::WhiteTexture() const {
    return m_pImpl ? m_pImpl->white : MARNI_NULL_HANDLE;
}

// Record `count` triangles about to be queued at p->callCount with `state`:
// they extend the last run when its state is the same, else start one.
static inline void queue_run(MarniDX::Impl *p, const DrawState &state, int count) {
    if(p->runCount > 0) {
        DrawRun &last = p->runs[p->runCount - 1];
        if(last.first + last.count == p->callCount && same_material(last.state, state)) {
            last.count += count;
            return;
        }
    }
    DrawRun &run = p->runs[p->runCount++];
    run.state = state;
    run.first = p->callCount;
    run.count = count;
}

static bool append_triangle(MarniDX::Impl *p, MarniHandle handle,
                            const float *vertices, int stride,
                            MarniSampler sampler, MarniBlend blend,
                            bool is3D, bool depthTest, bool depthWrite,
                            bool background = false) {
    if(!p || !p->ready || !vertices) return false;
    if(!handle) handle = p->white;
    if(handle >= kMaxTextures || !p->slots[handle].vram) {
        ++p->invalidTextures;
        // MarniDX on PC binds its white fallback when a model's texture
        // handle cannot be resolved. Keep the mesh visible (and count the
        // missing texture) instead of silently dropping all its triangles.
        handle = p->white;
        if(!handle || !p->slots[handle].vram) return false;
    }
    const TextureSlot &slot = p->slots[handle];

    // PowerVR renders its lists in a fixed order - opaque, punch-through,
    // translucent - whatever order the polygons were submitted in. The PC
    // engine relies on painter order instead, so choose the list that keeps
    // each primitive where the game drew it:
    //  * Cutout (1-bit alpha) 3D geometry normally uses the punch-through
    //    list: its rejected texels write no depth, which room masks need so
    //    that a mask's transparent area cannot occlude an actor behind it.
    //  * An opaque 2D quad at the start of the frame (menu and standalone
    //    fills, the room image) lies beneath everything drawn after it. In the
    //    translucent list it would cover punch-through geometry instead, so
    //    while nothing blended has been queued it goes to the opaque list,
    //    where depth-compare ALWAYS keeps the submission order.
    //  * If a blended 2D quad was queued beneath the 3D pass, no list can put
    //    punch-through geometry above it. Model triangles then stay in the
    //    translucent list, in order; masks keep the punch-through list.
    // Only a 2D quad at the start of the frame can be promoted, so only
    // there is its vertex alpha worth examining.
    bool opaqueQuad = !background && !is3D && p->opaquePrefix &&
                      blend != MARNI_BLEND_ADD &&
                      slot.format == PVR_TXRFMT_RGB565;
    for(int i = 0; opaqueQuad && i < 3; ++i) {
        const float *rgba = vertices + (size_t)i * stride + 4;
        if(byte_color(rgba[3]) != 255) opaqueQuad = false;
    }
    uint8_t list;
    if(background) {
        list = PVR_LIST_OP_POLY;
    } else if(opaqueQuad) {
        list = PVR_LIST_OP_POLY;
        ++p->opaqueUnderlays;
    } else {
        p->opaquePrefix = false;
        if(!is3D && !p->seen3D) p->blendedUnderlay = true;
        if(is3D && depthWrite && slot.format == PVR_TXRFMT_ARGB1555) {
            if(p->blendedUnderlay && s_inTmdSubmission) {
                list = PVR_LIST_TR_POLY;
                ++p->orderedModels;
            } else {
                list = PVR_LIST_PT_POLY;
            }
        } else {
            list = PVR_LIST_TR_POLY;
        }
    }
    if(is3D) p->seen3D = true;

    DrawState state;
    memset(&state, 0, sizeof(state));
    state.texture = slot.vram;
    state.format = slot.format;
    state.textureWidth = (uint16_t)slot.paddedWidth;
    state.textureHeight = (uint16_t)slot.paddedHeight;
    state.list = list;
    state.filter = sampler == MARNI_SAMPLER_POINT ? PVR_FILTER_NEAREST
                                                  : PVR_FILTER_BILINEAR;
    state.blend = (uint8_t)blend;
    state.depthBits = (uint8_t)((depthTest ? 1 : 0) | (depthWrite ? 2 : 0));

    // Budget this triangle against the TA vertex buffer before accepting it.
    if(p->callCount >= p->callCapacity ||
       p->taBytes + kTaBytesPerTriangle >
           kVertexBufferBytes - kTaReserveBytes) {
        if(!p->overflow)
            printf("RE1 PVR: frame budget exceeded (%d triangles, %lu bytes)\n",
                   p->callCount, (unsigned long)p->taBytes);
        p->overflow = true;
        ++s_droppedTriangles;
        return false;
    }
    p->taBytes += kTaBytesPerTriangle;
    queue_run(p, state, 1);
    pvr_vertex_t *queued = p->vertices + (size_t)p->callCount * 3;
    ++p->callCount;
    for(int i = 0; i < 3; ++i) {
        const float *v = vertices + (size_t)i * stride;
        const float *rgba = v + (is3D ? 6 : 4);
        pvr_vertex_t &out = queued[i];
        out.flags = i == 2 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
        out.x = v[0];
        out.y = v[1];
        // PVR uses reciprocal view depth with GREATER meaning nearer. The
        // PC renderer supplies view-space W in slot 3, shared by models,
        // shadow quads, and depth-tested room-mask cutouts.
        out.z = is3D && v[3] > 0.0f ? 100000.0f / v[3] : 1.0f;
        out.u = (v[is3D ? 4 : 2] * slot.width - slot.cropX) / slot.paddedWidth;
        out.v = (v[is3D ? 5 : 3] * slot.height - slot.cropY) / slot.paddedHeight;
        out.argb = vertex_color(rgba);
        out.oargb = 0;
    }
    return true;
}

// append_triangle for a run of 3D triangles that share a texture and draw
// state - every model batch and ground shadow. The list, the draw state and
// the texture's coordinate mapping are the same for the whole run, so they
// are worked out once here rather than once per triangle; the vertices come
// out as append_triangle would make them (UVs to within float rounding).
// Returns how many were queued: all of them, or fewer when the frame's
// budget ran out.
// `triangle(t)` gives the t-th triangle's 30 floats.
template<class Triangle>
static int append_triangles_3d(MarniDX::Impl *p, MarniHandle handle,
                               Triangle triangle, int count,
                               MarniSampler sampler, MarniBlend blend,
                               bool depthTest, bool depthWrite) {
    if(!p || !p->ready || count <= 0) return 0;
    if(!handle) handle = p->white;
    if(handle >= kMaxTextures || !p->slots[handle].vram) {
        p->invalidTextures += (unsigned int)count;
        handle = p->white;
        if(!handle || !p->slots[handle].vram) return 0;
    }
    const TextureSlot &slot = p->slots[handle];

    // The 3D branch of append_triangle's list choice (see the comment there).
    p->opaquePrefix = false;
    uint8_t list = PVR_LIST_TR_POLY;
    bool ordered = false;
    if(depthWrite && slot.format == PVR_TXRFMT_ARGB1555 && !s_inTmdSubmission) {
        // A room mask (SpriteRenderer.cpp). Depth-tested in the punch-through
        // list it covered a character standing in front of it (room 5-14,
        // camera 1, on a console and in Flycast alike: the mask won whatever
        // the depths). So masks are painted as the PC paints them, in the
        // translucent list in submission order with no depth test - the
        // model pass hands them over interleaved with the triangles by depth
        // - and every model triangle after the first mask of the frame stays
        // in that list too, in order (`ordered`, below).
        p->maskSeen = true;
        depthTest = false;
        depthWrite = false;
    } else if(depthWrite && slot.format == PVR_TXRFMT_ARGB1555) {
        if((p->blendedUnderlay || p->maskSeen) && s_inTmdSubmission) ordered = true;
        else list = PVR_LIST_PT_POLY;
    }
    p->seen3D = true;

    DrawState state;
    memset(&state, 0, sizeof(state));
    state.texture = slot.vram;
    state.format = slot.format;
    state.textureWidth = (uint16_t)slot.paddedWidth;
    state.textureHeight = (uint16_t)slot.paddedHeight;
    state.list = list;
    state.filter = sampler == MARNI_SAMPLER_POINT ? PVR_FILTER_NEAREST
                                                  : PVR_FILTER_BILINEAR;
    state.blend = (uint8_t)blend;
    state.depthBits = (uint8_t)((depthTest ? 1 : 0) | (depthWrite ? 2 : 0));

    // As many as the frame's budget still holds (append_triangle's test).
    const size_t taLimit = kVertexBufferBytes - kTaReserveBytes;
    int room = p->callCapacity - p->callCount;
    const size_t taRoom = p->taBytes < taLimit ? (taLimit - p->taBytes) / kTaBytesPerTriangle : 0;
    if((size_t)room > taRoom) room = (int)taRoom;
    if(room < 0) room = 0;
    int queued = count;
    if(queued > room) {
        queued = room;
        if(!p->overflow)
            printf("RE1 PVR: frame budget exceeded (%d triangles, %lu bytes)\n",
                   p->callCount, (unsigned long)p->taBytes);
        p->overflow = true;
        s_droppedTriangles += (uint32_t)(count - queued);
    }
    if(ordered) p->orderedModels += (unsigned int)queued;
    p->taBytes += (size_t)queued * kTaBytesPerTriangle;

    // u' = (u * width - cropX) / paddedWidth, as a scale and an offset.
    const float uScale = (float)slot.width / (float)slot.paddedWidth;
    const float uOffset = (float)slot.cropX / (float)slot.paddedWidth;
    const float vScale = (float)slot.height / (float)slot.paddedHeight;
    const float vOffset = (float)slot.cropY / (float)slot.paddedHeight;
    if(queued > 0) queue_run(p, state, queued);
    pvr_vertex_t *out = p->vertices + (size_t)p->callCount * 3;
    for(int t = 0; t < queued; ++t) {
        const float *v = triangle(t);
        if(t + 2 < queued) __builtin_prefetch(triangle(t + 2));
        for(int i = 0; i < 3; ++i, v += 10, ++out) {
            out->flags = i == 2 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
            out->x = v[0];
            out->y = v[1];
            out->z = v[3] > 0.0f ? 100000.0f / v[3] : 1.0f;
            out->u = v[4] * uScale - uOffset;
            out->v = v[5] * vScale - vOffset;
            out->argb = vertex_color(v + 6);
            out->oargb = 0;
        }
    }
    p->callCount += queued;
    return queued;
}

void MarniDX::Clear(float r, float g, float b, float) {
    if(!m_pImpl || !m_pImpl->ready) return;
    m_pImpl->callCount = 0;
    m_pImpl->runCount = 0;
    m_pImpl->taBytes = 0;
    m_pImpl->lastInList[0] = m_pImpl->lastInList[1] = m_pImpl->lastInList[2] = -1;
    m_pImpl->opaquePrefix = true;
    m_pImpl->seen3D = m_pImpl->blendedUnderlay = m_pImpl->maskSeen = false;
    m_pImpl->opaqueUnderlays = m_pImpl->orderedModels = 0;
    m_pImpl->overflow = false;
    m_pImpl->clearR = r;
    m_pImpl->clearG = g;
    m_pImpl->clearB = b;

    // Standalone screen mode (menus, door transitions, narration) draws no
    // room image, so parts of the frame are covered by nothing at all. On a
    // console those pixels do not come out in the clear colour: they showed
    // saturated green, then blue, on real hardware, although every path here
    // sets a black background plane. Why is not yet known, so do not rely on
    // the background plane. Cover the frame with the mode's flat colour as
    // the first primitive instead - it lands in the opaque list (see
    // append_triangle), beneath the door and item models as well as every
    // sprite. The colour is the low byte of each component, exactly what the
    // earlier RectDrawDesc-based fill in main_loop displayed.
    if((g_main_state_flags & MSF_SCREEN_STANDALONE) != 0) {
        const DWORD color = 0xFF000000u |
                            ((DWORD)(g_spriteAnimR & 255) << 16) |
                            ((DWORD)(g_spriteAnimG & 255) << 8) |
                            (DWORD)(g_spriteAnimB & 255);
        DrawSprite(0.0f, 0.0f, (float)kWidth, (float)kHeight,
                   0.0f, 0.0f, 1.0f, 1.0f, color, WhiteTexture(),
                   MARNI_SAMPLER_POINT, MARNI_BLEND_ALPHA);
    }
}

#ifdef RE1DC_VERIFY_MODEL_PASS
// Verification build only: the packet stream Present sends, built the old way
// (a draw state per triangle, walked triangle by triangle) and the new way
// (runs), fingerprinted and compared. g_Re1DcRunVerify: frames compared,
// frames differing.
volatile uint32_t g_Re1DcRunVerify[2];
static uint32_t fnv(uint32_t h, const void *data, size_t bytes) {
    const uint8_t *b = (const uint8_t *)data;
    for(size_t i = 0; i < bytes; ++i) h = (h ^ b[i]) * 16777619u;
    return h;
}
static void verify_runs(MarniDX::Impl *p, const int *lists) {
    DrawState *states = (DrawState *)malloc(sizeof(DrawState) * (size_t)(p->callCount + 1));
    if(!states) return;
    for(int r = 0; r < p->runCount; ++r)
        for(int t = 0; t < p->runs[r].count; ++t) states[p->runs[r].first + t] = p->runs[r].state;
    uint32_t oldHash = 2166136261u, newHash = 2166136261u;
    for(int listIndex = 0; listIndex < 3; ++listIndex) {
        const int list = lists[listIndex];
        const DrawState *previous = nullptr;
        for(int i = 0; i < p->callCount;) {
            const DrawState &call = states[i];
            if(call.list != list) { ++i; continue; }
            if(!previous || !same_material(*previous, call)) oldHash = fnv(oldHash, &call, sizeof(call));
            int end = i + 1;
            while(end < p->callCount && same_material(states[end], call)) ++end;
            oldHash = fnv(oldHash, p->vertices + (size_t)i * 3, (size_t)(end - i) * 3 * sizeof(pvr_vertex_t));
            previous = &call;
            i = end;
        }
        previous = nullptr;
        for(int r = 0; r < p->runCount; ++r) {
            const DrawRun &run = p->runs[r];
            if(run.state.list != list) continue;
            if(!previous || !same_material(*previous, run.state)) newHash = fnv(newHash, &run.state, sizeof(run.state));
            newHash = fnv(newHash, p->vertices + (size_t)run.first * 3, (size_t)run.count * 3 * sizeof(pvr_vertex_t));
            previous = &run.state;
        }
    }
    free(states);
    ++g_Re1DcRunVerify[0];
    if(oldHash != newHash) ++g_Re1DcRunVerify[1];
}
#endif

void MarniDX::Present() {
    Impl *p = m_pImpl;
    if(!p || !p->ready) return;
    // A frame nothing was drawn into would show the background plane alone,
    // and a console does not show that in the colour set for it (see Clear):
    // it came out blue. The FMV state machine presents exactly such a frame
    // before each film, and it stays up while the disc finds the file. Cover
    // it in the clear colour, as Clear does for the standalone screens.
    if(p->callCount == 0) {
        const DWORD color = 0xFF000000u |
                            ((DWORD)byte_color(p->clearR) << 16) |
                            ((DWORD)byte_color(p->clearG) << 8) |
                            (DWORD)byte_color(p->clearB);
        DrawSprite(0.0f, 0.0f, (float)kWidth, (float)kHeight,
                   0.0f, 0.0f, 1.0f, 1.0f, color, WhiteTexture(),
                   MARNI_SAMPLER_POINT, MARNI_BLEND_ALPHA);
    }
#ifdef RE1DC_VERBOSE_HUD
    if((++p->frameNumber % 30) == 0) {
        printf("RE1 PVR: frame=%u calls=%d models=%u/%u badtex=%u "
               "clear=%d,%d,%d vram=%lu\n", p->frameNumber,
               p->callCount, p->modelQueued, p->modelRequested,
               p->invalidTextures, byte_color(p->clearR),
               byte_color(p->clearG), byte_color(p->clearB),
               (unsigned long)pvr_mem_available());
    }
#endif
    g_Re1DcPvrPhase = 1;
    const uint64_t waitStarted = timer_ms_gettime64();
    const uint64_t waitStartedUs = timer_us_gettime64();
    pvr_wait_ready();
    const uint64_t submitStarted = timer_ms_gettime64();
    const uint64_t submitStartedUs = timer_us_gettime64();
    RE1DC_COUNT(RE1DC_COUNTER_PVR_WAIT_US, submitStartedUs - waitStartedUs);
    g_Re1DcPvrPhase = 2;
    pvr_set_bg_color(p->clearR, p->clearG, p->clearB);
    pvr_scene_begin();

    g_Re1DcPvrPhase = 3;
    const int lists[3] = {PVR_LIST_OP_POLY, PVR_LIST_TR_POLY,
                          PVR_LIST_PT_POLY};
    uint32_t listCalls[3] = {};
#ifdef RE1DC_VERIFY_MODEL_PASS
    verify_runs(p, lists);
#endif
    for(int listIndex = 0; listIndex < 3; ++listIndex) {
        const int list = lists[listIndex];
        g_Re1DcPvrPhase = 4 + (uint32_t)list;
        pvr_list_begin((pvr_list_t)list);
        const DrawState *previous = nullptr;
        for(int r = 0; r < p->runCount; ++r) {
            const DrawRun &run = p->runs[r];
            const DrawState &call = run.state;
            if(call.list != list) continue;
            if(!previous || !same_material(*previous, call)) {
                pvr_poly_cxt_t context;
                // pvr_prim submits directly through the SH-4 store queues;
                // KOS requires every source packet, including polygon headers,
                // to begin on a 32-byte boundary. The DrawCall vertices are
                // aligned above, but a plain stack header is only word-aligned.
                alignas(32) pvr_poly_hdr_t header;
                pvr_poly_cxt_txr(&context, (pvr_list_t)list, call.format,
                                 call.textureWidth, call.textureHeight,
                                 call.texture, (pvr_filter_mode_t)call.filter);
                context.gen.culling = PVR_CULLING_NONE;
                context.gen.alpha = list == PVR_LIST_OP_POLY
                                  ? PVR_ALPHA_DISABLE : PVR_ALPHA_ENABLE;
                // KOS names this field counterintuitively: true DISABLES
                // texture alpha (dc/pvr.h). Keep its default false, as the
                // working RE1DC.bin renderer does. Setting it true made the
                // zero-alpha mask pixels opaque black over the room/actors.
                context.txr.alpha = false;
                // The PC D3D and Linux GL backends clamp at texture edges.
                // KOS defaults to repeat, which wraps the shifted room image
                // and foreground masks into the opposite edge of the frame.
                context.txr.uv_clamp = PVR_UVCLAMP_UV;
                context.depth.comparison = (call.depthBits & 1)
                                         ? PVR_DEPTHCMP_GREATER : PVR_DEPTHCMP_ALWAYS;
                context.depth.write = (call.depthBits & 2)
                                    ? PVR_DEPTHWRITE_ENABLE : PVR_DEPTHWRITE_DISABLE;
                if(list == PVR_LIST_TR_POLY) {
                    context.blend.src = call.blend == MARNI_BLEND_ADD
                                      ? PVR_BLEND_ONE : PVR_BLEND_SRCALPHA;
                    context.blend.dst = call.blend == MARNI_BLEND_ADD
                                      ? PVR_BLEND_ONE : PVR_BLEND_INVSRCALPHA;
                }
                pvr_poly_compile(&header, &context);
                pvr_prim(&header, sizeof(header));
            }
            // A run's triangles are consecutive in memory: send them through
            // the store queues in one call rather than one call per vertex.
            listCalls[listIndex] += (uint32_t)run.count;
            pvr_prim((void *)(p->vertices + (size_t)run.first * 3),
                     (size_t)run.count * 3 * sizeof(pvr_vertex_t));
            previous = &call;
        }
        pvr_list_finish();
    }
    g_Re1DcPvrPhase = 9;
    pvr_scene_finish();

    RE1DC_COUNT(RE1DC_COUNTER_PVR_SUBMIT_US, timer_us_gettime64() - submitStartedUs);
    s_lastPvrWaitMs = (uint32_t)(submitStarted - waitStarted);
    s_lastPvrSubmitMs = (uint32_t)(timer_ms_gettime64() - submitStarted);
    memcpy(s_lastPvrListCalls, listCalls, sizeof(listCalls));
    g_Re1DcPvrPhase = 10;
    s_lastModelQueued = p->modelQueued;
    memcpy(s_lastModelDrawInfo, s_modelDrawInfo, sizeof(s_lastModelDrawInfo));
    memset(s_modelDrawInfo, 0, sizeof(s_modelDrawInfo));
    s_lastInvalidTextures = p->invalidTextures;
    s_totalInvalidTextures += p->invalidTextures;
    s_lastFullScreenCount = p->fullScreenCount;
    s_lastFullScreenColor = p->fullScreenColor;
    s_lastFullScreenTexture = p->fullScreenTexture;
    if(p->taBytes > s_peakTaBytes) s_peakTaBytes = (uint32_t)p->taBytes;
    s_lastOpaqueUnderlays = p->opaqueUnderlays;
    s_lastOrderedModels = p->orderedModels;
    p->callCount = 0;
    p->runCount = 0;
    p->taBytes = 0;
    p->lastInList[0] = p->lastInList[1] = p->lastInList[2] = -1;
    p->opaquePrefix = true;
    p->seen3D = p->blendedUnderlay = p->maskSeen = false;
    p->opaqueUnderlays = p->orderedModels = 0;
    p->modelQueued = p->modelRequested = p->invalidTextures = 0;
    p->fullScreenCount = p->fullScreenColor = p->fullScreenTexture = 0;
    if(p->retiredCount && wait_for_texture_idle()) {
        for(int i = 0; i < p->retiredCount; ++i) pvr_mem_free(p->retired[i]);
        p->retiredCount = 0;
        s_retiredBytes = 0;
    }
    g_Re1DcLastVramFree = (uint32_t)pvr_mem_available();
    g_Re1DcPvrPhase = 0;
}

void MarniDX::DrawTriangles(const float *vertices, int count,
                            MarniHandle texture, MarniSampler sampler,
                            MarniBlend blend) {
    if(!vertices || count <= 0) return;
    for(int i = 0; i < count; ++i)
        append_triangle(m_pImpl, texture, vertices + (size_t)i * 24,
                        8, sampler, blend, false, false, false);
}
void MarniDX::DrawTrianglesPersp(const float *vertices, int count,
                                 MarniHandle texture, MarniSampler sampler,
                                 MarniBlend blend, bool depthTest) {
    if(!vertices || count <= 0) return;
    append_triangles_3d(m_pImpl, texture,
                        [vertices](int t) { return vertices + (size_t)t * 30; },
                        count, sampler, blend, depthTest, false);
}
// The model pass's compact triangles (Re1DcModelTri): the list choice, draw
// state, budget and texture mapping of append_triangles_3d, with each corner
// copied from its finished vertex. Under RE1DC_VERIFY_MODEL_PASS every vertex
// is also made the old way from the triangle's 30-float reference and the two
// compared, bit for bit (g_Re1DcModelVerify: vertices compared, differing).
volatile uint32_t g_Re1DcModelVerify[2];
static int append_model_triangles(MarniDX::Impl *p, MarniHandle handle,
                                  const Re1DcModelTri *const *tris, int count,
                                  MarniSampler sampler, MarniBlend blend,
                                  bool depthWrite) {
    if(!p || !p->ready || count <= 0) return 0;
    if(!handle) handle = p->white;
    if(handle >= kMaxTextures || !p->slots[handle].vram) {
        p->invalidTextures += (unsigned int)count;
        handle = p->white;
        if(!handle || !p->slots[handle].vram) return 0;
    }
    const TextureSlot &slot = p->slots[handle];

    p->opaquePrefix = false;
    uint8_t list = PVR_LIST_TR_POLY;
    bool ordered = false;
    if(depthWrite && slot.format == PVR_TXRFMT_ARGB1555) {
        // After a room mask, in order with it (append_triangles_3d).
        if((p->blendedUnderlay || p->maskSeen) && s_inTmdSubmission) ordered = true;
        else list = PVR_LIST_PT_POLY;
    }
    p->seen3D = true;

    DrawState state;
    memset(&state, 0, sizeof(state));
    state.texture = slot.vram;
    state.format = slot.format;
    state.textureWidth = (uint16_t)slot.paddedWidth;
    state.textureHeight = (uint16_t)slot.paddedHeight;
    state.list = list;
    state.filter = sampler == MARNI_SAMPLER_POINT ? PVR_FILTER_NEAREST
                                                  : PVR_FILTER_BILINEAR;
    state.blend = (uint8_t)blend;
    state.depthBits = (uint8_t)(1 | (depthWrite ? 2 : 0));

    const size_t taLimit = kVertexBufferBytes - kTaReserveBytes;
    int room = p->callCapacity - p->callCount;
    const size_t taRoom = p->taBytes < taLimit ? (taLimit - p->taBytes) / kTaBytesPerTriangle : 0;
    if((size_t)room > taRoom) room = (int)taRoom;
    if(room < 0) room = 0;
    int queued = count;
    if(queued > room) {
        queued = room;
        if(!p->overflow)
            printf("RE1 PVR: frame budget exceeded (%d triangles, %lu bytes)\n",
                   p->callCount, (unsigned long)p->taBytes);
        p->overflow = true;
        s_droppedTriangles += (uint32_t)(count - queued);
    }
    if(ordered) p->orderedModels += (unsigned int)queued;
    p->taBytes += (size_t)queued * kTaBytesPerTriangle;

    const float uScale = (float)slot.width / (float)slot.paddedWidth;
    const float uOffset = (float)slot.cropX / (float)slot.paddedWidth;
    const float vScale = (float)slot.height / (float)slot.paddedHeight;
    const float vOffset = (float)slot.cropY / (float)slot.paddedHeight;
    if(queued > 0) queue_run(p, state, queued);
    pvr_vertex_t *out = p->vertices + (size_t)p->callCount * 3;
    for(int t = 0; t < queued; ++t) {
        const Re1DcModelTri &tri = *tris[t];
        // The triangles come in depth order, so their finished vertices and
        // texture coordinates are scattered through memory: ask for the next
        // triangle's while this one is built, and for the record after it.
        if(t + 2 < queued) __builtin_prefetch(tris[t + 2]);
        if(t + 1 < queued) {
            const Re1DcModelTri &next = *tris[t + 1];
            for(int i = 0; i < 3; ++i) {
                __builtin_prefetch(next.v[i]);
                __builtin_prefetch(next.uv[i]);
            }
        }
        for(int i = 0; i < 3; ++i, ++out) {
            const Re1DcModelVertex &v = *tri.v[i];
            const float *uv = tri.uv[i];
            // Every field of the vertex is written below, and it is exactly
            // one 32-byte cache line: claim the line without reading its old
            // contents from RAM first (movca.l), as a plain store would.
            __asm__ __volatile__("movca.l %0,@%1" : : "z"(0), "r"(out) : "memory");
            out->flags = i == 2 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
            out->x = v.x;
            out->y = v.y;
            out->z = v.z;
            out->u = uv[0] * uScale - uOffset;
            out->v = uv[1] * vScale - vOffset;
            out->argb = v.argb;
            out->oargb = 0;
#ifdef RE1DC_VERIFY_MODEL_PASS
            if(tri.reference) {
                const float *r = tri.reference + i * 10;
                pvr_vertex_t old;
                old.flags = out->flags;
                old.x = r[0];
                old.y = r[1];
                old.z = r[3] > 0.0f ? 100000.0f / r[3] : 1.0f;
                old.u = r[4] * uScale - uOffset;
                old.v = r[5] * vScale - vOffset;
                old.argb = vertex_color(r + 6);
                old.oargb = 0;
                ++g_Re1DcModelVerify[0];
                if(memcmp(&old, out, sizeof(old)) != 0) {
                    if(g_Re1DcModelVerify[1]++ < 8)
                        printf("RE1 verify: vertex differs x %f/%f y %f/%f z %f/%f "
                               "u %f/%f v %f/%f argb %08lx/%08lx\n",
                               old.x, out->x, old.y, out->y, old.z, out->z,
                               old.u, out->u, old.v, out->v,
                               (unsigned long)old.argb, (unsigned long)out->argb);
                }
            }
#endif
        }
    }
    p->callCount += queued;
    return queued;
}

// The model readouts of the overlay: what the first queued model triangle
// looked like, and how many were queued.
static void note_model_triangles(MarniDX::Impl *p, MarniHandle texture,
                                 int first, int queued) {
    if(queued > 0 && s_inTmdSubmission) {
        if(p->modelQueued == 0) {
            const pvr_vertex_t &vertex = p->vertices[(size_t)first * 3];
            s_modelDrawInfo[0] = vertex.argb;
            s_modelDrawInfo[1] = p->runs[p->runCount - 1].state.format;
            s_modelDrawInfo[2] = texture < kMaxTextures
                ? p->slots[texture].opaquePercent : 0;
            s_modelDrawInfo[3] = (unsigned int)(vertex.z * 1000.0f);
        }
        p->modelQueued += (unsigned int)queued;
    }
}

void MarniDX::DrawTriangles3D(const float *vertices, int count,
                              MarniHandle texture, MarniSampler sampler,
                              MarniBlend blend, bool depthWrite) {
    if(!vertices || count <= 0) return;
    // Room masks also enter here. Count only actor TMD calls, so the live
    // test's "P" readout cannot claim models were submitted when it merely
    // drew foreground cutouts.
    if(s_inTmdSubmission) m_pImpl->modelRequested += (unsigned int)count;
    const int first = m_pImpl->callCount;
    const int queued = append_triangles_3d(
        m_pImpl, texture, [vertices](int t) { return vertices + (size_t)t * 30; },
        count, sampler, blend, true, depthWrite);
    note_model_triangles(m_pImpl, texture, first, queued);
}
void MarniDX::DrawModelTriangles(const Re1DcModelTri *const *tris, int count,
                                 MarniHandle texture, MarniSampler sampler,
                                 MarniBlend blend, bool depthWrite) {
    if(!tris || count <= 0) return;
    if(s_inTmdSubmission) m_pImpl->modelRequested += (unsigned int)count;
    const int first = m_pImpl->callCount;
    const int queued = append_model_triangles(m_pImpl, texture, tris, count,
                                              sampler, blend, depthWrite);
    note_model_triangles(m_pImpl, texture, first, queued);
}
void MarniDX::DrawTriangles3DList(const float *const *tris, int count,
                                  MarniHandle texture, MarniSampler sampler,
                                  MarniBlend blend, bool depthWrite) {
    if(!tris || count <= 0) return;
    if(s_inTmdSubmission) m_pImpl->modelRequested += (unsigned int)count;
    const int first = m_pImpl->callCount;
    const int queued = append_triangles_3d(
        m_pImpl, texture, [tris](int t) { return tris[t]; },
        count, sampler, blend, true, depthWrite);
    note_model_triangles(m_pImpl, texture, first, queued);
}

void MarniDX::DrawSprite(float x, float y, float width, float height,
                         float u0, float v0, float u1, float v1,
                         DWORD color, MarniHandle texture,
                         MarniSampler sampler, MarniBlend blend) {
    if(x <= 0.0f && y <= 0.0f && x + width >= (float)kWidth &&
       y + height >= (float)kHeight) {
        ++m_pImpl->fullScreenCount;
        m_pImpl->fullScreenColor = color;
        m_pImpl->fullScreenTexture = texture;
    }
    const float rgba[4] = {
        (float)((color >> 16) & 255) / 255.0f,
        (float)((color >> 8) & 255) / 255.0f,
        (float)(color & 255) / 255.0f,
        (float)((color >> 24) & 255) / 255.0f
    };
    const float corners[4][4] = {
        {x, y, u0, v0}, {x + width, y, u1, v0},
        {x, y + height, u0, v1}, {x + width, y + height, u1, v1}
    };
    const int indices[6] = {0, 1, 2, 2, 1, 3};
    float vertices[6 * 8];
    for(int i = 0; i < 6; ++i) {
        memcpy(vertices + i * 8, corners[indices[i]], 4 * sizeof(float));
        memcpy(vertices + i * 8 + 4, rgba, 4 * sizeof(float));
    }
    // Rendering.cpp's OT_InsertPrimitive submits the room image using this
    // specific handle. The previous full-screen-size guess failed during the
    // direct boot (which had skipped SetVideoResolution): it put that image in
    // the translucent list, drawn AFTER the characters and over them.
    bool background = texture != MARNI_NULL_HANDLE &&
                      texture == g_displayImageSRV &&
                      ((color >> 24) & 255) == 255;
    for(int i = 0; i < 2; ++i)
        append_triangle(m_pImpl, texture, vertices + i * 24, 8,
                        sampler, blend, false, false, false, background);
}
void MarniDX::DrawRect(int x, int y, int width, int height, DWORD color) {
    DrawSprite((float)x, (float)y, (float)width, (float)height,
               0, 0, 1, 1, color, WhiteTexture(),
               MARNI_SAMPLER_POINT, MARNI_BLEND_ALPHA);
}
void MarniDX::DrawLine(float x0, float y0, float x1, float y1,
                       float thickness, DWORD color) {
    const float dx = x1 - x0, dy = y1 - y0;
    const float length = sqrtf(dx * dx + dy * dy);
    if(length <= 0.0f) return;
    const float nx = -dy / length * thickness * 0.5f;
    const float ny = dx / length * thickness * 0.5f;
    float rgba[4] = {(float)((color >> 16) & 255) / 255.0f,
                     (float)((color >> 8) & 255) / 255.0f,
                     (float)(color & 255) / 255.0f,
                     (float)((color >> 24) & 255) / 255.0f};
    const float xy[4][2] = {{x0 + nx, y0 + ny}, {x1 + nx, y1 + ny},
                            {x0 - nx, y0 - ny}, {x1 - nx, y1 - ny}};
    const int indices[6] = {0, 1, 2, 2, 1, 3};
    float vertices[6 * 8];
    for(int i = 0; i < 6; ++i) {
        float *v = vertices + i * 8;
        v[0] = xy[indices[i]][0]; v[1] = xy[indices[i]][1];
        v[2] = v[3] = 0;
        memcpy(v + 4, rgba, 4 * sizeof(float));
    }
    DrawTriangles(vertices, 2, WhiteTexture(), MARNI_SAMPLER_POINT,
                  MARNI_BLEND_ALPHA);
}

BOOL MarniDX::CaptureBackbufferToRGBA(void **, DWORD *, DWORD *) {
    // The opening-room path never reads back the framebuffer. This is not
    // advertised as supported until PVR framebuffer synchronization is added.
    return FALSE;
}
BOOL MarniDX::ReadTextureRGBA(MarniHandle, void **, int *, int *) {
    // Like the Linux GLES backend, the live-room path does not read textures
    // back. Character-select stays on the already-working prototype for now.
    return FALSE;
}
void MarniDX::SetFontTexture(MarniHandle texture, int width, int height) {
    if(!m_pImpl) return;
    m_pImpl->font = texture;
    m_pImpl->fontWidth = width;
    m_pImpl->fontHeight = height;
}
MarniHandle MarniDX::FontTexture() const {
    return m_pImpl ? m_pImpl->font : MARNI_NULL_HANDLE;
}
int MarniDX::FontTextureWidth() const {
    return m_pImpl ? m_pImpl->fontWidth : 0;
}
int MarniDX::FontTextureHeight() const {
    return m_pImpl ? m_pImpl->fontHeight : 0;
}
