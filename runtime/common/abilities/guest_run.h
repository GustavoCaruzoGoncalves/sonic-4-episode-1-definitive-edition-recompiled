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

#endif
