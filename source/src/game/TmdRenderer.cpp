// TmdRenderer.cpp - 3D TMD object render queue (DX11 replacement for the
// original DX5 ordering-table 3D path). See TmdRenderer.h for the data flow.
//
// Per-object data layout inside a CMarniDirect3DTMD slot (0x84-byte entries,
// base at slot+0x4D0 for m_objectData / slot+0xD10 for m_objectDataCopy):
//   +0x00  DWORD  primitive type (4 = TMD mesh object)
//   +0x08  float[16] model->view transform, written by
//          CMarniDirect3DTMD::Transform from the FUN_00483080 matrix. The GTE
//          rotation is stored so that row r of g_gteRotTransMatrix lands in
//          M[r], M[r+4], M[r+8] (matching the original store order at
//          0x004830ef), translation in M[12..14], and the FUN_00486190 view is
//          already folded in. A transformed position is therefore
//          vx = M[0]*x + M[4]*y + M[8]*z + M[12], i.e. the D3D row-vector
//          convention.
//   +0x54  DWORD  D3D object handle (unused in the DX11 port)
//   +0x58  DWORD  texture handle (MarniHandle via VTable_CreateTextureHandle)
//   +0x80  DWORD  render flags. Bit 2 = UNLIT: the original's renderer tests
//          it at 0x00446e99 (skip transforming the light directions) and
//          0x00447043 (skip accumulating the lights - write the vertex colour
//          straight into the primitive). Only the door animation sets it, in
//          DoorAsyncCreateTmd; the door is meant to be full-bright rather than
//          shaded by whatever room lighting was last in the globals.
//
// Geometry lives in the slot's embedded CMarniViewport2 elements
// (slot + objIndex*0x4C): m_pVertexBuffer holds 11-float vertices
// {x,y,z, nx,ny,nz, r,g,b, u,v}, m_pIndexBuffer holds WORD indices
// (3 per triangle, 4 per quad in PS1 order 0,1,3,2). Both position and normal
// have Y negated by PSXObject_Store (PS1 +Y is down, D3D +Y is up).
#include "TmdRenderer.h"
#include "SpriteRenderer.h"
#include "../Globals.h"
#include "../marni/MarniDX.h"
#include "../marni/MarniSystem.h"
#include "../marni/Marni3DObject.h"
#include <cstdlib>
#include <cstring>
#ifdef RE1DC_VERBOSE_HUD
#include <cstdio>
#endif
#ifdef RE1DC_DIRECT_OPENING_TEST
// Tells the PowerVR backend which DrawTriangles3D calls are model geometry
// (as opposed to room masks, which share the entry point): it picks the
// hardware list per primitive, and the two need different handling.
extern void Re1DcSetTmdSubmission(bool active);
#endif

// Forward declarations for dependencies defined elsewhere
extern unsigned int AsyncCreateTmdObject(unsigned int param1, unsigned int param2, unsigned int param3);
extern void FUN_004896c0(void* joint, short p1, short p2, int p3); // 0x004896c0 (GteMatrix.cpp)
extern void FUN_0048a210(void* joint);                      // 0x0048a210 (PathTrail.cpp)
extern int  is_entity_in_switch_zone(VECTOR* pos, void* zoneData); // 0x00462d90 (Room.cpp)
extern void FUN_00483580(int* joint, MATRIX* out);          // 0x00483580 item_viewer_compose_matrix (MainMenu.cpp)
#include <algorithm>
#include <cmath>
#include "../DebugPrint.h"

// ============================================================================
// Tuning constants for the projection. The original DX5 renderer projected
// with a perspective viewport; the GTE-equivalent pinhole model uses
//   sx = cx + vx * f / vz
//   sy = cy - vy * f / vz
// where (vx,vy,vz) is the objData-matrix view position, (cx,cy) = subpixel
// offset (screen centre) and f = g_sceneRenderParam (the RDT camera fov /
// title render param).
//
// vz is POSITIVE in front of the camera: FUN_00483080 stores the GTE depth
// (g_gteRotTransMatrix.t[2], positive in front) in the matrix translation and
// FUN_00486190 only rotates it. The Y term is subtracted because
// SetRotAndTransMatrix negates the GTE Y translation while screen Y grows
// downwards.
// ============================================================================
// TMD_NEAR_Z is only the depth-buffer range's lower edge and a floor under the
// real near plane; the near CLIP itself is 2 * g_sceneRenderParam, computed per
// frame in FlushTmdObjects because the fov changes with the camera.
#define TMD_NEAR_Z          (1.0f)
#define TMD_FAR_Z      (131072.0f)    // depth-buffer range; every scene z fits
#define TMD_MAX_QUEUE       2048
#define TMD_MAX_TRIS_FLUSH  1024      // MarniDX::DrawTriangles3D per-call cap
#ifdef RE1DC_DIRECT_OPENING_TEST
// The PowerVR backend cannot submit more than its tile-accelerator vertex
// buffer holds (kMaxTriangles in dreamcast/port/MarniDX_KOS.cpp). Collecting
// beyond that only spends main RAM on triangles it would have to refuse.
#define TMD_MAX_TRIS_COLLECT 6229
#else
#define TMD_MAX_TRIS_COLLECT 8192     // per-frame triangle pool for the depth sort
#endif

// View-space Z -> normalised [0,1] depth for the depth buffer. Linear: a D24
// buffer over TMD_FAR_Z still resolves better than a hundredth of a world unit,
// and a linear ramp keeps distant room geometry from collapsing into one value
// the way a 1/z ramp would.
static inline float TmdDepthNdc(float vz)
{
    float d = (vz - TMD_NEAR_Z) * (1.0f / (TMD_FAR_Z - TMD_NEAR_Z));
    if (d < 0.0f) d = 0.0f;
    if (d > 1.0f) d = 1.0f;
    return d;
}

// Shared with the fade-poly (ground shadow / blood pool) path in
// SpriteRenderer.cpp: its type-12 quads carry the same per-corner view-space
// Z and must land on the SAME [0,1] ramp the model triangles write, or the
// depth comparison between the two is meaningless.
#ifdef RE1DC_DIRECT_OPENING_TEST
unsigned char* g_tmdExtraSlots = NULL;
int           g_tmdSlotSource[TMD_SLOT_TABLE_SIZE];
unsigned char g_tmdSlotBorrowed[TMD_SLOT_TABLE_SIZE];

int TmdSlotLimit(void)
{
    return TMD_CLEANUP_SLOT_COUNT + (g_tmdExtraSlots != NULL ? TMD_EXTRA_SLOT_COUNT : 0);
}

bool TmdExtraSlots_Ensure(void)
{
    if (g_tmdExtraSlots == NULL)
        g_tmdExtraSlots = (unsigned char*)calloc(TMD_EXTRA_SLOT_COUNT, TMD_SLOT_STRIDE);
    return g_tmdExtraSlots != NULL;
}

void TmdExtraSlots_Release(void)
{
    free(g_tmdExtraSlots);
    g_tmdExtraSlots = NULL;
}
#endif

float TmdViewZToNdc(float vz)
{
    return TmdDepthNdc(vz);
}

struct TmdDrawEntry {
    BYTE* slot;        // owning CMarniDirect3DTMD slot in g_tmdObjectBuffer,
                       // NULL for the complex-object pool (see FUN_00486df0)
    BYTE* objData;     // the queued 0x84-byte object entry (matrix at +0x08)
    BYTE* elem;        // geometry element (CMarniViewport2 / CDirect3DObject).
                       // Held explicitly because the complex-object pool keeps
                       // its elements in a SEPARATE 0x38-stride array rather
                       // than embedded in the owning slot at stride 0x4C.
    int   objIndex;    // embedded CMarniViewport2 index (slot-owned entries)
    int   depth;       // original OT depth (gte t[2] >> shift); kept for
                       // reference - ordering is per-triangle, see FlushTmdObjects
};

#ifdef RE1DC_DIRECT_OPENING_TEST
// ============================================================================
// The mirror's glass - port addition, no original address.
//
// The original keeps a reflection to the mirror only across its width
// (mirror_point_visible tests the crossing point against the extents along
// the wall, per joint) and leaves the rest to the room picture: below the
// glass, room 113's camera 0 has no cut-out over the sink, so a reflection's
// legs showed on the sink top under the glass - dark on Jill's uniform,
// plain to see in a red dress. entity_draw_mirror_reflection hands the
// glass's outline on screen (320x240, the room picture's own pixels, a
// convex quad) for the cameras that have one, and every triangle the
// reflection queues while it is set is dropped unless its middle is inside.
// ============================================================================
static unsigned char s_reflectionClipOn = 0;
static unsigned char s_queueClip[TMD_MAX_QUEUE];   // by queue entry: a reflection kept to the glass
static float s_reflectionQuad[8];           // 320x240 space
static float s_reflectionScreen[8];         // the same, in the render's pixels, per flush
static bool  s_emitClip = false;

void TmdSetReflectionClip(const short* quad)
{
    s_reflectionClipOn = quad != NULL ? 1 : 0;
    if (quad != NULL) {
        for (int i = 0; i < 8; i++) s_reflectionQuad[i] = (float)quad[i];
    }
}

// Is (x, y) inside the convex quad q (either winding)?
static bool tmd_in_quad(const float* q, float x, float y)
{
    int sign = 0;
    for (int i = 0; i < 4; i++) {
        const float ax = q[i * 2], ay = q[i * 2 + 1];
        const float bx = q[((i + 1) & 3) * 2], by = q[((i + 1) & 3) * 2 + 1];
        const float c = (bx - ax) * (y - ay) - (by - ay) * (x - ax);
        const int s = c > 0.0f ? 1 : (c < 0.0f ? -1 : 0);
        if (s == 0) continue;
        if (sign == 0) sign = s;
        else if (s != sign) return false;
    }
    return true;
}
#endif

// Lighting state AS OF QUEUE TIME, one record per queue slot. Unlike the
// transform (which the caller writes after insertion, see TmdQueueObject) the
// lights are already set when an object is queued: render_entity calls
// update_entity_lighting for the entity, then SetLightMatrix per joint, and only
// then queues. On real hardware the driver latched the light state per
// DrawPrimitive, so each entity kept its own lighting; reading the globals at
// flush time instead shaded EVERY entity with whatever was set last - the
// player, since the render loop draws enemies first and the player after. A
// corpse lying still then appeared to be lit by a lamp the player was carrying.
//
// This lives on the heap rather than beside g_tmdQueue on purpose: 152KB of
// extra .bss shifts every static that follows it, and this port has globals
// whose addresses other code derives arithmetically. Keeping the fix out of
// .bss keeps the layout byte-identical to before it.
struct TmdLightState {
    float dir[3][3];   // g_d3dLightData[i*12 + 3..5]
    float col[3][3];   // g_d3dLightData[i*12 + 6..8]
    DWORD ambient;     // g_d3dAmbientColor
};

// Pinned so a change here cannot silently grow the .bss footprint unnoticed.
// 20 rather than 16 since the geometry element is now carried explicitly: the
// complex-object pool (FUN_00486df0) keeps its elements outside any TMD slot,
// so `slot + objIndex * 0x4C` can no longer stand in for it.
static_assert(sizeof(TmdDrawEntry) == 20, "TmdDrawEntry must stay 20 bytes");

static TmdDrawEntry  g_tmdQueue[TMD_MAX_QUEUE];
static int           g_tmdQueueCount = 0;
#ifdef RE1DC_VERBOSE_HUD
static int           s_lastTmdCollected = 0;
static int           s_lastTmdLightPeak = 0;
// One-frame path trace: entity render, mesh callback, missing sprite data,
// behind camera, empty material bank, object creation failure, transform.
static int           s_tmdPath[7] = {};
static int           s_tmdGeometryStats[10] = {};
static int           s_tmdVertexProbe[33] = {};
static int           s_tmdVisibilityStats[8] = {};
static int           s_tmdColorStats[10] = {};
int TmdQueueCountForDiagnostics(void) { return g_tmdQueueCount; }
int TmdCollectedForDiagnostics(void) { return s_lastTmdCollected; }
int TmdLightPeakForDiagnostics(void) { return s_lastTmdLightPeak; }
void TmdPathForDiagnostics(int* out) {
    if (out) memcpy(out, s_tmdPath, sizeof(s_tmdPath));
}
void TmdGeometryStatsForDiagnostics(int* out) {
    if (out) memcpy(out, s_tmdGeometryStats, sizeof(s_tmdGeometryStats));
}
void TmdVertexProbeForDiagnostics(int* out) {
    if (out) memcpy(out, s_tmdVertexProbe, sizeof(s_tmdVertexProbe));
}
void TmdVisibilityStatsForDiagnostics(int* out) {
    if (out) memcpy(out, s_tmdVisibilityStats, sizeof(s_tmdVisibilityStats));
}
void TmdColorStatsForDiagnostics(int* out) {
    if (out) memcpy(out, s_tmdColorStats, sizeof(s_tmdColorStats));
}
#endif
static TmdLightState* g_tmdLight = NULL;   // TMD_MAX_QUEUE records, heap, never freed

#ifdef RE1DC_DIRECT_OPENING_TEST
// The Dreamcast takes the depth-sorted triangles where they lie, one pointer
// each, instead of a copy of every one in a contiguous batch.
static void SubmitTmdTriangleList(const float* const* tris, int count,
                                  MarniHandle texture, bool depthWrite)
{
    Re1DcSetTmdSubmission(true);
    Marni_DX()->DrawTriangles3DList(tris, count, texture, MARNI_SAMPLER_POINT,
                                    MARNI_BLEND_ALPHA, depthWrite);
    Re1DcSetTmdSubmission(false);
}
#endif

#ifdef RE1DC_DIRECT_OPENING_TEST
static void SubmitTmdModelTriangles(const Re1DcModelTri* const* tris, int count,
                                    MarniHandle texture, bool depthWrite)
{
    Re1DcSetTmdSubmission(true);
    Marni_DX()->DrawModelTriangles(tris, count, texture, MARNI_SAMPLER_POINT,
                                   MARNI_BLEND_ALPHA, depthWrite);
    Re1DcSetTmdSubmission(false);
}
#endif

static void SubmitTmdTriangles(const float* vertices, int count,
                               MarniHandle texture, bool depthWrite)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    Re1DcSetTmdSubmission(true);
#endif
    Marni_DX()->DrawTriangles3D(vertices, count, texture, MARNI_SAMPLER_POINT,
                                MARNI_BLEND_ALPHA, depthWrite);
#ifdef RE1DC_DIRECT_OPENING_TEST
    Re1DcSetTmdSubmission(false);
#endif
}

// Per-frame triangle pool. Triangles from every queued object are gathered here
// and submitted only after a global depth sort (see FlushTmdObjects).
// 3 vertices x {x, y, z(ndc), w, u, v, r, g, b, a}. `w` is the vertex's
// view-space Z: DrawTriangles3D's vertex shader divides by it so the UVs and
// colours interpolate perspective-correctly instead of affinely (see
// g_Model3DVS_Source). Without it, large near polygons - the door panel in the
// room transition above all - swim their texture as they turn.
#define TMD_VERT_FLOATS  10
#define TMD_TRI_FLOATS   (TMD_VERT_FLOATS * 3)
struct TmdTri {
    float v[TMD_TRI_FLOATS];
    float depth;   // mean view-space Z (larger = farther)
    DWORD tex;
    float alpha;   // opacity this triangle was emitted with (1 - the record's
                   // +0x68 background weight); < 1 marks translucent geometry
                   // (water, glass), which must NOT write depth or it hides
                   // the fade polys (ground shadows / blood pools) behind it -
                   // see room40E0 flooded, where the water plane silenced
                   // every shadow once they became depth-tested.
    int   otDepth; // the ordering-table depth its object was queued at. Only
                   // used to break exact `depth` ties - see the sort below.
};
// The Dreamcast keeps its triangles compact instead (TmdTriDc below); the
// 30-float pool exists there only in the model pass's verification build.
#if !defined(RE1DC_DIRECT_OPENING_TEST) || defined(RE1DC_VERIFY_MODEL_PASS)
#define TMD_LEGACY_TRIS 1
static TmdTri g_tmdTris[TMD_MAX_TRIS_COLLECT];
#endif

#ifdef RE1DC_DIRECT_OPENING_TEST
// ============================================================================
// The Dreamcast's compact model pass.
//
// Everything a corner of a triangle needs except its texture coordinates
// depends only on its vertex, so each distinct vertex is finished once, when
// it is lit: screen position, the depth the PowerVR is given (100000 / view
// z, as the backend computed it per corner) and its colour packed as ARGB (as
// the backend packed it per corner). A kept triangle is then three pointers
// to finished vertices and three to its corners' texture coordinates, plus
// its sort keys - 40 bytes instead of a 136-byte copy of everything - and the
// backend builds PowerVR vertices from them directly
// (MarniDX::DrawModelTriangles). Same vertices, bit for bit: the
// verification build (RE1DC_VERIFY_MODEL_PASS) makes every one both ways and
// compares them.
// ============================================================================
#define TMD_MODEL_VERTICES 16384
static Re1DcModelVertex s_modelVertices[TMD_MODEL_VERTICES];
struct TmdTriDc {
    Re1DcModelTri tri;
    float depth;   // as TmdTri
    DWORD tex;
    float alpha;
    int   otDepth;
};
static TmdTriDc g_tmdTrisDc[TMD_MAX_TRIS_COLLECT];

#ifdef RE1DC_DIRECT_OPENING_TEST
// REBIRTH MODE: the gas model (RoomObjectRender) and its light, this frame.
static const BYTE* s_rbTintTmd = NULL;
static float s_rbTint[3] = { 1.0f, 1.0f, 1.0f };
#endif

// MarniDX_KOS.cpp's vertex_color, for one vertex: each channel to a byte as
// (int)(c * 255 + 0.5) clamped to 0..255, packed ARGB.
static inline DWORD TmdPackColor(float r, float g, float b, float a)
{
    int c[4] = { (int)(a * 255.0f + 0.5f), (int)(r * 255.0f + 0.5f),
                 (int)(g * 255.0f + 0.5f), (int)(b * 255.0f + 0.5f) };
    DWORD out = 0;
    for (int i = 0; i < 4; i++) {
        const int v = c[i] < 0 ? 0 : (c[i] > 255 ? 255 : c[i]);
        out = (out << 8) | (DWORD)v;
    }
    return out;
}
#endif

// What the depth sort compares, kept apart from the 136-byte triangles so the
// sort walks a compact array instead of touching one cache line per compare.
// Same keys and same comparison as sorting indices into g_tmdTris.
struct TmdSortKey {
    float depth;    // TmdTri::depth
    int   otDepth;  // TmdTri::otDepth
    int   index;    // into g_tmdTris; also the final tie-break
};
static TmdSortKey g_tmdTriOrder[TMD_MAX_TRIS_COLLECT];

// Vertex de-duplication table for FlushTmdObjects (see the note there).
#define TMD_DEDUP_SLOTS 4096
static WORD s_dedupVertex[TMD_DEDUP_SLOTS];
static WORD s_dedupStamps[TMD_DEDUP_SLOTS];
static WORD s_dedupStamp = 0;

#ifdef RE1DC_DIRECT_OPENING_TEST
// ============================================================================
// Which vertices of a mesh repeat, worked out once per mesh (Dreamcast).
//
// FlushTmdObjects finds the vertices whose position, normal and colour are
// bit-identical, so each is transformed and lit once (the de-duplication
// table above). A mesh's vertex buffer is built when it loads and not
// written again, so the answer is the same every frame; on a console the
// per-frame hash lookups were themselves a large part of the model pass.
// This keeps each mesh's answer: for every vertex the first one identical
// to it, and the list of those first ones.
//
// A remembered answer is used only for the same buffer address with the same
// vertex count and the same contents at nine sampled vertices, so a buffer
// freed and reused for another mesh is worked out afresh.
// ============================================================================
// The remembered answers live in a pool of their own, not on the heap. They
// are small and long-lived, and made in the first frames after a room loads,
// between that room's large temporary buffers; on the heap they kept those
// buffers from merging again when freed, and the heap ended about half a
// megabyte higher after a room change than without them (Flycast soak test).
// First fit with coalescing; a request it cannot meet falls back to the
// slower path, which draws the same picture. g_Re1DcMeshCache: bytes in use,
// the most ever in use, requests refused.
#define TMD_CACHE_POOL_BYTES (192 * 1024)
alignas(8) static unsigned char s_cachePool[TMD_CACHE_POOL_BYTES];
struct TmdCacheBlock {
    unsigned int size;      // bytes, header included, a multiple of 8
    unsigned int used;
};
static bool s_cachePoolReady = false;
volatile unsigned int g_Re1DcMeshCache[3];

static void* TmdCacheAlloc(size_t bytes)
{
    if (!s_cachePoolReady) {
        TmdCacheBlock* all = (TmdCacheBlock*)s_cachePool;
        all->size = TMD_CACHE_POOL_BYTES;
        all->used = 0;
        s_cachePoolReady = true;
    }
    const unsigned int need = (unsigned int)((bytes + sizeof(TmdCacheBlock) + 7) & ~(size_t)7);
    for (unsigned int at = 0; at < TMD_CACHE_POOL_BYTES;) {
        TmdCacheBlock* b = (TmdCacheBlock*)(s_cachePool + at);
        if (!b->used && b->size >= need) {
            if (b->size - need >= 32) {
                TmdCacheBlock* rest = (TmdCacheBlock*)(s_cachePool + at + need);
                rest->size = b->size - need;
                rest->used = 0;
                b->size = need;
            }
            b->used = 1;
            g_Re1DcMeshCache[0] += b->size;
            if (g_Re1DcMeshCache[0] > g_Re1DcMeshCache[1]) g_Re1DcMeshCache[1] = g_Re1DcMeshCache[0];
            return b + 1;
        }
        at += b->size;
    }
    ++g_Re1DcMeshCache[2];
    return NULL;
}

static void TmdCacheFree(void* p)
{
    if (p == NULL) return;
    TmdCacheBlock* b = (TmdCacheBlock*)p - 1;
    b->used = 0;
    g_Re1DcMeshCache[0] -= b->size;
    // Merge every run of free blocks.
    for (unsigned int at = 0; at < TMD_CACHE_POOL_BYTES;) {
        TmdCacheBlock* a = (TmdCacheBlock*)(s_cachePool + at);
        if (!a->used) {
            while (at + a->size < TMD_CACHE_POOL_BYTES) {
                TmdCacheBlock* next = (TmdCacheBlock*)(s_cachePool + at + a->size);
                if (next->used) break;
                a->size += next->size;
            }
        }
        at += a->size;
    }
}

struct TmdVertexRemap {
    const float* vbuf;
    int          count;
    DWORD        sample[9 * 9];   // the first nine floats of nine vertices
    WORD*        first;           // per vertex: the first vertex identical to it
    WORD*        unique;          // the vertices that are their own first
    WORD*        ordinal;         // per vertex: its first's place in `unique`
    int          uniqueCount;
    // The mesh's primitives in those terms (TmdPrimitiveProgram): per
    // primitive its corners' ordinals, then its corners' own vertex indices
    // (for their texture coordinates), four of each; a first ordinal of
    // 0xFFFF marks a primitive with an index out of range, which is skipped.
    WORD*        program;
    const WORD*  programIndices;  // the index buffer it was made from
    int          programCount;
    int          programType;
    bool         programFailed;   // no room in the pool for this one
};
#define TMD_REMAP_SLOTS 256
static TmdVertexRemap s_vertexRemaps[TMD_REMAP_SLOTS];

static void TmdRemapSample(const float* vbuf, int count, DWORD* out)
{
    for (int k = 0; k < 9; k++) {
        const int v = (int)(((long long)(count - 1) * k) / 8);
        memcpy(out + k * 9, vbuf + v * 11, 9 * sizeof(DWORD));
    }
}

// Vertex buffers marked as moving (TmdMarkDynamicVertexBuffer, below).
#define TMD_DYNAMIC_SLOTS 16
static const void* s_dynamicVbufs[TMD_DYNAMIC_SLOTS];

// A vertex buffer is being freed: drop what was remembered for it, so the
// table does not keep memory for meshes that are gone (it would otherwise
// hold up to TMD_REMAP_SLOTS of them until other meshes took their slots).
void TmdForgetVertexBuffer(const void* vbuf)
{
    if (vbuf == NULL) return;
    for (int i = 0; i < TMD_DYNAMIC_SLOTS; i++) {
        if (s_dynamicVbufs[i] == vbuf) s_dynamicVbufs[i] = NULL;
    }
    const unsigned int home = (unsigned int)((uintptr_t)vbuf >> 4) * 0x9E3779B1u >> 24;
    for (int probe = 0; probe < 8; probe++) {
        TmdVertexRemap* r = &s_vertexRemaps[(home + probe) & (TMD_REMAP_SLOTS - 1)];
        if (r->vbuf == (const float*)vbuf) {
            TmdCacheFree(r->first);
            TmdCacheFree(r->program);
            r->first = NULL;
            r->unique = NULL;
            r->ordinal = NULL;
            r->program = NULL;
            r->programIndices = NULL;
            r->vbuf = NULL;
            r->count = 0;
        }
    }
}

// Vertex buffers whose points move from frame to frame (a costume's skirt,
// DressDeform.cpp). What is remembered for them stays right while they move:
// two vertices with the same rest place and normal are always moved alike,
// so the ones found equal at rest stay equal. Their sample (taken to notice
// a buffer replaced in place) would change every frame, so it is not
// compared for them.

void TmdMarkDynamicVertexBuffer(const void* vbuf)
{
    for (int i = 0; i < TMD_DYNAMIC_SLOTS; i++) {
        if (s_dynamicVbufs[i] == vbuf) return;
    }
    for (int i = 0; i < TMD_DYNAMIC_SLOTS; i++) {
        if (s_dynamicVbufs[i] == NULL) { s_dynamicVbufs[i] = vbuf; return; }
    }
}

static bool TmdVertexBufferDynamic(const void* vbuf)
{
    for (int i = 0; i < TMD_DYNAMIC_SLOTS; i++) {
        if (s_dynamicVbufs[i] == vbuf) return true;
    }
    return false;
}

static TmdVertexRemap* TmdVertexRemapFor(const float* vbuf, int count)
{
    if (vbuf == NULL || count <= 0 || count > 0xFFFF) return NULL;
    DWORD sample[9 * 9];
    TmdRemapSample(vbuf, count, sample);
    const bool dynamic = TmdVertexBufferDynamic(vbuf);
    const unsigned int home = (unsigned int)((uintptr_t)vbuf >> 4) * 0x9E3779B1u >> 24;
    for (int probe = 0; probe < 8; probe++) {
        TmdVertexRemap* r = &s_vertexRemaps[(home + probe) & (TMD_REMAP_SLOTS - 1)];
        if (r->vbuf == vbuf && r->count == count &&
            (dynamic || memcmp(r->sample, sample, sizeof(sample)) == 0))
            return r->first != NULL ? r : NULL;     // NULL: no room for it
    }

    // Work it out, into the first free slot of the probe run (or its home).
    TmdVertexRemap* r = &s_vertexRemaps[home];
    for (int probe = 0; probe < 8; probe++) {
        TmdVertexRemap* candidate = &s_vertexRemaps[(home + probe) & (TMD_REMAP_SLOTS - 1)];
        if (candidate->vbuf == NULL || candidate->vbuf == vbuf) { r = candidate; break; }
    }
    TmdCacheFree(r->first);
    TmdCacheFree(r->program);
    r->program = NULL;
    r->programIndices = NULL;
    r->programFailed = false;
    r->vbuf = NULL;
    r->first = (WORD*)TmdCacheAlloc(sizeof(WORD) * 3 * (size_t)count);
    if (r->first == NULL) {
        // Remember that there was no room, so the lookup is not repeated
        // every frame; the mesh takes the slower path until it is freed.
        r->vbuf = vbuf;
        r->count = count;
        memcpy(r->sample, sample, sizeof(sample));
        return NULL;
    }
    r->unique = r->first + count;
    r->ordinal = r->unique + count;
    r->uniqueCount = 0;
    int slots = 64;
    while (slots < count * 2) slots <<= 1;
    WORD* table = (WORD*)malloc(sizeof(WORD) * (size_t)slots);
    if (table == NULL) { TmdCacheFree(r->first); r->first = NULL; return NULL; }
    memset(table, 0xFF, sizeof(WORD) * (size_t)slots);
    for (int v = 0; v < count; v++) {
        const DWORD* w = (const DWORD*)(vbuf + v * 11);
        DWORD hash = w[0] + w[1] * 0x9E3779B1u + w[2] * 0x85EBCA6Bu
                   + w[3] * 0xC2B2AE35u + w[4] * 0x27D4EB2Fu
                   + w[5] * 0x165667B1u + (w[6] ^ w[7] ^ w[8]);
        hash ^= hash >> 13;
        unsigned int slot = hash & (unsigned int)(slots - 1);
        for (;;) {
            if (table[slot] == 0xFFFF) {
                table[slot] = (WORD)v;
                r->first[v] = (WORD)v;
                r->ordinal[v] = (WORD)r->uniqueCount;
                r->unique[r->uniqueCount++] = (WORD)v;
                break;
            }
            if (memcmp(vbuf + table[slot] * 11, w, 9 * sizeof(DWORD)) == 0) {
                r->first[v] = table[slot];
                r->ordinal[v] = r->ordinal[table[slot]];
                break;
            }
            slot = (slot + 1) & (unsigned int)(slots - 1);
        }
    }
    free(table);
    r->vbuf = vbuf;
    r->count = count;
    memcpy(r->sample, sample, sizeof(sample));
    return r;
}

// The mesh's primitives translated once into distinct-vertex terms (see
// TmdVertexRemap::program). The index buffer is built with the mesh and not
// written again, like the vertex buffer; the translation is redone if the
// element ever hands over a different one.
static const WORD* TmdPrimitiveProgram(TmdVertexRemap* r, const WORD* ibuf,
                                       int listCount, int primType, int vtxCount)
{
    if (r->programIndices == ibuf && r->programCount == listCount &&
        r->programType == primType && (r->program != NULL || r->programFailed))
        return r->program;
    TmdCacheFree(r->program);
    r->programIndices = ibuf;
    r->programCount = listCount;
    r->programType = primType;
    r->program = (WORD*)TmdCacheAlloc(sizeof(WORD) * 8 * (size_t)listCount);
    r->programFailed = r->program == NULL;
    if (r->program == NULL) return NULL;
    const int corners = (primType == 3) ? 3 : 4;
    for (int p = 0; p < listCount; p++) {
        const WORD* ip = ibuf + p * corners;
        WORD* q = r->program + p * 8;
        bool oob = false;
        for (int k = 0; k < corners; k++)
            if (ip[k] >= vtxCount) oob = true;
        for (int k = 0; k < 4; k++) {
            const WORD index = ip[k < corners ? k : corners - 1];
            q[k] = oob ? (WORD)0xFFFF : r->ordinal[index];
            q[4 + k] = index;
        }
    }
    return r->program;
}
#endif

// ============================================================================
// TmdQueue_Reset
// ============================================================================
void TmdQueue_Reset(void)
{
    g_tmdQueueCount = 0;
#ifdef RE1DC_VERBOSE_HUD
    memset(s_tmdPath, 0, sizeof(s_tmdPath));
#endif
}

// ============================================================================
// TmdQueueObject (called from CMarniDirect3D vtable[10], original 0x00448300)
// Recovers the owning TMD slot + object index from the objData pointer and
// records a reference to it for this frame.
//
// Only the POINTER may be recorded here, never a copy of the object's render
// state: CMarniDirect3DTMD::Transform (0x00415520) inserts every object into
// the ordering table FIRST and writes the model->view matrix to objData + 0x08
// afterwards, exactly as the original does. Snapshotting the matrix at queue
// time therefore yields the previous frame's transform - or an all-zero matrix
// the first time a slot is used, which collapses every vertex onto the near
// plane and draws nothing at all.
// ============================================================================
void TmdQueueObject(void* objData, int depth)
{
    if (objData == NULL || g_tmdQueueCount >= TMD_MAX_QUEUE) return;

    if (g_tmdLight == NULL) {
        g_tmdLight = (TmdLightState*)calloc(TMD_MAX_QUEUE, sizeof(TmdLightState));
        if (g_tmdLight == NULL) return;
    }

    BYTE* p = (BYTE*)objData;
    const int slotStride = TMD_SLOT_STRIDE;

    // Resolve the pointer to (owning slot, offset within it). Every region that
    // can own a CMarniDirect3DTMD slot is listed here; they are disjoint, so
    // order does not matter. Each bound is the region's own size - notably the
    // main buffer's is its capacity, NOT TMD_CLEANUP_SLOT_COUNT, which is a
    // fact about what the cleanup destroys rather than about what is
    // addressable. Tying those two together is what broke the door animation.
    static const struct { BYTE* base; size_t size; } kSlotRegions[] = {
        { g_renderStateTMD,     sizeof(g_renderStateTMD)     },  // item examine / render state
        { g_doorTmdSlotBuffer,  sizeof(g_doorTmdSlotBuffer)  },  // door animation
        { g_itemTmdSlotBuffer,  sizeof(g_itemTmdSlotBuffer)  },  // item viewer
        { g_itemSharedTmdSlot,  sizeof(g_itemSharedTmdSlot)  },  // item viewer, shared transparent
        { g_tmdObjectBuffer,    sizeof(g_tmdObjectBuffer)    },  // entities, room objects
    };

    BYTE* slotBase = NULL;
    ptrdiff_t within = 0;
    for (size_t r = 0; r < sizeof(kSlotRegions) / sizeof(kSlotRegions[0]); r++) {
        BYTE* base = kSlotRegions[r].base;
        if (p < base || p >= base + kSlotRegions[r].size) continue;
        ptrdiff_t diff = p - base;
        ptrdiff_t off  = (diff / slotStride) * slotStride;
        slotBase = base + off;
        within   = diff - off;
        break;
    }
#ifdef RE1DC_DIRECT_OPENING_TEST
    if (slotBase == NULL && g_tmdExtraSlots != NULL && p >= g_tmdExtraSlots &&
        p < g_tmdExtraSlots + TMD_EXTRA_SLOT_COUNT * TMD_SLOT_STRIDE) {
        const ptrdiff_t diff = p - g_tmdExtraSlots;
        const ptrdiff_t off  = (diff / slotStride) * slotStride;
        slotBase = g_tmdExtraSlots + off;
        within   = diff - off;
    }
#endif
    if (slotBase == NULL) return;

    int objIndex;
    if (within >= 0x4D0 && within < 0x4D0 + 16 * 0x84) {
        objIndex = (int)(within - 0x4D0) / 0x84;
    }
    else if (within >= 0xD10 && within < 0xD10 + 16 * 0x84) {
        objIndex = (int)(within - 0xD10) / 0x84;
    }
    else {
        return;
    }

    int idx = g_tmdQueueCount++;
    TmdDrawEntry* e = &g_tmdQueue[idx];
    e->slot     = slotBase;
    e->objData  = p;
    e->elem     = slotBase + objIndex * 0x4C;
    e->objIndex = objIndex;
    e->depth    = depth;
#ifdef RE1DC_DIRECT_OPENING_TEST
    s_queueClip[idx] = s_reflectionClipOn;
#endif

    // Latch the light state for this object (see the note on TmdLightState).
    TmdLightState* ls = &g_tmdLight[idx];
    const float* lights = (const float*)g_d3dLightData;
    for (int i = 0; i < 3; i++) {
        const float* L = lights + i * 12;
        ls->dir[i][0] = L[3]; ls->dir[i][1] = L[4]; ls->dir[i][2] = L[5];
        ls->col[i][0] = L[6]; ls->col[i][1] = L[7]; ls->col[i][2] = L[8];
    }
    ls->ambient = g_d3dAmbientColor;
}

// ============================================================================
// Queue one entry from the complex-object pool (FUN_00486df0). Same contract as
// TmdQueueObject, except the geometry element is passed in: those elements live
// in g_objectListPtrArray at stride 0x38, not embedded in a TMD slot at 0x4C,
// so there is no slot to resolve the pointer against.
// ============================================================================
void TmdQueueComplexObject(void* objData, void* elem, int depth)
{
    if (objData == NULL || elem == NULL || g_tmdQueueCount >= TMD_MAX_QUEUE) return;

    if (g_tmdLight == NULL) {
        g_tmdLight = (TmdLightState*)calloc(TMD_MAX_QUEUE, sizeof(TmdLightState));
        if (g_tmdLight == NULL) return;
    }

    int idx = g_tmdQueueCount++;
    TmdDrawEntry* e = &g_tmdQueue[idx];
    e->slot     = NULL;
    e->objData  = (BYTE*)objData;
    e->elem     = (BYTE*)elem;
    e->objIndex = 0;
    e->depth    = depth;
#ifdef RE1DC_DIRECT_OPENING_TEST
    s_queueClip[idx] = s_reflectionClipOn;
#endif

    TmdLightState* ls = &g_tmdLight[idx];
    const float* lights = (const float*)g_d3dLightData;
    for (int i = 0; i < 3; i++) {
        const float* L = lights + i * 12;
        ls->dir[i][0] = L[3]; ls->dir[i][1] = L[4]; ls->dir[i][2] = L[5];
        ls->col[i][0] = L[6]; ls->col[i][1] = L[7]; ls->col[i][2] = L[8];
    }
    ls->ambient = g_d3dAmbientColor;
}

// ============================================================================
// Lighting. g_d3dLightData holds 3 lights x 12 DWORDs:
//   [3..5] = direction float3 (GTE camera space, written by SetLightMatrix)
//   [6..8] = color float3 0..1 (written by FUN_0040ac80)
// Normals are rotated by the objData matrix, which is the GTE joint rotation
// composed with the FUN_00486190 view rotation. That view is a small tilt away
// from identity (it only leans by the subpixel offset), so the light directions
// are used in GTE camera space as-is: both the normals and the light vectors go
// through the same camera rotation, and a rotation preserves the dot product.
// A previous revision negated X and Z here to cancel out an incorrect 180 degree
// view flip in FUN_00486190.
// ============================================================================
static void TmdComputeLight(const TmdLightState* ls, const float* n, const float* rot,
                            float* outR, float* outG, float* outB)
{
    // Normal into view space (rotation part of the objData matrix)
    float nx = rot[0] * n[0] + rot[4] * n[1] + rot[8]  * n[2];
    float ny = rot[1] * n[0] + rot[5] * n[1] + rot[9]  * n[2];
    float nz = rot[2] * n[0] + rot[6] * n[1] + rot[10] * n[2];

    // Ambient from the latched g_d3dAmbientColor (packed r<<16|g<<8|b, 0..255)
    // - NOT the live global, see TmdLightState.
    float r = (float)((ls->ambient >> 16) & 0xFF) / 255.0f;
    float g = (float)((ls->ambient >> 8)  & 0xFF) / 255.0f;
    float b = (float)( ls->ambient        & 0xFF) / 255.0f;

    for (int i = 0; i < 3; i++) {
        // L[3..5] = direction, L[6..8] = colour, from the latched copy.
        const float L[9] = {
            0.0f, 0.0f, 0.0f,
            ls->dir[i][0], ls->dir[i][1], ls->dir[i][2],
            ls->col[i][0], ls->col[i][1], ls->col[i][2],
        };
        // SetLightMatrix writes pLight[0] = 2 (D3DLIGHT_DIRECTIONAL) and stores
        // the normalised light POSITION in the direction field, so [3..5] is a
        // D3D dvDirection: the direction the light travels. D3D's diffuse term
        // is dot(N, -dvDirection), hence the negation. Dotting without it lit
        // only the faces pointing away from the camera - the options-menu lights
        // all sit just behind the model (z = -780 with the model at z = -700),
        // so the visible side came out at ambient level (~10%).
        float d = -(nx * L[3] + ny * L[4] + nz * L[5]);
        if (d > 0.0f) {
            r += d * L[6];
            g += d * L[7];
            b += d * L[8];
        }
    }

    *outR = (r > 1.0f) ? 1.0f : r;
    *outG = (g > 1.0f) ? 1.0f : g;
    *outB = (b > 1.0f) ? 1.0f : b;
}

// ============================================================================
// FlushTmdObjects - transform, light and draw every queued TMD object.
//
// The queue entry's `depth` (the original OT depth) is not used for ordering:
// triangles from all objects go into one pool and are sorted individually by
// view-space Z, which is what the original's depth buffer did within an object.
//
// The scene sprites - the room background masks and the entities' ground
// shadows - are merged into that same far-to-near walk. The original put them
// and the entity primitives in one ordering table, and their keys are directly
// comparable with a triangle's view-space Z, because this port stores every
// scene primitive at depthSort = OT index * 16 while an entity enters the table
// at t[2] >> 4 (FUN_00483250 passes depthShift 4). Drawing the whole TMD pass
// first and the sprites afterwards - which is what this did - put every mask in
// front of the player unconditionally, whichever side of the wall she was
// standing on, and every shadow in front of every mask.
//
// The shared PC path interleaves scene sprites in painter order. In the
// isolated Dreamcast opening, binary-alpha room masks additionally write/test
// the same reciprocal PVR depth as model triangles; shadows remain translucent.
// ============================================================================
// 255 room sprites (the count is a byte) + shadows + the 2D billboard effects.
// Above MAX_SPRITE_COMMANDS (300) on purpose: the whole queue is the ceiling on
// how many scene depths can exist, so this bound can never actually be reached.
#define TMD_MAX_SCENE_DEPTHS  320

#ifdef RE1DC_DIRECT_OPENING_TEST
// The triangle step of FlushTmdObjects for an object whose primitives are
// translated (TmdPrimitiveProgram) and whose vertices are finished (`mv`,
// with view z and clip flags by ordinal): the same near clip, back-face test,
// triangulation, depth and record as the general loop there, in the same
// order, without its per-corner lookups and range checks. Returns how many
// triangles it added at outTris/outKeys, given `collected` already there.
static int TmdEmitTriangles(const WORD* program, int listCount, int corners,
                            const float* vbuf, const Re1DcModelVertex* mv,
                            const float* vz, const char* clipped,
                            DWORD tex, float triAlpha, int otDepth,
                            TmdTriDc* outTris, TmdSortKey* outKeys, int collected)
{
    int added = 0;
    for (int p = 0; p < listCount; p++) {
        const WORD* q = program + p * 8;
        if (q[0] == 0xFFFF) continue;
        int clipSum = clipped[q[0]] + clipped[q[1]] + clipped[q[2]];
        if (corners == 4) clipSum += clipped[q[3]];
        if (clipSum != 0) continue;
        const float x0 = mv[q[0]].x, y0 = mv[q[0]].y;
        const float x1 = mv[q[1]].x, y1 = mv[q[1]].y;
        const float x2 = mv[q[2]].x, y2 = mv[q[2]].y;
        const float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
        if (area <= 0.0f) continue;
        if (s_emitClip && !tmd_in_quad(s_reflectionScreen, (x0 + x1 + x2) * (1.0f / 3.0f),
                                       (y0 + y1 + y2) * (1.0f / 3.0f))) continue;
        for (int t = 0; t < corners - 2; t++) {
            if (collected + added >= TMD_MAX_TRIS_COLLECT) continue;
            const WORD i0 = q[0], i1 = q[t + 1], i2 = q[t + 2];
            TmdTriDc* d = &outTris[added];
            d->tri.v[0] = &mv[i0];
            d->tri.v[1] = &mv[i1];
            d->tri.v[2] = &mv[i2];
            d->tri.uv[0] = vbuf + q[4] * 11 + 9;
            d->tri.uv[1] = vbuf + q[5 + t] * 11 + 9;
            d->tri.uv[2] = vbuf + q[6 + t] * 11 + 9;
            d->tri.reference = NULL;
            const float depth = (vz[i0] + vz[i1] + vz[i2]) * (1.0f / 3.0f);
            d->depth = depth;
            d->tex = tex;
            d->alpha = triAlpha;
            d->otDepth = otDepth;
            outKeys[added].depth = depth;
            outKeys[added].otDepth = otDepth;
            outKeys[added].index = collected + added;
            added++;
        }
    }
    return added;
}
// View z and clip flags of this frame's finished vertices, beside them.
static float s_modelVz[TMD_MODEL_VERTICES];
static char  s_modelClip[TMD_MODEL_VERTICES];
#endif

#if defined(RE1DC_DIRECT_OPENING_TEST) && defined(RE1DC_VERIFY_MODEL_PASS)
// Verification build only: run Re1DcFinishVertices on `job` into scratch
// copies and compare with what the C loop produced (`reference`, and the
// job's own sx/sy/vz/clipped arrays). g_Re1DcVertexVerify: vertices compared,
// largest screen-position difference (thousandths of a pixel), largest
// relative depth difference (millionths), clip flags differing, colour
// channels differing by more than one step.
volatile unsigned int g_Re1DcVertexVerify[5];
static void TmdVerifyFinishedVertices(const Re1DcVertexJob& job,
                                      const Re1DcModelVertex* reference,
                                      const char* referenceClipped)
{
    Re1DcVertexJob copy = job;
    float* vz = new float[job.count];
    char* clipped = new char[job.count];
    Re1DcModelVertex* out = new Re1DcModelVertex[job.count];
    copy.vz = vz; copy.clipped = clipped; copy.out = out;
    Re1DcFinishVertices(&copy);
    for (int k = 0; k < job.count; k++) {
        const int v = job.list[k];
        ++g_Re1DcVertexVerify[0];
        if (clipped[k] != referenceClipped[v]) { ++g_Re1DcVertexVerify[3]; continue; }
        if (clipped[k]) continue;
        const float dx = fabsf(out[k].x - reference[k].x);
        const float dy = fabsf(out[k].y - reference[k].y);
        const unsigned int pos = (unsigned int)((dx > dy ? dx : dy) * 1000.0f);
        if (pos > g_Re1DcVertexVerify[1]) g_Re1DcVertexVerify[1] = pos;
        const float dz = fabsf(out[k].z - reference[k].z) / reference[k].z;
        const unsigned int rel = (unsigned int)(dz * 1000000.0f);
        if (rel > g_Re1DcVertexVerify[2]) g_Re1DcVertexVerify[2] = rel;
        for (int shift = 0; shift < 32; shift += 8) {
            const int a = (int)((out[k].argb >> shift) & 0xFF);
            const int b = (int)((reference[k].argb >> shift) & 0xFF);
            if (a - b > 1 || b - a > 1) ++g_Re1DcVertexVerify[4];
        }
    }
    delete[] vz; delete[] clipped; delete[] out;
}

// Verification build only: the triangle step run the fast way
// (TmdEmitTriangles) on the C loop's results, compared record by record with
// what the general loop produced for the same object (`count` records from
// `first`). g_Re1DcEmitVerify: objects compared, objects differing.
volatile unsigned int g_Re1DcEmitVerify[2];
static void TmdVerifyEmit(const WORD* program, int listCount, int corners,
                          const float* vbuf, const Re1DcModelVertex* mv,
                          const TmdVertexRemap* remap, const float* vzArr,
                          const char* clippedArr, DWORD tex, float triAlpha,
                          int otDepth, int first, int count)
{
    const int n = remap->uniqueCount;
    float* vz = new float[n];
    char* clipped = new char[n];
    for (int k = 0; k < n; k++) {
        vz[k] = vzArr[remap->unique[k]];
        clipped[k] = clippedArr[remap->unique[k]];
    }
    TmdTriDc* tris = new TmdTriDc[TMD_MAX_TRIS_COLLECT];
    TmdSortKey* keys = new TmdSortKey[TMD_MAX_TRIS_COLLECT];
    const int added = TmdEmitTriangles(program, listCount, corners, vbuf, mv, vz,
                                       clipped, tex, triAlpha, otDepth, tris, keys, first);
    bool same = added == count;
    for (int i = 0; same && i < count; i++) {
        const TmdTriDc& a = g_tmdTrisDc[first + i];
        const TmdTriDc& b = tris[i];
        for (int k = 0; k < 3; k++)
            if (a.tri.v[k] != b.tri.v[k] || a.tri.uv[k] != b.tri.uv[k]) same = false;
        if (memcmp(&a.depth, &b.depth, sizeof(float)) != 0 || a.tex != b.tex ||
            a.alpha != b.alpha || a.otDepth != b.otDepth)
            same = false;
        if (memcmp(&g_tmdTriOrder[first + i], &keys[i], sizeof(TmdSortKey)) != 0)
            same = false;
    }
    ++g_Re1DcEmitVerify[0];
    if (!same) ++g_Re1DcEmitVerify[1];
    delete[] vz; delete[] clipped; delete[] tris; delete[] keys;
}
#endif

void FlushTmdObjects(void)
{
    int queued = g_tmdQueueCount;
#ifdef RE1DC_VERBOSE_HUD
    int lightPeak = 0;
    static unsigned int diagnosticFrames = 0;
    if((++diagnosticFrames % 30) == 0)
        printf("RE1 TMD: frame=%u queued=%d light=%u\n",
               diagnosticFrames, queued, g_tmdLight != NULL);
#endif

    // Nothing appends sprite commands from here to the end of this function,
    // so the queue is sorted once for all the range flushes below.
    SpriteQueue_BeginSortedFlush();

    unsigned int maskDepths[TMD_MAX_SCENE_DEPTHS];
    const int    maskCount  = SpriteQueue_CollectSceneDepths(maskDepths, TMD_MAX_SCENE_DEPTHS);
    // The same depths as floats, for the comparison with each triangle's
    // depth below. Converted once here rather than once per triangle:
    // unsigned-to-float conversion is done in double precision on the SH-4.
    float maskDepthsF[TMD_MAX_SCENE_DEPTHS];
    for (int i = 0; i < maskCount; i++) maskDepthsF[i] = (float)maskDepths[i];
    int          maskIdx    = 0;
    unsigned int maskCursor = 0xFFFFFFFFu;

    if (queued > 0 && g_tmdLight != NULL && Marni_DX() != NULL) {
#ifdef RE1DC_VERBOSE_HUD
        int skippedGeometry = 0, primitiveTotal = 0, clippedPrimitives = 0;
        int backfacePrimitives = 0, zeroAreaPrimitives = 0;
        int negativeAreaPrimitives = 0, usableGeometry = 0, scratchFailures = 0;
        int vertexCountTotal = 0, nonzeroVertexCount = 0;
        bool probeCaptured = false;
        int visibleTriangles = 0, unlitObjects = 0, finalColorPeak = 0;
        int minScreenX = 1000000, maxScreenX = -1000000;
        int minScreenY = 1000000, maxScreenY = -1000000;
        int ambientMax = 0;
        int rawColorPeak = 0, nonzeroVertexColors = 0, texturedObjects = 0;
#endif
        float scaleX, scaleY;
        MarniGetRenderScale(&scaleX, &scaleY);
        float cx = (float)g_SubpixelOffsetX * scaleX;
        float cy = (float)g_SubpixelOffsetY * scaleY;
#ifdef RE1DC_DIRECT_OPENING_TEST
        for (int k = 0; k < 4; k++) {
            s_reflectionScreen[k * 2] = s_reflectionQuad[k * 2] * scaleX;
            s_reflectionScreen[k * 2 + 1] = s_reflectionQuad[k * 2 + 1] * scaleY;
        }
#endif
        // Project in GAME-SPACE (320x240) exactly like the original GTE
        // (GteMatrix.cpp: sx = x*param/z + 160, sy = ... + 120) and only then
        // apply the render scales - X and Y SEPARATELY. The old code folded
        // scaleX into f and applied it to both axes, which was fine while the
        // backbuffer shared the logical 4:3 (640x480 of 320x240) but inflates
        // the models by scaleX/scaleY on the 16:9 native-resolution
        // fullscreen backbuffer (models render ~1.33x too tall, i.e. "closer
        // to the camera"). The pre-rendered backgrounds stretch anisotropically,
        // so the models must too.
        float fg = (float)g_sceneRenderParam;

        // Near plane. The original marks a vertex clipped when its view-space Z
        // is under TWICE the projection distance (0x00447023-0x0044703c):
        //     MOV EAX, [EBP + 0x44]   ; the projection distance (g_primParam,
        //                             ; which FUN_0040a8f0 loads from
        //                             ; g_sceneRenderParam - the RDT camera fov)
        //     ADD EAX, EAX            ; 2 * f
        //     CMP EAX, EBX            ; EBX = (int)vz
        //     JLE  -> [vtx+0x18] = 0  ; keep
        //             [vtx+0x18] = 1  ; clip
        // and drops a primitive whose vertices' clip flags do not sum to zero
        // (the `... + ... + ... == 0` test guarding every AddPrim in
        // FUN_00446e40). This port used 1.0, i.e. "behind the eye" only, so
        // anything that came within a few hundred units of the camera still
        // projected - blown up until it filled the frame. That is the boulder
        // pinning itself against the wall the room-30F0 camera looks out of,
        // and the crank-driven bridge wall as it swings through the eye point.
        //
        // vz is in world units, so this must use the UNSCALED parameter: f
        // above carries the render-resolution scale purely to turn view space
        // into pixels.
        float nearZ = 2.0f * (float)g_sceneRenderParam;
        if (nearZ < TMD_NEAR_Z) nearZ = TMD_NEAR_Z;   // fov never read / zero
#ifdef RE1DC_DIRECT_OPENING_TEST
        // Port addition: Master of Knifing's first-person arm comes right up
        // to the eye, and its enemies come close; the DS's near plane.
        if (g_knifeMode != 0) nearZ = KNIFE_NEAR_Z;
#endif

        // Triangles are collected across every queued object and submitted only
        // after a per-triangle depth sort. The original inserts each TMD object
        // into the ordering table at a single depth and lets the D3D depth
        // buffer resolve the triangles inside it; MarniDX::DrawTriangles carries
        // no Z, so without this the far side of each limb paints over its own
        // near side and the model renders as a dark shell.
        int collected = 0;
#ifdef RE1DC_DIRECT_OPENING_TEST
        int modelVertexCount = 0;      // used of s_modelVertices this frame
#endif
        RE1DC_DRAW(-1);

        for (int i = 0; i < queued; i++) {
            TmdDrawEntry* e = &g_tmdQueue[i];

            // TmdQueueObject only ever stores a slot inside g_tmdObjectBuffer,
            // so a null slot means this record was never filled - i.e. the
            // count outran the writes. Dereferencing it read address 4 and
            // faulted; skip it and say so instead.
            if (e->elem == NULL) {
                dbg_printf("FlushTmdObjects: unfilled queue entry %d of %d "
                           "(objData=%p objIndex=%d)\n",
                           i, queued, (void*)e->objData, e->objIndex);
                continue;
            }

            CMarniViewport2* elem = (CMarniViewport2*)e->elem;
#ifdef RE1DC_DIRECT_OPENING_TEST
            const int collectedBefore = collected;
            s_emitClip = s_queueClip[i] != 0;
#endif

            const float* vbuf = (const float*)elem->m_pVertexBuffer;
            const WORD*  ibuf = (const WORD*)elem->m_pIndexBuffer;
            int vtxCount = (int)elem->m_vertexCount;
            int listCount = (int)elem->m_listCount;
            int primType = (int)elem->m_primitiveType;
            if (vbuf == NULL || ibuf == NULL || vtxCount <= 0 || listCount <= 0)
            {
#ifdef RE1DC_VERBOSE_HUD
                ++skippedGeometry;
#endif
                continue;
            }
            if (primType != 3 && primType != 4)
                continue;
#ifdef RE1DC_VERBOSE_HUD
            ++usableGeometry;
            primitiveTotal += listCount;
#endif

            // Read the transform and texture handle now (see TmdQueueObject):
            // both are written to the object entry after it was queued.
            const float* M = (const float*)(e->objData + 0x08);
            // A NULL slot marks a complex-pool entry. Those are only ever built
            // from textured triangle primitives (ComplexTmdObjectSetup filters
            // on flags == 0x34000609) and their 0x38-byte element has no +0x48
            // flag to read, so the texture is unconditional there.
            DWORD tex = (e->slot == NULL || *(DWORD*)(e->elem + 0x48) != 0)
                        ? *(DWORD*)(e->objData + 0x58) : 0;
#ifdef RE1DC_VERBOSE_HUD
            if (tex != 0) ++texturedObjects;
#endif
            // Render flags at +0x80: bit 2 = unlit, take the vertex colour as
            // it stands (see the layout note at the top of this file).
            bool unlit = (*(DWORD*)(e->objData + 0x80) & 2) != 0;
#ifdef RE1DC_VERBOSE_HUD
            if (unlit) ++unlitObjects;
            if ((int)g_tmdLight[i].ambient > ambientMax)
                ambientMax = (int)g_tmdLight[i].ambient;
#endif

            // Per-object colour scale. Marni3DObject's store loop writes 1.0f
            // to all three at load (Marni3DObject.cpp, `puVar4[0..2]`), and
            // scd_model_tint_apply -> TmdObjectTintSet (0x00485fa0) overwrites
            // them with `1.0 + delta` to tint a whole model at runtime.
            const float objScaleR = *(float*)(e->objData + 0x5C);
            const float objScaleG = *(float*)(e->objData + 0x60);
            const float objScaleB = *(float*)(e->objData + 0x64);

            // Blend weight at +0x68, INDEPENDENT of the unlit flag.
            // CMarniDirect3DTMD::Create zeroes the field (puVar4[3] = 0 at
            // 0x00415650), so an object nobody marked semi-transparent reads 0
            // here. Three writers set it:
            //   CreateTmdObjectInternal (0x00483910) - room/entity TMDs; it
            //     happens to set the unlit bit as well, which is what made
            //     gating on that bit look right,
            //   FUN_00483270 (0x004834d2), which re-stamps the anim object's
            //     +0x14 into +0x68/+0x78 of all 31 records every frame, and
            //   the item viewer (0x0048467f) - it stamps DAT_004d2c10 into
            //     +0x68/+0x78 of every record and sets NO flag at all.
            // Gating on the unlit bit therefore dropped the examine screen's
            // 50% pass entirely: the glass bottles rendered solid.
            //
            // The value is the weight of the BACKGROUND, not the opacity of
            // the model - the two are inverted. The proof is the per-texel
            // semi-transparency pass (FUN_00484dc0): its whole job is to draw
            // the opaque part of a model back over the translucent copy, and
            // `Create` leaves its +0x68 at 0. Read as opacity, 0 makes that
            // pass invisible; read as a background weight, 0 is exactly "let
            // none of the background through". The same reading is what makes
            // `blendMode == 0 -> +0x14 = 0` mean opaque in
            // CreateTmdObjectInternal, and it puts abr 0 - the common case,
            // table value 0x80 - on 0.5*src + 0.5*dst, the PS1 B/2 + F/2 rule
            // exactly.
            //
            // 0.5 maps to 0.5 either way, so this only moves objects that are
            // NOT half-transparent. In practice that is room 20A0's tank water:
            // cmd_omodel_set writes 0x004d2be0 = 0x30 for that one model
            // (0x00461df2, the only site in the game), which becomes 0.1875
            // background = 81% opaque. It had been rendering at 19% opacity - a
            // dark wash you could read the wallpaper through instead of a solid
            // green tank.
            float triAlpha = 1.0f;
            {
                float bgWeight = *(float*)(e->objData + 0x68);
                if (bgWeight > 0.0f && bgWeight <= 1.0f) triAlpha = 1.0f - bgWeight;
            }

            // Transform + project + light every vertex.
            // The scratch is one grow-only block reused by every object and
            // every frame: 4 float planes for position, 3 for colour and one
            // byte plane for the clip flags (8 floats per vertex in all).
            // Allocating three blocks per object per frame meant a few
            // hundred heap round trips a frame, and an object whose
            // allocation failed was skipped without a trace.
            static float* s_vertexScratch = NULL;
            static int    s_vertexScratchCount = 0;
            if (vtxCount > s_vertexScratchCount) {
                float* grown = (float*)realloc(s_vertexScratch,
                                               sizeof(float) * 8 * (size_t)vtxCount);
                if (grown == NULL) {
#ifdef RE1DC_VERBOSE_HUD
                    ++scratchFailures;
#endif
                    continue;
                }
                s_vertexScratch = grown;
                s_vertexScratchCount = vtxCount;
            }
            float* sx = s_vertexScratch;
            float* sy = sx + vtxCount;
            float* vzArr = sx + vtxCount * 2;   // view-space Z, for the depth sort
            float* cr = sx + vtxCount * 4;
            float* cg = cr + vtxCount;
            float* cb = cg + vtxCount;
            char* clipped = (char*)(sx + vtxCount * 7);

            // First normal (flat-shaded primitives only fill vertex 0)
            float flatN[3] = { vbuf[3], vbuf[4], vbuf[5] };

#ifdef RE1DC_DIRECT_OPENING_TEST
            // TmdComputeLight's work, split by what changes per object and
            // what per vertex. It turns each normal into view space and dots
            // it with each light; dotting the untransformed normal with each
            // light turned back into the object's own space is the same sum
            // ((R n) . L == n . (R^T L)), so that turn is done here, once for
            // the object, and the ambient colour is unpacked once too. The
            // console spent most of a busy room's frame in this loop.
            const TmdLightState* objLight = &g_tmdLight[i];
            const float ambientR = (float)((objLight->ambient >> 16) & 0xFF) / 255.0f;
            const float ambientG = (float)((objLight->ambient >> 8)  & 0xFF) / 255.0f;
            const float ambientB = (float)( objLight->ambient        & 0xFF) / 255.0f;
            float objectLight[3][3];
            for (int l = 0; l < 3; l++) {
                const float* L = objLight->dir[l];
                for (int j = 0; j < 3; j++)
                    objectLight[l][j] = -(M[4 * j] * L[0] + M[4 * j + 1] * L[1] + M[4 * j + 2] * L[2]);
            }
#endif

            // PSXObject_Store writes three separate vertices per triangle, so
            // a mesh vertex shared by six triangles is stored - and would be
            // transformed and lit - six times. Everything computed below for
            // a vertex depends only on its position, normal and colour (the
            // first nine floats) and on values fixed for the whole object, so
            // two vertices whose nine floats are bit-identical produce
            // bit-identical results. Look each one up in a small hash table
            // and copy the earlier result instead of recomputing it. The
            // table is tagged with a per-object stamp rather than cleared.
#ifdef RE1DC_DIRECT_OPENING_TEST
            // The Dreamcast transforms and lights only the vertices that are
            // their own first (TmdVertexRemapFor); the triangles below read
            // every other one's results from its first. Without a remembered
            // answer it falls back to the per-frame lookup.
            TmdVertexRemap* remap = TmdVertexRemapFor(vbuf, vtxCount);
            const bool dedup = remap == NULL && vtxCount <= TMD_DEDUP_SLOTS / 2;
            const int computeCount = remap != NULL ? remap->uniqueCount : vtxCount;
            RE1DC_COUNT(RE1DC_COUNTER_OBJECTS, 1);
            RE1DC_COUNT(RE1DC_COUNTER_VERTICES, vtxCount);
            RE1DC_COUNT(RE1DC_COUNTER_LIT, computeCount);
#else
            const bool dedup = vtxCount <= TMD_DEDUP_SLOTS / 2;
            const int computeCount = vtxCount;
#endif
            if (dedup && ++s_dedupStamp == 0) {
                memset(s_dedupStamps, 0, sizeof(s_dedupStamps));
                s_dedupStamp = 1;
            }

#ifdef RE1DC_DIRECT_OPENING_TEST
            // Room for this object's finished vertices (see TmdTriDc); their
            // place is modelBase + ordinal.
            if (modelVertexCount + computeCount > TMD_MODEL_VERTICES) {
                RE1DC_COUNT(RE1DC_COUNTER_ARENA_FULL, 1);
                RE1DC_DRAW(0);
                continue;
            }
            const int modelBase = modelVertexCount;
            // With a remembered list of distinct vertices the per-vertex work
            // runs on the SH-4's vector instructions (Re1DcFinishVertices,
            // dreamcast/port/vertex_kos.cpp); the loop below is the fallback
            // and, in the verification build, the reference.
            Re1DcVertexJob job;
            if (remap != NULL) {
                job.vbuf = vbuf;
                job.list = remap->unique;
                job.count = computeCount;
                job.matrix = M;
                job.fg = fg; job.cx = cx; job.cy = cy;
                job.scaleX = scaleX; job.scaleY = scaleY; job.nearZ = nearZ;
                job.unlit = unlit ? 1 : 0;
                job.tint[0] = job.objScale[0] = objScaleR;
                job.tint[1] = job.objScale[1] = objScaleG;
                job.tint[2] = job.objScale[2] = objScaleB;
                job.alpha = triAlpha;
                job.ambient[0] = ambientR; job.ambient[1] = ambientG; job.ambient[2] = ambientB;
                memcpy(job.light, objectLight, sizeof(job.light));
                memcpy(job.lightColor, objLight->col, sizeof(job.lightColor));
                job.flatN = flatN;
                job.vz = &s_modelVz[modelBase];
                job.clipped = &s_modelClip[modelBase];
                job.out = &s_modelVertices[modelBase];
            }
#ifdef RE1DC_VERIFY_MODEL_PASS
            const bool finished = false;
#else
            const bool finished = remap != NULL;
            if (finished) Re1DcFinishVertices(&job);
#endif
#else
            const bool finished = false;
#endif

            for (int k = 0; k < (finished ? 0 : computeCount); k++) {
#ifdef RE1DC_DIRECT_OPENING_TEST
                const int v = remap != NULL ? remap->unique[k] : k;
#else
                const int v = k;
#endif
                const float* vtx = vbuf + v * 11;
                if (dedup) {
                    const DWORD* w = (const DWORD*)vtx;
                    DWORD hash = w[0] + w[1] * 0x9E3779B1u + w[2] * 0x85EBCA6Bu
                               + w[3] * 0xC2B2AE35u + w[4] * 0x27D4EB2Fu
                               + w[5] * 0x165667B1u + (w[6] ^ w[7] ^ w[8]);
                    hash ^= hash >> 13;
                    unsigned int slot = hash & (TMD_DEDUP_SLOTS - 1);
                    int same = -1;
                    for (;;) {
                        if (s_dedupStamps[slot] != s_dedupStamp) {
                            s_dedupStamps[slot] = s_dedupStamp;
                            s_dedupVertex[slot] = (WORD)v;
                            break;
                        }
                        const DWORD* o = (const DWORD*)(vbuf + s_dedupVertex[slot] * 11);
                        if (o[0] == w[0] && o[1] == w[1] && o[2] == w[2] &&
                            o[3] == w[3] && o[4] == w[4] && o[5] == w[5] &&
                            o[6] == w[6] && o[7] == w[7] && o[8] == w[8]) {
                            same = s_dedupVertex[slot];
                            break;
                        }
                        slot = (slot + 1) & (TMD_DEDUP_SLOTS - 1);
                    }
                    if (same >= 0) {
                        sx[v] = sx[same]; sy[v] = sy[same]; vzArr[v] = vzArr[same];
                        cr[v] = cr[same]; cg[v] = cg[same]; cb[v] = cb[same];
                        clipped[v] = clipped[same];
                        continue;
                    }
                }
                float x = vtx[0], y = vtx[1], z = vtx[2];
#ifdef RE1DC_VERBOSE_HUD
                ++vertexCountTotal;
                if (x != 0.0f || y != 0.0f || z != 0.0f) ++nonzeroVertexCount;
                float rawPeak = std::max(vtx[6], std::max(vtx[7], vtx[8]));
                int rawLevel = (int)(rawPeak * 255.0f + 0.5f);
                if (rawLevel > rawColorPeak) rawColorPeak = rawLevel;
                if (rawLevel > 0) ++nonzeroVertexColors;
#endif
                float vx = M[0] * x + M[4] * y + M[8]  * z + M[12];
                float vy = M[1] * x + M[5] * y + M[9]  * z + M[13];
                float vz = M[2] * x + M[6] * y + M[10] * z + M[14];

                vzArr[v] = vz;
                if (vz < nearZ) {
                    clipped[v] = 1;
                    sx[v] = sy[v] = 0.0f;
                }
                else {
                    clipped[v] = 0;
                    float iz = fg / vz;
                    sx[v] = cx + vx * iz * scaleX;
                    sy[v] = cy - vy * iz * scaleY;
                }
                if (unlit) {
                    // The original's else-branch at 0x00447043: no ambient, no
                    // lights, the vertex colour becomes the primitive colour.
                    // PSXObject_Store writes 1.0 for textured primitives, so a
                    // door renders at full texture brightness every time.
                    //
                    // The death-wound tint (JointSetColorTint) writes the
                    // object entry's colour floats at +0x5C and sets the unlit
                    // bit at +0x80 at runtime; the vertex buffer is built once
                    // at load and never re-synced, so an unlit entry with a
                    // tinted colour reads it here (the wounds on the corpse).
                    // Untinted entries keep 0 there and fall back to the
                    // buffered colour.
                    float tr = *(float*)(e->objData + 0x5C);
                    float tg = *(float*)(e->objData + 0x60);
                    float tb = *(float*)(e->objData + 0x64);
                    if (tr != 0.0f || tg != 0.0f || tb != 0.0f) {
                        cr[v] = tr; cg[v] = tg; cb[v] = tb;
                    } else {
                        cr[v] = vtx[6]; cg[v] = vtx[7]; cb[v] = vtx[8];
                    }
                }
                else {
                    // Lighting: vertices without a normal (flat prims) reuse
                    // the first vertex's normal.
                    const float* n = vtx + 3;
                    if (n[0] == 0.0f && n[1] == 0.0f && n[2] == 0.0f) n = flatN;
#ifdef RE1DC_DIRECT_OPENING_TEST
                    {
                        float r = ambientR, g = ambientG, b = ambientB;
                        for (int l = 0; l < 3; l++) {
                            const float d = n[0] * objectLight[l][0] + n[1] * objectLight[l][1]
                                          + n[2] * objectLight[l][2];
                            if (d > 0.0f) {
                                r += d * objLight->col[l][0];
                                g += d * objLight->col[l][1];
                                b += d * objLight->col[l][2];
                            }
                        }
                        cr[v] = (r > 1.0f) ? 1.0f : r;
                        cg[v] = (g > 1.0f) ? 1.0f : g;
                        cb[v] = (b > 1.0f) ? 1.0f : b;
                    }
#else
                    TmdComputeLight(&g_tmdLight[i], n, M, &cr[v], &cg[v], &cb[v]);
#endif
#ifdef RE1DC_VERBOSE_HUD
                    if (i == 0 && v == 0) {
                        s_tmdColorStats[0] = (int)(cr[v] * 255.0f + 0.5f);
                        s_tmdColorStats[1] = (int)(vtx[6] * 255.0f + 0.5f);
                        s_tmdColorStats[2] = (int)(objScaleR * 255.0f + 0.5f);
                        s_tmdColorStats[3] = (int)(objScaleG * 255.0f + 0.5f);
                        s_tmdColorStats[4] = (int)(objScaleB * 255.0f + 0.5f);
                    }
#endif
                    cr[v] *= vtx[6]; cg[v] *= vtx[7]; cb[v] *= vtx[8];
#ifdef RE1DC_VERBOSE_HUD
                    if (i == 0 && v == 0)
                        s_tmdColorStats[5] = (int)(cr[v] * 255.0f + 0.5f);
#endif
                    // The original multiplies the lit colour by the object's
                    // colour scale before the 0..255 clamp: 0x00447169
                    // (`FLD [EDI+0x5c]` then `FIMUL`), 0x0044719d for +0x60 and
                    // 0x004471b7 for +0x64. Only TWO of this function's SIX
                    // reads of +0x5C sit behind the `TEST [EDI+0x80],2` unlit
                    // gate at 0x00446e99 / 0x00447043 - this one does not.
                    //
                    // Without it a LIT model can never be tinted, because the
                    // only other reader is the unlit branch below. That is why
                    // the monster plant's poison pulse accumulated a correct
                    // (2,-3,0) into all 15 joint objects of all six plants and
                    // nothing changed on screen. Untinted objects hold 1.0f
                    // here, so this is a no-op for them.
                    cr[v] *= objScaleR; cg[v] *= objScaleG; cb[v] *= objScaleB;
#ifdef RE1DC_VERBOSE_HUD
                    if (i == 0 && v == 0)
                        s_tmdColorStats[6] = (int)(cr[v] * 255.0f + 0.5f);
                    // Record actual lit vertex colour, after room lighting
                    // and object tint. This distinguishes a loaded but black
                    // model from one whose lit triangles reached the GPU.
                    float peak = std::max(cr[v], std::max(cg[v], cb[v]));
                    int level = (int)(peak * 255.0f + 0.5f);
                    if (level > 255) level = 255;
                    if (level > lightPeak) lightPeak = level;
#endif
                }
#ifdef RE1DC_VERBOSE_HUD
                float finalPeak = std::max(cr[v], std::max(cg[v], cb[v]));
                int finalLevel = (int)(finalPeak * 255.0f + 0.5f);
                if (finalLevel > finalColorPeak) finalColorPeak = finalLevel;
#endif
            }
#ifdef RE1DC_DIRECT_OPENING_TEST
            // The fallback's vertices, finished for the PowerVR (see
            // TmdTriDc). A clipped one is never drawn (its primitive is
            // dropped below), so it is left as it is.
            if (!finished) {
                for (int k = 0; k < computeCount; k++) {
                    const int v = remap != NULL ? remap->unique[k] : k;
                    if (clipped[v]) continue;
                    Re1DcModelVertex& mv = s_modelVertices[modelBase + k];
                    mv.x = sx[v];
                    mv.y = sy[v];
                    mv.z = 100000.0f / vzArr[v];
                    mv.argb = TmdPackColor(cr[v], cg[v], cb[v], triAlpha);
                }
            }
            // REBIRTH MODE: the gas model's colours times the DS's gas light
            // (RoomObjectRender): the DS lights it, its colour scaling with the
            // light's each channel.
            if (s_rbTintTmd != NULL && (const BYTE*)e->objData >= s_rbTintTmd &&
                (const BYTE*)e->objData < s_rbTintTmd + 0x1594) {
                for (int k = 0; k < computeCount; k++) {
                    Re1DcModelVertex& mv = s_modelVertices[modelBase + k];
                    DWORD c = mv.argb & 0xff000000u;
                    for (int ch = 0; ch < 3; ch++) {
                        const int sh = 16 - ch * 8;
                        c |= (DWORD)((float)((mv.argb >> sh) & 0xff) * s_rbTint[ch] + 0.5f) << sh;
                    }
                    mv.argb = c;
                }
            }
#ifdef RE1DC_VERIFY_MODEL_PASS
            // The vector path, run beside the C loop just done, compared.
            if (remap != NULL)
                TmdVerifyFinishedVertices(job, &s_modelVertices[modelBase], clipped);
#endif
            modelVertexCount += computeCount;
#endif
            RE1DC_DRAW(0);      // vertices transformed and lit

            // Emit triangles
#ifdef RE1DC_DIRECT_OPENING_TEST
            const WORD* program = remap != NULL
                ? TmdPrimitiveProgram(remap, ibuf, listCount, primType, vtxCount) : NULL;
            if (finished && program != NULL) {
                collected += TmdEmitTriangles(program, listCount, primType == 3 ? 3 : 4,
                                              vbuf, &s_modelVertices[modelBase],
                                              &s_modelVz[modelBase], &s_modelClip[modelBase],
                                              tex, triAlpha, e->depth,
                                              &g_tmdTrisDc[collected], &g_tmdTriOrder[collected],
                                              collected);
            }
            if (finished && program == NULL) {
                // No memory for the translation: the general loop below, on
                // the finished vertices' results spread back by vertex.
                for (int v = 0; v < vtxCount; v++) {
                    const int k = remap->ordinal[v];
                    clipped[v] = s_modelClip[modelBase + k];
                    vzArr[v] = s_modelVz[modelBase + k];
                    sx[v] = s_modelVertices[modelBase + k].x;
                    sy[v] = s_modelVertices[modelBase + k].y;
                }
            }
            const bool emitted = finished && program != NULL;
#else
            const bool emitted = false;
#endif
            for (int pIdx = 0; pIdx < (emitted ? 0 : listCount); pIdx++) {
                WORD idx[4];
                int vertsInPrim = (primType == 3) ? 3 : 4;
                const WORD* ip = ibuf + pIdx * vertsInPrim;
                idx[0] = ip[0]; idx[1] = ip[1]; idx[2] = ip[2];
                if (vertsInPrim == 4) idx[3] = ip[3];

                bool oob = false;
                for (int v = 0; v < vertsInPrim; v++)
                    if (idx[v] >= vtxCount) { oob = true; break; }
                if (oob) continue;
                // uvIdx keeps each corner's own vertex for its texture
                // coordinates, which are not part of what makes two vertices
                // identical; idx then names the one whose results were kept.
                WORD uvIdx[4] = { idx[0], idx[1], idx[2], (WORD)(vertsInPrim == 4 ? idx[3] : 0) };
#ifdef RE1DC_DIRECT_OPENING_TEST
                if (remap != NULL)
                    for (int v = 0; v < vertsInPrim; v++) idx[v] = remap->first[idx[v]];
#endif

                // Both the near-clip and the backface test are decided ONCE per
                // primitive and gate all of its triangles, exactly as the
                // original does - a quad never loses only one of its halves.
                //
                // Near clip: the original's guard is
                // `clip[a] + clip[b] + clip[c] (+ clip[d]) == 0`, i.e. one
                // clipped vertex drops the whole packet.
                int clipSum = 0;
                for (int v = 0; v < vertsInPrim; v++) clipSum += clipped[idx[v]];
                if (clipSum != 0) {
#ifdef RE1DC_VERBOSE_HUD
                    ++clippedPrimitives;
#endif
                    continue;
                }

                // Backface cull. The original tests
                //     0 < (ya - yb) * (xc - xb) + (yc - yb) * (xb - xa)
                // over the packet's FIRST THREE screen vertices (the condition
                // in front of every AddPrim in FUN_00446e40), which expands
                // term for term to the signed area below - so there is no
                // winding convention left to choose. This port previously drew
                // both sides and leaned on the depth buffer; that is what let
                // an object the camera sits inside paint its far shell over the
                // whole frame, since every surviving triangle there is a back
                // face. The index buffer feeding this is byte-identical to the
                // original's (PSXObject_Store writes quads as base+0,+1,+3,+2),
                // so the vertex order the test sees is the original's too.
                float x0 = sx[idx[0]], y0 = sy[idx[0]];
                float x1 = sx[idx[1]], y1 = sy[idx[1]];
                float x2 = sx[idx[2]], y2 = sy[idx[2]];
                float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
#ifdef RE1DC_VERBOSE_HUD
                if (!probeCaptured && area == 0.0f) {
                    probeCaptured = true;
                    s_tmdVertexProbe[0] = idx[0];
                    s_tmdVertexProbe[1] = idx[1];
                    s_tmdVertexProbe[2] = idx[2];
                    for (int n = 0; n < 3; ++n) {
                        const float* vertex = vbuf + idx[n] * 11;
                        s_tmdVertexProbe[3 + n * 3] = (int)vertex[0];
                        s_tmdVertexProbe[4 + n * 3] = (int)vertex[1];
                        s_tmdVertexProbe[5 + n * 3] = (int)vertex[2];
                        s_tmdVertexProbe[12 + n * 2] = (int)(sx[idx[n]] * 1000.0f);
                        s_tmdVertexProbe[13 + n * 2] = (int)(sy[idx[n]] * 1000.0f);
                    }
                    const int indices[12] = {0, 4, 8, 1, 5, 9, 2, 6, 10, 12, 13, 14};
                    for (int n = 0; n < 12; ++n)
                        s_tmdVertexProbe[18 + n] = (int)(M[indices[n]] * 1000.0f);
                    const DWORD* bits = (const DWORD*)(vbuf + idx[0] * 11);
                    s_tmdVertexProbe[30] = bits[0];
                    s_tmdVertexProbe[31] = bits[1];
                    s_tmdVertexProbe[32] = bits[2];
                }
#endif
                if (area <= 0.0f) {
#ifdef RE1DC_VERBOSE_HUD
                    ++backfacePrimitives;
                    if (area == 0.0f) ++zeroAreaPrimitives;
                    else ++negativeAreaPrimitives;
#endif
                    continue;
                }
#ifdef RE1DC_DIRECT_OPENING_TEST
                if (s_emitClip && !tmd_in_quad(s_reflectionScreen, (x0 + x1 + x2) * (1.0f / 3.0f),
                                               (y0 + y1 + y2) * (1.0f / 3.0f))) continue;
#endif

                // Triangulate: (0,1,2) + (0,2,3) for quads
                for (int t = 0; t < vertsInPrim - 2; t++) {
                    WORD i0 = idx[0];
                    WORD i1 = idx[t + 1];
                    WORD i2 = idx[t + 2];
                    const WORD u0 = uvIdx[0], u1 = uvIdx[t + 1], u2 = uvIdx[t + 2];

                    x0 = sx[i0]; y0 = sy[i0];
                    x1 = sx[i1]; y1 = sy[i1];
                    x2 = sx[i2]; y2 = sy[i2];

                    if (collected >= TMD_MAX_TRIS_COLLECT) continue;

                    const float* v0 = vbuf + u0 * 11;
                    const float* v1 = vbuf + u1 * 11;
                    const float* v2 = vbuf + u2 * 11;
                    const float triDepth = (vzArr[i0] + vzArr[i1] + vzArr[i2]) * (1.0f / 3.0f);
#ifdef RE1DC_DIRECT_OPENING_TEST
                    {
                        TmdTriDc* d = &g_tmdTrisDc[collected];
                        // ordinal: the vertex's place among the object's
                        // distinct vertices (identity without a remap).
                        const int o0 = remap != NULL ? remap->ordinal[i0] : i0;
                        const int o1 = remap != NULL ? remap->ordinal[i1] : i1;
                        const int o2 = remap != NULL ? remap->ordinal[i2] : i2;
                        d->tri.v[0] = &s_modelVertices[modelBase + o0];
                        d->tri.v[1] = &s_modelVertices[modelBase + o1];
                        d->tri.v[2] = &s_modelVertices[modelBase + o2];
                        d->tri.uv[0] = v0 + 9;
                        d->tri.uv[1] = v1 + 9;
                        d->tri.uv[2] = v2 + 9;
#ifdef RE1DC_VERIFY_MODEL_PASS
                        d->tri.reference = g_tmdTris[collected].v;
#else
                        d->tri.reference = NULL;
#endif
                        d->depth = triDepth;
                        d->tex = tex;
                        d->alpha = triAlpha;
                        d->otDepth = e->depth;
                    }
#endif
#ifdef TMD_LEGACY_TRIS
                    TmdTri* t3 = &g_tmdTris[collected];
                    float* o = t3->v;
                    o[0]  = x0; o[1]  = y0; o[2]  = TmdDepthNdc(vzArr[i0]);
                    o[3]  = vzArr[i0];
                    o[4]  = v0[9];  o[5]  = v0[10];
                    o[6]  = cr[i0]; o[7]  = cg[i0]; o[8]  = cb[i0]; o[9]  = triAlpha;
                    o[10] = x1; o[11] = y1; o[12] = TmdDepthNdc(vzArr[i1]);
                    o[13] = vzArr[i1];
                    o[14] = v1[9];  o[15] = v1[10];
                    o[16] = cr[i1]; o[17] = cg[i1]; o[18] = cb[i1]; o[19] = triAlpha;
                    o[20] = x2; o[21] = y2; o[22] = TmdDepthNdc(vzArr[i2]);
                    o[23] = vzArr[i2];
                    o[24] = v2[9];  o[25] = v2[10];
                    o[26] = cr[i2]; o[27] = cg[i2]; o[28] = cb[i2]; o[29] = triAlpha;
                    t3->depth = triDepth;
                    t3->tex   = tex;
                    t3->alpha = triAlpha;
                    t3->otDepth = e->depth;
#endif
                    g_tmdTriOrder[collected].depth = triDepth;
                    g_tmdTriOrder[collected].otDepth = e->depth;
                    g_tmdTriOrder[collected].index = collected;
#ifdef RE1DC_VERBOSE_HUD
                    int ax = (int)x0, bx = (int)x1, cxProbe = (int)x2;
                    int ay = (int)y0, by = (int)y1, cyProbe = (int)y2;
                    minScreenX = std::min(minScreenX, std::min(ax, std::min(bx, cxProbe)));
                    maxScreenX = std::max(maxScreenX, std::max(ax, std::max(bx, cxProbe)));
                    minScreenY = std::min(minScreenY, std::min(ay, std::min(by, cyProbe)));
                    maxScreenY = std::max(maxScreenY, std::max(ay, std::max(by, cyProbe)));
                    if (std::max(x0, std::max(x1, x2)) >= 0.0f &&
                        std::min(x0, std::min(x1, x2)) < 640.0f &&
                        std::max(y0, std::max(y1, y2)) >= 0.0f &&
                        std::min(y0, std::min(y1, y2)) < 480.0f)
                        ++visibleTriangles;
#endif
                    collected++;
                }
            }
#if defined(RE1DC_DIRECT_OPENING_TEST) && defined(RE1DC_VERIFY_MODEL_PASS)
            if (program != NULL)
                TmdVerifyEmit(program, listCount, primType == 3 ? 3 : 4, vbuf,
                              &s_modelVertices[modelBase], remap, vzArr, clipped,
                              tex, triAlpha, e->depth, collectedBefore,
                              collected - collectedBefore);
#endif
            RE1DC_DRAW(1);      // triangles culled and collected
            RE1DC_COUNT(RE1DC_COUNTER_TRIANGLES, collected - collectedBefore);
        }

#ifdef RE1DC_VERBOSE_HUD
        s_lastTmdCollected = collected;
        s_lastTmdLightPeak = lightPeak;
        s_tmdGeometryStats[0] = usableGeometry;
        s_tmdGeometryStats[1] = skippedGeometry;
        s_tmdGeometryStats[2] = primitiveTotal;
        s_tmdGeometryStats[3] = clippedPrimitives;
        s_tmdGeometryStats[4] = backfacePrimitives;
        s_tmdGeometryStats[5] = scratchFailures;
        s_tmdGeometryStats[6] = zeroAreaPrimitives;
        s_tmdGeometryStats[7] = negativeAreaPrimitives;
        s_tmdGeometryStats[8] = vertexCountTotal;
        s_tmdGeometryStats[9] = nonzeroVertexCount;
        s_tmdVisibilityStats[0] = visibleTriangles;
        s_tmdVisibilityStats[1] = minScreenX;
        s_tmdVisibilityStats[2] = maxScreenX;
        s_tmdVisibilityStats[3] = minScreenY;
        s_tmdVisibilityStats[4] = maxScreenY;
        s_tmdVisibilityStats[5] = unlitObjects;
        s_tmdVisibilityStats[6] = finalColorPeak;
        s_tmdVisibilityStats[7] = ambientMax;
        s_tmdColorStats[7] = rawColorPeak;
        s_tmdColorStats[8] = nonzeroVertexColors;
        s_tmdColorStats[9] = texturedObjects;
        if((diagnosticFrames % 30) == 0)
            printf("RE1 TMD: frame=%u collected=%d geometry=%d missing=%d faces=%d clip=%d back=%d\n",
                   diagnosticFrames, collected, usableGeometry, skippedGeometry,
                   primitiveTotal, clippedPrimitives, backfacePrimitives);
#endif

        // The depth buffer resolves which face wins, so the sort is no longer
        // load-bearing for opaque geometry - it stays because it keeps the
        // alpha-blended triangles blending back-to-front and it groups runs of
        // one texture together, which halves the draw calls.
        // Ties on `depth` are not a curiosity - they are how the original draws
        // per-texel semi-transparency. It cannot blend individual texels, so it
        // queues the SAME geometry twice at two ordering-table depths: the whole
        // model at its blend weight, and a second, opaque copy whose texture has
        // every STP-flagged palette entry punched out to index 0. Room 20A0's
        // water tank is the room-object case (FUN_00484d90 / FUN_00484e40 /
        // FUN_00485000, the only site in the game); the item examine screen is
        // the other. Both passes project through the same matrix, so every
        // triangle's mean view Z is bit-identical and the primary key cannot
        // separate them - which left introsort's partitioning to decide which of
        // the two blended first.
        //
        // The ordering table is what decides it in the original: it is walked
        // from the highest index down to 0, so the LARGER depth draws first. The
        // tank's translucent pass sits at OT 469 and its opaque pass at OT 117 -
        // wash first, opaque over the top, punched texels keeping the wash. The
        // collection index is the last resort, so the whole order is
        // deterministic frame to frame.
        RE1DC_PHASE(2);     // transform, light, collect
        std::sort(g_tmdTriOrder, g_tmdTriOrder + collected,
                  [](const TmdSortKey& ta, const TmdSortKey& tb) {
            if (ta.depth != tb.depth)     return ta.depth > tb.depth;
            if (ta.otDepth != tb.otDepth) return ta.otDepth > tb.otDepth;
            return ta.index < tb.index;
        });
        RE1DC_PHASE(3);     // depth sort
        RE1DC_DRAW(-1);

#ifdef RE1DC_DIRECT_OPENING_TEST
        static const Re1DcModelTri* triList[TMD_MAX_TRIS_FLUSH];
#define TMD_SUBMIT_BATCH() SubmitTmdModelTriangles(triList, triCount, (MarniHandle)triTex, triWrite)
#else
        static float triVerts[TMD_MAX_TRIS_FLUSH * TMD_TRI_FLOATS];
#define TMD_SUBMIT_BATCH() SubmitTmdTriangles(triVerts, triCount, (MarniHandle)triTex, triWrite)
#endif
        int   triCount = 0;
        DWORD triTex   = 0;
        bool  triWrite = true;   // depth-WRITE mode of the batch in flight

        for (int k = 0; k < collected; k++) {
#ifdef RE1DC_DIRECT_OPENING_TEST
            const TmdTriDc* t3 = &g_tmdTrisDc[g_tmdTriOrder[k].index];
            // The records are visited in depth order, scattered through the
            // pool: ask for one a few ahead.
            if (k + 4 < collected) __builtin_prefetch(&g_tmdTrisDc[g_tmdTriOrder[k + 4].index]);
#else
            const TmdTri* t3 = &g_tmdTris[g_tmdTriOrder[k].index];
#endif
            const bool triWriteThis = t3->alpha >= 0.999f;

            // Every scene sprite farther than this triangle has to be on
            // screen before it. The batch in flight is behind them too, so it
            // goes down first.
            while (maskIdx < maskCount && maskDepthsF[maskIdx] > t3->depth) {
                if (triCount > 0) {
                    RE1DC_DRAW(2);
                    TMD_SUBMIT_BATCH();
                    RE1DC_DRAW(3);
                    triCount = 0;
                }
                RE1DC_DRAW(2);
                FlushSpriteCommandsRange(maskDepths[maskIdx], maskCursor, SPRITE_CLASS_SCENE);
                RE1DC_DRAW(4);
                maskCursor = maskDepths[maskIdx];
                maskIdx++;
            }

            if ((triCount > 0 && (t3->tex != triTex || triWriteThis != triWrite)) ||
                triCount >= TMD_MAX_TRIS_FLUSH) {
                RE1DC_DRAW(2);
                TMD_SUBMIT_BATCH();
                RE1DC_DRAW(3);
                triCount = 0;
            }
            triTex = t3->tex;
            triWrite = triWriteThis;
#ifdef RE1DC_DIRECT_OPENING_TEST
            triList[triCount] = &t3->tri;
#else
            memcpy(triVerts + triCount * TMD_TRI_FLOATS, t3->v, sizeof(t3->v));
#endif
            triCount++;
        }
        if (triCount > 0) {
            RE1DC_DRAW(2);
            TMD_SUBMIT_BATCH();
            RE1DC_DRAW(3);
        }
#undef TMD_SUBMIT_BATCH
    }
#ifdef RE1DC_VERBOSE_HUD
    else {
        s_lastTmdCollected = 0;
        s_lastTmdLightPeak = 0;
    }
#endif

    // The scene sprites nearer than the last triangle - and, when no entity was
    // queued at all, every one of them. Nothing else draws SPRITE_CLASS_SCENE,
    // so this drain is what guarantees they are not silently dropped.
    RE1DC_DRAW(2);
    if (maskIdx < maskCount) {
        FlushSpriteCommandsRange(0, maskCursor, SPRITE_CLASS_SCENE);
    }
    RE1DC_DRAW(4);
    SpriteQueue_EndSortedFlush();
    RE1DC_PHASE(4);         // triangle and scene-sprite submission

    g_tmdQueueCount = 0;
}

// (0x00481660) - Update entity lighting from RDT point lights
// Recomputes the 3 D3D lights based on the entity's distance to each RDT
// light. Lights with lightType == 0 are point lights with radial falloff
// (direction = light->entity, color attenuated by distance); the others are
// used as-is (directional).
void update_entity_lighting(VECTOR* entityPos)
{
    if (g_RdtPointer == NULL) return;

    for (int i = 0; i < 3; i++) {
        RDT_Light* light = &g_RdtPointer->lights[i];
        if (light->lightType == 0) {
            struct { int x, y, z; unsigned char r, g, b; } pointLight;
            pointLight.x = entityPos->x - light->pos_x;
            pointLight.y = entityPos->y - light->pos_y;
            pointLight.z = entityPos->z - light->pos_z;

            int atten = (int)(unsigned short)light->radius -
                        SquareRoot0(pointLight.z * pointLight.z +
                                    pointLight.x * pointLight.x);
            if (atten < 0) atten = 0;

            if ((unsigned short)light->radius == 0) {
                pointLight.r = pointLight.g = pointLight.b = 0;
            }
            else {
                pointLight.r = (unsigned char)((light->red   * atten) / (int)(unsigned short)light->radius);
                pointLight.g = (unsigned char)((light->green * atten) / (int)(unsigned short)light->radius);
                pointLight.b = (unsigned char)((light->blue  * atten) / (int)(unsigned short)light->radius);
            }
            FUN_0040ac80(i, &pointLight);
        }
        else {
            FUN_0040ac80(i, light);
        }
    }
}

// (0x0048c350) - render_entity: the in-game character renderer.
// Ghidra called this calc_entity_lighting, but the lighting maths lives in
// update_entity_lighting (0x00481660), which this calls once for the entity
// (and again per joint for types 0x0D/0x12) before drawing. The body is a
// per-joint loop: composes the camera matrix with the joint's world matrix,
// sets the light/rot matrices, and queues the joint's TMD object. Joints
// flagged 0x20 go to the path-trail step instead, flag 4 to the severed-limb
// ballistic step, and flags 0x74 render only inside the camera switch zone.
// Skipped for entity types 0x0D/0x12 with sub-type 1 (they render elsewhere).
// The menu-side twin is options_render_entity (0x004775b0).
void render_entity(Entity* ent)
{
#ifdef RE1DC_VERBOSE_HUD
    ++s_tmdPath[0];
#endif
    int param_1 = (int)ent;
    unsigned char* entBytes = (unsigned char*)ENTITY;

    if (((entBytes[1] == 0x0D) || (entBytes[1] == 0x12)) && (entBytes[2] == 1)) {
        return;
    }
#ifdef RE1DC_DIRECT_OPENING_TEST
    // Port addition: a costume's skirt bent for this pose (DressDeform.cpp).
    extern void Re1DcDressApply(Entity* ent);
    Re1DcDressApply(ent);
#endif

    g_animFrameIdSave = (unsigned int)((*(unsigned char*)(param_1 + 3) & 0x7f) == 0);

    unsigned char jointIdx = *(char*)(param_1 + 0x8d) - 1;
    MATRIX* pJoint = (MATRIX*)((unsigned int)jointIdx * 0x7c + *(int*)(param_1 + 0x98));

    update_entity_lighting((VECTOR*)(param_1 + 0x34));
#ifdef RE1DC_DIRECT_OPENING_TEST
    Knife_EntityLighting(ent);      // port addition: a knife fight's model lit as the DS lights it
#endif

    do {
        short jointFlags = pJoint->m[0][0];

        if ((entBytes[1] == 0x0D) || (entBytes[1] == 0x12)) {
            update_entity_lighting((VECTOR*)(pJoint[2].t + 1));
        }

        if ((jointFlags & 4) != 0) {
            g_svecScratch.x = 0;
            g_svecScratch.z = 0;
            g_svecScratch.y = 0x1e;
            pJoint->m[0][2] = -0x14;
            pJoint->m[1][1] = 0;
            pJoint->m[1][0] = 200;
            FUN_004896c0(pJoint, (short)0xffdd, (short)0xff9c, 1);
        }

        if ((jointFlags & 1) == 0) {
            if ((jointFlags & 0x20) != 0) {
                FUN_0048a210(pJoint);
            }
        }
        else {
            MATRIX localMatrix;
            ApplyLVAndMul0Matrix(&g_RoomCameraData, pJoint[2].m[0] + 2, &localMatrix);

            // Copy g_lightMatrix to g_matrixScratch
            MATRIX* src = &g_lightMatrix;
            MATRIX* dst = &g_matrixScratch;
            for (int i = 8; i != 0; i--) {
                *(unsigned int*)dst->m[0] = *(unsigned int*)src->m[0];
                src = (MATRIX*)(src->m[0] + 2);
                dst = (MATRIX*)(dst->m[0] + 2);
            }

            if (g_animFrameIdSave == 0) {
                if ((jointFlags & 0x74) != 0) goto checkSwitchZone;
doRender:
                if (((entBytes[1] != 18) || (g_stageId != STAGE_MANSION_RETURN_2F)) ||
                    ((g_roomId != ROOM_LESSON_ROOM) || (g_roomCameraId != 3))) {
                    g_entityJointPosX = pJoint->t[0];
                    SetLightMatrix(&g_matrixScratch);
                    SetRotAndTransMatrix(&localMatrix);
                    FUN_00483250(0, 0, 0, pJoint->t[1], 0, 4,
                        (BYTE*)&g_spriteAnimSlots[2] + (unsigned int)g_spriteAnimActive * 0x14);
                }
            }
            else if ((jointFlags & 0x74) != 0) {
checkSwitchZone:
                if (is_entity_in_switch_zone((VECTOR*)(pJoint[2].t + 1), g_CurrentRdtDataTypePtr) != 0) {
                    goto doRender;
                }
            }
        }

        pJoint = (MATRIX*)(pJoint[-4].m[0] + 2);
        bool done = (jointIdx == 0);
        jointIdx--;
        if (!done) continue;
        return;
    } while (true);
}


// (0x00483250) - Entity sprite rendering helper
// Forwards joint sprite data and depth shift to the TMD renderer.
// NOTE: 0x00483230 (tmd_render_object_cb) is a byte-identical twin of this
// thunk used by tyrant_draw_heart / FUN_00429d50 / FUN_00469d20 call sites;
// the port serves both from this single implementation.
void FUN_00483250(int p0, int p1, int p2, int p3, int p4, int p5, void* p6)
{
    // Assembly: MOV EAX,[ESP+0x18]; MOV ECX,[ESP+0x10]; PUSH EAX; PUSH ECX; CALL FUN_00483080
    // (also covers 0x00483230)
    FUN_00483080((void*)p3, p5);
}

// (0x0048cc50) - Build view matrix from eye/target positions
static unsigned int FUN_0048cc50(float* eyeTarget, float* eyePos, float* outMatrix)
{
    float dx = eyePos[0] - eyeTarget[0];
    float dy = eyePos[1] - eyeTarget[1];
    float dz = eyePos[2] - eyeTarget[2];
    float len = sqrtf(dx * dx + dy * dy + dz * dz);
    if (len == 0.0f) len = 1.0f;
    float invLen = 1.0f / len;
    float ny = -(dy * invLen);
    float horiz = sqrtf(1.0f - ny * ny);
    float nx, nz;
    if (horiz == 0.0f) {
        nx = 0.0f;
        nz = 1.0f;
    } else {
        nx = -((dx * invLen) / horiz);
        nz = (dz * invLen) / horiz;
    }
    outMatrix[0] = nz;      outMatrix[4] = 0.0f;  outMatrix[8]  = nx;
    outMatrix[1] = -(nx * ny); outMatrix[5] = horiz; outMatrix[9]  = nz * ny;
    outMatrix[2] = -(nx * horiz); outMatrix[6] = -ny; outMatrix[10] = nz * horiz;
    outMatrix[12] = outMatrix[0] * dx + outMatrix[8] * dz;
    outMatrix[13] = outMatrix[1] * dx + outMatrix[5] * dy + outMatrix[9] * dz;
    outMatrix[14] = outMatrix[2] * dx + outMatrix[6] * dy + outMatrix[10] * dz;
    outMatrix[3] = 0.0f; outMatrix[7] = 0.0f; outMatrix[11] = 0.0f; outMatrix[15] = 1.0f;
    return 1;
}

// (0x0048c730) - 4x4 matrix multiply (rotation part only, 3x3)
static void FUN_0048c730(float* a, float* b, float* out)
{
    out[0]  = a[0]*b[0] + a[1]*b[4] + a[2]*b[8];
    out[1]  = a[0]*b[1] + a[1]*b[5] + a[2]*b[9];
    out[2]  = a[0]*b[2] + a[1]*b[6] + a[2]*b[10];
    out[4]  = a[4]*b[0] + a[5]*b[4] + a[6]*b[8];
    out[5]  = a[4]*b[1] + a[5]*b[5] + a[6]*b[9];
    out[6]  = a[4]*b[2] + a[5]*b[6] + a[6]*b[10];
    out[8]  = a[8]*b[0] + a[9]*b[4] + a[10]*b[8];
    out[9]  = a[8]*b[1] + a[9]*b[5] + a[10]*b[9];
    out[10] = a[8]*b[2] + a[9]*b[6] + a[10]*b[10];
}

// (0x0048c820) - Transform translation vector by rotation matrix
static void FUN_0048c820(float* translation, float* rotMatrix)
{
    float x = translation[0], y = translation[1], z = translation[2];
    translation[0] = rotMatrix[0]*x + rotMatrix[4]*y + rotMatrix[8]*z;
    translation[1] = rotMatrix[1]*x + rotMatrix[5]*y + rotMatrix[9]*z;
    translation[2] = rotMatrix[2]*x + rotMatrix[6]*y + rotMatrix[10]*z;
}

// (0x00486190) - Camera/projection matrix setup
// Builds view matrix from camera parameters and composites with the model matrix.
// The original builds the two input vectors as
//   from = (0, 0, -g_sceneRenderParam)
//   to   = (0xA0 - subpixelX, subpixelY - 0x78, 0)
// so the direction handed to FUN_0048cc50 (to - from) has a POSITIVE Z of
// g_sceneRenderParam. An earlier revision folded -g_sceneRenderParam into `to`
// and left `from` at the origin, which negated the Z axis (an extra 180 degree
// yaw) and only happened to look right while the subpixel offset was exactly
// the screen centre.
static void FUN_00486190(float* modelMatrix)
{
    float from[3];
    from[0] = 0.0f;
    from[1] = 0.0f;
    from[2] = (float)-g_sceneRenderParam;

    float to[3];
    to[0] = (float)(0xA0 - g_SubpixelOffsetX);
    to[1] = (float)(g_SubpixelOffsetY + (-0x78));
    to[2] = 0.0f;

    float viewMatrix[16];
    FUN_0048cc50(from, to, viewMatrix);
    FUN_0048c730(modelMatrix, viewMatrix, modelMatrix);
    FUN_0048c820(modelMatrix + 12, viewMatrix);
}

// ============================================================================
// FUN_00486df0 (0x00486df0) - draw the "complex" object pool.
//
// ComplexTmdObjectSetup (0x00486990) explodes one TMD into up to 256 standalone
// textured-triangle objects: geometry into the 0x38-stride element array at
// g_objectListPtrArray, per-object render state into the 0x84-stride array at
// g_complexTmdObjectData. FUN_00483080 routes any animation object it has
// processed (spriteData[4] == 1) here instead of through the normal
// AsyncCreateTmdObject path.
//
// This was an empty stub in EngineStubs.cpp, so everything built through that
// path drew nothing at all - visibly, Plant 42's curtain of hanging tendrils in
// room 40C0 (the plant's 3D limbs come through the ordinary path and did show).
//
// Unlike FUN_00483080 the original does NOT fold the FUN_00486190 view rotation
// into these matrices; the raw GTE rotation/translation is written straight into
// each object entry. That is deliberate and is preserved here.
// ============================================================================
void FUN_00486df0(void* spriteData)
{
    if (g_objectListCleanupFlag != 1) return;
    if (spriteData == NULL || ((int*)spriteData)[4] != 1) return;

    // Base ordering-table depth: GTE t[2] / 4, clamped to 3000.
    int t2 = g_gteRotTransMatrix.t[2];
    int baseDepth = (t2 + (t2 >> 31 & 3)) >> 2;
    if (baseDepth >= 3000) baseDepth = 3000;

    const int count = g_objectListCleanupCount;
    if (count <= 0) return;

    // Depth-key every object from the face centroid ComplexTmdObjectSetup
    // stashed for it (0x008fb8b0, one SVECTOR each).
    const int maxFaces = (int)(sizeof(g_faceNormalBuffer) / 8);
    const int keyed = (count < maxFaces) ? count : maxFaces;
    for (int i = 0; i < keyed; i++) {
        SVECTOR out;
        ApplyMatrixSV(&g_gteRotTransMatrix, (SVECTOR*)(g_faceNormalBuffer + i * 8), &out);
        g_complexTmdObjectIds[i]   = i;
        g_complexTmdObjectArray[i] = (int)out.z;
    }
    for (int i = keyed; i < count; i++) {
        g_complexTmdObjectIds[i]   = i;
        g_complexTmdObjectArray[i] = 0;
    }

    // Selection sort, near to far (the original's nested loop, verbatim).
    for (int i = 0; i < count - 1; i++) {
        for (int j = i; j < count; j++) {
            if (g_complexTmdObjectArray[j] < g_complexTmdObjectArray[i]) {
                int d = g_complexTmdObjectArray[i];
                g_complexTmdObjectArray[i] = g_complexTmdObjectArray[j];
                g_complexTmdObjectArray[j] = d;
                int id = g_complexTmdObjectIds[i];
                g_complexTmdObjectIds[i] = g_complexTmdObjectIds[j];
                g_complexTmdObjectIds[j] = id;
            }
        }
    }

    const float scale = 0.00024414063f;  // 1/4096
    for (int i = 0; i < count; i++) {
        int id = g_complexTmdObjectIds[i];
        if (id < 0 || id >= 256) continue;

        BYTE*  entry = g_complexTmdObjectData + id * 0x84;
        float* M     = (float*)(entry + 0x08);

        M[0]  = (float)g_gteRotTransMatrix.m[0][0] * scale;
        M[4]  = (float)g_gteRotTransMatrix.m[0][1] * scale;
        M[8]  = (float)g_gteRotTransMatrix.m[0][2] * scale;
        M[1]  = (float)g_gteRotTransMatrix.m[1][0] * scale;
        M[5]  = (float)g_gteRotTransMatrix.m[1][1] * scale;
        M[9]  = (float)g_gteRotTransMatrix.m[1][2] * scale;
        M[2]  = (float)g_gteRotTransMatrix.m[2][0] * scale;
        M[6]  = (float)g_gteRotTransMatrix.m[2][1] * scale;
        M[10] = (float)g_gteRotTransMatrix.m[2][2] * scale;
        M[12] = (float)g_gteRotTransMatrix.t[0];
        M[13] = (float)g_gteRotTransMatrix.t[1];
        // Each object is nudged one unit further back than the previous one so
        // the sorted order survives into the ordering table.
        M[14] = (float)i + (float)g_gteRotTransMatrix.t[2];
        M[3]  = 0.0f;
        M[7]  = 0.0f;
        M[11] = 0.0f;
        M[15] = 1.0f;

        // +0x54 is the object's D3D handle; zero means it was never created.
        if (*(DWORD*)(entry + 0x54) == 0) continue;

        TmdQueueComplexObject(entry, &g_objectListPtrArray[id * 0x0E], baseDepth + i);
    }
}

// (0x00482fa0) - Copy light data to TMD render object and insert into ordering table
static void FUN_00482fa0(void* spriteData, int depthShift)
{
    if (spriteData == NULL || g_gteRotTransMatrix.t[2] < 0) return;

    int depth = g_gteRotTransMatrix.t[2] >> (depthShift & 0x1F);
    int* data = (int*)spriteData;
    float* lightDst = (float*)((unsigned char*)data + 0x24);
    DWORD* pLight = g_d3dLightData;

    for (int i = 0; i < 3; i++) {
        memcpy(lightDst, pLight, 12 * sizeof(DWORD));
        if (data[6] != 0) {
            lightDst[6] = (float)((data[6] & 0xFF0000) >> 16);
            lightDst[7] = (float)((data[6] >> 8) & 0xFF);
            lightDst[8] = (float)(data[6] & 0xFF);
        }
        OT_InsertPrimitive(lightDst, depth);
        pLight += 12;
        lightDst += 12;
    }
}

// (0x00483080) - Main TMD entity render function
// Reads GTE state buffers, creates TMD object, builds transform matrix, renders
void FUN_00483080(void* spriteData, int depthShift)
{
#ifdef RE1DC_VERBOSE_HUD
    ++s_tmdPath[1];
    if (spriteData == NULL) ++s_tmdPath[2];
    else if (g_gteRotTransMatrix.t[2] < 0) ++s_tmdPath[3];
#endif
    int depthField = g_gteRotTransMatrix.t[2];
    if (spriteData == NULL || depthField < 0) {
        return;
    }

    int depth = depthField >> (depthShift & 0x1F);
    int* data = (int*)spriteData;

    FUN_00482fa0(spriteData, depthShift);

    // data[1] is the minimum CLUT depth of the animation slot (FindMinClutDepth)
    // and doubles as the texture bank id; zero means the object carries no
    // textured primitives and is not rendered.
    if (data[1] == 0) {
#ifdef RE1DC_VERBOSE_HUD
        ++s_tmdPath[4];
#endif
        return;
    }

    if (data[4] == 1) {
        FUN_00486df0(spriteData);
        return;
    }

    unsigned int tmdObj = AsyncCreateTmdObject(data[1], data[0], (unsigned int)spriteData);
    data[8] = tmdObj;
    if (tmdObj == 0) {
#ifdef RE1DC_VERBOSE_HUD
        ++s_tmdPath[5];
#endif
        return;
    }

    // Build 4x4 transform matrix from GTE rotation/translation buffer.
    // Column layout, matching the original store order at 0x004830ef:
    // GTE row 0 (m[0][0..2]) lands in M[0], M[4], M[8], so the consumer reads
    // a transformed X as M[0]*x + M[4]*y + M[8]*z. An earlier revision wrote
    // m[0][1] to M[1] etc., i.e. the transposed (inverse) rotation.
    float transformMatrix[16];
    float scale = 0.00024414063f; // 1/4096

    transformMatrix[0]  = (float)g_gteRotTransMatrix.m[0][0] * scale;
    transformMatrix[4]  = (float)g_gteRotTransMatrix.m[0][1] * scale;
    transformMatrix[8]  = (float)g_gteRotTransMatrix.m[0][2] * scale;
    transformMatrix[1]  = (float)g_gteRotTransMatrix.m[1][0] * scale;
    transformMatrix[5]  = (float)g_gteRotTransMatrix.m[1][1] * scale;
    transformMatrix[9]  = (float)g_gteRotTransMatrix.m[1][2] * scale;
    transformMatrix[2]  = (float)g_gteRotTransMatrix.m[2][0] * scale;
    transformMatrix[6]  = (float)g_gteRotTransMatrix.m[2][1] * scale;
    transformMatrix[10] = (float)g_gteRotTransMatrix.m[2][2] * scale;
    transformMatrix[12] = (float)g_gteRotTransMatrix.t[0];
    transformMatrix[13] = (float)g_gteRotTransMatrix.t[1];
    transformMatrix[14] = (float)depthField;
    transformMatrix[3]  = 0.0f;
    transformMatrix[7]  = 0.0f;
    transformMatrix[11] = 0.0f;
    transformMatrix[15] = 1.0f;

    FUN_00486190(transformMatrix);

    // Call CMarniDirect3DTMD::Transform(ctx, depth, matrix, doubleBuffer=0)
    // Original: Direct3DTMD_Transform(g_pMarniDirect3D, iVar2, &local_40, 0)
    // (ECX = [spriteData+0x20] = the TMD object handle; depth is the OT depth,
    // NOT the matrix — an earlier revision passed the matrix as arg 2, which
    // left every object with a garbage depth and no stored transform).
    CMarniDirect3DTMD* tmd = (CMarniDirect3DTMD*)(void*)tmdObj;
    tmd->Transform(g_pMarniDirect3D, (void*)(size_t)depth, transformMatrix, 0);
#ifdef RE1DC_VERBOSE_HUD
    ++s_tmdPath[6];
#endif
}

// ============================================================================
// Room item / 3D object per-frame rendering (0x00473ff0 -> 0x004745f0 ->
// 0x00483270). This is the per-frame pass the original runs between the player
// update and the entity render in game_loop; the port had it as an empty stub
// in EngineStubs.cpp, so the RDT's item models (g_omodel_table) and
// obstacle models (g_item_model_table) were never queued and FlushTmdObjects
// only ever drew entities.
//
// Item/model record layout (0xA4 bytes, one per RDT model slot):
//   +0x00  flags byte (bit 0 = visible, bit 7 = coarse depth shift 10)
//   +0x01  model type id (low 6 bits)
//   +0x04  pointer to the +0x88 sub-record
//   +0x0C  anim field: [0] = 0x40000000 flags, [1] = ScaMatrixData ptr,
//          [2] = AnimSlot ptr (written by SetAnimSlot via FUN_00473ea0),
//          [3] = spriteData ptr (written by CreateAnimObject)
//   +0x1C  ScaMatrixData (field_00 = "world recomputed" dirty flag)
//   +0x20  rotation MATRIX (rebuilt from the +0x72 SVECTOR every frame)
//   +0x34  position VECTOR (doubles as the matrix translation)
//   +0x54  position used for the camera switch-zone cull
//   +0x72  rotation SVECTOR (RotMatrix input)
// ============================================================================

// (0x00483270) - Render one room object into the TMD queue
// objPtr points at the record's anim field (+0x0C); the spriteData block hangs
// off its +0x0C (record +0x18) where CreateAnimObject stored it. Reads the GTE
// rotation/translation buffer (set by SetRotAndTransMatrix in the caller) for
// the transform, exactly like the entity render FUN_00483080. Depth is normally
// GTE t[2] >> shift; DAT_00ae9ef8 / DAT_00ae9ee4 pin it to the fixed 0x32/0x33
// ordering-table slot for the rooms that need it.
static void FUN_00483270(unsigned char* objPtr, int depthShift)
{
    // spriteData = *(record + 0x18): the animation object CreateAnimObject
    // built when the SCD command bound the TMD (FUN_00473ea0).
    int* spriteData = *(int**)(objPtr + 0xc);

    if (spriteData == NULL) return;

    int depth = (DAT_00ae9ee4 != 0) ? 0x33 : 0x32;
    if (DAT_00ae9ef8 == 0) {
        int depthField = g_gteRotTransMatrix.t[2];
        if (depthField < 0) return;
        depth = depthField >> (depthShift & 0x1F);
    }

    // 0x004832cc-0x00483358: per-light colour override records copied into
    // spriteData+0x24 and OT_InsertPrimitive'd at `depth`. The DX11 port's
    // ordering table only consumes depth 0xFFF (the background) and the flush
    // latches the live g_d3dLightData at queue time (TmdQueueObject), so the
    // copy is a no-op here — same call as FUN_00482fa0 in the entity path.

    // data[1] is the minimum CLUT depth (texture bank id); zero means the
    // object carries no textured primitives and is not rendered.
    if (spriteData[1] == 0) return;

    if (spriteData[4] == 1) {
        FUN_00486df0(spriteData);
        return;
    }

    unsigned int tmdObj = AsyncCreateTmdObject(spriteData[1], spriteData[0], (unsigned int)spriteData);
    spriteData[8] = (int)tmdObj;
    if (tmdObj == 0) return;

    // Build the transform from the GTE buffer — same layout as FUN_00483080.
    float m[16];
    float scale = 0.00024414063f; // 1/4096
    m[0]  = (float)g_gteRotTransMatrix.m[0][0] * scale;
    m[4]  = (float)g_gteRotTransMatrix.m[0][1] * scale;
    m[8]  = (float)g_gteRotTransMatrix.m[0][2] * scale;
    m[1]  = (float)g_gteRotTransMatrix.m[1][0] * scale;
    m[5]  = (float)g_gteRotTransMatrix.m[1][1] * scale;
    m[9]  = (float)g_gteRotTransMatrix.m[1][2] * scale;
    m[2]  = (float)g_gteRotTransMatrix.m[2][0] * scale;
    m[6]  = (float)g_gteRotTransMatrix.m[2][1] * scale;
    m[10] = (float)g_gteRotTransMatrix.m[2][2] * scale;
    m[12] = (float)g_gteRotTransMatrix.t[0];
    m[13] = (float)g_gteRotTransMatrix.t[1];
    m[14] = (float)g_gteRotTransMatrix.t[2];
    m[3] = 0.0f; m[7] = 0.0f; m[11] = 0.0f; m[15] = 1.0f;

    FUN_00486190(m);

    CMarniDirect3DTMD* tmd = (CMarniDirect3DTMD*)(void*)tmdObj;
    tmd->Transform(g_pMarniDirect3D, (void*)(size_t)depth, m, 0);

    // 0x004834d2: copy the anim object's live blend weight (spriteData[5] ==
    // spriteData + 0x14, what scd_model_tint_apply -> TmdObjectSetLightScale
    // (0x004870a0) writes) into the +0x68/+0x78 blend-weight fields of all 31
    // records of the first object buffer, every frame. Without this the flush's
    // `bgWeight` read (e->objData + 0x68) keeps the value CreateTmdObjectInternal
    // stamped at creation (0 for an opaque model), so any runtime alpha change -
    // room 20B's lighter-lit map fade over the 2F map - never left the object
    // solid. ESI += 0x84 before the two stores and the ESI < 0x1080 test
    // after them, so ESI runs 0x84..0x1080: records k = 0..31 of m_objectData.
    for (int rec = 0; rec < 32; rec++) {
        *(int*)((unsigned char*)tmdObj + 0x4D0 + rec * 0x84 + 0x68) = spriteData[5];
        *(int*)((unsigned char*)tmdObj + 0x4D0 + rec * 0x84 + 0x78) = spriteData[5];
    }
}

#ifndef RE1DC_DIRECT_OPENING_TEST
// (0x00484eb0) 
// FUN_00486190 view rotation — the original transforms the raw GTE matrix.
static void FUN_00484eb0(void)
{
    int depth = g_gteRotTransMatrix.t[2] >> 6;
    if (depth < 0) depth = 0;
    if (depth > 0xffa) depth = 0xffa;

    float m[16];
    float scale = 0.00024414063f; // 1/4096
    m[0]  = (float)g_gteRotTransMatrix.m[0][0] * scale;
    m[4]  = (float)g_gteRotTransMatrix.m[0][1] * scale;
    m[8]  = (float)g_gteRotTransMatrix.m[0][2] * scale;
    m[1]  = (float)g_gteRotTransMatrix.m[1][0] * scale;
    m[5]  = (float)g_gteRotTransMatrix.m[1][1] * scale;
    m[9]  = (float)g_gteRotTransMatrix.m[1][2] * scale;
    m[2]  = (float)g_gteRotTransMatrix.m[2][0] * scale;
    m[6]  = (float)g_gteRotTransMatrix.m[2][1] * scale;
    m[10] = (float)g_gteRotTransMatrix.m[2][2] * scale;
    m[12] = (float)g_gteRotTransMatrix.t[0];
    m[13] = (float)g_gteRotTransMatrix.t[1];
    m[14] = (float)g_gteRotTransMatrix.t[2];
    m[3] = 0.0f; m[7] = 0.0f; m[11] = 0.0f; m[15] = 1.0f;

    CMarniDirect3DTMD* tmd = (CMarniDirect3DTMD*)g_renderStateTMD;
    tmd->Transform(g_pMarniDirect3D, (void*)(size_t)depth, m, 0);
}

// (0x00485000) - schedule the dining-hall table render asynchronously
static void FUN_00485000(void)
{
    ExecAsync((void*)FUN_00484eb0);
}
#else
// ============================================================================
// Per-texel semi-transparency on the Dreamcast (port addition).
//
// The PlayStation blends only the texels of a semi-transparent face whose
// palette entry has its top bit (STP) set; the rest of the face is drawn
// solid. The PC cannot, so for room 20A's tank it draws the model twice: the
// whole model half see-through, then a second copy over it, solid, from a
// texture with every STP texel cut out (FUN_00484d90 builds that texture,
// FUN_00484e40 the copy, FUN_00485000 draws it). The copy is the TMD's first
// object parsed again on its own, and drawn with the raw GTE matrix, it lands
// well above the screen here (the tank came out see-through, stand and all,
// and the water could be watched draining past its foot). So the Dreamcast
// draws the second pass from the model itself: the tank's own object entries
// copied into its spare second set (m_objectDataCopy, which TmdQueueObject
// already takes), each given the cut-out texture of its material and no
// blend, and queued at the copy's depth. Same mesh, same matrix, same light;
// the flush sorts it after the see-through pass (equal view Z, smaller
// depth), so the solid texels go over it and the cut-out ones leave it.
//
// Re1DcTexelBlendSlot names the models drawn this way: only the tank. (The
// Director's Cut's glass cabinet in Arrange's map room, 107, would qualify -
// its dark glass panel is see-through on the PlayStation - but the owner
// prefers it solid, so arrange.py clears its marks: opaque_like_pc.)
// ============================================================================
int   g_re1dcTexelBlendBank = -1;     // the model's texture bank (cmd_omodel_set)
DWORD g_re1dcTexelBlendCutTex = 0;    // g_renderStateTex's first handle when built

bool Re1DcTexelBlendSlot(int slot)
{
    return (g_stageId + 1) % 5 == MANSION_2F && g_roomId == ROOM_STUDY_2F && slot == 0;
}

static void Re1DcOpaqueTexelPass(unsigned char* objPtr)
{
    const int* spriteData = *(int**)(objPtr + 0xc);
    if (spriteData == NULL || spriteData[1] == 0 || spriteData[4] == 1) return;
    BYTE* tmdObj = (BYTE*)(size_t)spriteData[8];
    BYTE* cut = (BYTE*)g_renderStateTex;
    if (tmdObj == NULL || g_re1dcTexelBlendBank < 0 || *(DWORD*)(cut + 0x348) != 1 ||
        *(DWORD*)(cut + 0x34C) != g_re1dcTexelBlendCutTex)
        return;     // no cut-out texture, or another (the examine screen's) took its place
    if (g_gteRotTransMatrix.t[2] < 0) return;   // FUN_00483270 drew nothing either

    int bank = g_re1dcTexelBlendBank;
    if (g_textureBankRedirect[bank] != 0) bank = (int)g_textureBankRedirect[bank];
    const BYTE* page = &g_psxTextureArray[bank * 0x1b60];
    DWORD materials = *(const DWORD*)(page + 0x340);
    if (materials > *(const DWORD*)(cut + 0x340)) materials = *(const DWORD*)(cut + 0x340);

    DWORD count = *(DWORD*)(tmdObj + 0x4C0);
    if (count > 16) count = 16;
    for (DWORD i = 0; i < count; i++) {
        const BYTE* src = tmdObj + 0x4D0 + i * 0x84;
        BYTE* dst = tmdObj + 0xD10 + i * 0x84;
        memcpy(dst, src, 0x84);     // its matrix (written this frame), light and flags
        const DWORD tex = *(const DWORD*)(src + 0x58);
        DWORD cutTex = 0;
        for (DWORD m = 0; m < materials; m++) {
            if (*(const DWORD*)(page + 0x34C + m * 4) == tex) {
                cutTex = *(const DWORD*)(cut + 0x34C + m * 4);
                break;
            }
        }
        // Solid - or, with no cut-out texture for it, nothing at all (a
        // background weight of 1 leaves none of the model).
        const float weight = cutTex != 0 ? 0.0f : 1.0f;
        *(DWORD*)(dst + 0x58) = cutTex;
        *(float*)(dst + 0x68) = weight;
        *(float*)(dst + 0x78) = weight;
    }

    int depth = g_gteRotTransMatrix.t[2] >> 6;      // FUN_00484eb0's depth
    if (depth > 0xffa) depth = 0xffa;
    ((CMarniDirect3DTMD*)tmdObj)->Transform(g_pMarniDirect3D, (void*)(size_t)depth, NULL, 1);
}
#endif

// (0x004745f0) - Render one item/model record: compose matrices, set lights,
// cull against the camera switch zones, and queue the object's TMD.
static void RoomObjectRender(unsigned char* obj)
{
    MATRIX localMatrix;

    // 0x004745fd: per-object lighting from its world position (record +0x34,
    // which doubles as the +0x20 rotation matrix's translation).
    update_entity_lighting((VECTOR*)(obj + 0x34));

    // 0x0047460e: compose the ScaMatrixData chain (rooted at record +0x10)
    // into localMatrix, then fold in the camera.
    FUN_00483580(*(int**)(obj + 0x10), &localMatrix);

    // 0x00474624: object light matrix = g_lightMatrix * obj rotation matrix
    MulMatrix0(&g_lightMatrix, (MATRIX*)(obj + 0x20), &g_matrixScratch);
    SetLightMatrix(&g_matrixScratch);

    // 0x0047465f: heliport item models 1-4 (pass 0 only) sit 1000 units
    // further along the view axis — the room's shelf displays.
    if ((g_stageId == STAGE_COURTYARD) && (g_roomId == ROOM_HELIPORT) && (DAT_008f8688 == 0)) {
        int t = obj[1] & 0x3f;
        if (t != 0 && t < 5) {
            localMatrix.t[2] += 1000;
        }
    }

    // 0x0047466e: DAT_00ae9ee4 — the mansion-2F study / front lesson room
    // open-lid model renders at the fixed depth 0x33 instead of 0x32.
    DAT_00ae9ee4 = 0;
    int stageMod = g_stageId % 5; // get mansion absolute index
    if (stageMod == STAGE_MANSION_2F) {
        if ((g_roomId == ROOM_STUDY_2F) && (DAT_008f8688 == 0) && ((obj[1] & 0x3f) == 1)) DAT_00ae9ee4 = 1;
        if ((g_roomId == ROOM_FRONT_LESSON_ROOM) && (DAT_008f8688 == 0) && ((obj[1] & 0x3f) == 1)) DAT_00ae9ee4 = 1;
    }

    // 0x004746d2-0x004747b7: room-specific objects that must not render
    // (mirror/door-frame stand-ins the SCD keeps for interaction but that
    // have their own model elsewhere, e.g. the guardhouse room 002 mirror).
    bool skip = false;
    if ((g_stageId == STAGE_GUARDHOUSE) && (g_roomId == ROOM_002) && (g_roomCameraId == 4) &&
        (DAT_008f8688 == 0) && ((obj[1] & 0x3f) == 0)) {
        skip = true;
    } else if ((g_stageId == STAGE_LABORATORY) && (g_roomId == ROOM_LAB_B3_PRIVATE_ROOM_B) &&
               ((g_roomCameraId == 0) || (g_roomCameraId == 4)) &&
               (DAT_008f8688 == 0) && ((obj[1] & 0x3f) == 0)) {
        skip = true;
    } else if ((stageMod == STAGE_MANSION_1F) && (g_roomId == ROOM_TRAP_ROOM) && (g_roomCameraId == 0) &&
               (DAT_008f8688 == 0) && ((obj[1] & 0x3f) == 0) &&
               (*(int*)(obj + 0x34) == 0x12fc) &&
               (*(int*)(obj + 0x38) == -0x2828) &&
               (*(int*)(obj + 0x3c) == 0x12fc)) {
        skip = true;
    } else if ((stageMod == STAGE_COURTYARD) && (g_roomId == ROOM_BOULDER_2_PASSAGE) && (g_roomCameraId == 3) &&
               (DAT_008f8688 == 0) && ((obj[1] & 0x3f) == 0) &&
               (*(int*)(obj + 0x34) > 0x7274)) {
        // 0x004747ab: CMP dword ptr [EDI], 0x7274 / JG <return>, with EDI at
        // record + 0x34 - the model's world X. The sense is "skip once X passes
        // the threshold", and this port had it inverted, so the object was
        // hidden exactly when it should have drawn and drawn exactly when it
        // should have been hidden.
        //
        // This is the boulder in room 30F0 (g_stageId is 0-based, so the stage-3
        // file name is id 2). Camera 3 sits at x = 32940 looking back down the
        // corridor; 0x7275 = 29301, so the original drops the model as soon as
        // the boulder rolls within ~3600 units of the eye - which is the whole
        // point of the rule, and why it filled the screen here instead.
        //
        // The type is compared against DAT_004c3694 in the original, but that
        // global has exactly one xref (this read) and holds 0, so it is a
        // build-time constant and the literal below is faithful.
        skip = true;
    }
    if (skip) return;
#ifdef RE1DC_DIRECT_OPENING_TEST
    // REBIRTH MODE: room 411's water is the DS's gas, coloured by its light
    // (RebirthPlayer.cpp); the flush scales this model's finished colours.
    {
        extern bool Rebirth_GasTint(int pass, int slot, float rgb[3]);
        const int* spriteData = *(int**)(obj + 0xc + 0xc);
        if (spriteData != NULL && Rebirth_GasTint(DAT_008f8688, obj[1] & 0x3f, s_rbTint))
            s_rbTintTmd = (const BYTE*)(size_t)spriteData[8];
    }
#endif

    // 0x004747b7-0x0047488b: DAT_00ae9ef8 — keep the fixed ordering-table
    // depth for flooded rooms instead of sorting by GTE t[2].
    DAT_00ae9ef8 = 0;
    int stageModP1 = (g_stageId + 1) % 5; // get 1-indexed stage id
    if (stageModP1 == GUARDHOUSE) {
        if ((g_roomId == ROOM_WATER_TANK_ENTRY) || (g_roomId == ROOM_SECURITY_ROOM) ||
            (g_roomId == ROOM_WATER_TANK) || (g_roomId == ROOM_ARMS_STOREHOUSE) ||
            (g_roomId == ROOM_CONTROL_ROOM)) {
            DAT_00ae9ef8 = 1;
        }
    }
    if ((stageModP1 == COURTYARD) && (g_roomId == ROOM_WATER_GATE)) DAT_00ae9ef8 = 1;
    if ((stageMod == MANSION_1F) && (g_roomId == ROOM_1F_RIGHT_STAIRS) && (DAT_008f8688 == 0) && ((obj[1] & 0x3f) < 2)) DAT_00ae9ef8 = 1;

    // 0x00474890: push the composed matrix into the GTE rotation/translation
    // buffer — FUN_00483270 reads the transform from there.
    SetRotAndTransMatrix(&localMatrix);

    // 0x004748a2: cull objects outside the current camera's switch-zone group.
    if (is_entity_in_switch_zone((VECTOR*)(obj + 0x54), g_CurrentRdtDataTypePtr) == 0) return;

    // 0x004748d2
    // path (FUN_00485000) with a clamped depth.
#ifndef RE1DC_DIRECT_OPENING_TEST
    if ((stageModP1 == MANSION_2F) && (g_roomId == ROOM_STUDY_2F) && ((obj[1] & 0x3f) == 0)) {
        FUN_00485000();
    }
#endif

    // 0x004748d7: records with bit 7 set use the coarse depth shift (10);
    // everything else uses 4.
    if ((obj[0] & 0x80) != 0) {
        FUN_00483270(obj + 0xc, 10);
    } else {
        FUN_00483270(obj + 0xc, 4);
    }
#ifdef RE1DC_DIRECT_OPENING_TEST
    // The solid texels' pass, drawn from the model itself (see above).
    if (DAT_008f8688 == 0 && Re1DcTexelBlendSlot(obj[1] & 0x3f)) Re1DcOpaqueTexelPass(obj + 0xc);
    // The tiger statue's blue jewel (rooms 10D/60D, object 1): cmd_omodel_set
    // marks it semi-transparent (FUN_00473e40) and the PC blends it whole,
    // half the dark statue behind it, but its texture has no STP texel, so
    // the PlayStation's rule - blend only those - draws it solid. Solid it
    // is, still unlit as the PC draws it.
    if (DAT_008f8688 == 0 && stageMod == STAGE_MANSION_1F && g_roomId == ROOM_TIGER_STATUE_ROOM &&
        (obj[1] & 0x3f) == 1) {
        const int* spriteData = *(int**)(obj + 0xc + 0xc);
        BYTE* tmdObj = spriteData != NULL ? (BYTE*)(size_t)spriteData[8] : NULL;
        if (tmdObj != NULL && spriteData[4] != 1) {
            for (int rec = 0; rec < 32; rec++) {
                *(float*)(tmdObj + 0x4D0 + rec * 0x84 + 0x68) = 0.0f;
                *(float*)(tmdObj + 0x4D0 + rec * 0x84 + 0x78) = 0.0f;
            }
        }
    }
#endif
}

// (0x00473ff0) - render_room_objects
// Per-frame draw of the room's own 3D content - despite the Ghidra name
// (room_camera_and_lighting_update) it touches neither the camera nor the
// lights. Pass 0 walks the omodel records (g_omodel_table, count = RDT
// omodel_slot_count), pass 1 the item models (g_item_model_table, count = RDT
// item_count). Each visible record with a bound model gets its rotation matrix
// rebuilt from its +0x72 SVECTOR, its ScaMatrixData marked dirty for the
// compose, and is handed to RoomObjectRender. Called from game_loop while
// g_dwRoomObjectRenderEnabled is set; was an empty stub, which is why room
// items and 3D objects never appeared.
void render_room_objects(void)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    s_rbTintTmd = NULL;
#endif
    for (int pass = 0; pass < 2; pass++) {
        int count = (pass == 0)
            ? g_RdtPointer->omodel_slot_count
            : g_RdtPointer->item_count;
        DAT_008f8688 = pass;

        for (int i = 0; i < count; i++) {
            unsigned char* obj = (pass == 0)
                ? (unsigned char*)g_omodel_table[i]
                : (unsigned char*)g_item_model_table[i];

            // Visible (bit 0) and with a bound model (AnimSlot ptr at +0x14).
            if ((obj != NULL) && ((*obj & 1) != 0) && (*(int*)(obj + 0x14) != 0)) {
                // 0x0047405b: rebuild the rotation matrix from the record's
                // SVECTOR; 0x00474063: mark the ScaMatrixData dirty so
                // FUN_00483580 recomposes it.
                RotMatrix((SVECTOR*)(obj + 0x72), (MATRIX*)(obj + 0x20));
                *(int*)(obj + 0x1c) = 0;
                RoomObjectRender(obj);
            }
        }
    }
#ifdef RE1DC_DIRECT_OPENING_TEST
    // REBIRTH MODE: a puzzle's objects, in the object slots past the room's own.
    {
        extern unsigned char* Rebirth_PuzzleObject(int slot);
        for (int i = g_RdtPointer->omodel_slot_count; i < 9; i++) {
            unsigned char* obj = Rebirth_PuzzleObject(i);
            if (obj != NULL && (*obj & 1) != 0 && *(int*)(obj + 0x14) != 0) {
                DAT_008f8688 = 0;
                RotMatrix((SVECTOR*)(obj + 0x72), (MATRIX*)(obj + 0x20));
                *(int*)(obj + 0x1c) = 0;
                RoomObjectRender(obj);
            }
        }
    }
    // REBIRTH MODE: a puzzle's item that is seen (the clock's shells), item slot 7.
    {
        extern unsigned char* Rebirth_PuzzleItem(void);
        unsigned char* obj = Rebirth_PuzzleItem();
        if (obj != NULL && (*obj & 1) != 0 && *(int*)(obj + 0x14) != 0) {
            DAT_008f8688 = 1;
            RotMatrix((SVECTOR*)(obj + 0x72), (MATRIX*)(obj + 0x20));
            *(int*)(obj + 0x1c) = 0;
            RoomObjectRender(obj);
        }
    }
    // REBIRTH MODE: a won knife fight's reward, in the item slot after the room's own.
    {
        extern unsigned char* Rebirth_RewardModel(void);
        unsigned char* obj = Rebirth_RewardModel();
        if (obj != NULL && (*obj & 1) != 0 && *(int*)(obj + 0x14) != 0) {
            DAT_008f8688 = 1;
            RotMatrix((SVECTOR*)(obj + 0x72), (MATRIX*)(obj + 0x20));
            *(int*)(obj + 0x1c) = 0;
            RoomObjectRender(obj);
        }
    }
#endif
}

// ============================================================================
// Float vector / matrix helpers (original cluster 0x0048c5b0..0x0048cad0).
// Self-contained float math used by the viewport normal recalculation in
// CMarniViewport2::CopyFrom/Convert0 and by entity camera/web code. Angles
// are expressed in "turns" (1/360 of a circle), matching the original's
// atan * (180/pi) / 360 pipeline.
// ============================================================================

// (0x0048c5b0) - Normalize a 3-float vector in place.
void vec3_normalize(float* v)
{
    float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    v[0] /= len;
    v[1] /= len;
    v[2] /= len;
}

// (0x0048c690) - atan-based angle in turns: atan(tangent), negated when
// signRef is negative (the original tests the raw sign bit of the first
// stack argument), scaled by 180/pi then 1/360.
static float angle_atan_turns(float signRef, float tangent)
{
    float deg = atanf(tangent) * 57.29577951f;
    if (signRef < 0.0f) deg = -deg;
    return deg * (1.0f / 360.0f);
}

// (0x0048c6d0) - Angle between two 2D points (x1,y1)-(x2,y2) in turns,
// measured from the Y axis (atan(dx/r) with the dy sign as quadrant fix).
float angle_between_points_turns(int x1, int y1, int x2, int y2)
{
    float dx = (float)(y2 - y1);
    float dz = (float)(x2 - x1);
    float r = sqrtf(dx * dx + dz * dz);
    return angle_atan_turns(dx / r, dz / r);
}

// (0x0048c8f0) - Rotate one matrix row's [1]/[2] float pair by `turns`
// (fraction of a full circle). Row is addressed as {float a; float y; float z;}
// at base+0/+4/+8.
static void rot_row_yz(float turns, float* row)
{
    float y = row[1];
    float angle = turns * 6.2831855f;
    float s = sinf(angle);
    float c = cosf(angle);
    row[1] = s * row[2] + c * y;
    row[2] = c * row[2] - s * y;
}

// (0x0048c950) - Same rotation for the [0]/[2] pair of a float triple.
static void rot_row_xz(float turns, float* row)
{
    float x = row[0];
    float angle = turns * 6.2831855f;
    float s = sinf(angle);
    float c = cosf(angle);
    row[0] = s * row[2] + c * x;
    row[2] = c * row[2] - s * x;
}

// (0x0048ca10) - Rotate the three rows of a 3x4 float matrix about the axis
// handled by rot_row_yz (each row's components 1 and 2).
void matrix_rotate_rows_yz(float turns, float* m)
{
    rot_row_yz(turns, m + 0);   // row 0: elements 0,1,2
    rot_row_yz(turns, m + 4);   // row 1: elements 4,5,6
    rot_row_yz(turns, m + 8);   // row 2: elements 8,9,10
}

// (0x0048cad0) - Rotate the three rows of a 3x4 float matrix about the axis
// handled by rot_row_xz (each row's components 0 and 2).
void matrix_rotate_rows_xz(float turns, float* m)
{
    rot_row_xz(turns, m + 0);
    rot_row_xz(turns, m + 4);
    rot_row_xz(turns, m + 8);
}

