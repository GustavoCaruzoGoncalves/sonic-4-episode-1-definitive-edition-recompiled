/* Which words of the command stream reach the 3D object (cellGcmSys.c, gcm_subchannel_is_3d).
 *
 * The 2D objects have methods at the addresses of 3D ones: 0x304 is the pitch of a surface
 * there and the switch of the alpha test here, 0x400 the first pixel of an inline transfer
 * there and the colour mask here. A title that patches a fragment constant with an inline
 * transfer must keep its 3D state, and the pixels must still arrive. With the argument "old",
 * PS3RECOMP_SUBCHANNEL_OBJECTS=0 must give back what went to the 3D object before.
 *
 * gcc -std=gnu17 -DPS3_NATIVE_STRICT -I include -I libs/video
 *   libs/video/tests/test_gcm_subchannels.c -ffunction-sections
 *   -fdata-sections -Wl,--gc-sections -pthread -o /tmp/test_gcm_subchannels
 */
#include "../cellGcmSys.c"
#include "../rsx_tiling.c"
#include "gcm_stand_ins.h"
#include <stdio.h>
#include <sys/mman.h>
#include <stdlib.h>
/* GCM_REPORT_SPU_HOLD_MS asks the SPU task layer whether a task round is
 * running; there are no SPU tasks here. */
int spu_taskset_round_busy(uint32_t* ts, uint32_t* tid) { (void)ts; (void)tid; return 0; }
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
/* The walker's other consumers: no graphics backend, no lifted program. */
PPU_THREAD_LOCAL ppu_context* g_active_ctx;
u32 g_rsx_last_reference;
void (*g_spu_put_hook)(uint32_t ea, uint32_t size);
void ppu_dump_bctrl_ring(uint32_t n, const char* why) { (void)n; (void)why; }
void ppu_dump_guest_stack(ppu_context* c, const char* why) { (void)c; (void)why; }
void rsx_state_init(rsx_state* state) { (void)state; }
static u32 seen_m[16], seen_d[16], seen_n;
int  rsx_process_vp_run(rsx_state* state, u32 method, const u8* src, u32 count)
{ (void)state; (void)method; (void)src; (void)count; return 0; }
/* cellGcmSys asks whether a vtable backend is registered (#466). */
rsx_backend* rsx_get_backend(void) { return NULL; }
int  rsx_process_method(rsx_state* state, u32 method, u32 data)
{
    (void)state;
    if (seen_n < 16) { seen_m[seen_n] = method; seen_d[seen_n] = data; }
    seen_n++;
    return 0;
}
int  rsx_draw_engine_enabled(void) { return 1; }
static u32 reg3d[0x2000 / 4], driver_word;
void rsx_draw_engine_method(u32 method, u32 arg)
{
    if (method >= 0xE000u) { if (method == 0xEB00u) driver_word = arg; return; }
    reg3d[(method & 0x1FFCu) / 4] = arg;
}
void rsx_draw_engine_method_run(u32 subch, u32 method, u32 type, const u8* w, u32 count)
{
    for (u32 i = 0; i < count; i++)
        rsx_draw_engine_method((subch << 13) | (type == 0 ? method + i * 4u : method),
                               (u32)w[i * 4] << 24 | (u32)w[i * 4 + 1] << 16 | (u32)w[i * 4 + 2] << 8 | w[i * 4 + 3]);
}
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

void rsx_raise_user_cmd(uint32_t arg) { (void)arg; }

#define IO_ADDR   0x00100000u
#define IO_SIZE   0x00200000u     /* two IO pages */
#define CMD_SIZE  0x00010000u
#define PAGE2     0x00100000u     /* IO offset of the second page */

static uint32_t g_heap = 0x00400000u;
static u32 host_alloc(u32 size, u32 align)
{
    if (!align) align = 4;
    g_heap = (g_heap + align - 1u) & ~(align - 1u);
    u32 r = g_heap;
    g_heap += size;
    return r;
}
static void gw32(uint32_t ea, uint32_t v)
{
    uint8_t* p = vm_base + ea;
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static void host_w32(u32 ea, u32 v) { gw32(ea, v); }

static int fails;
static void check(int ok, const char* what)
{
    printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    fails += !ok;
}

static u32 io;
static void word(u32 v) { gw32(IO_ADDR + io, v); io += 4; }
static void packet(u32 subch, u32 method, u32 n, const u32* v)
{
    word(n << 18 | subch << 13 | method);
    for (u32 i = 0; i < n; i++) word(v[i]);
}
static void packet1(u32 subch, u32 method, u32 v) { packet(subch, method, 1, &v); }

int main(int argc, char** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    const int old = argc > 1 && !strcmp(argv[1], "old");
    if (old) setenv("PS3RECOMP_SUBCHANNEL_OBJECTS", "0", 1); else unsetenv("PS3RECOMP_SUBCHANNEL_OBJECTS");
    /* The whole guest space, as in the game: the walker commits parts of it, which calloc memory does not allow. */
    vm_base = (uint8_t*)mmap(NULL, 1ull << 32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (vm_base == MAP_FAILED) { puts("FAIL: guest VM"); return 1; }
    ppu_vm_size = 0xFFFFFFFFu;
    (void)cellGcmSetupContext(host_alloc(4, 4), CMD_SIZE, IO_SIZE, IO_ADDR, host_alloc, host_w32);
    const uint32_t ctrl = (uint32_t)(uintptr_t)cellGcmGetControlRegister();

    /* The alpha test and the colour mask, then a constant the way cellGcmSetFragmentProgramParameter
     * writes it: main memory, at IO offset 0x80000, point (4, 0), four words. */
    const u32 state[] = { 1, 0x204, 0x7F }, surface[] = { 0xB, 0x10001000 }, point[] = { 4, 0x10004, 0x10004 };
    const u32 pixels[] = { 0x11111111, 0x22222222, 0x33333333, 0x44444444 };
    packet(0, 0x304, 3, state);
    packet1(0, 0x400, 0xA0B0C0D0);
    packet1(3, 0x188, 0xFEED0001);
    packet1(3, 0x30C, 0x80000);
    packet(3, 0x300, 2, surface);
    packet(5, 0x304, 3, point);
    packet(5, 0x400, 4, pixels);
    packet1(7, 0xB00, 0);                  /* 0xEB00, a driver method and not one of subchannel 7 */
    packet1(1, 0x1EE0, 0x55);              /* 1 stays with the 3D object */
    s_fifo_getoff = 0;
    vm_write32(ctrl + 4, 0);
    vm_write32(ctrl + 0, io);
    cellGcm_rsx_process_fifo();
    check(s_fifo_getoff == io, "get reaches put");
    int same = 1;
    for (u32 i = 0; i < 4; i++) same &= vm_read32(IO_ADDR + 0x80000 + 16 + i * 4) == pixels[i];
    check(same, "the transfer writes its four words");
    check(reg3d[0x1EE0 / 4] == 0x55, "subchannel 1 reaches the 3D object");
    const int kept = reg3d[0x304 / 4] == 1 && reg3d[0x308 / 4] == 0x204 && reg3d[0x30C / 4] == 0x7F && reg3d[0x400 / 4] == 0xA0B0C0D0;
    if (old) check(!kept && reg3d[0x304 / 4] == 4 && reg3d[0x400 / 4] == pixels[0], "switched off: the transfer lands in the 3D registers, as before");
    else check(kept, "the 3D state survives the transfer");

    /* The 3D object put into subchannel 4 takes its words; a 2D one put there ends that. */
    if (!old) {
        packet1(4, 0, 0x31337000);
        packet1(4, 0x1EE4, 7);
        packet1(4, 0, 0x31337303);
        packet1(4, 0x1EE4, 8);
        vm_write32(ctrl + 0, io);
        cellGcm_rsx_process_fifo();
        check(reg3d[0x1EE4 / 4] == 7, "method 0 decides what a subchannel holds");
    }
    printf("[gcm_subchannels] %s (%d failed)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
