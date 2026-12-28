/* What spu_lanes.py puts in the place of a scalar store and a scalar load.
 * Local store is big-endian; a register holds its words in host order. */
#pragma once
#include "spu_context.h"
#include "spu_helpers.h"
#include "spu_region.h"

static inline __attribute__((always_inline)) void nx_put_bytes(uint8_t* p, uint32_t size, u128 v)
{
    const uint32_t w = v._u32[0];
    if (size == 1) *p = (uint8_t)w;
    else if (size == 2) { const uint16_t h = __builtin_bswap16((uint16_t)w); memcpy(p, &h, 2); }
    else {
        const uint32_t a = __builtin_bswap32(w);
        memcpy(p, &a, 4);
        if (size == 8) { const uint32_t b = __builtin_bswap32(v._u32[1]); memcpy(p + 4, &b, 4); }
    }
}
/* c?d + shufb + stqd: SIZE bytes of the preferred slot at the place AT names in the quadword at LSA. */
#define nx_region_put(SIZE, ctx, SEGMENT, LSA, AT, VALUE) do { \
        const uint32_t _a = (LSA) & (SPU_LS_MASK & ~0xFu); \
        nx_put_bytes(_ls + _a + ((AT) & (16u - (SIZE))), (SIZE), (VALUE)); \
        if (__builtin_expect(_a < _watch, 0)) { \
            if (ctx->active_code != (SEGMENT)) spu_code_enter(ctx, (SEGMENT), 0); \
            spu_code_write_check(ctx, _a, 16); \
            SPU_REGION_AFTER(); \
        } \
    } while (0)
/* lqd + rotqby where only word 0 is read afterwards. */
#define nx_region_word(LSA, BY) nx_get_word(_ls + ((LSA) & (SPU_LS_MASK & ~0xFu)), (BY) & 15u)
static inline __attribute__((always_inline)) u128 nx_get_word(const uint8_t* p, uint32_t by)
{
    u128 v;
    uint32_t w;
    if (__builtin_expect(by <= 12, 1)) {
#if defined(__ARM_NEON)
        vst1q_u8(v._u8, vrev32q_u8(vreinterpretq_u8_u32(vld1q_dup_u32((const uint32_t*)(const void*)(p + by)))));
        return v;
#else
        memcpy(&w, p + by, 4);
        w = __builtin_bswap32(w);
#endif
    } else w = (uint32_t)p[by] << 24 | (uint32_t)p[(by + 1) & 15] << 16 | (uint32_t)p[(by + 2) & 15] << 8 | p[(by + 3) & 15];
    for (int i = 0; i < 4; i++) v._u32[i] = w;
    return v;
}
