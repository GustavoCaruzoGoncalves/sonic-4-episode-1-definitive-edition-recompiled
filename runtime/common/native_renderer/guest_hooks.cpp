/* guest_hooks.cpp -- the functions of the game's graphics library that tell the RSX what a mesh looks like.
 * With the native list on they do not run: nr_list.c writes down what they were asked. README.md */
#include "ppu_recomp.h"
#include "../abilities/guest_run.h"
#include "nr_list.h"

extern "C" void ps3_indirect_call(ppu_context* ctx);
#define R(n) ((uint32_t)ctx->gpr[n])
static int g_nest;                                      /* inside an original: its own calls are part of it */

static bool make_room(ppu_context* ctx)                 /* the game's own "queue is full" callback, as its functions call it */
{
    for (int i = 0; i < 2 && !nr_list_room(); i++) {
        static ppu_context keep;                        /* one thread only, see nr_list_active */
        keep = *ctx;
        const uint32_t queue = vm_read32(0x00460418u), callback = vm_read32(queue + 0xC);
        ctx->gpr[1] -= 0x200; ctx->gpr[3] = queue; ctx->gpr[4] = 2;
        ctx->ctr = vm_read32(callback); ctx->gpr[2] = vm_read32(callback + 4);
        g_nest++;
        finish(ps3_indirect_call, ctx);
        g_nest--;
        *ctx = keep;
    }
    return nr_list_room();
}

static void run(ppu_context* ctx, guest_fn original, int what)
{
    if (nr_on < 7 || g_nest || !nr_list_active() || !(nr_on == 8 ? make_room(ctx) : nr_list_room() != 0)) { original(ctx); return; }
    if (nr_list_take(what, R(3), R(4), R(5), R(6), R(7))) {
        if (nr_on != 8) {
            nr_list_mark(NR_M_PLAY);
            if (nr_has_98) { ctx->gpr[3] = nr_arg_98; func_00152A98(ctx); }
            return;
        }
        nr_list_mark(NR_M_COVER);                       /* test: the original writes everything, and both states are compared */
        nr_list_check_begin();
        g_nest++;
        finish(original, ctx);
        nr_list_check_end();
        if (!make_room(ctx)) __builtin_trap();
        g_nest--;
        nr_list_mark(NR_M_PLAY);
    } else if (nr_list_learning) {                      /* first time of this material: see what the original writes */
        g_nest++;
        finish(original, ctx);
        g_nest--;
        nr_list_learned();
    } else {
        original(ctx);
    }
}

SONIC4_UW_HOOK(00152A98)
{
    if (nr_list_learning) { nr_has_98 = 1; nr_arg_98 = R(3); }
    original(ctx);
}

SONIC4_UW_HOOK(00186F0C) { run(ctx, original, NL_MATRIX); }
SONIC4_UW_HOOK(00185E94) { run(ctx, original, NL_VECTORS); }
SONIC4_UW_HOOK(00185CA8) { run(ctx, original, NL_VECTORS1); }
SONIC4_UW_HOOK(00186730) { run(ctx, original, NL_VP); }
SONIC4_UW_HOOK(0017A0DC) { run(ctx, original, NL_FP); }
SONIC4_UW_HOOK(001FD808) { run(ctx, original, NL_FPADDR); }
SONIC4_UW_HOOK(0017A648) { run(ctx, original, NL_PIXEL); }
SONIC4_UW_HOOK(00180384) { run(ctx, original, NL_TEXTURE); }
SONIC4_UW_HOOK(0017F884) { run(ctx, original, NL_SAMPLER); }
SONIC4_UW_HOOK(00175B20) { run(ctx, original, NL_ARRAYS); }
SONIC4_UW_HOOK(00155F68) { run(ctx, original, NL_STATE); }
SONIC4_UW_HOOK(00156ACC) { run(ctx, original, NL_OBJECT); }
SONIC4_UW_HOOK(00172A68) { run(ctx, original, NL_DRAW); }
