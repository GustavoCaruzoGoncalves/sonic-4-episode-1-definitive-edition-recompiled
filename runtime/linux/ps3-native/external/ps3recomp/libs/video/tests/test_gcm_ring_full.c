/* A title that fills the whole ring while the walker still stands on its first
 * word: every command must be executed, and the title must not wait for the 2 s
 * of a stalled walker. put == begin then looks like an empty ring.
 *
 * And a flip near the end of the ring, which sends the title back to its start
 * while the walker is still in the middle: what the title writes next must not
 * reach the commands that were not read yet.
 *
 * And a walker busy for more than 2 s with one command: the title waits for it.
 *
 * gcc -std=gnu17 -I include -I libs/video libs/video/tests/test_gcm_ring_full.c
 *   -ffunction-sections -fdata-sections -Wl,--gc-sections -pthread
 *   -o /tmp/test_gcm_ring_full
 */
#include "../cellGcmSys.c"
#include "../rsx_tiling.c"
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>
uint8_t* vm_base;
uint64_t ps3_system_time_us(void) { return 0; }   /* sys_timer.c */
uint32_t ppu_vm_size;
int g_resv_store_active;
uint32_t g_ww_lo, g_ww_hi;
void ppu_resv_break_store(uint64_t ea) { (void)ea; }
void ps3_ww_report_inline(uint32_t a, uint64_t v, int w) { (void)a; (void)v; (void)w; }
int spu_coh_is_reserved(uint32_t a) { (void)a; return 0; }
void spu_coh_notify_write(uint32_t a) { (void)a; }
void spu_lockline_lock(void) {}
void spu_lockline_unlock(void) {}
ps3_guest_caller_fn g_ps3_guest_caller;
/* The rest of the walker's world: no graphics backend, no lifted program. */
PPU_THREAD_LOCAL ppu_context* g_active_ctx;
u32 g_rsx_last_reference;
void (*g_spu_put_hook)(uint32_t ea, uint32_t size);
void rsx_raise_user_cmd(uint32_t arg) { (void)arg; }
void ppu_dump_bctrl_ring(uint32_t n, const char* why) { (void)n; (void)why; }
void ppu_dump_guest_stack(ppu_context* c, const char* why) { (void)c; (void)why; }
void rsx_state_init(rsx_state* state) { (void)state; }
/* A draw that takes 2.5 s: the driver builds a pipeline, or the GPU is late. */
int  rsx_process_method(rsx_state* state, u32 method, u32 data) { (void)state; (void)method; if (data == 0x51043A11u) usleep(2500000); return 0; }
/* No microcode or constant runs here: the walker hands every word to
 * rsx_process_method instead. */
int  rsx_process_vp_run(rsx_state* state, u32 method, const u8* src, u32 count)
{ (void)state; (void)method; (void)src; (void)count; return 0; }
int  rsx_draw_engine_enabled(void) { return 0; }
rsx_backend* rsx_get_backend(void) { return NULL; }
void rsx_draw_engine_method(u32 method, u32 arg) { (void)method; (void)arg; }
void rsx_draw_engine_note_flip(u32 buffer_id) { (void)buffer_id; }
void rsx_draw_engine_guest_read(u32 l, u32 o, u32 p, u32 w, u32 h) { (void)l; (void)o; (void)p; (void)w; (void)h; }
void rsx_draw_engine_guest_wrote(u32 l, u32 o, u32 p, u32 w, u32 h) { (void)l; (void)o; (void)p; (void)w; (void)h; }
int  rsx_live_draw_enabled(void) { return 0; }
void rsx_live_draw_method(u32 method, u32 arg) { (void)method; (void)arg; }
int  rsx_live_draw_blit(u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 w, u32 h)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)w; (void)h; return 0; }
void rsx_live_draw_note_resolve(u32 a, u32 b, u32 c, u32 d) { (void)a; (void)b; (void)c; (void)d; }
int  rsx_live_draw_resolve_blit(u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 g, u32 h,
                                u32 i, u32 j, u32 k, u32 l)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i; (void)j; (void)k; (void)l; return 0; }

void rsx_draw_engine_method_run(u32 subch, u32 method, u32 type, const u8* w, u32 count) { (void)subch; (void)method; (void)type; (void)w; (void)count; }
int rsx_draw_engine_tile_transition(u32 index,                                     const CellGcmTileInfo* previous,                                     const CellGcmTileInfo* next,                                     u32 local_address, u32 local_size) { return 0; }
int  rsx_draw_engine_runs(void) { return 0; }
int  rsx_drain_prof_on(void) { return 0; }
void rsx_drain_prof_add(int bucket, uint64_t us) { (void)bucket; (void)us; }
uint64_t rsx_prep_now_us(void) { return 0; }
int  spu_taskset_round_busy(uint32_t* a, uint32_t* b) { (void)a; (void)b; return 0; }
BOOL SetEvent(HANDLE h) { (void)h; return 1; }

#define IO_ADDR   0x00100000u
#define IO_SIZE   0x00400000u
#define CMD_SIZE  0x00080000u

static uint32_t g_heap = 0x00800000u;
static u32 host_alloc(u32 size, u32 align)
{
    if (!align) align = 4;
    g_heap = (g_heap + align - 1u) & ~(align - 1u);
    u32 r = g_heap;
    g_heap += size;
    return r;
}
static void host_w32(u32 ea, u32 v) { vm_write32(ea, v); }


static volatile int s_stop;
/* The video thread: a pass every 5 ms. */
static void* walker(void* unused)
{
    (void)unused;
    while (!s_stop) { usleep(5000); cellGcm_rsx_process_fifo(); }
    return NULL;
}
static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void* late_walker(void* unused) { usleep(50000); return walker(unused); }
/* A label write as the title does it: room first, from the callback if there is none. */
static void title_label(u32 ctx, u32 offset, u32 value)
{
    if (vm_read32(ctx + 8) + 16 > vm_read32(ctx + 4)) cellGcm_fifo_recycle(ctx);
    const u32 at = vm_read32(ctx + 8);
    vm_write32(at, 0x00040064u); vm_write32(at + 4, offset);
    vm_write32(at + 8, 0x0004006Cu); vm_write32(at + 12, value);
    vm_write32(ctx + 8, at + 16);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    const uint32_t vm_size = ppu_hle_inject_base + 0x10000u;
    vm_base = (uint8_t*)calloc(1, vm_size);
    if (!vm_base) { puts("FAIL: guest VM alloc"); return 1; }
    ppu_vm_size = vm_size;
    const u32 out = host_alloc(4, 4);
    const u32 ctx = cellGcmSetupContext(out, CMD_SIZE, IO_SIZE, IO_ADDR, host_alloc, host_w32);
    const u32 begin = vm_read32(ctx), end = vm_read32(ctx + 4);
    int fails = 0;
    pthread_t thread;
    for (int turn = 1; turn <= 3; turn++) {
        /* turn 1 and 2: get == put == begin. 3: put is behind the first commands, get is not. */
        vm_write32(GCM_CONTROL_GUEST_ADDR + 0, gcm_ea2io(begin));
        s_fifo_getoff = gcm_ea2io(begin);
        for (u32 at = begin; at < end; at += 4) vm_write32(at, 0);
        /* The last commands of the ring write a label: NV406E offset and release. */
        vm_write32(end - 16, 0x00040064u); vm_write32(end - 12, 0x100u);
        vm_write32(end - 8,  0x0004006Cu); vm_write32(end - 4, (u32)turn);
        vm_write32(ctx + 8, end);
        if (turn == 3) vm_write32(GCM_CONTROL_GUEST_ADDR + 0, gcm_ea2io(begin) + 64);
        s_stop = 0;
        pthread_create(&thread, NULL, walker, NULL);
        const double t0 = now_ms();
        cellGcm_fifo_recycle(ctx);
        const double ms = now_ms() - t0;
        s_stop = 1;
        pthread_join(thread, NULL);
        const u32 label = vm_read32(GCM_LABEL_GUEST_BASE + 0x100u);
        const int ok = label == (u32)turn && ms < 500 && vm_read32(ctx + 8) == begin && s_fifo_getoff == gcm_ea2io(begin);
        printf("[%s] turn %d: label %u, %.0f ms\n", ok ? "PASS" : "FAIL", turn, label, ms);
        fails += !ok;
    }
    {
        vm_write32(GCM_CONTROL_GUEST_ADDR + 0, gcm_ea2io(begin) + 64);
        s_fifo_getoff = gcm_ea2io(begin) + 64;
        for (u32 at = begin; at < end; at += 4) vm_write32(at, 0);
        vm_write32(begin + 128, 0x00040304u); vm_write32(begin + 132, 0x51043A11u);
        vm_write32(end - 16, 0x00040064u); vm_write32(end - 12, 0x100u);
        vm_write32(end - 8,  0x0004006Cu); vm_write32(end - 4, 4u);
        vm_write32(ctx + 8, end);
        s_stop = 0;
        pthread_create(&thread, NULL, walker, NULL);
        const double t0 = now_ms();
        cellGcm_fifo_recycle(ctx);
        const double ms = now_ms() - t0;
        const u32 label = vm_read32(GCM_LABEL_GUEST_BASE + 0x100u);   /* before the title goes on */
        s_stop = 1;
        pthread_join(thread, NULL);
        const int ok = label == 4u && ms > 2400 && ms < 4000;
        printf("[%s] a slow command: label %u, %.0f ms\n", ok ? "PASS" : "FAIL", label, ms);
        fails += !ok;
    }
    {
        s_display_buffer_set[0] = 1;
        for (u32 at = begin; at < end; at += 4) vm_write32(at, 0);
        const u32 tail = end - 0x1000u - 0x100u, first = begin + 0x30000u;
        vm_write32(ctx + 8, tail);
        title_label(ctx, 0x200u, 77);                     /* the last command before the flip */
        s_fifo_getoff = gcm_ea2io(first);
        vm_write32(GCM_CONTROL_GUEST_ADDR + 0, gcm_ea2io(vm_read32(ctx + 8)));
        s_stop = 0;
        pthread_create(&thread, NULL, late_walker, NULL);
        const double t0 = now_ms();
        const int queued = gcm_flip_into_fifo(ctx, 0), turned = vm_read32(ctx + 8) == begin;
        for (u32 n = 1; n <= 0x40000u / 16; n++) title_label(ctx, 0x100u, n);   /* a frame that reaches the walker */
        vm_write32(GCM_CONTROL_GUEST_ADDR + 0, gcm_ea2io(vm_read32(ctx + 8)));
        while (s_fifo_getoff != gcm_ea2io(vm_read32(ctx + 8)) && now_ms() - t0 < 4000) usleep(1000);
        const double ms = now_ms() - t0;
        s_stop = 1;
        pthread_join(thread, NULL);
        const u32 before = vm_read32(GCM_LABEL_GUEST_BASE + 0x200u), after = vm_read32(GCM_LABEL_GUEST_BASE + 0x100u);
        const int ok = queued && turned && before == 77 && after == 0x4000u && ms < 1000 && vm_read32(ctx + 4) == end;
        printf("[%s] flip near the end: label %u then %u, %.0f ms\n", ok ? "PASS" : "FAIL", before, after, ms);
        fails += !ok;
    }
    free(vm_base);
    return fails ? 1 : 0;
}
