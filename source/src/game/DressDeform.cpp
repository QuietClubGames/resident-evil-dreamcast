// DressDeform.cpp - a costume's skirt bends with the legs. Port addition, no
// original address.
//
// A playable model puts every point on exactly one bone, so a skirt modelled
// on the hips stays still while the legs swing through it. A costume folder
// may carry DRESS.DAT (dreamcast/tools/model/make_dress.py): the skirt's points
// in the hips part, each with how much it follows the left and the right
// thigh. Each time the player is drawn (render_entity - the mirror's
// reflection and the death screen draw through it too - and
// options_render_entity), the hips part's points are bent from their rest
// places:
//
//   p = rest + wL (TL(rest) - rest) + wR (TR(rest) - rest)
//
// TL/TR the thighs' own transforms (their joint's local matrix: the thighs
// hang from the hips, and the model's points are at rest with every angle
// zero), the normals likewise; then a point inside a leg - the thigh or the
// shin as a rounded tube of the model's own thickness - is pushed back out
// to its surface. The animations are untouched: every move, weapon file,
// injury and grab move works as it is.
//
// The renderer draws a part from a vertex buffer made once when the model is
// first drawn (PSXObject_Store: x, -y, z and the normal the same, 11 floats
// a vertex), so it is that buffer that is bent, with a copy of its rest
// state kept here, and the buffer is marked as one whose points move
// (TmdMarkDynamicVertexBuffer) so the renderer's remembered work for it
// stays valid.
#include "../Globals.h"
#include "Types.h"
#include "Entities.h"
#include "../system/AssetPath.h"
#include "../platform/platform.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef RE1DC_DIRECT_OPENING_TEST

extern bool Re1DcCostumePlayerFile(const char* file, char* out);     // EntityModelLoader.cpp
extern void TmdMarkDynamicVertexBuffer(const void* vbuf);            // TmdRenderer.cpp

#define DRESS_MAX_POINTS 512
#define DRESS_MAX_ELEMS  16
#define VTX_FLOATS       11

struct DressPoint {
    short x, y, z;
    unsigned short left, right;     // 4096 = follows that thigh fully
};

static bool s_dressLoaded = false;
static unsigned char s_joint[5];    // hips, left thigh, left shin, right thigh, right shin
static float s_thighRadius, s_shinRadius;
static int s_pointCount;
static DressPoint s_points[DRESS_MAX_POINTS];

// A vertex buffer of the hips part (one per primitive kind, and the
// mirror's copy of the player has its own): its rest state and which dress
// point each vertex is (-1 none). Kept by buffer, so the player's and the
// reflection's never take each other's place - a buffer already bent must
// never be taken as a rest state.
#define DRESS_MAX_BUFFERS 32
struct DressElem {
    float* vbuf;
    int count;
    float* rest;            // 6 floats a vertex: position, normal
    short* point;
    int check;              // a vertex the dress never moves, to notice a buffer replaced
};
static DressElem s_elems[DRESS_MAX_BUFFERS];

// The legs, in the hips' space (the model's: y down), from the last pass
// over the player's own joints: the mirror's copy of them (weaponJointsPtr,
// entity_draw_mirror_reflection) carries only world matrices.
static bool s_legsKnown = false;

static void dress_forget(void)
{
    s_legsKnown = false;
    for (int i = 0; i < DRESS_MAX_BUFFERS; i++) {
        free(s_elems[i].rest);
        free(s_elems[i].point);
        memset(&s_elems[i], 0, sizeof(s_elems[i]));
    }
}

// The player's model has been (re)loaded (LoadEntityModel): read its
// costume's dress, if it has one.
void Re1DcDressLoad(void)
{
    dress_forget();
    s_dressLoaded = false;
    char path[260];
    if (!Re1DcCostumePlayerFile("dress.dat", path)) return;
    static unsigned char data[16 + DRESS_MAX_POINTS * sizeof(DressPoint)];
    char resolved[260];
    const char* filePath = ResolveAssetRoot(path, resolved, sizeof(resolved));
    const size_t size = plat_file_read_into(filePath, data, sizeof(data));
    if (size == (size_t)-1 || size < 18 || memcmp(data, "DRS1", 4) != 0) return;
    memcpy(s_joint, data + 4, 5);
    const unsigned short thigh = (unsigned short)(data[12] | (data[13] << 8));
    const unsigned short shin = (unsigned short)(data[14] | (data[15] << 8));
    const int count = data[16] | (data[17] << 8);
    if (count <= 0 || count > DRESS_MAX_POINTS || size < 18 + (size_t)count * 10) return;
    for (int i = 0; i < count; i++) {
        const unsigned char* p = data + 18 + i * 10;      // read bytewise: no alignment
        s_points[i].x = (short)(p[0] | (p[1] << 8));
        s_points[i].y = (short)(p[2] | (p[3] << 8));
        s_points[i].z = (short)(p[4] | (p[5] << 8));
        s_points[i].left = (unsigned short)(p[6] | (p[7] << 8));
        s_points[i].right = (unsigned short)(p[8] | (p[9] << 8));
    }
    s_pointCount = count;
    s_thighRadius = (float)thigh;
    s_shinRadius = (float)shin;
    s_dressLoaded = true;
}

// A joint's local transform as floats: r rows, t translation.
struct Xf {
    float r[3][3];
    float t[3];
};

static void xf_of(const JointStruct* j, Xf* out)
{
    for (int a = 0; a < 3; a++) {
        for (int b = 0; b < 3; b++) out->r[a][b] = (float)j->transform.m[a][b] * (1.0f / 4096.0f);
        out->t[a] = (float)j->transform.t[a];
    }
}

static void rot(const Xf* x, const float* v, float* out)
{
    for (int a = 0; a < 3; a++) out[a] = x->r[a][0] * v[0] + x->r[a][1] * v[1] + x->r[a][2] * v[2];
}

// parent * child (both local transforms) -> child in the parent's parent's space
static void xf_mul(const Xf* p, const Xf* c, Xf* out)
{
    for (int a = 0; a < 3; a++) {
        for (int b = 0; b < 3; b++)
            out->r[a][b] = p->r[a][0] * c->r[0][b] + p->r[a][1] * c->r[1][b] + p->r[a][2] * c->r[2][b];
    }
    rot(p, c->t, out->t);
    for (int a = 0; a < 3; a++) out->t[a] += p->t[a];
}

// Push v out of the tube from a to b of radius r (only along the part of it
// from `from` to 1 of its length: the top of the thigh is where the skirt
// sits on the hips, and is left alone).
static void push_out(float* v, const float* a, const float* b, float r, float from)
{
    float ab[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
    float av[3] = { v[0] - a[0], v[1] - a[1], v[2] - a[2] };
    const float len2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
    if (len2 <= 0.0f) return;
    float t = (av[0] * ab[0] + av[1] * ab[1] + av[2] * ab[2]) / len2;
    if (t < from || t > 1.0f) return;
    float d[3] = { av[0] - ab[0] * t, av[1] - ab[1] * t, av[2] - ab[2] * t };
    const float dist2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
    if (dist2 >= r * r) return;
    const float dist = sqrtf(dist2);
    if (dist < 0.001f) return;
    const float k = r / dist;
    for (int i = 0; i < 3; i++) v[i] = a[i] + ab[i] * t + d[i] * k;
}

static int dress_point_at(float x, float y, float z)
{
    for (int i = 0; i < s_pointCount; i++) {
        const DressPoint& p = s_points[i];
        if (fabsf((float)p.x - x) < 0.5f && fabsf((float)p.y - y) < 0.5f && fabsf((float)p.z - z) < 0.5f)
            return i;
    }
    return -1;
}

// The buffer's entry: found, or made from the buffer as it is now - its rest
// state, since a buffer is only ever bent once it has an entry.
static DressElem* dress_elem_for(float* vbuf, int count)
{
    DressElem* freeOne = NULL;
    for (int i = 0; i < DRESS_MAX_BUFFERS; i++) {
        DressElem& d = s_elems[i];
        if (d.vbuf == vbuf) {
            // Still the same buffer? A vertex the dress leaves alone must be
            // where it was; else it was freed and its memory used again.
            const bool same = d.count == count &&
                (d.check < 0 || memcmp(vbuf + d.check * VTX_FLOATS, d.rest + d.check * 6, sizeof(float) * 6) == 0);
            if (same) return &d;
            free(d.rest);
            free(d.point);
            memset(&d, 0, sizeof(d));
        }
        if (d.vbuf == NULL && freeOne == NULL) freeOne = &d;
    }
    if (freeOne == NULL) return NULL;
    DressElem& d = *freeOne;
    d.rest = (float*)malloc(sizeof(float) * 6 * (size_t)count);
    d.point = (short*)malloc(sizeof(short) * (size_t)count);
    if (d.rest == NULL || d.point == NULL) {
        free(d.rest);
        free(d.point);
        memset(&d, 0, sizeof(d));
        return NULL;
    }
    int found = 0;
    d.check = -1;
    for (int v = 0; v < count; v++) {
        const float* src = vbuf + v * VTX_FLOATS;
        memcpy(d.rest + v * 6, src, sizeof(float) * 6);
        d.point[v] = (short)dress_point_at(src[0], -src[1], src[2]);
        if (d.point[v] >= 0) found++;
        else if (d.check < 0) d.check = v;
    }
    d.vbuf = vbuf;
    d.count = count;
    if (found != 0) TmdMarkDynamicVertexBuffer(vbuf);
    return &d;
}

static Xf s_thighL, s_thighR, s_kneeL, s_kneeR;
static float s_ankleL[3], s_ankleR[3];

static void dress_legs(const JointStruct* joints)
{
    Xf shinL, shinR;
    xf_of(&joints[s_joint[1]], &s_thighL);
    xf_of(&joints[s_joint[3]], &s_thighR);
    xf_of(&joints[s_joint[2]], &shinL);
    xf_of(&joints[s_joint[4]], &shinR);
    xf_mul(&s_thighL, &shinL, &s_kneeL);
    xf_mul(&s_thighR, &shinR, &s_kneeR);
    // The shin's length: the foot joint's offset, the next joint's rest place.
    const JointStruct& foot = joints[s_joint[2] + 1];
    const float footOff[3] = { (float)foot.transform.t[0], (float)foot.transform.t[1], (float)foot.transform.t[2] };
    rot(&s_kneeL, footOff, s_ankleL);
    rot(&s_kneeR, footOff, s_ankleR);
    for (int a = 0; a < 3; a++) { s_ankleL[a] += s_kneeL.t[a]; s_ankleR[a] += s_kneeR.t[a]; }
    s_legsKnown = true;
}

// Before the player is drawn: bend the hips part's skirt for this frame's
// pose. The mirror draws the player again with its own copy of the joints
// and of the mesh (entity_draw_mirror_reflection): that copy is bent with
// the legs of the pass before it.
void Re1DcDressApply(Entity* ent)
{
    if (!s_dressLoaded || ent != (Entity*)&g_playerEntity) return;
    JointStruct* joints = ent->jointsStructs;
    if (joints == NULL) return;
    for (int i = 0; i < 5; i++) {
        if (s_joint[i] >= ent->jointCount) return;
    }
    const bool reflection = ent->weaponJointsPtr != 0 && joints == (JointStruct*)ent->weaponJointsPtr;
    if (!reflection) dress_legs(joints);
    else if (!s_legsKnown) return;
    const int* anim = (const int*)joints[s_joint[0]].anim_object;
    if (anim == NULL || anim[8] == 0) return;           // not drawn yet: no buffer
    unsigned char* slot = (unsigned char*)(size_t)(unsigned int)anim[8];
    const int elemCount = *(int*)(slot + 0x4C0);
    if (elemCount <= 0 || elemCount > DRESS_MAX_ELEMS) return;
    const Xf& thighL = s_thighL;
    const Xf& thighR = s_thighR;
    const Xf& kneeL = s_kneeL;
    const Xf& kneeR = s_kneeR;
    const float* ankleL = s_ankleL;
    const float* ankleR = s_ankleR;

    for (int e = 0; e < elemCount; e++) {
        unsigned char* elem = slot + e * 0x4C;
        float* vbuf = *(float**)(elem + 0x04);
        const int count = *(int*)(elem + 0x24);
        if (vbuf == NULL || count <= 0) continue;
        DressElem* dp = dress_elem_for(vbuf, count);
        if (dp == NULL) continue;
        DressElem& d = *dp;
        for (int v = 0; v < count; v++) {
            const int pi = d.point[v];
            if (pi < 0) continue;
            const DressPoint& p = s_points[pi];
            const float wl = (float)p.left * (1.0f / 4096.0f);
            const float wr = (float)p.right * (1.0f / 4096.0f);
            const float* r = d.rest + v * 6;
            // In the model's space (y down), as the joints are.
            const float pos[3] = { r[0], -r[1], r[2] };
            const float nrm[3] = { r[3], -r[4], r[5] };
            float out[3] = { pos[0], pos[1], pos[2] };
            float n[3] = { nrm[0], nrm[1], nrm[2] };
            const Xf* legs[2] = { &thighL, &thighR };
            const float ws[2] = { wl, wr };
            for (int l = 0; l < 2; l++) {
                if (ws[l] <= 0.0f) continue;
                const Xf* x = legs[l];
                const float local[3] = { pos[0] - x->t[0], pos[1] - x->t[1], pos[2] - x->t[2] };
                float moved[3], turned[3];
                rot(x, local, moved);
                rot(x, nrm, turned);
                for (int a = 0; a < 3; a++) {
                    out[a] += ws[l] * (moved[a] + x->t[a] - pos[a]);
                    n[a] += ws[l] * (turned[a] - nrm[a]);
                }
            }
            if (wl + wr > 0.0f) {
                push_out(out, thighL.t, kneeL.t, s_thighRadius, 0.25f);
                push_out(out, thighR.t, kneeR.t, s_thighRadius, 0.25f);
                push_out(out, kneeL.t, ankleL, s_shinRadius, 0.0f);
                push_out(out, kneeR.t, ankleR, s_shinRadius, 0.0f);
            }
            const float nl = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (nl > 0.0001f) { n[0] /= nl; n[1] /= nl; n[2] /= nl; }
            float* dst = vbuf + v * VTX_FLOATS;
            dst[0] = out[0];
            dst[1] = -out[1];
            dst[2] = out[2];
            dst[3] = n[0];
            dst[4] = -n[1];
            dst[5] = n[2];
        }
    }
}

#endif
