/* The few functions behind nx_native.h. */
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include "nx_native.h"
#undef ppu_mm
#undef ppu_mm_take
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
extern "C" void ps3_native_stop(void);

void nx_drain(ppu_context* ctx)
{
    while (__builtin_expect(g_trampoline_fn != nullptr, 0)) {
        void (*fn)(void*) = g_trampoline_fn;
        g_trampoline_fn = nullptr;
        fn(ctx);
    }
}
/* Around everything that keeps the old contract, that contract is still tested. */
static void back(ppu_context* ctx, uint64_t lr, uint64_t sp, uint64_t target)
{
    if (__builtin_expect((!lr || ctx->lr == lr) && ctx->gpr[1] == sp, 1)) return;
    fprintf(stderr, "[native-blocked] call of %llx came back to lr=%llx sp=%llx, not %llx %llx\n", (unsigned long long)target,
            (unsigned long long)ctx->lr, (unsigned long long)ctx->gpr[1], (unsigned long long)lr, (unsigned long long)sp);
    fflush(stderr); ps3_native_stop();
}
void nx_icall(ppu_context* ctx, uint32_t lr)
{
    const uint64_t sp = ctx->gpr[1], target = ctx->ctr;
    if (lr) ctx->lr = lr;
    ps3_indirect_call(ctx);
    nx_drain(ctx);
    back(ctx, lr, sp, target);
}
void nx_compat(ppu_context* ctx, uint32_t lr, void (*fn)(ppu_context*))
{
    const uint64_t sp = ctx->gpr[1];
    if (lr) ctx->lr = lr;
    fn(ctx);
    nx_drain(ctx);
    back(ctx, lr, sp, (uint64_t)(uintptr_t)fn);
}
/* The first lifted function on a thread. The runtime counts it and finds its frame. */
void nx_outermost(ppu_context* ctx, void (*fn)(ppu_context*))
{
    static const uint32_t none[1] = {};
    uint64_t stacks[1];
    ppu_aot_fast_frame frame(ctx, none, stacks, 0u | PPU_FX_STACKS_LAZY);
    fn(ctx);
}
#ifdef NX_STACK_CHECK
extern "C" int ps3_native_guest_range_backed(uint32_t, uint32_t);
void nx_stack_check(uint32_t ea, uint32_t n, int store)
{
    static std::atomic<unsigned long> seen{0}, reserved{0}, outside{0};
    const unsigned long k = seen.fetch_add(1, std::memory_order_relaxed) + 1;
    if (ea < 0x10000u || ea >= 0xE0000000u) { if (outside++ < 20) fprintf(stderr, "[stack] outside: %08x\n", ea); }
    const unsigned char* bits = g_spu_coh_bits;
    if (store && bits) for (uint32_t line = ea >> 7; line <= (ea + n - 1) >> 7; line++)
        if ((bits[line >> 3] >> (line & 7)) & 1u) { if (reserved++ < 20) fprintf(stderr, "[stack] store on a reserved line: %08x\n", ea); }
    if (k % 500000000ul == 0) fprintf(stderr, "[stack] %lu accesses, %lu on reserved lines, %lu outside\n", k, reserved.load(), outside.load());
}
#endif
#ifdef NX_DIRECT_CHECK
extern "C" uint32_t ppu_hle_inject_base;
void nx_direct_check(uint32_t ea, uint32_t n)
{
    static unsigned said;
    const uint32_t ref = ppu_hle_inject_base + 0x2008u;
    const char* what = n == 4 && ea == ref ? "ref" : ea < 0x10000u ? "null page" : ea >= 0xE0000000u ? "high" : nullptr;
    if (what && __atomic_fetch_add(&said, 1, __ATOMIC_RELAXED) < 200)
        fprintf(stderr, "[direct] %s 0x%08X size %u value 0x%llX from %p\n", what, ea, n, (unsigned long long)*(const nx_u32*)(vm_base + ea), __builtin_return_address(0));
}
#endif
#ifdef NX_ONE_TEST
#include <cstring>
extern "C" uint32_t ppu_hle_inject_base;
#define NX_FAR(W, T) PPU_FX_HOT void nx_ost_far##W(uint64_t a, T v) { nx_ost##W(a, v); }
NX_FAR(8, uint8_t)
NX_FAR(16, uint16_t)
NX_FAR(32, uint32_t)
NX_FAR(64, uint64_t)
PPU_FX_HOT uint8_t* nx_wr(uint64_t a, uint32_t n)
{
    const uint32_t ea = (uint32_t)a;
    for (uint32_t line = ea >> 7; line <= (ea + n - 1u) >> 7; line++)
        if (__builtin_expect((nx_coh_final[line >> 3] >> (line & 7u)) & 1u, 0)) return nullptr;
    return nx_vb_final + ea;
}
/* Before main, in any link order: reserving a line for nobody publishes the map if the runtime's
 * own constructor has not run yet. The two watches on stores are diagnostics chosen by the
 * environment: with one of them every store goes the long way, as before. */
extern "C" void spu_coh_reserve(struct spu_context* ctx, uint32_t ea);
__attribute__((constructor)) static void mark_special(void)
{
    spu_coh_reserve(nullptr, 0);
    unsigned char* bits = const_cast<unsigned char*>(g_spu_coh_bits);
    const size_t K = 1u << 10;                                  /* guest bytes for each byte of the map */
    const bool all = getenv("PS3_NULL_SWEEP") || getenv("SPU_ATOM_EA");
    memset(bits, 0xFF, all ? 0x100000000ull / K : 0x10000u / K);
    memset(bits + 0xE0000000u / K, 0xFF, 0x20000000u / K);
    const uint32_t put = (ppu_hle_inject_base + 0x2000u) >> 7;
    bits[put >> 3] |= (unsigned char)(1u << (put & 7));
}
#endif
