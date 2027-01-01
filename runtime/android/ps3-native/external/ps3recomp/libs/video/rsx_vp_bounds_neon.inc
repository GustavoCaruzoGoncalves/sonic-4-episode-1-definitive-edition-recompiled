/* Same results as vb_eval() for each of four points, with the plan read once: every value is a
 * vector over the points. A bone's number never depends on the position (the plan's rule), so
 * the addresses are one number for all. */
#include <arm_neon.h>
static int vb_eval4(const rsx_vp_bounds_plan* plan, const float32x4_t p[3], int slot, u32 bone, const float* consts, float32x4_t out[4])
{
    const float32x4_t zero = vdupq_n_f32(0.0f), one = vdupq_n_f32(1.0f);
    float32x4_t reg[33][4], attr[3][4] = { { p[0], p[1], p[2], one } };
    int a0[4] = { 0 };
    for (int c = 0; c < 4; c++) { attr[1][c] = c == slot && c < 3 ? one : zero; attr[2][c] = vdupq_n_f32((float)bone); }
    for (u32 k = 0; k < plan->n; k++) {
        const rsx_vp_bounds_op* o = &plan->op[k];
        const int dot = o->op >= B_DP3 && o->op <= B_DP4;
        float32x4_t s[3][4], v = zero;
        for (u32 i = 0; i < 3u; i++) {
            const rsx_vp_bounds_src* q = &o->s[i];
            if (!vb_reads(o->op, o->mask, i)) continue;
            if (q->file == 2) {
                const float* f = consts + ((q->reg + (q->addr >= 0 ? (u32)a0[q->addr] : 0u)) & 511u) * 4u;
                for (int c = 0; c < 4; c++) s[i][c] = vld1q_dup_f32(f + q->swz[c]);
            } else {
                const float32x4_t* f = q->file == 0 ? reg[q->reg] : q->reg == 0 ? attr[0] : (s8)q->reg == plan->weight_attr ? attr[1] : attr[2];
                for (int c = 0; c < 4; c++) s[i][c] = f[q->swz[c]];
            }
            if (q->abs) for (int c = 0; c < 4; c++) s[i][c] = vabsq_f32(s[i][c]);
            if (q->neg) for (int c = 0; c < 4; c++) s[i][c] = vnegq_f32(s[i][c]);
        }
        if (o->op == B_MUL || o->op == B_MAD)
            for (u32 i = 0; i < 2u; i++) {
                if (o->s[i].addr < 0 || o->s[i].addr == slot) continue;
                for (int c = 0; c < 4; c++) if (((o->mask >> c) & 1u) && vminvq_u32(vceqq_f32(s[1u - i][c], zero)) == 0) return 0;
            }
        if (dot) {
            v = vaddq_f32(vaddq_f32(vmulq_f32(s[0][0], s[1][0]), vmulq_f32(s[0][1], s[1][1])), vmulq_f32(s[0][2], s[1][2]));
            if (o->op != B_DP3) v = vaddq_f32(v, o->op == B_DPH ? s[1][3] : vmulq_f32(s[0][3], s[1][3]));
        }
        for (int c = 0; c < 4; c++) {
            if (!((o->mask >> c) & 1u)) continue;
            float32x4_t r;
            switch (o->op) {
            case B_MUL: r = vmulq_f32(s[0][c], s[1][c]); break;
            case B_ADD: r = vaddq_f32(s[0][c], s[2][c]); break;
            case B_MAD: r = vaddq_f32(vmulq_f32(s[0][c], s[1][c]), s[2][c]); break;
            case B_DP3: case B_DPH: case B_DP4: r = v; break;
            case B_RCP: r = vdivq_f32(one, s[0][0]); break;
            case B_FLR: case B_ARL: r = vrndmq_f32(s[0][c]); break;
            default: r = s[0][c]; break;
            }
            if (o->sat) r = vbslq_f32(vcgtq_f32(r, zero), vbslq_f32(vcltq_f32(r, one), r, one), zero);
            if (o->dst == B_ADDR) {
                const float a = vgetq_lane_f32(r, 0);
                if (!(a >= 0.0f && a < 512.0f)) return 0;
                a0[c] = (int)a;
            } else if (o->dst != B_NONE) reg[o->dst][c] = r;
            if (o->dst2 != B_NONE) reg[B_POS][c] = r;
        }
    }
    memcpy(out, reg[B_POS], sizeof reg[B_POS]);
    return 1;
}
static u32 vb_box4(const rsx_vp_bounds_plan* plan, const rsx_mesh_bounds* m, int slot, u32 bone,
                  const float* consts, const float xf[8], u32 planes)
{
    float32x4_t p[3], at[4];
    /* point 0 is the centre, point k is moved along axis k - 1 */
    p[0] = (float32x4_t){ m->centre[0], m->centre[0] + m->half[0], m->centre[0], m->centre[0] };
    p[1] = (float32x4_t){ m->centre[1], m->centre[1], m->centre[1] + m->half[1], m->centre[1] };
    p[2] = (float32x4_t){ m->centre[2], m->centre[2], m->centre[2], m->centre[2] + m->half[2] };
    if (!vb_eval4(plan, p, slot, bone, consts, at)) return 0;
    for (int c = 0; c < 3; c++) at[c] = vaddq_f32(vmulq_n_f32(at[c], xf[c]), vmulq_n_f32(at[3], xf[4 + c]));
    for (u32 b = 0; b < 6u; b++) {
        if (!((planes >> b) & 1u)) continue;
        /* outside when d < 0: x+w, w-x, y+w, w-y, z, w-z */
        const float32x4_t x = at[b >> 1], w = b == 4u ? vdupq_n_f32(0.0f) : at[3];
        const float32x4_t d = (b & 1u) ? vsubq_f32(w, x) : vaddq_f32(x, w);
        const float32x4_t away = vabsq_f32(vsubq_f32(d, vdupq_laneq_f32(d, 0))), mag = vaddq_f32(vabsq_f32(x), vabsq_f32(w));
        const float far_in = away[1] + away[2] + away[3];
        float size = 0.0f;
        for (int k = 0; k < 4; k++) if (mag[k] > size) size = mag[k];
        if (!(d[0] + far_in < -1e-3f * size)) planes &= ~(1u << b);
    }
    return planes;
}
#ifndef RSX_VB_CHECK
#define vb_box vb_box4
#else       /* a test build: both, and a count of the differences */
#include <stdio.h>
static u32 vb_box(const rsx_vp_bounds_plan* plan, const rsx_mesh_bounds* m, int slot, u32 bone, const float* consts, const float xf[8], u32 planes)
{
    static unsigned long n, bad;
    const u32 a = vb_box4(plan, m, slot, bone, consts, xf, planes), b = vb_box_ref(plan, m, slot, bone, consts, xf, planes);
    bad += a != b;
    if (++n % 100000 == 0) fprintf(stderr, "[vb-check] %lu boxes, %lu differ\n", n, bad);
    return b;
}
#endif
