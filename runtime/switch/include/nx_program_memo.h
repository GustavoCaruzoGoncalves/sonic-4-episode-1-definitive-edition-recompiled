/* What a draw asks about the guest's shader programs. Each question was a walk over the whole
 * program, half a dozen for every draw, though the programs of a scene are the same from frame
 * to frame. Here the answers are kept with a copy of the program, and used while its bytes are
 * still equal. The constants inside a fragment program, which games rewrite between draws, are
 * left out of the comparison and always read afresh. Included by the draw engine's copy. */
#pragma once
#include "nx_hash.h"
#define NX_FP_BYTES 4096u
#define NX_FP_MEMOS 256u
/* While one draw is prepared the same program is asked about half a dozen times; the first time
 * its bytes are compared, then not again. 0 outside of a draw: compared every time. */
static u32 s_nx_draw, s_nx_draws;
typedef struct {
    const u8* uc;
    u32 size, textures, gamma, expand, constants;    /* gamma, expand: the answer when every unit asks */
    u32 draw;                                        /* the last one its bytes were compared for */
    u64 structure;
    uint8x16_t code[NX_FP_BYTES / 16], keep[NX_FP_BYTES / 16];
    u16 constant_at[NX_FP_BYTES / 32];
} nx_fp_memo;
static nx_fp_memo* s_nx_fp;
static inline int nx_same(const u8* p, const uint8x16_t* code, const uint8x16_t* keep, u32 bytes)
{
    uint8x16_t d = vdupq_n_u8(0);
    for (u32 i = 0; i < bytes / 16; i++) {
        const uint8x16_t x = veorq_u8(vld1q_u8(p + i * 16), code[i]);
        d = vorrq_u8(d, keep ? vandq_u8(x, keep[i]) : x);
    }
    const uint64x2_t q = vreinterpretq_u64_u8(d);
    return !(vgetq_lane_u64(q, 0) | vgetq_lane_u64(q, 1));
}
static nx_fp_memo* nx_fp_find(const u8* uc)
{
    if (!uc) return NULL;
    if (!s_nx_fp && !(s_nx_fp = (nx_fp_memo*)aligned_alloc(64, (NX_FP_MEMOS * sizeof *s_nx_fp + 63) & ~(size_t)63))) return NULL;
    static int cleared;
    if (!cleared) { memset(s_nx_fp, 0, NX_FP_MEMOS * sizeof *s_nx_fp); cleared = 1; }
    nx_fp_memo* const m = &s_nx_fp[((uintptr_t)uc >> 4 ^ (uintptr_t)uc >> 12) % NX_FP_MEMOS];
    if (m->uc == uc && m->size && ((s_nx_draw && m->draw == s_nx_draw) || nx_same(uc, m->code, m->keep, m->size))) { m->draw = s_nx_draw; return m; }
    m->uc = uc;
    m->draw = s_nx_draw;
    m->size = 0;
    const u32 size = rsx_fp_program_size(uc, ENG_FP_MAX_BYTES);
    if (!size || size > NX_FP_BYTES) return NULL;
    static const u8 all[16] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
    memcpy(m->code, uc, size);
    memset(m->keep, 0xFF, size);
    m->textures = rsx_fp_texture_units(uc, size);
    m->gamma = rsx_fp_texture_gamma_units(uc, size, all);
    m->expand = rsx_fp_texture_expand_units(uc, size, all);
    m->structure = rsx_fp_structural_hash(uc, size, 1469598103934665603ull);
    if (!m->structure) return NULL;
    m->constants = 0;
    for (u32 off = 0; off < size; off += 16) {
        const u32 w1 = rsx_fp_read_word(uc + off + 4), w2 = rsx_fp_read_word(uc + off + 8), w3 = rsx_fp_read_word(uc + off + 12);
        if (w2 >> 31) return NULL;                   /* a branch: the walks do not all read those the same way */
        if ((w1 & 3u) != 2 && (w2 & 3u) != 2 && (w3 & 3u) != 2) continue;
        off += 16;
        if (off >= size) return NULL;
        m->constant_at[m->constants++] = (u16)off;
        m->keep[off / 16] = vdupq_n_u8(0);
    }
    m->size = size;
    return m;
}
static u32 nx_fp_program_size(const u8* uc, u32 max)
{
    const nx_fp_memo* m = max == ENG_FP_MAX_BYTES ? nx_fp_find(uc) : NULL;
    return m ? m->size : rsx_fp_program_size(uc, max);
}
#define NX_FP_KNOWN(uc, max) const nx_fp_memo* const m = nx_fp_find(uc); const int known = m && m->size == (max)
static u32 nx_fp_texture_units(const u8* uc, u32 max) { NX_FP_KNOWN(uc, max); return known ? m->textures : rsx_fp_texture_units(uc, max); }
static u32 nx_units(u32 units, const u8 masks[16])
{
    for (u32 u = 0; u < 16; u++) if (!masks[u]) units &= ~(1u << u);
    return units;
}
static u32 nx_fp_texture_gamma_units(const u8* uc, u32 max, const u8 masks[16])
{
    NX_FP_KNOWN(uc, max);
    return known && masks ? nx_units(m->gamma, masks) : rsx_fp_texture_gamma_units(uc, max, masks);
}
static u32 nx_fp_texture_expand_units(const u8* uc, u32 max, const u8 masks[16])
{
    NX_FP_KNOWN(uc, max);
    return known && masks ? nx_units(m->expand, masks) : rsx_fp_texture_expand_units(uc, max, masks);
}
static int nx_fp_collect_constants(const u8* uc, u32 max, rsx_fp_constant_block* out)
{
    NX_FP_KNOWN(uc, max);
    if (!known || !out) return rsx_fp_collect_constants(uc, max, out);
    for (u32 i = 0; i < m->constants; i++)
        for (u32 c = 0; c < 4; c++)
            out->values[i][c] = rsx_fp_sanitize_constant_word(rsx_fp_read_word(uc + m->constant_at[i] + c * 4));
    out->count = m->constants;
    return (int)m->constants;
}
static u64 nx_fp_structural_hash(const u8* uc, u32 max, u64 seed)
{
    NX_FP_KNOWN(uc, max);
    const u64 h = known ? m->structure : rsx_fp_structural_hash(uc, max, 1469598103934665603ull);
    return h ? nx_hash_words(&h, sizeof h, seed) : 0;
}

/* The vertex program: how long it is and which inputs it reads. */
#define NX_VP_MEMOS 64u
typedef struct { const u8* uc; u32 instrs, draw; int result; rsx_vp_input_analysis inputs; uint8x16_t code[RSX_DSP_VP_INSTR]; } nx_vp_memo;
static nx_vp_memo* s_nx_vp;
static nx_vp_memo* nx_vp_find(const u8* uc, u32 max)
{
    static u32 turn;
    if (!uc) return NULL;
    if (!s_nx_vp) {
        const size_t bytes = (NX_VP_MEMOS * sizeof *s_nx_vp + 63) & ~(size_t)63;
        if (!(s_nx_vp = (nx_vp_memo*)aligned_alloc(64, bytes))) return NULL;
        memset(s_nx_vp, 0, bytes);
    }
    static u32 last;
    for (u32 k = 0; k < NX_VP_MEMOS; k++) {          /* the last one first: draws come in runs */
        nx_vp_memo* const m = &s_nx_vp[(last + k) % NX_VP_MEMOS];
        if (m->uc == uc && m->instrs && m->instrs * 16u <= max &&
            ((s_nx_draw && m->draw == s_nx_draw) || (nx_same(uc, m->code, NULL, 16) && nx_same(uc, m->code, NULL, m->instrs * 16u)))) { m->draw = s_nx_draw; last = (last + k) % NX_VP_MEMOS; return m; }
    }
    const u32 instrs = rsx_vp_program_size_instrs(uc, max);
    if (!instrs || instrs > RSX_DSP_VP_INSTR) return NULL;
    nx_vp_memo* const m = &s_nx_vp[last = turn++ % NX_VP_MEMOS];
    m->uc = uc;
    m->instrs = instrs;
    m->draw = s_nx_draw;
    memcpy(m->code, uc, instrs * 16u);
    m->result = rsx_vp_analyze_inputs(uc, instrs * 16u, &m->inputs);
    return m;
}
static u32 nx_vp_program_size_instrs(const u8* uc, u32 max)
{
    const nx_vp_memo* const m = nx_vp_find(uc, max);
    return m ? m->instrs : rsx_vp_program_size_instrs(uc, max);
}
static int nx_vp_analyze_inputs(const u8* uc, u32 max, rsx_vp_input_analysis* out)
{
    const nx_vp_memo* const m = nx_vp_find(uc, max);
    if (!m || m->instrs * 16u != max) return rsx_vp_analyze_inputs(uc, max, out);
    *out = m->inputs;
    return m->result;
}
/* PS3 programs the draw engine asks about from here on. */
#define rsx_fp_program_size nx_fp_program_size
#define rsx_fp_texture_units nx_fp_texture_units
#define rsx_fp_texture_gamma_units nx_fp_texture_gamma_units
#define rsx_fp_texture_expand_units nx_fp_texture_expand_units
#define rsx_fp_collect_constants nx_fp_collect_constants
#define rsx_fp_structural_hash nx_fp_structural_hash
#define rsx_vp_program_size_instrs nx_vp_program_size_instrs
#define rsx_vp_analyze_inputs nx_vp_analyze_inputs
