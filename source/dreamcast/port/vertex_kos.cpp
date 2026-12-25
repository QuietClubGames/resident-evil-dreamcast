// vertex_kos.cpp - the model pass's per-vertex work on the SH-4's vector
// instructions (TmdRenderer.cpp, FlushTmdObjects).
//
// For each distinct vertex of an object: transform by the object's matrix
// (ftrv: a 4x4 matrix times a vector in one instruction, the matrix held in
// the FPU's second register bank for the whole object), project, light with
// the three room lights (fipr: a 4-element dot product in one instruction)
// and finish the vertex for the PowerVR. The arithmetic is the C loop's in
// TmdRenderer.cpp, step for step, except that the vector instructions and a
// single reciprocal per vertex round differently in the last bits of a float
// (well under a thousandth of a pixel; the reciprocal of view z comes from
// fsrra, the hardware reciprocal square root). RE1DC_VERIFY_MODEL_PASS runs
// both and measures the difference.
//
// KOS saves both FPU banks on every interrupt (kernel/arch/dreamcast/kernel/
// entry.s), so the matrix survives a thread switch part-way through.
#include "../../src/marni/MarniDX.h"
#include <dc/fmath.h>
#include <dc/matrix.h>
#include <string.h>

namespace {

inline int channel_byte(float c) {
    const int v = (int)(c * 255.0f + 0.5f);
    return v < 0 ? 0 : (v > 255 ? 255 : v);
}

}  // namespace

void Re1DcFinishVertices(const Re1DcVertexJob *job) {
    alignas(32) matrix_t m;
    memcpy(m, job->matrix, sizeof(m));
    mat_load(&m);

    const float *const vbuf = job->vbuf;
    const float fg = job->fg, cx = job->cx, cy = job->cy;
    const float scaleX = job->scaleX, scaleY = job->scaleY, nearZ = job->nearZ;
    const int alphaByte = channel_byte(job->alpha) << 24;
    const bool unlit = job->unlit != 0;
    const bool tinted = job->tint[0] != 0.0f || job->tint[1] != 0.0f || job->tint[2] != 0.0f;
    const float l0x = job->light[0][0], l0y = job->light[0][1], l0z = job->light[0][2];
    const float l1x = job->light[1][0], l1y = job->light[1][1], l1z = job->light[1][2];
    const float l2x = job->light[2][0], l2y = job->light[2][1], l2z = job->light[2][2];
    float *const vzOut = job->vz;
    char *const clipped = job->clipped;
    Re1DcModelVertex *const out = job->out;

    for(int k = 0; k < job->count; ++k) {
        const int v = job->list[k];
        const float *vtx = vbuf + v * 11;
        if(k + 1 < job->count) __builtin_prefetch(vbuf + job->list[k + 1] * 11);
        float x = vtx[0], y = vtx[1], z = vtx[2];
        mat_trans_single3_nodiv(x, y, z);       // x, y, z are now view space
        vzOut[k] = z;
        Re1DcModelVertex &mv = out[k];
        if(z < nearZ) {
            clipped[k] = 1;
        } else {
            clipped[k] = 0;
            // 1 / z from the hardware reciprocal square root of z*z (fsrra,
            // z > 0 here): one pipelined instruction where a division
            // stalls for a dozen cycles; accurate to about 1 part in 2^21.
            const float rz = frsqrt(z * z);
            const float iz = fg * rz;
            mv.x = cx + x * iz * scaleX;
            mv.y = cy - y * iz * scaleY;
            mv.z = 100000.0f * rz;
        }

        float r, g, b;
        if(unlit) {
            if(tinted) { r = job->tint[0]; g = job->tint[1]; b = job->tint[2]; }
            else { r = vtx[6]; g = vtx[7]; b = vtx[8]; }
        } else {
            const float *n = vtx + 3;
            if(n[0] == 0.0f && n[1] == 0.0f && n[2] == 0.0f) n = job->flatN;
            r = job->ambient[0]; g = job->ambient[1]; b = job->ambient[2];
            const float d0 = fipr(n[0], n[1], n[2], 0.0f, l0x, l0y, l0z, 0.0f);
            const float d1 = fipr(n[0], n[1], n[2], 0.0f, l1x, l1y, l1z, 0.0f);
            const float d2 = fipr(n[0], n[1], n[2], 0.0f, l2x, l2y, l2z, 0.0f);
            if(d0 > 0.0f) { r += d0 * job->lightColor[0][0]; g += d0 * job->lightColor[0][1]; b += d0 * job->lightColor[0][2]; }
            if(d1 > 0.0f) { r += d1 * job->lightColor[1][0]; g += d1 * job->lightColor[1][1]; b += d1 * job->lightColor[1][2]; }
            if(d2 > 0.0f) { r += d2 * job->lightColor[2][0]; g += d2 * job->lightColor[2][1]; b += d2 * job->lightColor[2][2]; }
            if(r > 1.0f) r = 1.0f;
            if(g > 1.0f) g = 1.0f;
            if(b > 1.0f) b = 1.0f;
            r *= vtx[6]; g *= vtx[7]; b *= vtx[8];
            r *= job->objScale[0]; g *= job->objScale[1]; b *= job->objScale[2];
        }
        mv.argb = (DWORD)(alphaByte | (channel_byte(r) << 16) |
                          (channel_byte(g) << 8) | channel_byte(b));
    }
}
