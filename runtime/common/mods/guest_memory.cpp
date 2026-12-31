/* guest_memory.cpp -- room for the larger textures of mods (docs/MODS.md).
 *
 * The game asks for one heap of 128 MB when it starts and loads everything into it.
 * SONIC4_HEAP_MB, which the launcher sets only when mods are on, makes it larger;
 * without it nothing changes. */
#include "ppu_recomp.h"
#include "../abilities/guest_run.h"

extern "C" void sonic4_script_start(ppu_context* ctx);         /* script.cpp */
extern "C" void sys_memory_add_user_total(uint32_t bytes);    /* runtime/syscalls/sys_memory.c */

#include <cstdio>
#include <cstdlib>

SONIC4_UW_HOOK(00140328)                                    /* r3: size; retries 1 KB less until it fits */
{
    const char* e = getenv("SONIC4_HEAP_MB");
    const uint32_t retail = (uint32_t)ctx->gpr[3], mb = e ? (uint32_t)atoi(e) : 0;
    if (mb > (retail >> 20) && mb <= 512) {
        const uint32_t size = mb << 20;
        sys_memory_add_user_total(size - retail);
        ctx->gpr[3] = size;
        fprintf(stderr, "[mods] game heap: %u MB\n", mb);
    }
    finish(original, ctx);
    sonic4_script_start(ctx);
}
