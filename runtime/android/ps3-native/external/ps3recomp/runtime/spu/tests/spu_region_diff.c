/* Runs lifted SPU code from recorded states twice, block by block and in
 * regions, and compares everything the guest or the runtime can see: all
 * registers, local store, pc and call state at every channel operation, stop
 * and indirect branch, and again at the end.
 *
 *   PS3_SPU_REGION_CAPTURE=<file> on the device records the states.
 *   android_aot_spu.py <spu_recomp.c> --out <dir>
 *   clang -O1 -DPS3_NATIVE_STRICT -DSPU_REGISTER=<name>_spu_recomp_register \
 *       -I<runtime/spu> -I<AOT dir> <dir>/spu_recomp.c spu_region_diff.c
 *   ./a.out <file> <part> <parts>
 *
 * Channels answer from a fixed sequence. In variant 1 every third operation
 * also drops the verified code, in variant 2 every fifth enables interrupts,
 * so that regions have to hand over to the blocks in the middle. */
#include "spu_context.h"
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#define MAX_OPS 400
typedef void (*fn_t)(spu_context*);
typedef struct { uint64_t what, regs, ls; uint32_t pc, depth, ret, image; } event;
typedef struct { event ev[MAX_OPS + 1]; unsigned n; int end; fn_t tramp; } trace;

SPU_THREAD_LOCAL fn_t g_spu_trampoline_fn;
volatile int g_spu_direct = 1;
int g_spu_regions, g_spu_ls_watch_n, g_spu_smc_watch, g_wws_code_probe;
unsigned g_spu_stack_reset_count;
uint8_t g_spu_stack_reset_hint[1024];
uint32_t g_spu_depth_guard_limit = 4096;
static fn_t table[SPU_LS_SIZE / 4];
static sigjmp_buf out;
static trace* T;
static int variant;
static unsigned long long region_entries;

static uint64_t sum(const void* p, size_t n)
{
    uint64_t h = 1469598103934665603ull, w;
    for (size_t i = 0; i < n; i += 8) { memcpy(&w, (const char*)p + i, 8); h = (h ^ w) * 1099511628211ull; h ^= h >> 29; }
    return h;
}
static void note(spu_context* c, uint64_t what)
{
    event* e = &T->ev[T->n++];
    *e = (event){what, sum(c->gpr, sizeof c->gpr), sum(c->ls, SPU_LS_SIZE), c->pc, c->host_depth, c->drain_ret_pc, (uint32_t)c->image_id};
    if (T->n >= MAX_OPS) siglongjmp(out, 2);
    if (variant == 1 && T->n % 3 == 0) { c->verified_generation++; c->code_watch_hi = 0; c->active_code_clean = 0; }
    if (variant == 2 && T->n % 5 == 0) c->int_enable = !c->int_enable;
}
static uint32_t answer(void) { return (uint32_t)((T->n * 2654435761u) >> 7); }

void spu_register_function(uint32_t a, fn_t f) { table[a / 4] = f; }
void spu_code_enter(spu_context* c, const spu_overlay_code_segment* s, int32_t d)
{
    if (c->active_code == s && c->active_code_clean) return;
    const uint32_t k = (uint32_t)((uintptr_t)s >> 4) & 4095u;
    if (c->verified[k].code != s || c->verified[k].generation != c->verified_generation) {
        if (memcmp(c->ls + s->lsa, s->bytes, s->size)) { note(c, 0xC0DEull << 32 | s->lsa); siglongjmp(out, 3); }
        c->verified[k].code = s; c->verified[k].delta = d; c->verified[k].generation = c->verified_generation;
        if (s->lsa + s->size > c->code_watch_hi) c->code_watch_hi = s->lsa + s->size;
    }
    c->active_code = s; c->active_code_delta = 0; c->active_code_clean = 1;
}
void spu_code_write_check(spu_context* c, uint32_t a, uint32_t n)
{
    const spu_overlay_code_segment* s = c->active_code;
    if (s && a < s->lsa + s->size && s->lsa < a + n && memcmp(c->ls + s->lsa, s->bytes, s->size)) { note(c, 0xBADull << 32 | a); siglongjmp(out, 3); }
}
void spu_indirect_branch(spu_context* c)
{
    note(c, 0x1B00000000ull);
    fn_t f = table[(c->pc & SPU_LS_MASK) / 4];
    if (!f) siglongjmp(out, 4);
    c->steps++;
    f(c);
}
void spu_drain_call(spu_context* c, uint32_t ret)
{
    for (;;) {
        while (g_spu_trampoline_fn) {
            fn_t f = g_spu_trampoline_fn;
            g_spu_trampoline_fn = 0;
            if (f == spu_indirect_branch && (c->pc & SPU_LS_MASK) == ret) return;
            c->drain_ret_pc = ret;
            c->steps++;
            f(c);
        }
        if ((c->pc & SPU_LS_MASK) == ret) return;
        g_spu_trampoline_fn = spu_indirect_branch;
    }
}
void spu_img_restore(spu_context* c, int32_t i) { c->image_id = i; }
void spu_halt(spu_context* c) { note(c, 0x4A17ull << 32); siglongjmp(out, 5); }
void spu_stop(spu_context* c) { note(c, 0x5709ull << 32 | c->stop_code); siglongjmp(out, 5); }
void spu_wrch(spu_context* c, uint32_t ch, u128 v) { note(c, 0x1000ull << 32 | (uint64_t)ch << 32 ^ v._u32[0]); }
u128 spu_rdch(spu_context* c, uint32_t ch) { note(c, 0x2000ull << 32 | ch); u128 r; memset(&r, 0, sizeof r); r._u32[0] = answer(); return r; }
uint32_t spu_rchcnt(spu_context* c, uint32_t ch) { note(c, 0x3000ull << 32 | ch); return answer() & 1; }
void spu_ls_watch_slow(uint32_t a, int w, const uint8_t* p, uint32_t pc, uint32_t lr) { (void)a; (void)w; (void)p; (void)pc; (void)lr; }
void spu_region_capture(const spu_context* c, uint32_t e, uint32_t n) { (void)c; (void)e; (void)n; region_entries++; }
static void late(int s) { (void)s; siglongjmp(out, 6); }

static void run(spu_context* c, const uint8_t* regs, const uint8_t* ls, uint32_t entry, int regions, trace* t)
{
    memset(c, 0, sizeof *c);
    c->ls = c->ls_store;
    memcpy(c->gpr, regs, sizeof c->gpr);
    memcpy(c->ls, ls, SPU_LS_SIZE);
    c->pc = entry; c->steps = 1; c->host_depth = 1; c->image_id = 1; c->status = SPU_STATUS_RUNNING;
    g_spu_ls_rdiag = g_spu_ls_wdiag = 0;
    g_spu_regions = regions ? 2 : 0;
    g_spu_trampoline_fn = 0;
    T = t; t->n = 0;
    struct itimerval on = {{0, 0}, {0, 150000}}, off = {{0, 0}, {0, 0}};
    if (!(t->end = sigsetjmp(out, 1))) {
        setitimer(ITIMER_REAL, &on, 0);
        table[entry / 4](c);
        while (g_spu_trampoline_fn && g_spu_trampoline_fn != spu_indirect_branch) {
            fn_t f = g_spu_trampoline_fn; g_spu_trampoline_fn = 0; c->steps++; f(c);
        }
    }
    setitimer(ITIMER_REAL, &off, 0);
    t->tramp = g_spu_trampoline_fn;
}

extern void SPU_REGISTER(void);
int main(int argc, char** argv)
{
    static uint8_t regs[2048], ls[SPU_LS_SIZE];
    static trace a, b;
    FILE* f = argc > 3 ? fopen(argv[1], "rb") : 0;
    if (!f) return 2;
    const int part = atoi(argv[2]), parts = atoi(argv[3]);
    spu_context *x = aligned_alloc(64, (sizeof *x + 63) & ~63ull), *y = aligned_alloc(64, (sizeof *y + 63) & ~63ull);
    SPU_REGISTER();
    signal(SIGALRM, late);
    uint32_t h[4];
    unsigned n = 0, ran = 0, bad = 0, endless = 0, ends[8] = {0};
    unsigned long long ops = 0;
    for (; fread(h, sizeof h, 1, f) == 1 && fread(regs, sizeof regs, 1, f) == 1 && fread(ls, sizeof ls, 1, f) == 1; n++) {
        if ((int)(n % parts) != part) continue;
        if (h[0] != 0x52475053u) return 3;
        for (variant = 0; variant < 3; variant++) {
            run(x, regs, ls, h[1], 0, &a);
            run(y, regs, ls, h[1], 1, &b);
            ran++; ops += a.n; ends[a.end]++;
            if (a.end == 6 && b.end == 6) { endless++; continue; }   /* waits for another thread */
            unsigned k = 0;
            while (k < a.n && k < b.n && !memcmp(&a.ev[k], &b.ev[k], sizeof(event))) k++;
            const char* why = k < a.n || k < b.n ? "event" : a.end != b.end ? "end" : a.tramp != b.tramp ? "transfer"
                : a.end == 2 ? 0      /* cut off at an equal event */
                : memcmp(x->gpr, y->gpr, sizeof x->gpr) ? "registers" : memcmp(x->ls, y->ls, SPU_LS_SIZE) ? "local store"
                : x->pc != y->pc || x->host_depth != y->host_depth || x->drain_ret_pc != y->drain_ret_pc || x->int_enable != y->int_enable ? "state" : 0;
            if (!why) continue;
            if (bad++ < 5) {
                printf("entry %05X variant %d: %s differs at %u of %u/%u, end %d/%d, pc %05X/%05X", h[1], variant, why, k, a.n, b.n, a.end, b.end, x->pc, y->pc);
                if (k < a.n && k < b.n) printf(", what %llX/%llX pc %05X/%05X regs %d ls %d ret %X/%X", (unsigned long long)a.ev[k].what, (unsigned long long)b.ev[k].what,
                    a.ev[k].pc, b.ev[k].pc, a.ev[k].regs == b.ev[k].regs, a.ev[k].ls == b.ev[k].ls, a.ev[k].ret, b.ev[k].ret);
                if (!strcmp(why, "registers")) for (int r = 0; r < 128; r++) if (memcmp(&x->gpr[r], &y->gpr[r], 16)) printf(" r%d", r);
                puts("");
            }
        }
    }
    printf("%u runs, %u differ, %u endless; %llu events, %llu region checks; ends: return %u, cut %u, code %u, unknown target %u, stop %u, time %u\n",
           ran, bad, endless, ops, region_entries, ends[0], ends[2], ends[3], ends[4], ends[5], ends[6]);
    return bad != 0;
}
