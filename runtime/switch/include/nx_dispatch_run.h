/* A run of 3D commands in one go. The burst path of rsx_dispatch.c takes only runs that lie
 * wholly within the window of transform constants, but the game writes the number of the first
 * constant and the constants as one run, which starts a word earlier: every matrix of every
 * draw went word by word through the general path. Registers that only keep a value go here
 * too; anything that acts is left to the general path, in its place in the run. */
#pragma once
#include <arm_neon.h>
#define NX_RUN_STORE 0u
#define NX_RUN_CONSTANTS 1u
#define NX_RUN_ACTS 2u
#define NX_RUN_PROGRAM 3u
static u8 s_nx_run[0x2000 / 4];
/* Constants written since nx_constants_copy: one bit for every 32 of them. The draws used to
 * copy the whole table, 7.5 KB, though most of them change a matrix or two. */
static u32 s_nx_const_changed = ~0u;
static int s_nx_const_unknown;      /* the general path is at work: it does not say what it writes */
static inline void nx_constants_touch(u32 slot) { s_nx_const_changed |= 1u << (slot >> 5 & 31); }
unsigned nx_const_blocks = ~0u;    /* the same for nx_record_thread.h, which copies them once more */
static inline void nx_constants_copy(u8* to, const rsx_dispatch* rsx)
{
    nx_const_blocks |= s_nx_const_changed;
    for (u32 m = s_nx_const_changed & ((1u << ((RSX_DSP_NUM_CONSTANTS + 31) / 32)) - 1u); m; m &= m - 1) {
        const u32 b = (u32)__builtin_ctz(m), n = RSX_DSP_NUM_CONSTANTS - b * 32;
        memcpy(to + b * 512u, rsx->constants[b * 32], (n < 32 ? n : 32) * 16u);
    }
    s_nx_const_changed = s_nx_const_unknown ? ~0u : 0;
}
static void nx_run_init(void)
{
    static const u16 acts[][2] = { { 0x0A80, 0x0B80 },      /* vertex values */
        { 0x1500, 0x1D00 },                                 /* vertex values, draws, textures, attributes */
        { 0x1D94, 0x1D98 }, { 0x1E40, 0x1E80 } };           /* clear; vertex values */
    for (u32 i = 0; i < sizeof acts / sizeof *acts; i++)
        for (u32 m = acts[i][0]; m < acts[i][1]; m += 4) s_nx_run[m / 4] = NX_RUN_ACTS;
    for (u32 m = 0x0B80; m < 0x0C00; m += 4) s_nx_run[m / 4] = NX_RUN_PROGRAM;
    for (u32 m = 0x1F00; m < 0x1F80; m += 4) s_nx_run[m / 4] = NX_RUN_CONSTANTS;
    /* These two ranges lie inside the second one, and only keep their value. */
    for (u32 m = 0x1600; m < 0x1800; m += 4) s_nx_run[m / 4] = NX_RUN_STORE;
}
static inline u32 nx_run_word(const u8* p) { u32 w; memcpy(&w, p, 4); return __builtin_bswap32(w); }
/* 0: not taken, nothing done. general(): one command the ordinary way. */
static int nx_dispatch_run(rsx_dispatch* rsx, u32 method, const u8* words, u32 count, void (*general)(u32 method, u32 arg))
{
    static int ready;
    if (!ready) { nx_run_init(); ready = getenv("RSX_CONST_LOG") ? -1 : 1; }
    if (ready < 0 || method + count * 4u > 0x2000u) return 0;
    if (s_nx_const_unknown) { s_nx_const_unknown = 0; s_nx_const_changed = ~0u; }
    u32 idx = method >> 2;
    for (u32 i = 0; i < count;) {
        const u32 kind = s_nx_run[idx];
        if (kind == NX_RUN_STORE) {
            rsx->seen[idx]++;
            rsx->regs[idx] = nx_run_word(words + i * 4u);
            i++; idx++;
        } else if (kind == NX_RUN_ACTS) {
            general(idx << 2, nx_run_word(words + i * 4u));
            i++; idx++;
        } else if (kind == NX_RUN_PROGRAM) {        /* the pointer moves on after every four words */
            u32* const load = &rsx->regs[0x1E9C / 4];
            u32 lane = idx & 3u, n = 0x0C00u / 4 - idx;
            if (n > count - i) n = count - i;
            for (; n >= 4 && !lane && (u64)*load * 4u + 4u <= RSX_DSP_VP_WORDS; n -= 4, i += 4, idx += 4) {
                const uint32x4_t v = vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(words + i * 4u)));
                vst1q_u32(&rsx->seen[idx], vaddq_u32(vld1q_u32(&rsx->seen[idx]), vdupq_n_u32(1)));
                vst1q_u32(&rsx->regs[idx], v);
                vst1q_u32(&rsx->vp[*load * 4u], v);
                (*load)++;
            }
            for (; n; n--, i++, idx++) {
                const u32 arg = nx_run_word(words + i * 4u), pos = *load * 4u + lane;
                rsx->seen[idx]++;
                rsx->regs[idx] = arg;
                if (pos < RSX_DSP_VP_WORDS) rsx->vp[pos] = arg;
                if (lane == 3u) { (*load)++; lane = 0; } else lane++;
            }
        } else {
            u32 word = idx - 0x1F00u / 4;
            u32 n = 32u - word;
            if (n > count - i) n = count - i;
            const u32 slot0 = rsx->regs[0x1EFC / 4];
            for (; n >= 4 && !(word & 3) && slot0 + (word >> 2) < RSX_DSP_NUM_CONSTANTS; n -= 4, i += 4, idx += 4, word += 4) {
                const uint32x4_t v = vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(words + i * 4u)));
                vst1q_u32(&rsx->seen[idx], vaddq_u32(vld1q_u32(&rsx->seen[idx]), vdupq_n_u32(1)));
                vst1q_u32(&rsx->regs[idx], v);
                vst1q_u32(rsx->constants[slot0 + (word >> 2)], v);
                nx_constants_touch(slot0 + (word >> 2));
            }
            for (; n; n--, i++, idx++, word++) {
                const u32 arg = nx_run_word(words + i * 4u), slot = slot0 + (word >> 2);
                rsx->seen[idx]++;
                rsx->regs[idx] = arg;
                if (slot < RSX_DSP_NUM_CONSTANTS) { rsx->constants[slot][word & 3u] = arg; nx_constants_touch(slot); }
            }
        }
    }
    return 1;
}
/* A stretch of the command buffer without leaving for each command: a busy scene has 70 thousand
 * of them in a frame, and nearly all store one number. `at` + offset is the command at that
 * offset. Stops in front of anything the walker of cellGcmSys.c has to see itself: jumps, calls,
 * other subchannels, flips, and the methods it answers (gcm_run_needs_3d_side_effect). */
static u8 s_nx_walk[0x2000 / 4];        /* 1: only stores, 2: may be run here, 0: not */
static int nx_walk_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("NX_WALK");
        on = (e ? atoi(e) : 1) && !getenv("RSX_CONST_LOG");
        nx_run_init();
        for (u32 m = 0x1BC; m < 0x2000; m += 4)
            if (m >= 0x1E9C || (m >= 0x1804 && m <= 0x1D68) || m <= 0x17C4) s_nx_walk[m / 4] = s_nx_run[m / 4] == NX_RUN_STORE ? 1 : 2;
    }
    return on;
}
static u32 nx_walk(rsx_dispatch* rsx, const u8* at, u32 off, u32 lim, int* budget, void (*general)(u32 method, u32 arg))
{
    int left = *budget;
    while (off < lim && left > 0) {
        const u32 h = nx_run_word(at + off), n = (h >> 18) & 0x7FFu, m0 = h & 0x1FFCu, idx = m0 >> 2, end = off + 4u + n * 4u;
        if ((h & 0xE003E003u) || !n || end > lim) break;
        const u32 kind = s_nx_walk[idx];
        if (n == 1u && kind == 1u) {
            rsx->seen[idx]++;
            rsx->regs[idx] = nx_run_word(at + off + 4u);
        } else {
            const u32 m1 = m0 + (n - 1u) * 4u;
            if (!kind || m1 > 0x1FFCu || !(m0 >= 0x1E9Cu || (m0 >= 0x1804u && m1 <= 0x1D68u) || m1 <= 0x17C4u)) break;
            __builtin_prefetch(at + end + 128);
            if (!nx_dispatch_run(rsx, m0, at + off + 4u, n, general)) break;
        }
        off = end;
        left--;
    }
    *budget = left;
    return off;
}
