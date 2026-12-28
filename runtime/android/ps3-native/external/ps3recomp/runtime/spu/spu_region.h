/* Whole-routine execution of lifted SPU code; the C comes from
 * android_aot_spu.py, which also explains what a region is.
 *
 * A region may stand in for its blocks only while nothing asks for the work
 * the blocks do one by one. spu_region_ready() decides that on entry and
 * SPU_REGION_STALE() again after everything that could change it. Like
 * spu_code_enter(), the byte comparison is done once per residency
 * generation; the difference is that a region compares all of its blocks
 * before the first one runs, not each block on its first entry. */
#ifndef SPU_REGION_H
#define SPU_REGION_H

#include "spu_context.h"
#include "spu_helpers.h"

#ifndef SPU_DIRECT_TAILCALLS
#error "SPU regions need musttail"
#endif

/* spu_drain.c: 0 off or not decided yet, 1 on, 2 on and recording entries. */
extern int g_spu_regions;
void spu_region_capture(const spu_context* ctx, uint32_t entry, uint32_t number);

static SPU_NOINLINE_COLD int spu_region_verify(spu_context* ctx, const spu_overlay_code_segment* const* blocks,
                                               uint32_t count, uint32_t number)
{
    if (!g_spu_regions || !ctx->steps || ctx->int_enable || g_spu_ls_rdiag || g_spu_ls_wdiag || g_spu_stack_reset_count)
        return 0;
    for (uint32_t i = 0; i < count; i++)
        if (memcmp(ctx->ls + blocks[i]->lsa, blocks[i]->bytes, blocks[i]->size)) return 0;
    for (uint32_t i = 0; i < count; i++) spu_code_enter(ctx, blocks[i], 0);
    ctx->region_ok[number & 1023u].blocks = blocks;
    ctx->region_ok[number & 1023u].generation = ctx->verified_generation;
    return 1;
}

static inline int spu_region_ready(spu_context* ctx, const spu_overlay_code_segment* const* blocks,
                                   uint32_t count, uint32_t number, uint32_t entry)
{
    if (__builtin_expect(g_spu_regions != 1 || !ctx->steps || ctx->int_enable || (g_spu_ls_rdiag | g_spu_ls_wdiag) ||
                         g_spu_stack_reset_count || ctx->region_ok[number & 1023u].blocks != blocks ||
                         ctx->region_ok[number & 1023u].generation != ctx->verified_generation, 0)) {
        if (!spu_region_verify(ctx, blocks, count, number)) return 0;
        if (g_spu_regions == 2) spu_region_capture(ctx, entry, number);
    }
    return 1;
}

#define SPU_REGION_WATCH() (ctx->code_watch_hi ? ctx->code_watch_hi : SPU_LS_SIZE)
#define SPU_REGION_ENTER(NUMBER, COUNT, ENTRY, BLOCK) \
    if (!spu_region_ready(ctx, region_##NUMBER, COUNT, NUMBER, ENTRY)) __attribute__((musttail)) return BLOCK(ctx); \
    uint8_t* const _ls = ctx->ls; \
    const uint32_t _generation = ctx->verified_generation; \
    uint32_t _watch = SPU_REGION_WATCH(); \
    (void)_ls; (void)_generation; (void)_watch

/* A loop may be waiting for another thread to write local store. */
#define SPU_REGION_BARRIER() __asm__ volatile("" ::: "memory")
#define SPU_REGION_STALE() \
    __builtin_expect(ctx->verified_generation != _generation || ctx->int_enable, 0)

/* Before a statement that works on the context: what the block entry leaves there.
 * If the block's own code was changed it is still the active one, and stays unclean. */
#define SPU_REGION_AT(PC, SEGMENT) do { \
        ctx->pc = (PC); \
        if (ctx->active_code != (SEGMENT)) spu_code_enter(ctx, (SEGMENT), 0); \
    } while (0)
#define SPU_REGION_AFTER() (_watch = SPU_REGION_WATCH())

/* The lifter's direct call. spu_drain_call() has nothing to do when the callee
 * came back to the return address with no transfer pending. */
#define SPU_REGION_CALL(LINK, RETURN, PC, SEGMENT, FN) do { \
        const int32_t _image = (int32_t)ctx->image_id; \
        const uint32_t _drain = ctx->drain_ret_pc; \
        ctx->pc = (PC); \
        ctx->gpr[LINK] = spu_link(RETURN); \
        ctx->drain_ret_pc = (RETURN); \
        ctx->host_depth++; \
        FN(ctx); \
        if (__builtin_expect(g_spu_trampoline_fn || (ctx->pc & SPU_LS_MASK) != (RETURN) || \
                             ctx->host_depth >= g_spu_depth_guard_limit / 2, 0)) \
            spu_drain_call(ctx, (RETURN)); \
        ctx->host_depth--; \
        ctx->drain_ret_pc = _drain; \
        spu_img_restore(ctx, _image); \
        if (SPU_REGION_STALE()) spu_code_enter(ctx, (SEGMENT), 0); \
        SPU_REGION_AFTER(); \
    } while (0)

/* spu_ls_read128 and spu_ls_write128 without the diagnostics, which are off here. */
#if defined(__ARM_NEON)
#define spu_region_read128(ctx, LSA) spu_region_load(_ls + ((LSA) & (SPU_LS_MASK & ~0xFu)))
static inline u128 spu_region_load(const uint8_t* p)
{
    u128 v;
    vst1q_u8(v._u8, vrev32q_u8(vld1q_u8(p)));
    return v;
}
static inline void spu_region_store(uint8_t* p, u128 v) { vst1q_u8(p, vrev32q_u8(vld1q_u8(v._u8))); }
#else
#define spu_region_read128(ctx, LSA) spu_ls_read128(ctx, LSA)
static inline void spu_region_store(uint8_t* p, u128 v)
{
    for (int i = 0; i < 4; i++) { const uint32_t w = __builtin_bswap32(v._u32[i]); memcpy(p + i * 4, &w, 4); }
}
#endif
#define spu_region_write128(ctx, SEGMENT, LSA, VALUE) do { \
        const uint32_t _a = (LSA) & (SPU_LS_MASK & ~0xFu); \
        spu_region_store(_ls + _a, (VALUE)); \
        if (__builtin_expect(_a < _watch, 0)) { \
            if (ctx->active_code != (SEGMENT)) spu_code_enter(ctx, (SEGMENT), 0); \
            spu_code_write_check(ctx, _a, 16); \
            SPU_REGION_AFTER(); \
        } \
    } while (0)

#endif
