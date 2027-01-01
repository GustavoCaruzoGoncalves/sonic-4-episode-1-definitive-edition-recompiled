/* See rsx_vp_bounds.h. Instruction encoding: rsx_vp_decompiler.c. */
#include "rsx_vp_bounds.h"

#include <math.h>
#include <string.h>

enum { B_MOV = 1, B_MUL, B_ADD, B_MAD, B_DP3, B_DPH, B_DP4, B_ARL = 0x0D, B_FLR = 0x0F, B_RCP = 0x40 };
enum { B_POS = 32, B_ADDR = 33, B_NONE = 255 };

static u32 vb_rd(const u8* p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

static void vb_src(u32 bits, int is_abs, u32 d0, u32 d1, u32 d3, rsx_vp_bounds_src* s)
{
    memset(s, 0, sizeof *s);
    s->addr = -1;
    s->neg = (u8)((bits >> 16) & 1u);
    s->abs = (u8)(is_abs != 0);
    for (int c = 0; c < 4; c++) s->swz[c] = (u8)((bits >> (14 - 2 * c)) & 3u);
    if ((bits & 3u) == 2u) { s->file = 1; s->reg = (u16)((d1 >> 8) & 15u); }
    else if ((bits & 3u) == 3u) {
        s->file = 2; s->reg = (u16)((d1 >> 12) & 511u);
        if ((d3 >> 1) & 1u) s->addr = (s8)(d0 & 3u);
    } else s->reg = (u16)((bits >> 2) & 31u);
}

static u32 vb_reads(u32 op, u32 mask, u32 which)     /* source components used, before the swizzle */
{
    if (op == B_DP3) return which < 2u ? 7u : 0u;
    if (op == B_DPH) return which == 0u ? 7u : which == 1u ? 15u : 0u;
    if (op == B_DP4) return which < 2u ? 15u : 0u;
    if (op == B_RCP) return which == 0u ? 1u : 0u;
    if (op == B_MUL) return which < 2u ? mask : 0u;
    if (op == B_ADD) return which != 1u ? mask : 0u;
    if (op == B_MAD) return mask;
    return which == 0u ? mask : 0u;
}

/* How a value depends on the vertex: degree in the position and in the other
 * attributes, whether it is still a polynomial, and which attributes. */
typedef struct { u8 dp, dw, nl; u16 attrs; } vb_dep;

static vb_dep vb_join(vb_dep a, vb_dep b, int product)
{
    vb_dep d;
    d.dp = product ? (u8)(a.dp + b.dp) : a.dp > b.dp ? a.dp : b.dp;
    d.dw = product ? (u8)(a.dw + b.dw) : a.dw > b.dw ? a.dw : b.dw;
    if (d.dp > 2u) d.dp = 2u;
    if (d.dw > 2u) d.dw = 2u;
    d.nl = a.nl | b.nl;
    d.attrs = a.attrs | b.attrs;
    return d;
}

static vb_dep vb_dep_of(const rsx_vp_bounds_src* s, int c, vb_dep reg[34][4])
{
    vb_dep d = { 0, 0, 0, 0 };
    const u32 k = s->swz[c];
    if (s->file == 0) d = reg[s->reg][k];
    else if (s->file == 1 && s->reg == 0) { if (k < 3u) { d.dp = 1; d.attrs = 1; } }   /* w is 1: checked on the mesh */
    else if (s->file == 1) { d.dw = 1; d.nl = k == 3u; d.attrs = (u16)(1u << s->reg); }
    if (s->abs && (d.dp || d.dw)) d.nl = 1;
    return d;
}

void rsx_vp_bounds_plan_init(const u8* ucode, u32 instrs, rsx_vp_bounds_plan* plan)
{
    static const u8 rev[16] = { 0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15 };
    memset(plan, 0, sizeof *plan);
    plan->weight_attr = plan->index_attr = -1;
    if (!ucode || !instrs) return;
    for (u32 k = 0; k < instrs; k++) {               /* straight-line code only */
        const u32 sca = (vb_rd(ucode + k * 16u + 4u) >> 27) & 0x1Fu;
        if ((sca >= 0x08u && sca <= 0x0Cu) || (sca >= 0x11u && sca != 0x1Fu)) return;
    }

    /* Backwards from the position: what has to be computed? The generated
     * shader runs the scalar half after the vector half has written. */
    u8 live[34] = { 0 };
    live[B_POS] = 15;
    u32 at = RSX_VP_BOUNDS_OPS;
    for (u32 k = instrs; k-- > 0;) {
        const u32 d0 = vb_rd(ucode + k * 16u), d1 = vb_rd(ucode + k * 16u + 4u);
        const u32 d2 = vb_rd(ucode + k * 16u + 8u), d3 = vb_rd(ucode + k * 16u + 12u);
        const u32 vec = (d1 >> 22) & 0x1Fu, sca = (d1 >> 27) & 0x1Fu;
        const u32 dst_tmp = (d0 >> 15) & 0x3Fu, dst_out = (d3 >> 2) & 0x1Fu, sca_tmp = (d3 >> 7) & 0x3Fu;
        const int vec_out = (d0 >> 30) & 1;
        const int guarded = (((d0 >> 13) & 1u) && ((d0 >> 10) & 7u) != 7u);
        for (int half = 1; half >= 0; half--) {
            rsx_vp_bounds_op o;
            memset(&o, 0, sizeof o);
            o.sat = (u8)((d0 >> 26) & 1u);
            o.dst = o.dst2 = B_NONE;
            const int out_here = (half == 0) == (vec_out != 0);
            if (half ? !sca : !vec) continue;
            o.mask = rev[half ? (d3 >> 17) & 15u : (d3 >> 13) & 15u];
            const u32 tmp = half ? sca_tmp : dst_tmp;
            if (!half && vec == B_ARL) { if (!((d0 >> 24) & 1u)) o.dst = B_ADDR; else return; }
            else {
                if (tmp != 0x3Fu) o.dst = (u8)(tmp & 31u);
                if (out_here && dst_out != 0x1Fu && (dst_out & 15u) == 0u) o.dst2 = B_POS;
            }
            const u32 want = o.mask & ((o.dst != B_NONE ? live[o.dst] : 0u) | (o.dst2 != B_NONE ? live[o.dst2] : 0u));
            if (!want) continue;
            if (guarded) return;
            if (half) {
                if (sca != 1u && sca != 2u) return;
                o.op = sca == 1u ? B_MOV : B_RCP;
                vb_src(((d3 >> 21) & 0x7FFu) | ((d2 & 0x3Fu) << 11), (d0 >> 23) & 1, d0, d1, d3, &o.s[0]);
            } else {
                if (!(vec >= B_MOV && vec <= B_DP4) && vec != B_ARL && vec != B_FLR) return;
                o.op = (u8)vec;
                vb_src(((d2 >> 23) & 0x1FFu) | ((d1 & 0xFFu) << 9), (d0 >> 21) & 1, d0, d1, d3, &o.s[0]);
                vb_src((d2 >> 6) & 0x1FFFFu, (d0 >> 22) & 1, d0, d1, d3, &o.s[1]);
                vb_src(((d3 >> 21) & 0x7FFu) | ((d2 & 0x3Fu) << 11), (d0 >> 23) & 1, d0, d1, d3, &o.s[2]);
            }
            if (((d1 >> 12) & 0x3FFu) >= 512u || ((d0 >> 24) & 1u)) return;
            if (o.dst != B_NONE) live[o.dst] &= (u8)~o.mask;
            if (o.dst2 != B_NONE) live[o.dst2] &= (u8)~o.mask;
            o.mask = (u8)want;
            for (u32 i = 0; i < 3u; i++) {
                const u32 used = vb_reads(o.op, want, i);
                for (int c = 0; c < 4; c++) {
                    if (!((used >> c) & 1u)) continue;
                    if (o.s[i].file == 0) live[o.s[i].reg] |= (u8)(1u << o.s[i].swz[c]);
                    if (o.s[i].file == 2 && o.s[i].addr >= 0) {
                        if (o.op != B_MUL && o.op != B_MAD) return;   /* only weight * matrix row */
                        if (i > 1u) return;
                        live[B_ADDR] |= (u8)(1u << o.s[i].addr);
                    }
                }
            }
            if (!at) return;
            plan->op[--at] = o;
        }
    }
    for (int i = 0; i < 34; i++) if (live[i]) return;    /* read before written */
    plan->n = RSX_VP_BOUNDS_OPS - at;
    memmove(plan->op, plan->op + at, plan->n * sizeof plan->op[0]);

    vb_dep reg[34][4];
    memset(reg, 0, sizeof reg);
    u32 index_attrs = 0;
    for (u32 k = 0; k < plan->n; k++) {
        const rsx_vp_bounds_op* o = &plan->op[k];
        vb_dep s[3][4], v[4], acc = { 0, 0, 0, 0 };
        for (u32 i = 0; i < 3u; i++) for (int c = 0; c < 4; c++) s[i][c] = vb_dep_of(&o->s[i], c, reg);
        const int dots = o->op == B_DP3 ? 3 : o->op == B_DPH || o->op == B_DP4 ? 4 : 0;
        for (int c = 0; c < dots; c++)
            acc = vb_join(acc, c == 3 && o->op == B_DPH ? s[1][3] : vb_join(s[0][c], s[1][c], 1), 0);
        for (int c = 0; c < 4; c++) {
            switch (o->op) {
            case B_MUL: v[c] = vb_join(s[0][c], s[1][c], 1); break;
            case B_ADD: v[c] = vb_join(s[0][c], s[2][c], 0); break;
            case B_MAD: v[c] = vb_join(vb_join(s[0][c], s[1][c], 1), s[2][c], 0); break;
            case B_DP3: case B_DPH: case B_DP4: v[c] = acc; break;
            case B_RCP: v[c] = s[0][0]; break;
            default: v[c] = s[0][c]; break;
            }
            if ((o->op == B_RCP || o->op == B_FLR || o->sat) && (v[c].dp || v[c].dw)) v[c].nl = 1;
            if (!((o->mask >> c) & 1u)) continue;
            for (u32 i = 0; i < 2u; i++)             /* the weight of a bone may not depend on the position */
                if (o->s[i].addr >= 0 && s[1u - i][c].dp) return;
            if (o->dst == B_ADDR) { if (v[c].dp) return; index_attrs |= v[c].attrs; }
            else if (o->dst != B_NONE) reg[o->dst][c] = v[c];
            if (o->dst2 != B_NONE) reg[o->dst2][c] = v[c];
        }
    }
    u32 weight_attrs = 0;
    for (int c = 0; c < 4; c++) {
        const vb_dep d = reg[B_POS][c];
        if (d.dp > 1u || d.dw > 1u || d.nl) return;
        weight_attrs |= d.attrs & ~1u;
    }
    if (!weight_attrs != !index_attrs || (weight_attrs & (weight_attrs - 1u)) || (index_attrs & (index_attrs - 1u)) ||
        (weight_attrs & index_attrs)) return;
    if (weight_attrs) {
        plan->weight_attr = (s8)__builtin_ctz(weight_attrs);
        plan->index_attr = (s8)__builtin_ctz(index_attrs);
    }
    plan->ok = 1;
}

void rsx_mesh_bounds_init(const rsx_vp_bounds_plan* plan, const float* verts, u32 n, u32 step,
                          const s8 slot[16], rsx_mesh_bounds* out)
{
    memset(out, 0, sizeof *out);
    if (!plan->ok || !n || slot[0] < 0) return;
    out->weight_attr = plan->weight_attr;
    out->index_attr = plan->index_attr;
    const int skinned = plan->weight_attr >= 0;
    if (skinned && (slot[plan->weight_attr] < 0 || slot[plan->index_attr] < 0)) return;
    float lo[3], hi[3];
    for (u32 i = 0; i < n; i++) {
        const float* v = verts + (size_t)i * step;
        const float* p = v + slot[0] * 4;
        if (p[3] != 1.0f) return;
        for (int c = 0; c < 3; c++) {
            if (!(p[c] > -1e9f && p[c] < 1e9f)) return;
            if (!i || p[c] < lo[c]) lo[c] = p[c];
            if (!i || p[c] > hi[c]) hi[c] = p[c];
        }
        if (!skinned) continue;
        const float* w = v + slot[plan->weight_attr] * 4;
        const float* b = v + slot[plan->index_attr] * 4;
        const float rest = 1.0f - (w[0] + w[1] + w[2]);
        if (!(w[0] >= 0.0f && w[1] >= 0.0f && w[2] >= 0.0f && rest >= -1e-5f)) return;
        for (int c = 0; c < 4; c++) {
            if ((c < 3 ? w[c] : rest) == 0.0f) continue;
            if (!(b[c] >= 0.0f && b[c] < 128.0f)) return;
            const u32 id = (u32)b[c];
            if ((float)id != b[c]) return;
            out->bone[c][id >> 6] |= 1ull << (id & 63u);
        }
    }
    for (int c = 0; c < 3; c++) { out->centre[c] = 0.5f * (lo[c] + hi[c]); out->half[c] = 0.5f * (hi[c] - lo[c]); }
    out->ok = 1;
}

/* Position for one vertex. `slot`: the only a0 component a bone with weight
 * may be fetched through (4: no skinning). 0 when that does not hold. */
static int vb_eval(const rsx_vp_bounds_plan* plan, const float p[3], int slot, u32 bone, const float* consts, float out[4])
{
    float reg[33][4], attr[3][4] = { { p[0], p[1], p[2], 1.0f } };
    int a0[4] = { 0 };
    for (int c = 0; c < 4; c++) { attr[1][c] = c == slot && c < 3 ? 1.0f : 0.0f; attr[2][c] = (float)bone; }
    for (u32 k = 0; k < plan->n; k++) {
        const rsx_vp_bounds_op* o = &plan->op[k];
        float s[3][4], v[4];
        for (u32 i = 0; i < 3u; i++) {
            const rsx_vp_bounds_src* q = &o->s[i];
            if (!vb_reads(o->op, o->mask, i)) continue;
            const float* f = q->file == 0 ? reg[q->reg]
                           : q->file == 2 ? consts + ((q->reg + (q->addr >= 0 ? (u32)a0[q->addr] : 0u)) & 511u) * 4u
                           : q->reg == 0 ? attr[0] : (s8)q->reg == plan->weight_attr ? attr[1] : attr[2];
            for (int c = 0; c < 4; c++) {
                float x = f[q->swz[c]];
                if (q->abs) x = fabsf(x);
                s[i][c] = q->neg ? -x : x;
            }
        }
        if (o->op == B_MUL || o->op == B_MAD)
            for (u32 i = 0; i < 2u; i++) {
                if (o->s[i].addr < 0 || o->s[i].addr == slot) continue;
                for (int c = 0; c < 4; c++) if (((o->mask >> c) & 1u) && s[1u - i][c] != 0.0f) return 0;
            }
        float dp = 0.0f;
        if (o->op >= B_DP3 && o->op <= B_DP4) {
            dp = s[0][0] * s[1][0] + s[0][1] * s[1][1] + s[0][2] * s[1][2];
            if (o->op != B_DP3) dp += o->op == B_DPH ? s[1][3] : s[0][3] * s[1][3];
        }
        for (int c = 0; c < 4; c++) {
            if (!((o->mask >> c) & 1u)) continue;
            switch (o->op) {
            case B_MUL: v[c] = s[0][c] * s[1][c]; break;
            case B_ADD: v[c] = s[0][c] + s[2][c]; break;
            case B_MAD: v[c] = s[0][c] * s[1][c] + s[2][c]; break;
            case B_DP3: case B_DPH: case B_DP4: v[c] = dp; break;
            case B_RCP: v[c] = 1.0f / s[0][0]; break;
            case B_FLR: case B_ARL: v[c] = floorf(s[0][c]); break;
            default: v[c] = s[0][c]; break;
            }
            if (o->sat) v[c] = v[c] > 0.0f ? (v[c] < 1.0f ? v[c] : 1.0f) : 0.0f;
            if (o->dst == B_ADDR) {
                if (!(v[c] >= 0.0f && v[c] < 512.0f)) return 0;
                a0[c] = (int)v[c];
            } else if (o->dst != B_NONE) reg[o->dst][c] = v[c];
            if (o->dst2 != B_NONE) reg[B_POS][c] = v[c];
        }
    }
    memcpy(out, reg[B_POS], sizeof reg[B_POS]);
    return 1;
}

/* The planes (bit each) that the whole box is outside of, among `planes`. */
__attribute__((unused)) static u32 vb_box_ref(const rsx_vp_bounds_plan* plan, const rsx_mesh_bounds* m, int slot, u32 bone,
                  const float* consts, const float xf[8], u32 planes)
{
    float at[4][4];
    for (int k = 0; k < 4; k++) {
        float p[3] = { m->centre[0], m->centre[1], m->centre[2] };
        if (k) p[k - 1] += m->half[k - 1];
        if (!vb_eval(plan, p, slot, bone, consts, at[k])) return 0;
        for (int c = 0; c < 3; c++) at[k][c] = at[k][c] * xf[c] + at[k][3] * xf[4 + c];
    }
    for (u32 b = 0; b < 6u; b++) {
        if (!((planes >> b) & 1u)) continue;
        /* outside when d < 0: x+w, w-x, y+w, w-y, z, w-z */
        const u32 c = b >> 1;
        float far_in = 0.0f, size = 0.0f, centre = 0.0f;
        for (int k = 0; k < 4; k++) {
            const float x = at[k][c], w = b == 4u ? 0.0f : at[k][3];
            const float d = (b & 1u) ? w - x : x + w;
            if (k) far_in += fabsf(d - centre); else centre = d;
            if (fabsf(x) + fabsf(w) > size) size = fabsf(x) + fabsf(w);
        }
        if (!(centre + far_in < -1e-3f * size)) planes &= ~(1u << b);
    }
    return planes;
}

#ifdef __aarch64__
#include "rsx_vp_bounds_neon.inc"
#else
#define vb_box vb_box_ref
#endif

int rsx_vp_bounds_outside(const rsx_vp_bounds_plan* plan, const rsx_mesh_bounds* m, const float* consts,
                          const float xf[8], int depth_planes)
{
    if (!plan->ok || !m->ok || plan->weight_attr != m->weight_attr || plan->index_attr != m->index_attr) return 0;
    u32 planes = depth_planes ? 63u : 15u;
    if (plan->weight_attr < 0) return vb_box(plan, m, 4, 0, consts, xf, planes) != 0;
    for (int s = 0; s < 4 && planes; s++)
        for (u32 half = 0; half < 2u; half++)
            for (u64 left = m->bone[s][half]; left && planes; left &= left - 1u)
                planes = vb_box(plan, m, s, half * 64u + (u32)__builtin_ctzll(left), consts, xf, planes);
    return planes != 0;
}
