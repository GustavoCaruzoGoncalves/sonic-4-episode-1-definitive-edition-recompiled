/* guest_run.h -- running a function of the game from a hook. Include after ppu_recomp.h. */
#ifndef SONIC4_ABILITY_GUEST_RUN_H
#define SONIC4_ABILITY_GUEST_RUN_H

typedef void (*guest_fn)(ppu_context*);
#define SONIC4_UW_HOOK(address) \
    extern "C" void sonic4_uw_##address(ppu_context* ctx, guest_fn original)

extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);

/* A lifted function may leave its last jump, to another function, for whoever
 * called it to make; the lifted callers do so after every call. */
static inline void finish(guest_fn fn, ppu_context* ctx)
{
    fn(ctx);
    while (g_trampoline_fn) {
        void (*const next)(void*) = g_trampoline_fn;
        g_trampoline_fn = 0;
        next(ctx);
    }
}

/* Calls with arguments, from a frame of their own below the hooked function's. */
class guest_call {
public:
    explicit guest_call(ppu_context* c) : ctx(c), sp(c->gpr[1]), lr(c->lr), r3(c->gpr[3])
    {
        ctx->gpr[1] = sp - 0x100;
        vm_write64((uint32_t)ctx->gpr[1], sp);
    }
    ~guest_call() { ctx->gpr[1] = sp; ctx->lr = lr; ctx->gpr[3] = r3; }
    template <class... T> uint32_t operator()(guest_fn fn, T... args)
    {
        const uint64_t values[] = { (uint64_t)args..., 0 };
        for (unsigned i = 0; i < sizeof...(args); i++) ctx->gpr[3 + i] = values[i];
        finish(fn, ctx);
        return (uint32_t)ctx->gpr[3];
    }
    uint32_t with(guest_fn fn, uint32_t r3_value, double f1, double f2 = 0, double f3 = 0)
    {
        ctx->fpr[1] = f1; ctx->fpr[2] = f2; ctx->fpr[3] = f3;
        return (*this)(fn, r3_value);
    }
    ppu_context* const ctx;
private:
    const uint64_t sp, lr, r3;
};

static inline void write_float(uint32_t at, float f)
{
    uint32_t bits;
    memcpy(&bits, &f, 4);
    vm_write32(at, bits);
}

#endif
