/* nx_program_memo.h against the walks it stands in for, and the change detection of nx_hash.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rsx_dispatch.h"
#include "rsx_fp_decompiler.h"
#include "rsx_vp_decompiler.h"
#define ENG_FP_MAX_BYTES 0x10000u
static u32 (*const size0)(const u8*, u32) = rsx_fp_program_size;
static u32 (*const tex0)(const u8*, u32) = rsx_fp_texture_units;
static u32 (*const gamma0)(const u8*, u32, const u8*) = rsx_fp_texture_gamma_units;
static u32 (*const expand0)(const u8*, u32, const u8*) = rsx_fp_texture_expand_units;
static int (*const consts0)(const u8*, u32, rsx_fp_constant_block*) = rsx_fp_collect_constants;
static u64 (*const structure0)(const u8*, u32, u64) = rsx_fp_structural_hash;
static u32 (*const vsize0)(const u8*, u32) = rsx_vp_program_size_instrs;
static int (*const vinputs0)(const u8*, u32, rsx_vp_input_analysis*) = rsx_vp_analyze_inputs;
#include "nx_program_memo.h"
static uint64_t seed = 88172645463325252ull;
static uint64_t next(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; }
static void put(u8* p, u32 w) { w = w << 16 | w >> 16; p[0] = w >> 24; p[1] = w >> 16; p[2] = w >> 8; p[3] = w; }
static void program(u8* p, u32 instrs, int branches)
{
    static const u8 ops[] = { 0x17, 0x18, 0x19, 0x31, 0x2F, 1, 2, 3, 4, 5, 0x1A, 0x1B };
    for (u32 i = 0; i < instrs; i++, p += 16) {
        const int c = next() % 4 == 0;
        put(p, ((u32)ops[next() % sizeof ops] << 24 | (u32)(next() & 0x00FFFFFE)) | (i + 1 == instrs));
        u32 w[3];
        for (int k = 0; k < 3; k++) w[k] = (u32)next() & ~3u & 0x7FFFFFFFu, w[k] |= next() & 1;
        if (c) w[next() % 3] = ((u32)next() & 0x7FFFFFFCu) | 2;
        if (branches && next() % 8 == 0) w[1] |= 1u << 31;
        for (int k = 0; k < 3; k++) put(p + 4 + k * 4, w[k]);
        if (c) { p += 16; for (int k = 0; k < 4; k++) put(p + k * 4, (u32)next()); }
    }
}
int main(void)
{
    static u8 memory[8][ENG_FP_MAX_BYTES + 64], vp[4][RSX_DSP_VP_INSTR * 16];
    static rsx_fp_constant_block a, b;
    unsigned bad = 0, n = 0, hits = 0;
    u64 last_a = 0, last_b = 0;
    for (int i = 0; i < 8; i++) program(memory[i], 1 + next() % 100, i == 7);
    for (; n < 300000; n++) { s_nx_draw = n % 3 ? n + 1 : 0;
        const int i = next() % 8;
        u8* const p = memory[i];
        const u32 s = size0(p, ENG_FP_MAX_BYTES);
        switch (next() % 8) {
        case 0: program(p, 1 + next() % (next() % 50 ? 100 : 600), i == 7); break;
        case 1: case 2: case 3: p[next() % s] ^= 1u << next() % 8; break;        /* anywhere: code, constants, the end */
        default: break;
        }
        if (!size0(p, ENG_FP_MAX_BYTES)) { program(p, 20, 0); }
        u8 m1[16], m2[16];
        for (int k = 0; k < 16; k++) m1[k] = next() % 3 == 0, m2[k] = next() % 2 ? (u8)next() : 0;
        const u32 z = nx_fp_program_size(p, ENG_FP_MAX_BYTES);
        bad += z != size0(p, ENG_FP_MAX_BYTES);
        bad += nx_fp_texture_units(p, z) != tex0(p, z);
        bad += nx_fp_texture_gamma_units(p, z, m1) != gamma0(p, z, m1);
        bad += nx_fp_texture_expand_units(p, z, m2) != expand0(p, z, m2);
        const int ca = nx_fp_collect_constants(p, z, &a), cb = consts0(p, z, &b);
        bad += ca != cb || (ca > 0 && (a.count != b.count || memcmp(a.values, b.values, (size_t)ca * 16)));
        const u64 ha = nx_fp_structural_hash(p, z, 7), hb = structure0(p, z, 7);
        bad += (ha == last_a) != (hb == last_b) || !ha != !hb;                   /* tells the same programs apart */
        last_a = ha; last_b = hb; hits += nx_fp_find(p) != NULL;
        /* vertex programs: random words, ended by bit 0 of the fourth */
        u8* const v = vp[next() % 4];
        if (next() % 4 == 0) {
            const u32 k = 1 + next() % 60;
            for (u32 q = 0; q < k * 16; q += 4) { u32 w = (u32)next(); if (q % 16 == 12) w = (w & ~1u) | (q / 16 + 1 == k); memcpy(v + q, &w, 4); }
        }
        rsx_vp_input_analysis x = {0}, y = {0};
        const u32 vi = nx_vp_program_size_instrs(v, sizeof vp[0]);
        bad += vi != vsize0(v, sizeof vp[0]);
        const int rx = nx_vp_analyze_inputs(v, vi * 16, &x), ry = vinputs0(v, vi * 16, &y);
        bad += rx != ry || x.input_mask != y.input_mask || x.exact != y.exact;
    }
    /* Every single changed bit, length and position shows in the hash; no two of a million are equal. */
    static u8 d[2048]; unsigned flips = 0, same = 0;
    for (unsigned i = 0; i < sizeof d; i++) d[i] = (u8)next();
    for (size_t len = 1; len <= sizeof d; len += 1 + len / 9) {
        nx_hash h = nx_hash_begin(1, 2); nx_hash_add(&h, d, len); const u64 want = nx_hash_end64(h);
        for (size_t bit = 0; bit < len * 8; bit++) {
            d[bit / 8] ^= 1u << bit % 8;
            h = nx_hash_begin(1, 2); nx_hash_add(&h, d, len); same += nx_hash_end64(h) == want; flips++;
            d[bit / 8] ^= 1u << bit % 8;
        }
    }
    enum { M = 1 << 20 }; u64* v = malloc(sizeof(u64) * M * 2); memset(v, 0, sizeof(u64) * M * 2); unsigned twice = 0;
    memset(d, 0, sizeof d);
    for (u32 i = 0; i < M; i++) {                                               /* near-equal inputs: a counter in zeros */
        memcpy(d + (i & 7) * 16, &i, 4);
        nx_hash h = nx_hash_begin(0, 0); nx_hash_add(&h, d, 160); const u64 x = nx_hash_end64(h) | 1;
        memset(d + (i & 7) * 16, 0, 4);
        u32 q = (u32)(x >> 20) & (2 * M - 1);
        while (v[q] && v[q] != x) q = (q + 1) & (2 * M - 1);
        twice += v[q] == x; v[q] = x;
    }
    printf("programs: %u rounds, %u answered from the memo, %u wrong\nhash: %u changed bits, %u unnoticed; %u of %u values met twice\n", n, hits, bad, flips, same, twice, M);
    return bad || same || twice;
}
