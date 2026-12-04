/* spu_lifted_thread.c -- see spu_lifted_thread.h for what this is for. */

#include "spu_lifted_thread.h"
#include "spu_coherency.h"
#include "spu_context.h"
#include "spu_overlay_residency.h"
#include "ps3emu/ps3_tprof.h"   /* PS3_TPROF: in-process thread samples */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern uint8_t* vm_base;
#ifdef PS3_NATIVE_STRICT
static void deployment_fault(void)
{
    extern void ps3_native_stop(void);
    fprintf(stderr, "[native-blocked] invalid SPU deployment descriptor or source\n");
    fflush(stderr); ps3_native_stop();
}
#endif

/* The lifted-code registry, the dispatcher and the per-context MFC engine
 * table, all in spu_channels.c. */
int  spu_have_function(uint32_t addr);
int  spu_image_of_function(uint32_t addr);
void spu_indirect_branch(struct spu_context* ctx);
int  spu_run_with_halt(void (*entry)(struct spu_context*), struct spu_context* ctx);

/* Guest memory is big-endian and this file reads descriptors out of it. lv2 has
 * its own copy of this helper; duplicating four lines is cheaper than exporting
 * one from a translation unit full of syscall handlers. */
static uint32_t rd_be32(uint32_t ea)
{
    if (!vm_base) return 0;
    const uint8_t* p = vm_base + ea;
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

/* Lay a sys_spu_image's segments into a local store.
 *
 *   sys_spu_image   { u32 type; u32 entry_point; sys_spu_segment* segs; s32 nsegs; }
 *   sys_spu_segment { s32 type; u32 ls_start; s32 size; u64 src; }   (0x18 bytes)
 *
 * COPY (type 1) reads from the segment's source EA; FILL (type 2) writes the
 * value in the same field, which the SDK counts as a segment of its own for an
 * ELF's bss tail. INFO (type 4) is metadata and is not loaded.
 *
 * _sys_spu_image_import writes the source EA at both +0x10 and +0x14 (the
 * comment there explains why: readers disagree about whether the field is a u32
 * or the low half of a big-endian u64). Reading +0x10 first and falling back
 * keeps this working for images built by either convention. */
static void spu_deploy_image(spu_context* ctx, uint32_t img_ea)
{
#ifdef PS3_NATIVE_STRICT
    extern int ps3_native_guest_range_backed(uint32_t, uint32_t);
    if (!ps3_native_guest_range_backed(img_ea, 16)) deployment_fault();
    const uint32_t segs = rd_be32(img_ea + 8), count = rd_be32(img_ea + 12);
    if (!count || count > 32 || !ps3_native_guest_range_backed(segs, count * 24)) deployment_fault();
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t segment = segs + i * 24, type = rd_be32(segment), ls = rd_be32(segment + 4),
            size = rd_be32(segment + 8), source = rd_be32(segment + 16);
        if (type == 4) continue;
        if ((type != 1 && type != 2) || ls >= SPU_LS_SIZE || size > SPU_LS_SIZE - ls || (ls & 15) || (size & 15) ||
            (type == 1 && !ps3_native_guest_range_backed(source, size))) deployment_fault();
    }
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t segment = segs + i * 24, type = rd_be32(segment), ls = rd_be32(segment + 4),
            size = rd_be32(segment + 8), source = rd_be32(segment + 16);
        if (type == 1) memcpy(ctx->ls + ls, vm_base + source, size);
        if (type == 2) for (uint32_t byte = 0; byte < size; ++byte)
            ctx->ls[ls + byte] = (uint8_t)(source >> (24 - 8 * (byte & 3)));
    }
#else
    if (!img_ea || !vm_base) return;
    uint32_t segs_ea = rd_be32(img_ea + 0x08);
    int32_t  nsegs   = (int32_t)rd_be32(img_ea + 0x0C);
    if (!segs_ea) return;

    for (int32_t i = 0; i < nsegs; i++) {
        uint32_t s    = segs_ea + (uint32_t)i * 0x18u;
        uint32_t type = rd_be32(s + 0x00);
        uint32_t ls   = rd_be32(s + 0x04) & SPU_LS_MASK;
        uint32_t size = rd_be32(s + 0x08);
        uint32_t src  = rd_be32(s + 0x10);
        if (!src) src = rd_be32(s + 0x14);
        if (size > SPU_LS_SIZE - ls) size = SPU_LS_SIZE - ls;
        if (type == 1) {
            if (src) memcpy(&ctx->ls[ls], vm_base + src, size);
        } else if (type == 2) {
            memset(&ctx->ls[ls], (int)(src & 0xFFu), size);
        }
    }
#endif
}

int spu_lifted_thread_available(uint32_t entry)
{
    return spu_have_function(entry & SPU_LS_MASK);
}

void spu_lifted_thread_setup(spu_context* ctx, const spu_lifted_thread_desc* d)
{
    if (!ctx || !d) return;

    spu_context_init(ctx, d->tid);
    ctx->spu_id       = d->tid;
    ctx->spu_group_id = d->group_id;
    ctx->pc           = d->entry & SPU_LS_MASK;

    /* Start the thread in the image its entry point belongs to, rather than in
     * image 0. Zero is the registry's wildcard, so a context that keeps it will
     * happily resolve a later branch into whatever other image registered that
     * LS address -- SPURS loads its kernel, policy modules and job binaries at
     * overlapping addresses, so that is not a rare collision but the normal
     * case. Asking the registry which image owns the entry point gets the same
     * answer the title's own registration order implies, without the lv2 layer
     * having to know any image ids. */
    { int img = d->image_id > 0 ? d->image_id : spu_image_of_function(ctx->pc);
      ctx->image_id = (img >= 0) ? img : 0; }

    if (d->img_ea) spu_deploy_image(ctx, d->img_ea);

    /* sys_spu_thread_argument is four u64s and lv2 puts each in the preferred
     * doubleword of r3..r6 (RPCS3 sys_spu.cpp: gpr[3+i] = from64(0, arg[i])).
     * Lane 0 is the preferred word here, so the u64 occupies lanes 0 and 1 and
     * the rest of the register is zero, which memset already did. */
    for (int a = 0; a < 4; a++) {
        ctx->gpr[3 + a]._u32[0] = (uint32_t)(d->args[a] >> 32);
        ctx->gpr[3 + a]._u32[1] = (uint32_t)d->args[a];
    }

    /* r1 is deliberately left at 0: an SPU image's own crt sets its stack up,
     * and lv2 does not. The job helpers in spu_lifted_job.h do seed it, because
     * they enter a lifted function directly rather than starting a thread. */
}

void spu_lifted_thread_run(spu_context* ctx, spu_lifted_thread_result* out)
{
    spu_lifted_thread_result r;
    memset(&r, 0, sizeof(r));
    if (!ctx) { if (out) *out = r; return; }

    fprintf(stderr, "[SPU] tid=0x%X group=0x%X RUNNING lifted image entry=0x%05X image=%d "
                    "r3=%08X r4=%08X r5=%08X r6=%08X\n",
            ctx->spu_id, ctx->spu_group_id, ctx->pc, ctx->image_id,
            ctx->gpr[3]._u32[0], ctx->gpr[4]._u32[0], ctx->gpr[5]._u32[0], ctx->gpr[6]._u32[0]);
    fflush(stderr);

    ctx->status = SPU_STATUS_RUNNING;
    ps3_tprof_thread('S', ctx->spu_id);
    /* The dispatcher resolves ctx->pc in ctx->image_id and runs it; the halt
     * landing pad catches an SPU that stops from inside a nested call, and
     * drains the tail-transfer chain when it returns normally. */
    spu_run_with_halt(spu_indirect_branch, ctx);

    /* What the SPU meant by stopping. The SPU-side sys_spu_thread_exit ABI
     * writes the status to SPU_WrOutMbox and then executes stop 0x102; lv2 pops
     * that mailbox value as the thread's exit status. The 14-bit stop code is
     * the selector, not the status (CBEA p97, SPU_Status.StopCode): 0x102
     * THREAD_EXIT carries this thread's status, 0x101 GROUP_EXIT the group's. */
    if (ctx->status == SPU_STATUS_STOPPED_BY_STOP &&
        ctx->stop_code == 0x102u && ctx->ch_out_mbox.count) {
        r.exit_status = (int32_t)ctx->ch_out_mbox.value;
        ctx->ch_out_mbox.count = 0;
    } else if (ctx->status == SPU_STATUS_STOPPED_BY_STOP &&
               ctx->stop_code == 0x101u && ctx->ch_out_mbox.count) {
        r.group_exit   = 1;
        r.group_status = (int32_t)ctx->ch_out_mbox.value;
        ctx->ch_out_mbox.count = 0;
    } else {
        /* Anything else -- a halt from the dispatcher's unresolved-branch
         * unwind, or a stop code outside the exit protocol -- is a fault. The
         * thread still exits with 0, as it does on the fallback path, but the
         * caller is told so it can report or raise an exception event. */
        r.faulted = 1;
    }

    fprintf(stderr, "[SPU] tid=0x%X stopped (status=0x%X pc=0x%05X code=0x%X) "
            "-> status=%d%s%s\n",
            ctx->spu_id, ctx->status, ctx->pc, ctx->stop_code, r.exit_status,
            r.group_exit ? " group-exit" : "", r.faulted ? " FAULT" : "");
    fflush(stderr);

    /* This thread run has ended; remove observer references and release its
     * private engine before restart can reset the context or destroy frees it. */
    spu_coh_unregister(ctx);
    spu_mfc_release(ctx);
    ps3_tprof_thread_exit();

    if (out) *out = r;
}
