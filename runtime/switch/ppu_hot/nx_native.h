/* What the output of emit.py is written in, besides android_aot_fast.h. */
#pragma once
/* before the change of visibility: nx_leaves.h needs them */
#include <cmath>
#include <cstring>
#if defined(__aarch64__)
#include <arm_neon.h>
#else
#include <immintrin.h>
#endif
#pragma GCC visibility push(hidden)
#define nx_vb vm_base                                    /* final before guest code runs */
extern "C" void ps3_indirect_call(ppu_context* ctx);
void nx_icall(ppu_context* ctx, uint32_t lr);            /* call through ctr */
void nx_compat(ppu_context* ctx, uint32_t lr, void (*fn)(ppu_context*));
void nx_drain(ppu_context* ctx);
void nx_outermost(ppu_context* ctx, void (*fn)(ppu_context*));
#define NX_ADAPTER __attribute__((cold, noinline))
#define NX_OUTERMOST(ctx, fn) do { const uint64_t _t = (ctx)->thread_id; \
    if (__builtin_expect(_t - 1u < 63u && !ppu_aot_frames[_t], 0)) { nx_outermost(ctx, fn); return; } } while (0)
/* The guest's stack: private to its thread, never below the first 64 KiB, never a register
 * window and never a line the SPU holds a reservation on (NX_STACK_CHECK tests all of that). */
#ifdef NX_STACK_CHECK
void nx_stack_check(uint32_t ea, uint32_t n, int store);
#else
#define nx_stack_check(ea, n, store) ((void)0)
#endif
#define NX_STACK(W, T, SWAP) \
typedef volatile T __attribute__((aligned(1), may_alias)) nx_u##W; \
static inline __attribute__((always_inline)) T nx_sld##W(const uint8_t* vb, uint64_t a) { nx_stack_check((uint32_t)a, W / 8, 0); return SWAP(*(const nx_u##W*)(vb + (uint32_t)a)); } \
static inline __attribute__((always_inline)) void nx_sst##W(uint8_t* vb, uint64_t a, T v) { nx_stack_check((uint32_t)a, W / 8, 1); *(nx_u##W*)(vb + (uint32_t)a) = SWAP(v); }
NX_STACK(8, uint8_t, )
NX_STACK(16, uint16_t, __builtin_bswap16)
NX_STACK(32, uint32_t, __builtin_bswap32)
NX_STACK(64, uint64_t, __builtin_bswap64)
#ifdef NX_DIRECT
/* Guest loads without a test and without a call. Every platform backs or reserves the whole
 * 4 GiB window, so an address outside the usual range reads what the long way returns: 0.
 * emit.py leaves the 32-bit loads that can be libgcm's ref word (displacement 8) as they were.
 * nx_vb_final is vm_base (a linker alias) seen as a constant: it is set before guest code runs. */
extern "C" uint8_t* const nx_vb_final;
#ifdef NX_DIRECT_CHECK
void nx_direct_check(uint32_t ea, uint32_t n);
#else
#define nx_direct_check(ea, n) ((void)0)
#endif
#define NX_DIRECT_LD(W, T, SWAP) \
static inline __attribute__((always_inline)) T nx_dld##W(uint64_t a) { nx_direct_check((uint32_t)a, W / 8); return (T)SWAP(*(const nx_u##W*)(nx_vb_final + (uint32_t)a)); }
NX_DIRECT_LD(8, uint8_t, )
NX_DIRECT_LD(16, uint16_t, __builtin_bswap16)
NX_DIRECT_LD(32, uint32_t, __builtin_bswap32)
NX_DIRECT_LD(64, uint64_t, __builtin_bswap64)
#undef vm_read8_mm
#undef vm_read16_mm
#undef vm_read32_mm
#undef vm_read64_mm
#define vm_read8_mm(m, a)  ((void)(m), nx_dld8(a))
#define vm_read16_mm(m, a) ((void)(m), nx_dld16(a))
#define vm_read32_mm(m, a) ((void)(m), nx_dld32(a))
#define vm_read64_mm(m, a) ((void)(m), nx_dld64(a))
#define nx_ref32(a)        ppu_fx_ld32(a)
#define nx_gld8(g, d, a)   nx_dld8(a)
#define nx_gld16(g, d, a)  nx_dld16(a)
#define nx_gld32(g, d, a)  nx_dld32(a)
#define nx_gld64(g, d, a)  nx_dld64(a)
#define nx_rd(a, n)        ((uint8_t*)nullptr)
#ifdef NX_ONE_TEST
/* Guest stores with one test. The map of lines an SPU has reserved is only ever added to, so
 * nx_native.cpp marks there, once, everything else that must go the long way: the first 64 KiB,
 * the raw SPU windows and libgcm's put word. */
extern "C" const unsigned char* const nx_coh_final;      /* g_spu_coh_bits, likewise */
static inline __attribute__((always_inline)) bool nx_plain(uint32_t ea) { return __builtin_expect(!((nx_coh_final[ea >> 10] >> ((ea >> 7) & 7u)) & 1u), 1); }
#define NX_ONE_ST(W, T, SWAP) \
PPU_FX_HOT void nx_ost_far##W(uint64_t a, T v); \
static inline __attribute__((always_inline)) void nx_ost##W(uint64_t a, T v) \
{ \
    if (nx_plain((uint32_t)a)) *(nx_u##W*)(nx_vb_final + (uint32_t)a) = (T)SWAP(v); else ppu_fx_st##W(a, v); \
}
NX_ONE_ST(8, uint8_t, )
NX_ONE_ST(16, uint16_t, __builtin_bswap16)
NX_ONE_ST(32, uint32_t, __builtin_bswap32)
NX_ONE_ST(64, uint64_t, __builtin_bswap64)
PPU_FX_HOT uint8_t* nx_wr(uint64_t a, uint32_t n);
#undef vm_write8_mm
#undef vm_write16_mm
#undef vm_write32_mm
#undef vm_write64_mm
#if NX_ONE_TEST == 2
#define NX_ST(W) nx_ost##W
#else
#define NX_ST(W) nx_ost_far##W
#endif
#define vm_write8_mm(m, a, v)  ((void)(m), NX_ST(8)(a, v))
#define vm_write16_mm(m, a, v) ((void)(m), NX_ST(16)(a, v))
#define vm_write32_mm(m, a, v) ((void)(m), NX_ST(32)(a, v))
#define vm_write64_mm(m, a, v) ((void)(m), NX_ST(64)(a, v))
#else
#define nx_wr(a, n) ppu_fx_wr(a, n)
#endif
#endif
/* The checkpoint's one load in the loop itself; the call only when the scheduler asks for it. */
#define NX_SCHEDULE_HERE(ctx) do { const uint64_t _t = (ctx)->thread_id - 1u; \
    if (__builtin_expect(_t >= 64u || __atomic_load_n(&ppu_scheduler_preempt[_t][0], __ATOMIC_RELAXED), 0)) ppu_fx_schedule(_t + 1u); } while (0)
#include "nx_leaves.h"
#include "nx_native_functions.h"
#pragma GCC visibility pop
