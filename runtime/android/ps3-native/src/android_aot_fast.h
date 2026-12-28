/* Force-included (-include) into every lifted PPU file on Android; see
 * cmake/android_aot_fast.py. The lifted code itself is not changed: this
 * replaces the primitives it is written in with ones that have the same
 * behaviour and take far fewer bytes where they are used.
 *
 * Why size: one game step runs through several hundred KB of lifted code, and
 * on an in-order Cortex-A53 its thread took an instruction cache miss every 16
 * instructions (one per line) and stalled on memory about 85% of the time. The
 * inline checks of each guest load, store and scheduler checkpoint were most
 * of those bytes. They are now one shared copy that stays in the cache
 * (android_aot_fast.cpp), called with preserve_all: a call clobbers only x0-x8,
 * x16-x18 and v0-v7, so the code around it keeps its registers. */
#pragma once
/* Everything here is linked into libmain.so: hidden lets the lifted code address
 * the runtime's globals directly instead of through the GOT. */
#pragma GCC visibility push(hidden)
#include "ppu_recomp.h"
#if !defined(__ANDROID__) || !defined(__cplusplus) || !defined(PS3_NATIVE_STRICT)
#error "android_aot_fast.h is for the Android AOT build"
#endif

#define PPU_FX_HOT  __attribute__((preserve_all, noinline))
#define PPU_FX_COLD __attribute__((preserve_all, noinline, cold))
extern "C" {
/* native_scheduler.cpp: one byte per guest thread, each on its own cache line. */
extern unsigned char ppu_scheduler_preempt[64][64];
/* ppu_loader.cpp */
extern ppu_aot_frame* ppu_aot_frames[64];
extern int ppu_aot_trace_state;                 /* 0: tracing decided off */
ppu_aot_frame** ppu_aot_frame_slot(uint64_t tid);
void guest_process_execution_enter(void);
void guest_process_execution_leave(void);
void ppu_aot_frame_lifetime_error(void);
/* android_aot_fast.cpp */
PPU_FX_HOT void ppu_fx_schedule(uint64_t thread);
PPU_FX_HOT uint8_t  ppu_fx_ld8(uint64_t a);
PPU_FX_HOT uint16_t ppu_fx_ld16(uint64_t a);
PPU_FX_HOT uint32_t ppu_fx_ld32(uint64_t a);
PPU_FX_HOT uint64_t ppu_fx_ld64(uint64_t a);
PPU_FX_HOT void ppu_fx_st8(uint64_t a, uint8_t v);
PPU_FX_HOT void ppu_fx_st16(uint64_t a, uint16_t v);
PPU_FX_HOT void ppu_fx_st32(uint64_t a, uint32_t v);
PPU_FX_HOT void ppu_fx_st64(uint64_t a, uint64_t v);
/* The host address of n guest bytes when all of them take the short path of a load
 * (rd) or of loads and stores (wr), else null. */
PPU_FX_HOT uint8_t* ppu_fx_rd(uint64_t a, uint32_t n);
PPU_FX_HOT uint8_t* ppu_fx_wr(uint64_t a, uint32_t n);
}

#undef PPU_SCHEDULE
#define PPU_SCHEDULE(ctx) ppu_fx_schedule((ctx)->thread_id)

/* The start has the layout of ppu_aot_frame, so the runtime walks these as its
 * own. For up to 64 resume points the stacks array is not cleared on entry: count
 * has its top bit set and `noted` says which slots hold a value. */
#define PPU_FX_STACKS_LAZY 0x80000000u
struct ppu_aot_fast_frame {
    ppu_aot_frame* previous;
    ppu_context* context;
    uint64_t thread;
    const uint32_t* pcs;
    uint64_t* stacks;
    unsigned count;
    uint64_t noted;
    ppu_aot_frame* base() { return reinterpret_cast<ppu_aot_frame*>(this); }
    __attribute__((noinline)) ppu_aot_fast_frame(ppu_context*, const uint32_t*, uint64_t*, unsigned) noexcept;
    __attribute__((noinline)) ~ppu_aot_fast_frame();
    /* Before a call: record the stack for slot and set LR to its return address. */
    __attribute__((noinline)) void enter(unsigned slot) noexcept;
    /* After it: run a pending tail call, then check where the guest returned to. */
    __attribute__((noinline)) void leave(unsigned slot);
    bool accepts(const ppu_aot_transfer& t) const {
        return reinterpret_cast<const ppu_aot_frame*>(this)->accepts(t);
    }
    ppu_aot_fast_frame(const ppu_aot_fast_frame&) = delete;
    ppu_aot_fast_frame& operator=(const ppu_aot_fast_frame&) = delete;
};
static_assert(__builtin_offsetof(ppu_aot_fast_frame, noted) == sizeof(ppu_aot_frame) &&
              __builtin_offsetof(ppu_aot_fast_frame, count) == __builtin_offsetof(ppu_aot_frame, count));

/* Written by cmake/android_aot_fast.py in place of the lifter's text. */
extern "C" void ppu_fx_tail(void (*fn)(void*));
#define PPU_FX_CALL(k, ...) _aot.enter(k); __VA_ARGS__; _aot.leave(k)
/* Not known to the optimizer: it would merge the test for 0 into the switch and
 * send every normal entry through the comparisons for all resume points. */
static inline __attribute__((always_inline)) uint32_t ppu_fx_resume(uint32_t pc)
{
    __asm__("" : "+r"(pc));
    return pc;
}

struct ppu_mm_fx {};                            /* the shared copy holds the snapshot */
static inline ppu_mm_fx ppu_mm_take_fx(void) { return {}; }
#define PPU_FX_ACCESS(W, T) \
static inline __attribute__((always_inline)) T vm_read##W##_fx(const ppu_mm_fx*, uint64_t a) { return ppu_fx_ld##W(a); } \
static inline __attribute__((always_inline)) void vm_write##W##_fx(const ppu_mm_fx*, uint64_t a, T v) { ppu_fx_st##W(a, v); }
PPU_FX_ACCESS(8, uint8_t)
PPU_FX_ACCESS(16, uint16_t)
PPU_FX_ACCESS(32, uint32_t)
PPU_FX_ACCESS(64, uint64_t)
#undef PPU_FX_ACCESS
/* Accesses that android_aot_mem.py grouped: g is what ppu_fx_rd/wr returned for the
 * run, d this access's place in it, a its guest address for the full path. */
#define PPU_FX_GROUPED(W, T, SWAP) \
static inline __attribute__((always_inline)) T ppu_fx_gld##W(const uint8_t* g, uint32_t d, uint64_t a) \
{ \
    typedef volatile T __attribute__((aligned(1))) raw_t; \
    return __builtin_expect(g != nullptr, 1) ? (T)SWAP(*(const raw_t*)(g + d)) : ppu_fx_ld##W(a); \
} \
static inline __attribute__((always_inline)) void ppu_fx_gst##W(uint8_t* g, uint32_t d, uint64_t a, T v) \
{ \
    typedef volatile T __attribute__((aligned(1))) raw_t; \
    if (__builtin_expect(g != nullptr, 1)) *(raw_t*)(g + d) = (T)SWAP(v); else ppu_fx_st##W(a, v); \
}
PPU_FX_GROUPED(8, uint8_t, )
PPU_FX_GROUPED(16, uint16_t, __builtin_bswap16)
PPU_FX_GROUPED(32, uint32_t, __builtin_bswap32)
PPU_FX_GROUPED(64, uint64_t, __builtin_bswap64)
#undef PPU_FX_GROUPED
#pragma GCC visibility pop

/* Condition register fields as locals _cr0.._cr7 (shift / 4); the statements are
 * generated by cmake/android_aot_cr.py. PPU_CR_VERIFY keeps the original ones as
 * well, runs on their result and reports every test that would have differed. */
#ifndef PPU_CR_VERIFY
#define PPU_CR_ORIG(...)
#define PPU_CR_BIT(n, b)       ((_cr##n >> (b)) & 1u)
#define PPU_CR_FIELD(n)        (_cr##n)
#define PPU_CR_LOAD(n)         ((ctx->cr >> (4 * (n))) & 15u)
#define PPU_CR_STORE(mask, v)  (ctx->cr = (ctx->cr & ~(mask)) | (v))
#else
extern "C" uint32_t* ppu_fx_cr_shadow(const void* ctx);
extern "C" uint32_t ppu_fx_cr_check(uint32_t local, uint32_t original, const char* function, int line);
#define PPU_CR_ORIG(...)       __VA_ARGS__
#define PPU_CR_BIT(n, b)       ppu_fx_cr_check((_cr##n >> (b)) & 1u, (ctx->cr >> (4 * (n) + (b))) & 1u, __func__, __LINE__)
#define PPU_CR_FIELD(n)        ppu_fx_cr_check(_cr##n, (ctx->cr >> (4 * (n))) & 15u, __func__, __LINE__)
#define PPU_CR_LOAD(n)         ((*ppu_fx_cr_shadow(ctx) >> (4 * (n))) & 15u)
#define PPU_CR_STORE(mask, v)  do { uint32_t* _s = ppu_fx_cr_shadow(ctx); *_s = (*_s & ~(mask)) | (v); } while (0)
#endif

/* The names the lifted files use from here on. */
#define ppu_aot_frame ppu_aot_fast_frame
#define ppu_mm        ppu_mm_fx
#define ppu_mm_take   ppu_mm_take_fx
#define vm_read8_mm   vm_read8_fx
#define vm_read16_mm  vm_read16_fx
#define vm_read32_mm  vm_read32_fx
#define vm_read64_mm  vm_read64_fx
#define vm_write8_mm  vm_write8_fx
#define vm_write16_mm vm_write16_fx
#define vm_write32_mm vm_write32_fx
#define vm_write64_mm vm_write64_fx
