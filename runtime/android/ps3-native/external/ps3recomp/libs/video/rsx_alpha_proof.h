/*
 * Is a draw's output alpha exactly 1?
 *
 * A title that leaves SRC_ALPHA, ONE_MINUS_SRC_ALPHA blending on for its solid
 * scenery makes the GPU read back and blend every pixel to get the colour it
 * started with: src * 1 + dst * 0. When alpha is known to be 1 the backend can
 * draw without blending and store the same thing.
 *
 * rsx_vp_alpha_proof and rsx_fp_alpha_proof follow known numbers through a
 * straight-line program. They take the alpha of the sampled textures and the
 * w of the vertex attributes to be 1 and report which of them that relied on;
 * the caller checks those. Whatever they do not understand is unknown, and an
 * unknown alpha is never 1.
 */
#ifndef PS3RECOMP_RSX_ALPHA_PROOF_H
#define PS3RECOMP_RSX_ALPHA_PROOF_H

#include "ps3emu/ps3types.h"

#define RSX_ALPHA_MAX_REFS 12u
#define RSX_ALPHA_COL0 0x10000u      /* fragment proof: relied on COLOR0.w == 1 */

typedef struct rsx_alpha_proof {
    int  known;                      /* 0: no choice of constants proves it */
    int  one;                        /* alpha is 1, given `relies` and these constants */
    u32  relies;                     /* fragment: texture units | RSX_ALPHA_COL0; vertex: attributes */
    u32  n_refs;                     /* constants it was worked out from: float index and value */
    u16  ref[RSX_ALPHA_MAX_REFS];
    float val[RSX_ALPHA_MAX_REFS];
} rsx_alpha_proof;

#ifdef __cplusplus
extern "C" {
#endif
/* consts: 512 vec4. `present`: the attributes the draw supplies (others read
 * 0,0,0,1). The proof is about o[1].w, which the fragment program sees as
 * COLOR0.w. */
void rsx_vp_alpha_proof(const u8* ucode, u32 instrs, u32 present, const float* consts, rsx_alpha_proof* out);
/* consts: the hoisted inline constants, one vec4 a slot. `bad_units`: units
 * whose fetch is more than a plain sample. */
void rsx_fp_alpha_proof(const u8* ucode, u32 max_bytes, u32 ctrl, u32 bad_units, const float* consts, u32 n_consts,
                        rsx_alpha_proof* out);
#ifdef __cplusplus
}
#endif

/* ---- shared by the two implementations ---------------------------------- */
#ifdef RSX_ALPHA_PROOF_IMPL
typedef struct { u8 known; u8 pending; u16 ref; float v; u32 relies; u64 refs; } ap_val;   /* pending: a constant not in the table yet */
typedef struct { u16 ref[64]; float val[64]; u32 n; } ap_table;

static inline ap_val ap_lit(float v) { ap_val a = { 1, 0, 0, v, 0, 0 }; return a; }
static inline ap_val ap_unknown(void) { ap_val a = { 0, 0, 0, 0.0f, 0, 0 }; return a; }
static inline ap_val ap_const(u32 index, float v) { ap_val a = { 1, 1, (u16)index, v, 0, 0 }; return a; }
static inline ap_val ap_settle(ap_table* t, ap_val a)
{
    if (!a.known || !a.pending) return a;
    u32 i = 0;
    while (i < t->n && t->ref[i] != a.ref) i++;
    if (i == t->n) {
        if (t->n == 64u) return ap_unknown();
        t->ref[i] = a.ref; t->val[i] = a.v; t->n++;
    }
    a.pending = 0; a.refs = 1ull << i;
    return a;
}
static inline ap_val ap_op(ap_table* t, ap_val a, ap_val b, int add)
{
    if (!a.known || !b.known) return ap_unknown();
    a = ap_settle(t, a); b = ap_settle(t, b);
    if (!a.known || !b.known) return ap_unknown();
    a.v = add ? a.v + b.v : a.v * b.v;
    a.relies |= b.relies; a.refs |= b.refs;
    return a;
}
static inline ap_val ap_clamp(ap_val a, float lo, float hi)
{
    if (a.known) a.v = a.v < lo ? lo : a.v > hi ? hi : a.v;
    return a;
}
static inline void ap_finish(ap_table* t, ap_val a, rsx_alpha_proof* out)
{
    a = ap_settle(t, a);
    out->known = a.known;
    out->one = a.known && a.v == 1.0f;
    out->relies = a.relies;
    out->n_refs = 0;
    for (u32 i = 0; a.known && i < t->n; i++) {
        if (!((a.refs >> i) & 1u)) continue;
        if (out->n_refs == RSX_ALPHA_MAX_REFS) { out->known = out->one = 0; return; }
        out->ref[out->n_refs] = t->ref[i];
        out->val[out->n_refs++] = t->val[i];
        /* Only numbers half precision holds exactly: the GPU may use it. */
        const float s = t->val[i] * 256.0f;
        if (!(s >= -2048.0f && s <= 2048.0f) || s != (float)(int)s) out->one = 0;
    }
}
#endif
#endif
