/*
 * ps3recomp game project -- entry point template.
 *
 * This is the runner. It boots a lifted title through the toolkit's PPU
 * scaffold: allocate the flat guest VM, load the PPU ELF named on the command
 * line, register the lifted function table and the HLE NID handlers, start a
 * frame clock, and dispatch the entry OPD.
 *
 * The scaffold does the work; nothing below reimplements it. ppu_load_elf,
 * ppu_recomp_register, ppu_hle_init, ppu_sysprx_register, ppu_fs_register,
 * lv2_init_syscalls and ppu_run all come from the toolkit, compiled into this
 * project from PS3RECOMP_DIR (see CMakeLists.txt). What is left here is the
 * part a port owns: which backend to present through, how the frame clock is
 * paced, and whatever diagnostics the title turns out to need.
 *
 * runtime/ppu/tests/boot_main.cpp in the toolkit is the same boot in its
 * fully-instrumented form -- crash filter, hang watchdog, guest-PC sampling
 * profiler. Read it when a boot goes wrong; copy from it what the title
 * needs. It is deliberately not what a fresh project starts with.
 *
 * The one part that IS duplicated from it is the frame clock below, because a
 * port is expected to change its pacing and a shared one would be the wrong
 * shape for that. It was copied faithfully, comments and all. If a pacing bug
 * is fixed in one of the two, look at the other.
 *
 * This builds on Windows, macOS and Linux. CI builds and runs it against the
 * boot smoke title on the last two, and compile-checks it against clang-cl on
 * the first (tools/check_ppu_scaffold.py).
 */

/* The lifter's generated header, which declares ppu_context and the function
 * table. It comes first: everything below is written against that struct. */
#include "ps3emu/ps3_ftrace.h"
#include "../frame_timing/frame_clock.h"
#include "../frame_timing/display_clock.h"
#include "../graphics_settings/graphics_settings.h"
#include <chrono>
#include "ppu_recomp.h"

/* The Win32 names -- Sleep, GetTickCount64, CreateThread, InterlockedIncrement,
 * VirtualAlloc, the scalar typedefs -- from one place. On Windows this is a
 * passthrough to <windows.h>; off Windows the toolkit's shim supplies the same
 * names over pthreads and mmap, so the call sites below are written once. */
#include "win32_compat.h"

#include "port_extension.h"   /* optional build extensions (PORT_EXTENSIONS) */

#include <atomic>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include "guest_arena.h"   /* the 4 GB aligned guest arena, see alloc_guest_vm */
#endif
#ifdef __ANDROID__
#include <time.h>
#include "ps3emu/thread_name.h"
#endif

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>   /* the main thread's run loop, see run_guest */
#include <pthread.h>
#endif

#ifdef _WIN32
/* timeBeginPeriod: <windows.h> arrives with WIN32_LEAN_AND_MEAN set, which
 * excludes the multimedia timer API, so it is asked for by name -- and after
 * windows.h, since timeapi.h uses UINT. No shim exists off Windows because
 * there is nothing to shim: the 15.6 ms default timer granularity this works
 * around is a Windows problem. */
#include <timeapi.h>
#endif

/* ---------------------------------------------------------------------------
 * What the scaffold gives this file
 * -----------------------------------------------------------------------*/
extern "C" {
uint32_t ppu_load_elf(const char* path);      /* ELF -> guest RAM, returns entry OPD */
void     ppu_recomp_register(void);           /* generated: lifted table -> address map */
void     ppu_hle_init(void);                  /* firmware import NID -> HLE handler */
void     ppu_sysprx_register(void);           /* boot-critical CRT (sys_initialize_tls, ...) */
void     ppu_fs_register(void);               /* cellFs over the real game directory */
void     lv2_init_syscalls(void);             /* the lv2 syscall table */
int      ppu_run(uint32_t entry_opd, uint32_t stack_top);
uint32_t ppu_primary_stack_size(void);
int ppu_process_set_spawn_attributes(uint32_t, uint64_t);
int ppu_process_set_control(const void*, uint32_t);
void ppu_process_set_authority(uint64_t);
uint64_t ps3_native_sm_begin(void);
uint32_t ppu_thread_allocate_main_stack(uint32_t);

/* This project's own: load whatever real system PRX modules the title needs
 * into guest RAM and register their exports. stubs.cpp has the empty version
 * a game with no lifted PRX wants. */
void     ps3_load_prx_modules(void);

extern const char* ppu_vfs_root;              /* host dir the PS3 mount points map into */
void     ps3_host_quit(const char* why);      /* cellSysutil.c: REQUEST_EXITGAME, then exit 0 */

/* sys_ppu_thread.c: the main thread's stack, as sys_ppu_thread_get_stack_information
 * reports it. Left at 0 it names VM_STACK_BASE, the first created thread's stack. */
extern uint32_t g_ppu_main_stack_addr;
extern uint32_t g_ppu_main_stack_size;

/* The status the guest handed to sys_process_exit. A title that exits that way
 * never returns through ppu_run, so this is only read on the path where the
 * entry function unwound instead. */
extern int     g_sys_process_exit_called;
extern int32_t g_sys_process_exit_code;

/* Host-provided symbols the runtime and the HLE libraries link against. */
uint8_t* vm_base = nullptr;
extern uint32_t ppu_vm_size;                  /* ppu_loader.cpp: the OOB guard */

/* Guest-callback dispatch. g_ps3_guest_caller is the hook the HLE runtime
 * calls back into recompiled code through -- cellSysutil events and the GCM
 * vblank/flip handlers. ppu_guest_call does the OPD -> dispatch. */
typedef void (*ps3_guest_caller_fn)(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                    uint64_t, uint64_t, uint64_t, uint64_t);
extern ps3_guest_caller_fn g_ps3_guest_caller;
uint64_t ppu_guest_call(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);

/* The GCM half of the frame clock. */
void     cellGcmTickVBlank(void);
int      cellGcmVideoNext(uint64_t now_ticks, uint64_t* edge_ticks);
void     cellGcmVideoTick(uint64_t edge_ticks);
unsigned cellGcm_original_frames_presented(void);
uint64_t ppu_timebase_now(void);
void     cellGcmTickFlip(void);
int      cellGcm_take_flip_pending(void);
int      cellGcm_has_flip_pending(void);
void     cellGcm_rsx_process_fifo(void);      /* drain get -> put */
void     cellGcm_fifo_kick_wait(unsigned ms); /* idle wait, woken by a kick */
#ifdef __ANDROID__
int      cellGcm_fifo_kick_wait_us(uint64_t us);
#endif
void*    cellGcm_fifo_kick_event(void);
uint64_t cellGcm_video_wait_us(void);
unsigned cellGcm_flip_request_count(void);
}

/* ---------------------------------------------------------------------------
 * RSX present backend
 * -----------------------------------------------------------------------*/
/* D3D12 on Windows, Metal on Apple, and the null backend's headless software
 * path anywhere else -- the same selection runtime/host/host_posix.c and the
 * toolkit's boot harness make. All three expose the same three entry points,
 * so the frame clock below is backend-agnostic. */
#if defined(_WIN32) && !defined(PS3RECOMP_RSX_VULKAN)
extern "C" int  rsx_d3d12_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_d3d12_backend_present(void);
extern "C" int  rsx_d3d12_backend_pump_messages(void);
#  define rsx_backend_init    rsx_d3d12_backend_init
#  define rsx_backend_present rsx_d3d12_backend_present
#  define rsx_backend_pump    rsx_d3d12_backend_pump_messages
#  define RSX_BACKEND_NAME    "D3D12"
#elif defined(__APPLE__)
extern "C" int  rsx_metal_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_metal_backend_present(void);
extern "C" int  rsx_metal_backend_pump_messages(void);
#  define rsx_backend_init    rsx_metal_backend_init
#  define rsx_backend_present rsx_metal_backend_present
#  define rsx_backend_pump    rsx_metal_backend_pump_messages
#  define RSX_BACKEND_NAME    "Metal"
#elif defined(PS3RECOMP_RSX_VULKAN)
extern "C" int  rsx_vulkan_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_vulkan_backend_present(void);
extern "C" int  rsx_vulkan_backend_pump_messages(void);
#  define rsx_backend_init    rsx_vulkan_backend_init
#  define rsx_backend_present rsx_vulkan_backend_present
#  define rsx_backend_pump    rsx_vulkan_backend_pump_messages
#  define RSX_BACKEND_NAME    "Vulkan"
#else
extern "C" int  rsx_null_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_null_backend_present(void);
extern "C" int  rsx_null_backend_pump_messages(void);
#  define rsx_backend_init    rsx_null_backend_init
#  define rsx_backend_present rsx_null_backend_present
#  define rsx_backend_pump    rsx_null_backend_pump_messages
#  define RSX_BACKEND_NAME    "null (headless software)"
#endif

/* ---------------------------------------------------------------------------
 * Configuration
 * -----------------------------------------------------------------------*/
/* The flat VM must span every region the PS3 memory map uses, not just the
 * game image: sys_ppu_thread_create puts thread stacks at 0xD0000000, so a
 * smaller arena makes every spawned thread's stack access out of bounds. */
#define VM_SIZE       0x100010000ull   /* the full 32-bit guest space + a 64K guard */
#define STACK_TOP     0x0FF00000u      /* main-thread stack, below the 0x10000000 segment */
#define STACK_SIZE    0x00100000u      /* what the main thread is told it has */
#define WINDOW_WIDTH  1280
#define WINDOW_HEIGHT 720

/* ---------------------------------------------------------------------------
 * Frame clock
 * -----------------------------------------------------------------------*/
/* On real hardware the RSX raises a vblank interrupt about 60 times a second
 * and that is what drives the game's frame loop. With no RSX it is synthesized
 * here: a host thread calls cellGcmTickVBlank/TickFlip, which invoke the
 * handlers the guest registered, and drains the GCM FIFO. Without this the
 * title initialises, registers its handlers and then waits forever.
 *
 * The ticks are driven off real elapsed time rather than off how long present()
 * took. A hidden or occluded window makes present block hard, and pacing the
 * ticks behind it paces the whole game behind it. */
static volatile LONG g_frames_presented = 0;
static volatile int g_video_ready = -1;
extern "C" int ppu_host_video_state(void) { return __atomic_load_n(&g_video_ready, __ATOMIC_ACQUIRE); }

/* Frames handed to the backend at a guest FLIP boundary -- one per frame the
 * guest actually finished. The presents made before the guest's first flip, so
 * a fresh window is not left blank through a long boot, carry no guest frame
 * and are deliberately not counted. */
extern "C" unsigned ppu_boot_frames_presented(void)
{
#ifdef PS3_NATIVE_STRICT
    return (unsigned)g_frames_presented + cellGcm_original_frames_presented();
#else
    return (unsigned)g_frames_presented;
#endif
}

extern "C" void cellGcm_rsx_flip_tail(void);
extern "C" int cellGcm_present_when_ready;
static void present_guest_frame(void)
{
    /* PS3RECOMP_FLIP_EARLY=0/1: the guest learns that its flip is done before
     * the present rather than after it (on by default on Android). */
    static const bool early = [] {
        const char* e = getenv("PS3RECOMP_FLIP_EARLY");
#ifdef __ANDROID__
        return !(e && *e == '0');
#else
        return e && *e && *e != '0';
#endif
    }();
    const uint64_t traced = PS3_FT_ON() ? ps3_ft_now() : 0;
    if (early) cellGcm_rsx_flip_tail();
    rsx_backend_present();
    if (traced) ps3_ft_span(PS3_FT_PRESENT, 0, 0, 0, traced, ps3_ft_now());
    /* This thread increments and guest threads read, so interlocked rather
     * than a volatile ++, which on arm64 is neither atomic nor a fence. */
    InterlockedIncrement(&g_frames_presented);
}

static int frame_time_cmp(const void* a, const void* b)
{
    const double da = *(const double*)a, db = *(const double*)b;
    return (da > db) - (da < db);
}

static uint64_t present_clock_ns(void)
{
    return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

static DWORD WINAPI frame_clock_thread(LPVOID)
{
#ifdef __ANDROID__
    ps3_thread_name("video clock");
#endif
    const char* title = getenv("PS3_TITLE");
    if (!title || !*title) title = "ps3recomp";

    int rsx_ok = (rsx_backend_init(WINDOW_WIDTH, WINDOW_HEIGHT, title) == 0);
    __atomic_store_n(&g_video_ready, rsx_ok ? 1 : 0, __ATOMIC_RELEASE);
    fprintf(stderr, "[rsx] %s backend init %s\n", RSX_BACKEND_NAME,
            rsx_ok ? "OK -- window open" : "FAILED");

    ULONGLONG next_tick = GetTickCount64();
    unsigned fired_total = 0;
    /* PS3RECOMP_FPS_LIMIT other than 60: flips complete on a clock of their
     * own, or as soon as they are drawn when unlimited (the edge below is then
     * only a fallback). The vblank stays at 59.94 Hz and the simulation has its
     * own clock (runtime/common/frame_timing), so neither changes speed. */
    unsigned present_fps = frame_clock_present_fps();
    uint64_t present_ns = frame_clock_present_period(present_fps, gfx_live(GFX_FRAME_WAIT));
    bool unlimited = !present_ns && present_fps == FRAME_CLOCK_UNLIMITED;
    uint64_t next_present = 0;
    /* PS3RECOMP_FPS_PACE=edge|ready, for the 60 FPS limit. "edge" shows a frame
     * at the first video edge after it is ready, so one that takes 19 ms waits
     * out most of a second period and the game follows. "ready" (the default on
     * Android) keeps the same limit, one frame per 59.94 Hz period, but a frame
     * that comes later than its slot is shown at once and the next slot counts
     * from there. The vblank and the simulation keep their own clocks. */
    const char* const pace = getenv("PS3RECOMP_FPS_PACE");
#ifdef __ANDROID__
    const bool ready_pace = !(pace && strcmp(pace, "edge") == 0);
#else
    const bool ready_pace = pace && strcmp(pace, "ready") == 0;
#endif
    bool may_be_ready = !present_ns && present_fps == 60u && ready_pace;
    const uint64_t period_ns = frame_clock_present_ns(60u);
    uint64_t slot = 0;                       /* when the next frame may be shown */
    display_clock_start();                   /* then the slots are the refreshes of the screen */
    auto until_present = [&](uint64_t us) -> uint64_t {
        if (unlimited && cellGcm_has_flip_pending()) return 0;
        if (may_be_ready && cellGcm_present_when_ready && cellGcm_has_flip_pending()) {
            const uint64_t t = present_clock_ns();
            const uint64_t left = t < slot ? (slot - t) / 1000u + 1u : 0;
            return left < us ? left : us;
        }
        if (!present_ns || !next_present) return us;
        const uint64_t t = present_clock_ns();
        const uint64_t left = t < next_present ? (next_present - t) / 1000u + 1u : 0;
        return left < us ? left : us;
    };
#ifdef _WIN32
    /* The vblank decision is QPC, but this thread used to notice it only after
     * WaitForSingleObject(kick, 4). That timeout tracks the scheduler tick, so
     * a 16.67 ms edge is often seen a whole tick late and the present interval
     * becomes ~35 ms. A high-resolution timer waits until the next edge (the
     * kick still interrupts). PS3_FRAME_WAIT=coarse restores the 4 ms wait. */
    HANDLE frame_timer = NULL;
    int frame_wait_hi = -1;
#endif

    for (;;) {
        /* Both can change while the game runs (graphics_settings.h). */
        gfx_live_poll();
        present_fps = frame_clock_present_fps();
        const uint64_t period_now = frame_clock_present_period(present_fps, gfx_live(GFX_FRAME_WAIT));
        if (period_now != present_ns) { present_ns = period_now; next_present = 0; }
        unlimited = !present_ns && present_fps == FRAME_CLOCK_UNLIMITED;
        may_be_ready = !present_ns && present_fps == 60u && ready_pace;
#ifdef _WIN32
        if (frame_wait_hi < 0) {
            const char* e = getenv("PS3_FRAME_WAIT");
            frame_wait_hi = (e && strcmp(e, "coarse") == 0) ? 0 : 1;
            if (frame_wait_hi) {
                frame_timer = CreateWaitableTimerExW(NULL, NULL,
                    0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */,
                    TIMER_ALL_ACCESS);
                if (!frame_timer) frame_wait_hi = 0;
            }
            fprintf(stderr, "[video] frame wait %s\n",
                    frame_wait_hi ? "high-resolution" : "coarse");
        }
        if (!frame_wait_hi) {
            cellGcm_fifo_kick_wait(4);
        } else {
            uint64_t us = until_present(cellGcm_video_wait_us());
            if (us) {
                LARGE_INTEGER due;
                due.QuadPart = -(LONGLONG)us * 10LL; /* 100 ns units, relative */
                SetWaitableTimer(frame_timer, &due, 0, NULL, NULL, FALSE);
                HANDLE kick = (HANDLE)cellGcm_fifo_kick_event();
                HANDLE hs[2] = { frame_timer, kick };
                WaitForMultipleObjects(kick ? 2u : 1u, hs, FALSE, 30);
            }
        }
#elif defined(__ANDROID__)
        {
            static int frame_wait_hi = -1;
            static int kick_drain = -1;
            if (frame_wait_hi < 0) {
                const char* e = getenv("PS3_FRAME_WAIT");
                frame_wait_hi = (e && strcmp(e, "coarse") == 0) ? 0 : 1;
                const char* ke = getenv("PS3_KICK_DRAIN");
                kick_drain = (ke && ke[0] == '0') ? 0 : 1;
                fprintf(stderr, "[video] android frame wait %s kick_drain=%d\n",
                        frame_wait_hi ? "high-resolution" : "coarse", kick_drain);
            }
            int kicked = 0;
            if (!frame_wait_hi) {
                cellGcm_fifo_kick_wait(4);
            } else {
                uint64_t us = until_present(cellGcm_video_wait_us());
                if (us > 0) {
                    if (kick_drain && !cellGcm_has_flip_pending()) {
                        kicked = cellGcm_fifo_kick_wait_us(us);
                    } else {
                        struct timespec ts;
                        ts.tv_sec = (time_t)(us / 1000000ull);
                        ts.tv_nsec = (long)((us % 1000000ull) * 1000ull);
                        clock_nanosleep(CLOCK_MONOTONIC, 0, &ts, NULL);
                    }
                }
            }
            if (kicked && rsx_ok && !cellGcm_has_flip_pending()) {
                cellGcm_rsx_process_fifo();
            }
        }
#else
        cellGcm_fifo_kick_wait(4);
#endif
        ULONGLONG now = GetTickCount64();

        if (unlimited && rsx_ok && !cellGcm_has_flip_pending()) cellGcm_rsx_process_fifo();
        if (rsx_ok && (unlimited ? cellGcm_has_flip_pending() != 0
                : present_ns && frame_clock_present_due(&next_present, present_clock_ns(), present_ns))) {
            if (cellGcm_take_flip_pending()) present_guest_frame();
            cellGcmTickFlip();
            cellGcm_rsx_process_fifo();
        }

        const bool ready = may_be_ready && rsx_ok && cellGcm_present_when_ready;
        if (ready && cellGcm_has_flip_pending()) {
            const uint64_t t = present_clock_ns();
            if (t >= slot) {
                slot = slot + period_ns > t ? slot + period_ns : t;
                /* In place of a higher limit: frames come from late ones there, and the next must
                 * not follow at once, or late and early ones take turns for good. */
                if (frame_clock_held() && slot < t + period_ns * 15 / 16) slot = t + period_ns * 15 / 16;
                if (const uint64_t at = display_clock_slot(t, period_ns)) slot = at;
                if (cellGcm_take_flip_pending()) present_guest_frame();
                cellGcmTickFlip();
                cellGcm_rsx_process_fifo();
            }
        }

        int fired = 0;
        uint64_t edge_ticks = 0;
        while (fired < 240 &&
#ifdef PS3_NATIVE_STRICT
               cellGcmVideoNext(ppu_timebase_now(), &edge_ticks)
#else
               (long long)(now - next_tick) >= 0
#endif
        ) {
#ifdef PS3_NATIVE_STRICT
            cellGcmVideoTick(edge_ticks);
#else
            cellGcmTickVBlank();
#endif
            /* Present a pending flip BEFORE draining any further. The flip
             * fires at a get==put frame boundary on the guest thread, so the
             * batch held right now is exactly the completed frame; presenting
             * after the drain races the guest's next-frame writes and shows a
             * mixed one. */
            LARGE_INTEGER qf, q0, q1, q2;
            QueryPerformanceFrequency(&qf);
            QueryPerformanceCounter(&q0);
            int presented = 0;
            const bool on_edge = (!present_ns && !ready) || !rsx_ok;
            if (on_edge && rsx_ok && cellGcm_take_flip_pending()) {
                present_guest_frame();
                presented = 1;
            }
            QueryPerformanceCounter(&q1);
            if (on_edge) cellGcmTickFlip();
            /* Drain the FIFO on the video edge only. Draining on the 4 ms
             * poll as well let the guest complete several frames of labels
             * per presented image, so a 60 FPS cap on the present still ran
             * the simulation fast. One drain per edge is one guest frame per
             * 59.94 Hz period. */
            if (rsx_ok && (on_edge || (ready && !cellGcm_has_flip_pending()))) cellGcm_rsx_process_fifo();
            QueryPerformanceCounter(&q2);
            /* PS3_FRAMELOG=<path>: one line per video edge -- edge time,
             * whether a guest frame was presented, the present and the drain
             * in microseconds -- for exact frame-time distributions. */
            { static FILE* fl = (FILE*)-1;
              if (fl == (FILE*)-1) {
                  const char* e = getenv("PS3_FRAMELOG");
                  fl = (e && *e) ? fopen(e, "w") : NULL;
                  if (fl) { setvbuf(fl, NULL, _IOFBF, 1 << 16); fprintf(fl, "edge_us presented present_us drain_us\n"); }
              }
              if (fl && qf.QuadPart) {
                  static unsigned lines;
                  const double us = 1e6 / (double)qf.QuadPart;
                  fprintf(fl, "%.0f %d %.0f %.0f\n", (double)q0.QuadPart * us, presented,
                          (double)(q1.QuadPart - q0.QuadPart) * us, (double)(q2.QuadPart - q1.QuadPart) * us);
                  if ((++lines % 120u) == 0u) fflush(fl);
              } }
            { static int cost = -1; static double present_ms, drain_ms;
              static unsigned cost_n, slow16, slow20, slow25;
              static double ft[512];
              static unsigned ft_n, ft_filled;
              if (cost < 0) { const char* e = getenv("PS3RECOMP_VK_FPS"); cost = (e && *e && *e != '0') ? 1 : 0; }
              if (cost && qf.QuadPart) {
                  double pms = (double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)qf.QuadPart;
                  double dms = (double)(q2.QuadPart - q1.QuadPart) * 1000.0 / (double)qf.QuadPart;
                  if (presented) present_ms += pms;
                  drain_ms += dms;
                  double both = (presented ? pms : 0) + dms;
                  if (both > 16.67) slow16++;
                  if (both > 20.0) slow20++;
                  if (both > 25.0) slow25++;
                  ft[ft_n++ % 512u] = both;
                  if (ft_n >= 512u) ft_filled = 1;
                  if ((++cost_n % 60u) == 0u) {
                      fprintf(stderr, "[frame-cost] edges=%u present_ms=%.2f drain_ms=%.2f slow16=%u slow20=%u slow25=%u\n",
                              cost_n, present_ms / 60.0, drain_ms / 60.0, slow16, slow20, slow25);
                      present_ms = drain_ms = 0;
                      slow16 = slow20 = slow25 = 0;
                  }
                  if ((cost_n % 300u) == 0u) {
                      const unsigned count = ft_filled ? 512u : ft_n;
                      double sorted[512];
                      memcpy(sorted, ft, count * sizeof(double));
                      qsort(sorted, count, sizeof(double), frame_time_cmp);
                      double sum = 0.0;
                      for (unsigned i = 0; i < count; i++) sum += sorted[i];
                      const unsigned i95 = (count - 1u) * 95u / 100u;
                      const unsigned i99 = (count - 1u) * 99u / 100u;
                      const unsigned i999 = (count - 1u) * 999u / 1000u;
                      const double avg = count ? sum / (double)count : 0.0;
                      fprintf(stderr, "[frame-time] n=%u avg=%.2fms p95=%.2fms p99=%.2fms p999=%.2fms fps=%.2f 1pct_low=%.2f\n",
                              count, avg, sorted[i95], sorted[i99], sorted[i999],
                              avg > 0.0 ? 1000.0 / avg : 0.0,
                              sorted[i99] > 0.0 ? 1000.0 / sorted[i99] : 0.0);
                  }
              } }
            next_tick += 16;             /* ~60 Hz */
            fired++;
            fired_total++;
            if ((fired_total % 60u) == 0u)
                fprintf(stderr, "[video] edges=%u presents=%ld\n",
                        fired_total, g_frames_presented);
        }
#ifndef PS3_NATIVE_STRICT
        if (fired >= 240) next_tick = now;   /* fell too far behind -- resync */
        if (auto poll = port_extension()->frame_poll) poll();
#endif

        /* The window pump stays on the short wake. The FIFO drain does not:
         * it runs on the video edge above, with the present. */
        if (rsx_ok) {
            if (rsx_backend_pump() != 0) {
                rsx_ok = 0;              /* window closed */
                /* ...so quit, as the console's Quit Game does, instead of
                 * leaving the game running with no window. */
                ps3_host_quit("window closed");
                continue;
            }
            // Guest frames are presented only after the FIFO reaches their flip.

        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * VFS root
 * -----------------------------------------------------------------------*/
/* Derive the directory holding PS3_GAME from the EBOOT path
 * <root>/PS3_GAME/USRDIR/EBOOT.elf -> <root>. $PS3_VFS_ROOT overrides. */
static char s_vfs_root[1024];

static void derive_vfs_root(const char* eboot)
{
    const char* env = getenv("PS3_VFS_ROOT");
    if (env && *env) { ppu_vfs_root = env; return; }

    strncpy(s_vfs_root, eboot, sizeof s_vfs_root - 1);
    for (char* p = s_vfs_root; *p; p++) if (*p == '\\') *p = '/';
    /* strip EBOOT.elf, USRDIR and PS3_GAME */
    for (int i = 0; i < 3; i++) { char* s = strrchr(s_vfs_root, '/'); if (s) *s = 0; }
    if (!s_vfs_root[0]) strcpy(s_vfs_root, ".");
    ppu_vfs_root = s_vfs_root;
}

/* ---------------------------------------------------------------------------
 * Guest VM
 * -----------------------------------------------------------------------*/
#ifdef _WIN32
/* Demand-paging for the flat VM: reserve the whole 4 GB guest space, which
 * costs no commit, and commit each 64 KB page on first access. Every 32-bit
 * guest offset is then valid, so a garbage guest pointer reads zero instead of
 * killing the process. Faults outside the arena fall through untouched. */
static LONG WINAPI vm_commit_veh(EXCEPTION_POINTERS* ep)
{
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        ULONG_PTR fault = ep->ExceptionRecord->ExceptionInformation[1];
        uintptr_t base  = (uintptr_t)vm_base;
        if (vm_base && fault >= base && fault < base + VM_SIZE) {
            void* page = (void*)(fault & ~(uintptr_t)0xFFFF);
            if (VirtualAlloc(page, 0x10000, MEM_COMMIT, PAGE_READWRITE))
                return EXCEPTION_CONTINUE_EXECUTION;
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

extern "C" void ps3_extra_memory(uint32_t local_bytes);     /* cellGcmSys.c */
static bool alloc_guest_vm(void)
{
    /* Room for the larger textures of mods (docs/MODS.md). */
    if (const char* mb = getenv("SONIC4_VIDEO_MB")) ps3_extra_memory((uint32_t)atoi(mb) << 20);
#ifdef _WIN32
    AddVectoredExceptionHandler(1, vm_commit_veh);
    vm_base = (uint8_t*)VirtualAlloc(NULL, VM_SIZE, MEM_RESERVE, PAGE_READWRITE);
    ppu_vm_size = 0;              /* the whole space is backed; no OOB guard needed */
#else
    /* No vectored exception handlers off Windows, so the arena is mapped up
     * front and lazily backed by the OS: only pages the title touches cost
     * anything. It spans the whole 32-bit space plus the guard, as on Windows.
     * It used to stop below 0xE0000000, but the raw SPU windows (local store
     * and problem-state registers, runtime/spu/spu_raw.c) live from there up.
     * Every load and store a title made into one was reported as an
     * out-of-bounds access and dropped, so a raw SPU was never loaded or
     * started, and sys_raw_spu_create, which clears the registers through
     * vm_base directly, wrote past the end of the mapping. With the whole
     * space backed, ppu_vm_size 0 also gives the loader's bounds check the
     * one-compare fast path Windows already has.
     *
     * mmap, not calloc: vm_commit() hands vm_base + addr to mprotect, which
     * takes page-aligned addresses only. glibc serves an allocation this big
     * from its own mmap chunk and returns a pointer 16 bytes past the page
     * start, so every commit failed with EINVAL and sys_memory_allocate
     * answered ENOMEM to every call. And 4 GB aligned, not merely page
     * aligned: the HLE recovers guest addresses by truncating host pointers
     * to 32 bits, as vm_init() guarantees for the toolkit's own arena (see
     * guest_arena.h). */
    vm_base = guest_arena_map(VM_SIZE);
    ppu_vm_size = 0;              /* the whole space is backed; no OOB guard needed */
    if (vm_base && ((uintptr_t)vm_base & 0xFFFFFFFFu)) {
        fprintf(stderr, "guest arena at %p is not 4 GB aligned\n", (void*)vm_base);
        guest_arena_unmap(vm_base, VM_SIZE);
        vm_base = nullptr;
    }
#endif
    return vm_base != nullptr;
}

/* ---------------------------------------------------------------------------
 * Main
 * -----------------------------------------------------------------------*/
static void harness_guest_caller(uint32_t opd, uint64_t a0, uint64_t a1,
                                 uint64_t a2, uint64_t a3, uint64_t a4,
                                 uint64_t a5, uint64_t a6, uint64_t a7)
{
    ppu_guest_call(opd, a0, a1, a2, a3, a4, a5, a6, a7);
}

/* ---------------------------------------------------------------------------
 * Running the guest
 * -----------------------------------------------------------------------*/
#if defined(__APPLE__)
/* AppKit only runs on the process's main thread. The Metal backend creates
 * its window and pumps its events with dispatch_sync onto the main queue
 * when it is called from any other thread, as it is from the frame clock.
 * With the guest on the main thread nothing ever serviced that queue: the
 * frame clock blocked in its first rsx_backend_init, no vblank or flip was
 * ever delivered and the FIFO never drained. A title that waits for a flip
 * hangs there. So the guest runs on a thread of its own, with the same
 * 256 MB host stack every guest thread gets (sys_ppu_thread.c), and the
 * main thread turns the run loop until ppu_run returns. Headless runs never
 * touch the main queue, which is why CI does not see the difference. */
struct guest_run { uint32_t entry, stack_top; int rc; volatile int done; };

static void* guest_thread(void* arg)
{
    guest_run* g = (guest_run*)arg;
    g->rc = ppu_run(g->entry, g->stack_top);
    __atomic_store_n(&g->done, 1, __ATOMIC_RELEASE);
    CFRunLoopStop(CFRunLoopGetMain());
    return nullptr;
}

static int run_guest(uint32_t entry, uint32_t stack_top)
{
    static guest_run g;
    g.entry = entry; g.stack_top = stack_top; g.rc = 0; g.done = 0;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256u * 1024u * 1024u);
    pthread_t th;
    int err = pthread_create(&th, &attr, guest_thread, &g);
    pthread_attr_destroy(&attr);
    if (err != 0) {
        fprintf(stderr, "[boot] could not start the guest thread (%d)\n", err);
        return -1;
    }
    /* Short slices: CFRunLoopStop only ends a run that is already going. */
    while (!__atomic_load_n(&g.done, __ATOMIC_ACQUIRE))
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
    pthread_join(th, nullptr);
    return g.rc;
}
#else
static int run_guest(uint32_t entry, uint32_t stack_top) { return ppu_run(entry, stack_top); }
#endif

/* Registered with atexit when an extension has a stop callback; the flag keeps
 * it to one call even if exit is reached twice. */
static void port_extension_stop_once(void)
{
    static std::atomic<bool> stopped{false};
    if (stopped.exchange(true)) return;
    if (auto stop = port_extension()->stop) stop();
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        printf("usage: %s <PPU ELF>\n", argv[0]);
        return 2;
    }

#ifdef _WIN32
#pragma comment(lib, "winmm.lib")
    /* 1 ms timer resolution. The default granularity is about 15.6 ms, which
     * inflates every shorter wait the title makes and throttles the whole
     * thing. POSIX timers are already fine-grained. */
    timeBeginPeriod(1);
#endif

    setvbuf(stdout, NULL, _IONBF, 0);
    printf("=== ps3recomp game runner ===\n");

    /* Build extensions (port_extension.h): null unless one is registered. */
    if (auto prepare = port_extension()->prepare) prepare(argv[1]);

    if (!alloc_guest_vm()) {
        fprintf(stderr, "ERROR: could not allocate the guest address space\n");
        return 1;
    }

    uint32_t entry = ppu_load_elf(argv[1]);
    if (!entry) {
        fprintf(stderr, "ERROR: could not load %s\n", argv[1]);
        return 1;
    }
#ifdef PS3_NATIVE_STRICT
    if (!ps3_native_sm_begin()) return 86;
    const char* spawn_priority = getenv("PS3_BOOT_PRIORITY");
    if (const char* control = getenv("PS3_BOOT_CONTROL")) {
        uint8_t bytes[32] = {};
        if (strlen(control) != 64) {
            fprintf(stderr, "[native-blocked] invalid bound SELF control attributes\n"); return 86;
        }
        for (unsigned i = 0; i < 64; ++i) {
            const char ch = control[i];
            const int nibble = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
            if (nibble < 0) { fprintf(stderr, "[native-blocked] invalid bound SELF control attributes\n"); return 86; }
            bytes[i / 2] = uint8_t((bytes[i / 2] << 4) | nibble);
        }
        if (!ppu_process_set_control(bytes, sizeof bytes)) return 86;
    }
    if (const char* authority = getenv("PS3_BOOT_AUTHORITY")) {
        if (strlen(authority) != 16) return 86;
        uint64_t value = 0;
        for (unsigned i=0; i<16; ++i) {
            const char ch = authority[i];
            const int digit = ch >= '0' && ch <= '9' ? ch-'0' : ch >= 'a' && ch <= 'f' ? ch-'a'+10 : -1;
            if (digit < 0) return 86;
            value = (value << 4) | (unsigned)digit;
        }
        ppu_process_set_authority(value);
    }
    const char* spawn_flags = getenv("PS3_BOOT_SPAWN_FLAGS");
    if (spawn_priority || spawn_flags) {
        char *priority_end = nullptr, *flags_end = nullptr;
        const auto priority = spawn_priority ? strtoull(spawn_priority, &priority_end, 10) : UINT64_MAX;
        const auto flags = spawn_flags ? strtoull(spawn_flags, &flags_end, 10) : UINT64_MAX;
        if (!priority_end || priority_end == spawn_priority || *priority_end ||
            !flags_end || flags_end == spawn_flags || *flags_end || priority > 3071 ||
            !ppu_process_set_spawn_attributes((uint32_t)priority, flags)) {
            fprintf(stderr, "[native-blocked] invalid bound parent spawn attributes\n"); return 86;
        }
    }
#endif

    derive_vfs_root(argv[1]);
    printf("[boot] VFS root: %s\n", ppu_vfs_root);

    ppu_recomp_register();   /* lifted function table -> address map */
    ps3_load_prx_modules();  /* this game's lifted system PRX, if it has any */
    ppu_hle_init();          /* firmware import NID -> HLE handlers */
    ppu_sysprx_register();   /* boot-critical CRT */
    ppu_fs_register();       /* cellFs over the game directory */
    lv2_init_syscalls();     /* the lv2 syscall table */

    /* Install the guest-callback hook, then start the frame clock. It no-ops
     * until the title registers its vblank and flip handlers during init. */
    g_ps3_guest_caller = harness_guest_caller;
    if (auto start = port_extension()->start) start(argv[1]);
    /* stop runs once at process exit, whichever path ends the run. */
    if (port_extension()->stop) std::atexit(port_extension_stop_once);
    CreateThread(NULL, 4u * 1024 * 1024, frame_clock_thread, NULL, 0, NULL);

#ifdef PS3_NATIVE_STRICT
    const uint32_t main_stack_top = ppu_thread_allocate_main_stack(ppu_primary_stack_size());
    if (!main_stack_top) { fprintf(stderr, "[native-blocked] cannot allocate primary thread stack\n"); return 86; }
#else
    const uint32_t main_stack_top = STACK_TOP;

    /* A title that reads its own stack bounds (to find data its parent left
     * below the top, say) gets the stack it really runs on. */
    g_ppu_main_stack_addr = STACK_TOP - STACK_SIZE;
    g_ppu_main_stack_size = STACK_SIZE;
#endif
    printf("\n[boot] dispatching entry OPD 0x%08X (stack top 0x%08X)\n\n", entry, main_stack_top);

    int rc = run_guest(entry, main_stack_top);
    printf("\n[boot] ppu_run returned %d (entry function unwound)\n", rc);

    /* A title that called sys_process_exit never reaches this line: that path
     * ends in the host exit(). Getting here means the entry function returned
     * instead, so hand back the status the guest published if it published
     * one. Returning a hardcoded 0 would report success for a run that never
     * got anywhere. */
    return g_sys_process_exit_called ? (int)g_sys_process_exit_code : 0;
}
